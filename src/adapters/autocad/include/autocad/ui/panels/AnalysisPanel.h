#pragma once
#include "autocad/ui/layout/TabbedContent.h"
#include "autocad/ui/model/AnalysisDemo.h"

enum CollisionControl : UINT {
    CC_TITLE=20000,CC_SUBTITLE,CC_SETTINGS,CC_CLEARANCE_LABEL,CC_CLEARANCE,
    CC_DETECT,CC_RESULTS,CC_COUNT,CC_TABLE_HEADER,CC_HINT,CC_MARKERS,CC_STATUS,
    CC_BACK,CC_DETAILS,CC_CLASH_LABEL,CC_CLASH_ID,CC_FIRST_HEADING,CC_SECOND_HEADING,CC_INFO_HEADING,
    CC_FIRST_ID_LABEL,CC_FIRST_ID,CC_FIRST_SYSTEM_LABEL,CC_FIRST_SYSTEM,CC_FIRST_TYPE_LABEL,CC_FIRST_TYPE,
    CC_SECOND_ID_LABEL,CC_SECOND_ID,CC_SECOND_SYSTEM_LABEL,CC_SECOND_SYSTEM,CC_SECOND_TYPE_LABEL,CC_SECOND_TYPE,
    CC_TYPE_LABEL,CC_TYPE,CC_LOCATION_LABEL,CC_LOCATION,CC_DISTANCE_LABEL,CC_DISTANCE,
    CC_RULE_ONE,CC_RULE_TWO,CC_RULE_THREE,CC_ROW_FIRST=20200
};
class CollisionDetectionPage final : public ScrollPage {
    std::vector<CWnd*> m_resultsControls,m_detailControls;
    bool m_details=false;
    bool m_markersVisible=false;
    std::size_t m_selected=0;
    int m_resultsScroll=0;
    void CreateResults();
    void CreateDetails();
    void ShowDetails(std::size_t index);
    void ShowResults();
    void UpdateVisibility();
    void Status(LPCTSTR text,bool warning=false);
    bool ValidClearance();
protected:
    int ExtraSectionGap(int gap) const override {return gap>0 && gap<=64?12-gap:0;}
    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    BOOL OnCommand(WPARAM wp,LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
};
class AnalysisSectionsPage final : public ScrollPage {
protected:
    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    DECLARE_MESSAGE_MAP()
};
class AnalysisContent final : public TabbedContent {
    CollisionDetectionPage m_collision;
    AnalysisSectionsPage m_sections;
protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    DECLARE_MESSAGE_MAP()
public:
    BOOL CreateView(CWnd* parent,UINT id) {return TabbedContent::CreateView(parent,id,L"Analysis");}
};
