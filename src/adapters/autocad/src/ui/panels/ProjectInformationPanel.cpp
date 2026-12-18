#include "autocad/ui/panels/ProjectInformationPanel.h"
#include <exception>
#ifndef DUCT_UI_NATIVE_TESTS
#include "autocad/ui/PalettePage.h"
#endif

BEGIN_MESSAGE_MAP(ProjectInformationPage, ScrollPage)
ON_WM_CREATE()
ON_WM_DESTROY()
ON_MESSAGE(WM_DSD_NETWORK_UPDATED, OnNetworkUpdated)
ON_MESSAGE(WM_DSD_LEVEL_AREA_CHANGED, OnAreaChanged)
ON_WM_CTLCOLOR()
ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

namespace {
constexpr UINT RowStride = 8;

CString Elevation(double value) {
    CString text;
    text.Format(L"%.12g", value);
    return text;
}
} // namespace

void ProjectInformationPage::ApplyEditingState() {
    const bool editing = ProjectInfo::Editing(), busy = ProjectInfo::Editor().busy;
    for (size_t i = 0; i < ProjectInfo::Count; ++i) {
        auto *edit = static_cast<CEdit *>(GetDlgItem(PI_FIELD_FIRST + static_cast<UINT>(i)));
        edit->SetReadOnly(editing ? FALSE : TRUE);
        edit->Invalidate(FALSE);
    }
    SetDlgItemText(PI_SAVE, editing ? L"Save" : L"Modify");
    GetDlgItem(PI_CANCEL)->ShowWindow(editing ? SW_SHOW : SW_HIDE);
    GetDlgItem(PI_CANCEL)->EnableWindow(!busy);
    GetDlgItem(PI_SAVE)->EnableWindow(!busy);
    if (!editing)
        SetDlgItemText(PI_NOTICE, L"Project information saved in this drawing. Click Modify to edit.");
    else if (ProjectInfo::Draft() != ProjectInfo::Saved() || ProjectInfo::Levels() != ProjectInfo::SavedLevels())
        SetDlgItemText(PI_NOTICE, L"Unsaved changes. Click Save to save project information and levels.");
    else
        SetDlgItemText(PI_NOTICE, L"Edit project information and click Save. Project detail fields are optional.");
}

HBRUSH ProjectInformationPage::OnCtlColor(CDC *dc, CWnd *window, UINT kind) {
    HBRUSH brush = ScrollPage::OnCtlColor(dc, window, kind);
    if (window && window->GetDlgCtrlID() >= PI_FIELD_FIRST && window->GetDlgCtrlID() <= PI_FIELD_LAST)
        dc->SetTextColor(ProjectInfo::Editing() ? UiStyle::Colors(m_hWnd).bright : UiStyle::Colors(m_hWnd).muted);
    if (window && window->GetDlgCtrlID() >= PI_LEVEL_FIRST &&
        window->GetDlgCtrlID() < PI_LEVEL_FIRST + static_cast<UINT>(m_rowCount) * RowStride) {
        dc->SetBkColor(UiStyle::Colors(m_hWnd).elevated);
        return static_cast<HBRUSH>(m_levelSurface.GetSafeHandle());
    }
    return brush;
}

BOOL ProjectInformationPage::OnEraseBkgnd(CDC *dc) {
    ScrollPage::OnEraseBkgnd(dc);
    for (const auto &card : m_levelCards) {
        CRect rect(Px(card.left), Px(LayoutY(card.top)) - m_scroll, Px(card.right),
                   Px(LayoutY(card.bottom)) - m_scroll);
        const auto &colors = UiStyle::Colors(m_hWnd);
        UiStyle::Rounded(*dc, rect, colors.elevated, colors.border, Px(8));
    }
    return TRUE;
}

