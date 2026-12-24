#include "autocad/database/VisualizationSelection.h"
#include "autocad/ui/platform/ObjectArx.h"

#include "PersistenceDatabase.h"
#include "acdocman.h"
#include "acgs.h"
#include "adscodes.h"
#include "application/network_selection.hpp"
#include "autocad/database/NetworkInteraction.h"
#include "autocad/ui/Designer.h"
#include "autocad/ui/model/AnalysisLocateView.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/PropertiesSession.h"
#include "dbents.h"
#include "dbsymtb.h"
#include <set>
#include <stdexcept>

namespace {
constexpr UINT selectionChanged = WM_APP + 86;
constexpr UINT propertyApplyCompleted = WM_APP + 87;
constexpr UINT selectLevelRequested = WM_APP + 88;
constexpr UINT analysisLocateRequested = WM_APP + 100;

struct LevelSelectionTarget {
    std::string network_id, visualization_id;
};

void PrintSelectionError(const std::exception &error) {
    const CString message(error.what());
    acutPrintf(L"\n%ls", message.GetString());
}

struct ImpliedSelection {
    ads_name entities;
    bool acquired = false;

    bool Read() {
        acquired = acedSSGet(L"_I", nullptr, nullptr, nullptr, entities) == RTNORM;
        return acquired;
    }

    void Release() {
        if (acquired)
            acedSSFree(entities);
        acquired = false;
    }

    ~ImpliedSelection() {
        Release();
    }
};

// The lock is released on every frame, so a Locate transition cannot capture
// the drawing's command/input context while waiting for the next timer tick.
struct LocateDocumentLock {
    AcApDocument *document;
    bool locked = false;

    explicit LocateDocumentLock(AcApDocument *value) : document(value) {
        if ((document->myLockMode() & (AcAp::kWrite | AcAp::kXWrite)) == 0) {
            Autocad::Persistence::detail::check(
                acDocManager->lockDocument(document, AcAp::kWrite, nullptr, nullptr, false),
                "Could not access the drawing view");
            locked = true;
        }
    }

    ~LocateDocumentLock() {
        if (locked)
            acDocManager->unlockDocument(document);
    }
};

std::unique_ptr<AcDbViewTableRecord> LocateView(AcApDocument &document, int viewport) {
    using Autocad::Persistence::detail::check;
    using Autocad::Persistence::detail::open;
    auto result = std::make_unique<AcDbViewTableRecord>();
    LocateDocumentLock lock(&document);
    check(acedVports2VportTableRecords(), "Could not read the current drawing view");
    auto object = open<AcDbObject>(acedActiveViewportId());
    if (const auto *view = AcDbAbstractViewTableRecord::cast(object.get())) {
        result->setCenterPoint(view->centerPoint());
        result->setHeight(view->height());
        result->setWidth(view->width());
        result->setTarget(view->target());
        result->setViewDirection(view->viewDirection());
        result->setViewTwist(view->viewTwist());
        result->setPerspectiveEnabled(view->perspectiveEnabled());
        result->setFrontClipEnabled(view->frontClipEnabled());
        result->setBackClipEnabled(view->backClipEnabled());
        result->setFrontClipAtEye(view->frontClipAtEye());
        result->setFrontClipDistance(view->frontClipDistance());
        result->setBackClipDistance(view->backClipDistance());
        result->setLensLength(view->lensLength());
        if (!view->visualStyle().isNull())
            check(result->setVisualStyle(view->visualStyle()), "Could not preserve the view style");
        if (!view->background().isNull())
            check(result->setBackground(view->background()), "Could not preserve the view background");
    } else if (const auto *view = AcDbViewport::cast(object.get())) {
        result->setCenterPoint(view->viewCenter());
        result->setHeight(view->viewHeight());
        result->setWidth(view->viewHeight() * view->width() / view->height());
        result->setTarget(view->viewTarget());
        result->setViewDirection(view->viewDirection());
        result->setViewTwist(view->twistAngle());
        result->setPerspectiveEnabled(view->isPerspectiveOn());
        result->setFrontClipEnabled(view->isFrontClipOn());
        result->setBackClipEnabled(view->isBackClipOn());
        result->setFrontClipAtEye(view->isFrontClipAtEyeOn());
        result->setFrontClipDistance(view->frontClipDistance());
        result->setBackClipDistance(view->backClipDistance());
        result->setLensLength(view->lensLength());
        check(result->setVisualStyle(view->visualStyle()), "Could not preserve the view style");
        check(result->setBackground(view->background()), "Could not preserve the view background");
    } else {
        throw std::runtime_error("The current viewport is unavailable for Locate");
    }
    result->setIsPaperspaceView(!document.database()->tilemode() && viewport == 1);
    return result;
}

class SelectionWindow final : public CWnd {
    bool queued = false, completionQueued = false;
    AcApDocument *completionDocument = nullptr;
    std::optional<LevelSelectionTarget> levelTarget;
    AcApDocument *levelDocument = nullptr;
    bool levelQueued = false;
    std::optional<NetworkActions::AnalysisLocateRequest> analysisTarget;
    AcApDocument *analysisDocument = nullptr;
    bool analysisQueued = false;

