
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
#include "acdocman.h"
#include "aced.h"
#include "acutads.h"
#include "rxmfcapi.h"
#include "rxregsvc.h"
#include "windows/license_services.hpp"
#include <atomic>
#include <process.h>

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

constexpr UINT LicenseStartupComplete = WM_APP + 71;
constexpr wchar_t StartupWindowClass[] = L"DSD.Licensing.Startup.0.15.0";
HWND startup_window = nullptr;
HANDLE startup_worker = nullptr;
void *startup_app_id = nullptr;
std::atomic<bool> startup_finished{false};
dsd::application::licensing::StartupAuthorization startup_authorization;
bool startup_completion_queued = false;
bool protected_initialization_started = false;

void StopProtectedFunctionality() {
    if (!protected_initialization_started)
        return;
    NetworkSession::StopNotifications();
    PropertiesSession::StopNotifications();
    Autocad::Commands::UnregisterUiCommands();
    DuctUi::Shutdown();
    NetworkSession::Reset();
    ResetProjectInformationState();
    DuctUi::ClearDrawingSessions();
    UiStyle::StopGraphics();
    Fonts::Unload();
    protected_initialization_started = false;
}

void CloseStartupDispatcher() {
    // The dispatcher queues completion only after the worker has exited entirely.
    // No waiting for HTTP, WMI, or thread-exit callbacks on the AutoCAD UI thread.
    if (startup_worker && startup_finished.load(std::memory_order_acquire)) {
        CloseHandle(startup_worker);
        startup_worker = nullptr;
    }
    if (startup_window) {
        DestroyWindow(startup_window);
        startup_window = nullptr;
    }
    UnregisterClassW(StartupWindowClass, DuctModule.ModuleResourceInstance());
}

void FinishAuthorizedStartup(void *) noexcept {
    try {
        CloseStartupDispatcher();
        if (!startup_authorization.allowed()) {
            // Keep this blocked module locked for the rest of the AutoCAD session.
            // No commands, reactors, palettes, or engineering services were initialized.
            const auto diagnostic = L"DSD startup blocked; licensing reason=" +
                                    std::to_wstring(static_cast<int>(startup_authorization.reason));
            DuctLog(diagnostic.c_str());
            return;
        }
        protected_initialization_started = true;
        InitAdUiDLL();
        if (Fonts::LoadForModule(DuctModule.ModuleResourceInstance()))
            DuctLog(L"Inter Regular, Medium and SemiBold loaded privately");
        else
            DuctLog(L"Some bundled Inter fonts are unavailable; using Segoe UI fallback");
        UiStyle::StartGraphics();
        Autocad::Commands::RegisterUiCommands(startup_app_id);
        acrxDynamicLinker->unlockApplication(startup_app_id);
        DuctLog(startup_authorization.state == dsd::application::licensing::LicenseState::Pending
                    ? L"DSD initialization authorized: pending"
                    : L"DSD initialization authorized: approved");
    } catch (...) {
        try {
            StopProtectedFunctionality();
        } catch (...) {
            DuctLog(L"DSD protected cleanup failed");
        }
        DuctLog(L"DSD protected initialization failed");
    }
}

LRESULT CALLBACK StartupWindowProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == LicenseStartupComplete && !startup_completion_queued &&
        startup_finished.load(std::memory_order_acquire)) {
        const auto exit_status = WaitForSingleObject(startup_worker, 0);
        if (exit_status == WAIT_TIMEOUT) {
            // Network/identity work is finished. Yield to the message loop while
            // the CRT/DLL thread-exit callbacks finish; never block the host thread.
            if (!PostMessageW(window, LicenseStartupComplete, 0, 0))
                DuctLog(L"DSD startup blocked: worker-exit notification failed");
            return 0;
        }
        if (exit_status != WAIT_OBJECT_0) {
            DuctLog(L"DSD startup blocked: worker-exit check failed");
            return 0;
        }
        startup_completion_queued = true;
        // All ObjectARX work stays on the host thread and in application context.
        if (!acDocManager ||
            acDocManager->beginExecuteInApplicationContext(FinishAuthorizedStartup, nullptr) != Acad::eOk) {
            CloseStartupDispatcher();
            DuctLog(L"DSD startup blocked: application-context dispatch failed");
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

unsigned __stdcall AuthorizeStartupWorker(void *) {
    startup_authorization = dsd::windows::authorize_dsd_startup();
    startup_finished.store(true, std::memory_order_release);
    // Failure to deliver leaves protected functionality unavailable, never authorized.
    if (!PostMessageW(startup_window, LicenseStartupComplete, 0, 0))
        DuctLog(L"DSD startup blocked: completion notification failed");
    return 0;
}

bool BeginLicensedStartup(void *app_id) {
    startup_app_id = app_id;
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = StartupWindowProcedure;
    window_class.hInstance = DuctModule.ModuleResourceInstance();
    window_class.lpszClassName = StartupWindowClass;
    if (!RegisterClassW(&window_class))
        return false;
    startup_window = CreateWindowExW(0, StartupWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                     window_class.hInstance, nullptr);
    if (!startup_window) {
        UnregisterClassW(StartupWindowClass, window_class.hInstance);
        return false;
    }
    startup_worker = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, AuthorizeStartupWorker, nullptr, 0, nullptr));
    if (!startup_worker) {
        CloseStartupDispatcher();
        return false;
    }
    return true;
}
} // namespace

extern "C" AcRx::AppRetCode acrxEntryPoint(AcRx::AppMsgCode msg, void *appId) {
    switch (msg) {
    case AcRx::kInitAppMsg:
        DuctLog(L"ARX startup authorization started: duct_system_designer");
        // Leave the module locked while the startup worker/callback can execute.
        // Plugin load returns promptly; protected subsystems are initialized later.
        acrxDynamicLinker->registerAppMDIAware(appId);
        if (!BeginLicensedStartup(appId)) {
            DuctLog(L"DSD startup dispatcher initialization failed");
            return AcRx::kRetError;
        }
        break;
    case AcRx::kUnloadAppMsg:
        if (startup_worker)
            return AcRx::kRetError;
        CloseStartupDispatcher();
        DuctLog(L"ARX unloading");
        StopProtectedFunctionality();
        break;
    }
    return AcRx::kRetOK;
}
