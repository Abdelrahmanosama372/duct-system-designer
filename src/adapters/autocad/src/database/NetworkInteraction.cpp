#include "autocad/database/NetworkInteraction.h"
#include "PersistenceDatabase.h"
#include "acdocman.h"
#include "acstring.h"
#include "application/network_properties.hpp"
#include "application/network_selection.hpp"
#include "autocad/database/DrawingPersistence.h"
#include "autocad/database/Generated3DGeometry.h"
#include "autocad/database/GeneratedGeometry.h"
#include "autocad/database/MultiLevelDrawingReader.h"
#include "autocad/database/PersistentDrawingEntities.h"
#include "autocad/database/VisualizationSelection.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/PropertiesSession.h"
#include "autocad/ui/platform/ObjectArx.h"
#include "dbapserv.h"
#include "dbcolor.h"
#include "dbdynblk.h"
#include "dbents.h"
#include "dbhatch.h"
#include "dbmtext.h"
#include "dbpl.h"
#include "dbsymtb.h"
#include "dbtrans.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using namespace dsd::application;
using dsd::geometry::Point;
constexpr const wchar_t *visualizationLayer = L"Visualization Rectangles";
constexpr const wchar_t *visualizationApp = L"DSD_NETWORK_VIS";

struct Cancelled {};

struct Pending {
    NetworkActions::Action action;
    AcApDocument *document;
    std::optional<NetworkActions::MultiLevelRequest> multi_level;
    std::optional<NetworkActions::GeometryRequest> geometry;
    std::optional<NetworkActions::AnnotationRequest> annotations;
    std::optional<NetworkActions::VisibilityRequest> visibility;
    std::optional<std::string> deletion;
    std::optional<std::wstring> terminal_type;
    std::optional<NetworkActions::Geometry3DRequest> model3d;
    std::optional<dsd::reports::ReportRequest> reports;
    std::optional<NetworkActions::BranchExclusionRequest> branch_exclusion;
};

std::optional<Pending> pending;

struct DisplayedNetwork {
    std::vector<AcDbObjectId> rectangles;
    std::vector<AcDbObjectId> texts;
    std::map<std::string, std::vector<AcDbObjectId>> item_boundaries;
};

std::map<std::string, DisplayedNetwork> displayed;
HWND notificationWindow = nullptr;

class DocumentReactor final : public AcApDocManagerReactor {
public:
    void documentToBeDestroyed(AcApDocument *document) override {
        const auto prefix = std::to_string(reinterpret_cast<std::uintptr_t>(document->database())) + ":";
        Autocad::GeneratedGeometry::ForgetDocument(prefix);
        std::erase_if(displayed, [&](const auto &entry) { return entry.first.starts_with(prefix); });
        // The persistence reactor releases this drawing's session and schedules a
        // refresh after document destruction. Do not query the current drawing here:
        // it may already be another document, or a session released by that reactor.
        if (pending && pending->document == document)
            pending.reset();
    }
};

DocumentReactor documentReactor;

bool is_visualization(const AcDbEntity &entity) {
    resbuf *data = entity.xData(visualizationApp);
    resbuf *level_area = entity.xData(L"DSD_LEVEL_AREA");
    const bool tagged = data != nullptr || level_area != nullptr || Autocad::GeneratedGeometry::IsGenerated(entity);
    if (level_area)
        acutRelRb(level_area);
    if (data)
        acutRelRb(data);
    return tagged;
}

void check(Acad::ErrorStatus status, const char *message) {
    if (status != Acad::eOk)
        throw std::runtime_error(message);
}

struct CloseObject {
    void operator()(AcDbObject *object) const {
        if (!object)
            return;
        if (object->objectId().isNull())
            delete object;
        else
            object->close();
    }
};
template <class T> using Object = std::unique_ptr<T, CloseObject>;

template <class T> Object<T> open(AcDbObjectId id, AcDb::OpenMode mode = AcDb::kForRead) {
    T *object = nullptr;
    check(acdbOpenObject(object, id, mode), "Could not open a drawing object");
    return Object<T>{object};
}

std::string ascii(const wchar_t *value) {
    std::string result;
    while (*value)
        result.push_back(static_cast<char>(*value++));
    return result;
}

std::wstring wide(const std::string &value) {
    return {value.begin(), value.end()};
}

std::string handle(const AcDbObject &object) {
    AcDbHandle value;
    object.getAcDbHandle(value);
    wchar_t text[32] = {};
    value.getIntoAsciiBuffer(text);
    return ascii(text);
}

std::wstring layer_name(const AcDbEntity &entity) {
    auto record = open<AcDbLayerTableRecord>(entity.layerId());
    AcString name;
    check(record->getName(name), "Could not read source layer");
    return name.kACharPtr();
}

std::wstring original_name(const AcDbBlockReference &block) {
    AcDbDynBlockReference dynamic(block.objectId());
    auto definition = dynamic.dynamicBlockTableRecord();
    if (definition.isNull())
        definition = block.blockTableRecord();
    auto record = open<AcDbBlockTableRecord>(definition);
    AcString name;
    check(record->getName(name), "Could not read original block name");
    return name.kACharPtr();
}

double millimetres_per_unit(AcDbDatabase &database) {
    // INSUNITS values: unitless, inches, feet, millimetres, centimetres, metres.
    switch (static_cast<int>(database.insunits())) {
    case 0:
    case 4:
        return 1;
    case 1:
        return 25.4;
    case 2:
        return 304.8;
    case 5:
        return 10;
    case 6:
        return 1000;
    default:
        throw std::invalid_argument("Use millimetres, centimetres, metres, inches, "
                                    "feet, or unitless drawing units");
    }
}

Point point(const AcGePoint3d &value, double scale) {
    return {value.x * scale, value.y * scale};
}

std::optional<SourcePath> read_path(const AcDbEntity &entity, double scale) {
    SourcePath result;
    result.source_id = handle(entity);
    result.layer = layer_name(entity);
    if (const auto *line = AcDbLine::cast(&entity)) {
        result.vertices = {point(line->startPoint(), scale), point(line->endPoint(), scale)};
    } else if (const auto *poly = AcDbPolyline::cast(&entity)) {
        result.closed = poly->isClosed();
        for (unsigned i = 0; i < poly->numVerts(); ++i) {
            AcGePoint3d vertex;
            check(poly->getPointAt(i, vertex), "Could not read polyline vertex");
            result.vertices.push_back(point(vertex, scale));
            if (i + 1 < poly->numVerts() || result.closed) {
                double bulge = 0;
                check(poly->getBulgeAt(i, bulge), "Could not read polyline bulge");
                result.has_curves = result.has_curves || std::abs(bulge) > 1e-12;
            }
        }
    } else if (const auto *poly = AcDb2dPolyline::cast(&entity)) {
        result.closed = poly->isClosed();
        result.has_curves = poly->polyType() != AcDb::k2dSimplePoly;
        std::unique_ptr<AcDbObjectIterator> iterator{poly->vertexIterator()};
        std::vector<double> bulges;
        for (; !iterator->done(); iterator->step()) {
            auto vertex = open<AcDb2dVertex>(iterator->objectId());
            result.vertices.push_back(point(poly->vertexPosition(*vertex), scale));
            bulges.push_back(vertex->bulge());
        }
        for (std::size_t i = 0; i < bulges.size(); ++i)
            if (i + 1 < bulges.size() || result.closed)
                result.has_curves = result.has_curves || std::abs(bulges[i]) > 1e-12;
    } else if (const auto *poly = AcDb3dPolyline::cast(&entity)) {
        result.closed = poly->isClosed();
        result.has_curves = poly->polyType() != AcDb::k3dSimplePoly;
        std::unique_ptr<AcDbObjectIterator> iterator{poly->vertexIterator()};
        for (; !iterator->done(); iterator->step()) {
            auto vertex = open<AcDb3dPolylineVertex>(iterator->objectId());
            result.vertices.push_back(point(vertex->position(), scale));
        }
    } else
        return std::nullopt;
    return result;
}

