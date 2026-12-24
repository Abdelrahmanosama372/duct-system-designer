#pragma once
#include "application/friction_velocity_service.hpp"
#include "application/network_input_resolver.hpp"
#include "autocad/ui/controls/NetworkAnalysisResults.h"
#include "autocad/ui/controls/UiStatusBadge.h"
#include "autocad/ui/layout/TabbedContent.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/panels/NetworkMultiLevelUi.h"
#include <array>
#include <climits>
#include <cmath>
#include <cwchar>
#include <map>
#include <stdexcept>

enum NetworkControl : UINT {
    NC_TITLE = 2100,
    NC_CONFIG,
    NC_NAME_LABEL,
    NC_NAME,
    NC_SYSTEM_LABEL,
    NC_SYSTEM,
    NC_DEFINITION,
    NC_ROOT_LABEL,
    NC_ROOT,
    NC_TERMINAL_LABEL,
    NC_TERMINAL,
    NC_DAMPER_LABEL,
    NC_DAMPER,
    NC_SIZING,
    NC_MIN_LABEL,
    NC_MIN,
    NC_MAX_LABEL,
    NC_MAX,
    NC_INCREMENT_LABEL,
    NC_INCREMENT,
    NC_ASPECT_LABEL,
    NC_ASPECT,
    NC_LINE1,
    NC_ANALYZE,
    NC_REGISTER,
    NC_NEW,
    NC_LINE2,
    NC_VISUALIZATION,
    NC_SEGMENTS,
    NC_FLOW,
    NC_BOD,
    NC_DIMENSIONS,
    NC_REFRESH,
    NC_STATUS,
    NC_NOTICE,
    NC_METHOD_LABEL,
    NC_METHOD,
    NC_HEAD_LABEL,
    NC_HEAD,
    NC_VELOCITY_LABEL,
    NC_VELOCITY,
    NC_PARAMETERS,
    NC_MATERIAL_SECTION,
    NC_MATERIAL_LABEL,
    NC_MATERIAL,
    NC_ROUGHNESS_LABEL,
    NC_ROUGHNESS,
    NC_FLOW_SOURCE_LABEL = 2200,
    NC_FLOW_SOURCE,
    NC_LIST_TITLE = 2300,
    NC_SEARCH_LABEL,
    NC_SEARCH,
    NC_COUNT,
    NC_EMPTY,
    NC_LIST_NOTICE,
    NC_SUBTITLE,
    NC_LIST_SUBTITLE,
    NC_ANALYSIS_RESULTS,
    NC_TERMINAL_COUNT,
    NC_TERMINAL_EMPTY,
    NC_TERMINAL_CLEAR,
    NC_SIZING_WARNING,
    NC_TERMINAL_SEQUENCE
};

void RefreshNetworkCards();
void EditNetworkDraft(size_t index);

// Rows paint clipped slices of one shared list outline, with no gaps between names.
class TerminalTypeLabel : public CStatic {
    std::size_t m_index = 0, m_count = 1;

public:
    void SetPosition(std::size_t index, std::size_t count) {
        m_index = index;
        m_count = count;
    }

    static COLORREF Surface(HWND window, std::size_t index) {
        const auto &colors = UiStyle::Colors(window);
        return index % 2 ? UiStyle::Blend(colors.input, colors.card, 55) : colors.input;
    }

    void DrawItem(LPDRAWITEMSTRUCT item) override {
        CDC *dc = CDC::FromHandle(item->hDC);
        CRect rect(item->rcItem);
        const auto &colors = UiStyle::Colors(m_hWnd);
        dc->FillSolidRect(rect, colors.card);
        // Use identical row heights in device pixels so the rounded outer outline joins exactly.
        CRect list = rect;
        list.top -= static_cast<int>(m_index) * rect.Height();
        list.bottom = list.top + static_cast<int>(m_count) * rect.Height();
        const int radius = UiStyle::Px(m_hWnd, 6);
        UiStyle::Rounded(*dc, list, colors.input, colors.border, radius);
        CRect interior = list;
        interior.DeflateRect(1, 1);
        CRgn clip;
        clip.CreateRoundRectRgn(interior.left, interior.top, interior.right + 1, interior.bottom + 1, 2 * radius,
                                2 * radius);
        const int saved = dc->SaveDC();
        ::ExtSelectClipRgn(dc->GetSafeHdc(), static_cast<HRGN>(clip.GetSafeHandle()), RGN_AND);
        dc->FillSolidRect(rect, Surface(m_hWnd, m_index));
        dc->RestoreDC(saved);
        CRect textRect = rect;
        textRect.DeflateRect(UiStyle::Px(m_hWnd, 12), 0);
        textRect.right -= UiStyle::Px(m_hWnd, 36);
        CString text;
        GetWindowText(text);
        auto *previous = dc->SelectObject(GetFont());
        dc->SetBkMode(TRANSPARENT);
        dc->SetTextColor(colors.bright);
        dc->DrawText(text, textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc->SelectObject(previous);
    }
};

class NetworkRegistrationPage : public ScrollPage {
    bool m_loading = true;
    bool m_synchronizingSizing = false;
    CString m_sizingWarning;
    std::string m_terminalFlowKey;
    CFont m_terminalFont;
    CToolTipCtrl m_terminalTools;
    std::size_t m_terminalRows = 0;
    std::vector<std::wstring> m_terminalTypes;
    std::size_t m_terminalRowsCreated = 0;
    static constexpr UINT TerminalRowBase = 2600;

    void UpdateTerminalSummary() {
        std::map<std::wstring, std::size_t> groups;
        const auto *network = NetworkSession::Current().network.get();
        if (network)
            for (const auto &terminal : network->air_terminal_blocks_infos)
                ++groups[terminal.raw_block.name];
        m_terminalRows = groups.size();
        for (std::size_t i = m_terminalRowsCreated; i < m_terminalRows; ++i) {
            const UINT id = TerminalRowBase + static_cast<UINT>(2 * i);
            auto label = std::make_unique<TerminalTypeLabel>();
            if (!label->Create(L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_OWNERDRAW, CRect(0, 0, 1, 1), this,
                               id))
                AfxThrowResourceException();
            label->SetFont(&m_terminalFont);
            m_controls.push_back(std::move(label));
            auto &remove = static_cast<UiButton &>(Control<CButton>(L"Remove terminal type", BS_PUSHBUTTON, id + 1));
            remove.SetIcon(UiButton::Icon::Close);
            remove.SetFlat(true);
            remove.SetSurface(TerminalTypeLabel::Surface(m_hWnd, i));
            remove.SetRole(UiStyle::ButtonRole::Removal);
            remove.SetRemovalHoverOnly(true);
        }
        m_terminalRowsCreated = max(m_terminalRowsCreated, m_terminalRows);
        m_terminalTypes.clear();
        for (const auto &[name, count] : groups) {
            const UINT id = TerminalRowBase + static_cast<UINT>(2 * m_terminalTypes.size());
            m_terminalTypes.push_back(name);
            static_cast<TerminalTypeLabel *>(GetDlgItem(id))->SetPosition(m_terminalTypes.size() - 1, m_terminalRows);
            SetDlgItemText(id, name.c_str());
            GetDlgItem(id)->Invalidate(FALSE);
        }
        const bool visible = !m_multiUi.Multi();
        for (std::size_t i = 0; i < m_terminalRowsCreated; ++i)
            for (UINT offset : {0u, 1u})
                GetDlgItem(TerminalRowBase + static_cast<UINT>(2 * i) + offset)
                    ->ShowWindow(visible && i < m_terminalRows ? SW_SHOW : SW_HIDE);
        const std::size_t selected = network ? network->air_terminal_blocks_infos.size() : 0;
        CString count;
        count.Format(L"%zu %s", groups.size(), groups.size() == 1 ? L"type" : L"types");
        SetDlgItemText(NC_TERMINAL_COUNT, count);
        for (UINT id : {NC_TERMINAL_COUNT, NC_TERMINAL_CLEAR})
            GetDlgItem(id)->ShowWindow(visible ? SW_SHOW : SW_HIDE);
        GetDlgItem(NC_TERMINAL_EMPTY)->ShowWindow(visible && groups.empty() ? SW_SHOW : SW_HIDE);
        GetDlgItem(NC_TERMINAL_SEQUENCE)->ShowWindow(visible ? SW_SHOW : SW_HIDE);
        GetDlgItem(NC_TERMINAL_SEQUENCE)->EnableWindow(NetworkActions::CanStartTerminalProperties());
        for (std::size_t i = 0; i < m_terminalRows; ++i)
            GetDlgItem(TerminalRowBase + static_cast<UINT>(2 * i + 1))
                ->EnableWindow(!NetworkSession::Current().busy && !NetworkSession::Current().analysisUi.Running());
        GetDlgItem(NC_TERMINAL_CLEAR)
            ->EnableWindow(selected > 0 && !NetworkSession::Current().busy &&
                           !NetworkSession::Current().analysisUi.Running());
    }

