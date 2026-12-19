#include "autocad/database/VisualizationSelection.h"
#include "autocad/ui/platform/ObjectArx.h"

#include "acdocman.h"
#include "adscodes.h"
#include "application/network_selection.hpp"
#include "autocad/database/NetworkInteraction.h"
#include "autocad/ui/Designer.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/PropertiesSession.h"
#include "dbents.h"
#include <set>
#include <stdexcept>

namespace {
constexpr UINT selectionChanged = WM_APP + 86;
constexpr UINT propertyApplyCompleted = WM_APP + 87;
constexpr UINT selectLevelRequested = WM_APP + 88;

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

class SelectionWindow final : public CWnd {
    bool queued = false, completionQueued = false;
    AcApDocument *completionDocument = nullptr;
    std::optional<LevelSelectionTarget> levelTarget;
    AcApDocument *levelDocument = nullptr;
    bool levelQueued = false;

public:
    void Schedule() {
        if (m_hWnd && !queued) {
            queued = true;
            PostMessage(selectionChanged);
        }
    }

    void CompleteApply() {
        completionDocument = acDocManager->mdiActiveDocument();
        ResumeIdleActions();
    }

    void ForgetDocument(AcApDocument *document) {
        if (completionDocument == document)
            completionDocument = nullptr;
        if (levelDocument == document) {
            levelDocument = nullptr;
            levelTarget.reset();
        }
    }

    void SelectLevel(LevelSelectionTarget target, AcApDocument *document) {
        completionDocument = nullptr; // An explicit new selection supersedes pending deselection.
        levelTarget = std::move(target);
        levelDocument = document;
        ResumeIdleActions();
    }

    void ResumeIdleActions() {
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
        if (NetworkSession::Current().busy || completionDocument)
            return 0;
        try {
            ImpliedSelection selection;
            if (!selection.Read()) {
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
                PropertiesSession::Clear();
                return 0;
            }
            const auto identity = Autocad::Network::ResolveCurrentVisualization(ids.front());
            if (!identity) {
                PropertiesSession::Clear();
                return 0;
            }
            std::vector<std::string> item_ids;
            // All visuals must belong to the current network and one item type.
            // The session deduplicates boundary/hatch pairs, preserving first-item order.
            for (const auto id : ids) {
                const auto other = Autocad::Network::ResolveCurrentVisualization(id);
                if (!other || other->network_id != identity->network_id || other->type != identity->type) {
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
ON_MESSAGE(selectionChanged, OnSelectionChanged)
ON_MESSAGE(selectLevelRequested, OnSelectLevelRequested)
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
    void documentBecameCurrent(AcApDocument *) override {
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
    initialized = true;
}

void Autocad::VisualizationSelection::Shutdown() {
    if (!initialized)
        return;
    initialized = false;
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