std::string document_key(AcDbDatabase &database, AcDbObjectId space) {
    auto record = open<AcDbBlockTableRecord>(space);
    return std::to_string(reinterpret_cast<std::uintptr_t>(&database)) + ":" + handle(*record);
}

AcDbObjectId select(const wchar_t *prompt, AcGePoint3d *selectionPoint = nullptr) {
    // This runs in the queued AutoCAD command, after the button click has returned.
    // Activate the drawing view before entering AutoCAD's native selection loop.
    auto *view = acedGetAcadDwgView();
    if (!view || !::IsWindow(view->GetSafeHwnd()))
        throw std::runtime_error("The drawing view is unavailable; repeat the selection");
    view->SetFocus();
    ads_name name;
    ads_point picked;
    if (acedEntSel(prompt, name, picked) != RTNORM)
        throw Cancelled{};
    if (selectionPoint) {
        ads_point world;
        resbuf ucs{}, wcs{};
        ucs.restype = wcs.restype = RTSHORT;
        ucs.resval.rint = 1;
        wcs.resval.rint = 0;
        if (acedTrans(picked, &ucs, &wcs, 0, world) != RTNORM)
            throw std::runtime_error("Could not convert the root selection point to drawing coordinates");
        *selectionPoint = AcGePoint3d{world[0], world[1], world[2]};
    }
    AcDbObjectId id;
    check(acdbGetObjectId(id, name), "Could not identify selected entity");
    return id;
}

struct Snapshot {
    std::vector<SourcePath> paths;
    std::vector<dsd::geometry::Block> blocks;
};

Snapshot snapshot(AcDbObjectId space, double scale, const DuctNetwork &draft) {
    Snapshot result;
    auto record = open<AcDbBlockTableRecord>(space);
    AcDbBlockTableRecordIterator *rawIterator = nullptr;
    check(record->newIterator(rawIterator), "Could not enumerate drawing entities");
    std::unique_ptr<AcDbBlockTableRecordIterator> iterator{rawIterator};
    for (; !iterator->done(); iterator->step()) {
        AcDbObjectId id;
        check(iterator->getEntityId(id), "Could not read entity identifier");
        auto entity = open<AcDbEntity>(id);
        if (layer_name(*entity) == visualizationLayer || is_visualization(*entity))
            continue;
        if (const auto *block = AcDbBlockReference::cast(entity.get())) {
            if (!draft.multi_level && draft.air_terminal_block_names.empty() && !draft.damper_block_name)
                continue;
            const auto name = original_name(*block);
            const bool level_match =
                draft.multi_level &&
                std::any_of(draft.multi_level->levels.begin(), draft.multi_level->levels.end(), [&](const auto &l) {
                    return std::find(l.air_terminal_block_names.begin(), l.air_terminal_block_names.end(), name) !=
                               l.air_terminal_block_names.end() ||
                           (l.damper_block_name && *l.damper_block_name == name);
                });
            if (!level_match && !matches_air_terminal(draft, name) &&
                (!draft.damper_block_name || name != *draft.damper_block_name))
                continue;
            AcDbExtents bounds;
            check(block->getGeomExtents(bounds), "A matching block has no usable drawing bounds");
            result.blocks.push_back({handle(*block),
                                     name,
                                     point(block->position(), scale),
                                     {point(bounds.minPoint(), scale), point(bounds.maxPoint(), scale)},
                                     block->rotation()});
        } else if (const auto path = read_path(*entity, scale))
            result.paths.push_back(*path);
    }
    return result;
}

AcDbObjectId ensure_layer(AcDbDatabase &database) {
    AcDbLayerTable *raw = nullptr;
    check(database.getLayerTable(raw, AcDb::kForWrite), "Could not open drawing layers");
    Object<AcDbLayerTable> table{raw};
    AcDbObjectId id;
    if (table->has(visualizationLayer)) {
        check(table->getAt(visualizationLayer, id), "Could not read visualization layer");
        auto layer = open<AcDbLayerTableRecord>(id);
        if (layer->isLocked() || layer->isFrozen() || layer->isOff())
            throw std::runtime_error("Unlock, thaw, and turn on the Visualization "
                                     "Rectangles layer before refreshing");
    } else {
        Object<AcDbLayerTableRecord> layer{new AcDbLayerTableRecord};
        check(layer->setName(visualizationLayer), "Could not name visualization layer");
        check(table->add(id, layer.get()), "Could not create visualization layer");
    }
    return id;
}

void ensure_regapp(AcDbDatabase &database) {
    AcDbRegAppTable *raw = nullptr;
    check(database.getRegAppTable(raw, AcDb::kForWrite), "Could not open drawing application registry");
    Object<AcDbRegAppTable> table{raw};
    if (!table->has(visualizationApp)) {
        Object<AcDbRegAppTableRecord> record{new AcDbRegAppTableRecord};
        check(record->setName(visualizationApp), "Could not name visualization registry");
        AcDbObjectId id;
        check(table->add(id, record.get()), "Could not create visualization registry");
    }
}

template <class Visual> void tag(AcDbEntity &entity, const DuctNetwork &network, const Visual &rectangle) {
    const auto networkId = wide(network.id), visualId = wide(rectangle.id), itemId = wide(rectangle.item_id);
    const wchar_t *type = rectangle.type == NetworkItemType::Segment       ? L"segment"
                          : rectangle.type == NetworkItemType::AirTerminal ? L"air_terminal"
                                                                           : L"damper";
    resbuf *data = acutBuildList(1001, visualizationApp, 1000, networkId.c_str(), 1000, visualId.c_str(), 1000,
                                 itemId.c_str(), 1000, type, 0);
    if (!data)
        throw std::bad_alloc{};
    const auto status = entity.setXData(data);
    acutRelRb(data);
    check(status, "Could not attach visualization identity");
}

void erase(const std::vector<AcDbObjectId> &ids) {
    // Each pair is boundary then associative hatch. Remove the hatch first.
    for (auto item = ids.rbegin(); item != ids.rend(); ++item) {
        const auto &id = *item;
        if (!id.isNull() && id.isValid() && !id.isErased()) {
            auto entity = open<AcDbEntity>(id, AcDb::kForWrite);
            check(entity->erase(), "Could not replace a previous visualization");
        }
    }
}

std::wstring text_contents(const VisualizationText &text) {
    // Center every paragraph, rather than just centering the overall text box.
    std::wstring contents = L"\\pxqc;";
    for (std::size_t i = 0; i < text.lines.size(); ++i) {
        if (i)
            contents += L"\\P";
        for (const auto character : wide(text.lines[i])) {
            if (character == L'\\' || character == L'{' || character == L'}')
                contents += L'\\';
            contents += character;
        }
    }
    return contents;
}

void append_texts(AcDbDatabase &database, AcDbBlockTableRecord &owner, AcDbObjectId layer, double scale,
                  const DuctNetwork &network, const NetworkDraft &form, std::vector<AcDbObjectId> &created) {
    const auto texts =
        DuctUi::Application().create_visualization_texts(network, {form.flow, form.dimensions, form.bod});
    created.reserve(texts.size());
    for (const auto &item : texts) {
        Object<AcDbMText> text{new AcDbMText};
        text->setDatabaseDefaults(&database);
        check(text->setLayer(layer), "Could not set visualization text layer");
        check(text->setColorIndex(network.color_index), "Could not set visualization text color");
        check(text->setNormal({0, 0, 1}), "Could not set visualization text plane");
        // Use a WCS direction so a rotated UCS cannot change the XY layout.
        check(text->setDirection({std::cos(item.rotation), std::sin(item.rotation), 0}),
              "Could not set visualization text direction");
        check(text->setAttachment(AcDbMText::kBottomCenter), "Could not center visualization text");
        check(text->setTextHeight(item.height_mm / scale), "Could not set visualization text height");
        check(text->setWidth(0), "Could not disable visualization text wrapping");
        check(text->setLocation({item.bottom_center.x / scale, item.bottom_center.y / scale, 0}),
              "Could not position visualization text");
        const auto contents = text_contents(item);
        text->setContents(contents.c_str());
        AcDbObjectId id;
        check(owner.appendAcDbEntity(id, text.get()), "Could not add visualization text");
        created.push_back(id);
        tag(*text, network, item);
    }
}