void ProjectInformationPage::CreateLevelControls() {
    Label(L"Building levels", PI_LEVELS_SECTION, true);
    static_cast<UiHeading *>(GetDlgItem(PI_LEVELS_SECTION))->SetNumber(5);
    Label(L"Define building levels, elevations, and their corresponding drawing areas.", PI_LEVELS_DESCRIPTION);
    Label(L"No building levels registered.", PI_LEVEL_EMPTY);
    Control<CButton>(L"+ Add Level", BS_PUSHBUTTON, PI_ADD_LEVEL);
    Label(L"Add level", PI_LEVEL_FORM_TITLE).SetFont(&m_buttonFont);
    Label(L"Level Name", PI_LEVEL_NAME_LABEL);
    Control<CEdit>(L"", ES_AUTOHSCROLL, PI_LEVEL_NAME).SetLimitText(200);
    Label(L"Elevation (mm)", PI_LEVEL_ELEVATION_LABEL);
    Control<CEdit>(L"", ES_AUTOHSCROLL, PI_LEVEL_ELEVATION).SetLimitText(30);
    Label(L"Level area", PI_LEVEL_AREA_LABEL);
    Label(L"No area selected", PI_LEVEL_AREA_STATUS);
    Control<CButton>(L"Pick Area", BS_PUSHBUTTON, PI_PICK_AREA);
    auto &save = static_cast<UiButton &>(Control<CButton>(L"Save Level", BS_PUSHBUTTON, PI_SAVE_LEVEL));
    save.SetPrimary(true);
    Control<CButton>(L"Cancel", BS_PUSHBUTTON, PI_CANCEL_LEVEL);
    Label(L"", PI_LEVEL_MESSAGE);
    UiStyle::TextColor(*GetDlgItem(PI_LEVEL_MESSAGE), UiStyle::Colors(m_hWnd).amber);
}

void ProjectInformationPage::UpdateLevelRows() {
    const auto &levels = ProjectInfo::Levels();
    while (m_rowCount < levels.size()) {
        const UINT id = PI_LEVEL_FIRST + static_cast<UINT>(m_rowCount) * RowStride;
        auto &header = static_cast<UiButton &>(Control<CButton>(L"", BS_PUSHBUTTON | BS_LEFT, id));
        header.SetDisclosure();
        Label(L"Elevation", id + 1);
        Label(L"", id + 2).ModifyStyle(SS_LEFT, SS_RIGHT | SS_CENTERIMAGE);
        Label(L"Area", id + 3);
        Label(L"", id + 4).ModifyStyle(SS_LEFT, SS_RIGHT | SS_CENTERIMAGE);
        Control<CButton>(L"Edit Level", BS_PUSHBUTTON, id + 5);
        auto &remove = static_cast<UiButton &>(Control<CButton>(L"Delete Level", BS_PUSHBUTTON, id + 6));
        remove.SetIcon(UiButton::Icon::Delete);
        remove.SetRole(UiStyle::ButtonRole::Removal);
        for (UINT offset = 0; offset < 7; ++offset)
            UiStyle::SetVisualStyle(*GetDlgItem(id + offset), m_levelStyle);
        ++m_rowCount;
    }
    for (size_t i = 0; i < m_rowCount; ++i) {
        const UINT id = PI_LEVEL_FIRST + static_cast<UINT>(i) * RowStride;
        const bool exists = i < levels.size();
        for (UINT offset = 0; offset < 7; ++offset)
            GetDlgItem(id + offset)->ShowWindow(exists ? SW_SHOW : SW_HIDE);
        if (!exists)
            continue;
        const auto &level = levels[i];
        const bool expanded = m_expanded.contains(level.record.id);
        SetDlgItemText(id, CString(expanded ? L"\x25BC  " : L"\x25B6  ") + level.record.name.c_str());
        SetDlgItemText(id + 2, Elevation(level.record.elevation_mm) + L" mm");
        const bool defined = level.rectangle || !level.record.boundary_handle.empty();
        SetDlgItemText(id + 4, defined ? L"Defined" : L"Not Defined");
        UiStyle::TextColor(*GetDlgItem(id + 4),
                           defined ? UiStyle::Colors(m_hWnd).success : UiStyle::Colors(m_hWnd).muted);
        const bool editable = expanded && ProjectInfo::Editing();
        GetDlgItem(id + 5)->ShowWindow(editable ? SW_SHOW : SW_HIDE);
        GetDlgItem(id + 6)->ShowWindow(editable ? SW_SHOW : SW_HIDE);
        for (UINT offset : {0u, 5u, 6u})
            GetDlgItem(id + offset)->EnableWindow(!ProjectInfo::Editor().busy);
    }
}

