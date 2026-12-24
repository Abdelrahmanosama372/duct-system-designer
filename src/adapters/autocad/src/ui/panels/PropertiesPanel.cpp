#include "autocad/ui/panels/PropertiesPanel.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif
#include <cmath>
#include <cwchar>
#include <stdexcept>

namespace {
using namespace dsd::application;

CString wide(const std::string &value) {
    return CString(std::wstring(value.begin(), value.end()).c_str());
}

CString metadata_text(const Metadata &values, const char *key, const wchar_t *fallback = L"") {
    const auto found = values.find(key);
    return found == values.end() ? CString(fallback) : wide(found->second);
}

CString selected_ids(const PropertiesSession::Selection &selection) {
    CString result;
    for (const auto &id : selection.item_ids) {
        if (!result.IsEmpty())
            result += L" - ";
        result += wide(id);
    }
    return result;
}

CString selection_note(const PropertiesSession::Selection &selection) {
    if (NetworkSession::Current().terminalProperties.Matches(selection.network_id, selection.type, selection.item_ids))
        return NetworkActions::TerminalPropertiesProgress();
    if (selection.item_ids.size() == 1)
        return L"Changes are saved to the current network draft when you click Apply Changes.";
    CString note;
    note.Format(L"Showing values from %s. Apply uses all displayed values for all %zu selected items.",
                wide(selection.item_ids.front()).GetString(), selection.item_ids.size());
    return note;
}

CString text(CWnd &page, UINT id) {
    CString value;
    page.GetDlgItemText(id, value);
    value.Trim();
    return value;
}

std::string narrow(const CString &value) {
    std::string result;
    for (int i = 0; i < value.GetLength(); ++i) {
        if (value[i] > 127)
            throw std::invalid_argument("Use numbers and the listed property values");
        result.push_back(static_cast<char>(value[i]));
    }
    return result;
}

void set_combo(CWnd &page, UINT id, const CString &value) {
    auto *combo = static_cast<CComboBox *>(page.GetDlgItem(id));
    const int row = combo->FindStringExact(-1, value);
    if (row >= 0)
        combo->SetCurSel(row);
    else {
        combo->SetCurSel(-1);
        combo->SetWindowText(value);
    }
}

void dimensions(CComboBox &box, LPCTSTR automatic) {
    box.AddString(automatic);
    for (int size = 100; size <= 2000; size += 25) {
        CString value;
        value.Format(L"%d", size);
        box.AddString(value);
    }
}

constexpr const wchar_t *segmentElevationHint = L"Elevation above the building level.";
constexpr const wchar_t *terminalElevationHint = L"Neck elevation above the building level.";
constexpr const wchar_t *damperElevationHint = L"Center elevation above the building level.";

bool validate_elevation(CWnd &page, UINT field, UINT error, bool required = false) {
    const CString value = text(page, field);
    wchar_t *end = nullptr;
    const double elevation = std::wcstod(value.GetString(), &end);
    const bool valid = (!required && value.IsEmpty()) ||
                       (end != value.GetString() && *end == L'\0' && std::isfinite(elevation) && elevation > 0);
    page.SetDlgItemText(error, valid ? L"" : L"Enter an elevation greater than 0 mm.");
    page.GetDlgItem(error)->ShowWindow(valid ? SW_HIDE : SW_SHOW);
    page.GetDlgItem(error)->Invalidate(FALSE);
    return valid;
}

constexpr const wchar_t *emptySelection =
    L"Select current visualization boundaries or hatches of one type in the drawing.";
} // namespace

