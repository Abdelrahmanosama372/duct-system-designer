#include "autocad/ui/panels/NetworkMultiLevelUi.h"
#include "autocad/ui/model/NetworkActions.h"
#include <set>

namespace {
class SummaryFrame final : public CStatic {
    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto *dc = CDC::FromHandle(item->hDC);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);
        dc->FillSolidRect(rect, colors.background);
        UiStyle::Rounded(*dc, rect, colors.card, UiStyle::Blend(colors.card, colors.border, 45),
                         UiStyle::Px(m_hWnd, 12));
    }
};

class TableHeader final : public CStatic {
    int m_levelOffset = 100;

    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto *dc = CDC::FromHandle(item->hDC);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);
        const auto fill = UiStyle::Blend(colors.section, colors.bright, 4);
        dc->FillSolidRect(rect, colors.section);
        UiStyle::Rounded(*dc, rect, fill, fill, UiStyle::Px(m_hWnd, 6));
        auto *old = dc->SelectObject(GetFont());
        dc->SetBkMode(TRANSPARENT);
        dc->SetTextColor(colors.text);
        CRect id = rect;
        id.left += UiStyle::Px(m_hWnd, 12);
        id.right = rect.left + UiStyle::Px(m_hWnd, m_levelOffset);
        dc->DrawText(L"Connection ID", id, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        CRect level = rect;
        level.left = id.right;
        dc->DrawText(L"Level", level, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        dc->SelectObject(old);
    }

public:
    void SetLevelOffset(int value) {
        m_levelOffset = value;
    }
};

class TotalsBadge final : public CStatic {
    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto *dc = CDC::FromHandle(item->hDC);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);
        dc->FillSolidRect(rect, colors.section);
        UiStyle::Rounded(*dc, rect, colors.panel, colors.border, UiStyle::Px(m_hWnd, 6));
        CString text;
        GetWindowText(text);
        auto *old = dc->SelectObject(GetFont());
        dc->SetBkMode(TRANSPARENT);
        dc->SetTextColor(colors.text);
        dc->DrawText(text, rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc->SelectObject(old);
    }
};

class TitleAccent final : public CStatic {
    void DrawItem(LPDRAWITEMSTRUCT item) override {
        auto *dc = CDC::FromHandle(item->hDC);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect(item->rcItem);
        dc->FillSolidRect(rect, colors.section);
        UiStyle::Rounded(*dc, rect, colors.accent, colors.accent, UiStyle::Px(m_hWnd, 2));
    }
};

} // namespace

CWnd &NetworkMultiLevelUi::Label(std::vector<std::unique_ptr<CWnd>> &controls, LPCTSTR text, UINT id, bool heading) {
    auto label = std::make_unique<CStatic>();
    if (!label->Create(text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(0, 0, 1, 1), m_parent, id))
        AfxThrowResourceException();
    label->SetFont(heading ? m_heading : m_body);
    UiStyle::TextColor(*label,
                       heading ? UiStyle::Colors(m_parent->m_hWnd).bright : UiStyle::Colors(m_parent->m_hWnd).muted);
    auto &result = *label;
    controls.push_back(std::move(label));
    return result;
}

UiButton &NetworkMultiLevelUi::Button(std::vector<std::unique_ptr<CWnd>> &controls, LPCTSTR text, UINT id) {
    auto button = std::make_unique<UiButton>();
    if (!button->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(0, 0, 1, 1), m_parent, id))
        AfxThrowResourceException();
    button->SetFont(m_button);
    auto &result = *button;
    controls.push_back(std::move(button));
    return result;
}

void NetworkMultiLevelUi::CreateSummary(Summary &card, LPCTSTR title, LPCTSTR description, UINT selector) {
    auto &button = Button(m_mainControls, title, selector);
    button.SetChoiceDescription(description);
    button.SetIcon(selector == ML_RISERS_SELECT ? UiButton::Icon::Risers : UiButton::Icon::MultiLevel);
    card.selector = &button;
}

