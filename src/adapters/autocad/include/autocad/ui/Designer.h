#pragma once

// Call on AutoCAD's UI thread after the ObjectARX module has initialized.
namespace DuctUi {
enum class Panel { ProjectInformation, Network, Properties, DrawingGeneration, Analysis, Reports };
void Show(); // Reopen without changing the active tab.
void Show(Panel panel);
// Visible floating palette bounds in screen pixels; docked palettes already reduce the drawing viewport.
bool FloatingPaletteBounds(int &left, int &top, int &right, int &bottom);
void Hide();                     // Keep all form values and tab selections.
void SelectProjectInformation(); // Compatibility behavior of NETWORK_PANEL_CLOSE.
void Shutdown();                 // Destroy windows before unloading MFC/fonts.
} // namespace DuctUi
