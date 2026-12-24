#pragma once
#include "autocad/ui/controls/Controls.h"
#include "autocad/ui/model/MultiLevelPresentation.h"
#include <functional>
#include <map>

enum MultiLevelControl : UINT {
    ML_SCOPE_LABEL = 25000,
    ML_SINGLE,
    ML_MULTI,
    ML_HEADING,
    ML_RISERS_SELECT,
    ML_LEVELS_SELECT,
    ML_ADD_RISER,
    ML_DETAIL_TITLE,
    ML_DETAIL_SUBTITLE,
    ML_DETAIL_NOTICE,
    ML_EMPTY,
    ML_RISERS_TOTALS,
    ML_DYNAMIC_FIRST = 26000
};

// A native child-control presenter hosted by the existing registration ScrollPage.
// Displays the current draft; drawing mutations use the queued host actions.
class NetworkMultiLevelUi {
public:
    // Main is the Single-Level form; Multi-Level always has one active editor.
    enum class View { Main, Risers, Levels };
    enum class Change { None, Scope, Navigation, Layout };
    using Place = std::function<void(CWnd &, int, int, int, int)>;
    void Create(CWnd &parent, CFont &body, CFont &heading, CFont &title, CFont &button);
    Change Handle(UINT id, UINT code);
    void Reset();
    void Synchronize();

    void RelayTooltips(MSG *message) {
        if (m_terminalTools.GetSafeHwnd())
            m_terminalTools.RelayEvent(message);
    }

    bool Multi() const {
        return m_multi;
    }

    View CurrentView() const {
        return m_view;
    }

    void ShowMain(bool show);
    static constexpr int ScopeCardHeight = 124;
    void LayoutScope(const Place &place, int width, int y);
    void LayoutSummary(const Place &place, int width, int y);
    void LayoutDetails(const Place &place, int width);
    std::vector<std::pair<int, int>> DetailSections() const;
    int DetailHeight() const;

    int SummaryHeight() const {
        return 268;
    }

private:
    struct Action {
        enum Kind {
            ToggleRiser,
            RemoveRiser,
            AddConnection,
            RemoveConnection,
            EditConnection,
            ToggleLevel,
            PickTerminal,
            PickDamper,
            SequentialTerminalProperties
        } kind;

        size_t item = 0, connection = 0;
    };

    struct Summary {
        UiButton *selector = nullptr;
    };

    struct ConnectionControls {
        CWnd *id = nullptr, *level = nullptr, *separator = nullptr, *remove = nullptr, *edit = nullptr;
    };

    struct Detail {
        CWnd *frame = nullptr, *title = nullptr, *status = nullptr, *summary = nullptr, *remove = nullptr,
             *add = nullptr;
        CWnd *tableHeader = nullptr, *headerRule = nullptr;
        CWnd *terminalLabel = nullptr, *terminalCount = nullptr, *terminals = nullptr, *terminalSequence = nullptr;
        CWnd *damperLabel = nullptr, *damperCount = nullptr, *dampers = nullptr;
        std::vector<ConnectionControls> connections;
    };

    UiStyle::VisualStyle m_cardStyle = UiStyle::GraphiteTechnicalBlueStyle;
    CWnd *m_parent = nullptr;
    CToolTipCtrl m_terminalTools;
    CFont *m_body = nullptr, *m_heading = nullptr, *m_titleFont = nullptr, *m_button = nullptr;
    bool m_multi = false;
    View m_view = View::Main;
    DuctUi::MultiLevelPresentation m_data;
    std::vector<std::unique_ptr<CWnd>> m_mainControls, m_detailControls;
    Summary m_risers, m_levels;
    CWnd *m_scopeLabel = nullptr, *m_single = nullptr, *m_multiple = nullptr, *m_headingLabel = nullptr;
    CWnd *m_detailTitle = nullptr, *m_detailSubtitle = nullptr, *m_notice = nullptr, *m_addRiser = nullptr,
         *m_empty = nullptr, *m_totals = nullptr, *m_titleAccent = nullptr;
    std::vector<Detail> m_details;
    std::map<UINT, Action> m_actions;
    UINT m_nextId = ML_DYNAMIC_FIRST;

    CWnd &Label(std::vector<std::unique_ptr<CWnd>> &controls, LPCTSTR text, UINT id = 0, bool heading = false);
    UiButton &Button(std::vector<std::unique_ptr<CWnd>> &controls, LPCTSTR text, UINT id);
    void CreateSummary(Summary &summary, LPCTSTR title, LPCTSTR description, UINT selector);
    void BuildDetails();
    void ClearDetails();
    void UpdateSummaries();
    void UpdateVisibility();
    void CloseView();
    bool RiserConfigured(size_t index) const;
    CString RiserStatus(size_t index) const;
    CString RisersStatus() const;
    UINT Bind(Action action);
    void Request(const Action &action);
};