    struct LocateMotion {
        AcApDocument *document;
        int viewport;
        ULONGLONG started;
        double aspect;
        AnalysisLocateView::Frame start, finish;
        NetworkActions::AnalysisLocateRequest target;
        std::unique_ptr<AcDbViewTableRecord> view;
    };

    std::shared_ptr<LocateMotion> locateMotion;
    std::vector<AcDbObjectId> locatedSelection;
    std::optional<NetworkActions::AnalysisLocateRequest> locatedTerminal;
    AcApDocument *locatedDocument = nullptr;
    static constexpr UINT_PTR locateTimer = 1;

    void FocusDrawing() {
        // Palette form focus protection must allow this explicit handoff. Restore
        // its previous busy state immediately; never keep a focus/input lock.
        auto &session = NetworkSession::Current();

        struct RestoreBusy {
            bool &value;
            bool previous;

            ~RestoreBusy() {
                value = previous;
            }
        } guard{session.busy, session.busy};

        session.busy = true;
        if (auto *view = acedGetAcadDwgView(); view && ::IsWindow(view->GetSafeHwnd()))
            view->SetFocus();
    }

    void FinishLocate(bool completed, bool notify = true, bool stopSequence = true) {
        if (!locateMotion)
            return;
        KillTimer(locateTimer);
        const auto document = locateMotion->document;
        const bool terminalSequence = locateMotion->target.terminal_sequence;
        locateMotion.reset();
        if (!completed) {
            if (terminalSequence && stopSequence)
                NetworkActions::StopTerminalProperties();
            locatedSelection.clear();
            locatedTerminal.reset();
            locatedDocument = nullptr;
        }
        if (notify && document == acDocManager->mdiActiveDocument()) {
            if (completed) {
                Schedule();
                FocusDrawing();
            }
            NetworkSession::Notify();
        }
    }

public:
    void Schedule() {
        if (m_hWnd && !queued) {
            queued = true;
            PostMessage(selectionChanged);
        }
    }

    void CompleteApply() {
        CancelLocate(false);
        completionDocument = acDocManager->mdiActiveDocument();
        ResumeIdleActions();
    }

    void CancelLocate(bool notify = true) {
        FinishLocate(false, notify);
    }

    void ForgetDocument(AcApDocument *document) {
        if (auto *session = DuctUi::FindDrawingSession(document->database()))
            session->draft.terminalProperties.Stop();
        if (locateMotion && locateMotion->document == document)
            CancelLocate(false);
        if (locatedDocument == document) {
            locatedDocument = nullptr;
            locatedSelection.clear();
            locatedTerminal.reset();
        }
        if (completionDocument == document)
            completionDocument = nullptr;
        if (analysisDocument == document) {
            analysisDocument = nullptr;
            analysisTarget.reset();
        }
        if (levelDocument == document) {
            levelDocument = nullptr;
            levelTarget.reset();
        }
    }

