#pragma once

namespace Autocad::VisualizationSelection {
void Initialize(void *app_id);
void Shutdown();
// Defer drawing deselection and focus handoff until the drawing command returns.
void CompleteEdit();
} // namespace Autocad::VisualizationSelection
