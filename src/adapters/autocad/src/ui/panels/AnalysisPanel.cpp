#include "autocad/ui/panels/AnalysisPanel.h"
#include <cmath>
#include <cwchar>
#include <exception>
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif

namespace {
std::array<CRect, 3> Columns(const CRect &rect, HWND window) {
    const int first = UiStyle::Px(window, 76), rest = (rect.Width() - first) / 2, pad = UiStyle::Px(window, 12);
    return {CRect(rect.left + pad, rect.top, rect.left + first, rect.bottom),
            CRect(rect.left + first + pad, rect.top, rect.left + first + rest, rect.bottom),
            CRect(rect.left + first + rest + pad, rect.top, rect.right - pad, rect.bottom)};
}

class ClashTableHeader final : public CStatic {
    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto *dc = CDC::FromHandle(item->hDC);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);
        const auto fill = UiStyle::Blend(colors.section, colors.bright, 4);
        dc->FillSolidRect(rect, colors.section);
        UiStyle::Rounded(*dc, rect, fill, fill, UiStyle::Px(m_hWnd, 6));
        auto *old = dc->SelectObject(GetFont());
        dc->SetBkMode(TRANSPARENT);
        dc->SetTextColor(colors.muted);
        auto columns = Columns(rect, m_hWnd);
        const wchar_t *names[] = {L"ID", L"Component 1", L"Component 2"};
        for (int i = 0; i < 3; ++i)
            dc->DrawText(names[i], columns[i], DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc->SelectObject(old);
    }
};

// One native button per row gives mouse, keyboard and accessibility activation.
class ClashRow final : public CButton {
    std::array<CString, 3> m_cells;
    bool m_hover = false;

    void Paint(CDC &dc) {
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect;
        GetClientRect(&rect);
        const bool focus = (GetState() & BST_FOCUS) != 0, down = (GetState() & BST_PUSHED) != 0;
        const auto fill = UiStyle::Blend(colors.section, colors.accent, down ? 14 : ((focus || m_hover) ? 7 : 0));
        dc.FillSolidRect(rect, fill);
        dc.FillSolidRect(0, rect.bottom - 1, rect.Width(), 1, UiStyle::Blend(colors.section, colors.border, 35));
        auto *old = dc.SelectObject(GetFont());
        dc.SetBkMode(TRANSPARENT);
        auto columns = Columns(rect, m_hWnd);
        for (int i = 0; i < 3; ++i) {
            dc.SetTextColor(i == 0 ? colors.bright : colors.text);
            dc.DrawText(m_cells[i], columns[i], DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (focus) {
            CRect edge = rect;
            edge.DeflateRect(1, 1);
            dc.DrawFocusRect(edge);
        }
        dc.SelectObject(old);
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
            TRACKMOUSEEVENT event = {sizeof(event), TME_LEAVE, m_hWnd, 0};
            TrackMouseEvent(&event);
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
    void SetRecord(const DuctUi::Demo::Clash &clash) {
        m_cells = {clash.id, clash.first.id, clash.second.id};
        SetWindowText(CString(clash.id) + L", " + clash.first.id + L", " + clash.second.id);
        Invalidate(FALSE);
    }
};
BEGIN_MESSAGE_MAP(ClashRow, CButton)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_WM_MOUSEMOVE()
ON_WM_SETFOCUS()
ON_WM_KILLFOCUS()
ON_MESSAGE(WM_MOUSELEAVE, OnMouseLeave)
ON_MESSAGE(WM_PRINT, OnPrint)
ON_MESSAGE(WM_PRINTCLIENT, OnPrint)
END_MESSAGE_MAP()

class DetectionProgress final : public CStatic {
    int m_percent = 0;

    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto *dc = CDC::FromHandle(item->hDC);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);
        dc->FillSolidRect(rect, colors.section);
        UiStyle::Rounded(*dc, rect, colors.input, colors.input, UiStyle::Px(m_hWnd, 4));
        CRect fill = rect;
        fill.DeflateRect(1, 1);
        fill.right = fill.left + MulDiv(fill.Width(), std::clamp(m_percent, 0, 100), 100);
        if (fill.Width() > 0)
            UiStyle::Rounded(*dc, fill, colors.accent, colors.accent, UiStyle::Px(m_hWnd, 3));
    }

public:
    void SetProgress(int percent) {
        m_percent = percent;
        Invalidate(FALSE);
    }
};

CString ElapsedText(std::chrono::milliseconds elapsed) {
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
    CString text;
    text.Format(L"%02lld:%02lld", static_cast<long long>(seconds / 60), static_cast<long long>(seconds % 60));
    return text;
}

constexpr UINT SC_TITLE = 20400, SC_SUBTITLE = 20401, SC_SECTION = 20402, SC_NOTICE = 20403;
} // namespace

