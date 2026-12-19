#include "autocad/ui/panels/SectionsPanel.h"
#include "autocad/ui/controls/UiStatusBadge.h"
#include "autocad/ui/model/ManualSectionGeneration.h"
#include "autocad/ui/model/ManualSectionSelection.h"
#include <algorithm>
#include <cwctype>

namespace {
const wchar_t *ViewName(int type) {
    static const wchar_t *names[] = {L"3D", L"Plan", L"Elevation"};
    return names[std::clamp(type, 0, 2)];
}

bool IsRegionAction(ManualSectionGeneration::Action action) {
    using Action = ManualSectionGeneration::Action;
    return action == Action::ToggleRegion || action == Action::ReverseRegion || action == Action::SaveRegion;
}

CString ViewTitle(int id) {
    CString value;
    value.Format(L"View %02d", id);
    return value;
}
} // namespace
BEGIN_MESSAGE_MAP(AnalysisSectionsPage, ScrollPage)
ON_WM_CREATE()
ON_WM_ERASEBKGND()
ON_WM_DESTROY()
ON_MESSAGE(ManualSectionSelection::Changed, OnSectionSelectionChanged)
ON_MESSAGE(ManualSectionGeneration::Changed, OnSectionGenerationChanged)
END_MESSAGE_MAP()

int AnalysisSectionsPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Sections", SC_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(SC_TITLE))->SetPlainTitle();
    Label(L"Section drawings from registered networks", SC_SUBTITLE);
    Label(L"Section workflow", SC_WORKFLOW_LABEL);
    auto &manual = static_cast<UiButton &>(Control<CButton>(L"Manual Sections", BS_PUSHBUTTON, SC_WORKFLOW_MANUAL));
    manual.SetIcon(UiButton::Icon::Scissors);
    manual.SetChoiceDescription(L"Create section drawings.");
    auto &clash = static_cast<UiButton &>(Control<CButton>(L"Clash Investigation", BS_PUSHBUTTON, SC_WORKFLOW_CLASH));
    clash.SetIcon(UiButton::Icon::AlertTriangle);
    clash.SetChoiceDescription(L"Inspect selected clashes.");
    // Match the existing network level cards: a scoped tonal lift for nested
    // saved cards.
    m_savedCardStyle = UiStyle::Colors(m_hWnd);
    m_savedCardStyle.background = m_savedCardStyle.section;
    m_savedCardStyle.section = m_savedCardStyle.elevated == CLR_INVALID
                                   ? UiStyle::Blend(m_savedCardStyle.section, m_savedCardStyle.bright, 3)
                                   : m_savedCardStyle.elevated;
    m_savedCardStyle.card = m_savedCardStyle.section;
    m_savedActionStyle = m_savedCardStyle;
    m_savedActionStyle.elevated = UiStyle::Colors(m_hWnd).input;
    Label(L"", SC_NOTICE);
    auto begin = m_controls.size();
    Label(L"Saved sections", SC_SAVED, true);
    static_cast<UiHeading *>(GetDlgItem(SC_SAVED))->SetNumber(1);
    Label(L"", SC_COUNT).ModifyStyle(SS_LEFT, SS_RIGHT | SS_CENTERIMAGE);
    Control<CButton>(L"+ Create New Section", BS_PUSHBUTTON, SC_CREATE);
    for (auto i = begin; i < m_controls.size(); ++i)
        m_manualControls.push_back(m_controls[i].get());
    begin = m_controls.size();
    Control<CButton>(L"← New Manual Section", BS_PUSHBUTTON, SC_BACK);
    Label(L"Section information", SC_INFORMATION, true);
    static_cast<UiHeading *>(GetDlgItem(SC_INFORMATION))->SetNumber(1);
    Label(L"Section Name", SC_NAME_LABEL);
    auto &name = static_cast<UiEdit &>(Control<CEdit>(L"", ES_AUTOHSCROLL, SC_NAME));
    name.SetLimitText(80);
    name.SetPlaceholder(L"e.g. Section C-C");
    Label(L"", SC_NAME_ERROR);
    UiStyle::TextColor(*GetDlgItem(SC_NAME_ERROR), UiStyle::Colors(m_hWnd).amber);
    Label(L"Section definition", SC_DEFINITION, true);
    static_cast<UiHeading *>(GetDlgItem(SC_DEFINITION))->SetNumber(2);
    Label(L"Cut Line", SC_CUT_LABEL).SetFont(&m_cardTitle);
    Label(L"Specify two points in the drawing.\nThey define the section cut and width.", SC_CUT_HELP);
    static_cast<UiButton &>(Control<CButton>(L"+ Select Cut Line", BS_PUSHBUTTON, SC_CUT))
        .SetActionColors(UiStyle::SecondaryAction);
    Label(L"No cut line selected", SC_CUT_STATUS);
    Label(L"View direction", SC_DIRECTION_LABEL).SetFont(&m_cardTitle);
    Label(L"Choose one of the two opposing direction markers on the cut line.", SC_DIRECTION_HELP);
    auto &first = static_cast<UiButton &>(Control<CButton>(L"← Direction 1", BS_PUSHBUTTON, SC_DIRECTION_ONE));
    first.SetIconWithText(UiButton::Icon::None);
    auto &second = static_cast<UiButton &>(Control<CButton>(L"Direction 2 →", BS_PUSHBUTTON, SC_DIRECTION_TWO));
    second.SetIconWithText(UiButton::Icon::None);
    static_cast<UiButton &>(Control<CButton>(L"Cancel", BS_PUSHBUTTON, SC_CANCEL))
        .SetActionColors(UiStyle::SecondaryAction);
    static_cast<UiButton &>(Control<CButton>(L"Generate Section", BS_PUSHBUTTON, SC_GENERATE_SECTION))
        .SetRole(UiStyle::ButtonRole::Generation);
    static_cast<UiButton *>(GetDlgItem(SC_GENERATE_SECTION))->SetActionColors(UiStyle::GenerationAction);
    for (auto i = begin; i < m_controls.size(); ++i)
        m_formControls.push_back(m_controls[i].get());
    begin = m_controls.size();
    Label(L"Selected clash", SC_CLASH_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(SC_CLASH_HEADING))->SetNumber(1);
    Label(m_clashId, SC_CLASH_ID).SetFont(&m_cardTitle);
    auto category = std::make_unique<UiStatusBadge>();
    if (!category->Create(m_clashType, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), this, SC_CLASH_TYPE))
        AfxThrowResourceException();
    category->SetFont(&m_font);
    category->SetOutlined(UiStyle::Colors(m_hWnd).amber);
    m_controls.push_back(std::move(category));
    Label(m_networks, SC_NETWORKS);
    Label(L"Required clearance", SC_REQUIRED_LABEL);
    Label(L"150 mm", SC_REQUIRED);
    Label(L"Actual clearance", SC_ACTUAL_LABEL);
    Label(m_actual, SC_ACTUAL);
    Control<CButton>(L"Focus Clash", BS_PUSHBUTTON, SC_FOCUS);
    Label(L"Investigation view", SC_VIEW_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(SC_VIEW_HEADING))->SetNumber(2);
    Label(L"Configure the view before generating.", SC_VIEW_HELP);
    const UINT choices[] = {SC_VIEW_3D, SC_VIEW_PLAN, SC_VIEW_ELEVATION};
    const wchar_t *titles[] = {L"3D View", L"Plan View", L"Elevation View"};
    const wchar_t *descriptions[] = {L"Inspect spatial relationships.", L"Inspect the clash from above.",
                                     L"Inspect the clash from the side."};
    for (int i = 0; i < 3; ++i) {
        auto &choice = static_cast<UiButton &>(Control<CButton>(titles[i], BS_PUSHBUTTON, choices[i]));
        choice.SetChoiceDescription(descriptions[i]);
        choice.SetCompactChoice();
    }
    static_cast<UiButton &>(Control<CButton>(L"+ Generate View", BS_PUSHBUTTON, SC_GENERATE_VIEW))
        .SetRole(UiStyle::ButtonRole::Generation);
    Label(L"Generated views", SC_VIEWS_HEADING, true);
    static_cast<UiHeading *>(GetDlgItem(SC_VIEWS_HEADING))->SetNumber(3);
    Label(L"", SC_VIEWS_COUNT).ModifyStyle(SS_LEFT, SS_RIGHT | SS_CENTERIMAGE);
    for (auto i = begin; i < m_controls.size(); ++i)
        m_clashControls.push_back(m_controls[i].get());
    Label(L"", SC_EMPTY);
    for (UINT id :
         {SC_SUBTITLE, SC_CUT_HELP, SC_DIRECTION_HELP, SC_VIEW_HELP, SC_NETWORKS, SC_COUNT, SC_VIEWS_COUNT, SC_EMPTY})
        UiStyle::TextColor(*GetDlgItem(id), UiStyle::Colors(m_hWnd).muted);
    m_tooltips.Create(this, TTS_ALWAYSTIP);
    m_tooltips.Activate(TRUE);
    m_dynamicStart = m_controls.size();
    m_layoutReady = true;
    RefreshSaved();
    BuildCards();
    RefreshControls(true);
    return 0;
}

