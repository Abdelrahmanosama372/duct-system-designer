#pragma once
#include "autocad/ui/model/ManualSectionRegion.h"
#include "autocad/ui/platform/Mfc.h"
#include "dbid.h"
#include <optional>
class AcApDocument;

namespace Autocad::ManualSections {
void Initialize();
void Shutdown();
void ExecutePendingPick();

struct Selection {
    ManualSectionSelection::Region region;
    double units_per_mm;
    AcApDocument *document;
    AcDbObjectId space;
};

std::optional<Selection> Current(HWND owner);
using SavedChangedHandler = void (*)(HWND, const std::wstring &, const Selection &);
void SetSavedChangedHandler(SavedChangedHandler handler);
void ShowSaved(HWND owner, const std::wstring &path, const CString &name, const Selection &selection,
               bool activate = false);
void HideSaved(const std::wstring &path);
void HideOwned(HWND owner);
bool SavedVisible(const std::wstring &path);
void EnableEditing(bool enabled);
} // namespace Autocad::ManualSections