BEGIN_MESSAGE_MAP(CollisionDetectionPage, ScrollPage)
ON_WM_CREATE()
ON_WM_TIMER()
ON_WM_DESTROY()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(AnalysisSectionsPage, ScrollPage)
ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(AnalysisContent, TabbedContent)
ON_WM_CREATE()
END_MESSAGE_MAP()

void CollisionDetectionPage::CreateResults() {
    const auto first = m_controls.size();
    Label(L"Detect clashes between registered duct systems", CC_SUBTITLE);
    Label(L"Detection settings", CC_SETTINGS, true);
    static_cast<UiHeading *>(GetDlgItem(CC_SETTINGS))->SetNumber(1);
    Label(L"Minimum Clearance (mm)", CC_CLEARANCE_LABEL);
    auto &clearance = Control<CEdit>(L"", ES_AUTOHSCROLL, CC_CLEARANCE);
    clearance.SetLimitText(12);
    clearance.SetWindowText(L"0");
    Label(L"", CC_INPUT_MESSAGE);
    UiStyle::TextColor(*GetDlgItem(CC_INPUT_MESSAGE), UiStyle::Colors(m_hWnd).amber);
    auto &detect = Control<CButton>(L"Detect Collisions", BS_PUSHBUTTON, CC_DETECT);
    static_cast<UiButton &>(detect).SetPrimary(true);
    CreateOperationControls();
    Label(L"Clash results", CC_RESULTS, true);
    Label(L"0 Clashes", CC_COUNT).ModifyStyle(SS_LEFT, SS_RIGHT | SS_CENTERIMAGE);
    auto header = std::make_unique<ClashTableHeader>();
    if (!header->Create(L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), this, CC_TABLE_HEADER))
        AfxThrowResourceException();
    header->SetFont(&m_font);
    m_controls.push_back(std::move(header));
    // Empty native rows are populated only from a successfully committed preview result.
    for (std::size_t i = 0; i < DuctUi::Demo::Clashes.size(); ++i) {
        auto row = std::make_unique<ClashRow>();
        if (!row->Create(L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(0, 0, 1, 1), this,
                         CC_ROW_FIRST + static_cast<UINT>(i)))
            AfxThrowResourceException();
        row->SetFont(&m_font);
        m_rows.push_back(row.get());
        m_controls.push_back(std::move(row));
    }
    Label(L"Select a clash to inspect its details", CC_HINT);
    Label(L"No detection results available yet.", CC_EMPTY_TITLE).SetFont(&m_buttonFont);
    Label(L"Run collision detection to identify duct clashes.", CC_EMPTY_DETAIL);
    Label(L"Clash markers", CC_MARKERS_HEADING, true);
    auto &markers = static_cast<UiButton &>(Control<CButton>(L"Show Markers", BS_PUSHBUTTON, CC_MARKERS));
    markers.SetIconWithText(UiButton::Icon::Eye);
    for (std::size_t i = first; i < m_controls.size(); ++i)
        m_resultsControls.push_back(m_controls[i].get());
}

void CollisionDetectionPage::CreateOperationControls() {
    Label(L"Detection progress", CC_PROGRESS_HEADING, true);
    Label(L"", CC_STAGE);
    Label(L"", CC_PERCENT).SetFont(&m_buttonFont);
    auto progress = std::make_unique<DetectionProgress>();
    if (!progress->Create(L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), this, CC_PROGRESS_BAR))
        AfxThrowResourceException();
    m_controls.push_back(std::move(progress));
    for (const auto &[id, text] : {std::pair<UINT, const wchar_t *>{CC_PROCESSED_LABEL, L"Components Processed"},
                                   {CC_FOUND_LABEL, L"Clashes Found"},
                                   {CC_ELAPSED_LABEL, L"Elapsed Time"}}) {
        Label(text, id);
        Label(L"", id + 1).ModifyStyle(SS_LEFT, SS_RIGHT | SS_CENTERIMAGE);
    }
    for (UINT id : {CC_PREPARE_STEP, CC_IDENTIFY_STEP, CC_COMPARE_STEP, CC_COLLECT_STEP})
        Label(L"", id);
    Control<CButton>(L"Cancel Detection", BS_PUSHBUTTON, CC_CANCEL);
    Label(L"", CC_SUMMARY_TITLE).SetFont(&m_buttonFont);
    Label(L"", CC_SUMMARY_BODY);
}

