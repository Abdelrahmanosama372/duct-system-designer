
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

// Only call from the AutoCAD host thread; the licensing worker uses DuctLog.
void StartupStatus(const wchar_t *message) {
    DuctLog(message);
    acutPrintf(L"\n[DSD] %ls\n", message);
}

const wchar_t *StartupBlockDescription(dsd::application::licensing::LicenseBlockReason reason) {
    using dsd::application::licensing::LicenseBlockReason;
    switch (reason) {
    case LicenseBlockReason::IdentityFailure:
        return L"Machine identity collection failed.";
    case LicenseBlockReason::InvalidLocalLicense:
        return L"The stored license could not be verified.";
    case LicenseBlockReason::StorageFailure:
        return L"License storage could not be read or written.";
    case LicenseBlockReason::CommunicationFailure:
        return L"Communication with the licensing server failed.";
    case LicenseBlockReason::ServerDenied:
        return L"The licensing server denied authorization.";
    case LicenseBlockReason::InvalidServerResponse:
        return L"The licensing server response or signed license could not be verified.";
    case LicenseBlockReason::Expired:
        return L"The license has expired.";
    case LicenseBlockReason::InternalFailure:
        return L"An internal licensing error occurred.";
    case LicenseBlockReason::None:
        return L"No authorization was granted.";
    }
    return L"Unknown licensing failure.";
}

const wchar_t *StartupDiagnosticDescription(dsd::application::licensing::LicenseDiagnostic diagnostic) {
    using dsd::application::licensing::LicenseDiagnostic;
    switch (diagnostic) {
    case LicenseDiagnostic::None:
        return nullptr;
    case LicenseDiagnostic::ResponseJson:
        return L"Response is not a valid JSON object, contains duplicate fields, or exceeds limits. Check the Apps "
               L"Script deployment.";
    case LicenseDiagnostic::ResponseFields:
        return L"A required response field is missing, has the wrong type, or has an invalid UTC timestamp.";
    case LicenseDiagnostic::ResponseRequestId:
        return L"Response request_id is missing or does not match the request.";
    case LicenseDiagnostic::ResponseStatus:
        return L"Successful response status must be pending or approved.";
    case LicenseDiagnostic::ResponseRenewalInterval:
        return L"Response renewal_interval_days must be the integer 7.";
    case LicenseDiagnostic::ServerRejection:
        return L"Server returned success=false with an unrecognized error. Check server-side execution logs.";
    case LicenseDiagnostic::TokenStructure:
        return L"signed_license is not a valid compact JWS token.";
    case LicenseDiagnostic::TokenHeader:
        return L"Signed token header must contain only alg=RS256, typ=JWT, and kid=dsd-key-001.";
    case LicenseDiagnostic::TokenSignature:
        return L"Token signature encoding or RSA verification failed. Check that the server signing key matches the "
               L"embedded public key.";
    case LicenseDiagnostic::TokenClaims:
        return L"Signed token claims are malformed or do not match the expected schema, issuer, audience, machine, "
               L"status, or renewal interval.";
    case LicenseDiagnostic::TokenTimestamps:
        return L"Signed token identity or timestamps are missing, malformed, expired, or inconsistent with its "
               L"permitted lifetime.";
    case LicenseDiagnostic::ResponseTokenMismatch:
        return L"Response metadata disagrees with the signed token or violates renewal/trial rules.";
    }
    return nullptr;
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
            const auto diagnostic = std::wstring(L"Startup blocked: ") +
                                    StartupBlockDescription(startup_authorization.reason) + L" (reason " +
                                    std::to_wstring(static_cast<int>(startup_authorization.reason)) +
                                    L"). DSD commands were not registered.";
            StartupStatus(diagnostic.c_str());
            if (const auto detail = StartupDiagnosticDescription(startup_authorization.diagnostic))
                StartupStatus(detail);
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
        StartupStatus(startup_authorization.state == dsd::application::licensing::LicenseState::Pending
                          ? L"Authorization pending; DSD commands registered. Run DUCT_PANEL to open the palette."
                          : L"Authorization approved; DSD commands registered. Run DUCT_PANEL to open the palette.");
    } catch (...) {
        try {
            StopProtectedFunctionality();
        } catch (...) {
            DuctLog(L"DSD protected cleanup failed");
        }
        StartupStatus(L"DSD protected initialization failed");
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
                StartupStatus(L"DSD startup blocked: worker-exit notification failed");
            return 0;
        }
        if (exit_status != WAIT_OBJECT_0) {
            StartupStatus(L"DSD startup blocked: worker-exit check failed");
            return 0;
        }
        startup_completion_queued = true;
        // All ObjectARX work stays on the host thread and in application context.
        if (!acDocManager ||
            acDocManager->beginExecuteInApplicationContext(FinishAuthorizedStartup, nullptr) != Acad::eOk) {
            CloseStartupDispatcher();
            StartupStatus(L"DSD startup blocked: application-context dispatch failed");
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
        StartupStatus(L"Checking startup authorization. DSD commands will be available after authorization succeeds.");
        // Leave the module locked while the startup worker/callback can execute.
        // Plugin load returns promptly; protected subsystems are initialized later.
        acrxDynamicLinker->registerAppMDIAware(appId);
        if (!BeginLicensedStartup(appId)) {
            StartupStatus(L"DSD startup dispatcher initialization failed");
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