void set_visualization_hatch_pattern(AcDbHatch &hatch, bool configured) {
    // Use the normal, dimensionless hatch scale in every drawing unit.
    // Reapply the pattern after its scale changes so AutoCAD rebuilds its lines.
    check(hatch.setPatternScale(1.0), "Could not set visualization hatch scale");
    check(hatch.setPattern(AcDbHatch::kPreDefined, configured ? L"ANSI31" : L"SOLID"),
          "Could not set visualization hatch pattern");
}

void refresh_hatch_patterns(const DuctNetwork &network) {
    const auto found = displayed.find(network.document_key + ":" + network.id);
    if (found == displayed.end())
        return;
    std::map<std::wstring, const VisualizationRectangle *> rectangles;
    for (const auto &rectangle : network.segmented_lines_vis_rectangles)
        rectangles.emplace(wide(rectangle.id), &rectangle);
    for (const auto &rectangle : network.air_terminals_blocks_vis_rectangles)
        rectangles.emplace(wide(rectangle.id), &rectangle);
    const auto network_id = wide(network.id);
    for (const auto id : found->second.rectangles) {
        if (id.isNull() || id.isErased())
            continue;
        const auto identity = Autocad::Network::ResolveVisualization(id);
        if (!identity || identity->network_id != network_id)
            continue;
        const auto rectangle = rectangles.find(identity->visualization_id);
        if (rectangle == rectangles.end())
            continue;
        auto entity = open<AcDbEntity>(id);
        const auto *hatch = AcDbHatch::cast(entity.get());
        if (!hatch)
            continue;
        const auto &visual = *rectangle->second;
        const bool configured =
            has_configured_visualization_properties(visual.type, visual.metadata, network.flow_source);
        if (std::wstring_view(hatch->patternName()) == (configured ? L"ANSI31" : L"SOLID") &&
            hatch->patternScale() == 1.0)
            continue;
        entity.reset();
        auto writable = open<AcDbHatch>(id, AcDb::kForWrite);
        set_visualization_hatch_pattern(*writable, configured);
        check(writable->evaluateHatch(true), "Could not refresh visualization hatch");
    }
}

void render_labels(AcDbDatabase &database, AcDbObjectId space, double scale, const DuctNetwork &network,
                   const NetworkDraft &form) {
    const auto layer = ensure_layer(database);
    refresh_hatch_patterns(network);
    ensure_regapp(database);
    auto owner = open<AcDbBlockTableRecord>(space, AcDb::kForWrite);
    auto &previous = displayed[network.document_key + ":" + network.id].texts;
    std::vector<AcDbObjectId> created;
    try {
        append_texts(database, *owner, layer, scale, network, form, created);
        erase(previous);
        previous.swap(created);
    } catch (...) {
        try {
            erase(created);
        } catch (...) {
        }
        throw;
    }
}

void render(AcDbDatabase &database, AcDbObjectId space, double scale, const DuctNetwork &network,
            const NetworkDraft &form) {
    const auto layer = ensure_layer(database);
    ensure_regapp(database);
    auto owner = open<AcDbBlockTableRecord>(space, AcDb::kForWrite);
    auto &previous = displayed[network.document_key + ":" + network.id];
    DisplayedNetwork created;
    created.rectangles.reserve(2 * (network.segmented_lines_vis_rectangles.size() +
                                    network.air_terminals_blocks_vis_rectangles.size() +
                                    network.damper_blocks_vis_rectangles.size()));
    const auto append = [&](const VisualizationRectangle &rectangle) {
        Object<AcDbPolyline> boundary{new AcDbPolyline(4)};
        boundary->setDatabaseDefaults(&database);
        check(boundary->setLayer(layer), "Could not set visualization layer");
        check(boundary->setColorIndex(network.color_index), "Could not set visualization color");
        boundary->setElevation(0.0);
        check(boundary->setVisibility(form.visualizationVisible ? AcDb::kVisible : AcDb::kInvisible),
              "Could not set visualization boundary visibility");
        AcCmTransparency transparency;
        transparency.setAlpha(128);
        check(boundary->setTransparency(transparency), "Could not set visualization transparency");
        for (unsigned i = 0; i < 4; ++i)
            check(boundary->addVertexAt(i, {rectangle.corners[i].x / scale, rectangle.corners[i].y / scale}),
                  "Could not build visualization boundary");
        boundary->setClosed(Adesk::kTrue);
        AcDbObjectId boundaryId;
        check(owner->appendAcDbEntity(boundaryId, boundary.get()), "Could not add visualization boundary");
        created.rectangles.push_back(boundaryId);
        created.item_boundaries[rectangle.item_id].push_back(boundaryId);
        tag(*boundary, network, rectangle);
        boundary.reset();
        Object<AcDbHatch> hatch{new AcDbHatch};
        hatch->setDatabaseDefaults(&database);
        check(hatch->setLayer(layer), "Could not set hatch layer");
        check(hatch->setVisibility(form.visualizationVisible ? AcDb::kVisible : AcDb::kInvisible),
              "Could not set visualization hatch visibility");
        check(hatch->setColorIndex(network.color_index), "Could not set hatch color");
        check(hatch->setTransparency(transparency), "Could not set hatch transparency");
        check(hatch->setElevation(0.0), "Could not set hatch elevation");
        set_visualization_hatch_pattern(
            *hatch, has_configured_visualization_properties(rectangle.type, rectangle.metadata, network.flow_source));
        check(hatch->setAssociative(true), "Could not set hatch boundary association");
        AcDbObjectId hatchId;
        check(owner->appendAcDbEntity(hatchId, hatch.get()), "Could not add visualization hatch");
        created.rectangles.push_back(hatchId);
        AcDbObjectIdArray loop;
        loop.append(boundaryId);
        check(hatch->appendLoop(AcDbHatch::kExternal, loop), "Could not set hatch boundary");
        check(hatch->evaluateHatch(true), "Could not evaluate visualization hatch");
        tag(*hatch, network, rectangle);
    };
    try {
        if (form.segments)
            for (const auto &rectangle : network.segmented_lines_vis_rectangles)
                append(rectangle);
        for (const auto &rectangle : network.air_terminals_blocks_vis_rectangles)
            append(rectangle);
        for (const auto &rectangle : network.damper_blocks_vis_rectangles)
            append(rectangle);
        append_texts(database, *owner, layer, scale, network, form, created.texts);
        erase(previous.texts);
        erase(previous.rectangles);
        previous.rectangles.swap(created.rectangles);
        previous.item_boundaries.swap(created.item_boundaries);
        previous.texts.swap(created.texts);
    } catch (...) {
        try {
            erase(created.texts);
            erase(created.rectangles);
        } catch (...) {
        }
        throw;
    }
}

void set_rectangle_visibility(AcDbDatabase &database, const DuctNetwork &network, bool visible) {
    const auto found = displayed.find(network.document_key + ":" + network.id);
    if (found == displayed.end())
        throw std::runtime_error("No visualization is available for this network in the active drawing");
    auto *manager = database.transactionManager();
    if (!manager->startTransaction())
        throw std::runtime_error("Could not start visualization visibility update");
    try {
        for (const auto id : found->second.rectangles) {
            if (id.isNull() || !id.isValid() || id.isErased())
                continue;
            AcDbObject *object = nullptr;
            check(manager->getObject(object, id, AcDb::kForWrite), "Could not access visualization rectangle");
            auto *entity = AcDbEntity::cast(object);
            if (!entity)
                throw std::runtime_error("Unexpected visualization entity");
            check(entity->setVisibility(visible ? AcDb::kVisible : AcDb::kInvisible),
                  "Could not change visualization visibility");
        }
        check(manager->endTransaction(), "Could not commit visualization visibility");
    } catch (...) {
        manager->abortTransaction();
        throw;
    }
}