void CollisionDetectionPage::CreateDetails() {
    const auto first = m_controls.size();
    auto &back = Control<CButton>(L"\x2190  Back to Clash Results", BS_PUSHBUTTON | BS_LEFT, CC_BACK);
    static_cast<UiButton &>(back).SetFlat(true);
    Label(L"Clash details", CC_DETAILS, true);
    static_cast<UiHeading *>(GetDlgItem(CC_DETAILS))->SetNumber(1);
    Label(L"Clash ID", CC_CLASH_LABEL);
    Label(L"", CC_CLASH_ID);
    Label(L"Component 1", CC_FIRST_HEADING, true);
    Label(L"Component 2", CC_SECOND_HEADING, true);
    Label(L"Clash information", CC_INFO_HEADING, true);
    const std::pair<UINT, const wchar_t *> labels[] = {{CC_FIRST_ID_LABEL, L"Element ID"},
                                                       {CC_FIRST_SYSTEM_LABEL, L"System"},
                                                       {CC_FIRST_TYPE_LABEL, L"Type"},
                                                       {CC_SECOND_ID_LABEL, L"Element ID"},
                                                       {CC_SECOND_SYSTEM_LABEL, L"System"},
                                                       {CC_SECOND_TYPE_LABEL, L"Type"},
                                                       {CC_TYPE_LABEL, L"Type"},
                                                       {CC_LOCATION_LABEL, L"Location"},
                                                       {CC_DISTANCE_LABEL, L"Clearance"}};
    for (const auto &[id, text] : labels) {
        Label(text, id);
        Label(L"", id + 1);
    }
    for (UINT id : {CC_CLASH_LABEL, CC_FIRST_ID_LABEL, CC_FIRST_SYSTEM_LABEL, CC_FIRST_TYPE_LABEL, CC_SECOND_ID_LABEL,
                    CC_SECOND_SYSTEM_LABEL, CC_SECOND_TYPE_LABEL, CC_TYPE_LABEL, CC_DISTANCE_LABEL})
        GetDlgItem(id)->ModifyStyle(0, SS_CENTERIMAGE);
    for (UINT id : {CC_CLASH_ID, CC_FIRST_ID, CC_FIRST_SYSTEM, CC_FIRST_TYPE, CC_SECOND_ID, CC_SECOND_SYSTEM,
                    CC_SECOND_TYPE, CC_TYPE, CC_DISTANCE})
        GetDlgItem(id)->ModifyStyle(0, SS_CENTERIMAGE | SS_ENDELLIPSIS);
    for (UINT id : {CC_RULE_ONE, CC_RULE_TWO, CC_RULE_THREE}) {
        auto rule = std::make_unique<UiSeparator>();
        if (!rule->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT, CRect(0, 0, 1, 1), this, id))
            AfxThrowResourceException();
        rule->SetSubtle();
        m_controls.push_back(std::move(rule));
    }
    for (std::size_t i = first; i < m_controls.size(); ++i)
        m_detailControls.push_back(m_controls[i].get());
}

int CollisionDetectionPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Collision Detection", CC_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(CC_TITLE))->SetPlainTitle();
    CreateResults();
    CreateDetails();
    UpdateOperationControls();
    UpdateVisibility();
    m_layoutReady = true;
    Relayout();
    return 0;
}

