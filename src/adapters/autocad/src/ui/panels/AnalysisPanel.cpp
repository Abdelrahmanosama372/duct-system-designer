#include "autocad/ui/panels/AnalysisPanel.h"
#include <cmath>
#include <cwchar>
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif

namespace {
std::array<CRect,3> Columns(const CRect& rect,HWND window) {
    const int first=UiStyle::Px(window,76),rest=(rect.Width()-first)/2,pad=UiStyle::Px(window,12);
    return {CRect(rect.left+pad,rect.top,rect.left+first,rect.bottom),
            CRect(rect.left+first+pad,rect.top,rect.left+first+rest,rect.bottom),
            CRect(rect.left+first+rest+pad,rect.top,rect.right-pad,rect.bottom)};
}
class ClashTableHeader final : public CStatic {
    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto* dc=CDC::FromHandle(item->hDC);const auto& colors=UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);const auto fill=UiStyle::Blend(colors.section,colors.bright,4);
        dc->FillSolidRect(rect,colors.section);UiStyle::Rounded(*dc,rect,fill,fill,UiStyle::Px(m_hWnd,6));
        auto* old=dc->SelectObject(GetFont());dc->SetBkMode(TRANSPARENT);dc->SetTextColor(colors.muted);
        auto columns=Columns(rect,m_hWnd);const wchar_t* names[]={L"ID",L"Component 1",L"Component 2"};
        for(int i=0;i<3;++i)dc->DrawText(names[i],columns[i],DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        dc->SelectObject(old);
    }
};
// One native button per row gives mouse, keyboard and accessibility activation.
class ClashRow final : public CButton {
    std::array<CString,3> m_cells;
    bool m_hover=false;
    void Paint(CDC& dc) {
        const auto& colors=UiStyle::Colors(m_hWnd);CRect rect;GetClientRect(&rect);
        const bool focus=(GetState()&BST_FOCUS)!=0,down=(GetState()&BST_PUSHED)!=0;
        const auto fill=UiStyle::Blend(colors.section,colors.accent,down?14:((focus||m_hover)?7:0));
        dc.FillSolidRect(rect,fill);dc.FillSolidRect(0,rect.bottom-1,rect.Width(),1,UiStyle::Blend(colors.section,colors.border,35));
        auto* old=dc.SelectObject(GetFont());dc.SetBkMode(TRANSPARENT);auto columns=Columns(rect,m_hWnd);
        for(int i=0;i<3;++i) {dc.SetTextColor(i==0?colors.bright:colors.text);
            dc.DrawText(m_cells[i],columns[i],DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);}
        if(focus){CRect edge=rect;edge.DeflateRect(1,1);dc.DrawFocusRect(edge);}dc.SelectObject(old);
    }
    afx_msg void OnPaint(){CPaintDC dc(this);Paint(dc);}
    afx_msg BOOL OnEraseBkgnd(CDC*){return TRUE;}
    afx_msg LRESULT OnPrint(WPARAM wp,LPARAM){Paint(*CDC::FromHandle(reinterpret_cast<HDC>(wp)));return 0;}
    afx_msg void OnMouseMove(UINT flags,CPoint point) {
        if(!m_hover){m_hover=true;TRACKMOUSEEVENT event={sizeof(event),TME_LEAVE,m_hWnd,0};TrackMouseEvent(&event);Invalidate(FALSE);}
        CButton::OnMouseMove(flags,point);
    }
    afx_msg LRESULT OnMouseLeave(WPARAM,LPARAM){m_hover=false;Invalidate(FALSE);return 0;}
    afx_msg void OnSetFocus(CWnd* old){CButton::OnSetFocus(old);Invalidate(FALSE);}
    afx_msg void OnKillFocus(CWnd* next){CButton::OnKillFocus(next);Invalidate(FALSE);}
    DECLARE_MESSAGE_MAP()
public:
    explicit ClashRow(const DuctUi::Demo::Clash& clash):m_cells{clash.id,clash.first.id,clash.second.id}{}
};
BEGIN_MESSAGE_MAP(ClashRow,CButton)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_MOUSEMOVE()
    ON_WM_SETFOCUS()
    ON_WM_KILLFOCUS()
    ON_MESSAGE(WM_MOUSELEAVE,OnMouseLeave)
    ON_MESSAGE(WM_PRINT,OnPrint)
    ON_MESSAGE(WM_PRINTCLIENT,OnPrint)