    NetworkMultiLevelUi m_multiUi;
    NetworkAnalysisResults m_analysisResults;
    std::uint64_t m_drawingSession = 0;
    CEdit *m_name = nullptr;
    CComboBox *m_system = nullptr, *m_method = nullptr, *m_material = nullptr;
    CComboBox *m_min = nullptr, *m_max = nullptr, *m_increment = nullptr;

    CComboBox &Combo(UINT id, bool editable = false) {
        return Control<CComboBox>(L"", WS_VSCROLL | CBS_AUTOHSCROLL | (editable ? CBS_DROPDOWN : CBS_DROPDOWNLIST), id);
    }

    void Fill(CComboBox &box, std::initializer_list<LPCTSTR> values, LPCTSTR selected) {
        for (LPCTSTR value : values)
            box.AddString(value);
        box.SelectString(-1, selected);
    }

    CString Text(UINT id) const {
        CString value;
        GetDlgItem(id)->GetWindowText(value);
        value.Trim();
        return value;
    }

    void Select(CComboBox *box, const CString &value) {
        int index = box->FindStringExact(-1, value);
        if (index >= 0)
            box->SetCurSel(index);
        else
            box->SetWindowText(value);
    }

    void Status(LPCTSTR value) {
        SetDlgItemText(NC_STATUS, value);
    }

    void UpdateSelectionState() {
        m_multiUi.Synchronize();
        ShowRegistrationControls();
        const auto &session = NetworkSession::Current();
        const auto *network = session.network.get();
        const bool root = network && network->root.has_value();
        const auto &view = session.analysisUi;
        for (auto &control : m_controls)
            control->EnableWindow(!view.Running());
        GetDlgItem(NC_FLOW_SOURCE)->EnableWindow(!session.busy && !view.Running());
        static_cast<UiButton *>(GetDlgItem(NC_ROOT))->SetSelectionComplete(root);
        static_cast<UiButton *>(GetDlgItem(NC_TERMINAL))
            ->SetSelectionComplete(root && !network->air_terminal_blocks_infos.empty());
        static_cast<UiButton *>(GetDlgItem(NC_DAMPER))
            ->SetSelectionComplete(root && network->damper_block_name.has_value());
        GetDlgItem(NC_ROOT)->EnableWindow(!session.busy);
        for (UINT id : {NC_TERMINAL, NC_DAMPER, NC_REFRESH, NC_ANALYZE})
            GetDlgItem(id)->EnableWindow(root && !session.busy);
        GetDlgItem(NC_NEW)->EnableWindow(!session.busy);
        const bool passed =
            view.phase == NetworkAnalysisPresentation::Phase::Passed && session.analysis && session.analysis->ok();
        auto *action = static_cast<UiButton *>(GetDlgItem(NC_ANALYZE));
        action->SetWindowText(view.Running() ? L"Analyzing Network..."
                                             : (passed ? L"Register Network" : L"Analyze Network"));
        action->SetRole(passed ? UiStyle::ButtonRole::Generation : UiStyle::ButtonRole::Primary);
        action->SetLoading(view.Running());
        if (passed)
            action->EnableWindow(NetworkSession::CanRegister());
        m_analysisResults.ShowWindow(view.Visible() ? SW_SHOW : SW_HIDE);
        m_analysisResults.Refresh();
        UpdateTerminalSummary();
        Relayout();
        for (UINT id : {ML_SINGLE, ML_MULTI})
            if (auto *control = GetDlgItem(id))
                control->EnableWindow(!session.busy);
        SetDlgItemText(NC_NOTICE, L"Analyze the network after edits, then register when analysis passes.");
        m_name->SetReadOnly(session.editing_network_id.has_value());
    }

    std::string TerminalFlowKey() const {
        std::string key;
        if (const auto *network = NetworkSession::Current().network.get())
            for (const auto &terminal : network->air_terminal_blocks_infos) {
                const auto flow = terminal.metadata.find("flow");
                key += terminal.id + ":" + (flow == terminal.metadata.end() ? std::string{} : flow->second) + ";";
            }
        return key;
    }

    void SynchronizeSizing(bool fromVelocity = false) {
        if (m_synchronizingSizing || Text(NC_METHOD) != L"Equal Friction")
            return;
        m_synchronizingSizing = true;
        m_terminalFlowKey = TerminalFlowKey();
        const auto *network = NetworkSession::Current().network.get();
        const dsd::application::DuctNetwork empty;
        auto settings = network ? network->sizing : dsd::application::NetworkSizingConfiguration{};
        CString warning;
        try {
            const auto numeric = [&](UINT id) {
                const CString text = Text(id);
                wchar_t *end = nullptr;
                const double value = std::wcstod(text.GetString(), &end);
                if (text.IsEmpty() || end == text.GetString() || *end || !std::isfinite(value))
                    throw std::invalid_argument(
                        "Enter valid numeric sizing values to synchronize head loss and velocity.");
                return value;
            };
            settings.roughness_mm = numeric(NC_ROUGHNESS);
            const auto dimension = [&](UINT id) {
                const double value = numeric(id);
                if (value < 1 || value > INT_MAX || std::floor(value) != value)
                    throw std::invalid_argument("Sizing dimensions must be positive whole numbers.");
                return static_cast<int>(value);
            };
            settings.minimum_mm = dimension(NC_MIN);
            settings.maximum_mm = dimension(NC_MAX);
            settings.increment_mm = dimension(NC_INCREMENT);
            settings.aspect_ratio = numeric(NC_ASPECT);
            const auto result = dsd::application::FrictionVelocityService{}.convert(
                network ? *network : empty, settings,
                fromVelocity ? dsd::application::FrictionVelocityInput::Velocity
                             : dsd::application::FrictionVelocityInput::HeadLoss,
                numeric(fromVelocity ? NC_VELOCITY : NC_HEAD));
            warning = CString(result.warning.c_str());
            if (result.head_loss_in_wg_per_100ft && result.velocity_fpm) {
                CString companion;
                companion.Format(L"%.10g", fromVelocity ? *result.head_loss_in_wg_per_100ft : *result.velocity_fpm);
                const UINT id = fromVelocity ? NC_HEAD : NC_VELOCITY;
                if (Text(id) != companion) {
                    const bool loading = m_loading;
                    m_loading = true;
                    SetDlgItemText(id, companion);
                    m_loading = loading;
                    NetworkSession::UpdateForm(Read());
                }
            }
        } catch (const std::exception &error) {
            warning = CString(error.what());
        }
        m_sizingWarning = warning;
        SetDlgItemText(NC_SIZING_WARNING, warning);
        GetDlgItem(NC_SIZING_WARNING)->ShowWindow(!warning.IsEmpty() ? SW_SHOW : SW_HIDE);
        m_synchronizingSizing = false;
        Relayout();
    }

    void UpdateSizingVisibility() {
        const bool friction = Text(NC_METHOD) == L"Equal Friction";
        GetDlgItem(NC_SIZING_WARNING)->ShowWindow(friction && !m_sizingWarning.IsEmpty() ? SW_SHOW : SW_HIDE);
        for (UINT id : {NC_HEAD_LABEL, NC_HEAD})
            GetDlgItem(id)->ShowWindow(friction ? SW_SHOW : SW_HIDE);
        for (UINT id : {NC_VELOCITY_LABEL, NC_VELOCITY})
            GetDlgItem(id)->ShowWindow(SW_SHOW);
    }

    void UpdateMethod() {
        const bool friction = Text(NC_METHOD) == L"Equal Friction";
        GetDlgItem(NC_HEAD_LABEL)->SetWindowText(L"Head loss (in.WG / 100 ft)");
        GetDlgItem(NC_VELOCITY_LABEL)->SetWindowText(friction ? L"Velocity (FPM)" : L"Required velocity (FPM)");
        UpdateSizingVisibility();
        Relayout();
    }

    CEdit &NumberEdit(UINT id, LPCTSTR value) {
        auto &edit = Control<CEdit>(L"", ES_AUTOHSCROLL, id);
        edit.SetLimitText(16);
        edit.SetWindowText(value);
        return edit;
    }

    bool ValidNumber(UINT id, double minimum, bool inclusive, LPCTSTR message) {
        CString text = Text(id);
        wchar_t *end = nullptr;
        double value = std::wcstod(text.GetString(), &end);
        if (text.IsEmpty() || end == text.GetString() || *end != L'\0' || !std::isfinite(value) ||
            (inclusive ? value < minimum : value <= minimum)) {
            Status(message);
            GetDlgItem(id)->SetFocus();
            EnsureVisible(GetDlgItem(id));
            return false;
        }
        return true;
    }