void CollisionDetectionPage::UpdateVisibility() {
    using DuctUi::Demo::DetectionState;
    const auto state = m_operation.State();
    const bool running = m_operation.Running(), hasResults = !m_operation.Results().empty();
    for (auto *control : m_resultsControls)
        control->ShowWindow(m_details ? SW_HIDE : SW_SHOW);
    for (auto *control : m_detailControls)
        control->ShowWindow(m_details ? SW_SHOW : SW_HIDE);
    if (m_details)
        return;
    const auto show = [&](UINT id, bool visible) { GetDlgItem(id)->ShowWindow(visible ? SW_SHOW : SW_HIDE); };
    show(CC_DETECT, !running);
    GetDlgItem(CC_CLEARANCE)->EnableWindow(!running);
    show(CC_INPUT_MESSAGE, m_invalidClearance);
    for (UINT id : {CC_PROGRESS_HEADING, CC_STAGE, CC_PERCENT, CC_PROGRESS_BAR, CC_PROCESSED_LABEL, CC_PROCESSED,
                    CC_FOUND_LABEL, CC_FOUND, CC_ELAPSED_LABEL, CC_ELAPSED, CC_PREPARE_STEP, CC_IDENTIFY_STEP,
                    CC_COMPARE_STEP, CC_COLLECT_STEP, CC_CANCEL})
        show(id, running);
    const bool showProgress = running && (m_operation.Stage() == DuctUi::Demo::DetectionStage::Comparing ||
                                          m_operation.Stage() == DuctUi::Demo::DetectionStage::Collecting);
    show(CC_PERCENT, showProgress);
    show(CC_PROGRESS_BAR, showProgress);
    const bool summary =
        state == DetectionState::Completed || state == DetectionState::Failed || state == DetectionState::Cancelled;
    show(CC_SUMMARY_TITLE, summary);
    show(CC_SUMMARY_BODY, summary);
    show(CC_TABLE_HEADER, hasResults);
    show(CC_HINT, hasResults);
    show(CC_EMPTY_TITLE, !hasResults);
    show(CC_EMPTY_DETAIL, !hasResults);
    for (std::size_t i = 0; i < m_rows.size(); ++i)
        m_rows[i]->ShowWindow(i < m_operation.Results().size() ? SW_SHOW : SW_HIDE);
    GetDlgItem(CC_MARKERS)->EnableWindow(hasResults);
}