void AnalysisSectionsPage::BuildCards() {
    for (const auto &card : m_cards) {
        if (auto *eye = GetDlgItem(card.eye))
            m_tooltips.DelTool(eye);
        if (auto *reverse = GetDlgItem(card.reverse))
            m_tooltips.DelTool(reverse);
    }
    while (m_controls.size() > m_dynamicStart) {
        m_controls.back()->DestroyWindow();
        m_controls.pop_back();
    }
    m_cards.clear();
    const auto count = m_tab == 0 && !m_creating ? m_manual.size() : (m_tab == 1 ? m_views.size() : 0);
    for (std::size_t i = 0; i < count; ++i) {
        const UINT base = SC_CARD_FIRST + static_cast<UINT>(i) * 8;
        Card card{base, base + 1, base + 2, base + 3, base + 4, base + 5, base + 6, base + 7};
        const bool manual = m_tab == 0;
        const bool confirming = manual && m_deleteSection == m_manual[i].id;
        const auto first = m_controls.size();
        Label(manual ? m_manual[i].name : ViewTitle(m_views[i].id), card.title).SetFont(&m_cardTitle);
        const CString state = manual ? CString(m_manual[i].needs_regeneration ? L"Needs regeneration" : L"Generated")
                                     : CString(m_activeView == m_views[i].id ? L"Active" : L"Inactive");
        auto badge = std::make_unique<UiStatusBadge>();
        if (!badge->Create(state, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), this, card.status))
            AfxThrowResourceException();
        badge->SetFont(&m_font);
        if (manual && m_manual[i].needs_regeneration)
            badge->SetOutlined(UiStyle::Colors(m_hWnd).amber);
        m_controls.push_back(std::move(badge));
        if (manual) {
            auto &eye = static_cast<UiButton &>(Control<CButton>(L"", BS_PUSHBUTTON, card.eye));
            eye.SetIcon(m_manual[i].visible ? UiButton::Icon::Eye : UiButton::Icon::EyeOff);
            eye.SetSelected(m_manual[i].visible);
            m_tooltips.AddTool(&eye, m_manual[i].visible ? L"Hide section region" : L"Show section region");
            auto &reverse = Control<CButton>(L"↔", BS_PUSHBUTTON, card.reverse);
            m_tooltips.AddTool(&reverse, L"Reverse section direction (regenerate to apply)");
            Label(confirming ? CString(L"Delete this section DWG?") : m_manual[i].path, card.path)
                .ModifyStyle(0, SS_ENDELLIPSIS);
            UiStyle::TextColor(*GetDlgItem(card.path),
                               confirming ? UiStyle::Colors(m_hWnd).amber : UiStyle::Colors(m_hWnd).muted);
        } else {
            CString description;
            description.Format(L"%s view · Temporary", ViewName(m_views[i].type));
            Label(description, card.path);
            UiStyle::TextColor(*GetDlgItem(card.path), UiStyle::Colors(m_hWnd).muted);
        }
        Control<CButton>(confirming ? L"Keep" : (manual ? L"Open" : L"Show"), BS_PUSHBUTTON, card.open);
        if (manual) {
            auto &regenerate = static_cast<UiButton &>(
                Control<CButton>(confirming ? L"Remove" : L"Regenerate", BS_PUSHBUTTON, card.regenerate));
            if (confirming)
                regenerate.SetRole(UiStyle::ButtonRole::Removal);
        }
        auto &remove = static_cast<UiButton &>(
            Control<CButton>(manual ? L"Delete section" : L"Delete view", BS_PUSHBUTTON, card.remove));
        remove.SetIcon(UiButton::Icon::Delete);
        remove.SetRole(UiStyle::ButtonRole::Removal);
        remove.SetRemovalHoverOnly(true);
        if (manual)
            remove.SetActionColors(UiStyle::DestructiveAction);
        if (confirming)
            remove.ShowWindow(SW_HIDE);
        if (manual) {
            for (auto control = first; control < m_controls.size(); ++control)
                UiStyle::SetVisualStyle(*m_controls[control], m_savedCardStyle);
            for (UINT action : {card.open, card.regenerate}) {
                auto *button = static_cast<UiButton *>(GetDlgItem(action));
                UiStyle::SetVisualStyle(*button, m_savedActionStyle);
                if (!confirming) {
                    const bool open = action == card.open;
                    button->SetActionColors(open ? UiStyle::PrimaryAction : UiStyle::GenerationAction);
                    button->SetIconWithText(open ? UiButton::Icon::FolderOpen : UiButton::Icon::Refresh);
                }
            }
        }
        m_cards.push_back(card);
    }
    m_presentationReady = false;
}