void SegmentPropertiesPage::LayoutContent() {
    const int errorGap =
        GetDlgItem(PC_ELEVATION_ERROR) && (GetDlgItem(PC_ELEVATION_ERROR)->GetStyle() & WS_VISIBLE) ? 28 : 0;
    Sections({{124, 352}, {364, 884 + errorGap}});
    const int width = PageWidth(), margin = 28, full = width - 56;
    Place(PC_TITLE, margin, 20, full, 44);
    Place(PC_SUBTITLE, margin, 76, full, 42);
    Place(PC_SELECTION_SECTION, margin, 138, full, 28);
    Place(PC_SEGMENT_LABEL, margin, 182, full, 24);
    Place(PC_SEGMENT, margin, 214, full, 36);
    Place(PC_NETWORK_LABEL, margin, 270, full, 24);
    Place(PC_NETWORK, margin, 302, full, 36);
    Place(PC_DATA_SECTION, margin, 378, full, 28);
    Place(PC_FLOW_LABEL, margin, 422, full, 24);
    Place(PC_FLOW, margin, 454, full, 36);
    Place(PC_WIDTH_LABEL, margin, 510, full, 24);
    Place(PC_WIDTH, margin, 542, full, 240);
    Place(PC_HEIGHT_LABEL, margin, 598, full, 24);
    Place(PC_HEIGHT, margin, 630, full, 240);
    Place(PC_ELEVATION_LABEL, margin, 686, full, 24);
    Place(PC_ELEVATION_HINT, margin, 714, full, 24);
    Place(PC_ELEVATION, margin, 746, full, 36);
    Place(PC_ELEVATION_ERROR, margin, 790, full, 24);
    Place(PC_REFERENCE_LABEL, margin, 802 + errorGap, full, 24);
    Place(PC_REFERENCE, margin, 834 + errorGap, full, 240);
    const int buttonWidth = min(240, full);
    Place(PC_APPLY, (width - buttonWidth) / 2, 912 + errorGap, buttonWidth, 40);
    Place(PC_STATUS, margin, 974 + errorGap, full, 60);
    m_contentHeight = 1060 + errorGap;
}

int SegmentPropertiesPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Selection", PC_SELECTION_SECTION, true);
    Label(L"Properties", PC_DATA_SECTION, true);
    static_cast<UiHeading *>(GetDlgItem(PC_SELECTION_SECTION))->SetNumber(1);
    static_cast<UiHeading *>(GetDlgItem(PC_DATA_SECTION))->SetNumber(2);
    Label(L"Segment properties", PC_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(PC_TITLE))->SetPlainTitle();
    Label(L"Review airflow and adjust dimensions for the selected duct segments.", PC_SUBTITLE);
    UiStyle::TextColor(*GetDlgItem(PC_SUBTITLE), UiStyle::GraphiteTechnicalBlueStyle.muted);
    Label(L"Selected segments:", PC_SEGMENT_LABEL);
    Control<CEdit>(L"", ES_READONLY | ES_AUTOHSCROLL, PC_SEGMENT);
    Label(L"Network name:", PC_NETWORK_LABEL);
    Control<CEdit>(L"", ES_READONLY | ES_AUTOHSCROLL, PC_NETWORK);
    Label(L"Flow (CFM):", PC_FLOW_LABEL);
    Control<CEdit>(L"", ES_AUTOHSCROLL, PC_FLOW).SetLimitText(16);
    Label(L"Width (mm):", PC_WIDTH_LABEL);
    dimensions(Control<CComboBox>(L"", CBS_DROPDOWN | WS_VSCROLL | CBS_AUTOHSCROLL, PC_WIDTH), L"AC");
    Label(L"Height (mm):", PC_HEIGHT_LABEL);
    dimensions(Control<CComboBox>(L"", CBS_DROPDOWN | WS_VSCROLL | CBS_AUTOHSCROLL, PC_HEIGHT), L"AC");
    Label(L"Elevation (mm)", PC_ELEVATION_LABEL);
    auto &elevation = static_cast<UiEdit &>(Control<CEdit>(L"", ES_AUTOHSCROLL, PC_ELEVATION));
    elevation.SetLimitText(16);
    elevation.SetPlaceholder(L"Enter elevation");
    Label(segmentElevationHint, PC_ELEVATION_HINT);
    UiStyle::TextColor(*GetDlgItem(PC_ELEVATION_HINT), UiStyle::Colors(m_hWnd).muted);
    Label(L"", PC_ELEVATION_ERROR).ShowWindow(SW_HIDE);
    UiStyle::TextColor(*GetDlgItem(PC_ELEVATION_ERROR), UiStyle::Colors(m_hWnd).danger);
    Label(L"Elevation reference", PC_REFERENCE_LABEL);
    auto &reference = Control<CComboBox>(L"", CBS_DROPDOWNLIST | WS_VSCROLL, PC_REFERENCE);
    reference.AddString(L"BOD - Bottom of duct");
    reference.AddString(L"COD - Center of duct");
    reference.SetCurSel(0);
    Control<CButton>(L"Apply Changes", BS_PUSHBUTTON, PC_APPLY);
    static_cast<UiButton *>(GetDlgItem(PC_APPLY))->SetPrimary(true);
    Label(emptySelection, PC_STATUS);
    UiStyle::TextColor(*GetDlgItem(PC_STATUS), UiStyle::GraphiteTechnicalBlueStyle.muted);
    m_contentHeight = 1060;
    m_layoutReady = true;
    Relayout();
    LoadSelection();
    return 0;
}