void CollisionDetectionPage::UpdateOperationControls() {
    using DuctUi::Demo::DetectionStage;
    using DuctUi::Demo::DetectionState;
    const auto state = m_operation.State();
    const auto &colors = UiStyle::Colors(m_hWnd);
    CString text;
    text.Format(L"%zu Clashes", m_operation.Results().size());
    SetDlgItemText(CC_COUNT, text);
    SetDlgItemText(CC_DETECT, state == DetectionState::Failed ? L"Retry Detection" : L"Detect Collisions");
    const bool visible = m_operation.MarkersVisible();
    auto *markers = static_cast<UiButton *>(GetDlgItem(CC_MARKERS));
    markers->SetWindowText(visible ? L"Hide Markers" : L"Show Markers");
    markers->SetIconWithText(visible ? UiButton::Icon::EyeOff : UiButton::Icon::Eye);
    markers->SetSelected(visible);
    const auto &results = m_operation.Results();
    for (std::size_t i = 0; i < results.size() && i < m_rows.size(); ++i)
        static_cast<ClashRow *>(m_rows[i])->SetRecord(results[i]);
    const bool hasResults = !results.empty();
    SetDlgItemText(CC_EMPTY_TITLE,
                   state == DetectionState::Completed ? L"No clashes found." : L"No detection results available yet.");
    SetDlgItemText(CC_EMPTY_DETAIL, state == DetectionState::Completed
                                        ? L"No conflicting component pairs were found in the preview."
                                        : L"Run collision detection to identify duct clashes.");
    if (m_operation.Running()) {
        const int stage = static_cast<int>(m_operation.Stage());
        const wchar_t *current[] = {
            L"Simulation: preparing sample network geometry...", L"Simulation: identifying sample duct components...",
            L"Simulation: comparing sample component pairs...", L"Simulation: collecting sample clash results..."};
        SetDlgItemText(CC_STAGE, current[stage]);
        const auto percent = m_operation.Percentage();
        // Before comparison only the stage text is shown. A full comparison bar
        // remains visible during collection; it does not imply publication is done.
        const bool collecting = m_operation.Stage() == DetectionStage::Collecting;
        const bool showProgress = percent.has_value() || collecting;
        const int comparisonPercent = collecting ? 100 : percent.value_or(0);
        text.Format(L"%d%% of component pairs", comparisonPercent);
        SetDlgItemText(CC_PERCENT, text);
        static_cast<DetectionProgress *>(GetDlgItem(CC_PROGRESS_BAR))->SetProgress(comparisonPercent);
        GetDlgItem(CC_PERCENT)->ShowWindow(showProgress && !m_details ? SW_SHOW : SW_HIDE);
        GetDlgItem(CC_PROGRESS_BAR)->ShowWindow(showProgress && !m_details ? SW_SHOW : SW_HIDE);
        text.Format(L"%zu / %zu", m_operation.ComponentsProcessed(), m_operation.TotalComponents());
        SetDlgItemText(CC_PROCESSED, text);
        text.Format(L"%zu", m_operation.ClashesFound());
        SetDlgItemText(CC_FOUND, text);
        SetDlgItemText(CC_ELAPSED, ElapsedText(m_operation.Elapsed()));
        const UINT ids[] = {CC_PREPARE_STEP, CC_IDENTIFY_STEP, CC_COMPARE_STEP, CC_COLLECT_STEP};
        const wchar_t *names[] = {L"Preparing network geometry", L"Identifying duct components",
                                  L"Comparing component pairs", L"Collecting clash results"};
        for (int i = 0; i < 4; ++i) {
            text = (i < stage ? CString(L"\x2713  ") : (i == stage ? CString(L"\x25CF  ") : CString(L"\x25CB  "))) +
                   names[i];
            SetDlgItemText(ids[i], text);
            UiStyle::TextColor(*GetDlgItem(ids[i]), i == stage ? colors.accent : colors.muted);
            GetDlgItem(ids[i])->Invalidate(FALSE);
        }
    }
    if (state == DetectionState::Completed) {
        SetDlgItemText(CC_SUMMARY_TITLE, L"\x2713  Detection Completed");
        UiStyle::TextColor(*GetDlgItem(CC_SUMMARY_TITLE), colors.success);
        text.Format(L"%zu Clashes Found\n%zu Components Processed\nElapsed Time: %s", results.size(),
                    m_operation.ComponentsProcessed(), ElapsedText(m_operation.Elapsed()).GetString());
        SetDlgItemText(CC_SUMMARY_BODY, text);
    } else if (state == DetectionState::Failed) {
        SetDlgItemText(CC_SUMMARY_TITLE, L"\x2715  Detection Failed");
        UiStyle::TextColor(*GetDlgItem(CC_SUMMARY_TITLE), colors.danger);
        text = L"Unable to complete collision detection.\nReason: " + CString(m_operation.Error().c_str()) + L"\n" +
               (hasResults ? L"Previous results are preserved." : L"No previous results are available.");
        SetDlgItemText(CC_SUMMARY_BODY, text);
    } else if (state == DetectionState::Cancelled) {
        SetDlgItemText(CC_SUMMARY_TITLE, L"Detection Cancelled");
        UiStyle::TextColor(*GetDlgItem(CC_SUMMARY_TITLE), colors.muted);
        SetDlgItemText(CC_SUMMARY_BODY, hasResults ? L"Incomplete results discarded. Previous results are preserved."
                                                   : L"Incomplete results discarded. No results have been published.");
    }
    GetDlgItem(CC_SUMMARY_TITLE)->Invalidate(FALSE);
}

void CollisionDetectionPage::RefreshPresentation() {
    UpdateOperationControls();
    UpdateVisibility();
    m_presentationReady = false;
    Relayout();
}

void CollisionDetectionPage::StartDetection() {
    if (m_operation.Running() || !ValidClearance())
        return;
    m_invalidClearance = false;
    m_operation.Start(m_nextFailure);
    m_nextFailure.reset();
    if (!SetTimer(41, 350, nullptr)) {
        CString error;
        error.Format(L"Unable to start the preview timer (error %lu).", GetLastError());
        m_operation.Fail(error.GetString());
    }
    RefreshPresentation();
    if (m_operation.Running())
        EnsureVisible(GetDlgItem(CC_STAGE));
}

void CollisionDetectionPage::CancelDetection() {
    if (!m_operation.Running())
        return;
    KillTimer(41);
    m_operation.Cancel();
    RefreshPresentation();
}