void ProjectInformationPage::RefreshLevels(bool loadEditor) {
    m_loading = true;
    UpdateLevelRows();
    ApplyEditingState();
    auto &editor = ProjectInfo::Editor();
    const bool editing = ProjectInfo::Editing(), form = editing && editor.level.has_value();
    const UINT ids[] = {PI_LEVEL_FORM_TITLE, PI_LEVEL_NAME_LABEL, PI_LEVEL_NAME,        PI_LEVEL_ELEVATION_LABEL,
                        PI_LEVEL_ELEVATION,  PI_LEVEL_AREA_LABEL, PI_LEVEL_AREA_STATUS, PI_PICK_AREA,
                        PI_SAVE_LEVEL,       PI_CANCEL_LEVEL,     PI_LEVEL_MESSAGE};
    for (auto id : ids) {
        GetDlgItem(id)->ShowWindow(form ? SW_SHOW : SW_HIDE);
        GetDlgItem(id)->EnableWindow(!editor.busy);
    }
    GetDlgItem(PI_ADD_LEVEL)->ShowWindow(editing && !form ? SW_SHOW : SW_HIDE);
    GetDlgItem(PI_LEVEL_EMPTY)->ShowWindow(ProjectInfo::Levels().empty() && !form ? SW_SHOW : SW_HIDE);
    SetDlgItemText(PI_LEVEL_EMPTY, editing ? L"No building levels registered.\nClick + Add Level to register a level."
                                           : L"No building levels registered.\nClick Modify to add building levels.");
    if (form) {
        SetDlgItemText(PI_LEVEL_FORM_TITLE, editor.adding ? L"Add level" : L"Edit level");
        if (loadEditor) {
            SetDlgItemText(PI_LEVEL_NAME, editor.level->record.name.c_str());
            SetDlgItemText(PI_LEVEL_ELEVATION, editor.elevation);
        }
        const bool defined = editor.level->rectangle || !editor.level->record.boundary_handle.empty();
        SetDlgItemText(PI_LEVEL_AREA_STATUS, editor.busy ? L"Select an area in the drawing..."
                                                         : (defined ? L"Area Defined" : L"No area selected"));
        SetDlgItemText(PI_PICK_AREA, defined ? L"Replace Area" : L"Pick Area");
        SetDlgItemText(PI_LEVEL_MESSAGE, editor.message);
        UiStyle::TextColor(*GetDlgItem(PI_LEVEL_AREA_STATUS),
                           defined ? UiStyle::Colors(m_hWnd).success : UiStyle::Colors(m_hWnd).muted);
    }
    m_loading = false;
    m_presentationReady = false;
    Relayout();
}

