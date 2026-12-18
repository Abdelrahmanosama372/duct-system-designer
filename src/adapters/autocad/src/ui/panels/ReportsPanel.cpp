#include "autocad/ui/panels/ReportsPanel.h"
#include "autocad/ui/model/NetworkActions.h"
#include <afxdlgs.h>
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif

namespace {
// Native checkbox behavior/accessibility, with report-only row presentation.
// Its check state is always synchronized from the existing report selection arrays.
class ReportCheckBox final : public CButton {
    bool m_group = false, m_hover = false;

    void Paint(CDC &dc) {
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect;
        GetClientRect(&rect);
        const auto background = UiStyle::ControlSurface(m_hWnd);
        const bool checked = GetCheck() == BST_CHECKED, mixed = GetCheck() == BST_INDETERMINATE;
        const bool focus = GetFocus() == this, enabled = IsWindowEnabled() != FALSE;
        auto fill = background;
        if (!m_group && enabled)
            fill = UiStyle::Blend(background, colors.accent, checked ? (m_hover ? 10 : 6) : (m_hover ? 4 : 0));
        dc.FillSolidRect(rect, background);
        if (!m_group)
            UiStyle::Rounded(dc, rect, fill, focus ? colors.accent : fill, UiStyle::Px(m_hWnd, 6));
        const int side = UiStyle::Px(m_hWnd, 15), pad = UiStyle::Px(m_hWnd, 12);
        const int x = m_group ? rect.right - side - UiStyle::Px(m_hWnd, 2) : rect.left + pad;
        CRect box(x, rect.CenterPoint().y - side / 2, x + side, rect.CenterPoint().y + (side + 1) / 2);
        const auto ink = enabled ? colors.accent : colors.disabled;
        UiStyle::Rounded(dc, box, colors.input, (focus || m_hover || checked || mixed) ? ink : colors.border,
                         UiStyle::Px(m_hWnd, 3));
        if (checked || mixed) {
            CPen pen(PS_SOLID, max(1, UiStyle::Px(m_hWnd, 2)), ink);
            auto *old = dc.SelectObject(&pen);
            if (mixed) {
                dc.MoveTo(box.left + UiStyle::Px(m_hWnd, 3), box.CenterPoint().y);
                dc.LineTo(box.right - UiStyle::Px(m_hWnd, 3), box.CenterPoint().y);
            } else {
                dc.MoveTo(box.left + UiStyle::Px(m_hWnd, 3), box.CenterPoint().y);
                dc.LineTo(box.left + UiStyle::Px(m_hWnd, 6), box.bottom - UiStyle::Px(m_hWnd, 4));
                dc.LineTo(box.right - UiStyle::Px(m_hWnd, 3), box.top + UiStyle::Px(m_hWnd, 4));
            }
            dc.SelectObject(old);
        }
        CRect caption = rect;
        if (m_group) {
            caption.left += UiStyle::Px(m_hWnd, 4);
            caption.right = box.left - UiStyle::Px(m_hWnd, 8);
        } else {
            caption.left = box.right + UiStyle::Px(m_hWnd, 12);
            caption.right -= pad;
        }
        CString text;
        GetWindowText(text);
        auto *oldFont = dc.SelectObject(GetFont());
        dc.SetBkMode(TRANSPARENT);
        dc.SetTextColor(!enabled ? colors.disabled : (m_group ? colors.text : colors.bright));
        dc.DrawText(text, caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc.SelectObject(oldFont);
    }

    afx_msg void OnPaint() {
        CPaintDC dc(this);
        Paint(dc);
    }

    afx_msg BOOL OnEraseBkgnd(CDC *) {
        return TRUE;
    }

    afx_msg LRESULT OnPrint(WPARAM wp, LPARAM) {
        Paint(*CDC::FromHandle(reinterpret_cast<HDC>(wp)));
        return 0;
    }

    afx_msg void OnMouseMove(UINT flags, CPoint point) {
        if (!m_hover) {
            m_hover = true;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, m_hWnd, 0};
            TrackMouseEvent(&track);
            Invalidate(FALSE);
        }
        CButton::OnMouseMove(flags, point);
    }

    afx_msg LRESULT OnMouseLeave(WPARAM, LPARAM) {
        m_hover = false;
        Invalidate(FALSE);
        return 0;
    }

    afx_msg void OnSetFocus(CWnd *old) {
        CButton::OnSetFocus(old);
        Invalidate(FALSE);
    }