    void SelectLevel(LevelSelectionTarget target, AcApDocument *document) {
        NetworkActions::StopTerminalProperties();
        CancelLocate(false);
        completionDocument = nullptr; // An explicit new selection supersedes pending deselection.
        levelTarget = std::move(target);
        levelDocument = document;
        ResumeIdleActions();
    }

    bool LocateAnalysis(const NetworkActions::AnalysisLocateRequest &target) {
        auto *document = acDocManager->mdiActiveDocument();
        if (!m_hWnd || !::IsWindow(m_hWnd) || !document)
            return false;
        completionDocument = nullptr;
        levelTarget.reset();
        FinishLocate(false, false, false);
        analysisTarget = target;
        analysisDocument = document;
        ResumeIdleActions();
        return true;
    }

    void ResumeIdleActions() {
        if (m_hWnd && analysisTarget && !analysisQueued) {
            analysisQueued = true;
            PostMessage(analysisLocateRequested);
        }
        if (m_hWnd && levelTarget && !levelQueued) {
            levelQueued = true;
            PostMessage(selectLevelRequested);
        }
        if (m_hWnd && completionDocument && !completionQueued) {
            completionQueued = true;
            PostMessage(propertyApplyCompleted);
        }
    }

protected:
    afx_msg LRESULT OnAnalysisLocateRequested(WPARAM, LPARAM) {
        analysisQueued = false;
        if (!analysisTarget)
            return 0;
        auto &session = NetworkSession::Current();
        if (!analysisDocument || analysisDocument != acDocManager->mdiActiveDocument()) {
            analysisTarget.reset();
            analysisDocument = nullptr;
            return 0;
        }
        resbuf active{};
        if (acedGetVar(L"CMDACTIVE", &active) != RTNORM) {
            analysisTarget.reset();
            return 0;
        }
        if (active.resval.rint != 0 || session.busy)
            return 0; // Selection sets must be changed only after the active command returns.
        const auto target = *analysisTarget;
        analysisTarget.reset();
        analysisDocument = nullptr;
        try {
            if (!session.network || session.network->id != target.network_id ||
                session.network->document_key != target.document_key)
                throw std::invalid_argument("The analyzed draft changed; analyze the current network again");
            if (target.terminal_sequence && (!session.terminalProperties.ValidFor(*session.network) ||
                                             session.terminalProperties.CurrentId() != target.item_id))
                return 0;
            const auto location = Autocad::Network::ResolveAnalysisLocation(target.item_id);
            ImpliedSelection replacement;
            replacement.acquired = acedSSAdd(nullptr, nullptr, replacement.entities) == RTNORM;
            if (!replacement.acquired)
                throw std::runtime_error("Could not create the analysis element selection");
            for (const auto id : location.entities) {
                ads_name entity;
                if (acdbGetAdsName(entity, id) != Acad::eOk ||
                    acedSSAdd(entity, replacement.entities, replacement.entities) != RTNORM)
                    throw std::runtime_error("Could not select the analyzed element");
            }
            resbuf viewport{};
            if (acedGetVar(L"CVPORT", &viewport) != RTNORM)
                throw std::runtime_error("Could not access the active viewport");
            auto *document = acDocManager->mdiActiveDocument();
            auto view = LocateView(*document, viewport.resval.rint);
            int left = 0, bottom = 0, right = 0, top = 0;
            if (!acgsGetViewportInfo(viewport.resval.rint, left, bottom, right, top) || right <= left || top <= bottom)
                throw std::runtime_error("Could not determine the visible viewport size");
            const double aspect = static_cast<double>(right - left) / (top - bottom);
            auto world_to_view = AcGeMatrix3d::planeToWorld(view->viewDirection());
            world_to_view = AcGeMatrix3d::translation(view->target().asVector()) * world_to_view;
            world_to_view =
                AcGeMatrix3d::rotation(-view->viewTwist(), view->viewDirection(), view->target()) * world_to_view;
            world_to_view.invert();
            auto bounds = location.bounds;
            bounds.transformBy(world_to_view);
            // A floating palette overlays the drawing instead of shrinking the
            // native viewport. Center in its largest unobscured area.
            AnalysisLocateView::Area viewport_area{static_cast<double>(left), static_cast<double>(bottom),
                                                   static_cast<double>(right), static_cast<double>(top)};
            auto visible = viewport_area;
            int palette_left = 0, palette_top = 0, palette_right = 0, palette_bottom = 0;
            if (auto *drawing = acedGetAcadDwgView();
                drawing && DuctUi::FloatingPaletteBounds(palette_left, palette_top, palette_right, palette_bottom)) {
                CRect client;
                drawing->GetClientRect(client);
                CPoint origin(0, 0);
                drawing->ClientToScreen(&origin);
                viewport_area = {
                    static_cast<double>(origin.x + left), static_cast<double>(origin.y + client.Height() - top),
                    static_cast<double>(origin.x + right), static_cast<double>(origin.y + client.Height() - bottom)};
                visible = AnalysisLocateView::Unobscured(
                    viewport_area, {static_cast<double>(palette_left), static_cast<double>(palette_top),
                                    static_cast<double>(palette_right), static_cast<double>(palette_bottom)});
            }
            const auto finish = AnalysisLocateView::FitVisible(bounds.minPoint().x, bounds.minPoint().y,
                                                               bounds.maxPoint().x, bounds.maxPoint().y, aspect,
                                                               location.minimum_view_size, viewport_area, visible);
            const AnalysisLocateView::Frame start{view->centerPoint().x, view->centerPoint().y, view->height()};
            if (!std::isfinite(start.height) || start.height <= 0)
                throw std::runtime_error("The current view has an invalid scale");
            locateMotion = std::make_shared<LocateMotion>(LocateMotion{document, viewport.resval.rint, GetTickCount64(),
                                                                       aspect, start, finish, target, std::move(view)});
            locatedSelection = location.entities;
            locatedTerminal = target.terminal_sequence ? std::optional{target} : std::nullopt;
            locatedDocument = document;
            if (acedSSSetFirst(replacement.entities, nullptr) != RTNORM)
                throw std::runtime_error("Could not select the analyzed element");
            if (!SetTimer(locateTimer, 16, nullptr))
                throw std::runtime_error("Could not start the Locate view transition");
            session.message = target.terminal_sequence ? NetworkActions::TerminalPropertiesProgress()
                                                       : CString(L"Located ") + CString(target.item_id.c_str()) + L".";
        } catch (const std::exception &error) {
            FinishLocate(false, false);
            if (target.terminal_sequence)
                NetworkActions::StopTerminalProperties();
            session.message = CString(error.what());
            PrintSelectionError(error);
        } catch (CException *error) {
            error->Delete();
            FinishLocate(false, false);
            if (target.terminal_sequence)
                NetworkActions::StopTerminalProperties();
            session.message = L"Could not locate the selected element.";
        }
        if (!locateMotion)
            NetworkSession::Notify();
        FocusDrawing();
        if (locateMotion)
            locateMotion->started = GetTickCount64();
        return 0;
    }

