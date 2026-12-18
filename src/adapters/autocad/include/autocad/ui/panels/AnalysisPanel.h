#pragma once
#include "autocad/ui/layout/TabbedContent.h"
#include "autocad/ui/model/CollisionSimulation.h"

enum CollisionControl : UINT {
    CC_TITLE = 20000,
    CC_SUBTITLE,
    CC_SETTINGS,
    CC_CLEARANCE_LABEL,
    CC_CLEARANCE,
    CC_DETECT,
    CC_RESULTS,
    CC_COUNT,
    CC_TABLE_HEADER,
    CC_HINT,
    CC_MARKERS,
    CC_INPUT_MESSAGE,
    CC_BACK,
    CC_DETAILS,
    CC_CLASH_LABEL,
    CC_CLASH_ID,
    CC_FIRST_HEADING,
    CC_SECOND_HEADING,
    CC_INFO_HEADING,
    CC_FIRST_ID_LABEL,
    CC_FIRST_ID,
    CC_FIRST_SYSTEM_LABEL,
    CC_FIRST_SYSTEM,
    CC_FIRST_TYPE_LABEL,
    CC_FIRST_TYPE,
    CC_SECOND_ID_LABEL,
    CC_SECOND_ID,
    CC_SECOND_SYSTEM_LABEL,
    CC_SECOND_SYSTEM,
    CC_SECOND_TYPE_LABEL,
    CC_SECOND_TYPE,
    CC_TYPE_LABEL,
    CC_TYPE,
    CC_LOCATION_LABEL,
    CC_LOCATION,
    CC_DISTANCE_LABEL,
    CC_DISTANCE,
    CC_RULE_ONE,
    CC_RULE_TWO,
    CC_RULE_THREE,
    CC_PROGRESS_HEADING,
    CC_STAGE,
    CC_PERCENT,
    CC_PROGRESS_BAR,
    CC_PROCESSED_LABEL,
    CC_PROCESSED,
    CC_FOUND_LABEL,
    CC_FOUND,
    CC_ELAPSED_LABEL,
    CC_ELAPSED,
    CC_PREPARE_STEP,
    CC_IDENTIFY_STEP,
    CC_COMPARE_STEP,
    CC_COLLECT_STEP,
    CC_CANCEL,
    CC_SUMMARY_TITLE,
    CC_SUMMARY_BODY,
    CC_EMPTY_TITLE,
    CC_EMPTY_DETAIL,
    CC_MARKERS_HEADING,
    CC_ROW_FIRST = 20200
};

class CollisionDetectionPage final : public ScrollPage {
    std::vector<CWnd *> m_resultsControls, m_detailControls;
    bool m_details = false;
    DuctUi::Demo::CollisionSimulation m_operation;
    std::vector<CWnd *> m_rows;
    std::optional<std::size_t> m_nextFailure;
    bool m_invalidClearance = false;
    std::size_t m_selected = 0;
    int m_resultsScroll = 0;
    void CreateResults();
    void CreateDetails();
    void ShowDetails(std::size_t index);
    void ShowResults();
    void UpdateVisibility();
    void CreateOperationControls();
    void UpdateOperationControls();
    void RefreshPresentation();
    void StartDetection();
    void CancelDetection();
    bool ValidClearance();

protected:
    int ExtraSectionGap(int gap) const override {
        return gap > 0 && gap <= 64 ? 12 - gap : 0;
    }

    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    afx_msg void OnTimer(UINT_PTR timer);
    afx_msg void OnDestroy();
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
public:
#ifdef DUCT_UI_NATIVE_TESTS
    void AdvanceSimulationForCheck() {
        OnTimer(41);
    }

    void FailNextSimulationForCheck(std::size_t record) {
        m_nextFailure = record;
    }

    DuctUi::Demo::DetectionState SimulationStateForCheck() const {
        return m_operation.State();
    }

    const DuctUi::Demo::Clash &ResultForCheck(std::size_t index) const {
        return m_operation.Results().at(index);
    }
#endif
};

class AnalysisSectionsPage final : public ScrollPage {
protected:
    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    DECLARE_MESSAGE_MAP()
public:
    void LoadPreviewRegion(const DuctUi::Demo::Clash &clash);
};

class AnalysisContent final : public TabbedContent {
    CollisionDetectionPage m_collision;
    AnalysisSectionsPage m_sections;

protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    DECLARE_MESSAGE_MAP()
public:
    void PreviewRegionSelection(const DuctUi::Demo::Clash &clash) {
        m_sections.LoadPreviewRegion(clash);
        SelectView(1);
    }

    BOOL CreateView(CWnd *parent, UINT id) {
        return TabbedContent::CreateView(parent, id, L"Analysis");
    }
};