    afx_msg void OnKillFocus(CWnd *next) {
        CButton::OnKillFocus(next);
        Invalidate(FALSE);
    }
    DECLARE_MESSAGE_MAP()
public:
    explicit ReportCheckBox(bool group) : m_group(group) {
    }
};
BEGIN_MESSAGE_MAP(ReportCheckBox, CButton)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_WM_MOUSEMOVE()
ON_WM_SETFOCUS()
ON_WM_KILLFOCUS()
ON_MESSAGE(WM_MOUSELEAVE, OnMouseLeave)
ON_MESSAGE(WM_PRINT, OnPrint)
ON_MESSAGE(WM_PRINTCLIENT, OnPrint)
END_MESSAGE_MAP()

int GroupCheck(int selected, int total) {
    return selected == total ? BST_CHECKED : (selected ? BST_INDETERMINATE : BST_UNCHECKED);
}
} // namespace
BEGIN_MESSAGE_MAP(ReportSelectionPage, ScrollPage)
ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(ReportSystemSelectionPage, ScrollPage)
ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(ReportExportPage, ScrollPage)
ON_WM_CREATE()
ON_MESSAGE(NetworkActions::ReportExportCompletedMessage, OnExportCompleted)
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(ReportsContent, CWnd)
ON_WM_CREATE()
ON_WM_SIZE()
ON_WM_ERASEBKGND()
ON_WM_CTLCOLOR()
ON_WM_MOUSEWHEEL()
ON_WM_VSCROLL()
ON_MESSAGE(WM_UI_VIEW_SCROLLED, OnPageScrolled)
ON_MESSAGE(WM_PRINT, OnPrint)
ON_MESSAGE(WM_DSD_REPORT_STEP, OnStepRequested)
END_MESSAGE_MAP()

CButton &ReportSelectionPage::CheckBox(LPCTSTR text, UINT id, bool group) {
    auto control = std::make_unique<ReportCheckBox>(group);
    const DWORD type = group ? BS_3STATE : BS_AUTOCHECKBOX;
    if (!control->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | type, CRect(0, 0, 1, 1), this, id))
        AfxThrowResourceException();
    control->SetFont(&m_font);
    SetWindowTheme(control->m_hWnd, L"", L"");
    auto &result = *control;
    m_controls.push_back(std::move(control));
    return result;
}

void ReportSelectionPage::Synchronize() {
    ReportSession::systemSheets[4] = false;
    ReportSession::summarySheets.fill(false);
    GetDlgItem(RC_SYSTEM_LAST)->EnableWindow(FALSE);
    GetDlgItem(RC_SUMMARY_ALL)->EnableWindow(FALSE);
    for (int i = 0; i < 4; ++i)
        GetDlgItem(RC_SUMMARY_FIRST + i)->EnableWindow(FALSE);
    for (int i = 0; i < 5; ++i)
        CheckDlgButton(RC_SYSTEM_FIRST + i, ReportSession::systemSheets[i] ? BST_CHECKED : BST_UNCHECKED);
    for (int i = 0; i < 4; ++i)
        CheckDlgButton(RC_SUMMARY_FIRST + i, ReportSession::summarySheets[i] ? BST_CHECKED : BST_UNCHECKED);
    const auto systems = ReportSession::SystemCount(), summary = ReportSession::SummaryCount();
    CheckDlgButton(RC_SYSTEM_ALL, GroupCheck(systems, 4));
    CheckDlgButton(RC_SUMMARY_ALL, GroupCheck(summary, 4));
    CString text;
    text.Format(L"%d of 4 available reports selected", systems);
    SetDlgItemText(RC_SYSTEM_COUNT, text);
    text = L"Project summaries are not available yet";
    SetDlgItemText(RC_SUMMARY_COUNT, text);
    for (UINT id : {RC_SYSTEM_ALL, RC_SUMMARY_ALL})
        GetDlgItem(id)->Invalidate(FALSE);
    for (int i = 0; i < 5; ++i)
        GetDlgItem(RC_SYSTEM_FIRST + i)->Invalidate(FALSE);
    for (int i = 0; i < 4; ++i)
        GetDlgItem(RC_SUMMARY_FIRST + i)->Invalidate(FALSE);
}

int ReportSelectionPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, ReportUi::Style);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Report selection", RC_SELECTION_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(RC_SELECTION_TITLE))->SetPlainTitle();
    Label(L"Choose the reports you want to generate.", RC_SELECTION_SUBTITLE);
    Label(L"System reports", RC_SYSTEM_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(RC_SYSTEM_HEADING))->SetNumber(1);
    Label(L"Project summary", RC_SUMMARY_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(RC_SUMMARY_HEADING))->SetNumber(2);
    CheckBox(L"Select All", RC_SYSTEM_ALL, true);
    CheckBox(L"Select All", RC_SUMMARY_ALL, true);
    for (int i = 0; i < 5; ++i)
        CheckBox(ReportSession::SystemSheets[i], RC_SYSTEM_FIRST + i);
    for (int i = 0; i < 4; ++i)
        CheckBox(ReportSession::SummarySheets[i], RC_SUMMARY_FIRST + i);
    Label(L"", RC_SYSTEM_COUNT);
    Label(L"", RC_SUMMARY_COUNT);
    Label(L"", RC_SELECTION_STATUS);
    for (UINT id : {RC_SELECTION_SUBTITLE, RC_SYSTEM_COUNT, RC_SUMMARY_COUNT})
        UiStyle::TextColor(*GetDlgItem(id), UiStyle::Colors(m_hWnd).muted);
    UiStyle::TextColor(*GetDlgItem(RC_SELECTION_STATUS), UiStyle::Colors(m_hWnd).amber);
    auto &next = static_cast<UiButton &>(Control<CButton>(L"Next →", BS_PUSHBUTTON, RC_SELECTION_NEXT));
    next.SetPrimary(true);
    Synchronize();
    m_contentHeight = 864;
    m_layoutReady = true;
    Relayout();
    return 0;
}

void ReportSelectionPage::LayoutContent() {
    Sections({{120, 444}, {456, 736}});
    const int margin = 28, full = PageWidth() - 56, groupWidth = 112;
    Place(RC_SELECTION_TITLE, margin, 20, full, 40);
    Place(RC_SELECTION_SUBTITLE, margin, 76, full, 28);
    Place(RC_SYSTEM_HEADING, margin, 134, full - groupWidth - 8, 28);
    Place(RC_SYSTEM_ALL, margin + full - groupWidth, 134, groupWidth, 28);
    for (int i = 0; i < 5; ++i)
        Place(RC_SYSTEM_FIRST + i, margin, 180 + 44 * i, full, 40);
    Place(RC_SYSTEM_COUNT, margin, 412, full, 22);
    Place(RC_SUMMARY_HEADING, margin, 470, full - groupWidth - 8, 28);
    Place(RC_SUMMARY_ALL, margin + full - groupWidth, 470, groupWidth, 28);
    for (int i = 0; i < 4; ++i)
        Place(RC_SUMMARY_FIRST + i, margin, 516 + 44 * i, full, 40);
    Place(RC_SUMMARY_COUNT, margin, 704, full, 22);
    Place(RC_SELECTION_STATUS, margin, 752, full, 36);
    Place(RC_SELECTION_NEXT, margin + full - 120, 800, 120, 36);
}

bool ReportSelectionPage::Validate() {
    if (ReportSession::SystemCount() + ReportSession::SummaryCount() > 0) {
        SetDlgItemText(RC_SELECTION_STATUS, L"");
        return true;
    }
    SetDlgItemText(RC_SELECTION_STATUS, L"Select at least one report before continuing.");
    EnsureVisible(GetDlgItem(RC_SELECTION_STATUS));
    return false;
}

BOOL ReportSelectionPage::OnCommand(WPARAM wp, LPARAM lp) {
    const auto id = LOWORD(wp), code = HIWORD(wp);
    if (code != BN_CLICKED)
        return ScrollPage::OnCommand(wp, lp);
    if (id == RC_SELECTION_NEXT) {
        GetParent()->SendMessage(WM_DSD_REPORT_STEP, 1);
        return TRUE;
    }
    if (id == RC_SYSTEM_ALL) {
        const bool checked = ReportSession::SystemCount() != 4;
        for (int i = 0; i < 4; ++i)
            ReportSession::systemSheets[i] = checked;
    } else if (id == RC_SUMMARY_ALL || (id >= RC_SUMMARY_FIRST && id <= RC_SUMMARY_LAST) || id == RC_SYSTEM_LAST)
        return TRUE;
    else if (id >= RC_SYSTEM_FIRST && id <= RC_SYSTEM_LAST)
        ReportSession::systemSheets[id - RC_SYSTEM_FIRST] = IsDlgButtonChecked(id) == BST_CHECKED;
    else
        return ScrollPage::OnCommand(wp, lp);
    Synchronize();
    SetDlgItemText(RC_SELECTION_STATUS, L"");
    return TRUE;
}

int ReportSystemSelectionPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, ReportUi::Style);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"System selection", RC_SYSTEM_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(RC_SYSTEM_TITLE))->SetPlainTitle();
    Label(L"Choose all registered systems or a specific selection.", RC_SYSTEM_SUBTITLE);
    Control<CButton>(L"All Systems", BS_AUTORADIOBUTTON | WS_GROUP, RC_ALL_SYSTEMS);
    Control<CButton>(L"Selected Systems", BS_AUTORADIOBUTTON, RC_SELECTED_SYSTEMS);
    Label(L"No registered systems available.", RC_SYSTEM_EMPTY);
    Label(L"", RC_SELECTED_COUNT);
    Label(L"", RC_SYSTEM_STATUS);
    UiStyle::TextColor(*GetDlgItem(RC_SYSTEM_STATUS), ReportUi::Style.amber);
    Control<CButton>(L"← Back", BS_PUSHBUTTON, RC_SYSTEM_BACK);
    auto &next = static_cast<UiButton &>(Control<CButton>(L"Next →", BS_PUSHBUTTON, RC_SYSTEM_NEXT));
    next.SetPrimary(true);
    m_layoutReady = true;
    RefreshSystems();
    return 0;
}

void ReportSystemSelectionPage::LayoutContent() {
    const int margin = 28, full = PageWidth() - 56;
    const int sectionEnd = m_systemIds.empty() ? 290 : 242 + static_cast<int>(m_systemIds.size()) * 44;
    Sections({{120, sectionEnd}});
    Place(RC_SYSTEM_TITLE, margin, 20, full, 40);
    Place(RC_SYSTEM_SUBTITLE, margin, 76, full, 32);
    Place(RC_ALL_SYSTEMS, margin, 138, full, 32);
    Place(RC_SELECTED_SYSTEMS, margin, 182, full, 32);
    for (size_t i = 0; i < m_systemIds.size(); ++i)
        Place(RC_NETWORK_FIRST + static_cast<UINT>(i), margin, 230 + static_cast<int>(i) * 44, full, 40);
    Place(RC_SYSTEM_EMPTY, margin, 232, full, 40);
    Place(RC_SELECTED_COUNT, margin, sectionEnd + 16, full, 26);
    Place(RC_SYSTEM_STATUS, margin, sectionEnd + 50, full, 44);
    Place(RC_SYSTEM_BACK, margin, sectionEnd + 110, 120, 36);
    Place(RC_SYSTEM_NEXT, margin + full - 120, sectionEnd + 110, 120, 36);
    m_contentHeight = sectionEnd + 178;
}

