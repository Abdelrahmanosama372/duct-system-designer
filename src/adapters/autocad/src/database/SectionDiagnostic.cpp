#include "autocad/database/SectionDiagnostic.h"
#include "autocad/ui/platform/ObjectArx.h"

#ifndef DSD_SECTION_TEST_HLR
void Autocad::SectionDiagnostic::Execute() {
    acutPrintf(L"\nDSD_SECTION_TEST was built without HLR support. Rebuild with "
               L"DSD_ENABLE_SECTION_TEST=ON and the matching SDK utils/HlrApi directory.");
}
#else
#include "acdocman.h"
#include "adscodes.h"
#include "autocad/database/SectionProjection.h"
#include "dbents.h"
#include "dbsol3d.h"
#include "dbsymtb.h"
#include "gemat3d.h"
#include "geometry/section_volume.hpp"
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace Autocad::SectionDiagnostic {
namespace {
using namespace dsd::geometry;

void check(Acad::ErrorStatus status, const char *message) {
    if (status != Acad::eOk)
        throw std::runtime_error(std::string(message) + " (AutoCAD status " + std::to_string(status) + ")");
}

struct Close {
    void operator()(AcDbObject *object) const {
        if (object)
            object->close();
    }
};
template <class T> using OpenObject = std::unique_ptr<T, Close>;

template <class T> OpenObject<T> open(AcDbObjectId id, AcDb::OpenMode mode = AcDb::kForRead) {
    T *object = nullptr;
    check(acdbOpenObject(object, id, mode), "Could not open diagnostic drawing object");
    return OpenObject<T>{object};
}

AcDbObjectId layer(AcDbDatabase &database, const wchar_t *name, short color) {
    auto table = open<AcDbLayerTable>(database.layerTableId(), AcDb::kForWrite);
    AcDbObjectId id;
    if (table->has(name)) {
        check(table->getAt(name, id), "Could not find diagnostic layer");
        return id;
    }
    auto record = std::make_unique<AcDbLayerTableRecord>();
    check(record->setName(name), "Could not name diagnostic layer");
    AcCmColor value;
    value.setColorIndex(color);
    check(record->setColor(value), "Could not color diagnostic layer");
    check(table->add(id, record.get()), "Could not create diagnostic layer");
    record.release()->close();
    return id;
}

AcDbObjectId hidden_linetype(AcDbDatabase &database) {
    auto table = open<AcDbLinetypeTable>(database.linetypeTableId(), AcDb::kForWrite);
    auto record = std::make_unique<AcDbLinetypeTableRecord>();
    check(record->setName(L"DSD_TEST_HIDDEN"), "Could not name hidden linetype");
    check(record->setNumDashes(2), "Could not configure hidden dashes");
    check(record->setDashLengthAt(0, 30), "Could not configure hidden dash length");
    check(record->setDashLengthAt(1, -15), "Could not configure hidden gap length");
    check(record->setPatternLength(45), "Could not configure hidden pattern length");
    AcDbObjectId id;
    check(table->add(id, record.get()), "Could not create hidden linetype");
    record.release()->close();
    return id;
}

void append(AcDbDatabase &database, std::unique_ptr<AcDbEntity> entity) {
    auto blocks = open<AcDbBlockTable>(database.blockTableId());
    AcDbObjectId modelSpace;
    check(blocks->getAt(ACDB_MODEL_SPACE, modelSpace), "Could not find diagnostic model space");
    auto owner = open<AcDbBlockTableRecord>(modelSpace, AcDb::kForWrite);
    AcDbObjectId id;
    check(owner->appendAcDbEntity(id, entity.get()), "Could not append diagnostic entity");
    entity.release()->close();
}

void text(AcDbDatabase &database, const wchar_t *caption, double x, double y, AcDbObjectId layerId) {
    auto entity = std::make_unique<AcDbText>(AcGePoint3d{x, y, 0}, caption, AcDbObjectId::kNull, 75);
    entity->setDatabaseDefaults(&database);
    check(entity->setLayer(layerId), "Could not set diagnostic text layer");
    append(database, std::move(entity));
}

struct Fixture {
    SolidDefinition shape;
    const wchar_t *layer;
    short color;
};

Fixture duct(Point3D origin, double yaw, double pitch, double width, double height, double length, const wchar_t *name,
             short color) {
    const auto frame = ComponentPlacement3D::from_angles(origin, yaw, pitch);
    const auto profile = rectangular_section(frame, width, height);
    return {ExtrudedSolid{{profile.begin(), profile.end()}, frame.longitudinal_axis * length}, name, color};
}

std::vector<Fixture> scene() {
    const auto elbow = ComponentPlacement3D::from_angles({800, 1400, 3200}, 0);
    return {// Red is in front of cyan in the forward view. Both cross clipping faces.
            duct({-250, 500, 2000}, 0, 0, 400, 400, 4500, L"DSD_TEST_RED_DUCT", 1),
            duct({2000, 900, 2000}, std::numbers::pi / 2, 0, 400, 1200, 1600, L"DSD_TEST_CYAN_DUCT", 4),
            {RevolvedSolid{rectangular_section(elbow, 300, 300), {800, 1400, 2600}, {0, 1, 0}, std::numbers::pi / 2},
             L"DSD_TEST_GREEN_ELBOW", 3},
            duct({3400, 1200, 3600}, 0, std::numbers::pi / 2, 300, 300, 1000, L"DSD_TEST_LEVEL_CLIP", 30),
            duct({4500, 1200, 3000}, 0, 0, 300, 300, 400, L"DSD_TEST_OUTSIDE", 6)};
}

struct PendingDrawing {
    std::wstring path;

    ~PendingDrawing() {
        if (!path.empty())
            ::DeleteFileW(path.c_str());
    }
};

void open_drawing(void *parameter) {
    std::unique_ptr<PendingDrawing> pending{static_cast<PendingDrawing *>(parameter)};
    try {
        check(acDocManager->appContextNewDocument(pending->path.c_str()), "Could not open section test drawing");
        acutPrintf(L"\nDSD_SECTION_TEST opened a separate unsaved drawing. "
                   L"Inspect the overlap, dashed hidden edges, clipping, and green elbow. "
                   L"Run the command again with Reverse to compare the opposite view.");
    } catch (const std::exception &error) {
        acutPrintf(L"\nDSD_SECTION_TEST failed to open its drawing: %hs", error.what());
    }
}

void open_as_new_drawing(AcDbDatabase &database) {
    wchar_t directory[MAX_PATH + 1]{}, filename[MAX_PATH + 1]{};
    const auto length = ::GetTempPathW(MAX_PATH, directory);
    if (!length || length > MAX_PATH || !::GetTempFileNameW(directory, L"DSS", 0, filename))
        throw std::runtime_error("Could not create temporary section drawing template");
    auto pending = std::make_unique<PendingDrawing>();
    pending->path = filename;
    const auto destination = pending->path + L".dwt";
    if (!::MoveFileW(pending->path.c_str(), destination.c_str()))
        throw std::runtime_error("Could not name temporary section template");
    pending->path = destination;
    check(database.saveAs(pending->path.c_str(), false), "Could not save temporary section template");
    acDocManager->executeInApplicationContext(open_drawing, pending.release());
}

void generate(bool reverse) {
    const double cutY = reverse ? 2000 : 0;
    SectionVolume volume{{0, cutY, 0}, {4000, cutY, 0}, 2000, reverse, 0, 4000};
    std::vector<dsd::application::Model3DSolid> solids;
    for (const auto &fixture : scene())
        solids.push_back({"TEST", "TEST", 0, fixture.layer, fixture.color, false, fixture.shape});
    auto projection = ProjectSection(solids, volume);
    if (projection.retained_solids != 4 || !projection.visible || !projection.hidden)
        throw std::runtime_error("Expected four clipped solids and both visible and hidden curves");
    AcDbDatabase database(true, false);
    check(database.setInsunits(AcDb::kUnitsMillimeters), "Could not set section drawing units");
    const auto hidden = hidden_linetype(database);
    for (auto &curve : projection.curves) {
        curve.entity->setDatabaseDefaults(&database);
        check(curve.entity->setLayer(layer(database, curve.layer.c_str(), curve.color)), "Could not set curve layer");
        check(curve.entity->setColorIndex(curve.color), "Could not set curve color");
        if (curve.hidden)
            check(curve.entity->setLinetype(hidden), "Could not set hidden linetype");
        else
            check(curve.entity->setLinetype(L"Continuous"), "Could not set visible linetype");
        append(database, std::move(curve.entity));
    }
    const auto notes = layer(database, L"DSD_TEST_NOTES", 7);
    text(database, reverse ? L"SECTION TEST - REVERSE" : L"SECTION TEST - FORWARD", 0, 4450, notes);
    text(database, L"Width 4000 / depth 2000 / floor 0 / upper level 4000 mm", 0, 4250, notes);
    text(database, L"Solid = visible; dashed = hidden. Internal/duplicate edges omitted.", 0, -300, notes);
    text(database, L"Red: horizontal duct clipped at X=0 and X=4000", 0, -500,
         layer(database, L"DSD_TEST_RED_DUCT", 1));
    text(database, L"Cyan: crossing duct clipped at the depth boundary", 0, -680,
         layer(database, L"DSD_TEST_CYAN_DUCT", 4));
    text(database, L"Green: curved vertical elbow", 0, -860, layer(database, L"DSD_TEST_GREEN_ELBOW", 3));
    text(database, L"Orange: vertical duct clipped at upper level 4000", 0, -1040,
         layer(database, L"DSD_TEST_LEVEL_CLIP", 30));
    text(database, L"Outside magenta solid must not appear", 0, -1220, notes);
    const auto frameLayer = layer(database, L"DSD_TEST_BOUNDS", 8);
    const AcGePoint3d corners[]{{0, 0, 0}, {4000, 0, 0}, {4000, 4000, 0}, {0, 4000, 0}};
    for (int i = 0; i < 4; ++i) {
        auto line = std::make_unique<AcDbLine>(corners[i], corners[(i + 1) % 4]);
        line->setDatabaseDefaults(&database);
        check(line->setLayer(frameLayer), "Could not set bounds layer");
        append(database, std::move(line));
    }
    auto viewports = open<AcDbViewportTable>(database.viewportTableId());
    AcDbObjectId viewportId;
    check(viewports->getAt(L"*Active", viewportId), "Could not find diagnostic viewport");
    auto viewport = open<AcDbViewportTableRecord>(viewportId, AcDb::kForWrite);
    viewport->setViewDirection(AcGeVector3d::kZAxis);
    viewport->setTarget({2000, 1600, 0});
    viewport->setCenterPoint({0, 0});
    viewport->setHeight(6800);
    viewport->setWidth(8500);
    viewport.reset();
    viewports.reset();
    acutPrintf(L"\nDSD_SECTION_TEST: %d visible, %d hidden, %d suppressed curves. "
               L"4 solids retained, 1 outside solid rejected. Source mapping and XY projection verified.",
               projection.visible, projection.hidden, projection.suppressed);
    open_as_new_drawing(database);
}
} // namespace

void Execute() {
    try {
        wchar_t choice[32]{};
        acedInitGet(0, L"Forward Reverse");
        const int status = acedGetKword(L"\nSection test viewing direction [Forward/Reverse] <Forward>: ", choice);
        if (status == RTCAN)
            return;
        if (status != RTNORM && status != RTNONE)
            throw std::runtime_error("Could not read section test direction");
        acutPrintf(L"\nBuilding section diagnostic scene...");
        generate(status == RTNORM && std::wstring(choice) == L"Reverse");
    } catch (const std::exception &error) {
        acutPrintf(L"\nDSD_SECTION_TEST failed: %hs", error.what());
    }
}
} // namespace Autocad::SectionDiagnostic
#endif