void SegmentPropertiesPage::LoadSelection() {
    m_loading = true;
    const auto snapshot = PropertiesSession::Read();
    const bool active = snapshot && snapshot->selection.type == NetworkItemType::Segment;
    m_selection = active ? std::optional{snapshot->selection} : std::nullopt;
    SetDlgItemText(PC_SEGMENT, active ? selected_ids(snapshot->selection) : CString());
    SetDlgItemText(PC_NETWORK, active ? CString(snapshot->network_name.c_str()) : CString());
    SetDlgItemText(PC_FLOW, active ? wide(snapshot->metadata.at("flow")) : CString());
    static_cast<CEdit *>(GetDlgItem(PC_FLOW))->SetReadOnly(active && snapshot->calculated_flow);
    SetDlgItemText(PC_FLOW_LABEL, active && snapshot->calculated_flow ? L"Flow (CFM) · Calculated" : L"Flow (CFM)");
    set_combo(*this, PC_WIDTH, active ? wide(snapshot->metadata.at("width")) : CString());
    set_combo(*this, PC_HEIGHT, active ? wide(snapshot->metadata.at("height")) : CString());
    SetDlgItemText(PC_ELEVATION,
                   active ? (snapshot->derived_elevation ? CString(L"From connected levels")
                                                         : metadata_text(snapshot->metadata, "elevation", L"0"))
                          : CString());
    const auto reference = active ? metadata_text(snapshot->metadata, "elevation_reference",
                                                  snapshot->metadata.contains("elevation") ? L"COD" : L"BOD")
                                  : CString();
    static_cast<CComboBox *>(GetDlgItem(PC_REFERENCE))->SetCurSel(reference == L"COD" ? 1 : 0);
    for (UINT id : {PC_FLOW, PC_WIDTH, PC_HEIGHT, PC_ELEVATION, PC_REFERENCE, PC_APPLY})
        GetDlgItem(id)->EnableWindow(active);
    if (active && snapshot->derived_elevation) {
        GetDlgItem(PC_ELEVATION)->EnableWindow(FALSE);
        GetDlgItem(PC_REFERENCE)->EnableWindow(FALSE);
        SetDlgItemText(PC_ELEVATION_ERROR, L"");
    }
    if (!active) {
        SetDlgItemText(PC_ELEVATION_ERROR, L"");
        GetDlgItem(PC_ELEVATION_ERROR)->ShowWindow(SW_HIDE);
        Relayout();
    }
    SetDlgItemText(PC_STATUS, active ? selection_note(snapshot->selection) : CString(emptySelection));
    m_loading = false;
}