void NetworkMultiLevelUi::Create(CWnd &parent, CFont &body, CFont &heading, CFont &title, CFont &button) {
    // Keep the page's established section surface. Only nested cards receive
    // a slight tonal lift, shared by their frame, labels, headers, and buttons.
    m_cardStyle = UiStyle::Colors(parent.m_hWnd);
    m_cardStyle.background = m_cardStyle.section;
    m_cardStyle.section = m_cardStyle.elevated == CLR_INVALID
                              ? UiStyle::Blend(m_cardStyle.section, m_cardStyle.bright, 3)
                              : m_cardStyle.elevated;
    m_cardStyle.card = m_cardStyle.section;
    m_parent = &parent;
    m_terminalTools.Create(&parent, TTS_ALWAYSTIP);
    m_body = &body;
    m_heading = &heading;
    m_titleFont = &title;
    m_button = &button;
    m_scopeLabel = &Label(m_mainControls, L"Network scope", ML_SCOPE_LABEL);
    auto &single = Button(m_mainControls, L"Single-Level", ML_SINGLE);
    single.SetIcon(UiButton::Icon::SingleLevel);
    single.SetChoiceDescription(L"Network on one floor.");
    single.SetSelected(true);
    m_single = &single;
    auto &multi = Button(m_mainControls, L"Multi-Level", ML_MULTI);
    multi.SetIcon(UiButton::Icon::MultiLevel);
    multi.SetChoiceDescription(L"Network across multiple floors.");
    m_multiple = &multi;
    auto headingLabel = std::make_unique<UiHeading>();
    if (!headingLabel->Create(L"Multi-level configuration", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                              CRect(0, 0, 1, 1), m_parent, ML_HEADING))
        AfxThrowResourceException();
    headingLabel->SetFont(m_heading);
    headingLabel->SetNumber(3);
    m_headingLabel = headingLabel.get();
    m_mainControls.push_back(std::move(headingLabel));
    CreateSummary(m_risers, L"Risers", L"Define risers and their floor connections.", ML_RISERS_SELECT);
    CreateSummary(m_levels, L"Level Configuration", L"Assign air terminal and damper blocks to each level.",
                  ML_LEVELS_SELECT);
    UpdateSummaries();
    UpdateVisibility();
}

bool NetworkMultiLevelUi::RiserConfigured(size_t index) const {
    const auto &connections = m_data.risers[index].connections;
    return connections.size() >= 2 && std::all_of(connections.begin(), connections.end(), [](const auto &connection) {
               return !connection.id.empty() && !connection.level.empty();
           });
}

CString NetworkMultiLevelUi::RiserStatus(size_t index) const {
    return m_data.risers[index].connections.empty() ? L"Not Configured"
           : RiserConfigured(index)                 ? L"Configured"
                                                    : L"Incomplete";
}

CString NetworkMultiLevelUi::RisersStatus() const {
    if (m_data.risers.empty())
        return L"Not Configured";
    for (size_t i = 0; i < m_data.risers.size(); ++i)
        if (!RiserConfigured(i))
            return L"Incomplete";
    return L"Configured";
}

void NetworkMultiLevelUi::UpdateSummaries() {
    size_t connections = 0;
    for (const auto &riser : m_data.risers)
        connections += riser.connections.size();
    CString summary;
    summary.Format(L"%zu risers · %zu connections", m_data.risers.size(), connections);
    m_risers.selector->SetChoiceSummary(RisersStatus(), summary);
    const auto configured = std::count_if(m_data.levels.begin(), m_data.levels.end(),
                                          [](const auto &l) { return l.terminal_selected || l.damper_selected; });
    summary.Format(L"%zu levels · %zu configured", m_data.levels.size(), static_cast<size_t>(configured));
    m_levels.selector->SetChoiceSummary(configured ? L"Configured" : L"Not configured", summary);
}

void NetworkMultiLevelUi::ShowMain(bool show) {
    for (auto &control : m_mainControls)
        control->ShowWindow(show ? SW_SHOW : SW_HIDE);
    if (show)
        UpdateVisibility();
}

void NetworkMultiLevelUi::UpdateVisibility() {
    for (auto &control : m_mainControls)
        control->ShowWindow(SW_SHOW);
    if (!m_multi) {
        m_headingLabel->ShowWindow(SW_HIDE);
        for (auto *card : {&m_risers, &m_levels})
            card->selector->ShowWindow(SW_HIDE);
    }
    for (const auto &card : m_details)
        if (card.terminalSequence)
            card.terminalSequence->EnableWindow(NetworkActions::CanStartTerminalProperties());
    m_risers.selector->SetSelected(m_multi && m_view == View::Risers);
    m_levels.selector->SetSelected(m_multi && m_view == View::Levels);
    static_cast<UiButton *>(m_single)->SetSelected(!m_multi);
    static_cast<UiButton *>(m_multiple)->SetSelected(m_multi);
}

