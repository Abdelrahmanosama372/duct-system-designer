#pragma once
#include "application/application.hpp"
#include "autocad/ui/platform/Mfc.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

// UI draft and edit mode accompany the application-memory project registration.
namespace ProjectInfo {
enum Field : size_t {
    ProjectName,
    ProjectNumber,
    BuildingName,
    ProjectAddress,
    ClientName,
    OrganizationName,
    Author,
    LevelName,
    DrawingNumber,
    Revision,
    AdditionalInformation,
    Count
};

inline constexpr std::array<const wchar_t *, Count> Labels = {
    L"Project name:",          L"Project number:", L"Building name:", L"Project address:", L"Client name:",
    L"Organization name:",     L"Author:",         L"Level name:",    L"Drawing number:",  L"Revision:",
    L"Additional information:"};
inline constexpr std::array<const wchar_t *, Count> Placeholders = {L"Enter project name",
                                                                    L"e.g. PRJ-001",
                                                                    L"Enter building name",
                                                                    L"Enter project address",
                                                                    L"Enter client name",
                                                                    L"Enter organization name",
                                                                    L"Enter author name",
                                                                    L"e.g. Ground floor",
                                                                    L"Enter drawing number",
                                                                    L"e.g. A",
                                                                    L""};
std::array<CString, Count> &Draft();
std::array<CString, Count> &Saved();
bool &Editing();
void ReloadFromApplication();
dsd::application::DsdApplication &Application();
void RegisterProjectInformation();

struct RectangleArea {
    std::array<std::array<double, 2>, 4> vertices{};
    std::array<double, 3> normal{0, 0, 1};
    double plane_elevation = 0;
    std::string space_handle;
    bool operator==(const RectangleArea &) const = default;
};

struct LevelDraft {
    dsd::application::BuildingLevel record;
    std::optional<RectangleArea> rectangle;
    bool operator==(const LevelDraft &) const = default;
};

struct LevelEditor {
    std::optional<LevelDraft> level;
    bool adding = false, busy = false;
    std::uint64_t token = 0;
    CString message, elevation;
};

std::vector<LevelDraft> &Levels();
std::vector<LevelDraft> &SavedLevels();
LevelEditor &Editor();
void BeginLevel(const std::string &id = {});
void CancelLevel();
void SaveLevel(CString name, CString elevation);
void DeleteLevel(const std::string &id);
std::wstring LevelDeletionWarning(const std::string &id);
void CancelChanges();
using AreaHandler = bool (*)(HWND);
void SetAreaHandler(AreaHandler handler);
void SetAreaPreviewClearHandler(void (*handler)());
bool PickArea(HWND window);
using PrepareLevelsHandler = void (*)(std::vector<LevelDraft> &);
void SetPrepareLevelsHandler(PrepareLevelsHandler handler);
using DependencyCheck = std::function<std::wstring(const std::string &)>;
void SetLevelDependencyCheck(DependencyCheck check);
void Reset();
} // namespace ProjectInfo

inline constexpr UINT WM_DSD_LEVEL_AREA_CHANGED = WM_APP + 96;