BOOL SegmentPropertiesPage::OnCommand(WPARAM wp, LPARAM lp) {
    if (m_loading)
        return ScrollPage::OnCommand(wp, lp);
    if (LOWORD(wp) == PC_ELEVATION && HIWORD(wp) == EN_CHANGE && GetDlgItem(PC_ELEVATION_ERROR)) {
        validate_elevation(*this, PC_ELEVATION, PC_ELEVATION_ERROR, true);
        Relayout();
    }
    if (LOWORD(wp) == PC_APPLY && HIWORD(wp) == BN_CLICKED) {
        if (!m_selection)
            return TRUE;
        const auto selected = PropertiesSession::Read();
        if (!(selected && selected->derived_elevation) &&
            !validate_elevation(*this, PC_ELEVATION, PC_ELEVATION_ERROR, true)) {
            Relayout();
            GetDlgItem(PC_ELEVATION)->SetFocus();
            EnsureVisible(GetDlgItem(PC_ELEVATION));
            return TRUE;
        }
        try {
            Metadata changes{{"width", narrow(text(*this, PC_WIDTH))},
                             {"height", narrow(text(*this, PC_HEIGHT))},
                             {"elevation", narrow(text(*this, PC_ELEVATION))},
                             {"elevation_reference",
                              static_cast<CComboBox *>(GetDlgItem(PC_REFERENCE))->GetCurSel() == 0 ? "BOD" : "COD"}};
            const auto current = PropertiesSession::Read();
            if (current && !current->calculated_flow)
                changes["flow"] = narrow(text(*this, PC_FLOW));
            PropertiesSession::Apply(*m_selection, changes);
            SetDlgItemText(PC_STATUS, L"Changes saved to the current network draft.");
        } catch (const std::exception &error) {
            SetDlgItemText(PC_STATUS, CString(error.what()));
        }
        return TRUE;
    }
    return ScrollPage::OnCommand(wp, lp);
}

void EquipmentPropertiesPage::LayoutContent() {
    const int errorGap =
        GetDlgItem(EP_ELEVATION_ERROR) && (GetDlgItem(EP_ELEVATION_ERROR)->GetStyle() & WS_VISIBLE) ? 28 : 0;
    Sections({{124, 352}, {364, (m_damper ? 884 : 796) + errorGap}});
    const int width = PageWidth(), margin = 28, full = width - 56;
    Place(EP_TITLE, margin, 20, full, 44);
    Place(EP_SUBTITLE, margin, 76, full, 42);
    Place(EP_SELECTION_SECTION, margin, 138, full, 28);
    Place(EP_SELECTED_LABEL, margin, 182, full, 24);
    Place(EP_SELECTED, margin, 214, full, 36);
    Place(EP_NETWORK_LABEL, margin, 270, full, 24);
    Place(EP_NETWORK, margin, 302, full, 36);
    Place(EP_DATA_SECTION, margin, 378, full, 28);
    const UINT labels[] = {EP_FIRST_LABEL, EP_SECOND_LABEL, EP_THIRD_LABEL, EP_FOURTH_LABEL};
    const UINT fields[] = {EP_FIRST, EP_SECOND, EP_THIRD, EP_FOURTH};
    for (int i = 0; i < (m_damper ? 4 : 2); ++i) {
        Place(labels[i], margin, 422 + i * 88, full, 24);
        Place(fields[i], margin, 454 + i * 88, full, ((m_damper && i < 2) || (!m_damper && i > 0)) ? 240 : 36);
    }
    if (!m_damper) {
        const int column = (full - 12) / 2;
        Place(EP_THIRD_LABEL, margin, 598, column, 24);
        Place(EP_FOURTH_LABEL, margin + column + 12, 598, full - column - 12, 24);
        Place(EP_THIRD, margin, 630, column, 36);
        Place(EP_FOURTH, margin + column + 12, 630, full - column - 12, 36);
    }
    const int elevationY = m_damper ? 774 : 686;
    Place(EP_ELEVATION_LABEL, margin, elevationY, full, 24);
    Place(EP_ELEVATION_HINT, margin, elevationY + 28, full, 24);
    Place(EP_ELEVATION, margin, elevationY + 60, full, 36);
    Place(EP_ELEVATION_ERROR, margin, elevationY + 104, full, 24);
    const int buttonWidth = min(240, full), buttonY = (m_damper ? 912 : 824) + errorGap;
    Place(EP_APPLY, (width - buttonWidth) / 2, buttonY, buttonWidth, 40);
    Place(EP_STATUS, margin, buttonY + 62, full, 60);
    m_contentHeight = (m_damper ? 1060 : 972) + errorGap;
}

int EquipmentPropertiesPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"Selection", EP_SELECTION_SECTION, true);
    Label(L"Properties", EP_DATA_SECTION, true);
    static_cast<UiHeading *>(GetDlgItem(EP_SELECTION_SECTION))->SetNumber(1);
    static_cast<UiHeading *>(GetDlgItem(EP_DATA_SECTION))->SetNumber(2);
    Label(m_damper ? L"Damper properties" : L"Air terminal properties", EP_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(EP_TITLE))->SetPlainTitle();
    Label(m_damper ? L"Adjust details for the selected dampers."
                   : L"Adjust flow and sizes for the selected air terminals.",
          EP_SUBTITLE);
    UiStyle::TextColor(*GetDlgItem(EP_SUBTITLE), UiStyle::GraphiteTechnicalBlueStyle.muted);
    Label(m_damper ? L"Selected dampers:" : L"Selected air terminals:", EP_SELECTED_LABEL);
    Control<CEdit>(L"", ES_READONLY | ES_AUTOHSCROLL, EP_SELECTED);
    Label(L"Network name:", EP_NETWORK_LABEL);
    Control<CEdit>(L"", ES_READONLY | ES_AUTOHSCROLL, EP_NETWORK);
    if (m_damper) {
        Label(L"Damper type:", EP_FIRST_LABEL);
        auto &types = Control<CComboBox>(L"", CBS_DROPDOWNLIST | WS_VSCROLL, EP_FIRST);
        for (auto value : {L"none", L"Volume Control Damper", L"Fire Damper", L"Smoke Damper", L"Fire/Smoke Damper",
                           L"Backdraft Damper"})
            types.AddString(value);
        Label(L"Blade arrangement:", EP_SECOND_LABEL);
        auto &blades = Control<CComboBox>(L"", CBS_DROPDOWNLIST | WS_VSCROLL, EP_SECOND);
        for (auto value : {L"none", L"Opposed Blade", L"Parallel Blade"})
            blades.AddString(value);
        Label(L"Width (mm):", EP_THIRD_LABEL);
        Control<CEdit>(L"", ES_AUTOHSCROLL, EP_THIRD).SetLimitText(8);
        Label(L"Height (mm):", EP_FOURTH_LABEL);
        Control<CEdit>(L"", ES_AUTOHSCROLL, EP_FOURTH).SetLimitText(8);
    } else {
        Label(L"Flow (CFM):", EP_FIRST_LABEL);
        Control<CEdit>(L"", ES_AUTOHSCROLL, EP_FIRST).SetLimitText(16);
        Label(L"Terminal shape", EP_SECOND_LABEL);
        auto &shape = Control<CComboBox>(L"", CBS_DROPDOWNLIST | WS_VSCROLL, EP_SECOND);
        shape.AddString(L"Square");
        shape.SetCurSel(0);
        Label(L"Neck width (mm)", EP_THIRD_LABEL);
        Control<CEdit>(L"", ES_AUTOHSCROLL, EP_THIRD).SetLimitText(8);
        Label(L"Neck height (mm)", EP_FOURTH_LABEL);
        Control<CEdit>(L"", ES_READONLY | ES_AUTOHSCROLL, EP_FOURTH).SetLimitText(8);
    }
    Label(L"Elevation (mm)", EP_ELEVATION_LABEL);
    auto &elevation = static_cast<UiEdit &>(Control<CEdit>(L"", ES_AUTOHSCROLL, EP_ELEVATION));
    elevation.SetLimitText(16);
    elevation.SetPlaceholder(L"Enter elevation");
    Label(m_damper ? damperElevationHint : terminalElevationHint, EP_ELEVATION_HINT);
    UiStyle::TextColor(*GetDlgItem(EP_ELEVATION_HINT), UiStyle::Colors(m_hWnd).muted);
    Label(L"", EP_ELEVATION_ERROR).ShowWindow(SW_HIDE);
    UiStyle::TextColor(*GetDlgItem(EP_ELEVATION_ERROR), UiStyle::Colors(m_hWnd).danger);
    Control<CButton>(L"Apply Changes", BS_PUSHBUTTON, EP_APPLY);
    static_cast<UiButton *>(GetDlgItem(EP_APPLY))->SetPrimary(true);
    Label(emptySelection, EP_STATUS);
    UiStyle::TextColor(*GetDlgItem(EP_STATUS), UiStyle::GraphiteTechnicalBlueStyle.muted);
    m_contentHeight = m_damper ? 1060 : 972;
    m_layoutReady = true;
    Relayout();
    LoadSelection();
    return 0;
}