void NetworkMultiLevelUi::ClearDetails() {
    for (const auto &card : m_details)
        if (card.terminalSequence && m_terminalTools.GetSafeHwnd())
            m_terminalTools.DelTool(card.terminalSequence);
    for (auto &control : m_detailControls)
        if (control->GetSafeHwnd())
            control->DestroyWindow();
    m_detailControls.clear();
    m_details.clear();
    m_actions.clear();
}

void NetworkMultiLevelUi::CloseView() {
    ClearDetails();
    m_view = View::Main;
    UpdateSummaries();
    UpdateVisibility();
}

void NetworkMultiLevelUi::Reset() {
    m_multi = false;
    m_data = {};
    CloseView();
}

UINT NetworkMultiLevelUi::Bind(Action action) {
    const UINT id = m_nextId++;
    m_actions.emplace(id, action);
    return id;
}

void NetworkMultiLevelUi::BuildDetails() {
    ClearDetails();
    m_nextId = ML_DYNAMIC_FIRST;
    m_detailTitle = &Label(m_detailControls, m_view == View::Risers ? L"Risers configuration" : L"Level configuration",
                           ML_DETAIL_TITLE, true);
    m_detailTitle->SetFont(m_titleFont);
    m_detailSubtitle =
        &Label(m_detailControls,
               m_view == View::Risers ? L"Connect each riser to indicators on different building levels."
                                      : L"Select the original air terminal and damper block types on each level.",
               ML_DETAIL_SUBTITLE);
    m_notice = &Label(m_detailControls, L"", ML_DETAIL_NOTICE);
    if (m_view == View::Risers) {
        m_addRiser = &Button(m_detailControls, L"+ Add Riser", ML_ADD_RISER);
        m_addRiser->EnableWindow(TRUE);
        static_cast<UiButton *>(m_addRiser)->SetPrimary(true);
        auto totals = std::make_unique<TotalsBadge>();
        size_t totalConnections = 0;
        for (const auto &riser : m_data.risers)
            totalConnections += riser.connections.size();
        CString totalText;
        totalText.Format(L"%zu risers · %zu connections", m_data.risers.size(), totalConnections);
        if (!totals->Create(totalText, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), m_parent,
                            ML_RISERS_TOTALS))
            AfxThrowResourceException();
        totals->SetFont(m_body);
        m_totals = totals.get();
        m_detailControls.push_back(std::move(totals));
        auto accent = std::make_unique<TitleAccent>();
        if (!accent->Create(L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), m_parent, 0))
            AfxThrowResourceException();
        m_titleAccent = accent.get();
        m_detailControls.push_back(std::move(accent));
        m_empty = &Label(m_detailControls, L"No risers configured. Add a riser, then add its connections.", ML_EMPTY);
        m_empty->ShowWindow(m_data.risers.empty() ? SW_SHOW : SW_HIDE);
        for (size_t i = 0; i < m_data.risers.size(); ++i) {
            const auto &riser = m_data.risers[i];
            Detail card;
            const auto firstControl = m_detailControls.size();
            auto frame = std::make_unique<SummaryFrame>();
            if (!frame->Create(L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_OWNERDRAW, CRect(0, 0, 1, 1), m_parent,
                               0))
                AfxThrowResourceException();
            card.frame = frame.get();
            m_detailControls.push_back(std::move(frame));
            card.title =
                &Button(m_detailControls,
                        (riser.expanded ? CString(L"\x25BC  Riser ") : CString(L"\x25B6  Riser ")) + riser.name.c_str(),
                        Bind({Action::ToggleRiser, i}));
            static_cast<UiButton *>(card.title)->SetDisclosure();
            card.title->ModifyStyle(0, BS_LEFT);
            static_cast<UiButton *>(card.title)->SetIcon(UiButton::Icon::Risers);
            static_cast<UiButton *>(card.title)->SetDisclosureStatus(RiserStatus(i));
            std::set<std::wstring> levels;
            for (const auto &connection : riser.connections)
                levels.insert(connection.level);
            CString count;
            count.Format(L"%zu connections across %zu levels", riser.connections.size(), levels.size());
            if (riser.expanded)
                card.summary = &Label(m_detailControls, count);
            card.remove = &Button(m_detailControls, L"Remove", Bind({Action::RemoveRiser, i}));
            static_cast<UiButton *>(card.remove)->SetRole(UiStyle::ButtonRole::Removal);
            static_cast<UiButton *>(card.remove)->SetIcon(UiButton::Icon::Delete);
            static_cast<UiButton *>(card.remove)->SetFlat(true);
            if (riser.expanded) {
                auto header = std::make_unique<TableHeader>();
                if (!header->Create(L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, CRect(0, 0, 1, 1), m_parent, 0))
                    AfxThrowResourceException();
                header->SetFont(m_body);
                card.tableHeader = header.get();
                m_detailControls.push_back(std::move(header));
                auto rule = std::make_unique<UiSeparator>();
                if (!rule->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT, CRect(0, 0, 1, 1), m_parent, 0))
                    AfxThrowResourceException();
                rule->SetSubtle();
                card.headerRule = rule.get();
                m_detailControls.push_back(std::move(rule));
                for (size_t j = 0; j < riser.connections.size(); ++j) {
                    const auto &connection = riser.connections[j];
                    ConnectionControls row;
                    row.id = &Label(m_detailControls, connection.id.c_str(), 0, true);
                    row.level = &Label(m_detailControls, connection.level.c_str());
                    for (auto *text : {row.id, row.level})
                        text->ModifyStyle(0, SS_CENTERIMAGE | SS_ENDELLIPSIS);
                    auto separator = std::make_unique<UiSeparator>();
                    if (!separator->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT, CRect(0, 0, 1, 1), m_parent, 0))
                        AfxThrowResourceException();
                    separator->SetSubtle();
                    row.separator = separator.get();
                    m_detailControls.push_back(std::move(separator));
                    row.edit = &Button(m_detailControls, L"Edit connection", Bind({Action::EditConnection, i, j}));
                    static_cast<UiButton *>(row.edit)->SetIcon(UiButton::Icon::Edit);
                    static_cast<UiButton *>(row.edit)->SetFlat(true);
                    row.remove = &Button(m_detailControls, L"Remove", Bind({Action::RemoveConnection, i, j}));
                    static_cast<UiButton *>(row.remove)->SetRole(UiStyle::ButtonRole::Removal);
                    static_cast<UiButton *>(row.remove)->SetIcon(UiButton::Icon::Delete);
                    static_cast<UiButton *>(row.remove)->SetFlat(true);
                    card.connections.push_back(row);
                }
                card.add = &Button(m_detailControls, L"+ Add Connection", Bind({Action::AddConnection, i}));
                card.add->EnableWindow(riser.connections.size() < m_data.available_level_count);
            }
            for (size_t control = firstControl; control < m_detailControls.size(); ++control)
                UiStyle::SetVisualStyle(*m_detailControls[control], m_cardStyle);
            m_details.push_back(std::move(card));
        }
    } else {
        for (size_t i = 0; i < m_data.levels.size(); ++i) {
            const auto &level = m_data.levels[i];
            Detail card;
            const auto firstControl = m_detailControls.size();
            auto frame = std::make_unique<SummaryFrame>();
            if (!frame->Create(L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_OWNERDRAW, CRect(0, 0, 1, 1), m_parent,
                               0))
                AfxThrowResourceException();
            card.frame = frame.get();
            m_detailControls.push_back(std::move(frame));
            card.title = &Button(m_detailControls,
                                 (level.expanded ? CString(L"\x25BC  ") : CString(L"\x25B6  ")) + level.name.c_str(),
                                 Bind({Action::ToggleLevel, i}));
            static_cast<UiButton *>(card.title)->SetDisclosure();
            card.title->ModifyStyle(0, BS_LEFT);
            static_cast<UiButton *>(card.title)->SetDisclosureStatus(L"Configured");
            CString summary;
            summary.Format(L"%d air terminals / %d dampers", level.terminals, level.dampers);
            card.summary = &Label(m_detailControls, summary);
            if (level.expanded) {
                card.terminalLabel = &Label(m_detailControls, L"Air terminal blocks");
                auto &sequence = Button(m_detailControls, L"Apply air terminal properties in sequence",
                                        Bind({Action::SequentialTerminalProperties, i}));
                sequence.SetIcon(UiButton::Icon::Edit);
                sequence.EnableWindow(NetworkActions::CanStartTerminalProperties());
                m_terminalTools.AddTool(&sequence, L"Apply properties to each air terminal in the current network");
                card.terminalSequence = &sequence;
                summary.Format(L"%d selected", level.terminals);
                card.terminalCount = &Label(m_detailControls, summary);
                card.terminals = &Button(m_detailControls, L"Pick air terminal type", Bind({Action::PickTerminal, i}));
                static_cast<UiButton *>(card.terminals)->SetSelectionComplete(level.terminal_selected);
                card.damperLabel = &Label(m_detailControls, L"Damper blocks");
                summary.Format(L"%d selected", level.dampers);
                card.damperCount = &Label(m_detailControls, summary);
                card.dampers = &Button(m_detailControls, L"Pick damper type", Bind({Action::PickDamper, i}));
                static_cast<UiButton *>(card.dampers)->SetSelectionComplete(level.damper_selected);
            }
            for (size_t control = firstControl; control < m_detailControls.size(); ++control)
                UiStyle::SetVisualStyle(*m_detailControls[control], m_cardStyle);
            m_details.push_back(std::move(card));
        }
    }
    for (auto &card : m_details)
        card.frame->SetWindowPos(&CWnd::wndBottom, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateVisibility();
}