END_MESSAGE_MAP()
constexpr UINT SC_TITLE=20400,SC_SUBTITLE=20401,SC_SECTION=20402,SC_NOTICE=20403;
}

BEGIN_MESSAGE_MAP(CollisionDetectionPage,ScrollPage)
    ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(AnalysisSectionsPage,ScrollPage)
    ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(AnalysisContent,TabbedContent)
    ON_WM_CREATE()
END_MESSAGE_MAP()

void CollisionDetectionPage::CreateResults() {
    const auto first=m_controls.size();
    Label(L"Detect clashes between registered duct systems",CC_SUBTITLE);
    Label(L"Detection settings",CC_SETTINGS,true);static_cast<UiHeading*>(GetDlgItem(CC_SETTINGS))->SetNumber(1);
    Label(L"Minimum Clearance (mm)",CC_CLEARANCE_LABEL);
    auto& clearance=Control<CEdit>(L"",ES_AUTOHSCROLL,CC_CLEARANCE);clearance.SetLimitText(12);clearance.SetWindowText(L"0");
    auto& detect=Control<CButton>(L"Detect Collisions",BS_PUSHBUTTON,CC_DETECT);static_cast<UiButton&>(detect).SetPrimary(true);
    Label(L"Clash results",CC_RESULTS,true);static_cast<UiHeading*>(GetDlgItem(CC_RESULTS))->SetNumber(2);
    auto& count=Label(L"12 Clashes",CC_COUNT);count.ModifyStyle(SS_LEFT,SS_RIGHT|SS_CENTERIMAGE);
    auto header=std::make_unique<ClashTableHeader>();
    if(!header->Create(L"",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,CRect(0,0,1,1),this,CC_TABLE_HEADER))AfxThrowResourceException();
    header->SetFont(&m_font);m_controls.push_back(std::move(header));
    for(std::size_t i=0;i<DuctUi::Demo::Clashes.size();++i) {
        const auto& clash=DuctUi::Demo::Clashes[i];auto row=std::make_unique<ClashRow>(clash);
        const CString caption=CString(clash.id)+L", "+clash.first.id+L", "+clash.second.id;
        if(!row->Create(caption,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,CRect(0,0,1,1),this,CC_ROW_FIRST+static_cast<UINT>(i)))AfxThrowResourceException();
        row->SetFont(&m_font);m_controls.push_back(std::move(row));
    }
    Label(L"Select a clash to inspect its details",CC_HINT);
    auto& markers=static_cast<UiButton&>(Control<CButton>(L"Show Markers",BS_PUSHBUTTON,CC_MARKERS));
    markers.SetIconWithText(UiButton::Icon::Eye);
    Label(L"Temporary clash data is shown for this UI preview.",CC_STATUS);
    for(std::size_t i=first;i<m_controls.size();++i)m_resultsControls.push_back(m_controls[i].get());
}
void CollisionDetectionPage::CreateDetails() {
    const auto first=m_controls.size();
    auto& back=Control<CButton>(L"\x2190  Back to Clash Results",BS_PUSHBUTTON|BS_LEFT,CC_BACK);static_cast<UiButton&>(back).SetFlat(true);
    Label(L"Clash details",CC_DETAILS,true);static_cast<UiHeading*>(GetDlgItem(CC_DETAILS))->SetNumber(1);
    Label(L"Clash ID",CC_CLASH_LABEL);Label(L"",CC_CLASH_ID);
    Label(L"Component 1",CC_FIRST_HEADING,true);Label(L"Component 2",CC_SECOND_HEADING,true);Label(L"Clash information",CC_INFO_HEADING,true);
    const std::pair<UINT,const wchar_t*> labels[]={
        {CC_FIRST_ID_LABEL,L"Element ID"},{CC_FIRST_SYSTEM_LABEL,L"System"},{CC_FIRST_TYPE_LABEL,L"Type"},
        {CC_SECOND_ID_LABEL,L"Element ID"},{CC_SECOND_SYSTEM_LABEL,L"System"},{CC_SECOND_TYPE_LABEL,L"Type"},
        {CC_TYPE_LABEL,L"Type"},{CC_LOCATION_LABEL,L"Location"},{CC_DISTANCE_LABEL,L"Clearance"}};
    for(const auto& [id,text]:labels){Label(text,id);Label(L"",id+1);}
    for(UINT id:{CC_CLASH_LABEL,CC_FIRST_ID_LABEL,CC_FIRST_SYSTEM_LABEL,CC_FIRST_TYPE_LABEL,
                 CC_SECOND_ID_LABEL,CC_SECOND_SYSTEM_LABEL,CC_SECOND_TYPE_LABEL,CC_TYPE_LABEL,CC_DISTANCE_LABEL})
        GetDlgItem(id)->ModifyStyle(0,SS_CENTERIMAGE);
    for(UINT id:{CC_CLASH_ID,CC_FIRST_ID,CC_FIRST_SYSTEM,CC_FIRST_TYPE,CC_SECOND_ID,CC_SECOND_SYSTEM,CC_SECOND_TYPE,CC_TYPE,CC_DISTANCE})
        GetDlgItem(id)->ModifyStyle(0,SS_CENTERIMAGE|SS_ENDELLIPSIS);
    for(UINT id:{CC_RULE_ONE,CC_RULE_TWO,CC_RULE_THREE}) {
        auto rule=std::make_unique<UiSeparator>();
        if(!rule->Create(L"",WS_CHILD|WS_VISIBLE|SS_LEFT,CRect(0,0,1,1),this,id))AfxThrowResourceException();
        rule->SetSubtle();m_controls.push_back(std::move(rule));
    }
    for(std::size_t i=first;i<m_controls.size();++i)m_detailControls.push_back(m_controls[i].get());
}
int CollisionDetectionPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this,UiStyle::ProjectReferenceStyle);
    if(ScrollPage::OnCreate(cs)==-1)return -1;ReferenceTypography();
    Label(L"Collision Detection",CC_TITLE,true).SetFont(&m_title);static_cast<UiHeading*>(GetDlgItem(CC_TITLE))->SetPlainTitle();
    CreateResults();CreateDetails();UpdateVisibility();m_layoutReady=true;Relayout();return 0;
}
void CollisionDetectionPage::UpdateVisibility() {
    for(auto* control:m_resultsControls)control->ShowWindow(m_details?SW_HIDE:SW_SHOW);
    for(auto* control:m_detailControls)control->ShowWindow(m_details?SW_SHOW:SW_HIDE);
}
void CollisionDetectionPage::ShowDetails(std::size_t index) {
    if(index>=DuctUi::Demo::Clashes.size())return;const auto& clash=DuctUi::Demo::Clashes[index];
    m_resultsScroll=m_scroll;m_selected=index;m_details=true;
    SetDlgItemText(CC_CLASH_ID,clash.id);
    SetDlgItemText(CC_FIRST_ID,clash.first.id);SetDlgItemText(CC_FIRST_SYSTEM,clash.first.system);SetDlgItemText(CC_FIRST_TYPE,clash.first.type);
    SetDlgItemText(CC_SECOND_ID,clash.second.id);SetDlgItemText(CC_SECOND_SYSTEM,clash.second.system);SetDlgItemText(CC_SECOND_TYPE,clash.second.type);
    SetDlgItemText(CC_TYPE,clash.type);CString value;
    value.Format(L"X: %.0f, Y: %.0f, Z: %.0f mm",clash.x,clash.y,clash.z);SetDlgItemText(CC_LOCATION,value);
    value.Format(L"%.0f mm",clash.clearance);SetDlgItemText(CC_DISTANCE,value);
    UpdateVisibility();m_scroll=0;m_presentationReady=false;Relayout();GetDlgItem(CC_BACK)->SetFocus();
}
void CollisionDetectionPage::ShowResults() {
    m_details=false;UpdateVisibility();m_scroll=m_resultsScroll;m_presentationReady=false;Relayout();
    GetDlgItem(CC_ROW_FIRST+static_cast<UINT>(m_selected))->SetFocus();
}
void CollisionDetectionPage::Status(LPCTSTR text,bool warning) {
    SetDlgItemText(CC_STATUS,text);UiStyle::TextColor(*GetDlgItem(CC_STATUS),warning?UiStyle::Colors(m_hWnd).amber:UiStyle::Colors(m_hWnd).muted);
    GetDlgItem(CC_STATUS)->Invalidate(FALSE);
}
bool CollisionDetectionPage::ValidClearance() {
    CString text;GetDlgItemText(CC_CLEARANCE,text);text.Trim();wchar_t* end=nullptr;const auto value=std::wcstod(text.GetString(),&end);
    if(text.IsEmpty() || end==text.GetString() || *end!=L'\0' || !std::isfinite(value) || value<0) {
        Status(L"Enter a non-negative clearance in millimeters.",true);GetDlgItem(CC_CLEARANCE)->SetFocus();EnsureVisible(GetDlgItem(CC_CLEARANCE));return false;
    }
    return true;
}
BOOL CollisionDetectionPage::OnCommand(WPARAM wp,LPARAM lp) {
    const UINT id=LOWORD(wp),code=HIWORD(wp);
    if(code==BN_CLICKED && !m_details && id>=CC_ROW_FIRST && id<CC_ROW_FIRST+DuctUi::Demo::Clashes.size()) {
        ShowDetails(id-CC_ROW_FIRST);return TRUE;
    }
    if(code==BN_CLICKED && id==CC_BACK && m_details){ShowResults();return TRUE;}
    if(code==BN_CLICKED && id==CC_DETECT && !m_details) {
        if(ValidClearance())Status(L"UI preview complete: 12 mock clashes found.");return TRUE;
    }
    if(code==BN_CLICKED && id==CC_MARKERS && !m_details) {
        m_markersVisible=!m_markersVisible;
        SetDlgItemText(CC_MARKERS,m_markersVisible?L"Hide Markers":L"Show Markers");
        auto* markers=static_cast<UiButton*>(GetDlgItem(CC_MARKERS));
        markers->SetIconWithText(m_markersVisible?UiButton::Icon::EyeOff:UiButton::Icon::Eye);
        markers->SetSelected(m_markersVisible);
        Status(m_markersVisible?L"UI preview: markers shown for all 12 clashes.":L"UI preview: markers hidden. Results are retained.");
        return TRUE;
    }
    return ScrollPage::OnCommand(wp,lp);
}
void CollisionDetectionPage::LayoutContent() {
    const int full=PageWidth()-56;Place(CC_TITLE,28,20,full,44);
    if(m_details) {
        Sections({{134,800}});Place(CC_BACK,28,76,full,32);Place(CC_DETAILS,28,146,full,28);
        const auto row=[&](UINT label,UINT value,int y,int height=28) {Place(label,28,y,104,height);Place(value,144,y,full-116,height);};
        row(CC_CLASH_LABEL,CC_CLASH_ID,190);
        Place(CC_RULE_ONE,28,230,full,1);Place(CC_FIRST_HEADING,28,244,full,28);
        row(CC_FIRST_ID_LABEL,CC_FIRST_ID,282);row(CC_FIRST_SYSTEM_LABEL,CC_FIRST_SYSTEM,320);row(CC_FIRST_TYPE_LABEL,CC_FIRST_TYPE,358);
        Place(CC_RULE_TWO,28,404,full,1);Place(CC_SECOND_HEADING,28,422,full,28);
        row(CC_SECOND_ID_LABEL,CC_SECOND_ID,460);row(CC_SECOND_SYSTEM_LABEL,CC_SECOND_SYSTEM,498);row(CC_SECOND_TYPE_LABEL,CC_SECOND_TYPE,536);
        Place(CC_RULE_THREE,28,580,full,1);Place(CC_INFO_HEADING,28,598,full,28);
        row(CC_TYPE_LABEL,CC_TYPE,636);row(CC_LOCATION_LABEL,CC_LOCATION,674,48);row(CC_DISTANCE_LABEL,CC_DISTANCE,734);
        m_contentHeight=832;return;
    }
    const int table=412,rows=static_cast<int>(DuctUi::Demo::Clashes.size()),bottom=table+34+rows*42+64;
    Sections({{120,274},{356,bottom}});
    Place(CC_SUBTITLE,28,76,full,32);Place(CC_SETTINGS,28,134,full,28);
    Place(CC_CLEARANCE_LABEL,28,182,full,24);Place(CC_CLEARANCE,28,214,full,34);
    const int actionWidth=min(full,260);Place(CC_DETECT,28+(full-actionWidth)/2,302,actionWidth,38);
    Place(CC_RESULTS,28,368,full-110,28);Place(CC_COUNT,28+full-110,368,110,28);
    Place(CC_TABLE_HEADER,28,table,full,34);
    for(int i=0;i<rows;++i)Place(CC_ROW_FIRST+i,28,table+34+i*42,full,42);
    Place(CC_HINT,28,table+34+rows*42+18,full,28);
    const int markerWidth=min(full,260);Place(CC_MARKERS,28+(full-markerWidth)/2,bottom+24,markerWidth,36);
    Place(CC_STATUS,28,bottom+76,full,54);m_contentHeight=bottom+156;
}
void AnalysisSectionsPage::LayoutContent() {
    const int full=PageWidth()-56;Sections({{120,254}});
    Place(SC_TITLE,28,20,full,44);Place(SC_SUBTITLE,28,76,full,32);
    Place(SC_SECTION,28,134,full,28);Place(SC_NOTICE,28,182,full,48);m_contentHeight=286;
}
int AnalysisSectionsPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this,UiStyle::ProjectReferenceStyle);if(ScrollPage::OnCreate(cs)==-1)return -1;ReferenceTypography();
    Label(L"Sections",SC_TITLE,true).SetFont(&m_title);static_cast<UiHeading*>(GetDlgItem(SC_TITLE))->SetPlainTitle();
    Label(L"Section tools",SC_SUBTITLE);Label(L"Section configuration",SC_SECTION,true);
    static_cast<UiHeading*>(GetDlgItem(SC_SECTION))->SetNumber(1);
    Label(L"This tab is reserved for section configuration.",SC_NOTICE);m_layoutReady=true;Relayout();return 0;
}
int AnalysisContent::OnCreate(LPCREATESTRUCT cs) {
    if(CWnd::OnCreate(cs)==-1)return -1;
    if(!CreateHeader(L"Analysis",L"SYSTEM ANALYSIS",20500,20501,20499))return -1;
    if(!m_collision.CreatePage(this,20601) || !m_sections.CreatePage(this,20602))return -1;
    AttachPages({&m_collision,&m_sections},{L"Collision Detection",L"Sections"});return 0;
}
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakeAnalysisPanel() {
    return std::make_unique<ContentPalette<AnalysisContent,20700,false>>();
}
#endif
