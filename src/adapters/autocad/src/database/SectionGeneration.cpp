#include "autocad/database/SectionGeneration.h"
#include "PersistenceDatabase.h"
#include "acdocman.h"
#include "aced.h"
#include "application/section_generation.hpp"
#include "autocad/database/DrawingPersistence.h"
#include "autocad/database/ManualSections.h"
#include "autocad/database/MultiLevelDrawingReader.h"
#include "autocad/database/SectionProjection.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/ManualSectionGeneration.h"
#include "autocad/ui/model/ManualSectionSelection.h"
#include "dbcolor.h"
#include "dbdict.h"
#include "dbents.h"
#include "dbhatch.h"
#include "dbpl.h"
#include "dbxrecrd.h"
#include "dbxutil.h"
#include <array>
#include <atlconv.h>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <map>
#include <numbers>

namespace Autocad::SectionGeneration {
namespace {
using namespace Persistence::detail;
using namespace dsd::application;
namespace fs = std::filesystem;
namespace Bridge = ManualSectionGeneration;

struct Pending {
    HWND owner;
    AcApDocument *document;
    AcDbObjectId space;
    Bridge::Action action;
    std::wstring name;
    fs::path file;
    std::optional<SectionDefinition> definition;
};

std::optional<Pending> pending;
std::map<HWND, Bridge::Status> statuses;

struct SavedEdit {
    AcApDocument *document;
    AcDbObjectId space;
    HWND owner;
    fs::path path;
    SectionRegionState region;
};

std::map<std::wstring, SavedEdit> edits;
std::wstring edit_key(AcDbDatabase &db, AcDbObjectId space, const fs::path &path);
std::optional<SectionDefinition> read_pending(AcDbDatabase &db, AcDbObjectId space, const fs::path &path);
SavedEdit &saved_edit(HWND owner, AcDbDatabase &db, AcDbObjectId space, const fs::path &path);
void persist_edit(AcDbDatabase &db, const SavedEdit &edit);
void show_edit(const SavedEdit &edit);

std::wstring key(std::wstring value) {
    for (auto &ch : value)
        ch = static_cast<wchar_t>(std::towupper(ch));
    return value;
}

void report(HWND owner, Bridge::Status status) {
    statuses[owner] = std::move(status);
    if (::IsWindow(owner))
        ::PostMessage(owner, Bridge::Changed, 0, 0);
}

fs::path source_path(AcDbDatabase &database) {
    const wchar_t *filename = nullptr;
    check(database.getFilename(filename), "Could not determine the source drawing path.");
    if (!filename || !fs::path(filename).is_absolute() || !fs::is_regular_file(filename))
        throw std::runtime_error("Save the source drawing before generating sections.");
    return fs::path(filename).lexically_normal();
}

fs::path folder(AcDbDatabase &database) {
    return source_path(database).parent_path() / L"Sections";
}

AcDbDatabase &current_database() {
    auto *doc = acDocManager->mdiActiveDocument();
    if (!doc)
        throw std::runtime_error("Open the source drawing first.");
    return *doc->database();
}

std::vector<Bridge::Record> list_files(AcDbDatabase &database) {
    const auto directory = folder(database);
    std::vector<Bridge::Record> result;
    if (!fs::exists(directory))
        return result;
    for (const auto &entry : fs::directory_iterator(directory))
        if (entry.is_regular_file() && key(entry.path().extension().wstring()) == L".DWG" &&
            !entry.path().filename().wstring().starts_with(L"~DSD-")) {
            const auto path = entry.path();
            bool dirty = false;
            const auto found = edits.find(edit_key(database, database.currentSpaceId(), path));
            if (found != edits.end())
                dirty = found->second.region.needs_regeneration();
            else if (read_pending(database, database.currentSpaceId(), path))
                dirty = saved_edit(nullptr, database, database.currentSpaceId(), path).region.needs_regeneration();
            result.push_back({path.stem().c_str(), path.c_str(), ManualSections::SavedVisible(path.wstring()), dirty});
        }
    std::sort(result.begin(), result.end(),
              [](const auto &a, const auto &b) { return a.name.CompareNoCase(b.name) < 0; });
    return result;
}

std::vector<Bridge::Record> list() {
    try {
        return list_files(current_database());
    } catch (...) {
        return {};
    }
}

CString validate(const CString &value) {
    if (value.IsEmpty())
        return {};
    try {
        const auto name = normalize_section_name(value.GetString());
        for (const auto &file : list_files(current_database()))
            if (key(file.name.GetString()) == key(name))
                return L"Section name already exists.";
        return {};
    } catch (const std::exception &error) {
        return CString(error.what());
    }
}

SectionDefinition selection_definition(const ManualSections::Selection &selection) {
    const auto &r = selection.region;
    if (std::abs(r.normal.z) < 1 - 1e-6 || std::abs(r.axis.z) > 1e-6)
        throw std::runtime_error("Select the section rectangle in a horizontal plan UCS.");
    const auto a = (r.origin + r.axis * r.left) * (1 / selection.units_per_mm);
    const auto b = (r.origin + r.axis * r.right) * (1 / selection.units_per_mm);
    const auto side = r.Side();
    return {
        {a.x, a.y, 0}, {b.x, b.y, 0}, r.depth / selection.units_per_mm, side.x * (-r.axis.y) + side.y * r.axis.x < 0};
}

bool queue(Pending request) {
    if (pending) {
        report(request.owner, {false, true, false, L"Another section operation is pending.", request.action});
        return false;
    }
    const auto owner = request.owner;
    const auto action = request.action;
    pending = std::move(request);
    ManualSections::EnableEditing(false);
    const wchar_t *message = action == Bridge::Action::Open            ? L"Opening section drawing..."
                             : action == Bridge::Action::Remove        ? L"Deleting section drawing..."
                             : action == Bridge::Action::Regenerate    ? L"Regenerating section drawing..."
                             : action == Bridge::Action::ToggleRegion  ? L"Updating section region visibility..."
                             : action == Bridge::Action::ReverseRegion ? L"Updating section direction..."
                             : action == Bridge::Action::SaveRegion    ? L"Saving section region changes..."
                                                                       : L"Generating section drawing...";
    report(owner, {true, false, false, message, action});
    if (acDocManager->sendStringToExecute(pending->document, L"_DSD_GENERATE_SECTION ", true, false, false) ==
        Acad::eOk)
        return true;
    pending.reset();
    ManualSections::EnableEditing(true);
    report(owner,
           {false, true, false, L"Could not queue section generation. Finish the active command and retry.", action});
    return false;
}

bool generate(HWND owner, const CString &value) {
    try {
        const auto error = validate(value);
        if (!error.IsEmpty())
            throw std::runtime_error(CT2A(error, CP_UTF8));
        const auto selection = ManualSections::Current(owner);
        if (!selection)
            throw std::runtime_error("Select a section region in the active source drawing first.");
        auto name = normalize_section_name(value.GetString());
        auto path = folder(*selection->document->database()) / (name + L".dwg");
        return queue({owner, selection->document, selection->space, Bridge::Action::Generate, name, path,
                      selection_definition(*selection)});
    } catch (const std::exception &error) {
        report(owner, {false, true, false, CString(error.what())});
        return false;
    }
}

bool action(HWND owner, const CString &path, Bridge::Action operation) {
    try {
        auto &db = current_database();
        const auto files = list_files(db);
        const auto found = std::find_if(files.begin(), files.end(),
                                        [&](const auto &file) { return file.path.CompareNoCase(path) == 0; });
        if (found == files.end())
            throw std::runtime_error("The saved section drawing no longer exists.");
        return queue({owner,
                      acDocManager->mdiActiveDocument(),
                      db.currentSpaceId(),
                      operation,
                      found->name.GetString(),
                      fs::path(found->path.GetString()),
                      {}});
    } catch (const std::exception &error) {
        report(owner, {false, true, false, CString(error.what()), operation});
        return false;
    }
}

Bridge::Status status(HWND owner) {
    const auto found = statuses.find(owner);
    if (found == statuses.end())
        return {};
    auto value = found->second;
    found->second.completed = false;
    return value;
}

void require_closed(const fs::path &path) {
    std::unique_ptr<AcApDocumentIterator> documents(acDocManager->newAcApDocumentIterator());
    for (; !documents->done(); documents->step()) {
        const auto *filename = documents->document()->fileName();
        if (filename && key(fs::path(filename).lexically_normal().wstring()) == key(path.lexically_normal().wstring()))
            throw std::runtime_error("Close the section drawing before regenerating or deleting it.");
    }
}

void detach(HWND owner) {
    if (pending && pending->owner == owner) {
        pending.reset();
        ManualSections::EnableEditing(true);
    }
    ManualSections::HideOwned(owner);
    statuses.erase(owner);
}

struct Release {
    void operator()(resbuf *value) const {
        if (value)
            acutRelRb(value);
    }
};

void store_definition(AcDbDatabase &output, AcDbDatabase &source, const Pending &request) {
    const auto &def = *request.definition;
    ads_point first{def.first.x, def.first.y, def.first.z}, second{def.second.x, def.second.y, def.second.z};
    const auto sourceFile = source_path(source).wstring();
    const auto sourceSpace = wide(handle(*open<AcDbBlockTableRecord>(request.space)));
    std::unique_ptr<resbuf, Release> data(acutBuildList(90, 1, 1, sourceFile.c_str(), 1, sourceSpace.c_str(), 10, first,
                                                        11, second, 40, def.depth, 70, def.reverse ? 1 : 0, 0));
    if (!data)
        throw std::bad_alloc{};
    auto dictionary = open<AcDbDictionary>(output.namedObjectsDictionaryId(), AcDb::kForWrite);
    auto record = std::make_unique<AcDbXrecord>();
    check(record->setFromRbChain(*data), "Could not store section definition.");
    AcDbObjectId id;
    check(dictionary->setAt(L"DSD_MANUAL_SECTION", record.get(), id), "Could not store section source reference.");
    record.release()->close();
}

SectionDefinition read_definition(const fs::path &path, AcDbDatabase &source, AcDbObjectId space) {
    AcDbDatabase saved(false, true);
    check(saved.readDwgFile(path.c_str(), AcDbDatabase::kForReadAndAllShare), "Could not read saved section drawing.");
    auto dictionary = open<AcDbDictionary>(saved.namedObjectsDictionaryId());
    AcDbObjectId id;
    if (!dictionary->has(L"DSD_MANUAL_SECTION"))
        throw std::runtime_error("This DWG has no saved section definition. Create a new section instead.");
    check(dictionary->getAt(L"DSD_MANUAL_SECTION", id), "Could not find saved section definition.");
    auto record = open<AcDbXrecord>(id);
    resbuf *raw = nullptr;
    check(record->rbChain(&raw), "Could not read saved section definition.");
    std::unique_ptr<resbuf, Release> guard(raw);
    std::array<resbuf *, 7> values{};
    const int types[]{90, 1, 1, 10, 11, 40, 70};
    auto *item = raw;
    for (int i = 0; i < 7; ++i) {
        if (!item || item->restype != types[i])
            throw std::runtime_error("Invalid saved section definition.");
        values[i] = item;
        item = item->rbnext;
    }
    if (item || values[0]->resval.rlong != 1 || !values[1]->resval.rstring || !values[2]->resval.rstring ||
        (values[6]->resval.rint != 0 && values[6]->resval.rint != 1))
        throw std::runtime_error("Unsupported saved section definition.");
    if (key(values[1]->resval.rstring) != key(source_path(source).wstring()) ||
        key(values[2]->resval.rstring) != key(wide(handle(*open<AcDbBlockTableRecord>(space)))))
        throw std::runtime_error("Activate this section's original source drawing and layout before regenerating.");
    const auto &a = values[3]->resval.rpoint;
    const auto &b = values[4]->resval.rpoint;
    SectionDefinition definition{
        {a[0], a[1], a[2]}, {b[0], b[1], b[2]}, values[5]->resval.rreal, values[6]->resval.rint != 0};
    (void)dsd::geometry::SectionVolume{definition.first, definition.second, definition.depth, definition.reverse};
    return definition;
}

std::wstring edit_key(AcDbDatabase &db, AcDbObjectId space, const fs::path &path) {
    return std::to_wstring(reinterpret_cast<std::uintptr_t>(&db)) + L":" +
           wide(handle(*open<AcDbBlockTableRecord>(space))) + L":" + key(path.lexically_normal().wstring());
}

std::wstring record_key(const fs::path &path) {
    // Bounded, stable dictionary key. Payload path validation detects collisions.
    std::uint64_t hash = 14695981039346656037ULL;
    for (wchar_t ch : key(path.filename().wstring())) {
        hash ^= static_cast<std::uint16_t>(ch);
        hash *= 1099511628211ULL;
    }
    return L"SECTION_" + std::to_wstring(hash);
}

std::optional<SectionDefinition> read_pending(AcDbDatabase &db, AcDbObjectId space, const fs::path &path) {
    auto nod = open<AcDbDictionary>(db.namedObjectsDictionaryId());
    if (!nod->has(L"DSD_SECTION_REGIONS"))
        return {};
    AcDbObjectId id;
    check(nod->getAt(L"DSD_SECTION_REGIONS", id), "Could not find saved region edits.");
    auto dictionary = open<AcDbDictionary>(id);
    const auto name = record_key(path);
    if (!dictionary->has(name.c_str()))
        return {};
    check(dictionary->getAt(name.c_str(), id), "Could not find pending section region.");
    auto record = open<AcDbXrecord>(id);
    resbuf *raw = nullptr;
    check(record->rbChain(&raw), "Could not read pending section region.");
    std::unique_ptr<resbuf, Release> guard(raw);
    std::array<resbuf *, 7> values{};
    const int types[]{90, 1, 1, 10, 11, 40, 70};
    auto *item = raw;
    for (int i = 0; i < 7; ++i) {
        if (!item || item->restype != types[i])
            throw std::runtime_error("Invalid pending section region.");
        values[i] = item;
        item = item->rbnext;
    }
    if (item || values[0]->resval.rlong != 1 || !values[1]->resval.rstring || !values[2]->resval.rstring ||
        (values[6]->resval.rint != 0 && values[6]->resval.rint != 1))
        throw std::runtime_error("Unsupported pending section region.");
    if (key(values[1]->resval.rstring) != key(path.lexically_normal().wstring()))
        throw std::runtime_error("Pending section region key collision.");
    if (key(values[2]->resval.rstring) != key(wide(handle(*open<AcDbBlockTableRecord>(space)))))
        return {};
    const auto &a = values[3]->resval.rpoint;
    const auto &b = values[4]->resval.rpoint;
    SectionDefinition definition{
        {a[0], a[1], a[2]}, {b[0], b[1], b[2]}, values[5]->resval.rreal, values[6]->resval.rint != 0};
    (void)dsd::geometry::SectionVolume{definition.first, definition.second, definition.depth, definition.reverse};
    return definition;
}

SavedEdit &saved_edit(HWND owner, AcDbDatabase &db, AcDbObjectId space, const fs::path &path) {
    const auto id = edit_key(db, space, path);
    auto found = edits.find(id);
    if (found == edits.end()) {
        const auto generated = read_definition(path, db, space);
        SectionRegionState state(generated);
        if (const auto value = read_pending(db, space, path))
            state.edit(*value);
        found = edits.emplace(id, SavedEdit{acDocManager->document(&db), space, owner, path, std::move(state)}).first;
    }
    if (owner)
        found->second.owner = owner;
    return found->second;
}

void persist_edit(AcDbDatabase &db, const SavedEdit &edit) {
    // Validate any existing payload before updating its bounded dictionary key.
    (void)read_pending(db, edit.space, edit.path);
    Transaction transaction(db);
    auto *nod = get<AcDbDictionary>(db, db.namedObjectsDictionaryId(), AcDb::kForWrite);
    AcDbObjectId dictionaryId;
    const bool dirty = edit.region.needs_regeneration();
    if (!nod->has(L"DSD_SECTION_REGIONS")) {
        if (!dirty) {
            transaction.commit();
            return;
        }
        auto dictionary = std::make_unique<AcDbDictionary>();
        check(nod->setAt(L"DSD_SECTION_REGIONS", dictionary.get(), dictionaryId), "Could not save region edits.");
        adopted(db, dictionary.release());
    } else
        check(nod->getAt(L"DSD_SECTION_REGIONS", dictionaryId), "Could not access saved region edits.");
    auto *dictionary = get<AcDbDictionary>(db, dictionaryId, AcDb::kForWrite);
    const auto name = record_key(edit.path);
    AcDbObjectId id;
    if (!dirty) {
        if (dictionary->has(name.c_str())) {
            check(dictionary->remove(name.c_str(), id), "Could not clear generated region edits.");
            check(get<AcDbXrecord>(db, id, AcDb::kForWrite)->erase(), "Could not clear generated region record.");
        }
        transaction.commit();
        return;
    }
    AcDbXrecord *record = nullptr;
    if (dictionary->has(name.c_str())) {
        check(dictionary->getAt(name.c_str(), id), "Could not access pending region.");
        record = get<AcDbXrecord>(db, id, AcDb::kForWrite);
    } else {
        auto created = std::make_unique<AcDbXrecord>();
        check(dictionary->setAt(name.c_str(), created.get(), id), "Could not create pending region.");
        record = created.release();
        adopted(db, record);
    }
    const auto &def = edit.region.current();
    ads_point a{def.first.x, def.first.y, def.first.z}, b{def.second.x, def.second.y, def.second.z};
    const auto file = edit.path.lexically_normal().wstring();
    const auto space = wide(handle(*open<AcDbBlockTableRecord>(edit.space)));
    std::unique_ptr<resbuf, Release> data(acutBuildList(90, 1, 1, file.c_str(), 1, space.c_str(), 10, a, 11, b, 40,
                                                        def.depth, 70, def.reverse ? 1 : 0, 0));
    if (!data)
        throw std::bad_alloc{};
    check(record->setFromRbChain(*data), "Could not persist section region changes.");
    transaction.commit();
}

void show_edit(const SavedEdit &edit) {
    double units = 1;
    const auto &db = *edit.document->database();
    if (db.insunits() != AcDb::kUnitsUndefined)
        check(acdbGetUnitsConversion(AcDb::kUnitsMillimeters, db.insunits(), units),
              "Could not convert section preview units.");
    const auto &def = edit.region.current();
    const auto region =
        ManualSectionSelection::Region::Create({def.first.x * units, def.first.y * units, def.first.z * units},
                                               {def.second.x * units, def.second.y * units, def.second.z * units},
                                               {0, 0, 1}, def.depth * units, units, def.reverse ? 1 : 0);
    ManualSections::ShowSaved(edit.owner, edit.path.wstring(), edit.path.stem().c_str(),
                              {region, units, edit.document, edit.space});
}

void region_edited(HWND owner, const std::wstring &path, const ManualSections::Selection &selection) {
    try {
        auto &edit = saved_edit(owner, *selection.document->database(), selection.space, path);
        edit.region.edit(selection_definition(selection));
        queue({owner, selection.document, selection.space, Bridge::Action::SaveRegion, fs::path(path).stem().wstring(),
               path, edit.region.current()});
    } catch (const std::exception &error) {
        report(owner, {false, true, false, CString(error.what()), Bridge::Action::SaveRegion});
    }
}

AcDbObjectId make_layer(AcDbDatabase &db, const std::wstring &name, short color,
                        const std::optional<AcCmColor> &sourceColor = {}) {
    auto table = open<AcDbLayerTable>(db.layerTableId(), AcDb::kForWrite);
    AcDbObjectId id;
    if (table->has(name.c_str())) {
        check(table->getAt(name.c_str(), id), "Could not find section layer.");
        return id;
    }
    auto record = std::make_unique<AcDbLayerTableRecord>();
    check(record->setName(name.c_str()), "Invalid section layer name.");
    AcCmColor value;
    value.setColorIndex(color);
    check(record->setColor(sourceColor.value_or(value)), "Could not set layer color.");
    check(table->add(id, record.get()), "Could not create section layer.");
    record.release()->close();
    return id;
}

AcDbObjectId append(AcDbDatabase &db, std::unique_ptr<AcDbEntity> entity, AcDbObjectId layerId) {
    entity->setDatabaseDefaults(&db);
    check(entity->setLayer(layerId), "Could not set section entity layer.");
    auto table = open<AcDbBlockTable>(db.blockTableId());
    AcDbObjectId modelSpace;
    check(table->getAt(ACDB_MODEL_SPACE, modelSpace), "Could not find section model space.");
    auto owner = open<AcDbBlockTableRecord>(modelSpace, AcDb::kForWrite);
    AcDbObjectId id;
    check(owner->appendAcDbEntity(id, entity.get()), "Could not append section entity.");
    entity.release()->close();
    return id;
}

AcDbObjectId hidden_type(AcDbDatabase &db) {
    auto table = open<AcDbLinetypeTable>(db.linetypeTableId(), AcDb::kForWrite);
    auto record = std::make_unique<AcDbLinetypeTableRecord>();
    check(record->setName(L"DSD_SECTION_HIDDEN"), "Could not name hidden linetype.");
    check(record->setNumDashes(2), "Could not set dash count.");
    check(record->setDashLengthAt(0, 30), "Could not set dash length.");
    check(record->setDashLengthAt(1, -15), "Could not set dash gap.");
    check(record->setPatternLength(45), "Could not set dash pattern.");
    AcDbObjectId id;
    check(table->add(id, record.get()), "Could not add hidden linetype.");
    record.release()->close();
    return id;
}

void add_level(AcDbDatabase &db, const BuildingLevel &level, double width, AcDbObjectId layerId) {
    const double y = level.elevation_mm, x = -150, r = 60;
    append(db, std::make_unique<AcDbLine>(AcGePoint3d{x + r, y, 0}, AcGePoint3d{width, y, 0}), layerId);
    append(db, std::make_unique<AcDbCircle>(AcGePoint3d{x, y, 0}, AcGeVector3d::kZAxis, r), layerId);
    append(db, std::make_unique<AcDbLine>(AcGePoint3d{x - r, y, 0}, AcGePoint3d{x + r, y, 0}), layerId);
    append(db, std::make_unique<AcDbLine>(AcGePoint3d{x, y - r, 0}, AcGePoint3d{x, y + r, 0}), layerId);
    for (double sign : {1.0, -1.0}) {
        // Let AutoCAD extract an explicitly closed sector boundary. A raw hatch
        // vertex array does not carry AcDbPolyline's closed flag.
        auto boundary = std::make_unique<AcDbPolyline>(3);
        check(boundary->addVertexAt(0, {x, y}), "Could not start level marker sector.");
        check(boundary->addVertexAt(1, {x + sign * r, y}, std::tan(std::numbers::pi / 8)),
              "Could not draw level marker quarter arc.");
        check(boundary->addVertexAt(2, {x, y + sign * r}), "Could not finish level marker sector.");
        boundary->setClosed(true);
        const auto boundaryId = append(db, std::move(boundary), layerId);

        auto hatch = std::make_unique<AcDbHatch>();
        hatch->setDatabaseDefaults(&db);
        check(hatch->setPattern(AcDbHatch::kPreDefined, L"SOLID"), "Could not configure level marker fill.");
        check(hatch->setAssociative(false), "Could not configure level marker.");
        const auto id = append(db, std::move(hatch), layerId);
        auto stored = open<AcDbHatch>(id, AcDb::kForWrite);
        AcDbObjectIdArray boundaries;
        boundaries.append(boundaryId);
        check(stored->appendLoop(AcDbHatch::kExternal, boundaries), "Could not draw filled level quadrant.");
        check(stored->evaluateHatch(), "Could not evaluate level marker fill.");
        double area = 0;
        check(stored->getArea(area), "Could not verify level marker fill.");
        const double expectedArea = std::numbers::pi * r * r / 4;
        if (std::abs(area - expectedArea) > expectedArea * 1e-6)
            throw std::runtime_error("Level marker fill did not form a complete quarter circle.");
        // The non-associative hatch retains the extracted loop. Remove its
        // construction polyline so only the circle, cross and fill remain.
        check(open<AcDbPolyline>(boundaryId, AcDb::kForWrite)->erase(),
              "Could not remove level marker construction boundary.");
    }
    CString caption;
    caption.Format(L"%s  %+.3f m", level.name.c_str(), y / 1000);
    append(db, std::make_unique<AcDbText>(AcGePoint3d{x, y + 110, 0}, caption, AcDbObjectId::kNull, 75), layerId);
}

void write_drawing(AcDbDatabase &output, AcDbDatabase &source, SectionProjection &projection, const SectionPlan &plan,
                   const std::wstring &name) {
    check(output.setInsunits(AcDb::kUnitsMillimeters), "Could not set output units.");
    const auto hidden = hidden_type(output);
    // Generated network outlines are ByLayer. Their visible color may differ
    // from the registration palette and may be an RGB True Color.
    std::map<std::wstring, AcCmColor> sourceColors;
    {
        auto layers = open<AcDbLayerTable>(source.layerTableId());
        for (const auto &curve : projection.curves) {
            if (sourceColors.contains(curve.layer) || !layers->has(curve.layer.c_str()))
                continue;
            AcDbObjectId id;
            check(layers->getAt(curve.layer.c_str(), id), "Could not find source network layer.");
            sourceColors.emplace(curve.layer, open<AcDbLayerTableRecord>(id)->color());
        }
    }
    AcDbExtents bounds;
    for (auto &curve : projection.curves) {
        AcDbExtents extents;
        check(curve.entity->getGeomExtents(extents), "Could not measure section geometry.");
        bounds.addExt(extents);
        const auto sourceColor = sourceColors.find(curve.layer);
        const bool byLayer = sourceColor != sourceColors.end();
        const auto layerId = make_layer(output, curve.layer, curve.color,
                                        byLayer ? std::optional<AcCmColor>(sourceColor->second) : std::nullopt);
        const auto id = append(output, std::move(curve.entity), layerId);
        auto stored = open<AcDbEntity>(id, AcDb::kForWrite);
        check(stored->setColorIndex(byLayer ? 256 : curve.color), "Could not preserve network color.");
        if (curve.hidden)
            check(stored->setLinetype(hidden), "Could not assign hidden linetype.");
        else
            check(stored->setLinetype(L"Continuous"), "Could not assign visible linetype.");
    }
    const auto notes = make_layer(output, L"DSD_SECTION_LEVELS", 7);
    if (plan.level) {
        add_level(output, plan.level->level, plan.volume.width(), notes);
        bounds.addPoint({-400, plan.level->level.elevation_mm - 100, 0});
        bounds.addPoint({plan.volume.width(), plan.level->level.elevation_mm + 250, 0});
    }
    if (plan.above) {
        add_level(output, *plan.above, plan.volume.width(), notes);
        bounds.addPoint({-400, plan.above->elevation_mm + 250, 0});
        bounds.addPoint({plan.volume.width(), plan.above->elevation_mm, 0});
    }
    const double titleY = bounds.maxPoint().y + 250;
    append(output, std::make_unique<AcDbText>(AcGePoint3d{0, titleY, 0}, name.c_str(), AcDbObjectId::kNull, 100),
           notes);
    bounds.addPoint({0, titleY + 150, 0});
    const auto minimum = bounds.minPoint(), maximum = bounds.maxPoint();
    const auto center = minimum + (maximum - minimum) * .5;
    const double size = (std::max)(1000.0, (std::max)(maximum.y - minimum.y, (maximum.x - minimum.x) * .75) * 1.3);
    auto table = open<AcDbViewportTable>(output.viewportTableId());
    AcDbObjectId id;
    check(table->getAt(L"*Active", id), "Could not find output viewport.");
    auto viewport = open<AcDbViewportTableRecord>(id, AcDb::kForWrite);
    viewport->setViewDirection(AcGeVector3d::kZAxis);
    viewport->setTarget(center);
    viewport->setCenterPoint({0, 0});
    viewport->setHeight(size);
    viewport->setWidth(size * 1.5);
}

struct TemporaryFile {
    fs::path path;

