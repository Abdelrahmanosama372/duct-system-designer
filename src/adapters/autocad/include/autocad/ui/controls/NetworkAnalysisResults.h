#pragma once
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/style/Theme.h"

// A single compact results surface, bound to the active drawing's draft.
class NetworkAnalysisResults : public CWnd {
    CFont *m_text = nullptr;
    CFont *m_heading = nullptr;
    bool m_animating = false;

    int Px(int value) const {
        return UiStyle::Px(m_hWnd, value);
    }

    int ExplanationHeight(int width) const {
        const auto &text = NetworkSession::Current().analysisUi.explanation;
        if (text.IsEmpty())
            return 0;
        CClientDC dc(const_cast<NetworkAnalysisResults *>(this));
        auto *old = dc.SelectObject(m_text);
        CRect rect(0, 0, max(1, width - Px(32)), 0);
        dc.DrawText(text, rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        dc.SelectObject(old);
        return rect.Height();
    }

    void Paint(CDC &dc) {
        const auto &view = NetworkSession::Current().analysisUi;
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect;
        GetClientRect(&rect);
        dc.FillSolidRect(rect, colors.background);
        UiStyle::Rounded(dc, rect, colors.section, colors.sectionBorder, Px(UiStyle::ControlRadius));
        const bool outdated = view.phase == NetworkAnalysisPresentation::Phase::Outdated;
        COLORREF statusInk = colors.muted;
        CString status;
        using Phase = NetworkAnalysisPresentation::Phase;
        switch (view.phase) {
        case Phase::Running:
            status = L"RUNNING";
            statusInk = colors.accent;
            break;
        case Phase::Passed:
            status = L"\x2713 PASSED";
            statusInk = colors.success;
            break;
        case Phase::Failed:
            status = L"\x2715 FAILED";
            statusInk = colors.danger;
            break;
        case Phase::Outdated:
            status = L"OUTDATED";
            statusInk = colors.amber;
            break;
        default:
            break;
        }
        dc.SetBkMode(TRANSPARENT);
        auto *old = dc.SelectObject(m_heading);
        CRect heading(Px(16), Px(12), rect.right - Px(16), Px(40));
        dc.SetTextColor(colors.bright);
        dc.DrawText(L"Network Analysis", heading, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        dc.SetTextColor(statusInk);
        dc.DrawText(status, heading, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        dc.SelectObject(m_text);
        int y = 52;
        if (!outdated)
            for (std::size_t i = 0; i < view.checks.size(); ++i, y += 28) {
                using Check = NetworkAnalysisPresentation::Check;
                const auto state = view.checks[i];
                CString icon = L"\x25CB", result = L"Pending";
                COLORREF ink = colors.muted;
                switch (state) {
                case Check::Checking:
                    result = L"Checking";
                    ink = colors.accent;
                    break;
                case Check::Passed:
                    icon = L"\x2713";
                    result = L"Passed";
                    ink = colors.success;
                    break;
                case Check::Failed:
                    icon = L"\x2715";
                    result = L"Failed";
                    ink = colors.danger;
                    break;
                case Check::NotRun:
                    result = L"Not Run";
                    break;
                default:
                    break;
                }
                CRect indicator(Px(16), Px(y + 4), Px(32), Px(y + 20));
                if (state == Check::Checking)
                    UiStyle::Spinner(dc, indicator, ink);
                else {
                    dc.SetTextColor(ink);
                    dc.DrawText(icon, indicator, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                CRect label(Px(40), Px(y), rect.right - Px(84), Px(y + 24));
                dc.SetTextColor(colors.bright);
                dc.DrawText(NetworkAnalysisPresentation::Labels[i], label,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                CRect value(rect.right - Px(84), Px(y), rect.right - Px(16), Px(y + 24));
                dc.SetTextColor(ink);
                dc.DrawText(result, value, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        if (!view.explanation.IsEmpty()) {
            CRect explanation(Px(16), Px(y + 8), rect.right - Px(16), rect.bottom - Px(16));
            dc.SetTextColor(view.phase == Phase::Failed ? colors.danger : colors.muted);
            dc.DrawText(view.explanation, explanation, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
        dc.SelectObject(old);
    }

protected:
    afx_msg void OnPaint() {
        CPaintDC dc(this);
        Paint(dc);
    }

    afx_msg BOOL OnEraseBkgnd(CDC *) {
        return TRUE;
    }

    afx_msg LRESULT OnPrintClient(WPARAM wp, LPARAM) {
        Paint(*CDC::FromHandle(reinterpret_cast<HDC>(wp)));
        return 0;
    }

    afx_msg void OnTimer(UINT_PTR id) {
        if (id == 92)
            Invalidate(FALSE);
        else
            CWnd::OnTimer(id);
    }

public:
    bool Create(CWnd *parent, UINT id, CFont &text, CFont &heading) {
        m_text = &text;
        m_heading = &heading;
        return CreateEx(0, AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW)), L"Network Analysis", WS_CHILD,
                        CRect(0, 0, 1, 1), parent, id) != FALSE;
    }

    int Height(int logicalWidth) const {
        const auto &view = NetworkSession::Current().analysisUi;
        const int rows =
            view.phase == NetworkAnalysisPresentation::Phase::Outdated ? 0 : static_cast<int>(view.checks.size());
        const int extra = ExplanationHeight(Px(logicalWidth));
        return 52 + rows * 28 + (extra ? 8 + MulDiv(extra, 96, GetDpiForWindow(m_hWnd)) : 0) + 16;
    }

    void Refresh() {
        const bool running = NetworkSession::Current().analysisUi.Running();
        if (m_animating != running) {
            m_animating = running;
            if (running)
                SetTimer(92, 80, nullptr);
            else
                KillTimer(92);
        }
        Invalidate(FALSE);
    }
    DECLARE_MESSAGE_MAP()
};
