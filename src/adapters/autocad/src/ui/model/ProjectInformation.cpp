#include "autocad/ui/model/ProjectInformation.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <stdexcept>

namespace {
ProjectInfo::AreaHandler areaHandler = nullptr;
void (*clearAreaPreview)() = nullptr;
ProjectInfo::PrepareLevelsHandler prepareLevelsHandler = nullptr;
ProjectInfo::DependencyCheck dependencyCheck;
std::uint64_t nextEditorToken = 0;

std::wstring Text(const CString &value) {
    return {value.GetString(), static_cast<std::size_t>(value.GetLength())};
}
} // namespace

namespace ProjectInfo {
std::array<CString, Count> &Draft() {
    return DuctUi::Session().project_draft;
}

std::array<CString, Count> &Saved() {
    return DuctUi::Session().project_saved;
}

bool &Editing() {
    return DuctUi::Session().project_editing;
}

void ReloadFromApplication() {
    Levels().clear();
    SavedLevels().clear();
    CancelLevel();
    const auto &info = Application().project_information();
    if (!info) {
        Draft() = {};
        Saved() = {};
        Editing() = true;
        return;
    }
    Draft() = {info->project_name.c_str(),
               info->project_number.c_str(),
               info->building_name.c_str(),
               info->project_address.c_str(),
               info->client_name.c_str(),
               info->organization_name.c_str(),
               info->author.c_str(),
               info->level_name.c_str(),
               info->drawing_number.c_str(),
               info->revision.c_str(),
               info->additional_information.c_str()};
    for (const auto &level : info->building_levels)
        Levels().push_back({level, {}});
    SavedLevels() = Levels();
    Saved() = Draft();
    Editing() = false;
}

dsd::application::DsdApplication &Application() {
    return DuctUi::Application();
}

void RegisterProjectInformation() {
    if (Editor().level)
        throw std::invalid_argument("Save or cancel the open level form first.");
    auto levels = Levels();
    NetworkActions::CommitDrawingChange([&] {
        if (prepareLevelsHandler)
            prepareLevelsHandler(levels);
        std::vector<dsd::application::BuildingLevel> records;
        for (const auto &level : levels)
            records.push_back(level.record);
        Application().register_project_information({
            .project_name = Text(Draft()[ProjectName]),
            .project_number = Text(Draft()[ProjectNumber]),
            .building_name = Text(Draft()[BuildingName]),
            .project_address = Text(Draft()[ProjectAddress]),
            .client_name = Text(Draft()[ClientName]),
            .organization_name = Text(Draft()[OrganizationName]),
            .author = Text(Draft()[Author]),
            .level_name = Text(Draft()[LevelName]),
            .drawing_number = Text(Draft()[DrawingNumber]),
            .revision = Text(Draft()[Revision]),
            .additional_information = Text(Draft()[AdditionalInformation]),
            .building_levels = std::move(records),
        });
        Levels() = levels;
        SavedLevels() = levels;
        Saved() = Draft();
        Editing() = false;
    });
}

void Reset() {
    for (auto &value : Draft())
        value.Empty();
    for (auto &value : Saved())
        value.Empty();
    Levels().clear();
    SavedLevels().clear();
    CancelLevel();
    Editing() = true;
    Application().clear_project_information();
}

std::vector<LevelDraft> &Levels() {
    return DuctUi::Session().level_draft;
}

std::vector<LevelDraft> &SavedLevels() {
    return DuctUi::Session().level_saved;
}

LevelEditor &Editor() {
    return DuctUi::Session().level_editor;
}

void SetAreaHandler(AreaHandler handler) {
    areaHandler = handler;
}

void SetAreaPreviewClearHandler(void (*handler)()) {
    clearAreaPreview = handler;
}

void SetPrepareLevelsHandler(PrepareLevelsHandler handler) {
    prepareLevelsHandler = handler;
}

void SetLevelDependencyCheck(DependencyCheck check) {
    dependencyCheck = std::move(check);
}

void BeginLevel(const std::string &id) {
    if (!Editing() || Editor().busy)
        return;
    LevelDraft level;
    if (!id.empty()) {
        const auto found =
            std::find_if(Levels().begin(), Levels().end(), [&](const auto &item) { return item.record.id == id; });
        if (found == Levels().end())
            throw std::invalid_argument("This level is no longer available.");
        level = *found;
    }
    Editor() = {level, id.empty(), false, ++nextEditorToken, {}};
    Editor().elevation.Format(L"%.12g", level.record.elevation_mm);
}

void CancelLevel() {
    if (clearAreaPreview)
        clearAreaPreview();
    Editor() = {};
    Editor().token = ++nextEditorToken;
}

void SaveLevel(CString name, CString elevation) {
    auto &editor = Editor();
    if (!Editing() || !editor.level || editor.busy)
        return;
    name.Trim();
    elevation.Trim();
    if (name.IsEmpty())
        throw std::invalid_argument("Enter a level name.");
    for (const auto &level : Levels())
        if (CString(level.record.name.c_str()).CompareNoCase(name) == 0 &&
            (editor.adding || level.record.id != editor.level->record.id))
            throw std::invalid_argument("Level names must be unique within the project.");
    wchar_t *end = nullptr;
    const auto value = std::wcstod(elevation, &end);
    if (elevation.IsEmpty() || end == elevation.GetString() || *end || !std::isfinite(value))
        throw std::invalid_argument("Enter a finite elevation in millimeters.");
    auto level = *editor.level;
    level.record.name = Text(name);
    level.record.elevation_mm = value;
    if (editor.adding) {
        if (Levels().size() >= 1000)
            throw std::invalid_argument("A project supports at most 1,000 building levels.");
        unsigned number = 1;
        do {
            level.record.id = "LVL-" + std::to_string(number++);
        } while (std::any_of(Levels().begin(), Levels().end(),
                             [&](const auto &item) { return item.record.id == level.record.id; }) ||
                 std::any_of(SavedLevels().begin(), SavedLevels().end(),
                             [&](const auto &item) { return item.record.id == level.record.id; }));
        Levels().push_back(std::move(level));
    } else {
        const auto found = std::find_if(Levels().begin(), Levels().end(),
                                        [&](const auto &item) { return item.record.id == level.record.id; });
        if (found == Levels().end())
            throw std::invalid_argument("This level is no longer available.");
        *found = std::move(level);
    }
    CancelLevel();
}

std::wstring LevelDeletionWarning(const std::string &id) {
    return dependencyCheck ? dependencyCheck(id) : std::wstring{};
}

void DeleteLevel(const std::string &id) {
    if (!Editing() || Editor().busy)
        return;
    {
        const auto reason = LevelDeletionWarning(id);
        if (!reason.empty())
            throw std::runtime_error("This level is used by other application data and cannot be deleted.");
    }
    std::erase_if(Levels(), [&](const auto &item) { return item.record.id == id; });
    if (Editor().level && Editor().level->record.id == id)
        CancelLevel();
}

void CancelChanges() {
    Draft() = Saved();
    Levels() = SavedLevels();
    CancelLevel();
    Editing() = !Application().project_information().has_value();
}

bool PickArea(HWND window) {
    if (!Editing() || !Editor().level || Editor().busy)
        return false;
    if (areaHandler)
        return areaHandler(window);
    Editor().message = L"Area selection requires AutoCAD.";
    return false;
}
} // namespace ProjectInfo