    NetworkDraft Read() const {
        NetworkDraft draft = NetworkSession::Current().form;
        draft.name = Text(NC_NAME);
        draft.system = Text(NC_SYSTEM);
        draft.flowSource = static_cast<CComboBox *>(GetDlgItem(NC_FLOW_SOURCE))->GetCurSel() == 1
                               ? dsd::application::NetworkFlowSource::ManualDuctFlows
                               : dsd::application::NetworkFlowSource::AirTerminals;
        draft.sizingMethod = Text(NC_METHOD);
        draft.headLoss = Text(NC_HEAD);
        draft.velocity = Text(NC_VELOCITY);
        draft.material = Text(NC_MATERIAL);
        draft.roughness = Text(NC_ROUGHNESS);
        draft.minimum = Text(NC_MIN);
        draft.maximum = Text(NC_MAX);
        draft.increment = Text(NC_INCREMENT);
        draft.aspect = Text(NC_ASPECT);
        draft.segments = IsDlgButtonChecked(NC_SEGMENTS) == BST_CHECKED;
        draft.flow = IsDlgButtonChecked(NC_FLOW) == BST_CHECKED;
        draft.bod = IsDlgButtonChecked(NC_BOD) == BST_CHECKED;
        draft.dimensions = IsDlgButtonChecked(NC_DIMENSIONS) == BST_CHECKED;
        return draft;
    }

    bool Validate(std::optional<std::size_t> *failedCheck = nullptr) {
        if (failedCheck)
            failedCheck->reset();
        if (Text(NC_NAME).IsEmpty()) {
            Status(L"Enter a network name.");
            m_name->SetFocus();
            EnsureVisible(m_name);
            return false;
        }
        if (failedCheck)
            *failedCheck = NetworkAnalysisPresentation::SizingConfigurationIndex;
        if (!ValidNumber(NC_ASPECT, 1, true, L"Maximum aspect ratio must be at least 1.0.") ||
            !ValidNumber(NC_ROUGHNESS, 0, true, L"Absolute roughness must be a non-negative value in millimeters."))
            return false;
        if (Text(NC_METHOD) == L"Equal Friction") {
            if (!ValidNumber(NC_HEAD, 0, false, L"Required head loss must be a positive number."))
                return false;
        } else if (!ValidNumber(NC_VELOCITY, 0, false, L"Required velocity must be a positive number in FPM."))
            return false;
        if (_wtoi(Text(NC_MIN)) > _wtoi(Text(NC_MAX))) {
            Status(L"Minimum dimension must not exceed maximum dimension.");
            return false;
        }
        if (failedCheck)
            failedCheck->reset();
        for (size_t i = 0; i < NetworkSession::Drafts().size(); ++i)
            if (!(NetworkSession::Current().editing_network_id &&
                  NetworkSession::Drafts()[i].id == NetworkSession::Current().form.id) &&
                NetworkSession::Drafts()[i].name.CompareNoCase(Text(NC_NAME)) == 0) {
                Status(L"That network name is already registered. Use Modify Network.");
                return false;
            }
        return true;
    }

protected:
    int ExtraSectionGap(int gap) const override {
        return gap > 0 && gap <= 64 ? 12 - gap : 0;
    }

    void LayoutContent() override {
        const auto place = [&](CWnd &control, int x, int y, int width, int height) {
            Place(control, x, y, width, height);
        };
        const int w = PageWidth(), margin = 28, field = 244, full = w - 56;
        const bool multi = m_multiUi.Multi();
        const int scopeExtra = NetworkMultiLevelUi::ScopeCardHeight - 100;
        const int configEnd = 410 + scopeExtra;
        const int terminalListHeight = m_terminalRows ? 32 * static_cast<int>(m_terminalRows) : 28;
        const int definition = configEnd + 12, definitionEnd = definition + (multi ? 182 : 286 + terminalListHeight);
        const int multiTop = definitionEnd + 12;
        const int summaryHeight =
            m_multiUi.SummaryHeight() +
            (m_multiUi.CurrentView() == NetworkMultiLevelUi::View::Main ? 0 : m_multiUi.DetailHeight());
        const int sizing = multi ? multiTop + summaryHeight + 12 : definitionEnd + 12;
        const bool friction = Text(NC_METHOD) == L"Equal Friction";
        const int sizingHeight = friction ? 226 + (m_sizingWarning.IsEmpty() ? 0 : 56) : 190;
        const int parameters = sizing + sizingHeight + 12, material = parameters + 244;
        const int visualization = material + 202;
        if (multi)
            Sections({{110, configEnd},
                      {definition, definitionEnd},
                      {multiTop, multiTop + summaryHeight},
                      {sizing, sizing + sizingHeight},
                      {parameters, parameters + 232},
                      {material, material + 190},
                      {visualization, visualization + 258}});
        else
            Sections({{110, configEnd},
                      {definition, definitionEnd},
                      {sizing, sizing + sizingHeight},
                      {parameters, parameters + 232},
                      {material, material + 190},
                      {visualization, visualization + 258}});
        auto heading = [&](UINT id, int y) { Place(id, margin, y, full, 28); };
        auto row = [&](UINT label, UINT control, int y, bool combo = false) {
            Place(label, margin, y + 6, field - margin - 12, 24);
            Place(control, field, y, w - field - margin, combo ? 240 : 34);
        };
        Place(NC_TITLE, margin, 20, full, 44);
        Place(NC_SUBTITLE, margin, 76, full, 24);
        heading(NC_CONFIG, 122);
        m_multiUi.LayoutScope(place, w, 164);
        row(NC_NAME_LABEL, NC_NAME, 320 + scopeExtra);
        row(NC_SYSTEM_LABEL, NC_SYSTEM, 364 + scopeExtra, true);
        heading(NC_DEFINITION, definition + 12);
        row(NC_ROOT_LABEL, NC_ROOT, definition + 54);
        Place(NC_FLOW_SOURCE_LABEL, margin, definition + 104, full, 24);
        Place(NC_FLOW_SOURCE, margin, definition + 136, full, 240);
        if (!multi) {
            Place(NC_TERMINAL_LABEL, margin, definition + 194, full - 156, 24);
            Place(NC_TERMINAL_COUNT, w - margin - 148, definition + 194, 108, 24);
            Place(NC_TERMINAL_SEQUENCE, w - margin - 28, definition + 192, 28, 28);
            Place(NC_TERMINAL_EMPTY, margin, definition + 226, full, 28);
            for (std::size_t i = 0; i < m_terminalRows; ++i) {
                const UINT id = TerminalRowBase + static_cast<UINT>(2 * i);
                const int y = definition + 226 + static_cast<int>(i) * 32;
                Place(id, margin, y, full, 32);
                Place(id + 1, w - margin - 34, y + 2, 28, 28);
                // Keep the interactive close control above its owner-drawn row.
                GetDlgItem(id + 1)->SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0,
                                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
                ::RemoveProp(GetDlgItem(id + 1)->m_hWnd, L"FormSectionSurface");
            }
            const int buttonTop = definition + 238 + terminalListHeight;
            const int buttonWidth = (full - 12) / 2;
            Place(NC_TERMINAL, margin, buttonTop, buttonWidth, 36);
            Place(NC_TERMINAL_CLEAR, margin + buttonWidth + 12, buttonTop, full - buttonWidth - 12, 36);
        } else {
            m_multiUi.LayoutSummary(place, w, multiTop + 12);
            if (m_multiUi.CurrentView() != NetworkMultiLevelUi::View::Main) {
                const int detailTop = multiTop + m_multiUi.SummaryHeight();
                const auto detailPlace = [&](CWnd &control, int x, int y, int width, int height) {
                    Place(control, x, detailTop + y, width, height);
                };
                m_multiUi.LayoutDetails(detailPlace, w);
            }
        }
        heading(NC_SIZING, sizing + 12);
        Place(NC_METHOD_LABEL, margin, sizing + 54, full, 24);
        Place(NC_METHOD, margin, sizing + 86, full, 240);
        if (friction) {
            const int column = (full - 12) / 2;
            Place(NC_HEAD_LABEL, margin, sizing + 148, column, 24);
            Place(NC_VELOCITY_LABEL, margin + column + 12, sizing + 148, full - column - 12, 24);
            Place(NC_HEAD, margin, sizing + 180, column, 34);
            Place(NC_VELOCITY, margin + column + 12, sizing + 180, full - column - 12, 34);
            Place(NC_SIZING_WARNING, margin, sizing + 226, full, 44);
        } else
            row(NC_VELOCITY_LABEL, NC_VELOCITY, sizing + 144);
        heading(NC_PARAMETERS, parameters + 12);
        row(NC_INCREMENT_LABEL, NC_INCREMENT, parameters + 54, true);
        row(NC_MIN_LABEL, NC_MIN, parameters + 98, true);
        row(NC_MAX_LABEL, NC_MAX, parameters + 142, true);
        row(NC_ASPECT_LABEL, NC_ASPECT, parameters + 186);
        heading(NC_MATERIAL_SECTION, material + 12);
        Place(NC_MATERIAL_LABEL, margin, material + 54, full, 24);
        Place(NC_MATERIAL, margin, material + 86, full, 240);
        row(NC_ROUGHNESS_LABEL, NC_ROUGHNESS, material + 144);
        heading(NC_VISUALIZATION, visualization + 12);
        Place(NC_SEGMENTS, margin, visualization + 54, full, 28);
        Place(NC_FLOW, margin, visualization + 90, full, 28);
        Place(NC_BOD, margin, visualization + 126, full, 28);
        Place(NC_DIMENSIONS, margin, visualization + 162, full, 28);
        Place(NC_REFRESH, margin, visualization + 210, full, 36);
        const int actionTop = visualization + 270;
        Place(NC_ANALYZE, margin, actionTop, full, 36);
        const bool results = NetworkSession::Current().analysisUi.Visible();
        const int resultsTop = actionTop + 36 + 12;
        const int resultsHeight = results ? m_analysisResults.Height(full) : 0;
        if (results)
            Place(m_analysisResults, margin, resultsTop, full, resultsHeight);
        const int resetTop = results ? resultsTop + resultsHeight + 12 : resultsTop;
        Place(NC_NEW, margin, resetTop, full, 32);
        Place(NC_STATUS, margin, resetTop + 44, full, 44);
        Place(NC_NOTICE, margin, resetTop + 104, full, 66);
        m_contentHeight = resetTop + 192;
    }

