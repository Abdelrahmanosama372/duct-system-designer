#pragma once
#include "application/application.hpp"
#include <cstdint>
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/ProjectInformation.h"

namespace DuctUi {
struct DrawingSession {
    std::uint64_t identity = 0;
    dsd::application::DsdApplication application;
    std::vector<NetworkDraft> networks;
    NetworkDraftSession draft;
    int next_id = 1;
    std::array<CString,ProjectInfo::Count> project_draft{}, project_saved{};
    bool project_editing = true;
    std::vector<ProjectInfo::LevelDraft> level_draft,level_saved;
    ProjectInfo::LevelEditor level_editor;
};
using DrawingKeyProvider = void* (*)();
void SetDamperPressureLossTables(std::shared_ptr<const dsd::pressureloss::PressureLossTablesManager> tables);
void SetDrawingKeyProvider(DrawingKeyProvider provider);
DrawingSession& Session();
DrawingSession* FindDrawingSession(void* key);
void ReleaseDrawingSession(void* key);
void ClearDrawingSessions();
dsd::application::DsdApplication& Application();
}