    afx_msg void OnTimer(UINT_PTR timer) {
        if (timer != locateTimer || !locateMotion) {
            CWnd::OnTimer(timer);
            return;
        }
        try {
            const auto motion = locateMotion;
            resbuf active{}, viewport{};
            if (motion->document != acDocManager->mdiActiveDocument() || NetworkSession::Current().busy ||
                acedGetVar(L"CMDACTIVE", &active) != RTNORM || active.resval.rint != 0 ||
                acedGetVar(L"CVPORT", &viewport) != RTNORM || viewport.resval.rint != motion->viewport ||
                (GetAsyncKeyState(VK_ESCAPE) & 0x8000) ||
                (motion->target.terminal_sequence &&
                 (!NetworkSession::Current().network ||
                  !NetworkSession::Current().terminalProperties.ValidFor(*NetworkSession::Current().network)))) {
                CancelLocate();
                return;
            }
            const double progress = static_cast<double>(GetTickCount64() - motion->started) / 180.0;
            const auto frame = AnalysisLocateView::Interpolate(motion->start, motion->finish, progress);
            motion->view->setCenterPoint({frame.x, frame.y});
            motion->view->setHeight(frame.height);
            motion->view->setWidth(frame.height * motion->aspect);
            {
                LocateDocumentLock lock(motion->document);
                Autocad::Persistence::detail::check(acedSetCurrentView(motion->view.get(), nullptr),
                                                    "Could not update the Locate view");
            }
            if (progress >= 1.0)
                FinishLocate(true);
        } catch (const std::exception &error) {
            PrintSelectionError(error);
            CancelLocate();
        } catch (CException *error) {
            error->Delete();
            CancelLocate();
        }
    }

