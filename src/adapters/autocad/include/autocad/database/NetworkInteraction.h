#pragma once
#include "dbid.h"
#include <optional>
#include <string>
#include <vector>
#include "application/network_persistence.hpp"
class AcDbDatabase;

namespace Autocad::Network {
struct VisualizationIdentity {
    std::wstring network_id, visualization_id, item_id, type;
};
void Initialize(void* app_id);
void Shutdown();
void ForgetPersistentNetwork(const dsd::application::DuctNetwork& network);
void ExecutePendingAction();
void IdentifyVisualization();
void RebindPersistentNetwork(AcDbDatabase& database,
    dsd::application::persistence::NetworkRecord& record);
std::optional<VisualizationIdentity> ResolveVisualization(AcDbObjectId entity);
// Only entities belonging to the currently owned draft may be edited.
std::optional<VisualizationIdentity> ResolveCurrentVisualization(AcDbObjectId entity);
std::vector<AcDbObjectId> LevelVisualizationEntities(const std::string& network_id,
                                                    const std::string& anchor_visualization_id);
} // namespace Autocad::Network