void ReportSystemSelectionPage::UpdateSelection() {
    CheckDlgButton(RC_ALL_SYSTEMS, ReportSession::allSystems ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(RC_SELECTED_SYSTEMS, ReportSession::allSystems ? BST_UNCHECKED : BST_CHECKED);
    for (size_t i = 0; i < m_systemIds.size(); ++i) {
        const UINT id = RC_NETWORK_FIRST + static_cast<UINT>(i);
        CheckDlgButton(id, ReportSession::allSystems || ReportSession::selectedSystems.contains(m_systemIds[i])
                               ? BST_CHECKED
                               : BST_UNCHECKED);
        GetDlgItem(id)->EnableWindow(!ReportSession::allSystems);
        GetDlgItem(id)->Invalidate(FALSE);
    }
    CString text;
    text.Format(L"Selected Systems: %d", ReportSession::SelectedSystemCount());
    SetDlgItemText(RC_SELECTED_COUNT, text);
}

void ReportSystemSelectionPage::RefreshSystems() {
    if (!m_layoutReady)
        return;
    ReportSession::InitializeSystems();
    m_systemIds.clear();
    for (const auto &system : NetworkSession::Drafts()) {
        if (!ReportSession::Eligible(system.id))
            continue;
        const UINT id = RC_NETWORK_FIRST + static_cast<UINT>(m_systemIds.size());
        if (m_systemIds.size() >= m_rows) {
            auto row = std::make_unique<ReportCheckBox>(false);
            if (!row->Create(system.name, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(0, 0, 1, 1), this,
                             id))
                AfxThrowResourceException();
            row->SetFont(&m_font);
            SetWindowTheme(row->m_hWnd, L"", L"");
            m_controls.push_back(std::move(row));
            ++m_rows;
        }
        SetDlgItemText(id, system.name);
        m_systemIds.push_back(system.id);
    }
    for (size_t i = 0; i < m_rows; ++i)
        GetDlgItem(RC_NETWORK_FIRST + static_cast<UINT>(i))->ShowWindow(i < m_systemIds.size() ? SW_SHOW : SW_HIDE);
    GetDlgItem(RC_SYSTEM_EMPTY)->ShowWindow(m_systemIds.empty() ? SW_SHOW : SW_HIDE);
    // Keep native keyboard tab order aligned with the visible list as rows are added.
    const auto after = [&](UINT id, const CWnd *previous) {
        GetDlgItem(id)->SetWindowPos(previous, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
        return GetDlgItem(id);
    };
    auto *previous = after(RC_ALL_SYSTEMS, &CWnd::wndTop);
    previous = after(RC_SELECTED_SYSTEMS, previous);
    for (size_t i = 0; i < m_systemIds.size(); ++i)
        previous = after(RC_NETWORK_FIRST + static_cast<UINT>(i), previous);
    previous = after(RC_SYSTEM_BACK, previous);
    after(RC_SYSTEM_NEXT, previous);
    SetDlgItemText(RC_SYSTEM_STATUS, L"");
    UpdateSelection();
    m_presentationReady = false;
    Relayout();
}

bool ReportSystemSelectionPage::Validate() {
    if (ReportSession::SystemCount() == 0 || ReportSession::SelectedSystemCount() > 0)
        return true;
    SetDlgItemText(RC_SYSTEM_STATUS, m_systemIds.empty() ? L"Register a network before preparing system reports."
                                                         : L"Select at least one system before continuing.");
    EnsureVisible(GetDlgItem(RC_SYSTEM_STATUS));
    return false;
}

BOOL ReportSystemSelectionPage::OnCommand(WPARAM wp, LPARAM lp) {
    const auto id = LOWORD(wp), code = HIWORD(wp);
    if (code != BN_CLICKED)
        return ScrollPage::OnCommand(wp, lp);
    if (id == RC_SYSTEM_BACK) {
        GetParent()->SendMessage(WM_DSD_REPORT_STEP, 0);
        return TRUE;
    }
    if (id == RC_SYSTEM_NEXT) {
        GetParent()->SendMessage(WM_DSD_REPORT_STEP, 2);
        return TRUE;
    }
    if (id == RC_ALL_SYSTEMS || id == RC_SELECTED_SYSTEMS)
        ReportSession::allSystems = id == RC_ALL_SYSTEMS;
    else if (id >= RC_NETWORK_FIRST && id < RC_NETWORK_FIRST + m_systemIds.size() && !ReportSession::allSystems) {
        const auto systemId = m_systemIds[id - RC_NETWORK_FIRST];
        if (IsDlgButtonChecked(id) == BST_CHECKED)
            ReportSession::selectedSystems.insert(systemId);
        else
            ReportSession::selectedSystems.erase(systemId);
    } else
        return ScrollPage::OnCommand(wp, lp);
    SetDlgItemText(RC_SYSTEM_STATUS, L"");
    UpdateSelection();
    return TRUE;
}

int ReportExportPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, ReportUi::Style);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Export", RC_EXPORT_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(RC_EXPORT_TITLE))->SetPlainTitle();
    Label(L"Choose the output folder and workbook organization.", RC_EXPORT_SUBTITLE);
    Label(L"Output folder", RC_FOLDER_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(RC_FOLDER_HEADING))->SetNumber(1);
    auto &folder = static_cast<UiEdit &>(Control<CEdit>(L"", ES_AUTOHSCROLL | ES_READONLY, RC_FOLDER));
    folder.SetLimitText(32760);
    folder.SetPlaceholder(L"Select output folder...");
    Control<CButton>(L"Browse", BS_PUSHBUTTON, RC_BROWSE);
    Label(L"System report organization", RC_ORGANIZATION_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(RC_ORGANIZATION_HEADING))->SetNumber(2);
    Control<CButton>(L"All Systems in One Workbook", BS_AUTORADIOBUTTON | WS_GROUP, RC_ONE_WORKBOOK);
    Control<CButton>(L"Separate Workbook per System", BS_AUTORADIOBUTTON, RC_SEPARATE_WORKBOOKS);
    Label(L"Export summary", RC_EXPORT_SUMMARY_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(RC_EXPORT_SUMMARY_HEADING))->SetNumber(3);
    Label(L"System Reports", RC_EXPORT_SYSTEM_HEADING).SetFont(&m_buttonFont);
    Label(L"", RC_EXPORT_SYSTEM_SUMMARY);
    Label(L"Project Summary", RC_EXPORT_PROJECT_HEADING).SetFont(&m_buttonFont);
    Label(L"", RC_EXPORT_PROJECT_SUMMARY);
    Label(L"", RC_EXPORT_STATUS);
    UiStyle::TextColor(*GetDlgItem(RC_EXPORT_STATUS), ReportUi::Style.amber);
    Control<CButton>(L"← Back", BS_PUSHBUTTON, RC_EXPORT_BACK);
    auto &exportButton = static_cast<UiButton &>(Control<CButton>(L"Export", BS_PUSHBUTTON, RC_EXPORT_PREVIEW));
    exportButton.SetPrimary(true);
    m_loading = false;
    m_layoutReady = true;
    Refresh();
    Relayout();
    return 0;
}