    afx_msg void OnDestroy() {
        CancelLocate(false);
        CWnd::OnDestroy();
    }

    afx_msg LRESULT OnSelectLevelRequested(WPARAM, LPARAM) {
        levelQueued = false;
        if (!levelTarget)
            return 0;
        auto &session = NetworkSession::Current();
        if (!levelDocument || levelDocument != acDocManager->mdiActiveDocument() || session.busy || !session.network ||
            session.network->id != levelTarget->network_id) {
            levelTarget.reset();
            return 0;
        }
        resbuf active{};
        if (acedGetVar(L"CMDACTIVE", &active) != RTNORM) {
            levelTarget.reset();
            return 0;
        }
        if (active.resval.rint != 0)
            return 0; // Retry after the active command finishes.
        const auto target = *levelTarget;
        levelTarget.reset();
        levelDocument = nullptr;
        try {
            const auto ids = Autocad::Network::LevelVisualizationEntities(target.network_id, target.visualization_id);
            ImpliedSelection replacement;
            replacement.acquired = acedSSAdd(nullptr, nullptr, replacement.entities) == RTNORM;
            if (!replacement.acquired)
                throw std::runtime_error("Could not create the level selection");
            for (const auto id : ids) {
                ads_name entity;
                if (acdbGetAdsName(entity, id) != Acad::eOk ||
                    acedSSAdd(entity, replacement.entities, replacement.entities) != RTNORM)
                    throw std::runtime_error("Could not add a visualization to the selection");
            }
            session.busy = true;
            auto *view = acedGetAcadDwgView();
            if (view && ::IsWindow(view->GetSafeHwnd()))
                view->SetFocus();
            // The first argument is the pickfirst set; the second is unused.
            if (acedSSSetFirst(replacement.entities, nullptr) != RTNORM)
                throw std::runtime_error("Could not select the level visualizations");
        } catch (const std::exception &error) {
            PrintSelectionError(error);
        } catch (CException *error) {
            error->Delete();
            acutPrintf(L"\nCould not select the level visualizations.");
        }
        session.busy = false;
        NetworkSession::Notify();
        Schedule(); // Existing selection handling opens Properties and discards pending edits.
        return 0;
    }

    afx_msg LRESULT OnPropertyApplyCompleted(WPARAM, LPARAM) {
        completionQueued = false;
        auto *document = completionDocument;
        auto &session = NetworkSession::Current();
        if (!document || document != acDocManager->mdiActiveDocument() || session.busy) {
            completionDocument = nullptr;
            return 0;
        }
        resbuf active{};
        if (acedGetVar(L"CMDACTIVE", &active) != RTNORM) {
            completionDocument = nullptr;
            return 0;
        }
        // A nested command can keep AutoCAD active after this message is posted.
        // Its completion notification will schedule another attempt at idle.
        if (active.resval.rint != 0)
            return 0;
        completionDocument = nullptr;
        // This message runs after the queued drawing command, when clearing the
        // pickfirst set is permitted. Temporarily allow the palette to release focus.
        session.busy = true;
        try {
            // Clearing an already empty pickfirst set can return an error. Verify
            // the resulting selection before reporting a real failure.
            ImpliedSelection before;
            const bool hasSelection = before.Read();
            before.Release();
            if (hasSelection && acedSSSetFirst(nullptr, nullptr) != RTNORM) {
                ImpliedSelection remaining;
                Adesk::Int32 count = 0;
                if (remaining.Read() && acedSSLength(remaining.entities, &count) == RTNORM && count > 0)
                    acutPrintf(L"\nEdit applied, but the drawing selection could not be cleared.");
            }
            PropertiesSession::Clear();
            auto *view = acedGetAcadDwgView();
            if (view && ::IsWindow(view->GetSafeHwnd()))
                view->SetFocus();
        } catch (CException *error) {
            error->Delete();
        } catch (const std::exception &error) {
            PrintSelectionError(error);
        }
        session.busy = false;
        // Moving focus can commit a sizing edit and refresh the form while busy.
        // Publish the idle state so that refresh cannot leave its buttons disabled.
        NetworkActions::AdvanceTerminalProperties();
        NetworkSession::Notify();
        return 0;
    }

