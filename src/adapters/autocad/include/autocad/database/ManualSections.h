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
} // namespace Autocad::ManualSections