void ProjectInformationPage::LayoutContent() {
    const int margin = 28, full = PageWidth() - 56;
    int y = 1300; // Content starts below the section heading and description.
    m_levelCards.clear();

    struct Row {
        UINT id;
        int y, height;
    };

    std::vector<Row> rows;
    for (size_t i = 0; i < ProjectInfo::Levels().size(); ++i) {
        const auto &level = ProjectInfo::Levels()[i];
        const int height = m_expanded.contains(level.record.id) && ProjectInfo::Editing() ? 170 : 120;
        rows.push_back({PI_LEVEL_FIRST + static_cast<UINT>(i) * RowStride, y, height});
        m_levelCards.emplace_back(28, y, PageWidth() - 28, y + height);
        y += height + 12;
    }
    const bool form = ProjectInfo::Editing() && ProjectInfo::Editor().level.has_value();
    const int emptyY = y;
    if (ProjectInfo::Levels().empty() && !form)
        y += 60;
    const int formY = y;
    if (form)
        y += 408;
    else if (ProjectInfo::Editing())
        y += 48;
    const int sectionEnd = y + 16;
    Sections({{124, 460}, {480, 616}, {636, 840}, {860, 1176}, {1196, sectionEnd}});
    Place(PI_EYEBROW, margin, 18, full, 16);
    Place(PI_TITLE, margin, 44, full, 30);
    Place(PI_SUBTITLE, margin, 84, full, 28);
    Place(PI_PROJECT_SECTION, margin, 138, full, 28);
    Place(PI_CLIENT_SECTION, margin, 494, full, 28);
    Place(PI_ORGANIZATION_SECTION, margin, 650, full, 28);
    Place(PI_DRAWING_SECTION, margin, 874, full, 28);
    const int positions[] = {184, 252, 320, 388, 540, 696, 764, 0, 920, 988, 1056};
    for (size_t i = 0; i < ProjectInfo::Count; ++i) {
        if (i == ProjectInfo::LevelName)
            continue;
        Place(PI_LABEL_FIRST + static_cast<UINT>(i), margin, positions[i], full, 18);
        Place(PI_FIELD_FIRST + static_cast<UINT>(i), margin, positions[i] + 24, full,
              i == ProjectInfo::AdditionalInformation ? 80 : 36);
    }
    Place(PI_LEVELS_SECTION, margin, 1210, full, 28);
    // Description may wrap at a narrow palette width.
    Place(PI_LEVELS_DESCRIPTION, margin, 1248, full, 40);
    for (const auto &row : rows) {
        const int top = row.y;
        const UINT id = row.id;
        Place(id, 40, top + 10, full - 24, 32);
        Place(id + 1, 44, top + 48, full / 2, 24);
        Place(id + 2, 28 + full / 2, top + 48, full / 2 - 16, 24);
        Place(id + 3, 44, top + 80, full / 2, 24);
        Place(id + 4, 28 + full / 2, top + 80, full / 2 - 16, 24);
        Place(id + 5, 44, top + 124, 140, 32);
        Place(id + 6, PageWidth() - 76, top + 124, 32, 32);
    }
    Place(PI_LEVEL_EMPTY, margin, emptyY, full, 44);
    Place(PI_ADD_LEVEL, (PageWidth() - min(240, full)) / 2, formY, min(240, full), 36);
    if (form) {
        const int top = formY;
        Place(PI_LEVEL_FORM_TITLE, margin, top, full, 24);
        Place(PI_LEVEL_NAME_LABEL, margin, top + 38, full, 18);
        Place(PI_LEVEL_NAME, margin, top + 62, full, 36);
        Place(PI_LEVEL_ELEVATION_LABEL, margin, top + 112, full, 18);
        Place(PI_LEVEL_ELEVATION, margin, top + 136, full, 36);
        Place(PI_LEVEL_AREA_LABEL, margin, top + 186, full, 20);
        Place(PI_LEVEL_AREA_STATUS, margin, top + 220, full, 26);
        Place(PI_PICK_AREA, margin, top + 258, full, 36);
        Place(PI_SAVE_LEVEL, margin, top + 310, (full - 12) / 2, 36);
        Place(PI_CANCEL_LEVEL, margin + (full + 12) / 2, top + 310, (full - 12) / 2, 36);
        Place(PI_LEVEL_MESSAGE, margin, top + 358, full, 44);
    }
    const int bottom = sectionEnd, buttonWidth = min(240, full);
    if (ProjectInfo::Editing()) {
        const int width = min(180, (full - 12) / 2);
        Place(PI_SAVE, (PageWidth() - width * 2 - 12) / 2, bottom + 28, width, 40);
        Place(PI_CANCEL, (PageWidth() + 12) / 2, bottom + 28, width, 40);
    } else
        Place(PI_SAVE, (PageWidth() - buttonWidth) / 2, bottom + 28, buttonWidth, 40);
    Place(PI_NOTICE, margin, bottom + 86, full, 54);
    m_contentHeight = bottom + 164;
}