    void ShowRegistrationControls() {
        for (auto &control : m_controls)
            control->ShowWindow(SW_SHOW);
        // Restore conditional sizing controls after the blanket form refresh.
        // An empty warning otherwise extends beyond its collapsed card.
        UpdateSizingVisibility();
        m_multiUi.ShowMain(true);
        for (UINT id : {NC_TERMINAL_LABEL, NC_TERMINAL})
            GetDlgItem(id)->ShowWindow(!m_multiUi.Multi() ? SW_SHOW : SW_HIDE);
        // Keep the damper controls available to existing handlers while their UI is hidden.
        for (UINT id : {NC_DAMPER_LABEL, NC_DAMPER})
            GetDlgItem(id)->ShowWindow(SW_HIDE);
        const UINT sections[] = {NC_SIZING, NC_PARAMETERS, NC_MATERIAL_SECTION, NC_VISUALIZATION};
        for (int i = 0; i < 4; ++i)
            static_cast<UiHeading *>(GetDlgItem(sections[i]))->SetNumber(i + (m_multiUi.Multi() ? 4 : 3));
    }

    void HandleMultiLevelCommand(UINT id, UINT code) {
        const auto previous = m_multiUi.CurrentView();
        const auto change = m_multiUi.Handle(id, code);
        if (change == NetworkMultiLevelUi::Change::None)
            return;
        if (change == NetworkMultiLevelUi::Change::Navigation) {
            for (auto &control : m_controls)
                if (control->IsKindOf(RUNTIME_CLASS(CComboBox)))
                    static_cast<CComboBox *>(control.get())->ShowDropDown(FALSE);
        }
        m_loading = true;
        ShowRegistrationControls();
        m_presentationReady = false;
        UpdateMethod();
        UpdateSelectionState();
        m_loading = false;
        if (change == NetworkMultiLevelUi::Change::Scope && !m_multiUi.Multi())
            NetworkSession::UpdateForm(Read());
        if (change == NetworkMultiLevelUi::Change::Navigation) {
            const auto expanded = m_multiUi.CurrentView();
            const auto focus = expanded == NetworkMultiLevelUi::View::Main ? previous : expanded;
            GetDlgItem(focus == NetworkMultiLevelUi::View::Risers ? ML_RISERS_SELECT : ML_LEVELS_SELECT)->SetFocus();
        }
    }

    afx_msg int OnCreate(LPCREATESTRUCT cs) {
        UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
        if (ScrollPage::OnCreate(cs) == -1)
            return -1;
        ReferenceTypography();
        LOGFONT terminalFont{};
        m_font.GetLogFont(&terminalFont);
        terminalFont.lfHeight = -Px(12);
        m_terminalFont.CreateFontIndirect(&terminalFont);
        Label(L"Network registration", NC_TITLE, true).SetFont(&m_title);
        static_cast<UiHeading *>(GetDlgItem(NC_TITLE))->SetPlainTitle();
        Label(L"Define sizing, material and network settings.", NC_SUBTITLE);
        UiStyle::TextColor(*GetDlgItem(NC_SUBTITLE), UiStyle::GraphiteTechnicalBlueStyle.muted);
        Label(L"Network configuration", NC_CONFIG, true);
        Label(L"Name:", NC_NAME_LABEL);
        m_name = &Control<CEdit>(L"", WS_BORDER | ES_AUTOHSCROLL, NC_NAME);
        m_name->SetWindowText(NetworkSession::Current().form.name);
        m_name->SetLimitText(100);
        Label(L"System Type:", NC_SYSTEM_LABEL);
        m_system = &Combo(NC_SYSTEM);
        Fill(*m_system, {L"Supply Air", L"Return Air", L"Exhaust Air"}, L"Supply Air");
        Label(L"Network definition", NC_DEFINITION, true);
        Label(L"Root:", NC_ROOT_LABEL);
        Control<CButton>(L"Pick Line", BS_PUSHBUTTON, NC_ROOT);
        Label(L"Flow Source", NC_FLOW_SOURCE_LABEL);
        Fill(Combo(NC_FLOW_SOURCE), {L"Air Terminals", L"Manual Duct Flows"}, L"Air Terminals");
        Label(L"Air terminal blocks", NC_TERMINAL_LABEL);
        Control<CButton>(L"Pick Block", BS_PUSHBUTTON, NC_TERMINAL);
        auto &sequence = static_cast<UiButton &>(
            Control<CButton>(L"Apply air terminal properties in sequence", BS_PUSHBUTTON, NC_TERMINAL_SEQUENCE));
        sequence.SetIcon(UiButton::Icon::Edit);
        m_terminalTools.Create(this, TTS_ALWAYSTIP);
        m_terminalTools.AddTool(&sequence, L"Apply properties to each air terminal in the current network");
        auto &terminalCount = Label(L"0 selected", NC_TERMINAL_COUNT);
        terminalCount.ModifyStyle(SS_TYPEMASK, SS_RIGHT | SS_NOPREFIX);
        Label(L"No air terminal blocks selected.", NC_TERMINAL_EMPTY);
        for (UINT id : {NC_TERMINAL_COUNT, NC_TERMINAL_EMPTY})
            UiStyle::TextColor(*GetDlgItem(id), UiStyle::Colors(m_hWnd).muted);
        Control<CButton>(L"Clear All", BS_PUSHBUTTON, NC_TERMINAL_CLEAR);
        Label(L"Damper Block:", NC_DAMPER_LABEL);
        Control<CButton>(L"Pick Block", BS_PUSHBUTTON, NC_DAMPER);
        Label(L"Sizing configuration", NC_SIZING, true);
        Label(L"Sizing method", NC_METHOD_LABEL);
        m_method = &Combo(NC_METHOD);
        Fill(*m_method, {L"Equal Friction", L"Velocity"}, L"Equal Friction");
        Label(L"Required head loss (in.WG / 100 ft)", NC_HEAD_LABEL);
        NumberEdit(NC_HEAD, L"0.1");
        Label(L"Required velocity (FPM)", NC_VELOCITY_LABEL);
        NumberEdit(NC_VELOCITY, L"1000");
        Label(L"", NC_SIZING_WARNING);
        UiStyle::TextColor(*GetDlgItem(NC_SIZING_WARNING), UiStyle::Colors(m_hWnd).amber);
        Label(L"Sizing parameters", NC_PARAMETERS, true);
        Label(L"Size increment (mm)", NC_INCREMENT_LABEL);
        m_increment = &Combo(NC_INCREMENT);
        Fill(*m_increment, {L"25", L"50", L"100"}, L"25");
        Label(L"Minimum dimension (mm)", NC_MIN_LABEL);
        m_min = &Combo(NC_MIN);
        Fill(*m_min, {L"50", L"75", L"100", L"125", L"150", L"200", L"250", L"300", L"400", L"500"}, L"100");
        Label(L"Maximum dimension (mm)", NC_MAX_LABEL);
        m_max = &Combo(NC_MAX);
        Fill(*m_max, {L"300", L"400", L"500", L"600", L"750", L"1000", L"1250", L"1500", L"2000", L"2500", L"3000"},
             L"2000");
        Label(L"Maximum aspect ratio", NC_ASPECT_LABEL);
        NumberEdit(NC_ASPECT, L"2.0");
        Label(L"Duct material", NC_MATERIAL_SECTION, true);
        Label(L"Material", NC_MATERIAL_LABEL);
        m_material = &Combo(NC_MATERIAL);
        Fill(*m_material, {L"Galvanized Steel", L"Stainless Steel", L"Aluminum", L"Carbon Steel"}, L"Galvanized Steel");
        Label(L"Absolute roughness (mm)", NC_ROUGHNESS_LABEL);
        NumberEdit(NC_ROUGHNESS, L"0.21336");
        Control<CButton>(L"Analyze Network", BS_PUSHBUTTON, NC_ANALYZE);
        static_cast<UiButton *>(GetDlgItem(NC_ANALYZE))->SetPrimary(true);
        if (!m_analysisResults.Create(this, NC_ANALYSIS_RESULTS, m_font, m_sectionFont, m_cardTitle, m_buttonFont))
            return -1;
        Control<CButton>(L"New Network / Reset Form", BS_PUSHBUTTON, NC_NEW);
        Label(L"Network visualization", NC_VISUALIZATION, true);
        Control<CButton>(L"Segments", BS_AUTOCHECKBOX, NC_SEGMENTS);
        Control<CButton>(L"Flow", BS_AUTOCHECKBOX, NC_FLOW);
        Control<CButton>(L"BOD", BS_AUTOCHECKBOX, NC_BOD);
        Control<CButton>(L"Width and Height", BS_AUTOCHECKBOX, NC_DIMENSIONS);
        CheckDlgButton(NC_SEGMENTS, BST_CHECKED);
        Control<CButton>(L"Refresh Visualization", BS_PUSHBUTTON, NC_REFRESH);
        Label(NetworkSession::Current().message, NC_STATUS);
        Label(L"Analyze the network after edits, then register when analysis passes.", NC_NOTICE);
        const UINT sections[] = {NC_CONFIG,     NC_DEFINITION,       NC_SIZING,
                                 NC_PARAMETERS, NC_MATERIAL_SECTION, NC_VISUALIZATION};
        for (int i = 0; i < 6; ++i)
            static_cast<UiHeading *>(GetDlgItem(sections[i]))->SetNumber(i + 1);
        static_cast<UiEdit *>(m_name)->SetPlaceholder(L"Enter network name");
        UiStyle::TextColor(*GetDlgItem(NC_NOTICE), UiStyle::GraphiteTechnicalBlueStyle.muted);
        m_multiUi.Create(*this, m_font, m_sectionFont, m_title, m_buttonFont);
        m_drawingSession = DuctUi::Session().identity;
        m_contentHeight = 1780;
        m_layoutReady = true;
        LoadForm(NetworkSession::Current().form);
        NetworkSession::Attach(m_hWnd);
        return 0;
    }

