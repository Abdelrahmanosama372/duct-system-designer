#include "autocad/database/Generated3DGeometry.h"
#include "acdocman.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/platform/ObjectArx.h"
#include "dbLoftOptions.h"
#include "dbRevolveOptions.h"
#include "dbSweepOptions.h"
#include "dbdict.h"
#include "dbpl.h"
#include "dbsol3d.h"
#include "gemat3d.h"
#include "dbcolor.h"
#include "dbsymtb.h"
#include "dbvisualstyle.h"
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace Autocad::Generated3DGeometry {
namespace {
using namespace dsd::geometry;
constexpr const wchar_t *tagApp = L"DSD_MODEL_3D";
void check(Acad::ErrorStatus status, const char *message) {
    if (status != Acad::eOk)
        throw std::runtime_error(message);
}
struct Close {
    void operator()(AcDbObject *value) const {
        if (!value)
            return;
        if (value->objectId().isNull())
            delete value;
        else
            value->close();
    }
};
template <class T> using Object = std::unique_ptr<T, Close>;
template <class T> Object<T> open(AcDbObjectId id, AcDb::OpenMode mode = AcDb::kForRead) {
    T *value = nullptr;
    check(acdbOpenObject(value, id, mode), "Could not open 3D output object");
    return Object<T>{value};
}
AcGePoint3d point(Point3D p) { return {p.x, p.y, p.z}; }
AcGeVector3d vector(Vector3D p) { return {p.x, p.y, p.z}; }
template <class Points> std::unique_ptr<AcDbPolyline> profile(const Points &points) {
    auto first = point(points[0]);
    const auto normal = (point(points[1]) - first).crossProduct(point(points[2]) - first).normal();
    const auto transform = AcGeMatrix3d::worldToPlane(normal);
    auto curve = std::make_unique<AcDbPolyline>(static_cast<unsigned>(points.size()));
    check(curve->setNormal(normal), "Invalid solid profile normal");
    curve->setElevation(first.transformBy(transform).z);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto p = point(points[i]).transformBy(transform);
        check(curve->addVertexAt(static_cast<unsigned>(i), {p.x, p.y}),
              "Could not construct solid profile");
    }
    curve->setClosed(true);
    return curve;
}
std::unique_ptr<AcDb3dSolid> solid(const SolidDefinition &definition) {
    auto result = std::make_unique<AcDb3dSolid>();
    std::visit(
        [&](const auto &shape) {
            using T = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<T, ExtrudedSolid>) {
                auto curve = profile(shape.profile);
                AcDbSweepOptions options;
                check(result->createExtrudedSolid(curve.get(), vector(shape.direction), options),
                      "Could not extrude 3D component");
            } else if constexpr (std::is_same_v<T, RevolvedSolid>) {
                auto curve = profile(shape.profile);
                AcDbRevolveOptions options;
                check(result->createRevolvedSolid(curve.get(), point(shape.axis_origin),
                                                  vector(shape.axis_direction), shape.angle, 0,
                                                  options),
                      "Could not revolve 3D elbow");
            } else {
                auto inlet = profile(shape.inlet), outlet = profile(shape.outlet);
                AcArray<AcDbEntity *> sections, guides;
                sections.append(inlet.get());
                sections.append(outlet.get());
                AcDbLoftOptions options;
                options.setRuled(true);
                options.setNoTwist(false);
                check(result->createLoftedSolid(sections, guides, nullptr, options),
                      "Could not loft 3D transition");
            }
        },
        definition);
    return result;
}
AcDbObjectId layer(AcDbDatabase &database, const std::wstring &name, short color) {
    auto table = open<AcDbLayerTable>(database.layerTableId(), AcDb::kForWrite);
    AcDbObjectId id;
    if (table->has(name.c_str()))
        check(table->getAt(name.c_str(), id), "Could not find output layer");
    else {
        auto record = std::make_unique<AcDbLayerTableRecord>();
        check(record->setName(name.c_str()), "Invalid 3D layer name");
        AcCmColor value;
        value.setColorIndex(color);
        record->setColor(value);
        check(table->add(id, record.get()), "Could not create 3D layer");
        record.release()->close();
    }
    return id;
}
void register_app(AcDbDatabase &database) {
    auto table = open<AcDbRegAppTable>(database.regAppTableId(), AcDb::kForWrite);
    auto record = std::make_unique<AcDbRegAppTableRecord>();
    check(record->setName(tagApp), "Could not name 3D identity application");
    AcDbObjectId id;
    check(table->add(id, record.get()), "Could not register 3D identity application");
    record.release()->close();
}
void tag(AcDbEntity &entity, const dsd::application::Model3DSolid &definition) {
    const std::wstring network(definition.network_id.begin(), definition.network_id.end());
    const std::wstring item(definition.item_id.begin(), definition.item_id.end());
    auto *data = acutBuildList(1001, tagApp, 1000, network.c_str(), 1000, item.c_str(), 1071,
                               static_cast<Adesk::Int32>(definition.component_id), 0);
    if (!data)
        throw std::bad_alloc{};
    const auto status = entity.setXData(data);
    acutRelRb(data);
    check(status, "Could not tag 3D component");
}
void configure_view(AcDbDatabase &database, const AcDbExtents &extents) {
    AcDbDictionary *raw = nullptr;
    check(database.getVisualStyleDictionary(raw, AcDb::kForWrite), "Could not open visual styles");
    Object<AcDbDictionary> dictionary{raw};
    auto style = std::make_unique<AcDbVisualStyle>();
    check(style->setType(AcGiVisualStyle::kShadedWithEdges), "Could not configure shaded edges");
    AcDbObjectId styleId;
    check(dictionary->setAt(L"DSD_SHADED_EDGES", style.get(), styleId),
          "Could not create 3D visual style");
    style.release()->close();
    auto table = open<AcDbViewportTable>(database.viewportTableId());
    AcDbObjectId id;
    check(table->getAt(L"*Active", id), "Could not find model viewport");
    auto viewport = open<AcDbViewportTableRecord>(id, AcDb::kForWrite);
    const auto minimum = extents.minPoint(), maximum = extents.maxPoint();
    const auto center = minimum + (maximum - minimum) * 0.5;
    viewport->setViewDirection({1, -1, 1});
    viewport->setTarget(center);
    viewport->setCenterPoint({0, 0});
    const double size = (std::max)(1000.0, (maximum - minimum).length() * 1.2);
    viewport->setHeight(size);
    viewport->setWidth(size);
    check(viewport->setVisualStyle(styleId), "Could not assign shaded-edge visual style");
}
void complete(HWND window, bool success, const CString &message) {
    if (::IsWindow(window)) {
        NetworkActions::Geometry3DCompletion result{success, message};
        ::SendMessage(window, NetworkActions::Export3DCompletedMessage, 0,
                      reinterpret_cast<LPARAM>(&result));
    }
}
struct PendingDrawing {
    std::wstring file;
    HWND window;
    ~PendingDrawing() {
        if (!file.empty())
            ::DeleteFile(file.c_str());
    }
};
void open_drawing(void *parameter) {
    std::unique_ptr<PendingDrawing> pending{static_cast<PendingDrawing *>(parameter)};
    try {
        check(acDocManager->appContextNewDocument(pending->file.c_str()),
              "Could not create the 3D drawing");
        complete(pending->window, true, L"3D model opened in a new drawing. Save it when ready.");
    } catch (const std::exception &error) {
        acutPrintf(L"\n3D export failed: %hs", error.what());
        complete(pending->window, false, CString(error.what()));
    }
}
} // namespace
void Export(const dsd::application::Model3DExport &model, HWND window) {
    if (model.solids.empty())
        throw std::invalid_argument("No 3D solids to export");
    AcDbDatabase database(true, false);
    check(database.setInsunits(AcDb::kUnitsMillimeters), "Could not set millimeter output units");
    register_app(database);
    AcDbExtents extents;
    for (const auto &definition : model.solids) {
        try {
            auto entity = solid(definition.definition);
            entity->setDatabaseDefaults(&database);
            const auto layerId = layer(database, definition.layer, definition.color);
            check(entity->setLayer(layerId), "Could not assign 3D output layer");
            AcCmColor color;
            if (definition.white)
                color.setRGB(255, 255, 255);
            else
                color.setColorIndex(definition.color);
            check(entity->setColor(color), "Could not assign 3D component color");
            tag(*entity, definition);
            AcDbExtents bounds;
            check(entity->getGeomExtents(bounds), "Could not measure 3D component");
            extents.addExt(bounds);
            auto blocks = open<AcDbBlockTable>(database.blockTableId());
            AcDbObjectId modelSpace;
            check(blocks->getAt(ACDB_MODEL_SPACE, modelSpace), "Could not locate 3D model space");
            auto owner = open<AcDbBlockTableRecord>(modelSpace, AcDb::kForWrite);
            AcDbObjectId id;
            check(owner->appendAcDbEntity(id, entity.get()), "Could not append 3D component");
            entity.release()->close();
        } catch (const std::exception &error) {
            throw std::runtime_error(definition.network_id + " / " + definition.item_id + ": " +
                                     error.what());
        }
    }
    configure_view(database, extents);
    wchar_t directory[MAX_PATH + 1]{}, filename[MAX_PATH + 1]{};
    const auto length = ::GetTempPath(MAX_PATH, directory);
    if (!length || length > MAX_PATH || !::GetTempFileName(directory, L"DSD", 0, filename))
        throw std::runtime_error("Could not create temporary 3D drawing template");
    auto pending = std::make_unique<PendingDrawing>();
    pending->file = filename;
    pending->window = window;
    const auto templateName = pending->file + L".dwt";
    if (!::MoveFile(pending->file.c_str(), templateName.c_str()))
        throw std::runtime_error("Could not name the temporary 3D template");
    pending->file = templateName;
    // The template is an export transport only; it is deleted immediately after
    // NEW.
    check(database.saveAs(pending->file.c_str(), false),
          "Could not prepare the 3D drawing template");
    acDocManager->executeInApplicationContext(open_drawing, pending.release());
}
} // namespace Autocad::Generated3DGeometry