bool request(NetworkActions::Action action, HWND window) {
    auto &session = NetworkSession::Current();
    if (pending || session.busy) {
        session.message = L"Finish the current network selection first.";
        return false;
    }
    auto *document = acDocManager->mdiActiveDocument();
    if (!document) {
        session.message = L"Open a drawing before selecting network geometry.";
        return false;
    }
    pending = Pending{action, document};
    if (::IsWindow(window))
        notificationWindow = window;
    session.busy = true;
    session.message =
        action == NetworkActions::Action::RegisterNetwork ? L"Registering network..."
        : action == NetworkActions::Action::RefreshLabels || action == NetworkActions::Action::FinishPropertyApply
            ? L"Refreshing visualization text..."
            : L"Select the requested source entity in the drawing.";
    NetworkSession::Notify();
    const auto status = acDocManager->sendStringToExecute(document, L"_DSD_NETWORK_ACTION ", true, false, false);
    if (status != Acad::eOk) {
        pending.reset();
        session.busy = false;
        session.message = L"Could not start the drawing update.";
        if (action == NetworkActions::Action::FinishPropertyApply)
            Autocad::VisualizationSelection::CompleteEdit();
        NetworkSession::Notify();
        return false;
    }
    return true;
}

bool request_multi_level(const NetworkActions::MultiLevelRequest &options, HWND window) {
    if (!request(NetworkActions::Action::MultiLevelEdit, window))
        return false;
    pending->multi_level = options;
    return true;
}

std::vector<LevelBoundary> level_boundaries(AcDbDatabase &database, double scale) {
    const auto &project = DuctUi::Application().project_information();
    if (!project)
        throw std::invalid_argument("Save project building levels first");
    return Autocad::MultiLevelDrawingReader{}.ReadLevels(database, project->building_levels, scale);
}

void edit_multi_level(DuctNetwork &draft, const NetworkActions::MultiLevelRequest &options, AcDbObjectId space,
                      double scale, const std::vector<LevelBoundary> &boundaries) {
    using Kind = NetworkActions::MultiLevelRequest::Kind;
    if (!draft.multi_level || !draft.root)
        throw std::invalid_argument("Select a multi-level root first");
    auto &definition = *draft.multi_level;
    const auto riser = std::find_if(definition.risers.begin(), definition.risers.end(),
                                    [&](const auto &r) { return r.id == options.riser_id; });
    if (options.kind == Kind::AddRiser) {
        std::size_t number = 1;
        while (std::any_of(definition.risers.begin(), definition.risers.end(),
                           [&](const auto &r) { return r.id == network_item_id("R", number); }))
            ++number;
        definition.risers.push_back({network_item_id("R", number), {}, {}});
        return;
    }
    if (options.kind == Kind::PickTerminal || options.kind == Kind::PickDamper) {
        auto selected = open<AcDbEntity>(select(L"\nSelect a block reference on this level: "));
        const auto *block = AcDbBlockReference::cast(selected.get());
        if (!block || selected->ownerId() != space || is_visualization(*selected))
            throw std::invalid_argument("Select an original block in the current drawing space");
        const auto &level =
            find_level(boundaries, point(block->position(), scale), draft.options.connection_tolerance_mm);
        if (level.level.id != options.level_id)
            throw std::invalid_argument("The block belongs to another building level");
        auto found = std::find_if(definition.levels.begin(), definition.levels.end(),
                                  [&](const auto &l) { return l.level_id == options.level_id; });
        if (found == definition.levels.end()) {
            definition.levels.push_back({options.level_id, {}, {}, {}, level.level.elevation_mm});
            found = std::prev(definition.levels.end());
        }
        const auto name = original_name(*block);
        if (options.kind == Kind::PickDamper)
            found->damper_block_name = name;
        else if (std::find(found->air_terminal_block_names.begin(), found->air_terminal_block_names.end(), name) ==
                 found->air_terminal_block_names.end())
            found->air_terminal_block_names.push_back(name);
        return;
    }
    if (riser == definition.risers.end())
        throw std::invalid_argument("Riser no longer exists");
    if (options.kind == Kind::RemoveRiser) {
        definition.risers.erase(riser);
        return;
    }
    const auto previous = std::find_if(riser->connections.begin(), riser->connections.end(),
                                       [&](const auto &c) { return c.id == options.connection_id; });
    if (options.kind == Kind::RemoveConnection) {
        if (previous == riser->connections.end())
            throw std::invalid_argument("Connection no longer exists");
        riser->connections.erase(previous);
        return;
    }
    auto selected = open<AcDbEntity>(select(L"\nSelect a closed rectangular riser indicator: "));
    if (selected->ownerId() != space || is_visualization(*selected))
        throw std::invalid_argument("Select an original indicator in the current drawing space");
    const auto path = read_path(*selected, scale);
    if (!path)
        throw std::invalid_argument("Select a closed rectangular polyline");
    auto outline = connection_rectangle(*path);
    const auto &level = find_level(boundaries, rectangle_center(outline), draft.options.connection_tolerance_mm);
    for (const auto &r : definition.risers)
        for (const auto &c : r.connections) {
            if (c.id == options.connection_id)
                continue;
            if (c.source_handle == path->source_id)
                throw std::invalid_argument("This indicator is already assigned");
            if (r.id == riser->id && c.level_id == level.level.id)
                throw std::invalid_argument("A riser supports one connection per level");
        }
    std::set<std::string> ids;
    for (const auto &r : definition.risers)
        for (const auto &c : r.connections)
            ids.insert(c.id);
    std::size_t number = 1;
    while (ids.contains(network_item_id("C", number)))
        ++number;
    RiserConnection connection{network_item_id("C", number), level.level.id, path->source_id, outline};
    if (options.kind == Kind::ReplaceConnection) {
        if (previous == riser->connections.end())
            throw std::invalid_argument("Connection no longer exists");
        connection.id = previous->id;
        *previous = std::move(connection);
    } else
        riser->connections.push_back(std::move(connection));
}

std::vector<std::wstring> drawing_layers() {
    auto *document = acDocManager->mdiActiveDocument();
    if (!document)
        return {};
    auto table = open<AcDbLayerTable>(document->database()->layerTableId());
    AcDbLayerTableIterator *raw = nullptr;
    check(table->newIterator(raw), "Could not enumerate drawing layers");
    std::unique_ptr<AcDbLayerTableIterator> iterator{raw};
    std::vector<std::wstring> layers;
    for (; !iterator->done(); iterator->step()) {
        AcDbObjectId id;
        check(iterator->getRecordId(id), "Could not read drawing layer ID");
        auto record = open<AcDbLayerTableRecord>(id);
        AcString name;
        check(record->getName(name), "Could not read drawing layer name");
        layers.emplace_back(name.kACharPtr());
    }
    return layers;
}

std::vector<std::wstring> drawing_text_styles() {
    auto *document = acDocManager->mdiActiveDocument();
    if (!document)
        return {};
    auto table = open<AcDbTextStyleTable>(document->database()->textStyleTableId());
    AcDbTextStyleTableIterator *raw = nullptr;
    check(table->newIterator(raw), "Could not enumerate drawing text styles");
    std::unique_ptr<AcDbTextStyleTableIterator> iterator{raw};
    std::vector<std::wstring> styles;
    for (; !iterator->done(); iterator->step()) {
        AcDbObjectId id;
        check(iterator->getRecordId(id), "Could not read drawing text style ID");
        auto record = open<AcDbTextStyleTableRecord>(id);
        AcString name;
        check(record->getName(name), "Could not read drawing text style name");
        styles.emplace_back(name.kACharPtr());
    }
    return styles;
}

bool request_annotations(const NetworkActions::AnnotationRequest &annotations, HWND window) {
    if (!request(annotations.remove ? NetworkActions::Action::RemoveAnnotations
                                    : NetworkActions::Action::GenerateAnnotations,
                 window))
        return false;
    pending->annotations = annotations;
    NetworkSession::Current().message =
        annotations.remove ? L"Removing annotations..." : L"Generating duct annotations...";
    return true;
}

bool request_branch_exclusion(const NetworkActions::BranchExclusionRequest &branch, HWND window) {
    if (!request(NetworkActions::Action::ExcludeBranch, window))
        return false;
    pending->branch_exclusion = branch;
    return true;
}