    BOOL OnCommand(WPARAM wp, LPARAM lp) override {
        if (m_loading)
            return ScrollPage::OnCommand(wp, lp);
        if (LOWORD(wp) == NC_FLOW_SOURCE && HIWORD(wp) == CBN_SELCHANGE) {
            if (NetworkSession::Current().busy) {
                static_cast<CComboBox *>(GetDlgItem(NC_FLOW_SOURCE))
                    ->SetCurSel(NetworkSession::Current().form.flowSource ==
                                        dsd::application::NetworkFlowSource::ManualDuctFlows
                                    ? 1
                                    : 0);
                return TRUE;
            }
            const auto updated = Read();
            bool copy = false;
            const auto &session = NetworkSession::Current();
            if (session.network && session.network->flow_source == dsd::application::NetworkFlowSource::AirTerminals &&
                updated.flowSource == dsd::application::NetworkFlowSource::ManualDuctFlows &&
                dsd::application::resolve_network_flows(*session.network).complete()) {
                const int answer = ::MessageBoxW(m_hWnd,
                                                 L"Copy the current calculated duct flows into the manual flow "
                                                 L"inputs?\n\nChoose No to keep any existing manual inputs.",
                                                 L"Manual Duct Flows", MB_YESNOCANCEL | MB_ICONQUESTION);
                if (answer == IDCANCEL) {
                    static_cast<CComboBox *>(GetDlgItem(NC_FLOW_SOURCE))->SetCurSel(0);
                    return TRUE;
                }
                copy = answer == IDYES;
            }
            try {
                NetworkSession::UpdateForm(updated, copy);
                if (NetworkSession::Current().network)
                    NetworkActions::RefreshLabels(m_hWnd);
            } catch (const std::exception &error) {
                LoadForm(NetworkSession::Current().form);
                Status(CString(error.what()));
            }
            UpdateSelectionState();
            return TRUE;
        }

        const UINT id = LOWORD(wp), code = HIWORD(wp);
        if (id >= TerminalRowBase && id < TerminalRowBase + 2 * m_terminalRowsCreated &&
            (id - TerminalRowBase) % 2 == 1 && code == BN_CLICKED) {
            const std::size_t index = (id - TerminalRowBase) / 2;
            if (!m_multiUi.Multi() && !NetworkSession::Current().busy &&
                !NetworkSession::Current().analysisUi.Running() && index < m_terminalTypes.size()) {
                const auto name = m_terminalTypes[index];
                NetworkSession::UpdateForm(Read());
                NetworkActions::RequestTerminalTypeRemoval(name, m_hWnd);
                UpdateSelectionState();
                Status(NetworkSession::Current().message);
            }
            return TRUE;
        }
        if (id >= ML_SCOPE_LABEL) {
            HandleMultiLevelCommand(id, code);
            return TRUE;
        }
        if (id == NC_METHOD && code == CBN_SELCHANGE) {
            UpdateMethod();
            SynchronizeSizing();
        }
        if (code == EN_KILLFOCUS && (id == NC_HEAD || id == NC_VELOCITY || id == NC_ROUGHNESS || id == NC_ASPECT))
            SynchronizeSizing(id == NC_VELOCITY);
        if ((code == CBN_SELCHANGE || code == CBN_EDITCHANGE) && (id == NC_MIN || id == NC_MAX || id == NC_INCREMENT))
            SynchronizeSizing();
        if (code == BN_CLICKED) {
            if (id == NC_NEW) {
                NewDraft();
                return TRUE;
            }
            if (id == NC_ANALYZE) {
                if (NetworkSession::Current().busy)
                    return TRUE;
                // Capture the intent before UpdateForm can invalidate stale results.
                const bool registering = NetworkSession::CanRegister();
                try {
                    NetworkSession::UpdateForm(Read());
                    if (registering) {
                        if (Validate()) {
                            if (!NetworkActions::RequestRegistration(m_hWnd))
                                throw std::runtime_error(
                                    "Unable to start registration. Finish the current AutoCAD command and try again.");
                            if (!NetworkSession::Current().network)
                                LoadForm(NetworkSession::Current().form);
                            RefreshNetworkCards();
                        }
                    } else {
                        // Analysis collects all independent form and element diagnostics.
                        NetworkSession::AnalyzeCurrent();
                    }
                } catch (const std::exception &error) {
                    NetworkSession::Current().message = CString(error.what());
                    if (registering)
                        NetworkSession::Current().analysisUi.explanation =
                            CString(L"Registration failed: ") + CString(error.what());
                    Status(NetworkSession::Current().message);
                }
                UpdateSelectionState();
                return TRUE;
            }
            if (id == NC_TERMINAL_SEQUENCE) {
                NetworkSession::UpdateForm(Read());
                NetworkActions::StartTerminalProperties(m_hWnd);
                UpdateSelectionState();
                Status(NetworkSession::Current().message);
                return TRUE;
            }
            if (id == NC_ROOT || id == NC_TERMINAL || id == NC_TERMINAL_CLEAR || id == NC_DAMPER || id == NC_REFRESH) {
                NetworkSession::UpdateForm(Read());
                const auto action = id == NC_ROOT             ? NetworkActions::Action::PickRoot
                                    : id == NC_TERMINAL       ? NetworkActions::Action::PickAirTerminal
                                    : id == NC_TERMINAL_CLEAR ? NetworkActions::Action::ClearAirTerminals
                                    : id == NC_DAMPER         ? NetworkActions::Action::PickDamper
                                                              : NetworkActions::Action::Refresh;
                NetworkActions::Request(action, m_hWnd);
                UpdateSelectionState();
                Status(NetworkSession::Current().message);
                return TRUE;
            }
        }
        // Commit velocity after editing, rather than invalidating and repainting on every key.
        if (!m_loading &&
            ((code == EN_CHANGE && (id == NC_NAME || id == NC_ASPECT || id == NC_HEAD || id == NC_ROUGHNESS)) ||
             (code == EN_KILLFOCUS && id == NC_VELOCITY) || code == CBN_SELCHANGE || code == CBN_EDITCHANGE ||
             (code == BN_CLICKED && id >= NC_SEGMENTS && id <= NC_DIMENSIONS))) {
            NetworkSession::UpdateForm(Read());
            if (code == BN_CLICKED && id >= NC_SEGMENTS && id <= NC_DIMENSIONS && NetworkSession::Current().network &&
                !NetworkSession::Current().busy) {
                if (id == NC_SEGMENTS)
                    NetworkActions::Request(NetworkActions::Action::Refresh, m_hWnd);
                else
                    NetworkActions::RefreshLabels(m_hWnd);
            }
            UpdateSelectionState();
            Status(NetworkSession::Current().message);
        }
        return ScrollPage::OnCommand(wp, lp);
    }

public:
    BOOL PreTranslateMessage(MSG *message) override {
        if (message->hwnd && message->message >= WM_MOUSEFIRST && message->message <= WM_MOUSELAST) {
            if (m_terminalTools.GetSafeHwnd())
                m_terminalTools.RelayEvent(message);
            m_multiUi.RelayTooltips(message);
        }
        if (message->message == WM_KEYDOWN && message->wParam == VK_RETURN && !m_loading &&
            (::GetFocus() == GetDlgItem(NC_VELOCITY)->GetSafeHwnd() ||
             (Text(NC_METHOD) == L"Equal Friction" && ::GetFocus() == GetDlgItem(NC_HEAD)->GetSafeHwnd()))) {
            static_cast<CEdit *>(GetFocus())->SetSel(-1, 0);
            // Leaving the field commits through the existing EN_KILLFOCUS synchronization.
            SetFocus();
            return TRUE;
        }
        return ScrollPage::PreTranslateMessage(message);
    }

