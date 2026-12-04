#include "autocad/ui/panels/Drawing3DGeometryPage.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkSession.h"

BEGIN_MESSAGE_MAP(Drawing3DGeometryPage, ScrollPage)
ON_WM_CREATE()
ON_WM_DESTROY()
ON_MESSAGE(WM_DSD_NETWORK_UPDATED, OnNetworkUpdated)
ON_MESSAGE(NetworkActions::Export3DCompletedMessage, OnExportCompleted)
END_MESSAGE_MAP()

bool Drawing3DGeometryPage::Individual() const { return m_individual; }
void Drawing3DGeometryPage::UpdateScope() {
    CheckRadioButton(D3_ALL_SYSTEMS, D3_INDIVIDUAL, Individual() ? D3_INDIVIDUAL : D3_ALL_SYSTEMS);
    auto *network = static_cast<CComboBox *>(GetDlgItem(D3_NETWORK));
    if (!Individual())
        network->ShowDropDown(FALSE);
    network->ShowWindow(Individual() ? SW_SHOW : SW_HIDE);
    GetDlgItem(D3_NETWORK_LABEL)->ShowWindow(Individual() ? SW_SHOW : SW_HIDE);
    m_presentationReady = false;
    Relayout();
}
void Drawing3DGeometryPage::RefreshNetworks() {
    auto *combo = static_cast<CComboBox *>(GetDlgItem(D3_NETWORK));
    const int row = combo->GetCurSel();
    const auto selected = row >= 0 && static_cast<std::size_t>(row) < m_networks.size()
                              ? m_networks[row]
                              : std::string{};
    combo->ResetContent();
    m_networks.clear();
    for (const auto &[id, record] : DuctUi::Application().registered_networks()) {
        if (!record.consistent())
            continue;
        const int index = combo->AddString(record.network.name.c_str());
        combo->SetItemData(index, m_networks.size());
        m_networks.push_back(id);
    }
    auto it = std::find(m_networks.begin(), m_networks.end(), selected);
    combo->SetCurSel(m_networks.empty()       ? -1
                     : it == m_networks.end() ? 0
                                              : static_cast<int>(it - m_networks.begin()));
}
void Drawing3DGeometryPage::Ready() {
    const bool content = IsDlgButtonChecked(D3_DUCTS) == BST_CHECKED ||
                         IsDlgButtonChecked(D3_FITTINGS) == BST_CHECKED ||
                         IsDlgButtonChecked(D3_TERMINALS) == BST_CHECKED;
    const bool valid =
        content && !m_networks.empty() && !NetworkSession::Current().busy && !m_exporting;
    GetDlgItem(D3_GENERATE)->EnableWindow(valid);
    SetDlgItemText(D3_STATUS, valid ? L"Ready" : L"Not ready");
    SetDlgItemText(D3_STATUS_DETAIL,
                   m_networks.empty() ? L"Register a consistent network before exporting."
                   : !content         ? L"Select at least one model content option."
                              : L"Export creates a new drawing; the source drawing is retained.");
    UiStyle::TextColor(*GetDlgItem(D3_STATUS),
                       valid ? UiStyle::Colors(m_hWnd).success : UiStyle::Colors(m_hWnd).amber);
    GetDlgItem(D3_STATUS)->Invalidate(FALSE);
}
void Drawing3DGeometryPage::Generate() {
    if (m_exporting)
        return;
    NetworkActions::Geometry3DRequest request;
    request.content = {IsDlgButtonChecked(D3_DUCTS) == BST_CHECKED,
                       IsDlgButtonChecked(D3_FITTINGS) == BST_CHECKED,
                       IsDlgButtonChecked(D3_TERMINALS) == BST_CHECKED};
    if (!request.content.any() || m_networks.empty()) {
        Ready();
        return;
    }
    if (Individual()) {
        const int row = static_cast<CComboBox *>(GetDlgItem(D3_NETWORK))->GetCurSel();
        if (row < 0 || static_cast<std::size_t>(row) >= m_networks.size()) {
            Ready();
            return;
        }
        request.network_ids.push_back(m_networks[row]);
    } else
        request.network_ids = m_networks;
    try {
        m_exporting = true;
        if (!NetworkActions::RequestGeometry3D(request, m_hWnd))
            throw std::runtime_error("Could not start 3D export. Finish the current "
                                     "command and try again.");
        if (!m_exporting)
            return; // A synchronous host may already have completed the request.
        GetDlgItem(D3_GENERATE)->EnableWindow(FALSE);
        SetDlgItemText(D3_STATUS, L"Generating 3D model...");
        SetDlgItemText(D3_STATUS_DETAIL,
                       L"Preparing all selected networks before opening the new drawing.");
    } catch (const std::exception &error) {
        NetworkActions::Geometry3DCompletion completion{false, CString(error.what())};
        OnExportCompleted(0, reinterpret_cast<LPARAM>(&completion));
    }
}
void Drawing3DGeometryPage::OnDestroy() {
    NetworkSession::Detach(m_hWnd);
    ScrollPage::OnDestroy();
}
LRESULT Drawing3DGeometryPage::OnNetworkUpdated(WPARAM, LPARAM) {
    RefreshNetworks();
    Ready();
    return 0;
}
LRESULT Drawing3DGeometryPage::OnExportCompleted(WPARAM, LPARAM parameter) {
    const auto &result = *reinterpret_cast<const NetworkActions::Geometry3DCompletion *>(parameter);
    m_exporting = false;
    Ready();
    SetDlgItemText(D3_STATUS, result.success ? L"3D export complete" : L"3D export failed");
    SetDlgItemText(D3_STATUS_DETAIL, result.message);
    UiStyle::TextColor(*GetDlgItem(D3_STATUS), result.success ? UiStyle::Colors(m_hWnd).success
                                                              : UiStyle::Colors(m_hWnd).amber);
    GetDlgItem(D3_STATUS)->Invalidate(FALSE);
    EnsureVisible(GetDlgItem(D3_STATUS_DETAIL));
    return 0;
}
void Drawing3DGeometryPage::LayoutContent() {
    const int full = PageWidth() - 56, scopeEnd = Individual() ? 350 : 260;
    const int contentTop = scopeEnd + 12, contentEnd = contentTop + 230;
    const int action = contentEnd + 32, status = action + 62;
    Sections({{120, scopeEnd}, {contentTop, contentEnd}, {status, status + 112}});
    Place(D3_TITLE, 28, 20, full, 44);
    Place(D3_SUBTITLE, 28, 76, full, 32);
    Place(D3_SCOPE_SECTION, 28, 134, full, 28);
    Place(D3_ALL_SYSTEMS, 28, 174, full, 30);
    Place(D3_INDIVIDUAL, 28, 214, full, 30);
    if (Individual()) {
        Place(D3_NETWORK_LABEL, 28, 260, full, 24);
        Place(D3_NETWORK, 28, 292, full, 240);
    }
    Place(D3_CONTENT_SECTION, 28, contentTop + 12, full, 28);
    const UINT options[] = {D3_DUCTS, D3_FITTINGS, D3_TERMINALS, D3_DAMPERS};
    for (int i = 0; i < 4; ++i)
        Place(options[i], 28, contentTop + 56 + i * 40, full, 28);
    const int buttonWidth = min(full, 280);
    Place(D3_GENERATE, 28 + (full - buttonWidth) / 2, action, buttonWidth, 38);
    Place(D3_STATUS, 28, status + 14, full, 26);
    Place(D3_STATUS_DETAIL, 28, status + 52, full, 48);
    m_contentHeight = status + 144;
}
int Drawing3DGeometryPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    Label(L"3D Geometry", D3_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(D3_TITLE))->SetPlainTitle();
    Label(L"Generate detailed 3D duct models", D3_SUBTITLE);
    Label(L"Model scope", D3_SCOPE_SECTION, true);
    static_cast<UiHeading *>(GetDlgItem(D3_SCOPE_SECTION))->SetNumber(1);
    Control<CButton>(L"All Systems", BS_AUTORADIOBUTTON | WS_GROUP, D3_ALL_SYSTEMS);
    Control<CButton>(L"Individual System", BS_AUTORADIOBUTTON, D3_INDIVIDUAL);
    Label(L"Select Network", D3_NETWORK_LABEL);
    auto &networks = Control<CComboBox>(L"", CBS_DROPDOWNLIST | WS_VSCROLL, D3_NETWORK);
    (void)networks;
    Label(L"Model content", D3_CONTENT_SECTION, true);
    static_cast<UiHeading *>(GetDlgItem(D3_CONTENT_SECTION))->SetNumber(2);
    const UINT options[] = {D3_DUCTS, D3_FITTINGS, D3_TERMINALS, D3_DAMPERS};
    const wchar_t *names[] = {L"Ducts", L"Fittings", L"Air Terminals",
                              L"Dampers (not yet supported)"};
    for (std::size_t i = 0; i < 4; ++i)
        Control<CButton>(names[i], BS_AUTOCHECKBOX | (i == 0 ? WS_GROUP : 0), options[i])
            .SetCheck(i < 3 ? BST_CHECKED : BST_UNCHECKED);
    GetDlgItem(D3_DAMPERS)->EnableWindow(FALSE);
    auto &generate = Control<CButton>(L"Generate 3D Model", BS_PUSHBUTTON, D3_GENERATE);
    static_cast<UiButton &>(generate).SetRole(UiStyle::ButtonRole::Generation);
    Label(L"", D3_STATUS);
    GetDlgItem(D3_STATUS)->ModifyStyle(0, SS_CENTERIMAGE);
    GetDlgItem(D3_STATUS)->SetFont(&m_buttonFont);
    Label(L"", D3_STATUS_DETAIL);
    CheckRadioButton(D3_ALL_SYSTEMS, D3_INDIVIDUAL, D3_ALL_SYSTEMS);
    NetworkSession::Attach(m_hWnd);
    RefreshNetworks();
    UpdateScope();
    Ready();
    m_layoutReady = true;
    Relayout();
    return 0;
}
BOOL Drawing3DGeometryPage::OnCommand(WPARAM wp, LPARAM lp) {
    const UINT id = LOWORD(wp), code = HIWORD(wp);
    if (code == BN_CLICKED && (id == D3_ALL_SYSTEMS || id == D3_INDIVIDUAL)) {
        m_individual = id == D3_INDIVIDUAL;
        UpdateScope();
        Ready();
        return TRUE;
    }
    if (id == D3_NETWORK && code == CBN_SELCHANGE) {
        Ready();
        return TRUE;
    }
    if (code == BN_CLICKED && id >= D3_DUCTS && id <= D3_DAMPERS) {
        Ready();
        return TRUE;
    }
    if (code == BN_CLICKED && id == D3_GENERATE) {
        Generate();
        return TRUE;
    }
    return ScrollPage::OnCommand(wp, lp);
}