void CollisionDetectionPage::OnTimer(UINT_PTR timer) {
    if (timer != 41 || !m_operation.Running()) {
        ScrollPage::OnTimer(timer);
        return;
    }
    try {
        m_operation.Advance();
    } catch (const std::exception &error) {
        m_operation.Fail(CString(error.what()).GetString());
    }
    if (m_operation.Running())
        UpdateOperationControls();
    else {
        KillTimer(41);
        RefreshPresentation();
    }
}

void CollisionDetectionPage::OnDestroy() {
    KillTimer(41);
    m_operation.Cancel();
    ScrollPage::OnDestroy();
}

void CollisionDetectionPage::ShowDetails(std::size_t index) {
    if (index >= m_operation.Results().size())
        return;
    const auto &clash = m_operation.Results()[index];
    m_resultsScroll = m_scroll;
    m_selected = index;
    m_details = true;
    // Preview inspection reads the committed record. Drawing navigation/highlights
    // and region selection are deliberately left to the future AutoCAD adapter.
    SetDlgItemText(CC_CLASH_ID, clash.id);
    SetDlgItemText(CC_FIRST_ID, clash.first.id);
    SetDlgItemText(CC_FIRST_SYSTEM, clash.first.system);
    SetDlgItemText(CC_FIRST_TYPE, clash.first.type);
    SetDlgItemText(CC_SECOND_ID, clash.second.id);
    SetDlgItemText(CC_SECOND_SYSTEM, clash.second.system);
    SetDlgItemText(CC_SECOND_TYPE, clash.second.type);
    SetDlgItemText(CC_TYPE, clash.type);
    CString value;
    value.Format(L"X: %.0f, Y: %.0f, Z: %.0f mm", clash.x, clash.y, clash.z);
    SetDlgItemText(CC_LOCATION, value);
    value.Format(L"%.0f mm", clash.clearance);
    SetDlgItemText(CC_DISTANCE, value);
    UpdateVisibility();
    m_scroll = 0;
    m_presentationReady = false;
    Relayout();
    GetDlgItem(CC_BACK)->SetFocus();
}

void CollisionDetectionPage::ShowResults() {
    m_details = false;
    UpdateVisibility();
    m_scroll = m_resultsScroll;
    m_presentationReady = false;
    Relayout();
    if (m_selected < m_operation.Results().size())
        GetDlgItem(CC_ROW_FIRST + static_cast<UINT>(m_selected))->SetFocus();
}

bool CollisionDetectionPage::ValidClearance() {
    CString text;
    GetDlgItemText(CC_CLEARANCE, text);
    text.Trim();
    wchar_t *end = nullptr;
    const auto value = std::wcstod(text.GetString(), &end);
    if (text.IsEmpty() || end == text.GetString() || *end != L'\0' || !std::isfinite(value) || value < 0) {
        m_invalidClearance = true;
        SetDlgItemText(CC_INPUT_MESSAGE, L"Enter a non-negative clearance in millimeters.");
        RefreshPresentation();
        GetDlgItem(CC_CLEARANCE)->SetFocus();
        EnsureVisible(GetDlgItem(CC_CLEARANCE));
        return false;
    }
    return true;
}

BOOL CollisionDetectionPage::OnCommand(WPARAM wp, LPARAM lp) {
    const UINT id = LOWORD(wp), code = HIWORD(wp);
    if (code == BN_CLICKED && !m_details && id >= CC_ROW_FIRST && id < CC_ROW_FIRST + m_operation.Results().size()) {
        ShowDetails(id - CC_ROW_FIRST);
        return TRUE;
    }
    if (code == BN_CLICKED && id == CC_BACK && m_details) {
        ShowResults();
        return TRUE;
    }
    if (code == BN_CLICKED && id == CC_DETECT && !m_details) {
        StartDetection();
        return TRUE;
    }
    if (code == BN_CLICKED && id == CC_CANCEL) {
        CancelDetection();
        return TRUE;
    }
    if (code == BN_CLICKED && id == CC_MARKERS && !m_details && !m_operation.Results().empty()) {
        m_operation.ToggleMarkers();
        UpdateOperationControls();
        return TRUE;
    }
    return ScrollPage::OnCommand(wp, lp);
}