    afx_msg LRESULT OnSelectionChanged(WPARAM, LPARAM) {
        queued = false;
        // The reactor only schedules work. Selection reading and UI navigation
        // happen after AutoCAD has finished modifying its selection set.
        if (!acDocManager->mdiActiveDocument()) {
            PropertiesSession::Clear();
            return 0;
        }
        if (NetworkSession::Current().busy || completionDocument || locateMotion || analysisTarget)
            return 0;
        try {
            ImpliedSelection selection;
            if (!selection.Read()) {
                NetworkActions::StopTerminalProperties();
                PropertiesSession::Clear();
                return 0;
            }
            Adesk::Int32 count = 0;
            std::vector<AcDbObjectId> ids;
            if (acedSSLength(selection.entities, &count) == RTNORM) {
                for (Adesk::Int32 index = 0; index < count; ++index) {
                    ads_name entity;
                    AcDbObjectId id;
                    if (acedSSName(selection.entities, index, entity) == RTNORM &&
                        acdbGetObjectId(id, entity) == Acad::eOk)
                        ids.push_back(id);
                }
            }
            selection.Release();
            if (ids.empty() || ids.size() != static_cast<std::size_t>(count)) {
                NetworkActions::StopTerminalProperties();
                PropertiesSession::Clear();
                return 0;
            }
            const bool from_locate =
                locatedDocument == acDocManager->mdiActiveDocument() && ids.size() == locatedSelection.size() &&
                std::all_of(ids.begin(), ids.end(), [&](const auto id) {
                    return std::find(locatedSelection.begin(), locatedSelection.end(), id) != locatedSelection.end();
                });
            const auto terminal = locatedTerminal;
            locatedSelection.clear();
            locatedTerminal.reset();
            locatedDocument = nullptr;
            // Locate can fall back to the original block when its DSD boundary
            // is hidden. The validated sequence still identifies its properties.
            if (from_locate && terminal) {
                auto &session = NetworkSession::Current();
                if (session.network && session.terminalProperties.ValidFor(*session.network) &&
                    session.terminalProperties.CurrentId() == terminal->item_id) {
                    PropertiesSession::Select(
                        {terminal->network_id, {terminal->item_id}, dsd::application::NetworkItemType::AirTerminal});
                    DuctUi::Show(DuctUi::Panel::Properties);
                    FocusDrawing();
                    return 0;
                }
            }
            const auto identity = Autocad::Network::ResolveCurrentVisualization(ids.front());
            if (!identity) {
                NetworkActions::StopTerminalProperties();
                PropertiesSession::Clear();
                return 0;
            }
            std::vector<std::string> item_ids;
            // All visuals must belong to the current network and one item type.
            // The session deduplicates boundary/hatch pairs, preserving first-item order.
            for (const auto id : ids) {
                const auto other = Autocad::Network::ResolveCurrentVisualization(id);
                if (!other || other->network_id != identity->network_id || other->type != identity->type) {
                    NetworkActions::StopTerminalProperties();
                    PropertiesSession::Clear();
                    return 0;
                }
                item_ids.emplace_back(other->item_id.begin(), other->item_id.end());
            }
            using dsd::application::NetworkItemType;
            const auto type = identity->type == L"segment"        ? NetworkItemType::Segment
                              : identity->type == L"air_terminal" ? NetworkItemType::AirTerminal
                                                                  : NetworkItemType::Damper;
            PropertiesSession::Select(
                {std::string(identity->network_id.begin(), identity->network_id.end()), std::move(item_ids), type});
            DuctUi::Show(DuctUi::Panel::Properties);
            if (from_locate)
                FocusDrawing();
        } catch (const std::exception &) {
            PropertiesSession::Clear();
        } catch (CException *error) {
            error->Delete();
            PropertiesSession::Clear();
        }
        return 0;
    }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(SelectionWindow, CWnd)
ON_WM_TIMER()
ON_WM_DESTROY()
ON_MESSAGE(selectionChanged, OnSelectionChanged)
ON_MESSAGE(selectLevelRequested, OnSelectLevelRequested)
ON_MESSAGE(analysisLocateRequested, OnAnalysisLocateRequested)
ON_MESSAGE(propertyApplyCompleted, OnPropertyApplyCompleted)
END_MESSAGE_MAP()
SelectionWindow window;
bool initialized = false;

class VisualizationContextMenu final : public AcEdUIContext {
    static constexpr UINT excludeBranch = 1, selectLevel = 2;
    HMENU menu = nullptr;
    AcApDocument *targetDocument = nullptr;
    std::optional<NetworkActions::BranchExclusionRequest> branchTarget;
    std::optional<LevelSelectionTarget> selectionTarget;

