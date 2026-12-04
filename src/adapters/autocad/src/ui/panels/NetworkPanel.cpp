#include "autocad/ui/panels/NetworkPanel.h"
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif

BEGIN_MESSAGE_MAP(NetworkAnalysisResults,CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_TIMER()
    ON_MESSAGE(WM_PRINTCLIENT,OnPrintClient)
END_MESSAGE_MAP()

BEGIN_MESSAGE_MAP(NetworkRegistrationPage,ScrollPage)
    ON_MESSAGE(WM_DSD_NETWORK_UPDATED,OnNetworkUpdated)
    ON_WM_CREATE()
    ON_WM_DESTROY()
END_MESSAGE_MAP()

BEGIN_MESSAGE_MAP(RegisteredNetworksPage,ScrollPage)
    ON_WM_DESTROY()
    ON_MESSAGE(WM_DSD_NETWORK_UPDATED,OnNetworkUpdated)
    ON_WM_CREATE()
    ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

void RegisteredNetworksPage::PreviewDeleteNetwork(size_t slot) {
    const auto index=CurrentIndex(slot);
    if(!index || NetworkSession::Current().busy)return;
    const auto identity=DuctUi::Session().identity;
    const auto draft=NetworkSession::Drafts()[*index];
    CString prompt;prompt.Format(L"Delete network \"%s\"?\n\nUI preview only. This test does not delete network data or drawing objects.",draft.name.GetString());
    if(MessageBox(prompt,L"Delete Network",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;
    if(identity!=DuctUi::Session().identity)return;
    const auto confirmed=CurrentIndex(slot);
    if(!confirmed || NetworkSession::Drafts()[*confirmed].id!=draft.id)return;
    // Intentionally no deletion, model mutation, drawing request or persistence call.
    SetDlgItemText(NC_LIST_NOTICE,L"Delete preview confirmed. No network was removed.");
}

BEGIN_MESSAGE_MAP(NetworkContent,CWnd)
    ON_MESSAGE(WM_PRINT,OnPrint)
    ON_MESSAGE(WM_UI_VIEW_SCROLLED,OnPageScrolled)
    ON_WM_MOUSEWHEEL()
    ON_WM_VSCROLL()
    ON_WM_CREATE()
    ON_WM_SIZE()
    ON_WM_ERASEBKGND()
    ON_NOTIFY(TCN_SELCHANGE,2400,OnViewChanged)
END_MESSAGE_MAP()

static NetworkContent* activeNetworkContent=nullptr;
void RefreshNetworkCards(){if(activeNetworkContent)activeNetworkContent->RefreshCards();}
void EditNetworkDraft(size_t index){if(activeNetworkContent)activeNetworkContent->EditDraft(index);}
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakeNetworkPanel()
{
    auto page=std::make_unique<ContentPalette<NetworkContent,2500,false>>();
    activeNetworkContent=&page->Content();
    return page;
}
#endif
void DisconnectNetworkPanel(){activeNetworkContent=nullptr;}