int ProjectInformationPage::OnCreate(LPCREATESTRUCT cs) {
    UiStyle::SetVisualStyle(*this, UiStyle::GraphiteTechnicalBlueStyle);
    if (ScrollPage::OnCreate(cs) == -1)
        return -1;
    ReferenceTypography();
    m_levelStyle = UiStyle::Colors(m_hWnd);
    m_levelStyle.background = m_levelStyle.section = m_levelStyle.card = m_levelStyle.elevated;
    m_levelSurface.CreateSolidBrush(m_levelStyle.elevated);
    m_caption.CreateFont(-Px(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, Fonts::Face(FW_NORMAL));
    m_kicker.CreateFont(-Px(10), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, Fonts::Face(FW_MEDIUM));
    auto &kicker = Label(L"DRAWING PROPERTIES", PI_EYEBROW, true);
    kicker.SetFont(&m_kicker);
    static_cast<UiHeading *>(&kicker)->SetEyebrow();
    Label(L"Project information", PI_TITLE, true).SetFont(&m_title);
    static_cast<UiHeading *>(GetDlgItem(PI_TITLE))->SetPlainTitle();
    Label(L"Project, client, organization and drawing details.", PI_SUBTITLE);
    const UINT headings[] = {PI_PROJECT_SECTION, PI_CLIENT_SECTION, PI_ORGANIZATION_SECTION, PI_DRAWING_SECTION};
    const wchar_t *names[] = {L"Project details", L"Client information", L"Organization information",
                              L"Drawing information"};
    for (int i = 0; i < 4; ++i) {
        Label(names[i], headings[i], true);
        static_cast<UiHeading *>(GetDlgItem(headings[i]))->SetNumber(i + 1);
    }
    for (size_t i = 0; i < ProjectInfo::Count; ++i) {
        Label(ProjectInfo::Labels[i], PI_LABEL_FIRST + static_cast<UINT>(i));
        const bool notes = i == ProjectInfo::AdditionalInformation;
        auto &edit = Control<CEdit>(L"", notes ? (ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN) : ES_AUTOHSCROLL,
                                    PI_FIELD_FIRST + static_cast<UINT>(i));
        edit.SetLimitText(notes ? 4000 : (i == ProjectInfo::ProjectAddress ? 512 : 200));
        edit.SetWindowText(ProjectInfo::Draft()[i]);
        if (!notes)
            static_cast<UiEdit *>(&edit)->SetPlaceholder(ProjectInfo::Placeholders[i]);
        // Retain legacy metadata without exposing a second level-name input.
        if (i == ProjectInfo::LevelName) {
            edit.ShowWindow(SW_HIDE);
            GetDlgItem(PI_LABEL_FIRST + static_cast<UINT>(i))->ShowWindow(SW_HIDE);
        }
    }
    Control<CButton>(L"Save", BS_PUSHBUTTON, PI_SAVE);
    static_cast<UiButton *>(GetDlgItem(PI_SAVE))->SetPrimary(true);
    Control<CButton>(L"Cancel", BS_PUSHBUTTON, PI_CANCEL);
    Label(L"", PI_NOTICE).SetFont(&m_caption);
    CreateLevelControls();
    RefreshLevels(true);
    NetworkSession::Attach(GetSafeHwnd());
    m_loading = false;
    m_layoutReady = true;
    Relayout();
    return 0;
}

void ProjectInformationPage::OnDestroy() {
    NetworkSession::Detach(GetSafeHwnd());
    ScrollPage::OnDestroy();
}

LRESULT ProjectInformationPage::OnNetworkUpdated(WPARAM changed, LPARAM) {
    if (!changed)
        return 0;
    m_loading = true;
    for (size_t i = 0; i < ProjectInfo::Count; ++i)
        SetDlgItemText(PI_FIELD_FIRST + static_cast<UINT>(i), ProjectInfo::Draft()[i]);
    m_expanded.clear();
    RefreshLevels(true);
    return 0;
}

LRESULT ProjectInformationPage::OnAreaChanged(WPARAM, LPARAM) {
    RefreshLevels(false);
    return 0;
}

void ProjectInformationPage::ShowLevelEditor(const std::string &id) {
    if (!ProjectInfo::Editing() || ProjectInfo::Editor().busy)
        return;
    if (ProjectInfo::Editor().level) {
        SetDlgItemText(PI_LEVEL_MESSAGE, L"Save or cancel this level before opening another.");
        EnsureVisible(GetDlgItem(PI_LEVEL_NAME));
        return;
    }
    ProjectInfo::BeginLevel(id);
    RefreshLevels(true);
    GetDlgItem(PI_LEVEL_NAME)->SetFocus();
    EnsureVisible(GetDlgItem(PI_LEVEL_NAME));
}

void ProjectInformationPage::SaveLevelEditor() {
    CString name, elevation;
    GetDlgItemText(PI_LEVEL_NAME, name);
    GetDlgItemText(PI_LEVEL_ELEVATION, elevation);
    try {
        ProjectInfo::SaveLevel(name, elevation);
        RefreshLevels();
    } catch (const std::exception &error) {
        SetDlgItemText(PI_LEVEL_MESSAGE, CString(error.what()));
        EnsureVisible(GetDlgItem(PI_LEVEL_MESSAGE));
    }
}

void ProjectInformationPage::DeleteLevel(std::size_t index) {
    if (!ProjectInfo::Editing() || index >= ProjectInfo::Levels().size() || ProjectInfo::Editor().busy)
        return;
    const auto id = ProjectInfo::Levels()[index].record.id;
    const auto warning = ProjectInfo::LevelDeletionWarning(id);
    if (!warning.empty()) {
        MessageBox((L"This level cannot be deleted.\n" + warning).c_str(), L"Building level in use",
                   MB_OK | MB_ICONWARNING);
        return;
    }
    if (MessageBox(L"Delete this building level? Its drawing boundary will be retained.\nThe change takes effect when "
                   L"project information is saved.",
                   L"Delete building level", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    ProjectInfo::DeleteLevel(id);
    RefreshLevels();
}

BOOL ProjectInformationPage::OnCommand(WPARAM wp, LPARAM lp) {
    const UINT id = LOWORD(wp), code = HIWORD(wp);
    if (!m_loading && ProjectInfo::Editing() && code == EN_CHANGE && id >= PI_FIELD_FIRST && id <= PI_FIELD_LAST) {
        GetDlgItemText(id, ProjectInfo::Draft()[id - PI_FIELD_FIRST]);
        SetDlgItemText(PI_NOTICE, L"Unsaved changes. Click Save to save project information.");
        return TRUE;
    }
    if (!m_loading && code == EN_CHANGE && ProjectInfo::Editor().level &&
        (id == PI_LEVEL_NAME || id == PI_LEVEL_ELEVATION)) {
        if (id == PI_LEVEL_NAME) {
            CString text;
            GetDlgItemText(id, text);
            ProjectInfo::Editor().level->record.name = text.GetString();
        } else
            GetDlgItemText(id, ProjectInfo::Editor().elevation);
        return TRUE;
    }
    if (code != BN_CLICKED)
        return ScrollPage::OnCommand(wp, lp);
    try {
        if (id == PI_ADD_LEVEL) {
            ShowLevelEditor();
            return TRUE;
        }
        if (id == PI_SAVE_LEVEL) {
            SaveLevelEditor();
            return TRUE;
        }
        if (id == PI_CANCEL_LEVEL) {
            if (!ProjectInfo::Editor().busy) {
                ProjectInfo::CancelLevel();
                RefreshLevels();
            }
            return TRUE;
        }
        if (id == PI_PICK_AREA) {
            ProjectInfo::PickArea(m_hWnd);
            RefreshLevels(false);
            return TRUE;
        }
        if (id == PI_CANCEL) {
            if (!ProjectInfo::Editor().busy) {
                ProjectInfo::CancelChanges();
                OnNetworkUpdated(TRUE, 0);
            }
            return TRUE;
        }
        if (id >= PI_LEVEL_FIRST && id < PI_LEVEL_FIRST + m_rowCount * RowStride) {
            const auto index = (id - PI_LEVEL_FIRST) / RowStride, action = (id - PI_LEVEL_FIRST) % RowStride;
            if (index >= ProjectInfo::Levels().size())
                return TRUE;
            const auto &level = ProjectInfo::Levels()[index];
            if (action == 0) {
                if (m_expanded.contains(level.record.id))
                    m_expanded.erase(level.record.id);
                else
                    m_expanded.insert(level.record.id);
                RefreshLevels();
            } else if (action == 5)
                ShowLevelEditor(level.record.id);
            else if (action == 6)
                DeleteLevel(index);
            return TRUE;
        }
        if (id == PI_SAVE) {
            if (!ProjectInfo::Editing()) {
                ProjectInfo::Editing() = true;
                RefreshLevels();
                return TRUE;
            }
            if (ProjectInfo::Editor().busy)
                return TRUE;
            for (size_t i = 0; i < ProjectInfo::Count; ++i)
                GetDlgItemText(PI_FIELD_FIRST + static_cast<UINT>(i), ProjectInfo::Draft()[i]);
            ProjectInfo::RegisterProjectInformation();
            RefreshLevels();
            return TRUE;
        }
    } catch (CException *error) {
        error->Delete();
        SetDlgItemText(PI_NOTICE, L"Project information could not be saved. Please try again.");
    } catch (const std::exception &error) {
        SetDlgItemText(PI_NOTICE, CString(error.what()));
        EnsureVisible(GetDlgItem(PI_NOTICE));
    }
    return ScrollPage::OnCommand(wp, lp);
}
#ifndef DUCT_UI_NATIVE_TESTS
std::unique_ptr<CAdUiPalette> MakeProjectInformationPanel() {
    return std::make_unique<ContentPalette<ProjectInformationPage, 5600, false>>();
}
#endif
void ResetProjectInformationState() {
    ProjectInfo::Reset();
}