    static std::string narrow(const std::wstring &text) {
        return {text.begin(), text.end()};
    }

    void ClearTargets() {
        branchTarget.reset();
        selectionTarget.reset();
        targetDocument = nullptr;
    }

    void ClearMenu() {
        // Keep the returned HMENU handle stable while AutoCAD builds its popup.
        while (menu && ::GetMenuItemCount(menu) > 0)
            if (!::DeleteMenu(menu, 0, MF_BYPOSITION))
                break;
        ClearTargets();
    }

public:
    void *getMenuContext(const AcRxClass *, const AcDbObjectIdArray &entities) override {
        ClearMenu();
        targetDocument = acDocManager->mdiActiveDocument();
        const auto &session = NetworkSession::Current();
        if (session.busy || !session.network || entities.isEmpty())
            return nullptr;
        try {
            const auto anchor = Autocad::Network::ResolveCurrentVisualization(entities[0]);
            if (!anchor || (anchor->type != L"segment" && anchor->type != L"air_terminal"))
                return nullptr;
            std::set<std::string> selected_visuals, selected_items;
            for (int i = 0; i < entities.length(); ++i) {
                const auto identity = Autocad::Network::ResolveCurrentVisualization(entities[i]);
                if (!identity || identity->network_id != anchor->network_id || identity->type != anchor->type)
                    return nullptr;
                selected_visuals.insert(narrow(identity->visualization_id));
                selected_items.insert(narrow(identity->item_id));
            }
            try {
                const auto group = dsd::application::select_visualizations_on_level(*session.network,
                                                                                    narrow(anchor->visualization_id));
                const std::set<std::string> members(group.visualization_ids.begin(), group.visualization_ids.end());
                if (std::all_of(selected_visuals.begin(), selected_visuals.end(),
                                [&](const auto &id) { return members.contains(id); }))
                    selectionTarget =
                        LevelSelectionTarget{narrow(anchor->network_id), narrow(anchor->visualization_id)};
            } catch (const std::invalid_argument &) {
                // Riser symbols and ambiguous multi-level selections have no bulk action.
            }
            if (anchor->type == L"segment" && selected_items.size() == 1) {
                try {
                    const auto &id = *selected_items.begin();
                    (void)DuctUi::Application().describe_network_branch(*session.network, id);
                    branchTarget = NetworkActions::BranchExclusionRequest{narrow(anchor->network_id), id};
                } catch (const std::invalid_argument &) {
                    // Root ducts still offer level selection, but cannot be excluded.
                }
            }
            if (!selectionTarget && !branchTarget)
                return nullptr;
            if (!menu)
                menu = ::CreatePopupMenu();
            if (!menu)
                throw std::runtime_error("Could not create the visualization shortcut menu");
            if (selectionTarget) {
                const auto caption = anchor->type == L"air_terminal" ? L"Select all air terminals on this level"
                                                                     : L"Select all duct segments on this level";
                if (!::AppendMenuW(menu, MF_STRING, selectLevel, caption))
                    throw std::runtime_error("Could not add the level selection action");
            }
            if (branchTarget && !::AppendMenuW(menu, MF_STRING, excludeBranch, L"Exclude Branch..."))
                throw std::runtime_error("Could not add the branch exclusion action");
            return &menu;
        } catch (const std::exception &) {
            ClearMenu();
            return nullptr;
        } catch (CException *error) {
            error->Delete();
            ClearMenu();
            return nullptr;
        }
    }