NetworkMultiLevelUi::Change NetworkMultiLevelUi::Handle(UINT id, UINT code) {
    if (code == BN_CLICKED && (id == ML_SINGLE || id == ML_MULTI)) {
        if (m_multi == (id == ML_MULTI))
            return Change::None;
        NetworkActions::MultiLevelRequest request{NetworkActions::MultiLevelRequest::Kind::SetScope};
        request.multi = id == ML_MULTI;
        NetworkActions::RequestMultiLevel(request, m_parent->GetSafeHwnd());
        return Change::None;
    }
    if (code == BN_CLICKED && m_multi && (id == ML_RISERS_SELECT || id == ML_LEVELS_SELECT)) {
        const auto next = id == ML_RISERS_SELECT ? View::Risers : View::Levels;
        if (m_view == next)
            return Change::None;
        m_view = next;
        BuildDetails();
        return Change::Navigation;
    }
    if (code == BN_CLICKED && id == ML_ADD_RISER && m_view == View::Risers) {
        NetworkActions::RequestMultiLevel({NetworkActions::MultiLevelRequest::Kind::AddRiser}, m_parent->GetSafeHwnd());
        return Change::None;
    }
    const auto found = m_actions.find(id);
    if (found == m_actions.end())
        return Change::None;
    const auto action = found->second;
    if (code != BN_CLICKED)
        return Change::None;
    switch (action.kind) {
    case Action::SequentialTerminalProperties:
        NetworkActions::StartTerminalProperties(m_parent->GetSafeHwnd());
        return Change::None;
    case Action::ToggleRiser:
        m_data.risers[action.item].expanded = !m_data.risers[action.item].expanded;
        break;
    case Action::ToggleLevel:
        m_data.levels[action.item].expanded = !m_data.levels[action.item].expanded;
        break;
    case Action::RemoveRiser:
    case Action::AddConnection:
    case Action::RemoveConnection:
    case Action::EditConnection:
    case Action::PickTerminal:
    case Action::PickDamper:
        Request(action);
        return Change::None;
    default:
        return Change::None;
    }
    BuildDetails();
    UpdateSummaries();
    return Change::Layout;
}

