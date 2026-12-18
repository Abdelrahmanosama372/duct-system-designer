#include "autocad/database/LevelAreas.h"
#include "PersistenceDatabase.h"
#include "acdocman.h"
#include "acgi.h"
#include "acgitransient.h"
#include "adscodes.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/ProjectInformation.h"
#include "dbapserv.h"
#include "dbcolor.h"
#include "dbpl.h"
#include "dbsymtb.h"
#include <cmath>
#include <optional>

namespace Autocad::LevelAreas {
namespace {
using namespace Autocad::Persistence::detail;

struct Cancelled {};

struct Pending {
    AcApDocument *document;
    void *key;
    std::uint64_t identity, token;
    HWND window;
};

std::optional<Pending> pending;
std::unique_ptr<AcDbPolyline> preview;

void clear_preview() {
    if (preview) {
        AcArray<int> views;
        if (auto *manager = acgiGetTransientManager())
            manager->eraseTransient(preview.get(), views);
        preview.reset();
    }
}

std::unique_ptr<AcDbPolyline> rectangle(const ProjectInfo::RectangleArea &area) {
    auto poly = std::make_unique<AcDbPolyline>();
    poly->setNormal({area.normal[0], area.normal[1], area.normal[2]});
    poly->setElevation(area.plane_elevation);
    for (unsigned i = 0; i < 4; ++i)
        check(poly->addVertexAt(i, {area.vertices[i][0], area.vertices[i][1]}), "Could not construct level boundary");
    poly->setClosed(true);
    return poly;
}

void highlight(std::unique_ptr<AcDbPolyline> poly) {
    if (!poly)
        throw std::runtime_error("Could not preview the selected boundary.");
    clear_preview();
    poly->setColorIndex(4);
    AcArray<int> views;
    auto *manager = acgiGetTransientManager();
    if (!manager || !manager->addTransient(poly.get(), kAcGiDirectShortTerm, 128, views))
        throw std::runtime_error("Could not highlight the selected level boundary.");
    preview = std::move(poly);
    acedUpdateDisplay();
}

bool request(HWND window) {
    auto *doc = acDocManager->mdiActiveDocument();
    auto &editor = ProjectInfo::Editor();
    if (pending || !doc || !editor.level || !ProjectInfo::Editing()) {
        editor.message =
            doc ? L"Finish the current area selection first." : L"Open a drawing before selecting a level area.";
        return false;
    }
    pending = Pending{doc, doc->database(), DuctUi::Session().identity, editor.token, window};
    editor.busy = true;
    editor.message.Empty();
    if (acDocManager->sendStringToExecute(doc, L"_DSD_PICK_LEVEL_AREA ", true, false, false) != Acad::eOk) {
        pending.reset();
        editor.busy = false;
        editor.message = L"Could not start area selection.";
        return false;
    }
    return true;
}

AcDbObjectId boundary_layer(AcDbDatabase &db) {
    constexpr auto name = L"DSD-LEVEL-AREAS";
    auto *table = get<AcDbLayerTable>(db, db.layerTableId(), AcDb::kForWrite);
    AcDbObjectId id;
    if (table->has(name)) {
        check(table->getAt(name, id), "Could not find level boundary layer");
        return id;
    }
    auto layer = std::make_unique<AcDbLayerTableRecord>();
    layer->setName(name);
    AcCmColor color;
    color.setColorIndex(4);
    layer->setColor(color);
    layer->setIsPlottable(false);
    check(table->add(id, layer.get()), "Could not create level boundary layer");
    adopted(db, layer.release());
    return id;
}

void tag_boundary(AcDbDatabase &db, AcDbPolyline &poly, const std::string &id) {
    constexpr auto app = L"DSD_LEVEL_AREA";
    auto *table = get<AcDbRegAppTable>(db, db.regAppTableId(), AcDb::kForWrite);
    if (!table->has(app)) {
        auto entry = std::make_unique<AcDbRegAppTableRecord>();
        entry->setName(app);
        AcDbObjectId entryId;
        check(table->add(entryId, entry.get()), "Could not register level boundary tag");
        adopted(db, entry.release());
    }
    resbuf appData{}, levelData{};
    appData.restype = 1001;
    appData.resval.rstring = const_cast<wchar_t *>(app);
    appData.rbnext = &levelData;
    const auto value = wide(id);
    levelData.restype = 1000;
    levelData.resval.rstring = const_cast<wchar_t *>(value.c_str());
    check(poly.setXData(&appData), "Could not tag level boundary");
}

void prepare(std::vector<ProjectInfo::LevelDraft> &levels) {
    auto *doc = acDocManager->mdiActiveDocument();
    if (!doc)
        throw std::runtime_error("Open a drawing before saving building levels.");
    auto &db = *doc->database();
    for (auto &level : levels) {
        if (level.rectangle) {
            const auto space = resolve(db, level.rectangle->space_handle);
            if (space.isNull())
                throw std::runtime_error("The level boundary drawing space no longer "
                                         "exists. Pick its area again.");
            auto *record = get<AcDbBlockTableRecord>(db, space, AcDb::kForWrite);
            auto poly = rectangle(*level.rectangle);
            poly->setDatabaseDefaults(&db);
            check(poly->setLayer(boundary_layer(db)), "Could not assign level boundary layer");
            AcDbObjectId id;
            check(record->appendAcDbEntity(id, poly.get()), "Could not save level boundary");
            auto *adoptedPoly = poly.release();
            adopted(db, adoptedPoly);
            tag_boundary(db, *adoptedPoly, level.record.id);
            level.record.boundary_handle = handle(*adoptedPoly);
            level.rectangle.reset();
        } else if (!level.record.boundary_handle.empty()) {
            const auto id = resolve(db, level.record.boundary_handle);
            if (id.isNull())
                throw std::runtime_error("A level boundary is missing. Replace its area before saving.");
            const auto *poly = get<AcDbPolyline>(db, id);
            double area = 0;
            if (!poly->isClosed() || poly->getArea(area) != Acad::eOk || std::abs(area) < 1e-10)
                throw std::runtime_error("A level boundary is no longer a valid closed "
                                         "polyline. Replace its area before saving.");
        }
    }
}

void cancel_pending(const Pending &request) {
    if (auto *session = DuctUi::FindDrawingSession(request.key);
        session && session->identity == request.identity && session->level_editor.token == request.token) {
        session->level_editor.busy = false;
        session->level_editor.message = L"Area selection cancelled because the drawing changed.";
    }
}

class Documents final : public AcApDocManagerReactor {
    void documentToBeDestroyed(AcApDocument *document) override {
        if (pending && pending->document == document) {
            cancel_pending(*pending);
            pending.reset();
        }
        clear_preview();
    }