void CollisionDetectionPage::LayoutContent() {
    using DuctUi::Demo::DetectionState;
    const int full = PageWidth() - 56;
    Place(CC_TITLE, 28, 20, full, 44);
    if (m_details) {
        Sections({{134, 800}});
        Place(CC_BACK, 28, 76, full, 32);
        Place(CC_DETAILS, 28, 146, full, 28);
        const auto row = [&](UINT label, UINT value, int y, int height = 28) {
            Place(label, 28, y, 104, height);
            Place(value, 144, y, full - 116, height);
        };
        row(CC_CLASH_LABEL, CC_CLASH_ID, 190);
        Place(CC_RULE_ONE, 28, 230, full, 1);
        Place(CC_FIRST_HEADING, 28, 244, full, 28);
        row(CC_FIRST_ID_LABEL, CC_FIRST_ID, 282);
        row(CC_FIRST_SYSTEM_LABEL, CC_FIRST_SYSTEM, 320);
        row(CC_FIRST_TYPE_LABEL, CC_FIRST_TYPE, 358);
        Place(CC_RULE_TWO, 28, 404, full, 1);
        Place(CC_SECOND_HEADING, 28, 422, full, 28);
        row(CC_SECOND_ID_LABEL, CC_SECOND_ID, 460);
        row(CC_SECOND_SYSTEM_LABEL, CC_SECOND_SYSTEM, 498);
        row(CC_SECOND_TYPE_LABEL, CC_SECOND_TYPE, 536);
        Place(CC_RULE_THREE, 28, 580, full, 1);
        Place(CC_INFO_HEADING, 28, 598, full, 28);
        row(CC_TYPE_LABEL, CC_TYPE, 636);
        row(CC_LOCATION_LABEL, CC_LOCATION, 674, 48);
        row(CC_DISTANCE_LABEL, CC_DISTANCE, 734);
        m_contentHeight = 832;
        return;
    }
    const auto state = m_operation.State();
    const bool running = m_operation.Running();
    const int extra = m_invalidClearance ? 36 : 0, action = 302 + extra;
    int statusTop = 356 + extra, statusHeight = 0, detectY = action;
    if (running) {
        statusTop = action;
        statusHeight = 402;
    } else if (state == DetectionState::Completed)
        statusHeight = 140;
    else if (state == DetectionState::Cancelled)
        statusHeight = 96;
    else if (state == DetectionState::Failed) {
        statusTop = action;
        statusHeight = 190;
        detectY = statusTop + statusHeight + 24;
    }
    const int resultsTop =
        state == DetectionState::Failed ? detectY + 54 : (statusHeight ? statusTop + statusHeight + 12 : 356 + extra);
    const int rows = static_cast<int>(m_operation.Results().size()), table = resultsTop + 56;
    const int resultsEnd = rows ? table + 34 + rows * 42 + 64 : resultsTop + 194;
    const int markersTop = resultsEnd + 12, markersEnd = markersTop + 112;
    std::vector<CRect> sections{CRect(12, 120, PageWidth() - 12, 274 + extra)};
    if (statusHeight)
        sections.emplace_back(12, statusTop, PageWidth() - 12, statusTop + statusHeight);
    sections.emplace_back(12, resultsTop, PageWidth() - 12, resultsEnd);
    sections.emplace_back(12, markersTop, PageWidth() - 12, markersEnd);
    m_sections = std::move(sections);
    Place(CC_SUBTITLE, 28, 76, full, 32);
    Place(CC_SETTINGS, 28, 134, full, 28);
    Place(CC_CLEARANCE_LABEL, 28, 182, full, 24);
    Place(CC_CLEARANCE, 28, 214, full, 34);
    Place(CC_INPUT_MESSAGE, 28, 254, full, 44);
    const int actionWidth = min(full, 260);
    Place(CC_DETECT, 28 + (full - actionWidth) / 2, detectY, actionWidth, 38);
    if (running) {
        Place(CC_PROGRESS_HEADING, 28, statusTop + 12, full, 28);
        static_cast<UiHeading *>(GetDlgItem(CC_PROGRESS_HEADING))->SetNumber(2);
        Place(CC_STAGE, 28, statusTop + 54, full, 30);
        Place(CC_PERCENT, 28, statusTop + 88, full, 24);
        Place(CC_PROGRESS_BAR, 28, statusTop + 116, full, 8);
        const auto counter = [&](UINT label, UINT value, int y) {
            Place(label, 28, y, full - 100, 24);
            Place(value, 28 + full - 100, y, 100, 24);
        };
        counter(CC_PROCESSED_LABEL, CC_PROCESSED, statusTop + 140);
        counter(CC_FOUND_LABEL, CC_FOUND, statusTop + 170);
        counter(CC_ELAPSED_LABEL, CC_ELAPSED, statusTop + 200);
        const UINT steps[] = {CC_PREPARE_STEP, CC_IDENTIFY_STEP, CC_COMPARE_STEP, CC_COLLECT_STEP};
        for (int i = 0; i < 4; ++i)
            Place(steps[i], 28, statusTop + 236 + i * 26, full, 22);
        Place(CC_CANCEL, 28 + (full - actionWidth) / 2, statusTop + 352, actionWidth, 34);
    } else if (statusHeight) {
        Place(CC_SUMMARY_TITLE, 28, statusTop + 14, full, 28);
        Place(CC_SUMMARY_BODY, 28, statusTop + 54, full, statusHeight - 66);
    }
    static_cast<UiHeading *>(GetDlgItem(CC_RESULTS))->SetNumber(running ? 3 : 2);
    Place(CC_RESULTS, 28, resultsTop + 12, full - 110, 28);
    Place(CC_COUNT, 28 + full - 110, resultsTop + 12, 110, 28);
    if (rows) {
        Place(CC_TABLE_HEADER, 28, table, full, 34);
        for (int i = 0; i < rows; ++i)
            Place(CC_ROW_FIRST + i, 28, table + 34 + i * 42, full, 42);
        Place(CC_HINT, 28, table + 34 + rows * 42 + 18, full, 28);
    } else {
        Place(CC_EMPTY_TITLE, 28, resultsTop + 68, full, 32);
        Place(CC_EMPTY_DETAIL, 28, resultsTop + 110, full, 48);
    }
    static_cast<UiHeading *>(GetDlgItem(CC_MARKERS_HEADING))->SetNumber(running ? 4 : 3);
    Place(CC_MARKERS_HEADING, 28, markersTop + 12, full, 28);
    Place(CC_MARKERS, 28 + (full - actionWidth) / 2, markersTop + 58, actionWidth, 36);
    m_contentHeight = markersEnd + 32;
}