void ReportExportPage::LayoutContent() {
    Sections({{120, 226}, {238, 386}, {398, 568}});
    const int margin = 28, full = PageWidth() - 56;
    Place(RC_EXPORT_TITLE, margin, 20, full, 40);
    Place(RC_EXPORT_SUBTITLE, margin, 76, full, 32);
    Place(RC_FOLDER_HEADING, margin, 134, full, 28);
    Place(RC_FOLDER, margin, 174, full - 112, 36);
    Place(RC_BROWSE, margin + full - 100, 174, 100, 36);
    Place(RC_ORGANIZATION_HEADING, margin, 252, full, 28);
    Place(RC_ONE_WORKBOOK, margin, 294, full, 32);
    Place(RC_SEPARATE_WORKBOOKS, margin, 338, full, 32);
    Place(RC_EXPORT_SUMMARY_HEADING, margin, 412, full, 28);
    Place(RC_EXPORT_SYSTEM_HEADING, margin, 446, full, 22);
    Place(RC_EXPORT_SYSTEM_SUMMARY, margin, 476, full, 24);
    Place(RC_EXPORT_PROJECT_HEADING, margin, 510, full, 22);
    Place(RC_EXPORT_PROJECT_SUMMARY, margin, 540, full, 24);
    Place(RC_EXPORT_STATUS, margin, 584, full, 44);
    Place(RC_EXPORT_BACK, margin, 644, 120, 36);
    Place(RC_EXPORT_PREVIEW, margin + full - 120, 644, 120, 36);
    m_contentHeight = 712;
}

void ReportExportPage::UpdateSummary() {
    CString text;
    if (ReportSession::SystemCount())
        text.Format(L"%d Systems Selected · %d Report Types", ReportSession::SelectedSystemCount(),
                    ReportSession::SystemCount());
    else
        text = L"No system reports selected.";
    SetDlgItemText(RC_EXPORT_SYSTEM_SUMMARY, text);
    text.Format(L"%d Reports Selected", ReportSession::SummaryCount());
    SetDlgItemText(RC_EXPORT_PROJECT_SUMMARY, text);
    CheckDlgButton(RC_ONE_WORKBOOK, ReportSession::separateWorkbooks ? BST_UNCHECKED : BST_CHECKED);
    CheckDlgButton(RC_SEPARATE_WORKBOOKS, ReportSession::separateWorkbooks ? BST_CHECKED : BST_UNCHECKED);
    const bool hasSystemReports = ReportSession::SystemCount() > 0;
    GetDlgItem(RC_ONE_WORKBOOK)->EnableWindow(hasSystemReports);
    GetDlgItem(RC_SEPARATE_WORKBOOKS)->EnableWindow(hasSystemReports);
}

void ReportExportPage::Refresh() {
    if (!m_layoutReady)
        return;
    m_loading = true;
    SetDlgItemText(RC_FOLDER, ReportSession::outputFolder);
    m_loading = false;
    SetDlgItemText(RC_EXPORT_STATUS, L"");
    UpdateSummary();
}

void ReportExportPage::Browse() {
    CFolderPickerDialog dialog(ReportSession::outputFolder, OFN_PATHMUSTEXIST, this);
    if (dialog.DoModal() == IDOK)
        SetDlgItemText(RC_FOLDER, dialog.GetPathName());
}

void ReportExportPage::Export() {
    if (m_exporting)
        return;
    CString folder;
    GetDlgItemText(RC_FOLDER, folder);
    folder.Trim();
    if (folder.IsEmpty() || !std::filesystem::is_directory(std::filesystem::path(folder.GetString()))) {
        SetDlgItemText(RC_EXPORT_STATUS, L"Select an existing output folder.");
        EnsureVisible(GetDlgItem(RC_EXPORT_STATUS));
        return;
    }
    dsd::reports::ReportRequest request;
    request.output_folder = folder.GetString();
    request.separate_workbooks = ReportSession::separateWorkbooks;
    for (const auto &system : NetworkSession::Drafts())
        if (ReportSession::Eligible(system.id) &&
            (ReportSession::allSystems || ReportSession::selectedSystems.contains(system.id)))
            request.network_ids.push_back(dsd::application::network_item_id("NET", system.id));
    for (int i = 0; i < 4; ++i)
        if (ReportSession::systemSheets[i])
            request.reports.push_back(static_cast<dsd::application::reports::ReportType>(i));
    try {
        m_exporting = true;
        if (!NetworkActions::RequestReportExport(request, m_hWnd))
            throw std::runtime_error("Could not start report export. Finish the current command and try again.");
        if (!m_exporting)
            return;
        GetDlgItem(RC_EXPORT_PREVIEW)->EnableWindow(FALSE);
        SetDlgItemText(RC_EXPORT_STATUS, L"Exporting Excel reports...");
    } catch (const std::exception &error) {
        m_exporting = false;
        GetDlgItem(RC_EXPORT_PREVIEW)->EnableWindow(TRUE);
        SetDlgItemText(RC_EXPORT_STATUS, CString(error.what()));
    }
}