void EquipmentPropertiesPage::LoadSelection() {
    m_loading = true;
    const auto snapshot = PropertiesSession::Read();
    const auto type = m_damper ? NetworkItemType::Damper : NetworkItemType::AirTerminal;
    const bool active = snapshot && snapshot->selection.type == type;
    m_selection = active ? std::optional{snapshot->selection} : std::nullopt;
    SetDlgItemText(EP_SELECTED, active ? selected_ids(snapshot->selection) : CString());
    SetDlgItemText(EP_NETWORK, active ? CString(snapshot->network_name.c_str()) : CString());
    if (m_damper) {
        set_combo(*this, EP_FIRST, active ? wide(snapshot->metadata.at("damper_type")) : CString());
        set_combo(*this, EP_SECOND, active ? wide(snapshot->metadata.at("blade_arrangement")) : CString());
        SetDlgItemText(EP_THIRD, active ? wide(snapshot->metadata.at("width")) : CString());
        SetDlgItemText(EP_FOURTH, active ? wide(snapshot->metadata.at("height")) : CString());
    } else {
        SetDlgItemText(EP_FIRST, active ? wide(snapshot->metadata.at("flow")) : CString());
        static_cast<CComboBox *>(GetDlgItem(EP_SECOND))->SetCurSel(0);
        const CString neckWidth =
            active && snapshot->metadata.at("width") != "none" ? wide(snapshot->metadata.at("width")) : CString();
        SetDlgItemText(EP_THIRD, neckWidth);
        SetDlgItemText(EP_FOURTH, neckWidth);
    }
    SetDlgItemText(EP_ELEVATION, active ? metadata_text(snapshot->metadata, "elevation") : CString());
    for (UINT id : {EP_FIRST, EP_SECOND, EP_THIRD, EP_ELEVATION, EP_APPLY})
        GetDlgItem(id)->EnableWindow(active);
    GetDlgItem(EP_FOURTH)->EnableWindow(m_damper && active);
    if (!active) {
        SetDlgItemText(EP_ELEVATION_ERROR, L"");
        GetDlgItem(EP_ELEVATION_ERROR)->ShowWindow(SW_HIDE);
        Relayout();
    }
    const bool sequential =
        active && NetworkSession::Current().terminalProperties.Matches(
                      snapshot->selection.network_id, snapshot->selection.type, snapshot->selection.item_ids);
    SetDlgItemText(EP_SUBTITLE, sequential
                                    ? NetworkActions::TerminalPropertiesProgress()
                                    : CString(m_damper ? L"Adjust details for the selected dampers."
                                                       : L"Adjust flow and sizes for the selected air terminals."));
    SetDlgItemText(EP_STATUS, active ? selection_note(snapshot->selection) : CString(emptySelection));
    m_loading = false;
}