    void documentBecameCurrent(AcApDocument *document) override {
        if (pending && pending->document != document) {
            cancel_pending(*pending);
            pending.reset();
        }
        clear_preview();
    }
} documents;
} // namespace

void Initialize() {
    ProjectInfo::SetAreaHandler(request);
    ProjectInfo::SetPrepareLevelsHandler(prepare);
    ProjectInfo::SetAreaPreviewClearHandler(clear_preview);
    acDocManager->addReactor(&documents);
}

void Shutdown() {
    ProjectInfo::SetAreaHandler(nullptr);
    ProjectInfo::SetPrepareLevelsHandler(nullptr);
    ProjectInfo::SetAreaPreviewClearHandler(nullptr);
    acDocManager->removeReactor(&documents);
    if (pending)
        cancel_pending(*pending);
    pending.reset();
    clear_preview();
}

void ExecutePendingPick() {
    if (!pending)
        return;
    const auto operation = *pending;
    pending.reset();
    auto *doc = acDocManager->mdiActiveDocument();
    if (!doc || doc != operation.document) {
        cancel_pending(operation);
        return;
    }
    auto *session = DuctUi::FindDrawingSession(operation.key);
    if (!session || session->identity != operation.identity || session->level_editor.token != operation.token ||
        !session->level_editor.level || !session->project_editing) {
        cancel_pending(operation);
        return;
    }
    auto candidate = *session->level_editor.level;
    CString message;
    bool selected = false;
    const auto still_current = [&]() { return acDocManager->mdiActiveDocument() == operation.document; };
    try {
        auto *view = acedGetAcadDwgView();
        if (!view || !::IsWindow(view->GetSafeHwnd()))
            throw std::runtime_error("The drawing view is unavailable.");
        view->SetFocus();
        wchar_t mode[32]{};
        acedInitGet(0, L"Polyline Rectangle");
        const int answer = acedGetKword(L"\nDefine level area [Polyline/Rectangle] <Polyline>: ", mode);
        if (answer != RTNORM && answer != RTNONE)
            throw Cancelled{};
        if (!still_current())
            throw Cancelled{};
        auto &db = *doc->database();
        if (answer == RTNORM && CString(mode).CompareNoCase(L"Rectangle") == 0) {
            ads_point first{}, second{};
            if (acedGetPoint(nullptr, L"\nFirst corner of level area: ", first) != RTNORM ||
                acedGetCorner(first, L"\nOpposite corner: ", second) != RTNORM)
                throw Cancelled{};
            if (!still_current())
                throw Cancelled{};
            if (std::abs(first[0] - second[0]) < 1e-8 || std::abs(first[1] - second[1]) < 1e-8)
                throw std::invalid_argument("Select a rectangle with a nonzero area.");
            // UCS rectangle -> WCS -> polyline plane, retaining rotated UCS
            // orientation.
            resbuf ucs{}, wcs{};
            ucs.restype = RTSHORT;
            ucs.resval.rint = 1;
            wcs.restype = RTSHORT;
            wcs.resval.rint = 0;
            std::array<AcGePoint3d, 4> points;
            const double corners[4][2] = {
                {first[0], first[1]}, {second[0], first[1]}, {second[0], second[1]}, {first[0], second[1]}};
            for (int i = 0; i < 4; ++i) {
                ads_point src = {corners[i][0], corners[i][1], first[2]}, dst{};
                if (acedTrans(src, &ucs, &wcs, 0, dst) != RTNORM)
                    throw std::runtime_error("Could not transform the level boundary.");
                points[i] = {dst[0], dst[1], dst[2]};
            }
            const auto normal = (points[1] - points[0]).crossProduct(points[3] - points[0]).normal();
            const auto matrix = AcGeMatrix3d::worldToPlane(normal);
            ProjectInfo::RectangleArea area;
            area.normal = {normal.x, normal.y, normal.z};
            for (int i = 0; i < 4; ++i) {
                const auto point = points[i].transformBy(matrix);
                area.vertices[i] = {point.x, point.y};
                area.plane_elevation = point.z;
            }
            auto space = open<AcDbBlockTableRecord>(db.currentSpaceId());
            area.space_handle = handle(*space);
            highlight(rectangle(area));
            candidate.rectangle = area;
            candidate.record.boundary_handle.clear();
        } else {
            ads_name name;
            ads_point picked;
            if (acedEntSel(L"\nSelect a closed level-area polyline: ", name, picked) != RTNORM)
                throw Cancelled{};
            if (!still_current())
                throw Cancelled{};
            AcDbObjectId id;
            check(acdbGetObjectId(id, name), "Could not identify selected boundary");
            auto entity = open<AcDbEntity>(id);
            auto *poly = AcDbPolyline::cast(entity.get());
            double area = 0;
            if (!poly || !poly->isClosed() || poly->ownerId() != db.currentSpaceId() ||
                poly->getArea(area) != Acad::eOk || std::abs(area) < 1e-10)
                throw std::invalid_argument("Select a closed 2D polyline with nonzero "
                                            "area in the current drawing space.");
            highlight(std::unique_ptr<AcDbPolyline>(AcDbPolyline::cast(poly->clone())));
            candidate.record.boundary_handle = handle(*poly);
            candidate.rectangle.reset();
        }
        selected = true;
        message = L"Area Defined. Save this level, then save project information.";
    } catch (const Cancelled &) {
        message = L"Area selection cancelled. The previous boundary is retained.";
    } catch (const std::exception &error) {
        message = CString(error.what());
    } catch (CException *error) {
        error->Delete();
        message = L"Area selection could not be completed.";
    }
    // Native selection pumps messages. Reacquire the session after it returns;
    // the drawing or inline form may have been closed while selection was active.
    session = DuctUi::FindDrawingSession(operation.key);
    if (!session || session->identity != operation.identity || session->level_editor.token != operation.token ||
        !session->level_editor.level)
        return;
    auto &editor = session->level_editor;
    editor.busy = false;
    editor.message = message;
    if (selected && still_current())
        editor.level = std::move(candidate);
    if (still_current() && ::IsWindow(operation.window))
        ::PostMessage(operation.window, WM_DSD_LEVEL_AREA_CHANGED, 0, 0);
}
} // namespace Autocad::LevelAreas