LRESULT ReportExportPage::OnExportCompleted(WPARAM, LPARAM parameter) {
    const auto &result = *reinterpret_cast<const NetworkActions::ReportExportCompletion *>(parameter);
    m_exporting = false;
    GetDlgItem(RC_EXPORT_PREVIEW)->EnableWindow(TRUE);
    SetDlgItemText(RC_EXPORT_STATUS, result.message);
    EnsureVisible(GetDlgItem(RC_EXPORT_STATUS));
    return 0;
}

BOOL ReportExportPage::OnCommand(WPARAM wp, LPARAM lp) {
    const auto id = LOWORD(wp), code = HIWORD(wp);
    if (id == RC_FOLDER && code == EN_CHANGE && !m_loading) {
        GetDlgItemText(RC_FOLDER, ReportSession::outputFolder);
        SetDlgItemText(RC_EXPORT_STATUS, L"");
        return TRUE;
    }
    if (code == BN_CLICKED) {
        if (id == RC_BROWSE) {
            Browse();
            return TRUE;
        }
        if (id == RC_EXPORT_BACK) {
            GetParent()->SendMessage(WM_DSD_REPORT_STEP, 1);
            return TRUE;
        }
        if (id == RC_EXPORT_PREVIEW) {
            Export();
            return TRUE;
        }
        if (id == RC_ONE_WORKBOOK || id == RC_SEPARATE_WORKBOOKS) {
            ReportSession::separateWorkbooks = id == RC_SEPARATE_WORKBOOKS;
            UpdateSummary();
            SetDlgItemText(RC_EXPORT_STATUS, L"");
            return TRUE;
        }
    }
    return ScrollPage::OnCommand(wp, lp);
}

BOOL ReportsContent::CreateView(CWnd *parent, UINT id) {
    const auto *name = AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr);
    return CreateEx(WS_EX_CONTROLPARENT, name, L"BOQ & Reports", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                    CRect(0, 0, 1, 1), parent, id);
}

int ReportsContent::OnCreate(LPCREATESTRUCT cs) {
    if (CWnd::OnCreate(cs) == -1)
        return -1;
    UiStyle::SetVisualStyle(*this, ReportUi::Style);
    ModifyStyleEx(0, WS_EX_CONTROLPARENT | WS_EX_COMPOSITED);
    const auto font = [&](CFont &value, int size, int weight) {
        value.CreateFont(-Px(size), 0, 0, 0, weight, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, Fonts::Face(weight));
    };
    font(m_headerFont, 22, FW_SEMIBOLD);
    font(m_captionFont, 13, FW_NORMAL);
    font(m_kickerFont, 10, FW_MEDIUM);
    if (!m_eyebrow.Create(L"PROJECT DELIVERABLES", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, CRect(0, 0, 1, 1), this,
                          4699) ||
        !m_header.Create(L"BOQ & Reports", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, CRect(0, 0, 1, 1), this, 4700) ||
        !m_stepLabel.Create(L"", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, CRect(0, 0, 1, 1), this, 4702))
        return -1;
    m_eyebrow.SetFont(&m_kickerFont);
    m_eyebrow.SetEyebrow();
    m_header.SetFont(&m_headerFont);
    m_header.SetPlainTitle();
    m_stepLabel.SetFont(&m_captionFont);
    if (!m_selection.CreatePage(this, 4801) || !m_system.CreatePage(this, 4802) || !m_export.CreatePage(this, 4803))
        return -1;
    for (auto *page : m_pages)
        page->SetLeadingSpace(124);
    m_ready = true;
    ShowStep(0);
    return 0;
}

void ReportsContent::LayoutHeader() {
    if (!m_ready)
        return;
    CRect client;
    GetClientRect(&client);
    const int offset = m_pages[m_step]->ScrollPosition();
    const auto place = [&](CWnd &window, int y, int height) {
        window.SetWindowPos(&CWnd::wndTop, Px(28), Px(y) - offset, max(1, client.Width() - Px(56)), Px(height),
                            SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS);
        window.Invalidate(FALSE);
    };
    place(m_eyebrow, 18, 16);
    place(m_header, 44, 30);
    place(m_stepLabel, 84, 24);
}

