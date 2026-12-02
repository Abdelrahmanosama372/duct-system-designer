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
    ON_WM_DRAWITEM()
    ON_WM_MEASUREITEM()
    ON_WM_DESTROY()
    ON_MESSAGE(WM_DSD_NETWORK_UPDATED,OnNetworkUpdated)
    ON_WM_CREATE()
    ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

void RegisteredNetworksPage::OnMeasureItem(int id,LPMEASUREITEMSTRUCT item) {
    if(item && item->CtlType==ODT_MENU && item->itemID==DeleteNetworkPreview) {
        CClientDC dc(this);auto* old=dc.SelectObject(&m_font);
        item->itemWidth=dc.GetTextExtent(L"Delete Network").cx+Px(60);item->itemHeight=Px(36);
        dc.SelectObject(old);return;
    }
    ScrollPage::OnMeasureItem(id,item);
}
void RegisteredNetworksPage::OnDrawItem(int id,LPDRAWITEMSTRUCT item) {
    if(!item || item->CtlType!=ODT_MENU || item->itemID!=DeleteNetworkPreview) {
        ScrollPage::OnDrawItem(id,item);return;
    }
    auto* dc=CDC::FromHandle(item->hDC);const auto& colors=UiStyle::Colors(m_hWnd);
    const CRect rect(item->rcItem);const bool selected=(item->itemState&ODS_SELECTED)!=0;
    dc->FillSolidRect(rect,selected?UiStyle::Blend(colors.elevated,colors.danger,10):colors.elevated);
    const int size=Px(18),left=rect.left+Px(12),top=rect.CenterPoint().y-size/2;
    if(m_deleteMenuIcon)UiButton::DrawIconAsset(*dc,CRect(left,top,left+size,top+size),*m_deleteMenuIcon,colors.danger);
    auto* old=dc->SelectObject(&m_font);const int mode=dc->SetBkMode(TRANSPARENT);
    dc->SetTextColor(colors.danger);CRect label=rect;label.left+=Px(40);label.right-=Px(12);
    dc->DrawText(L"Delete Network",label,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    dc->SetBkMode(mode);dc->SelectObject(old);
}
void RegisteredNetworksPage::ShowNetworkActions(size_t slot) {
    const auto index=CurrentIndex(slot);
    if(!index){Rebuild();return;}
    if(NetworkSession::Current().busy)return;
    const auto identity=DuctUi::Session().identity;
    const auto draft=NetworkSession::Drafts()[*index];
    auto* button=GetDlgItem(10000+static_cast<UINT>(slot));if(!button)return;
    CRect anchor;button->GetWindowRect(&anchor);
    CMenu menu;if(!menu.CreatePopupMenu())return;
    menu.AppendMenu(MF_OWNERDRAW,DeleteNetworkPreview,L"Delete Network");
    // Keep the semantic label available to keyboard navigation and accessibility.
    MENUITEMINFO item{};item.cbSize=sizeof(item);item.fMask=MIIM_STRING;
    item.dwTypeData=const_cast<LPWSTR>(L"Delete Network");
    ::SetMenuItemInfo(menu.m_hMenu,DeleteNetworkPreview,FALSE,&item);
    MENUINFO info{};info.cbSize=sizeof(info);info.fMask=MIM_BACKGROUND;
    info.hbrBack=static_cast<HBRUSH>(m_actionsMenuSurface.GetSafeHandle());::SetMenuInfo(menu.m_hMenu,&info);
    const auto choice=menu.TrackPopupMenu(TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTALIGN|TPM_TOPALIGN,
        anchor.right,anchor.bottom,this);
    if(choice!=DeleteNetworkPreview || identity!=DuctUi::Session().identity || NetworkSession::Current().busy)return;
    const auto current=CurrentIndex(slot);
    if(!current || NetworkSession::Drafts()[*current].id!=draft.id)return;
    PreviewDeleteNetwork(slot);
}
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