void AnalysisSectionsPage::RefreshControls(bool resetScroll) {
    static_cast<UiButton *>(GetDlgItem(SC_WORKFLOW_MANUAL))->SetSelected(m_tab == 0);
    static_cast<UiButton *>(GetDlgItem(SC_WORKFLOW_CLASH))->SetSelected(m_tab == 1);
    const bool manual = m_tab == 0 && !m_creating, form = m_tab == 0 && m_creating;
    for (auto *control : m_manualControls)
        control->ShowWindow(manual ? SW_SHOW : SW_HIDE);
    for (auto *control : m_formControls)
        control->ShowWindow(form ? SW_SHOW : SW_HIDE);
    for (auto *control : m_clashControls)
        control->ShowWindow(m_tab == 1 ? SW_SHOW : SW_HIDE);
    const bool empty = (manual && m_manual.empty()) || (m_tab == 1 && m_views.empty());
    GetDlgItem(SC_EMPTY)->ShowWindow(empty ? SW_SHOW : SW_HIDE);
    SetDlgItemText(SC_EMPTY, manual ? L"No saved sections. Create a section to get started."
                                    : L"No investigation views generated yet.\nChoose a "
                                      L"view type above, then generate a view.");
    CString count;
    count.Format(L"%02zu", m_manual.size());
    SetDlgItemText(SC_COUNT, count);
    count.Format(L"%02zu", m_views.size());
    SetDlgItemText(SC_VIEWS_COUNT, count);
    CString name;
    GetDlgItemText(SC_NAME, name);
    name.Trim();
    const CString nameError = ManualSectionGeneration::Validate(name);
    SetDlgItemText(SC_GENERATE_SECTION, m_generating ? L"Generating..." : L"Generate Section");
    SetDlgItemText(SC_NAME_ERROR, nameError);
    GetDlgItem(SC_NAME_ERROR)->ShowWindow(form && !nameError.IsEmpty() ? SW_SHOW : SW_HIDE);
    GetDlgItem(SC_GENERATE_SECTION)
        ->EnableWindow(!name.IsEmpty() && nameError.IsEmpty() && m_cutSelected && !m_selectionBusy && !m_generating &&
                       m_direction >= 0);
    GetDlgItem(SC_CUT)->EnableWindow(!m_selectionBusy && !m_generating);
    for (UINT id : {SC_NAME, SC_DIRECTION_ONE, SC_DIRECTION_TWO, SC_CANCEL, SC_BACK, SC_CREATE, SC_WORKFLOW_MANUAL,
                    SC_WORKFLOW_CLASH})
        GetDlgItem(id)->EnableWindow(!m_generating);
    for (const auto &card : m_cards)
        for (UINT id : {card.open, card.regenerate, card.remove, card.eye, card.reverse})
            if (auto *control = GetDlgItem(id))
                control->EnableWindow(!m_generating);
    SetDlgItemText(SC_CUT_STATUS, m_selectionBusy
                                      ? L"Specify two section points in the drawing…"
                                      : (m_cutSelected ? L"Section region selected" : L"No cut line selected"));
    UiStyle::TextColor(*GetDlgItem(SC_CUT_STATUS),
                       m_cutSelected ? UiStyle::Colors(m_hWnd).success : UiStyle::Colors(m_hWnd).muted);
    static_cast<UiButton *>(GetDlgItem(SC_CUT))->SetSelectionComplete(m_cutSelected);
    SetDirection(m_direction);
    SelectViewType(m_viewType);
    GetDlgItem(SC_NOTICE)->ShowWindow(m_noticeSuccess ? SW_SHOW : SW_HIDE);
    SetDlgItemText(SC_NOTICE, m_notice);
    UiStyle::TextColor(*GetDlgItem(SC_NOTICE),
                       m_noticeError ? UiStyle::Colors(m_hWnd).amber : UiStyle::Colors(m_hWnd).success);
    if (resetScroll)
        m_scroll = 0;
    m_presentationReady = false;
    Relayout();
}

void AnalysisSectionsPage::Notify(const CString &message, bool success) {
    m_noticeError = !success;
    m_notice = message;
    m_noticeSuccess = true;
    SetDlgItemText(SC_NOTICE, message);
    UiStyle::TextColor(*GetDlgItem(SC_NOTICE),
                       success ? UiStyle::Colors(m_hWnd).success : UiStyle::Colors(m_hWnd).amber);
    GetDlgItem(SC_NOTICE)->ShowWindow(SW_SHOW);
    m_presentationReady = false;
    Relayout();
}

void AnalysisSectionsPage::SetDirection(int direction) {
    m_direction = direction;
    ManualSectionSelection::SetDirection(m_hWnd, direction);
    static_cast<UiButton *>(GetDlgItem(SC_DIRECTION_ONE))->SetSelected(direction == 0);
    static_cast<UiButton *>(GetDlgItem(SC_DIRECTION_TWO))->SetSelected(direction == 1);
    static_cast<UiButton *>(GetDlgItem(SC_DIRECTION_ONE))
        ->SetActionColors(direction == 0 ? UiStyle::PrimaryAction : UiStyle::SecondaryAction);
    static_cast<UiButton *>(GetDlgItem(SC_DIRECTION_TWO))
        ->SetActionColors(direction == 1 ? UiStyle::PrimaryAction : UiStyle::SecondaryAction);
}

void AnalysisSectionsPage::OnDestroy() {
    ManualSectionGeneration::Detach(m_hWnd);
    ManualSectionSelection::Clear(m_hWnd);
    ScrollPage::OnDestroy();
}

LRESULT AnalysisSectionsPage::OnSectionSelectionChanged(WPARAM, LPARAM) {
    const auto status = ManualSectionSelection::Read(m_hWnd);
    m_selectionBusy = status.busy;
    m_cutSelected = status.selected;
    RefreshControls();
    if (!status.busy && !status.message.IsEmpty())
        Notify(status.message);
    return 0;
}