void AnalysisSectionsPage::LayoutContent() {
    const int full = PageWidth() - 56;
    Sections({{120, 254}});
    Place(SC_TITLE, 28, 20, full, 44);
    Place(SC_SUBTITLE, 28, 76, full, 32);
    Place(SC_SECTION, 28, 134, full, 28);
    Place(SC_NOTICE, 28, 182, full, 48);
    m_contentHeight = 286;
}

int AnalysisSectionsPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Sections", SC_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(SC_TITLE))->SetPlainTitle();
    Label(L"Section tools", SC_SUBTITLE);
    Label(L"Section configuration", SC_SECTION, true);
    static_cast<UiHeading *>(GetDlgItem(SC_SECTION))->SetNumber(1);
    Label(L"This tab is reserved for section configuration.", SC_NOTICE);
    m_layoutReady = true;
    Relayout();
    return 0;
}

void AnalysisSectionsPage::LoadPreviewRegion(const DuctUi::Demo::Clash &clash) {
    CString text;
    text.Format(L"Clash region preview: %s\nLocation: %.0f, %.0f, %.0f mm", clash.id, clash.x, clash.y, clash.z);
    SetDlgItemText(SC_NOTICE, text);
}

int AnalysisContent::OnCreate(LPCREATESTRUCT cs) {
    if (CWnd::OnCreate(cs) == -1)
        return -1;
    if (!CreateHeader(L"Analysis", L"SYSTEM ANALYSIS", 20500, 20501, 20499))
        return -1;
    if (!m_collision.CreatePage(this, 20601) || !m_sections.CreatePage(this, 20602))
        return -1;
    AttachPages({&m_collision, &m_sections}, {L"Collision Detection", L"Sections"});
    return 0;
}
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakeAnalysisPanel() {
    return std::make_unique<ContentPalette<AnalysisContent, 20700, false>>();
}
#endif
