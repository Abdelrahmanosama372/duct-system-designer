#pragma once
#include "autocad/ui/layout/ScrollPage.h"
#include "autocad/ui/model/NetworkActions.h"

enum Drawing3DControl : UINT {
    D3_TITLE = 6800,
    D3_SUBTITLE,
    D3_SCOPE_SECTION,
    D3_ALL_SYSTEMS,
    D3_INDIVIDUAL,
    D3_NETWORK_LABEL,
    D3_NETWORK,
    D3_CONTENT_SECTION,
    D3_DUCTS,
    D3_FITTINGS,
    D3_TERMINALS,
    D3_DAMPERS, // Reserved ID; no damper control is created.
    D3_GENERATE,
    D3_STATUS,
    D3_STATUS_DETAIL
};

// Exports registered network models into a separate drawing.
class Drawing3DGeometryPage final : public ScrollPage {
    bool m_individual = false, m_exporting = false;
    std::vector<std::string> m_networks;
    bool Individual() const;
    void UpdateScope();
    void Ready();
    void RefreshNetworks();
    void Generate();

  protected:
    int ExtraSectionGap(int gap) const override { return gap > 0 && gap <= 64 ? 12 - gap : 0; }
    void LayoutContent() override;
    afx_msg void OnDestroy();
    afx_msg LRESULT OnNetworkUpdated(WPARAM, LPARAM);
    afx_msg LRESULT OnExportCompleted(WPARAM, LPARAM);
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    BOOL OnCommand(WPARAM wp, LPARAM lp) override;
    DECLARE_MESSAGE_MAP()
};
