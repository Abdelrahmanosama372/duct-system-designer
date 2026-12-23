#include "autocad/ui/panels/NetworkPanel.h"
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif

BEGIN_MESSAGE_MAP(NetworkAnalysisResults, CWnd)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_WM_TIMER()
ON_WM_SIZE()
ON_MESSAGE(WM_PRINTCLIENT, OnPrintClient)
END_MESSAGE_MAP()

BEGIN_MESSAGE_MAP(NetworkAnalysisIssueList, CWnd)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_WM_SIZE()
ON_WM_VSCROLL()
ON_WM_MOUSEWHEEL()
ON_MESSAGE(WM_PRINTCLIENT, OnPrintClient)
END_MESSAGE_MAP()

BEGIN_MESSAGE_MAP(NetworkRegistrationPage, ScrollPage)
ON_MESSAGE(WM_DSD_NETWORK_UPDATED, OnNetworkUpdated)
ON_WM_CREATE()
ON_WM_DESTROY()
END_MESSAGE_MAP()

BEGIN_MESSAGE_MAP(RegisteredNetworksPage, ScrollPage)
ON_WM_DESTROY()
ON_MESSAGE(WM_DSD_NETWORK_UPDATED, OnNetworkUpdated)
ON_WM_CREATE()
ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

void RegisteredNetworksPage::DeleteNetwork(size_t slot) {
    const auto index = CurrentIndex(slot);
    if (!index || NetworkSession::Current().busy)
        return;
    const auto identity = DuctUi::Session().identity;
    const auto draft = NetworkSession::Drafts()[*index];
    CString prompt;
    prompt.Format(L"Delete network \"%s\"?\n\nIts visualizations, generated "
                  L"geometry and annotations will be removed. Original source "
                  L"lines and blocks will be kept.",
                  draft.name.GetString());
    if (MessageBox(prompt, L"Delete Network", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    if (identity != DuctUi::Session().identity)
        return;
    const auto confirmed = CurrentIndex(slot);
    if (!confirmed || NetworkSession::Drafts()[*confirmed].id != draft.id)
        return;
    if (NetworkSession::Current().busy)
        return;
    try {
        const auto id = dsd::application::network_item_id("NET", draft.id);
        NetworkActions::RequestDeletion(id, m_hWnd);
        SetDlgItemText(NC_LIST_NOTICE, NetworkSession::Current().message);
    } catch (const std::exception &error) {
        SetDlgItemText(NC_LIST_NOTICE, CString(error.what()));
    } catch (CException *error) {
        error->Delete();
        SetDlgItemText(NC_LIST_NOTICE, L"Network could not be deleted. Please try again.");
    }
}

BEGIN_MESSAGE_MAP(NetworkContent, CWnd)
ON_MESSAGE(WM_PRINT, OnPrint)
ON_MESSAGE(WM_UI_VIEW_SCROLLED, OnPageScrolled)
ON_WM_MOUSEWHEEL()
ON_WM_VSCROLL()
ON_WM_CREATE()
ON_WM_SIZE()
ON_WM_ERASEBKGND()
ON_NOTIFY(TCN_SELCHANGE, 2400, OnViewChanged)
END_MESSAGE_MAP()

static NetworkContent *activeNetworkContent = nullptr;

void RefreshNetworkCards() {
    if (activeNetworkContent)
        activeNetworkContent->RefreshCards();
}

void EditNetworkDraft(size_t index) {
    if (activeNetworkContent)
        activeNetworkContent->EditDraft(index);
}
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakeNetworkPanel() {
    auto page = std::make_unique<ContentPalette<NetworkContent, 2500, false>>();
    activeNetworkContent = &page->Content();
    return page;
}
#endif
void DisconnectNetworkPanel() {
    activeNetworkContent = nullptr;
}