void NetworkMultiLevelUi::LayoutScope(const Place &place, int width, int y) {
    const int full = width - 56, half = (full - 12) / 2;
    place(*m_scopeLabel, 28, y, full, 22);
    place(*m_single, 28, y + 32, half, ScopeCardHeight);
    place(*m_multiple, 28 + half + 12, y + 32, full - half - 12, ScopeCardHeight);
}

void NetworkMultiLevelUi::LayoutSummary(const Place &place, int width, int y) {
    const int full = width - 56, half = (full - 12) / 2;
    place(*m_headingLabel, 28, y, full, 28);
    place(*m_risers.selector, 28, y + 44, half, 196);
    place(*m_levels.selector, 28 + half + 12, y + 44, full - half - 12, 196);
}

std::vector<std::pair<int, int>> NetworkMultiLevelUi::DetailSections() const {
    std::vector<std::pair<int, int>> ranges;
    int y = m_view == View::Levels ? 134 : 178;
    if (m_view == View::Risers) {
        for (const auto &riser : m_data.risers) {
            const int height = riser.expanded ? 214 + static_cast<int>(riser.connections.size()) * 44 : 64;
            ranges.emplace_back(y, y + height);
            y += height + 12;
        }
    } else if (m_view == View::Levels) {
        for (const auto &level : m_data.levels) {
            const int height = level.expanded ? 286 : 112;
            ranges.emplace_back(y, y + height);
            y += height + 12;
        }
    }
    return ranges;
}