void AnalysisSectionsPage::SelectViewType(int type) {
    m_viewType = type;
    const UINT choices[] = {SC_VIEW_3D, SC_VIEW_PLAN, SC_VIEW_ELEVATION};
    for (int i = 0; i < 3; ++i) {
        auto *button = static_cast<UiButton *>(GetDlgItem(choices[i]));
        button->SetSelected(i == type);
        button->SetChoiceSummary(i == type ? L"Selected" : L"", L"");
    }
}

void AnalysisSectionsPage::RefreshSaved() {
    m_manual.clear();
    int id = 1;
    for (const auto &record : ManualSectionGeneration::List())
        m_manual.push_back({id++, record.name, record.path, record.visible, record.needs_regeneration});
}

// Visibility and pending edits change existing cards, not the section list.
// Keep their HWNDs, scroll position, and keyboard focus stable.
bool AnalysisSectionsPage::RefreshRegionCards() {
    const auto records = ManualSectionGeneration::List();
    if (records.size() != m_manual.size())
        return false;
    for (std::size_t i = 0; i < records.size(); ++i)
        if (records[i].path != m_manual[i].path || records[i].name != m_manual[i].name)
            return false;
    for (std::size_t i = 0; i < records.size(); ++i) {
        auto &section = m_manual[i];
        const auto &record = records[i];
        const bool visibleChanged = section.visible != record.visible;
        const bool statusChanged = section.needs_regeneration != record.needs_regeneration;
        section.visible = record.visible;
        section.needs_regeneration = record.needs_regeneration;
        if (m_tab != 0 || m_creating || i >= m_cards.size())
            continue;
        const auto &card = m_cards[i];
        if (visibleChanged) {
            auto *eye = static_cast<UiButton *>(GetDlgItem(card.eye));
            eye->SetIcon(section.visible ? UiButton::Icon::Eye : UiButton::Icon::EyeOff);
            eye->SetSelected(section.visible);
            m_tooltips.UpdateTipText(section.visible ? L"Hide section region" : L"Show section region", eye);
        }
        if (statusChanged) {
            const CString text = section.needs_regeneration ? L"Needs regeneration" : L"Generated";
            auto *status = static_cast<UiStatusBadge *>(GetDlgItem(card.status));
            status->SetWindowText(text);
            status->SetOutlined(UiStyle::Colors(m_hWnd).amber, section.needs_regeneration);
            // Fit the longer status within this card's header only. Neither the
            // card geometry nor any unrelated controls need to be laid out again.
            CClientDC dc(this);
            auto *font = dc.SelectObject(&m_font);
            const int width = Px(max(68, Units(dc.GetTextExtent(text).cx) + 18));
            dc.SelectObject(font);
            CRect oldStatus, title;
            status->GetWindowRect(&oldStatus);
            ScreenToClient(&oldStatus);
            auto *heading = GetDlgItem(card.title);
            heading->GetWindowRect(&title);
            ScreenToClient(&title);
            const int left = oldStatus.right - width;
            CRect dirty = oldStatus;
            dirty.UnionRect(dirty, title);
            status->SetWindowPos(nullptr, left, oldStatus.top, width, oldStatus.Height(),
                                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
            heading->SetWindowPos(nullptr, title.left, title.top, max(1, left - Px(12) - title.left), title.Height(),
                                  SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
            RedrawWindow(&dirty, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        }
    }
    return true;
}

LRESULT AnalysisSectionsPage::OnSectionGenerationChanged(WPARAM, LPARAM) {
    const auto status = ManualSectionGeneration::Read(m_hWnd);
    m_generating = status.busy;
    if (IsRegionAction(status.action)) {
        if (!status.busy) {
            if (!RefreshRegionCards()) {
                // A drawing switch or external file change may alter the list.
                RefreshSaved();
                if (m_tab == 0 && !m_creating) {
                    BuildCards();
                    RefreshControls();
                }
            }
            if (status.completed && !status.success && !status.message.IsEmpty())
                Notify(status.message, false);
            else if (status.completed && status.success && m_noticeSuccess) {
                // Reuse an existing notice without introducing a layout shift.
                m_notice = status.message;
                m_noticeError = false;
                SetDlgItemText(SC_NOTICE, m_notice);
                UiStyle::TextColor(*GetDlgItem(SC_NOTICE), UiStyle::Colors(m_hWnd).success);
            }
        }
        return 0;
    }
    if (status.busy && !status.message.IsEmpty())
        Notify(status.message);
    if (status.completed) {
        if (status.success && status.action == ManualSectionGeneration::Action::Generate) {
            m_cutSelected = false;
            m_creating = false;
        }
        if (!status.message.IsEmpty())
            Notify(status.message, status.success);
        m_deleteSection.reset();
    }
    RefreshSaved();
    BuildCards();
    RefreshControls(status.completed && status.success);
    return 0;
}

void AnalysisSectionsPage::GenerateSection() {
    CString name;
    GetDlgItemText(SC_NAME, name);
    name.Trim();
    if (name.IsEmpty() || !m_cutSelected || m_selectionBusy || m_generating || m_direction < 0)
        return;
    m_generating = true;
    if (!ManualSectionGeneration::Generate(m_hWnd, name))
        OnSectionGenerationChanged(0, 0);
    RefreshControls();
}

BOOL AnalysisSectionsPage::PreTranslateMessage(MSG *message) {
    if (m_tooltips.GetSafeHwnd())
        m_tooltips.RelayEvent(message);
    return ScrollPage::PreTranslateMessage(message);
}

BOOL AnalysisSectionsPage::OnCommand(WPARAM wp, LPARAM lp) {
    const UINT id = LOWORD(wp), code = HIWORD(wp);
    if (code == EN_CHANGE && id == SC_NAME && !m_loading) {
        CString name;
        GetDlgItemText(SC_NAME, name);
        name.Trim();
        ManualSectionSelection::SetName(m_hWnd, name);
        RefreshControls();
        return TRUE;
    }
    if (code != BN_CLICKED)
        return ScrollPage::OnCommand(wp, lp);
    if (m_generating)
        return TRUE;
    if (id == SC_WORKFLOW_MANUAL || id == SC_WORKFLOW_CLASH) {
        SelectWorkflow(id == SC_WORKFLOW_MANUAL ? 0 : 1);
        return TRUE;
    }
    if (id == SC_CREATE) {
        ManualSectionSelection::Clear(m_hWnd);
        m_selectionBusy = false;
        m_creating = true;
        m_cutSelected = false;
        m_direction = 1;
        m_loading = true;
        SetDlgItemText(SC_NAME, L"");
        m_loading = false;
        m_noticeSuccess = false;
        m_notice = L"Enter a name, select a cut line, then choose a direction.";
        BuildCards();
        RefreshControls(true);
        GetDlgItem(SC_NAME)->SetFocus();
        return TRUE;
    }
    if (id == SC_BACK || id == SC_CANCEL) {
        ManualSectionSelection::Clear(m_hWnd);
        m_selectionBusy = false;
        m_cutSelected = false;
        m_creating = false;
        Notify(L"Section creation cancelled.");
        m_noticeSuccess = false;
        BuildCards();
        RefreshControls(true);
        GetDlgItem(SC_CREATE)->SetFocus();
        return TRUE;
    }
    if (id == SC_CUT) {
        ManualSectionSelection::Request(m_hWnd, m_direction);
        CString name;
        GetDlgItemText(SC_NAME, name);
        name.Trim();
        ManualSectionSelection::SetName(m_hWnd, name);
        OnSectionSelectionChanged(0, 0);
        return TRUE;
    }
    if (id == SC_DIRECTION_ONE || id == SC_DIRECTION_TWO) {
        SetDirection(id == SC_DIRECTION_ONE ? 0 : 1);
        return TRUE;
    }
    if (id == SC_GENERATE_SECTION) {
        GenerateSection();
        return TRUE;
    }
    if (id == SC_FOCUS) {
        Notify(m_clashId + L" focused (preview only).");
        return TRUE;
    }
    if (id >= SC_VIEW_3D && id <= SC_VIEW_ELEVATION) {
        SelectViewType(id - SC_VIEW_3D);
        return TRUE;
    }
    if (id == SC_GENERATE_VIEW) {
        const int next = m_nextView++;
        m_views.push_back({next, m_viewType});
        m_activeView = next;
        BuildCards();
        Notify(ViewTitle(next) + L" generated (temporary preview).");
        RefreshControls();
        return TRUE;
    }
    for (std::size_t i = 0; i < m_cards.size(); ++i) {
        const auto card = m_cards[i];
        if (id != card.open && id != card.regenerate && id != card.remove && id != card.eye && id != card.reverse)
            continue;
        if (m_tab == 0) {
            const auto section = m_manual[i];
            std::optional<ManualSectionGeneration::Action> operation;
            if (id == card.eye)
                operation = ManualSectionGeneration::Action::ToggleRegion;
            else if (id == card.reverse)
                operation = ManualSectionGeneration::Action::ReverseRegion;
            else if (m_deleteSection == section.id) {
                m_deleteSection.reset();
                if (id == card.regenerate)
                    operation = ManualSectionGeneration::Action::Remove;
                else
                    Notify(L"Section removal cancelled.");
            } else if (id == card.remove)
                m_deleteSection = section.id;
            else
                operation = id == card.open ? ManualSectionGeneration::Action::Open
                                            : ManualSectionGeneration::Action::Regenerate;
            if (operation && IsRegionAction(*operation)) {
                // The native queue still serializes these requests. A region
                // update does not require disabling/rebuilding the entire form.
                m_generating = true;
                if (!ManualSectionGeneration::Request(m_hWnd, section.path, *operation))
                    OnSectionGenerationChanged(0, 0);
                return TRUE;
            }
            if (operation) {
                m_generating = true;
                if (!ManualSectionGeneration::Request(m_hWnd, section.path, *operation))
                    OnSectionGenerationChanged(0, 0);
            }
        } else {
            const auto view = m_views[i];
            if (id == card.remove) {
                m_views.erase(m_views.begin() + i);
                if (m_activeView == view.id)
                    m_activeView.reset();
                Notify(ViewTitle(view.id) + L" deleted from the temporary preview.");
            } else {
                m_activeView = view.id;
                Notify(ViewTitle(view.id) + L" is now active (preview only).");
            }
        }
        BuildCards();
        RefreshControls();
        GetDlgItem(m_tab == 0 ? SC_CREATE : SC_GENERATE_VIEW)->SetFocus();
        return TRUE;
    }
    return ScrollPage::OnCommand(wp, lp);
}

void AnalysisSectionsPage::SelectWorkflow(int tab) {
    m_tab = tab;
    m_deleteSection.reset();
    m_noticeSuccess = false;
    m_notice = m_tab == 0 ? L"Create and manage manual section drawings."
                          : L"Investigation views are temporary and stay "
                            L"separate from manual sections.";
    BuildCards();
    RefreshControls(true);
}

void AnalysisSectionsPage::LoadPreviewRegion(const DuctUi::Demo::Clash &clash) {
    const bool changed = m_clashId != clash.id;
    m_clashId = clash.id;
    m_clashType = clash.type;
    m_networks = CString(clash.first.system) + L"  ·  " + clash.second.system;
    m_actual.Format(L"%.0f mm", clash.clearance);
    if (changed) {
        m_views.clear();
        m_activeView.reset();
        m_nextView = 1;
    }
    m_tab = 1;
    SetDlgItemText(SC_CLASH_ID, m_clashId);
    SetDlgItemText(SC_CLASH_TYPE, m_clashType);
    SetDlgItemText(SC_NETWORKS, m_networks);
    SetDlgItemText(SC_ACTUAL, m_actual);
    BuildCards();
    Notify(m_clashId + L" selected for investigation (preview only).");
    RefreshControls(true);
}

BOOL AnalysisSectionsPage::OnEraseBkgnd(CDC *dc) {
    ScrollPage::OnEraseBkgnd(dc);
    // These surfaces belong to the parent background. No opaque sibling windows
    // can repaint over the card labels, status badges or action buttons.
    for (const auto &frame : m_savedCardFrames) {
        CRect rect(Px(frame.left), Px(LayoutY(frame.top)) - m_scroll, Px(frame.right),
                   Px(LayoutY(frame.bottom)) - m_scroll);
        UiStyle::Rounded(*dc, rect, m_savedCardStyle.card,
                         UiStyle::Blend(m_savedCardStyle.card, m_savedCardStyle.border, 45), Px(12));
    }
    return TRUE;
}

void AnalysisSectionsPage::LayoutContent() {
    const int full = PageWidth() - 56, half = (full - 12) / 2;
    // Use the same 12px separation as the existing network cards. Notifications
    // live inside the workflow container, rather than reserving an empty gap.
    const int noticeHeight = m_noticeSuccess ? 56 : 0;
    const int bodyOffset = 84 + noticeHeight;
    const auto place = [&](UINT id, int x, int y, int width, int height) {
        Place(id, x, y + bodyOffset, width, height);
    };
    m_sections.clear();
    m_savedCardFrames.clear();
    m_sections.emplace_back(12, 120, PageWidth() - 12, 308 + noticeHeight);
    const auto section = [&](int start, int end) {
        m_sections.emplace_back(12, start + bodyOffset, PageWidth() - 12, end + bodyOffset);
    };
    const int cardTop = m_tab == 0 ? 288 : 1032;
    int end = cardTop + static_cast<int>(m_cards.size()) * 160;
    if (m_cards.empty())
        end += 72;
    if (m_tab == 0 && m_creating) {
        section(284, 434);
        section(446, 842);
    } else if (m_tab == 0)
        section(236, end + 68);
    else {
        section(236, 528);
        section(540, 972);
        for (std::size_t i = 0; i < m_cards.size(); ++i)
            section(cardTop + static_cast<int>(i) * 160, cardTop + static_cast<int>(i) * 160 + 148);
    }
    Place(SC_TITLE, 28, 20, full, 44);
    Place(SC_SUBTITLE, 28, 76, full, 32);
    Place(SC_WORKFLOW_LABEL, 28, 132, full, 24);
    Place(SC_WORKFLOW_MANUAL, 28, 168, half, 124);
    Place(SC_WORKFLOW_CLASH, 28 + half + 12, 168, full - half - 12, 124);
    Place(SC_NOTICE, 28, 308, full, 44);
    if (m_tab == 0 && m_creating) {
        place(SC_BACK, 28, 236, full, 34);
        place(SC_INFORMATION, 28, 296, full, 28);
        place(SC_NAME_LABEL, 28, 342, full, 24);
        place(SC_NAME, 28, 374, full, 36);
        place(SC_NAME_ERROR, 28, 414, full, 20);
        place(SC_DEFINITION, 28, 458, full, 28);
        place(SC_CUT_LABEL, 28, 502, full, 24);
        place(SC_CUT_HELP, 28, 534, full, 44);
        place(SC_CUT, 28, 590, full, 36);
        place(SC_CUT_STATUS, 28, 638, full, 24);
        place(SC_DIRECTION_LABEL, 28, 686, full, 24);
        place(SC_DIRECTION_HELP, 28, 718, full, 44);
        place(SC_DIRECTION_ONE, 28, 774, half, 44);
        place(SC_DIRECTION_TWO, 28 + half + 12, 774, full - half - 12, 44);
        place(SC_CANCEL, 28, 866, half, 40);
        place(SC_GENERATE_SECTION, 28 + half + 12, 866, full - half - 12, 40);
        m_contentHeight = 938 + bodyOffset;
        return;
    }
    if (m_tab == 0) {
        place(SC_SAVED, 28, 248, full - 52, 28);
        place(SC_COUNT, 28 + full - 52, 248, 52, 28);
    } else {
        CClientDC dc(this);
        auto *old = dc.SelectObject(&m_font);
        const int badgeWidth = min(full / 2, max(68, Units(dc.GetTextExtent(m_clashType).cx) + 18));
        dc.SelectObject(old);
        place(SC_CLASH_HEADING, 28, 248, full, 28);
        place(SC_CLASH_ID, 28, 296, full - badgeWidth - 12, 28);
        place(SC_CLASH_TYPE, 28 + full - badgeWidth, 294, badgeWidth, 32);
        place(SC_NETWORKS, 28, 340, full, 40);
        place(SC_REQUIRED_LABEL, 28, 390, full - 90, 24);
        place(SC_REQUIRED, 28 + full - 90, 390, 90, 24);
        place(SC_ACTUAL_LABEL, 28, 422, full - 90, 24);
        place(SC_ACTUAL, 28 + full - 90, 422, 90, 24);
        place(SC_FOCUS, 28 + full - 148, 474, 148, 36);
        place(SC_VIEW_HEADING, 28, 552, full, 28);
        place(SC_VIEW_HELP, 28, 594, full, 28);
        place(SC_VIEW_3D, 28, 636, full, 80);
        place(SC_VIEW_PLAN, 28, 728, full, 80);
        place(SC_VIEW_ELEVATION, 28, 820, full, 80);
        place(SC_GENERATE_VIEW, 28, 924, full, 36);
        place(SC_VIEWS_HEADING, 28, 988, full - 52, 28);
        place(SC_VIEWS_COUNT, 28 + full - 52, 988, 52, 28);
    }
    for (std::size_t i = 0; i < m_cards.size(); ++i) {
        const auto &card = m_cards[i];
        const int y = cardTop + static_cast<int>(i) * 160;
        const int left = m_tab == 0 ? 40 : 28, cardFull = m_tab == 0 ? full - 24 : full;
        if (m_tab == 0)
            m_savedCardFrames.emplace_back(28, y + bodyOffset, 28 + full, y + bodyOffset + 148);
        CString status;
        GetDlgItemText(card.status, status);
        CClientDC badgeDc(this);
        auto *oldFont = badgeDc.SelectObject(&m_font);
        const int badgeWidth = max(68, Units(badgeDc.GetTextExtent(status).cx) + 18);
        badgeDc.SelectObject(oldFont);
        place(card.title, left, y + 14, cardFull - badgeWidth - 12, 28);
        place(card.status, left + cardFull - badgeWidth, y + 12, badgeWidth, 32);
        place(card.path, left, y + 52, m_tab == 0 ? cardFull - 88 : cardFull, 38);
        if (m_tab == 0) {
            place(card.eye, left + cardFull - 80, y + 54, 36, 30);
            place(card.reverse, left + cardFull - 36, y + 54, 36, 30);
            place(card.open, left + cardFull - 258, y + 102, 84, 34);
            place(card.regenerate, left + cardFull - 166, y + 102, 122, 34);
            place(card.remove, left + cardFull - 36, y + 102, 36, 34);
        } else {
            place(card.open, left + cardFull - 128, y + 102, 84, 34);
            place(card.remove, left + cardFull - 36, y + 102, 36, 34);
        }
    }
    if (m_cards.empty())
        place(SC_EMPTY, 28, cardTop, full, 56);
    if (m_tab == 0) {
        place(SC_CREATE, 28, end + 12, full, 40);
        end += 68;
    }
    m_contentHeight = end + 32 + bodyOffset;
}
