#include "autocad/commands/UiCommands.h"
#include "autocad/database/DrawingPersistence.h"
#include "autocad/database/LevelAreas.h"
#include "autocad/database/ManualSections.h"
#include "autocad/database/NetworkInteraction.h"
#include "autocad/database/SectionDiagnostic.h"
#include "autocad/database/SectionGeneration.h"
#include "autocad/ui/Designer.h"
#include "autocad/ui/platform/ObjectArx.h"

namespace {
void ShowDesignerPalette() {
    DuctUi::Show();
}

void HideDesignerPalette() {
    DuctUi::Hide();
}

void ShowProjectInformationPalette() {
    DuctUi::Show(DuctUi::Panel::ProjectInformation);
}

void ShowDrawingGenerationPalette() {
    DuctUi::Show(DuctUi::Panel::DrawingGeneration);
}

void ShowReportsPalette() {
    DuctUi::Show(DuctUi::Panel::Reports);
}

void ShowPropertiesPalette() {
    DuctUi::Show(DuctUi::Panel::Properties);
}

void ShowNetworkPalette() {
    DuctUi::Show(DuctUi::Panel::Network);
}

void HideNetworkPalette() {
    DuctUi::SelectProjectInformation();
}
} // namespace

void Autocad::Commands::RegisterUiCommands(void *app_id) {
    Autocad::Network::Initialize(app_id);
    Autocad::LevelAreas::Initialize();
    Autocad::ManualSections::Initialize();
    Autocad::SectionGeneration::Initialize();
    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DSD_GENERATE_SECTION", L"DSD_GENERATE_SECTION", ACRX_CMD_MODAL,
                            Autocad::SectionGeneration::ExecutePending);
    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DSD_SECTION_TEST", L"DSD_SECTION_TEST", ACRX_CMD_MODAL,
                            Autocad::SectionDiagnostic::Execute);
    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DSD_SELECT_SECTION_REGION", L"DSD_SELECT_SECTION_REGION",
                            ACRX_CMD_MODAL | ACRX_CMD_REDRAW, Autocad::ManualSections::ExecutePendingPick);
    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DSD_PICK_LEVEL_AREA", L"DSD_PICK_LEVEL_AREA",
                            ACRX_CMD_MODAL | ACRX_CMD_REDRAW, Autocad::LevelAreas::ExecutePendingPick);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DSD_RECOVER_NETWORKS", L"DSD_RECOVER_NETWORKS",
                            ACRX_CMD_MODAL | ACRX_CMD_REDRAW, Autocad::Persistence::RecoverCurrentDrawing);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DSD_NETWORK_ACTION", L"DSD_NETWORK_ACTION",
                            ACRX_CMD_MODAL | ACRX_CMD_REDRAW, Autocad::Network::ExecutePendingAction);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DUCT_VIS_INFO", L"DUCT_VIS_INFO", ACRX_CMD_MODAL,
                            Autocad::Network::IdentifyVisualization);
    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DUCT_PANEL", L"DUCT_PANEL", ACRX_CMD_MODAL, ShowDesignerPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DUCT_PANEL_CLOSE", L"DUCT_PANEL_CLOSE", ACRX_CMD_MODAL,
                            HideDesignerPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"NETWORK_PANEL", L"NETWORK_PANEL", ACRX_CMD_MODAL, ShowNetworkPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"NETWORK_PANEL_CLOSE", L"NETWORK_PANEL_CLOSE", ACRX_CMD_MODAL,
                            HideNetworkPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"PROPERTIES_PANEL", L"PROPERTIES_PANEL", ACRX_CMD_MODAL,
                            ShowPropertiesPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"REPORTS_PANEL", L"REPORTS_PANEL", ACRX_CMD_MODAL, ShowReportsPalette);
    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"BOQ_PANEL", L"BOQ_PANEL", ACRX_CMD_MODAL, ShowReportsPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"PROJECT_INFO_PANEL", L"PROJECT_INFO_PANEL", ACRX_CMD_MODAL,
                            ShowProjectInformationPalette);

    acedRegCmds->addCommand(L"DUCT_SYSTEM", L"DRAWING_GENERATION_PANEL", L"DRAWING_GENERATION_PANEL", ACRX_CMD_MODAL,
                            ShowDrawingGenerationPalette);

    Autocad::Persistence::Initialize();
}

void Autocad::Commands::UnregisterUiCommands() {
    Autocad::SectionGeneration::Shutdown();
    Autocad::ManualSections::Shutdown();
    Autocad::LevelAreas::Shutdown();
    Autocad::Persistence::Shutdown();
    Autocad::Network::Shutdown();
    acedRegCmds->removeGroup(L"DUCT_SYSTEM");
}
