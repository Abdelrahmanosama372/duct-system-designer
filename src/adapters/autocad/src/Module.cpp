
#ifndef _AFXEXT
#define _AFXEXT
#endif

#include <afxcmn.h>
#include <afxdllx.h>
#include <afxext.h>
#include <afxpriv.h>
#include <afxrich.h>
#include <afxwin.h>

#include "autocad/commands/UiCommands.h"
#include "autocad/ui/Designer.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/PropertiesSession.h"
#include "autocad/ui/panels/PanelFactory.h"
#include "autocad/ui/style/Theme.h"

#include "adui.h"
#include "aduiMessage.h"

#include "AcExtensionModule.h"
#include "aced.h"
#include "acutads.h"
#include "rxmfcapi.h"
#include "rxregsvc.h"

#include "aduiDock.h"
#include "aduiPalette.h"
#include "aduiPaletteSet.h"

// Share AutoCAD's MFC application state, as required by AdUi control bars.
AC_IMPLEMENT_EXTENSION_MODULE(DuctModule);

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    UNREFERENCED_PARAMETER(reserved);

    if (reason == DLL_PROCESS_ATTACH)
        return DuctModule.AttachInstance(instance) ? TRUE : FALSE;

    if (reason == DLL_PROCESS_DETACH)
        DuctModule.DetachInstance();

    return TRUE;
}

namespace {
void DuctLog(const wchar_t *message) {
    OutputDebugStringW(message);
    OutputDebugStringW(L"\n");
}

} // namespace

extern "C" AcRx::AppRetCode acrxEntryPoint(AcRx::AppMsgCode msg, void *appId) {
    switch (msg) {
    case AcRx::kInitAppMsg:

        DuctLog(L"ARX initialization started: duct_system_designer");

        InitAdUiDLL();
        if (Fonts::LoadForModule(DuctModule.ModuleResourceInstance()))
            DuctLog(L"Inter Regular, Medium and SemiBold loaded privately");
        else
            DuctLog(L"Some bundled Inter fonts are unavailable; using Segoe UI fallback");
        UiStyle::StartGraphics();

        acrxDynamicLinker->unlockApplication(appId);
        acrxDynamicLinker->registerAppMDIAware(appId);

        Autocad::Commands::RegisterUiCommands(appId);

        DuctLog(L"ARX initialization completed");

        break;

    case AcRx::kUnloadAppMsg:

        DuctLog(L"ARX unloading");

        NetworkSession::StopNotifications();
        PropertiesSession::StopNotifications();
        Autocad::Commands::UnregisterUiCommands();

        DuctUi::Shutdown();
        NetworkSession::Reset();
        ResetProjectInformationState();
        DuctUi::ClearDrawingSessions();
        UiStyle::StopGraphics();
        Fonts::Unload();

        break;
    }

    return AcRx::kRetOK;
}