bool request_reports(const dsd::reports::ReportRequest &reports, HWND window) {
    if (!request(NetworkActions::Action::ExportReports, window))
        return false;
    pending->reports = reports;
    NetworkSession::Current().message = L"Preparing Excel reports...";
    return true;
}

std::filesystem::path report_data_directory() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&request_reports), &module))
        throw std::runtime_error("Could not locate report resources");
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size())
        throw std::runtime_error("Could not locate report resources");
    path.resize(length);
    return std::filesystem::path(path).parent_path() / "data";
}

bool request_3d(const NetworkActions::Geometry3DRequest &model, HWND window) {
    if (!request(NetworkActions::Action::Generate3DGeometry, window))
        return false;
    pending->model3d = model;
    NetworkSession::Current().message = L"Preparing 3D export...";
    return true;
}

bool request_geometry(const NetworkActions::GeometryRequest &geometry, HWND window) {
    if (!request(geometry.remove ? NetworkActions::Action::RemoveGeometry : NetworkActions::Action::GenerateGeometry,
                 window))
        return false;
    pending->geometry = geometry;
    NetworkSession::Current().message =
        geometry.remove ? L"Removing generated geometry..." : L"Generating duct system geometry...";
    return true;
}

bool request_visibility(const NetworkActions::VisibilityRequest &options, HWND window) {
    if (!request(NetworkActions::Action::SetVisualizationVisibility, window))
        return false;
    pending->visibility = options;
    NetworkSession::Current().message =
        options.visible ? L"Showing network visualization..." : L"Hiding network visualization...";
    NetworkSession::Notify();
    return true;
}

bool request_terminal_type_removal(const std::wstring &name, HWND window) {
    if (!request(NetworkActions::Action::RemoveAirTerminalType, window))
        return false;
    pending->terminal_type = name;
    NetworkSession::Current().message = L"Removing terminal type from selection...";
    NetworkSession::Notify();
    return true;
}

bool request_deletion(const std::string &id, HWND window) {
    (void)DuctUi::Application().registered_network_record(id);
    if (!request(NetworkActions::Action::DeleteNetwork, window))
        return false;
    pending->deletion = id;
    NetworkSession::Current().message = L"Deleting network...";
    NetworkSession::Notify();
    return true;
}
} // namespace

void Autocad::Network::Initialize(void *app_id) {
    Autocad::VisualizationSelection::Initialize(app_id);
    acDocManager->addReactor(&documentReactor);
    NetworkActions::SetHandler(request);
    NetworkActions::SetMultiLevelHandler(request_multi_level);
    NetworkActions::SetGeometryHandler(request_geometry);
    NetworkActions::SetGeometry3DHandler(request_3d);
    NetworkActions::SetReportExportHandler(request_reports);
    NetworkActions::SetBranchExclusionHandler(request_branch_exclusion);
    NetworkActions::SetVisibilityHandler(request_visibility);
    NetworkActions::SetLayerProvider(drawing_layers);
    NetworkActions::SetTextStyleProvider(drawing_text_styles);
    NetworkActions::SetAnnotationHandler(request_annotations);
    NetworkActions::SetDeletionHandler(request_deletion);
    NetworkActions::SetTerminalTypeRemovalHandler(request_terminal_type_removal);
}

void Autocad::Network::Shutdown() {
    Autocad::VisualizationSelection::Shutdown();
    NetworkActions::SetHandler(nullptr);
    NetworkActions::SetMultiLevelHandler(nullptr);
    NetworkActions::SetGeometryHandler(nullptr);
    NetworkActions::SetGeometry3DHandler(nullptr);
    NetworkActions::SetReportExportHandler(nullptr);
    NetworkActions::SetBranchExclusionHandler(nullptr);
    NetworkActions::SetVisibilityHandler(nullptr);
    NetworkActions::SetLayerProvider(nullptr);
    NetworkActions::SetTextStyleProvider(nullptr);
    NetworkActions::SetAnnotationHandler(nullptr);
    NetworkActions::SetDeletionHandler(nullptr);
    NetworkActions::SetTerminalTypeRemovalHandler(nullptr);
    Autocad::GeneratedGeometry::Clear();
    acDocManager->removeReactor(&documentReactor);
    pending.reset();
    displayed.clear();
    notificationWindow = nullptr;
    NetworkSession::Current().busy = false;
}