    void onCommand(Adesk::UInt32 command) override {
        try {
            if (targetDocument == acDocManager->mdiActiveDocument() && !NetworkSession::Current().busy) {
                if (command == selectLevel && selectionTarget)
                    window.SelectLevel(*selectionTarget, targetDocument);
                else if (command == excludeBranch && branchTarget &&
                         !NetworkActions::RequestBranchExclusion(*branchTarget, nullptr))
                    acutPrintf(L"\nCould not start branch exclusion. Finish the current command "
                               L"and try again.");
            }
        } catch (const std::exception &error) {
            PrintSelectionError(error);
        } catch (CException *error) {
            error->Delete();
        }
        ClearTargets();
    }

    void Release() {
        if (menu)
            ::DestroyMenu(menu);
        menu = nullptr;
        ClearTargets();
    }
};

VisualizationContextMenu visualizationMenu;
bool visualizationMenuRegistered = false;

class EditorReactor final : public AcEditorReactor {
    void commandWillStart(const ACHAR *) override {
        window.CancelLocate();
    }

    void pickfirstModified() override {
        window.Schedule();
    }

    void commandEnded(const ACHAR *) override {
        window.ResumeIdleActions();
    }

    void commandCancelled(const ACHAR *) override {
        window.ResumeIdleActions();
    }

    void commandFailed(const ACHAR *) override {
        window.ResumeIdleActions();
    }
};

EditorReactor editorReactor;

class DocumentReactor final : public AcApDocManagerReactor {
    void documentToBeDeactivated(AcApDocument *document) override {
        window.ForgetDocument(document);
    }

    void documentBecameCurrent(AcApDocument *) override {
        window.CancelLocate(false);
        window.Schedule();
    }

    void documentToBeDestroyed(AcApDocument *document) override {
        window.ForgetDocument(document);
    }
};

DocumentReactor documentReactor;
} // namespace

void Autocad::VisualizationSelection::Initialize(void *app_id) {
    if (initialized)
        return;
    CAcModuleResourceOverride resources;
    if (!window.CreateEx(0, AfxRegisterWndClass(0), L"DSD visualization selection", 0, 0, 0, 0, 0, HWND_MESSAGE,
                         nullptr)) {
        acutPrintf(L"\nCould not create the DSD visualization selection listener.");
        return;
    }
    acedEditor->addReactor(&editorReactor);
    acDocManager->addReactor(&documentReactor);
    visualizationMenuRegistered =
        acedAddObjectContextMenu(AcDbEntity::desc(), &visualizationMenu, app_id) != Adesk::kFalse;
    if (!visualizationMenuRegistered)
        acutPrintf(L"\nCould not register the visualization shortcut menu.");
    NetworkActions::SetAnalysisLocateHandler(
        [](const NetworkActions::AnalysisLocateRequest &target, HWND) { return window.LocateAnalysis(target); });
    initialized = true;
}

void Autocad::VisualizationSelection::Shutdown() {
    if (!initialized)
        return;
    initialized = false;
    NetworkActions::StopTerminalProperties();
    NetworkActions::SetAnalysisLocateHandler(nullptr);
    window.CancelLocate(false);
    if (visualizationMenuRegistered)
        acedRemoveObjectContextMenu(AcDbEntity::desc(), &visualizationMenu);
    visualizationMenuRegistered = false;
    visualizationMenu.Release();
    acedEditor->removeReactor(&editorReactor);
    acDocManager->removeReactor(&documentReactor);
    if (::IsWindow(window.m_hWnd))
        window.DestroyWindow();
    PropertiesSession::Clear();
}

void Autocad::VisualizationSelection::CompleteEdit() {
    window.CompleteApply();
}