    ~TemporaryFile() {
        if (!path.empty())
            ::DeleteFileW(path.c_str());
    }
};

void save_drawing(AcDbDatabase &db, const fs::path &destination, bool replace) {
    fs::create_directories(destination.parent_path());
    wchar_t filename[MAX_PATH + 1]{};
    if (!::GetTempFileNameW(destination.parent_path().c_str(), L"DSD", 0, filename))
        throw std::runtime_error("Could not create a temporary file in the Sections folder.");
    TemporaryFile temporary{filename};
    const auto dwg = destination.parent_path() / (L"~DSD-" + temporary.path.filename().wstring() + L".dwg");
    if (!::MoveFileW(temporary.path.c_str(), dwg.c_str()))
        throw std::runtime_error("Could not name temporary section file.");
    temporary.path = dwg;
    check(db.saveAs(dwg.c_str(), false), "Could not save section drawing.");
    if (!replace) {
        for (const auto &entry : fs::directory_iterator(destination.parent_path()))
            if (key(entry.path().filename().wstring()) == key(destination.filename().wstring()))
                throw std::runtime_error("Section name already exists.");
    }
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!::MoveFileExW(dwg.c_str(), destination.c_str(), flags))
        throw std::runtime_error("Could not publish section DWG. Close it if it is already open and retry.");
    temporary.path.clear();
}

void open_file(void *value) {
    std::unique_ptr<Pending> request(static_cast<Pending *>(value));
    try {
        check(acDocManager->appContextOpenDocument(request->file.c_str()), "Could not open section drawing.");
        report(request->owner, {false, true, true, CString(request->name.c_str()) + L" opened.", Bridge::Action::Open});
    } catch (const std::exception &error) {
        report(request->owner, {false, true, false, CString(error.what()), Bridge::Action::Open});
    }
}

class RegionHistory final : public AcEditorReactor {
    void commandEnded(const ACHAR *command) override {
        CString name(command);
        name.MakeUpper();
        name.TrimLeft(L"_.");
        if (name != L"U" && name != L"UNDO" && name != L"REDO" && name != L"MREDO")
            return;
        auto *doc = acDocManager->mdiActiveDocument();
        if (!doc || pending)
            return;
        try {
            for (auto &[id, edit] : edits) {
                if (edit.document != doc || edit.space != doc->database()->currentSpaceId())
                    continue;
                edit.region.edit(
                    read_pending(*doc->database(), edit.space, edit.path).value_or(edit.region.generated_definition()));
                if (ManualSections::SavedVisible(edit.path.wstring()))
                    show_edit(edit);
                report(edit.owner, {false, true, true, L"Section region history updated.", Bridge::Action::SaveRegion});
            }
        } catch (const std::exception &error) {
            acutPrintf(L"\nSection region history: %hs", error.what());
        }
    }
} history;

class Documents final : public AcApDocManagerReactor {
    void documentToBeDestroyed(AcApDocument *doc) override {
        std::erase_if(edits, [&](const auto &pair) { return pair.second.document == doc; });
        if (pending && pending->document == doc) {
            report(pending->owner,
                   {false, true, false, L"Section operation cancelled because its source drawing closed.",
                    pending->action});
            pending.reset();
            ManualSections::EnableEditing(true);
        }
    }

