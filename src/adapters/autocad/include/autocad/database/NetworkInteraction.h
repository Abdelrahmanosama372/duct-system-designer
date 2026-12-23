#pragma once
#include "application/network_persistence.hpp"
#include "dbid.h"
#include "dbmain.h"
#include <optional>
#include <string>
#include <vector>
class AcDbDatabase;

namespace Autocad::Network {
struct VisualizationIdentity {
    std::wstring network_id, visualization_id, item_id, type;
};

struct AnalysisLocation {
    std::vector<AcDbObjectId> entities;
    AcDbExtents bounds;
    double minimum_view_size;
};

AnalysisLocation ResolveAnalysisLocation(const std::string &item_id);

void Initialize(void *app_id);
void Shutdown();
void ForgetPersistentNetwork(const dsd::application::DuctNetwork &network);
void ExecutePendingAction();
void IdentifyVisualization();
void RebindPersistentNetwork(AcDbDatabase &database, dsd::application::persistence::NetworkRecord &record);
std::optional<VisualizationIdentity> ResolveVisualization(AcDbObjectId entity);
// Only entities belonging to the currently owned draft may be edited.
std::optional<VisualizationIdentity> ResolveCurrentVisualization(AcDbObjectId entity);
std::vector<AcDbObjectId> LevelVisualizationEntities(const std::string &network_id,
                                                     const std::string &anchor_visualization_id);
} // namespace Autocad::Network
