#pragma once
#include "autocad/ui/layout/ScrollPage.h"
#include "autocad/ui/model/AnalysisDemo.h"
#include <optional>

// Saved cards refer to actual section DWGs. The editor owns the current preview.
enum SectionsControl : UINT {
    SC_TITLE = 20400,
    SC_SUBTITLE,
    SC_SAVED,
    SC_NOTICE,
    SC_TABS,
    SC_COUNT,
    SC_CREATE,
    SC_BACK,
    SC_INFORMATION,
    SC_NAME_LABEL,
    SC_NAME,
    SC_DEFINITION,
    SC_CUT_LABEL,
    SC_CUT_HELP,
    SC_CUT,
    SC_CUT_STATUS,
    SC_DIRECTION_LABEL,
    SC_DIRECTION_HELP,
    SC_DIRECTION_ONE,
    SC_DIRECTION_TWO,
    SC_CANCEL,
    SC_GENERATE_SECTION,
    SC_CLASH_HEADING,
    SC_CLASH_ID,
    SC_CLASH_TYPE,
    SC_NETWORKS,
    SC_REQUIRED_LABEL,
    SC_REQUIRED,
    SC_ACTUAL_LABEL,
    SC_ACTUAL,
    SC_FOCUS,
    SC_VIEW_HEADING,
    SC_VIEW_HELP,
    SC_VIEW_3D,
    SC_VIEW_PLAN,
    SC_VIEW_ELEVATION,
    SC_GENERATE_VIEW,
    SC_VIEWS_HEADING,
    SC_VIEWS_COUNT,
    SC_EMPTY,
    SC_WORKFLOW_LABEL,
    SC_WORKFLOW_MANUAL,
    SC_WORKFLOW_CLASH,
    SC_NAME_ERROR,
    SC_CARD_FIRST = 21000
};

class AnalysisSectionsPage final : public ScrollPage {
    struct ManualSection {
        int id;
        CString name, path;
        bool visible = false, needs_regeneration = false;
    };

    struct InvestigationView {
        int id, type;
    };

    struct Card {
        UINT title, status, path, open, regenerate, remove, eye, reverse;
    };

    std::vector<ManualSection> m_manual;
    std::vector<InvestigationView> m_views{{1, 0}, {2, 1}};
    std::vector<Card> m_cards;
    std::vector<CRect> m_savedCardFrames;
    std::vector<CWnd *> m_manualControls, m_formControls, m_clashControls;
    std::size_t m_dynamicStart = 0;
    int m_tab = 0, m_direction = 1, m_viewType = 0, m_nextView = 3;
    std::optional<int> m_activeView = 1, m_deleteSection;
    bool m_creating = false, m_cutSelected = false, m_selectionBusy = false, m_loading = false, m_noticeSuccess = false;
    CString m_clashId = L"CL-024", m_clashType = L"Clearance", m_networks = L"Supply Air 01  ·  Return Air 01";
    CString m_actual = L"50 mm", m_notice = L"Create and manage manual section drawings.";
    UiStyle::VisualStyle m_savedCardStyle, m_savedActionStyle;
    void SelectWorkflow(int tab);
    void BuildCards();
    void RefreshControls(bool resetScroll = false);
    void Notify(const CString &message, bool success = true);
    void RefreshSaved();
    bool RefreshRegionCards();
    bool m_generating = false, m_noticeError = false;
    CToolTipCtrl m_tooltips;
    void SetDirection(int direction);
    void SelectViewType(int type);
    void GenerateSection();

protected:
    int ExtraSectionGap(int gap) const override {
        return gap > 0 && gap <= 16 ? 12 - gap : 0;
    }

    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    afx_msg BOOL OnEraseBkgnd(CDC *dc);
    afx_msg void OnDestroy();
    afx_msg LRESULT OnSectionSelectionChanged(WPARAM, LPARAM);
    afx_msg LRESULT OnSectionGenerationChanged(WPARAM, LPARAM);
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    BOOL PreTranslateMessage(MSG *message) override;
    DECLARE_MESSAGE_MAP()
public:
    void LoadPreviewRegion(const DuctUi::Demo::Clash &clash);
};