    void documentBecameCurrent(AcApDocument *doc) override {
        if (pending && pending->document != doc) {
            report(pending->owner,
                   {false, true, false, L"Section operation cancelled because the active drawing changed.",
                    pending->action});
            pending.reset();
            ManualSections::EnableEditing(true);
        }
        for (const auto &[owner, state] : statuses)
            if (::IsWindow(owner))
                ::PostMessage(owner, Bridge::Changed, 0, 0);
    }
} documents;
} // namespace

void Initialize() {
    Bridge::SetHandlers({generate, action, status, list, validate, detach});
    ManualSections::SetSavedChangedHandler(region_edited);
    acDocManager->addReactor(&documents);
    acedEditor->addReactor(&history);
}

void Shutdown() {
    Bridge::SetHandlers({});
    ManualSections::SetSavedChangedHandler(nullptr);
    ManualSections::HideOwned(nullptr);
    ManualSections::EnableEditing(true);
    edits.clear();
    acedEditor->removeReactor(&history);
    acDocManager->removeReactor(&documents);
    pending.reset();
    statuses.clear();
}

void ExecutePending() {
    if (!pending)
        return;
    const auto request = *pending;
    pending.reset();

    struct EditingGuard {
        ~EditingGuard() {
            ManualSections::EnableEditing(true);
        }
    } guard;

    try {
        if (!::IsWindow(request.owner) || acDocManager->mdiActiveDocument() != request.document ||
            request.document->database()->currentSpaceId() != request.space)
            throw std::runtime_error("Activate the section's source drawing and layout, then retry.");
        auto &source = *request.document->database();
        if (request.action == Bridge::Action::Open) {
            acDocManager->executeInApplicationContext(open_file, new Pending(request));
            return;
        }
        if (request.action == Bridge::Action::ToggleRegion || request.action == Bridge::Action::ReverseRegion ||
            request.action == Bridge::Action::SaveRegion) {
            auto &edit = saved_edit(request.owner, source, request.space, request.file);
            if (request.action == Bridge::Action::ToggleRegion) {
                if (ManualSections::SavedVisible(request.file.wstring()))
                    ManualSections::HideSaved(request.file.wstring());
                else
                    show_edit(edit);
            } else {
                if (request.action == Bridge::Action::ReverseRegion) {
                    auto definition = edit.region.current();
                    definition.reverse = !definition.reverse;
                    edit.region.edit(definition);
                }
                persist_edit(source, edit);
                if (ManualSections::SavedVisible(request.file.wstring()))
                    show_edit(edit);
            }
            CString message = request.action == Bridge::Action::ToggleRegion ? L"Section region visibility updated."
                              : edit.region.needs_regeneration()
                                  ? L"Section region updated. Regenerate to apply changes."
                                  : L"Section region restored to its generated definition.";
            report(request.owner, {false, true, true, message, request.action});
            return;
        }
        if (request.action == Bridge::Action::Remove) {
            require_closed(request.file);
            if (!::DeleteFileW(request.file.c_str()))
                throw std::runtime_error("Could not delete section DWG. Close it first.");
            ManualSections::HideSaved(request.file.wstring());
            const auto found = edits.find(edit_key(source, request.space, request.file));
            if (found != edits.end()) {
                found->second.region.generated();
                persist_edit(source, found->second);
                edits.erase(found);
            }
            report(request.owner, {false, true, true, CString(request.name.c_str()) + L" deleted.", request.action});
            return;
        }
        auto work = request;
        if (request.action == Bridge::Action::Regenerate) {
            require_closed(work.file);
            work.definition = saved_edit(work.owner, source, work.space, work.file).region.current();
        } else {
            const auto error = validate(work.name.c_str());
            if (!error.IsEmpty())
                throw std::runtime_error(CT2A(error, CP_UTF8));
        }
        double scale = 1;
        if (source.insunits() != AcDb::kUnitsUndefined)
            check(acdbGetUnitsConversion(source.insunits(), AcDb::kUnitsMillimeters, scale),
                  "Could not convert drawing units.");
        auto &app = DuctUi::Application();
        std::vector<BuildingLevel> levels;
        if (app.project_information())
            levels = app.project_information()->building_levels;
        const auto boundaries = MultiLevelDrawingReader{}.ReadLevels(source, levels, scale, true);
        const auto plan = plan_section(*work.definition, boundaries, levels);
        const auto docKey = std::to_string(reinterpret_cast<std::uintptr_t>(&source)) + ":" +
                            handle(*open<AcDbBlockTableRecord>(work.space));
        std::vector<dsd::application::Model3DSolid> solids;
        for (const auto &[id, record] : app.registered_networks()) {
            if (record.network.document_key != docKey)
                continue;
            Persistence::RequireConsistentSources(id);
            auto generated = prepare_section_solids(app.registered_network_record(id), plan);
            solids.insert(solids.end(), std::make_move_iterator(generated.begin()),
                          std::make_move_iterator(generated.end()));
        }
        if (solids.empty())
            throw std::runtime_error("No registered network models are available on this drawing level/layout.");
        auto projection = ProjectSection(solids, plan.volume);
        if (projection.curves.empty())
            throw std::runtime_error("No modeled network geometry intersects the section volume.");
        AcDbDatabase output(true, false);
        write_drawing(output, source, projection, plan, work.name);
        store_definition(output, source, work);
        save_drawing(output, work.file, work.action == Bridge::Action::Regenerate);
        CString message(work.name.c_str());
        message += work.action == Bridge::Action::Regenerate ? L" regenerated. " : L" generated. ";
        if (!plan.level)
            message += L"No level information; no vertical limits were applied. ";
        message += L"Use Open to view the saved drawing.";
        auto &edit = saved_edit(work.owner, source, work.space, work.file);
        edit.region.edit(*work.definition);
        edit.region.generated();
        try {
            persist_edit(source, edit);
        } catch (const std::exception &error) {
            message += L" Pending region state could not be cleared: ";
            message += CString(error.what());
        }
        if (work.action == Bridge::Action::Generate)
            ManualSectionSelection::Clear(work.owner);
        if (work.action == Bridge::Action::Generate || ManualSections::SavedVisible(work.file.wstring())) {
            try {
                show_edit(edit);
            } catch (const std::exception &error) {
                message += L" Region preview could not be shown: ";
                message += CString(error.what());
            }
        }
        report(work.owner, {false, true, true, message, work.action});
        acutPrintf(L"\nSection saved: %s (%d visible, %d hidden curves)", work.file.c_str(), projection.visible,
                   projection.hidden);
    } catch (const std::exception &error) {
        report(request.owner, {false, true, false, CString(error.what()), request.action});
    }
}
} // namespace Autocad::SectionGeneration
