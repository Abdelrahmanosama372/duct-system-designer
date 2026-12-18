#pragma once
#include "autocad/ui/layout/ScrollPage.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkSession.h"
#include <algorithm>
#include <array>
#include <set>

// Reports share the application palette without duplicating color definitions.
namespace ReportUi {
inline const UiStyle::VisualStyle &Style = UiStyle::GraphiteTechnicalBlueStyle;
}

// Retained report wizard choices; only the four system reports are available.
namespace ReportSession {
inline constexpr const wchar_t *SystemSheets[] = {L"Duct Weight Sheet", L"Fitting Weight Sheet",
                                                  L"Pressure Loss Report - Format 1",
                                                  L"Pressure Loss Report - Format 2", L"Bill of Quantities (BOQ)"};
inline constexpr const wchar_t *SummarySheets[] = {L"Combined BOQ", L"Duct Weight Summary", L"Fitting Weight Summary",
                                                   L"Pressure Loss Summary"};
inline std::array<bool, 5> systemSheets = {true, true, true, false, false};
inline std::array<bool, 4> summarySheets = {false, false, false, false};
inline bool allSystems = true, separateWorkbooks = false, selectedSystemsInitialized = false;
inline std::set<int> selectedSystems;
inline CString outputFolder;

inline int SystemCount() {
    return static_cast<int>(std::count(systemSheets.begin(), systemSheets.begin() + 4, true));
}

inline int SummaryCount() {
    return static_cast<int>(std::count(summarySheets.begin(), summarySheets.end(), true));
}

inline bool Eligible(int id) {
    const auto &records = DuctUi::Application().registered_networks();
    const auto found = records.find(dsd::application::network_item_id("NET", id));
    return found != records.end();
}

inline int SelectedSystemCount() {
    return static_cast<int>(
        std::count_if(NetworkSession::Drafts().begin(), NetworkSession::Drafts().end(), [](const auto &system) {
            return Eligible(system.id) && (allSystems || selectedSystems.contains(system.id));
        }));
}

inline void InitializeSystems() {
    if (selectedSystemsInitialized)
        return;
    for (const auto &system : NetworkSession::Drafts())
        selectedSystems.insert(system.id);
    selectedSystemsInitialized = true;
}

} // namespace ReportSession

inline constexpr UINT WM_DSD_REPORT_STEP = WM_APP + 97;

enum ReportsControl : UINT {
    RC_SYSTEM_TITLE = 4100,
    RC_SYSTEM_SUBTITLE,
    RC_ALL_SYSTEMS,
    RC_SELECTED_SYSTEMS,
    RC_SELECTED_COUNT,
    RC_SYSTEM_EMPTY,
    RC_SYSTEM_FIRST = 4120,
    RC_SYSTEM_LAST = 4124,
    RC_SYSTEM_STATUS = 4141,
    RC_SUMMARY_FIRST = 4320,
    RC_SUMMARY_LAST = 4323,
    RC_EXPORT_TITLE = 4400,
    RC_EXPORT_SUBTITLE,
    RC_FOLDER_HEADING,
    RC_FOLDER,
    RC_BROWSE,
    RC_ORGANIZATION_HEADING,
    RC_ONE_WORKBOOK,
    RC_SEPARATE_WORKBOOKS,
    RC_EXPORT_SUMMARY_HEADING,
    RC_EXPORT_SYSTEM_HEADING,
    RC_EXPORT_SYSTEM_SUMMARY,
    RC_EXPORT_PROJECT_HEADING,
    RC_EXPORT_PROJECT_SUMMARY,
    RC_EXPORT_PREVIEW,
    RC_EXPORT_STATUS,
    RC_EXPORT_BACK,
    RC_SELECTION_TITLE = 4500,
    RC_SELECTION_SUBTITLE,
    RC_SYSTEM_HEADING,
    RC_SYSTEM_ALL,
    RC_SYSTEM_COUNT,
    RC_SUMMARY_HEADING,
    RC_SUMMARY_ALL,
    RC_SUMMARY_COUNT,
    RC_SELECTION_STATUS,
    RC_SELECTION_NEXT,
    RC_SYSTEM_NEXT,
    RC_SYSTEM_BACK,
    RC_NETWORK_FIRST = 28000
};

class ReportSelectionPage final : public ScrollPage {
    CButton &CheckBox(LPCTSTR text, UINT id, bool group = false);
    void Synchronize();

protected:
    int ExtraSectionGap(int gap) const override {
        return gap > 0 && gap <= 64 ? 12 - gap : 0;
    }

    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
public:
    void Refresh() {
        if (m_layoutReady)
            Synchronize();
    }

    bool Validate();
};

class ReportSystemSelectionPage final : public ScrollPage {
    std::vector<int> m_systemIds;
    std::size_t m_rows = 0;
    void UpdateSelection();

protected:
    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
public:
    void RefreshSystems();
    bool Validate();
};

class ReportExportPage final : public ScrollPage {
    bool m_loading = true, m_exporting = false;
    void UpdateSummary();
    void Browse();
    void Export();
    afx_msg LRESULT OnExportCompleted(WPARAM, LPARAM);

protected:
    int ExtraSectionGap(int gap) const override {
        return gap > 0 && gap <= 64 ? 12 - gap : 0;
    }

    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
public:
    void Refresh();
};

// Sequential native wizard. Pages stay alive, but only Back/Next changes steps.
class ReportsContent final : public CWnd {
    ReportSelectionPage m_selection;
    ReportSystemSelectionPage m_system;
    ReportExportPage m_export;
    UiHeading m_header, m_eyebrow;
    CStatic m_stepLabel;
    CFont m_headerFont, m_captionFont, m_kickerFont;
    std::array<ScrollPage *, 3> m_pages{&m_selection, &m_system, &m_export};
    int m_step = 0;
    bool m_ready = false;
    bool Navigate(int target);
    void ShowStep(int target);
    void LayoutViews();
    void LayoutHeader();

    int Px(int value) const {
        return UiStyle::Px(m_hWnd, value);
    }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg BOOL OnEraseBkgnd(CDC *dc);
    afx_msg HBRUSH OnCtlColor(CDC *dc, CWnd *window, UINT kind);
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint point);
    afx_msg void OnVScroll(UINT code, UINT position, CScrollBar *);
    afx_msg LRESULT OnStepRequested(WPARAM target, LPARAM);
    afx_msg LRESULT OnPageScrolled(WPARAM, LPARAM);
    afx_msg LRESULT OnPrint(WPARAM wp, LPARAM);
    DECLARE_MESSAGE_MAP()
public:
    int Step() const {
        return m_step;
    }

    void Refresh();
    BOOL PreTranslateMessage(MSG *message) override;
    BOOL CreateView(CWnd *parent, UINT id);
};
