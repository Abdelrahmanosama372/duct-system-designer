#include "autocad/ui/panels/Drawing3DGeometryPage.h"

BEGIN_MESSAGE_MAP(Drawing3DGeometryPage,ScrollPage)
    ON_WM_CREATE()
END_MESSAGE_MAP()

bool Drawing3DGeometryPage::Individual() const {
    return m_demo.scope==DuctUi::Demo::Geometry3D::Scope::IndividualSystem;
}
void Drawing3DGeometryPage::UpdateScope() {
    CheckRadioButton(D3_ALL_SYSTEMS,D3_INDIVIDUAL,Individual()?D3_INDIVIDUAL:D3_ALL_SYSTEMS);
    auto* network=static_cast<CComboBox*>(GetDlgItem(D3_NETWORK));
    if(!Individual())network->ShowDropDown(FALSE);
    network->ShowWindow(Individual()?SW_SHOW:SW_HIDE);
    GetDlgItem(D3_NETWORK_LABEL)->ShowWindow(Individual()?SW_SHOW:SW_HIDE);
    m_presentationReady=false;Relayout();
}
void Drawing3DGeometryPage::Ready() {
    const bool valid=m_demo.HasContent();
    GetDlgItem(D3_GENERATE)->EnableWindow(valid);
    SetDlgItemText(D3_STATUS,valid?L"\x25CF  Ready":L"\x25CF  Select model content");
    SetDlgItemText(D3_STATUS_DETAIL,valid?L"Generation status will appear here.":L"Select at least one model content option.");
    UiStyle::TextColor(*GetDlgItem(D3_STATUS),valid?UiStyle::Colors(m_hWnd).success:UiStyle::Colors(m_hWnd).amber);
    GetDlgItem(D3_STATUS)->Invalidate(FALSE);
}
void Drawing3DGeometryPage::GeneratePreview() {
    if(!m_demo.HasContent()){Ready();return;}
    CString content;
    for(std::size_t i=0;i<m_demo.included.size();++i)if(m_demo.included[i]) {
        if(!content.IsEmpty())content+=L", ";content+=DuctUi::Demo::Geometry3D::Components[i];
    }
    CString summary;
    if(Individual())summary.Format(L"UI preview: %s.\n%s.",DuctUi::Demo::Geometry3D::Networks[m_demo.network],content.GetString());
    else summary.Format(L"UI preview: %zu systems.\n%s.",DuctUi::Demo::Geometry3D::Networks.size(),content.GetString());
    SetDlgItemText(D3_STATUS,L"\x25CF  Preview complete");SetDlgItemText(D3_STATUS_DETAIL,summary);
    UiStyle::TextColor(*GetDlgItem(D3_STATUS),UiStyle::Colors(m_hWnd).success);
    GetDlgItem(D3_STATUS)->Invalidate(FALSE);EnsureVisible(GetDlgItem(D3_STATUS_DETAIL));
}
void Drawing3DGeometryPage::LayoutContent() {
    const int full=PageWidth()-56,scopeEnd=Individual()?350:260;
    const int contentTop=scopeEnd+12,contentEnd=contentTop+230;
    const int action=contentEnd+32,status=action+62;
    Sections({{120,scopeEnd},{contentTop,contentEnd},{status,status+112}});
    Place(D3_TITLE,28,20,full,44);Place(D3_SUBTITLE,28,76,full,32);
    Place(D3_SCOPE_SECTION,28,134,full,28);
    Place(D3_ALL_SYSTEMS,28,174,full,30);Place(D3_INDIVIDUAL,28,214,full,30);
    if(Individual()) {
        Place(D3_NETWORK_LABEL,28,260,full,24);Place(D3_NETWORK,28,292,full,240);
    }
    Place(D3_CONTENT_SECTION,28,contentTop+12,full,28);
    const UINT options[]={D3_DUCTS,D3_FITTINGS,D3_TERMINALS,D3_DAMPERS};
    for(int i=0;i<4;++i)Place(options[i],28,contentTop+56+i*40,full,28);
    const int buttonWidth=min(full,280);
    Place(D3_GENERATE,28+(full-buttonWidth)/2,action,buttonWidth,38);
    Place(D3_STATUS,28,status+14,full,26);Place(D3_STATUS_DETAIL,28,status+52,full,48);
    m_contentHeight=status+144;
}
int Drawing3DGeometryPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this,UiStyle::GraphiteTechnicalBlueStyle);
    if(ScrollPage::OnCreate(cs)==-1)return -1;
    ReferenceTypography();
    Label(L"3D Geometry",D3_TITLE,true).SetFont(&m_title);
    static_cast<UiHeading*>(GetDlgItem(D3_TITLE))->SetPlainTitle();
    Label(L"Generate detailed 3D duct models",D3_SUBTITLE);
    Label(L"Model scope",D3_SCOPE_SECTION,true);
    static_cast<UiHeading*>(GetDlgItem(D3_SCOPE_SECTION))->SetNumber(1);
    Control<CButton>(L"All Systems",BS_AUTORADIOBUTTON|WS_GROUP,D3_ALL_SYSTEMS);
    Control<CButton>(L"Individual System",BS_AUTORADIOBUTTON,D3_INDIVIDUAL);
    Label(L"Select Network",D3_NETWORK_LABEL);
    auto& networks=Control<CComboBox>(L"",CBS_DROPDOWNLIST|WS_VSCROLL,D3_NETWORK);
    for(const auto* name:DuctUi::Demo::Geometry3D::Networks)networks.AddString(name);
    networks.SetCurSel(0);
    Label(L"Model content",D3_CONTENT_SECTION,true);
    static_cast<UiHeading*>(GetDlgItem(D3_CONTENT_SECTION))->SetNumber(2);
    const UINT options[]={D3_DUCTS,D3_FITTINGS,D3_TERMINALS,D3_DAMPERS};
    for(std::size_t i=0;i<m_demo.included.size();++i)
        Control<CButton>(DuctUi::Demo::Geometry3D::Components[i],BS_AUTOCHECKBOX|(i==0?WS_GROUP:0),options[i]).SetCheck(BST_CHECKED);
    auto& generate=Control<CButton>(L"Generate 3D Model",BS_PUSHBUTTON,D3_GENERATE);
    static_cast<UiButton&>(generate).SetRole(UiStyle::ButtonRole::Generation);
    Label(L"",D3_STATUS);
    GetDlgItem(D3_STATUS)->ModifyStyle(0,SS_CENTERIMAGE);
    GetDlgItem(D3_STATUS)->SetFont(&m_buttonFont);
    Label(L"",D3_STATUS_DETAIL);
    CheckRadioButton(D3_ALL_SYSTEMS,D3_INDIVIDUAL,D3_ALL_SYSTEMS);
    UpdateScope();Ready();m_layoutReady=true;Relayout();return 0;
}
BOOL Drawing3DGeometryPage::OnCommand(WPARAM wp,LPARAM lp) {
    const UINT id=LOWORD(wp),code=HIWORD(wp);
    if(code==BN_CLICKED && (id==D3_ALL_SYSTEMS || id==D3_INDIVIDUAL)) {
        m_demo.scope=id==D3_INDIVIDUAL?DuctUi::Demo::Geometry3D::Scope::IndividualSystem:DuctUi::Demo::Geometry3D::Scope::AllSystems;
        UpdateScope();Ready();return TRUE;
    }
    if(id==D3_NETWORK && code==CBN_SELCHANGE) {
        const auto index=static_cast<CComboBox*>(GetDlgItem(D3_NETWORK))->GetCurSel();
        if(index>=0)m_demo.network=static_cast<std::size_t>(index);
        Ready();return TRUE;
    }
    if(code==BN_CLICKED && id>=D3_DUCTS && id<=D3_DAMPERS) {
        m_demo.included[id-D3_DUCTS]=IsDlgButtonChecked(id)==BST_CHECKED;Ready();return TRUE;
    }
    if(code==BN_CLICKED && id==D3_GENERATE){GeneratePreview();return TRUE;}
    return ScrollPage::OnCommand(wp,lp);
}