int NetworkMultiLevelUi::DetailHeight() const {
    const auto ranges = DetailSections();
    return ranges.empty() ? 400 : ranges.back().second + 92;
}

void NetworkMultiLevelUi::LayoutDetails(const Place &place, int width) {
    // The outer section begins at x=12: 16px outside each nested card, 12px inside it.
    const int left = 40, full = width - 80, headerFull = width - 56;
    const bool risers = m_view == View::Risers;
    place(*m_detailTitle, risers ? 40 : 28, 20, risers ? headerFull - 12 : headerFull, 38);
    place(*m_detailSubtitle, 28, 70, headerFull, 44);
    if (risers) {
        place(*m_titleAccent, 28, 25, 3, 28);
        const int addWidth = min(140, (headerFull - 12) / 2);
        place(*m_addRiser, 28, 124, addWidth, 36);
        place(*m_totals, 28 + addWidth + 12, 124, headerFull - addWidth - 12, 36);
        place(*m_empty, 28, 178, headerFull, 68);
    }
    const auto ranges = DetailSections();
    for (size_t i = 0; i < m_details.size(); ++i) {
        auto &card = m_details[i];
        const int y = ranges[i].first;
        place(*card.frame, 28, y, width - 56, ranges[i].second - y);
        if (risers) {
            place(*card.title, left, y + 12, full - 40, 40);
            place(*card.remove, left + full - 32, y + 16, 32, 32);
            if (!m_data.risers[i].expanded)
                continue;
            place(*card.headerRule, left, y + 64, full, 1);
            place(*card.summary, left + 12, y + 76, full - 24, 26);
            const int idWidth = max(100, full / 3);
            static_cast<TableHeader *>(card.tableHeader)->SetLevelOffset(idWidth);
            place(*card.tableHeader, left, y + 116, full, 32);
            int row = y + 149;
            for (auto &connection : card.connections) {
                place(*connection.id, left + 12, row, idWidth - 12, 43);
                place(*connection.level, left + idWidth, row, full - idWidth - 96, 43);
                place(*connection.edit, left + full - 84, row + 6, 32, 32);
                place(*connection.remove, left + full - 44, row + 6, 32, 32);
                place(*connection.separator, left + 12, row + 43, full - 24, 1);
                row += 44;
            }
            place(*card.add, left, row + 12, full, 36);
        } else {
            place(*card.title, left, y + 12, full, 32);
            place(*card.summary, left, y + 70, full, 24);
            if (!m_data.levels[i].expanded)
                continue;
            place(*card.terminalLabel, left, y + 122, full - 146, 24);
            place(*card.terminalCount, left + full - 140, y + 122, 100, 24);
            place(*card.terminalSequence, left + full - 28, y + 120, 28, 28);
            place(*card.terminals, left, y + 154, full, 34);
            place(*card.damperLabel, left, y + 202, full - 110, 24);
            place(*card.damperCount, left + full - 100, y + 202, 100, 24);
            place(*card.dampers, left, y + 234, full, 34);
        }
    }
    place(*m_notice, 28, DetailHeight() - 68, headerFull, 56);
}