void ReportsContent::LayoutViews() {
    if (!m_ready)
        return;
    CRect rect;
    GetClientRect(&rect);
    for (auto *page : m_pages)
        page->SetWindowPos(&CWnd::wndBottom, 0, 0, max(1, rect.Width()), max(1, rect.Height()),
                           SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS);
    LayoutHeader();
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

void ReportsContent::ShowStep(int target) {
    m_step = target;
    if (target == 0)
        m_selection.Refresh();
    else if (target == 1)
        m_system.RefreshSystems();
    else
        m_export.Refresh();
    const wchar_t *names[] = {L"Report Selection", L"Select Systems", L"Export"};
    CString text;
    text.Format(L"Step %d of 3 — %s", target + 1, names[target]);
    m_stepLabel.SetWindowText(text);
    for (size_t i = 0; i < m_pages.size(); ++i)
        m_pages[i]->ShowWindow(static_cast<int>(i) == target ? SW_SHOW : SW_HIDE);
    LayoutViews();
}

bool ReportsContent::Navigate(int target) {
    if (target < 0 || target > 2 || std::abs(target - m_step) != 1)
        return false;
    if (target > m_step) {
        if (!m_selection.Validate()) {
            ShowStep(0);
            return false;
        }
        if (target == 2) {
            m_system.RefreshSystems();
            if (!m_system.Validate()) {
                ShowStep(1);
                m_system.Validate();
                return false;
            }
        }
    }
    ShowStep(target);
    return true;
}

void ReportsContent::Refresh() {
    if (m_ready)
        ShowStep(m_step);
}

LRESULT ReportsContent::OnStepRequested(WPARAM target, LPARAM) {
    Navigate(static_cast<int>(target));
    return 0;
}

LRESULT ReportsContent::OnPageScrolled(WPARAM, LPARAM) {
    LayoutHeader();
    return 0;
}

void ReportsContent::OnSize(UINT type, int cx, int cy) {
    CWnd::OnSize(type, cx, cy);
    LayoutViews();
}

BOOL ReportsContent::OnEraseBkgnd(CDC *dc) {
    CRect rect;
    GetClientRect(&rect);
    dc->FillSolidRect(rect, ReportUi::Style.background);
    return TRUE;
}

HBRUSH ReportsContent::OnCtlColor(CDC *dc, CWnd *, UINT) {
    dc->SetTextColor(ReportUi::Style.muted);
    dc->SetBkColor(ReportUi::Style.background);
    ::SetDCBrushColor(dc->GetSafeHdc(), ReportUi::Style.background);
    return static_cast<HBRUSH>(::GetStockObject(DC_BRUSH));
}

BOOL ReportsContent::OnMouseWheel(UINT flags, short delta, CPoint point) {
    if (m_ready)
        m_pages[m_step]->SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(flags, static_cast<WORD>(delta)),
                                     MAKELPARAM(point.x, point.y));
    return TRUE;
}

void ReportsContent::OnVScroll(UINT code, UINT position, CScrollBar *) {
    if (m_ready)
        m_pages[m_step]->SendMessage(WM_VSCROLL, MAKEWPARAM(code, position));
}

BOOL ReportsContent::PreTranslateMessage(MSG *message) {
    if (m_ready && m_pages[m_step]->PreTranslateMessage(message))
        return TRUE;
    return CWnd::PreTranslateMessage(message);
}

LRESULT ReportsContent::OnPrint(WPARAM wp, LPARAM) {
    auto *dc = CDC::FromHandle(reinterpret_cast<HDC>(wp));
    CRect client;
    GetClientRect(&client);
    dc->FillSolidRect(client, ReportUi::Style.background);
    const auto print = [&](CWnd &window) {
        CRect rect;
        window.GetWindowRect(&rect);
        ScreenToClient(&rect);
        const int saved = dc->SaveDC();
        dc->IntersectClipRect(client);
        dc->OffsetViewportOrg(rect.left, rect.top);
        dc->IntersectClipRect(0, 0, rect.Width(), rect.Height());
        window.SendMessage(WM_PRINT, wp, PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
        dc->RestoreDC(saved);
    };
    if (m_ready) {
        print(*m_pages[m_step]);
        print(m_eyebrow);
        print(m_header);
        print(m_stepLabel);
    }
    return 0;
}
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakeReportsPanel() {
    return std::make_unique<ContentPalette<ReportsContent, 4900, true>>();
}
#endif