BOOL EquipmentPropertiesPage::OnCommand(WPARAM wp, LPARAM lp) {
    if (m_loading)
        return ScrollPage::OnCommand(wp, lp);
    if (!m_damper && LOWORD(wp) == EP_THIRD && HIWORD(wp) == EN_CHANGE) {
        CString width;
        GetDlgItemText(EP_THIRD, width);
        SetDlgItemText(EP_FOURTH, width);
    }
    if (LOWORD(wp) == EP_ELEVATION && HIWORD(wp) == EN_CHANGE && GetDlgItem(EP_ELEVATION_ERROR)) {
        validate_elevation(*this, EP_ELEVATION, EP_ELEVATION_ERROR, !m_damper);
        Relayout();
    }
    if (LOWORD(wp) == EP_APPLY && HIWORD(wp) == BN_CLICKED) {
        if (!m_selection)
            return TRUE;
        if (!validate_elevation(*this, EP_ELEVATION, EP_ELEVATION_ERROR, !m_damper)) {
            Relayout();
            GetDlgItem(EP_ELEVATION)->SetFocus();
            EnsureVisible(GetDlgItem(EP_ELEVATION));
            return TRUE;
        }
        try {
            Metadata changes;
            if (m_damper) {
                changes = {{"damper_type", narrow(text(*this, EP_FIRST))},
                           {"blade_arrangement", narrow(text(*this, EP_SECOND))},
                           {"width", narrow(text(*this, EP_THIRD))},
                           {"height", narrow(text(*this, EP_FOURTH))}};
            } else {
                const CString widthText = text(*this, EP_THIRD);
                wchar_t *end = nullptr;
                const double width = std::wcstod(widthText.GetString(), &end);
                if (end == widthText.GetString() || *end || !std::isfinite(width) || width <= 0 ||
                    std::floor(width) != width)
                    throw std::invalid_argument("Enter a neck width in positive whole millimetres");
                // Square terminals use the existing metadata fields; the face adds
                // the specified 150 mm allowance to each neck dimension.
                CString faceSize;
                faceSize.Format(L"%.0f x %.0f", width + 150., width + 150.);
                const auto neckWidth = narrow(widthText);
                changes = {{"flow", narrow(text(*this, EP_FIRST))},
                           {"width", neckWidth},
                           {"height", neckWidth},
                           {"face_size", narrow(faceSize)}};
            }
            changes["elevation"] = narrow(text(*this, EP_ELEVATION));
            PropertiesSession::Apply(*m_selection, changes);
            SetDlgItemText(EP_STATUS, L"Changes saved to the current network draft.");
        } catch (const std::exception &error) {
            SetDlgItemText(EP_STATUS, CString(error.what()));
        }
        return TRUE;
    }
    return ScrollPage::OnCommand(wp, lp);
}

int PropertiesContent::OnCreate(LPCREATESTRUCT cs) {
    if (CWnd::OnCreate(cs) == -1)
        return -1;
    if (!CreateHeader(L"Properties", L"ELEMENT PROPERTIES", 3700, 3701, 3699))
        return -1;
    if (!m_segments.CreatePage(this, 3801) || !m_terminals.CreatePage(this, 3802) || !m_dampers.CreatePage(this, 3803))
        return -1;
    AttachPages({&m_segments, &m_terminals, &m_dampers}, {L"Segments", L"Air Terminals", L"Dampers"});
    PropertiesSession::Attach(m_hWnd);
    OnPropertiesUpdated(0, 0);
    return 0;
}

void PropertiesContent::OnDestroy() {
    PropertiesSession::Detach(m_hWnd);
    TabbedContent::OnDestroy();
}

LRESULT PropertiesContent::OnPropertiesUpdated(WPARAM, LPARAM) {
    m_segments.LoadSelection();
    m_terminals.LoadSelection();
    m_dampers.LoadSelection();
    if (const auto selected = PropertiesSession::Read()) {
        const auto type = selected->selection.type;
        SelectView(type == NetworkItemType::Segment ? 0 : type == NetworkItemType::AirTerminal ? 1 : 2);
    }
    return 0;
}
BEGIN_MESSAGE_MAP(SegmentPropertiesPage, ScrollPage)
ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(EquipmentPropertiesPage, ScrollPage)
ON_WM_CREATE()
END_MESSAGE_MAP()
BEGIN_MESSAGE_MAP(PropertiesContent, TabbedContent)
ON_WM_CREATE()
ON_WM_DESTROY()
ON_MESSAGE(WM_DSD_PROPERTIES_UPDATED, OnPropertiesUpdated)
END_MESSAGE_MAP()
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakePropertiesPanel() {
    return std::make_unique<ContentPalette<PropertiesContent, 3300, true>>();
}
#endif
