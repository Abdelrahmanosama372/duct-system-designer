#pragma once
#include "autocad/ui/layout/TabbedContent.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/ProjectInformation.h"
#include <set>

enum ProjectInfoControl : UINT {
    PI_TITLE = 5500,
    PI_SUBTITLE,
    PI_NOTICE,
    PI_SAVE,
    PI_EYEBROW,
    PI_FIELD_FIRST = 5520,
    PI_FIELD_LAST = 5530,
    PI_LABEL_FIRST = 5540,
    PI_PROJECT_SECTION = 5560,
    PI_CLIENT_SECTION,
    PI_ORGANIZATION_SECTION,
    PI_DRAWING_SECTION,
    PI_LEVELS_SECTION,
    PI_LEVELS_DESCRIPTION,
    PI_ADD_LEVEL,
    PI_CANCEL,
    PI_LEVEL_FORM_TITLE,
    PI_LEVEL_NAME_LABEL,
    PI_LEVEL_NAME,
    PI_LEVEL_ELEVATION_LABEL,
    PI_LEVEL_ELEVATION,
    PI_LEVEL_AREA_LABEL,
    PI_LEVEL_AREA_STATUS,
    PI_PICK_AREA,
    PI_SAVE_LEVEL,
    PI_CANCEL_LEVEL,
    PI_LEVEL_MESSAGE,
    PI_LEVEL_EMPTY,
    PI_LEVEL_FIRST = 26000
};

class ProjectInformationPage : public ScrollPage {
    bool m_loading = true;
    CFont m_caption, m_kicker;
    CBrush m_levelSurface;
    UiStyle::VisualStyle m_levelStyle = UiStyle::GraphiteTechnicalBlueStyle;
    std::set<std::string> m_expanded;
    std::size_t m_rowCount = 0;
    std::vector<CRect> m_levelCards;
    void ApplyEditingState();
    void RefreshLevels(bool loadEditor = false);
    void CreateLevelControls();
    void UpdateLevelRows();
    void ShowLevelEditor(const std::string &id = {});
    void SaveLevelEditor();
    void DeleteLevel(std::size_t index);

protected:
    afx_msg HBRUSH OnCtlColor(CDC *dc, CWnd *window, UINT kind);
    afx_msg BOOL OnEraseBkgnd(CDC *dc);

    int ExtraSectionGap(int gap) const override {
        return gap > 0 && gap <= 64 ? 12 - gap : 0;
    }

    void LayoutContent() override;
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    afx_msg void OnDestroy();
    afx_msg LRESULT OnNetworkUpdated(WPARAM changed, LPARAM);
    afx_msg LRESULT OnAreaChanged(WPARAM, LPARAM);
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
};