void Autocad::Network::ExecutePendingAction() {
    if (!pending)
        return;
    const auto operation = *pending;
    pending.reset();
    auto &session = NetworkSession::Current();
    try {
        auto *document = acDocManager->mdiActiveDocument();
        if (!document || document != operation.document)
            throw std::runtime_error("The active drawing changed; repeat the selection");
        auto *database = document->database();
        if (operation.reports) {
            for (const auto &id : operation.reports->network_ids)
                Autocad::Persistence::RequireConsistentSources(id);
            const auto result = dsd::reports::ReportManager{report_data_directory()}.export_reports(
                DuctUi::Application(), *operation.reports);
            session.busy = false;
            CString message;
            message.Format(L"Exported %zu Excel workbook(s).", result.files.size());
            if (!result.notes.empty())
                message += L" " + CString(result.notes.front().c_str());
            session.message = message;
            if (::IsWindow(notificationWindow)) {
                NetworkActions::ReportExportCompletion completion{true, message};
                ::SendMessage(notificationWindow, NetworkActions::ReportExportCompletedMessage, 0,
                              reinterpret_cast<LPARAM>(&completion));
            }
            return;
        }
        if (operation.model3d) {
            auto &application = DuctUi::Application();
            for (const auto &id : operation.model3d->network_ids)
                Autocad::Persistence::RequireConsistentSources(id);
            auto model = application.prepare_3d_export(operation.model3d->network_ids, operation.model3d->content);
            // No session references may be used after switching the active drawing.
            session.busy = false;
            Autocad::Generated3DGeometry::Export(model, notificationWindow);
            return;
        }
        if (operation.deletion) {
            NetworkSession::DeleteRegistered(*operation.deletion);
            session.busy = false;
            acedUpdateDisplay();
            NetworkSession::Notify(true);
            return;
        }
        if (operation.action == NetworkActions::Action::RegisterNetwork) {
            if (!session.network ||
                session.network->document_key != document_key(*database, database->currentSpaceId()))
                throw std::runtime_error("Activate the draft's source drawing and layout before registering");
            // The command queue owns this operation now; recheck the analysis gate
            // before committing the current draft in AutoCAD's command context.
            session.busy = false;
            NetworkSession::RegisterCurrent();
            NetworkSession::Notify(true);
            return;
        }
        const auto space = database->currentSpaceId();
        const double scale = millimetres_per_unit(*database);
        const auto key = document_key(*database, space);
        if (operation.annotations) {
            const auto &options = *operation.annotations;
            auto &application = DuctUi::Application();
            if (!options.remove)
                Autocad::Persistence::RequireConsistentSources(options.network_id);
            const auto &network = application.registered_network(options.network_id);
            if (network.document_key != key)
                throw std::invalid_argument(
                    "Activate the network's source drawing and layout before generating annotations");
            NetworkActions::CommitDrawingChange([&] {
                Autocad::Persistence::ForgetOutputs(network.id, dsd::application::persistence::OutputGroup::Annotation);
                if (options.remove) {
                    Autocad::GeneratedGeometry::RemoveAnnotations(*database, network);
                    application.clear_network_annotations(network.id);
                    session.message = L"Annotations removed. Duct geometry retained.";
                } else {
                    auto result = application.prepare_network_annotations(network.id, options.settings);
                    Autocad::GeneratedGeometry::ReplaceAnnotations(*database, space, scale, network, result);
                    application.commit_network_annotations(std::move(result));
                    session.message = L"Duct annotations generated.";
                }
            });
            session.busy = false;
            NetworkSession::Notify();
            return;
        }
        if (operation.visibility) {
            const auto &options = *operation.visibility;
            const auto &network = DuctUi::Application().registered_network(options.network_id);
            if (network.document_key != key)
                throw std::invalid_argument(
                    "Activate the network's source drawing and layout to change its visibility");
            auto &records = NetworkSession::Drafts();
            auto record = std::find_if(records.begin(), records.end(), [&](const auto &form) {
                return network_item_id("NET", static_cast<std::size_t>(form.id)) == options.network_id;
            });
            if (record == records.end())
                throw std::invalid_argument("Registered network not found");
            NetworkActions::CommitDrawingChange([&] {
                set_rectangle_visibility(*database, network, options.visible);
                record->visualizationVisible = options.visible;
                if (session.network && session.network->id == network.id)
                    session.form.visualizationVisible = options.visible;
            });
            session.busy = false;
            session.message = options.visible ? L"Network visualization shown." : L"Network visualization hidden.";
            acedUpdateDisplay();
            NetworkSession::Notify();
            return;
        }
        if (operation.geometry) {
            const auto &options = *operation.geometry;
            auto &application = DuctUi::Application();
            if (!options.remove)
                Autocad::Persistence::RequireConsistentSources(options.network_id);
            const auto &network = application.registered_network(options.network_id);
            if (network.document_key != key)
                throw std::invalid_argument(
                    "Activate the network's source drawing and layout before generating geometry");
            NetworkActions::CommitDrawingChange([&] {
                Autocad::Persistence::ForgetOutputs(network.id, dsd::application::persistence::OutputGroup::Geometry);
                Autocad::Persistence::ForgetOutputs(network.id, dsd::application::persistence::OutputGroup::Annotation);
                if (options.remove) {
                    Autocad::GeneratedGeometry::Remove(*database, network);
                    application.clear_network_generation(network.id);
                    session.message = L"Generated geometry removed.";
                } else {
                    auto result = application.prepare_network_generation(
                        network.id,
                        {options.takeoff_length_mm, options.reducer_length_mm, options.elbow_inside_radius_ratio});
                    Autocad::GeneratedGeometry::Replace(*database, space, scale, network, result, options);
                    application.commit_network_generation(std::move(result));
                    application.set_geometry_output_settings(
                        network.id,
                        {options.representation == NetworkActions::GeometryRepresentation::OutlineWithCenterlines,
                         options.duct_layer, options.centerline_layer, options.takeoff_length_mm,
                         options.reducer_length_mm, options.elbow_inside_radius_ratio});
                    session.message = L"Duct system sized and geometry generated.";
                }
            });
            session.busy = false;
            NetworkSession::Notify();
            return;
        }
        if (operation.multi_level && operation.multi_level->kind == NetworkActions::MultiLevelRequest::Kind::SetScope) {
            const bool multi = operation.multi_level->multi;
            if (multi)
                (void)level_boundaries(*database, scale);
            if (session.network && !session.network->document_key.empty()) {
                auto found = displayed.find(session.network->document_key + ":" + session.network->id);
                if (found != displayed.end()) {
                    erase(found->second.texts);
                    erase(found->second.rectangles);
                    displayed.erase(found);
                }
            }
            NetworkSession::ResetDraft();
            if (multi) {
                session.network = std::make_unique<DuctNetwork>();
                session.network->multi_level = MultiLevelDefinition{};
            }
            session.message = L"Select a root to define the network.";
            NetworkSession::Notify(true);
            return;
        }
        if (session.network && !session.network->document_key.empty() && session.network->document_key != key)
            throw std::runtime_error("Reset the draft before selecting geometry in "
                                     "another drawing or layout");
        if (operation.action == NetworkActions::Action::RefreshLabels ||
            operation.action == NetworkActions::Action::FinishPropertyApply) {
            if (!session.network)
                throw std::invalid_argument("Select a root before displaying labels");
            render_labels(*database, space, scale, *session.network, session.form);
            session.busy = false;
            session.message = L"Visualization text refreshed.";
            if (operation.action == NetworkActions::Action::FinishPropertyApply)
                Autocad::VisualizationSelection::CompleteEdit();
            NetworkSession::Notify();
            return;
        }
        if (operation.branch_exclusion) {
            const auto &target = *operation.branch_exclusion;
            if (!session.network || session.network->document_key != key || session.network->id != target.network_id)
                throw std::invalid_argument("Select a duct from the current draft in its source layout");
            auto &application = DuctUi::Application();
            const auto branch = application.describe_network_branch(*session.network, target.segment_id);
            CString prompt;
            prompt.Format(L"Exclude %hs and its downstream branch?\n\nDucts: %zu\nAir terminals: "
                          L"%zu\nDampers: %zu\n\nOriginal drawing lines and blocks will be kept.",
                          target.segment_id.c_str(), branch.duct_ids.size(), branch.air_terminal_ids.size(),
                          branch.damper_ids.size());
            if (::MessageBoxW(acedGetAcadFrame()->GetSafeHwnd(), prompt, L"Exclude Branch",
                              MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
                session.busy = false;
                session.message = L"Branch exclusion cancelled.";
                NetworkSession::Notify();
                return;
            }
            auto updated =
                std::make_unique<DuctNetwork>(application.exclude_network_branch(*session.network, target.segment_id));
            render(*database, space, scale, *updated, session.form);
            session.network = std::move(updated);
            PropertiesSession::Clear();
            session.form.segmentCount.Format(L"%zu", session.network->segmented_lines_infos.size());

            NetworkSession::InvalidateAnalysis();
            session.message = L"Branch excluded. Analyze the network before registering.";
            session.busy = false;
            Autocad::VisualizationSelection::CompleteEdit();
            NetworkSession::Notify();
            return;
        }
        DuctNetwork draft = session.network ? *session.network : DuctNetwork{};
        if (draft.id.empty()) {
            draft.id = network_item_id("NET", NetworkSession::NextId());
            draft.color_index =
                NetworkColorPool[(static_cast<std::size_t>(NetworkSession::NextId()) - 1) % NetworkColorPool.size()];
        }
        draft.document_key = key;
        draft.flow_source = session.form.flowSource;
        std::vector<LevelBoundary> boundaries;
        if (draft.multi_level)
            boundaries = level_boundaries(*database, scale);
        else if (const auto &project = DuctUi::Application().project_information();
                 project && std::any_of(project->building_levels.begin(), project->building_levels.end(),
                                        [](const auto &level) { return !level.boundary_handle.empty(); }))
            boundaries =
                Autocad::MultiLevelDrawingReader{}.ReadLevels(*database, project->building_levels, scale, true);
        if (operation.multi_level) {
            edit_multi_level(draft, *operation.multi_level, space, scale, boundaries);
        } else if (operation.action == NetworkActions::Action::PickRoot) {
            AcGePoint3d rootPick;
            auto selected = open<AcDbEntity>(select(L"\nSelect root LINE or straight POLYLINE: ", &rootPick));
            if (selected->ownerId() != space || layer_name(*selected) == visualizationLayer ||
                is_visualization(*selected))
                throw std::invalid_argument("Select an original source line in the current drawing space");
            const auto root = read_path(*selected, scale);
            if (!root)
                throw std::invalid_argument("Root must be a LINE or straight POLYLINE");
            // A new root changes the source network, not the equipment templates.
            auto *curve = AcDbCurve::cast(selected.get());
            AcGePoint3d projected;
            if (!curve)
                throw std::invalid_argument("Root must be a LINE or straight POLYLINE");
            check(curve->getClosestPointTo(rootPick, projected), "Could not project the root pick onto its source");
            draft.root = root;
            draft.root_pick_point = point(projected, scale);
            draft.excluded_spans.clear();
        } else {
            if (!draft.root)
                throw std::invalid_argument("Select a root line first");
            if (operation.action == NetworkActions::Action::PickAirTerminal ||
                operation.action == NetworkActions::Action::RemoveAirTerminalType) {
                auto names = draft.air_terminal_block_names;
                if (operation.action == NetworkActions::Action::PickAirTerminal) {
                    auto selected = open<AcDbEntity>(select(L"\nSelect an air terminal block reference: "));
                    const auto *block = AcDbBlockReference::cast(selected.get());
                    if (!block || selected->ownerId() != space || layer_name(*selected) == visualizationLayer ||
                        is_visualization(*selected))
                        throw std::invalid_argument(
                            "Select an original air terminal block in the current drawing space");
                    names.push_back(original_name(*block));
                } else {
                    if (!operation.terminal_type)
                        throw std::invalid_argument("No air terminal type was specified");
                    std::erase(names, *operation.terminal_type);
                }
                std::sort(names.begin(), names.end());
                names.erase(std::unique(names.begin(), names.end()), names.end());
                draft.air_terminal_block_names = std::move(names);
            } else if (operation.action == NetworkActions::Action::ClearAirTerminals) {
                draft.air_terminal_block_names.clear();
            } else if (operation.action == NetworkActions::Action::PickDamper) {
                auto selected = open<AcDbEntity>(select(L"\nSelect an equipment block reference: "));
                const auto *block = AcDbBlockReference::cast(selected.get());
                if (!block || selected->ownerId() != space)
                    throw std::invalid_argument("Select a block reference in the current drawing space");
                draft.damper_block_name = original_name(*block);
            }
        }
        const auto drawing = snapshot(space, scale, draft);
        const auto root = std::find_if(drawing.paths.begin(), drawing.paths.end(),
                                       [&](const auto &path) { return path.source_id == draft.root->source_id; });
        if (root == drawing.paths.end())
            throw std::runtime_error("The source root no longer exists; select a root again");
        draft.root = *root;
        draft.lines = drawing.paths;
        auto prepared = std::make_unique<DuctNetwork>(
            DuctUi::Application().prepare_network(std::move(draft), drawing.blocks, boundaries));
        render(*database, space, scale, *prepared, session.form);
        if (session.form.id == 0)
            session.form.id = NetworkSession::NextId()++;
        session.network = std::move(prepared);
        NetworkSession::InvalidateAnalysis();
        PropertiesSession::Clear();
        NetworkSession::UpdateForm(session.form);
        session.form.segmentCount.Format(L"%zu", session.network->segmented_lines_infos.size());

        session.form.status = L"Draft";
        session.message.Format(L"Draft %hs: %zu ducts, %zu air terminals, %zu "
                               L"dampers. Analyze the network before registering.",
                               session.network->id.c_str(), session.network->segmented_lines_infos.size(),
                               session.network->air_terminal_blocks_infos.size(),
                               session.network->damper_blocks_infos.size());
    } catch (const Cancelled &) {
        session.message = L"Selection cancelled. Previous draft retained.";
    } catch (const std::exception &error) {
        session.message = CString(error.what());
    } catch (CException *error) {
        error->Delete();
        session.message = L"Could not update network visualization. Please try again.";
    }
    session.busy = false;
    if (operation.reports && ::IsWindow(notificationWindow)) {
        NetworkActions::ReportExportCompletion completion{false, session.message};
        ::SendMessage(notificationWindow, NetworkActions::ReportExportCompletedMessage, 0,
                      reinterpret_cast<LPARAM>(&completion));
    }
    if (operation.model3d && ::IsWindow(notificationWindow)) {
        NetworkActions::Geometry3DCompletion completion{false, session.message};
        ::SendMessage(notificationWindow, NetworkActions::Export3DCompletedMessage, 0,
                      reinterpret_cast<LPARAM>(&completion));
    }
    if (operation.action == NetworkActions::Action::RegisterNetwork) {
        session.message = CString(L"Registration failed: ") + session.message;
        session.analysisUi.explanation = session.message;
        acutPrintf(L"\n%ls", session.message.GetString());
    }
    // Saved metadata still completes its selection lifecycle if label drawing fails.
    if (operation.action == NetworkActions::Action::FinishPropertyApply &&
        operation.document == acDocManager->mdiActiveDocument())
        Autocad::VisualizationSelection::CompleteEdit();
    NetworkSession::Notify();
}

std::optional<Autocad::Network::VisualizationIdentity> Autocad::Network::ResolveVisualization(AcDbObjectId id) {
    auto entity = open<AcDbEntity>(id);
    resbuf *data = entity->xData(visualizationApp);
    if (!data)
        return std::nullopt;
    std::vector<std::wstring> fields;
    for (auto *item = data; item; item = item->rbnext)
        if (item->restype == 1000 && item->resval.rstring)
            fields.emplace_back(item->resval.rstring);
    acutRelRb(data);
    if (fields.size() != 4)
        return std::nullopt;
    return VisualizationIdentity{fields[0], fields[1], fields[2], fields[3]};
}

std::optional<Autocad::Network::VisualizationIdentity> Autocad::Network::ResolveCurrentVisualization(AcDbObjectId id) {
    const auto *network = NetworkSession::Current().network.get();
    auto *document = acDocManager->mdiActiveDocument();
    if (!network || !document || id.isNull() || !id.isValid() || id.isErased() ||
        id.database() != document->database() ||
        network->document_key != document_key(*document->database(), document->database()->currentSpaceId()))
        return std::nullopt;
    const auto current = displayed.find(network->document_key + ":" + network->id);
    if (current == displayed.end() || std::find(current->second.rectangles.begin(), current->second.rectangles.end(),
                                                id) == current->second.rectangles.end())
        return std::nullopt;
    const auto identity = ResolveVisualization(id);
    if (!identity || identity->network_id != wide(network->id))
        return std::nullopt;
    const auto matches = [&](const auto &rectangles) {
        return std::any_of(rectangles.begin(), rectangles.end(), [&](const auto &rectangle) {
            return wide(rectangle.id) == identity->visualization_id && wide(rectangle.item_id) == identity->item_id;
        });
    };
    const bool valid = identity->type == L"segment" ? matches(network->segmented_lines_vis_rectangles)
                       : identity->type == L"air_terminal"
                           ? matches(network->air_terminals_blocks_vis_rectangles)
                           : identity->type == L"damper" && matches(network->damper_blocks_vis_rectangles);
    return valid ? identity : std::nullopt;
}

std::vector<AcDbObjectId> Autocad::Network::LevelVisualizationEntities(const std::string &network_id,
                                                                       const std::string &anchor_id) {
    const auto *network = NetworkSession::Current().network.get();
    auto *document = acDocManager->mdiActiveDocument();
    if (!network || network->id != network_id || !document ||
        network->document_key != document_key(*document->database(), document->database()->currentSpaceId()))
        throw std::invalid_argument("Activate the selected draft's drawing and layout");
    const auto selection = select_visualizations_on_level(*network, anchor_id);
    const auto found = displayed.find(network->document_key + ":" + network->id);
    if (found == displayed.end())
        throw std::invalid_argument("The draft visualization is no longer available");
    const std::set<std::string> selected(selection.visualization_ids.begin(), selection.visualization_ids.end());
    const auto &definitions = selection.type == NetworkItemType::Segment ? network->segmented_lines_vis_rectangles
                                                                         : network->air_terminals_blocks_vis_rectangles;
    std::map<std::string, std::string> wanted;
    for (const auto &rectangle : definitions)
        if (selected.contains(rectangle.id))
            wanted.emplace(rectangle.id, rectangle.item_id);
    const auto type = selection.type == NetworkItemType::Segment ? L"segment" : L"air_terminal";
    std::map<std::string, std::vector<AcDbObjectId>> groups;
    for (const auto id : found->second.rectangles) {
        if (id.isNull() || !id.isValid() || id.isErased() || id.database() != document->database())
            continue;
        const auto identity = ResolveVisualization(id);
        if (!identity || identity->network_id != wide(network_id) || identity->type != type)
            continue;
        const auto visual_id = ascii(identity->visualization_id.c_str());
        const auto expected = wanted.find(visual_id);
        if (expected == wanted.end() || identity->item_id != wide(expected->second))
            continue;
        auto entity = open<AcDbEntity>(id);
        if (entity->ownerId() == document->database()->currentSpaceId() && entity->visibility() == AcDb::kVisible)
            groups[visual_id].push_back(id);
    }
    std::vector<AcDbObjectId> result;
    for (const auto &visual_id : selection.visualization_ids)
        if (const auto group = groups.find(visual_id); group != groups.end())
            result.insert(result.end(), group->second.begin(), group->second.end());
    if (result.empty())
        throw std::invalid_argument("No selectable visualizations remain on this level");
    return result;
}

Autocad::Network::AnalysisLocation Autocad::Network::ResolveAnalysisLocation(const std::string &item_id) {
    const auto &session = NetworkSession::Current();
    if (!session.network)
        throw std::invalid_argument("The analyzed network is no longer available");
    auto *document = acDocManager->mdiActiveDocument();
    if (!document)
        throw std::invalid_argument("Open the draft's source drawing before locating an element");
    auto &database = *document->database();
    const auto space = database.currentSpaceId();
    const auto &network = *session.network;
    if (network.document_key != document_key(database, space))
        throw std::invalid_argument("Activate the draft's source drawing and layout before locating an element");
    const double scale = millimetres_per_unit(database);
    AnalysisLocation result{{}, {}, 500.0 / scale};
    std::vector<std::string> source_handles;
    const auto segment = std::find_if(network.segmented_lines_infos.begin(), network.segmented_lines_infos.end(),
                                      [&](const auto &item) { return item.id == item_id; });
    const auto terminal =
        std::find_if(network.air_terminal_blocks_infos.begin(), network.air_terminal_blocks_infos.end(),
                     [&](const auto &item) { return item.id == item_id; });
    if (segment != network.segmented_lines_infos.end()) {
        for (const auto &source : segment->sources)
            source_handles.push_back(source.source_id);
        const auto &line = segment->raw_line;
        result.bounds.addPoint({line.start.x / scale, line.start.y / scale, 0});
        result.bounds.addPoint({line.end.x / scale, line.end.y / scale, 0});
    } else if (terminal != network.air_terminal_blocks_infos.end()) {
        source_handles.push_back(terminal->raw_block.source_id);
    } else {
        throw std::invalid_argument("The analyzed duct or air terminal is no longer part of this draft");
    }
    const auto selectable = [&](const AcDbEntity &entity) {
        auto layer = open<AcDbLayerTableRecord>(entity.layerId());
        return entity.visibility() == AcDb::kVisible && !layer->isOff() && !layer->isFrozen();
    };
    std::vector<AcDbObjectId> source_ids;
    for (const auto &source : source_handles) {
        const auto id = Autocad::Persistence::detail::resolve(database, source);
        if (id.isNull())
            throw std::invalid_argument("The source entity was deleted; refresh the network and analyze again");
        auto entity = open<AcDbEntity>(id);
        if (entity->ownerId() != space)
            throw std::invalid_argument("The source entity is no longer in the draft's drawing space");
        if (terminal != network.air_terminal_blocks_infos.end())
            check(entity->getGeomExtents(result.bounds), "Could not determine the air terminal location");
        if (selectable(*entity) && std::find(source_ids.begin(), source_ids.end(), id) == source_ids.end())
            source_ids.push_back(id);
    }
    // Prefer the selectable DSD boundary so existing Properties selection works.
    // A source polyline can span several ducts; retain the segment's own zoom bounds.
    const auto visual = displayed.find(network.document_key + ":" + network.id);
    if (visual != displayed.end()) {
        const auto boundaries = visual->second.item_boundaries.find(item_id);
        if (boundaries != visual->second.item_boundaries.end())
            for (const auto id : boundaries->second) {
                if (id.isNull() || !id.isValid() || id.isErased())
                    continue;
                auto entity = open<AcDbEntity>(id);
                if (!AcDbPolyline::cast(entity.get()) || !selectable(*entity))
                    continue;
                const auto identity = ResolveVisualization(id);
                if (!identity || identity->network_id != wide(network.id) || identity->item_id != wide(item_id))
                    continue;
                AcDbExtents bounds;
                if (entity->getGeomExtents(bounds) == Acad::eOk)
                    result.bounds.addExt(bounds);
                result.entities.push_back(id);
            }
    }
    if (result.entities.empty())
        result.entities = std::move(source_ids);
    if (result.entities.empty())
        throw std::invalid_argument(
            "The element has no visible selectable entity; show its source layer or visualization");
    return result;
}

void Autocad::Network::IdentifyVisualization() {
    try {
        const auto identity = ResolveVisualization(select(L"\nSelect a visualization boundary or hatch: "));
        if (!identity) {
            acutPrintf(L"\nThis entity is not a Duct System Designer visualization.");
            return;
        }
        acutPrintf(L"\nNetwork: %ls | Visualization: %ls | Item: %ls | Type: %ls", identity->network_id.c_str(),
                   identity->visualization_id.c_str(), identity->item_id.c_str(), identity->type.c_str());
    } catch (const Cancelled &) {
    } catch (const std::exception &error) {
        acutPrintf(L"\n%hs", error.what());
    }
}

void Autocad::Network::ForgetPersistentNetwork(const dsd::application::DuctNetwork &network) {
    displayed.erase(network.document_key + ":" + network.id);
    Autocad::GeneratedGeometry::ForgetNetwork(network);
}

void Autocad::Network::RebindPersistentNetwork(AcDbDatabase &database,
                                               dsd::application::persistence::NetworkRecord &record) {
    using Autocad::Persistence::detail::resolve;
    auto &network = record.registered.network;
    const auto space = resolve(database, record.space_handle);
    if (space.isNull()) {
        network.document_key.clear();
        record.registered.missing_source_handles.push_back("space:" + record.space_handle);
        return;
    }
    network.document_key = document_key(database, space);
    const double scale = millimetres_per_unit(database);
    const auto restore_path = [&](SourcePath &source) {
        const auto id = resolve(database, source.source_id);
        if (id.isNull())
            return;
        auto entity = open<AcDbEntity>(id);
        if (auto parsed = read_path(*entity, scale))
            source = std::move(*parsed);
    };
    if (record.registered.consistent()) {
        if (network.root)
            restore_path(*network.root);
        for (auto &path : network.lines)
            restore_path(path);
        if (network.multi_level)
            for (auto &riser : network.multi_level->risers)
                for (auto &connection : riser.connections) {
                    SourcePath source;
                    source.source_id = connection.source_handle;
                    restore_path(source);
                    connection.indicator_outline = connection_rectangle(source);
                }
    }
    const auto restore_blocks = [&](auto &blocks) {
        for (auto &info : blocks) {
            const auto id = resolve(database, info.raw_block.source_id);
            if (id.isNull())
                continue;
            auto entity = open<AcDbEntity>(id);
            const auto *block = AcDbBlockReference::cast(entity.get());
            if (!block)
                continue;
            AcDbExtents bounds;
            if (block->getGeomExtents(bounds) != Acad::eOk)
                continue;
            info.raw_block = {info.raw_block.source_id,
                              original_name(*block),
                              point(block->position(), scale),
                              {point(bounds.minPoint(), scale), point(bounds.maxPoint(), scale)},
                              block->rotation()};
        }
    };
    if (record.registered.consistent()) {
        restore_blocks(network.air_terminal_blocks_infos);
        restore_blocks(network.damper_blocks_infos);
    }
    auto &visuals = displayed[network.document_key + ":" + network.id];
    visuals.rectangles.clear();
    visuals.item_boundaries.clear();
    visuals.texts.clear();
    const Autocad::Persistence::PersistentDrawingEntities resolver;
    for (const auto &entity : record.entities) {
        if (entity.group != dsd::application::persistence::OutputGroup::Visualization ||
            !resolver.OutputExists(database, space, entity))
            continue;
        const auto id = resolve(database, entity.handle);
        if (id.isNull())
            continue;
        if (entity.kind == dsd::application::persistence::EntityKind::Text)
            visuals.texts.push_back(id);
        else {
            visuals.rectangles.push_back(id);
            if (entity.kind == dsd::application::persistence::EntityKind::Polyline)
                if (const auto identity = ResolveVisualization(id);
                    identity && identity->network_id == wide(network.id))
                    visuals.item_boundaries[ascii(identity->item_id.c_str())].push_back(id);
        }
    }
    Autocad::GeneratedGeometry::AdoptPersistentEntities(database, record);
}