    void LoadDraft(size_t index) {
        if (index >= NetworkSession::Drafts().size())
            return;
        try {
            m_multiUi.Reset();
            ShowRegistrationControls();
            m_presentationReady = false;
            NetworkSession::EditRegistered(index);
            LoadForm(NetworkSession::Current().form);
        } catch (const std::exception &error) {
            Status(CString(error.what()));
        }
    }

    void LoadForm(const NetworkDraft &draft) {
        m_loading = true;
        m_name->SetWindowText(draft.name);
        Select(m_system, draft.system);
        static_cast<CComboBox *>(GetDlgItem(NC_FLOW_SOURCE))
            ->SetCurSel(draft.flowSource == dsd::application::NetworkFlowSource::ManualDuctFlows ? 1 : 0);
        Select(m_method, draft.sizingMethod);
        Select(m_material, draft.material);
        SetDlgItemText(NC_HEAD, draft.headLoss);
        SetDlgItemText(NC_VELOCITY, draft.velocity);
        SetDlgItemText(NC_ROUGHNESS, draft.roughness);
        Select(m_min, draft.minimum);
        Select(m_max, draft.maximum);
        Select(m_increment, draft.increment);
        SetDlgItemText(NC_ASPECT, draft.aspect);
        CheckDlgButton(NC_SEGMENTS, draft.segments ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(NC_FLOW, draft.flow ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(NC_BOD, draft.bod ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(NC_DIMENSIONS, draft.dimensions ? BST_CHECKED : BST_UNCHECKED);
        Status(NetworkSession::Current().message);
        UpdateMethod();
        SynchronizeSizing();
        UpdateSelectionState();
        m_loading = false;
        ScrollTo(0);
    }

    void NewDraft() {
        if (NetworkSession::Current().busy)
            return;
        m_multiUi.Reset();
        ShowRegistrationControls();
        m_presentationReady = false;
        NetworkSession::ResetDraft();
        LoadForm(NetworkSession::Current().form);
        m_name->SetFocus();
    }

    afx_msg void OnDestroy() {
        NetworkSession::Detach(m_hWnd);
        ScrollPage::OnDestroy();
    }

    afx_msg LRESULT OnNetworkUpdated(WPARAM changed, LPARAM) {
        if (changed) {
            if (m_drawingSession != DuctUi::Session().identity) {
                m_drawingSession = DuctUi::Session().identity;
                m_multiUi.Reset();
                ShowRegistrationControls();
                m_presentationReady = false;
            }
            LoadForm(NetworkSession::Current().form);
        }
        if (!m_loading && m_terminalFlowKey != TerminalFlowKey())
            SynchronizeSizing();
        UpdateSelectionState();
        Status(NetworkSession::Current().message);
        if (NetworkSession::Current().analysisUi.Running())
            RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        return 0;
    }
    DECLARE_MESSAGE_MAP()
};

class RegisteredNetworksPage : public ScrollPage {
    struct Card {
        size_t index = 0;
        int networkId = 0;
        CString name, status;
        bool expanded = true;
        UiButton title, modify, eye, remove;
        UiStatusBadge badge;
        CStatic meta, headings[3], values[3];
        UiSeparator divider;
    };

    std::vector<std::unique_ptr<Card>> m_cards;
    std::vector<CRect> m_cardRects;
    CEdit *m_search = nullptr;
    CToolTipCtrl m_tooltips;
    std::uint64_t m_sessionIdentity = 0;

    template <class T> void CardControl(T &control, LPCTSTR text, DWORD style, UINT id, bool bold = false) {
        if (!control.Create(text, WS_CHILD | WS_VISIBLE | style, CRect(0, 0, 1, 1), this, id))
            AfxThrowResourceException();
        if constexpr (std::is_base_of_v<CButton, T>)
            control.SetFont(&m_buttonFont);
        else
            control.SetFont(bold ? &m_bold : &m_font);
        UiStyle::Surface(control);
    }

    bool Matches(const NetworkDraft &draft) const {
        CString query;
        m_search->GetWindowText(query);
        query.Trim();
        query.MakeLower();
        CString name = draft.name;
        name.MakeLower();
        return name.Find(query) >= 0;
    }

    std::optional<size_t> CurrentIndex(size_t slot) const {
        if (m_sessionIdentity != DuctUi::Session().identity)
            return std::nullopt;
        const auto card =
            std::find_if(m_cards.begin(), m_cards.end(), [slot](const auto &value) { return value->index == slot; });
        if (card == m_cards.end())
            return std::nullopt;
        const auto &drafts = NetworkSession::Drafts();
        const auto draft = std::find_if(drafts.begin(), drafts.end(),
                                        [&](const auto &value) { return value.id == (*card)->networkId; });
        if (draft == drafts.end())
            return std::nullopt;
        return static_cast<size_t>(draft - drafts.begin());
    }

    bool SnapshotMatches() const {
        if (m_sessionIdentity != DuctUi::Session().identity)
            return false;
        size_t count = 0;
        for (const auto &draft : NetworkSession::Drafts())
            if (Matches(draft)) {
                if (count >= m_cards.size() || m_cards[count]->networkId != draft.id)
                    return false;
                ++count;
            }
        return count == m_cards.size();
    }

protected:
    void DeleteNetwork(size_t slot);

    void OffsetDecorations(int delta) override {
        for (auto &rect : m_cardRects)
            rect.OffsetRect(0, delta);
    }

    void LayoutContent() override {
        const int width = PageWidth(), margin = 28, full = width - 56;
        Place(NC_LIST_TITLE, margin, 20, full, 44);
        Place(NC_LIST_SUBTITLE, margin, 76, full, 24);
        Place(NC_SEARCH_LABEL, margin, 122, 56, 24);
        Place(NC_SEARCH, 92, 116, width - 120, 36);
        Place(NC_COUNT, margin, 164, full, 22);
        m_cardRects.clear();
        int y = 202;
        for (auto &pointer : m_cards) {
            Card &card = *pointer;
            const int height = card.expanded ? 232 : 64;
            m_cardRects.push_back(
                CRect(Px(margin), Px(LayoutY(y)) - m_scroll, Px(margin + full), Px(LayoutY(y + height)) - m_scroll));
            CClientDC dc(this);
            auto *font = dc.SelectObject(&m_font);
            const int badgeWidth = max(68, (dc.GetTextExtent(card.status).cx + Px(18)) * 96 /
                                               max(96, static_cast<int>(GetDpiForWindow(m_hWnd))));
            dc.SelectObject(font);
            const int toolbar = badgeWidth + 64;
            Place(card.title, margin + 16, y + 14, max(24, full - 32 - toolbar), 32);
            Place(card.badge, margin + full - 16 - toolbar, y + 14, badgeWidth, 32);
            Place(card.eye, margin + full - 76, y + 14, 28, 32);
            Place(card.remove, margin + full - 44, y + 14, 28, 32);
            if (card.expanded) {
                Place(card.meta, margin + 18, y + 74, full - 36, 26);
                const int column = (full - 36) / 3;
                for (int i = 0; i < 3; ++i) {
                    Place(card.headings[i], margin + 18 + i * column, y + 114, column, 22);
                    Place(card.values[i], margin + 18 + i * column, y + 142, column, 26);
                }
                Place(card.modify, margin + 18, y + 184, full - 36, 32);
            }
            y += height;
            // Keep a separator in the gap between complete bordered cards.
            Place(card.divider, margin, y + 6, full, 1);
            y += 12;
        }
        Place(NC_EMPTY, margin, 210, full, 76);
        Place(NC_LIST_NOTICE, margin, max(y, 302), full, 56);
    }

    afx_msg BOOL OnEraseBkgnd(CDC *dc) {
        ScrollPage::OnEraseBkgnd(dc);
        for (const CRect &rect : m_cardRects) {
            UiStyle::Rounded(*dc, rect, UiStyle::Colors(m_hWnd).card, UiStyle::Colors(m_hWnd).sectionBorder, Px(6));
            if (rect.Height() > Px(64))
                dc->FillSolidRect(rect.left + Px(18), rect.top + Px(60), rect.Width() - Px(36), 1,
                                  UiStyle::Colors(m_hWnd).border);
            dc->FillSolidRect(rect.left, rect.bottom + Px(6), rect.Width(), max(1, Px(1)),
                              UiStyle::Colors(m_hWnd).border);
        }
        return TRUE;
    }

    afx_msg int OnCreate(LPCREATESTRUCT cs) {
        UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
        if (ScrollPage::OnCreate(cs) == -1)
            return -1;
        ReferenceTypography();
        Label(L"Registered networks", NC_LIST_TITLE, true).SetFont(&m_title);
        static_cast<UiHeading *>(GetDlgItem(NC_LIST_TITLE))->SetPlainTitle();
        Label(L"Browse and manage your registered networks.", NC_LIST_SUBTITLE);
        UiStyle::TextColor(*GetDlgItem(NC_LIST_SUBTITLE), UiStyle::Colors(m_hWnd).muted);
        Label(L"Search:", NC_SEARCH_LABEL);
        m_search = &Control<CEdit>(L"", WS_BORDER | ES_AUTOHSCROLL, NC_SEARCH);
        m_search->SetLimitText(100);
        static_cast<UiEdit *>(m_search)->SetPlaceholder(L"Search network name...");
        Label(L"0 networks", NC_COUNT);
        Label(L"No registered networks yet.\nUse the Registration tab to create your first draft.", NC_EMPTY);
        Label(L"Registered networks will appear here after successful analysis and registration.", NC_LIST_NOTICE);
        m_tooltips.Create(this, TTS_ALWAYSTIP);
        m_tooltips.Activate(TRUE);
        SetWindowTheme(m_tooltips.GetSafeHwnd(), L"", L"");
        m_tooltips.SetTipBkColor(UiStyle::Colors(m_hWnd).elevated);
        m_tooltips.SetTipTextColor(UiStyle::Colors(m_hWnd).bright);
        m_layoutReady = true;
        Rebuild();
        NetworkSession::Attach(m_hWnd);
        return 0;
    }

    afx_msg void OnDestroy() {
        NetworkSession::Detach(m_hWnd);
        ScrollPage::OnDestroy();
    }

    afx_msg LRESULT OnNetworkUpdated(WPARAM changed, LPARAM) {
        if (changed || !SnapshotMatches()) {
            Rebuild();
            return 0;
        }
        for (auto &card : m_cards) {
            const auto index = CurrentIndex(card->index);
            if (!index)
                continue;
            const auto &draft = NetworkSession::Drafts()[*index];
            card->name = draft.name;
            card->status = draft.status;
            card->eye.SetIcon(draft.visualizationVisible ? UiButton::Icon::Eye : UiButton::Icon::EyeOff);
            card->eye.EnableWindow(!NetworkSession::Current().busy);
            card->remove.EnableWindow(!NetworkSession::Current().busy);
            m_tooltips.UpdateTipText(
                draft.visualizationVisible ? L"Hide network visualization" : L"Show network visualization", &card->eye);
            card->badge.SetWindowText(draft.status);
            card->badge.Invalidate(FALSE);
        }
        SetDlgItemText(NC_LIST_NOTICE, NetworkSession::Current().message);
        return 0;
    }

    BOOL PreTranslateMessage(MSG *message) override {
        if (m_tooltips.GetSafeHwnd())
            m_tooltips.RelayEvent(message);
        return ScrollPage::PreTranslateMessage(message);
    }

    BOOL OnCommand(WPARAM wp, LPARAM lp) override {
        const UINT id = LOWORD(wp), code = HIWORD(wp);
        if (id == NC_SEARCH && code == EN_CHANGE && m_layoutReady) {
            m_scroll = 0;
            Rebuild();
            return TRUE;
        }
        std::optional<size_t> draftIndex;
        if (code == BN_CLICKED && ((id >= 6000 && id < 7000) || (id >= 8000 && id < 10000))) {
            const size_t slot = id - (id < 7000 ? 6000 : id < 9000 ? 8000 : 9000);
            draftIndex = CurrentIndex(slot);
            // A queued click may belong to a drawing or network that has just closed.
            if (!draftIndex) {
                Rebuild();
                return TRUE;
            }
        }
        if (code == BN_CLICKED && id >= 6000 && id < 7000) {
            for (auto &card : m_cards)
                if (card->index == id - 6000) {
                    card->expanded = !card->expanded;
                    card->title.SetWindowText((card->expanded ? CString(L"\x25BC  ") : CString(L"\x25B6  ")) +
                                              card->name);
                    const int show = card->expanded ? SW_SHOW : SW_HIDE;
                    card->meta.ShowWindow(show);
                    card->modify.ShowWindow(show);
                    for (int i = 0; i < 3; ++i) {
                        card->headings[i].ShowWindow(show);
                        card->values[i].ShowWindow(show);
                    }
                    UpdateHeight();
                    Relayout();
                    break;
                }
            return TRUE;
        }
        if (code == BN_CLICKED && id >= 8000 && id < 9000) {
            EditNetworkDraft(*draftIndex);
            return TRUE;
        }
        if (code == BN_CLICKED && id >= 9000 && id < 10000) {
            const size_t index = *draftIndex;
            if (index < NetworkSession::Drafts().size()) {
                const auto &draft = NetworkSession::Drafts()[index];
                const auto networkId = dsd::application::network_item_id("NET", static_cast<size_t>(draft.id));
                NetworkActions::RequestVisibility({networkId, !draft.visualizationVisible}, m_hWnd);
            }
            return TRUE;
        }
        if (code == BN_CLICKED && id >= 10000 && id < 11000) {
            DeleteNetwork(id - 10000);
            return TRUE;
        }
        return ScrollPage::OnCommand(wp, lp);
    }

    void UpdateHeight() {
        int bottom = 202;
        for (const auto &card : m_cards)
            bottom += (card->expanded ? 232 : 64) + 12;
        m_contentHeight = max(bottom, 302) + 76;
    }

public:
    void Rebuild() {
        m_sessionIdentity = DuctUi::Session().identity;
        // Release control wrappers only after their HWNDs have been destroyed.
        for (auto &card : m_cards) {
            m_tooltips.DelTool(&card->eye);
            m_tooltips.DelTool(&card->remove);
            card->eye.DestroyWindow();
            card->remove.DestroyWindow();
            card->badge.DestroyWindow();
            card->title.DestroyWindow();
            card->modify.DestroyWindow();
            card->meta.DestroyWindow();
            card->divider.DestroyWindow();
            for (int i = 0; i < 3; ++i) {
                card->headings[i].DestroyWindow();
                card->values[i].DestroyWindow();
            }
        }
        m_cards.clear();
        for (size_t index = 0; index < NetworkSession::Drafts().size(); ++index) {
            const auto &draft = NetworkSession::Drafts()[index];
            if (!Matches(draft))
                continue;
            auto card = std::make_unique<Card>();
            card->index = index;
            card->networkId = draft.id;
            card->name = draft.name;
            card->status = draft.status;
            CardControl(card->title, CString(L"\x25BC  ") + draft.name, WS_TABSTOP | BS_PUSHBUTTON | BS_LEFT,
                        6000 + static_cast<UINT>(index), true);
            card->title.SetFlat(true);
            card->title.SetSurface(UiStyle::Colors(m_hWnd).card);
            card->title.SetFont(&m_cardTitle);
            CardControl(card->badge, draft.status, SS_OWNERDRAW, 0);
            CardControl(card->eye, L"Toggle network visualization", WS_TABSTOP | BS_PUSHBUTTON,
                        9000 + static_cast<UINT>(index));
            card->eye.SetFlat(true);
            card->eye.SetSurface(UiStyle::Colors(m_hWnd).card);
            card->eye.SetIcon(draft.visualizationVisible ? UiButton::Icon::Eye : UiButton::Icon::EyeOff);
            card->eye.EnableWindow(!NetworkSession::Current().busy);
            CardControl(card->remove, L"Delete network", WS_TABSTOP | BS_PUSHBUTTON, 10000 + static_cast<UINT>(index));
            card->remove.SetFlat(true);
            card->remove.SetSurface(UiStyle::Colors(m_hWnd).card);
            card->remove.SetIcon(UiButton::Icon::Delete);
            card->remove.SetRole(UiStyle::ButtonRole::Removal);
            card->remove.SetRemovalHoverOnly(true);
            m_tooltips.AddTool(&card->eye, draft.visualizationVisible ? L"Hide network visualization"
                                                                      : L"Show network visualization");
            card->remove.EnableWindow(!NetworkSession::Current().busy);
            m_tooltips.AddTool(&card->remove, L"Delete network");
            card->modify.SetSurface(UiStyle::Colors(m_hWnd).card);
            CString meta;
            meta.Format(L"ID: NET-%03d  |  System: %s", draft.id, draft.system.GetString());
            CardControl(card->meta, meta, SS_LEFT | SS_NOPREFIX, 0);
            UiStyle::TextColor(card->meta, UiStyle::Colors(m_hWnd).muted);
            const wchar_t *headings[] = {L"Segments", L"Total flow", L"Status"};
            const wchar_t *values[] = {draft.segmentCount.GetString(), draft.totalFlow.GetString(),
                                       draft.status.GetString()};
            for (int i = 0; i < 3; ++i) {
                CardControl(card->headings[i], headings[i], SS_LEFT | SS_NOPREFIX, 0, true);
                CardControl(card->values[i], values[i], SS_LEFT | SS_NOPREFIX, 0);
                if (i < 2)
                    card->values[i].SetFont(&m_value);
                UiStyle::TextColor(card->headings[i], UiStyle::Colors(m_hWnd).muted);
                UiStyle::TextColor(card->values[i],
                                   i == 2 ? UiStyle::NetworkStatusInk(UiStyle::Colors(m_hWnd), draft.status)
                                          : UiStyle::Colors(m_hWnd).bright);
            }
            CardControl(card->modify, L"Modify Network", WS_TABSTOP | BS_PUSHBUTTON, 8000 + static_cast<UINT>(index));
            CardControl(card->divider, L"", SS_ETCHEDHORZ, 0);
            // The page paints this separator together with the card border.
            card->divider.ShowWindow(SW_HIDE);
            m_cards.push_back(std::move(card));
        }
        CString count;
        count.Format(L"%zu of %zu networks", m_cards.size(), NetworkSession::Drafts().size());
        SetDlgItemText(NC_COUNT, count);
        SetDlgItemText(NC_EMPTY,
                       NetworkSession::Drafts().empty()
                           ? L"No registered networks yet.\nUse the Registration tab to create your first draft."
                           : L"No networks match your search.");
        GetDlgItem(NC_EMPTY)->ShowWindow(m_cards.empty() ? SW_SHOW : SW_HIDE);
        UpdateHeight();
        Relayout();
    }
    DECLARE_MESSAGE_MAP()
};

class NetworkContent : public CWnd {
    UiHeading m_header, m_eyebrow;
    UiTabs m_tabs;
    CFont m_headingFont, m_tabFont, m_kickerFont;
    NetworkRegistrationPage m_registration;
    RegisteredNetworksPage m_registered;
    bool m_ready = false;
    int m_active = 0;

    int Px(int value) const {
        return UiStyle::Px(m_hWnd, value);
    }

    ScrollPage &ActivePage() {
        if (m_active == 1)
            return m_registered;
        return m_registration;
    }

    void LayoutHeader() {
        if (!m_ready)
            return;
        CRect client;
        GetClientRect(&client);
        const int offset = ActivePage().ScrollPosition();
        HDWP batch = BeginDeferWindowPos(3);
        const auto place = [&](CWnd &window, int y, int height) {
            const int width = max(1, client.Width() - Px(56)), pixels = Px(height);
            CRect current;
            window.GetWindowRect(&current);
            UINT flags = SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS;
            if (current.Width() == width && current.Height() == pixels)
                flags |= SWP_NOSIZE;
            if (batch)
                batch = DeferWindowPos(batch, window.m_hWnd, HWND_TOP, Px(28), Px(y) - offset, width, pixels, flags);
        };
        place(m_eyebrow, 18, 16);
        place(m_header, 44, 30);
        place(m_tabs, 84, 32);
        if (batch)
            EndDeferWindowPos(batch);
        m_eyebrow.Invalidate(FALSE);
        m_header.Invalidate(FALSE);
        m_tabs.Invalidate(FALSE);
    }

    void LayoutViews() {
        if (!m_ready)
            return;
        CRect client;
        GetClientRect(&client);
        // The active form owns the whole scroll viewport, including 124 logical
        // pixels before its controls for the Network heading and sub-tab strip.
        for (ScrollPage *page : {static_cast<ScrollPage *>(&m_registration), static_cast<ScrollPage *>(&m_registered)})
            page->SetWindowPos(&CWnd::wndBottom, 0, 0, max(1, client.Width()), max(1, client.Height()),
                               SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS);
        LayoutHeader();
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs) {
        UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
        if (CWnd::OnCreate(cs) == -1)
            return -1;
        ModifyStyleEx(0, WS_EX_COMPOSITED);

        m_headingFont.CreateFont(-Px(22), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, Fonts::Face(FW_SEMIBOLD));
        m_tabFont.CreateFont(-Px(13), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, Fonts::Face(FW_MEDIUM));
        m_kickerFont.CreateFont(-Px(10), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, Fonts::Face(FW_MEDIUM));
        if (!m_eyebrow.Create(L"NETWORK DESIGN", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, CRect(0, 0, 1, 1), this, 2398))
            return -1;
        m_eyebrow.SetFont(&m_kickerFont);
        m_eyebrow.SetEyebrow();
        if (!m_header.Create(L"Network", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, CRect(0, 0, 1, 1), this, 2399))
            return -1;
        m_header.SetFont(&m_headingFont);
        m_header.SetPlainTitle();
        if (!m_tabs.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | TCS_TABS, CRect(0, 0, 1, 1), this,
                           2400))
            return -1;
        m_tabs.SetFont(&m_tabFont);
        m_tabs.SetSurface(UiStyle::GraphiteTechnicalBlueStyle.background);
        m_tabs.SetPadding(CSize(Px(12), Px(6)));
        m_tabs.InsertItem(0, L"Registration");
        m_tabs.InsertItem(1, L"Registered Networks");
        if (!m_registration.CreatePage(this, 2401) || !m_registered.CreatePage(this, 2402))
            return -1;
        m_registration.SetLeadingSpace(124);
        m_registered.SetLeadingSpace(124);
        m_ready = true;
        SelectView(0);
        return 0;
    }

    afx_msg void OnSize(UINT type, int cx, int cy) {
        CWnd::OnSize(type, cx, cy);
        LayoutViews();
    }

    afx_msg BOOL OnEraseBkgnd(CDC *dc) {
        CRect r;
        GetClientRect(&r);
        dc->FillSolidRect(r, UiStyle::Colors(m_hWnd).background);
        return TRUE;
    }

    afx_msg LRESULT OnPrint(WPARAM wp, LPARAM) {
        CDC *dc = CDC::FromHandle(reinterpret_cast<HDC>(wp));
        CRect client;
        GetClientRect(&client);
        dc->FillSolidRect(client, UiStyle::Colors(m_hWnd).background);
        const auto print = [&](CWnd &child) {
            CRect rect;
            child.GetWindowRect(&rect);
            ScreenToClient(&rect);
            const int saved = dc->SaveDC();
            dc->IntersectClipRect(client);
            dc->OffsetViewportOrg(rect.left, rect.top);
            dc->IntersectClipRect(0, 0, rect.Width(), rect.Height());
            child.SendMessage(WM_PRINT, wp, PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
            dc->RestoreDC(saved);
        };
        // Match the actual sibling z-order when rendering the overlapping scroll header.
        if (m_ready) {
            print(ActivePage());
            print(m_eyebrow);
            print(m_header);
            print(m_tabs);
        }
        return 0;
    }

    afx_msg LRESULT OnPageScrolled(WPARAM, LPARAM) {
        LayoutHeader();
        return 0;
    }

    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint point) {
        ActivePage().SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(flags, static_cast<WORD>(delta)),
                                 MAKELPARAM(point.x, point.y));
        return TRUE;
    }

    afx_msg void OnVScroll(UINT code, UINT position, CScrollBar *) {
        ActivePage().SendMessage(WM_VSCROLL, MAKEWPARAM(code, position));
    }

    afx_msg void OnViewChanged(NMHDR *, LRESULT *result) {
        SelectView(m_tabs.GetCurSel());
        *result = 0;
    }

public:
    BOOL CreateView(CWnd *parent, UINT id) {
        LPCTSTR name = AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr);
        return CreateEx(WS_EX_CONTROLPARENT, name, L"Network", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                        CRect(0, 0, 1, 1), parent, id);
    }

    void SelectView(int index) {
        if (!m_ready)
            return;
        m_active = std::clamp(index, 0, 1);
        m_tabs.SetCurSel(m_active);
        m_registration.ShowWindow(m_active == 0 ? SW_SHOW : SW_HIDE);
        m_registered.ShowWindow(m_active == 1 ? SW_SHOW : SW_HIDE);
        LayoutViews();
    }

    void Refresh() {
        SelectView(m_active);
    }

    void RefreshCards() {
        if (m_ready)
            m_registered.Rebuild();
    }

    void EditDraft(size_t index) {
        m_registration.LoadDraft(index);
        SelectView(0);
    }

    BOOL PreTranslateMessage(MSG *message) override {
        if (m_ready && ActivePage().PreTranslateMessage(message))
            return TRUE;
        return CWnd::PreTranslateMessage(message);
    }
    DECLARE_MESSAGE_MAP()
};
