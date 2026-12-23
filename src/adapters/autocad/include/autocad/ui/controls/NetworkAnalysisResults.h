#pragma once
#include "autocad/ui/controls/UiButton.h"
#include "autocad/ui/controls/UiScrollRail.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/style/Theme.h"

namespace NetworkAnalysisDrawing {
inline void Badge(CDC &dc, CRect rect, const CString &text, COLORREF ink, COLORREF surface) {
    const auto fill = UiStyle::Blend(surface, ink, 16);
    UiStyle::Rounded(dc, rect, fill, fill, MulDiv(8, dc.GetDeviceCaps(LOGPIXELSX), 96));
    dc.SetTextColor(ink);
    dc.DrawText(text, rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
} // namespace NetworkAnalysisDrawing

// A bounded viewport clips cards and their native buttons independently of the form scroll.
class NetworkAnalysisIssueList : public CWnd {
    using Presentation = NetworkAnalysisPresentation;
    std::vector<Presentation::ElementIssues> m_elements;
    std::vector<std::unique_ptr<UiButton>> m_locate;
    std::vector<CRect> m_cards;
    CFont *m_text = nullptr, *m_heading = nullptr, *m_button = nullptr;
    int m_scroll = 0, m_content = 0;
    UiScrollRail m_scrollRail;

    int Px(int value) const {
        return UiStyle::Px(m_hWnd, value);
    }

    int MessageHeight(CDC &dc, const CString &message, int width) const {
        CRect rect(0, 0, max(1, width), 0);
        dc.DrawText(CString(L"\x2022 ") + message, rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        return max(Px(18), rect.Height());
    }

    void LayoutCards() {
        if (!m_text || !m_hWnd)
            return;
        CRect client;
        GetClientRect(client);
        CClientDC dc(this);
        auto *old = dc.SelectObject(m_text);
        m_cards.clear();
        int y = Px(8);
        for (const auto &element : m_elements) {
            int height = Px(40 + 40);
            for (const auto &message : element.messages)
                height += MessageHeight(dc, message, client.Width() - Px(58)) + Px(4);
            m_cards.emplace_back(Px(8), y, client.right - Px(22), y + height);
            y += height + Px(8);
        }
        dc.SelectObject(old);
        m_content = max(0, y);
        m_scroll = std::clamp(m_scroll, 0, max(0, m_content - client.Height()));
        if (m_scrollRail.GetSafeHwnd()) {
            m_scrollRail.SetWindowPos(&CWnd::wndTop, client.right - Px(14), Px(8), Px(12),
                                      max(0, client.Height() - Px(16)), SWP_NOACTIVATE);
            m_scrollRail.SetMetrics(m_content, client.Height(), m_scroll);
            m_scrollRail.ShowWindow(m_content > client.Height() ? SW_SHOW : SW_HIDE);
        }
        for (std::size_t i = 0; i < m_locate.size(); ++i) {
            if (i >= m_cards.size()) {
                m_locate[i]->ShowWindow(SW_HIDE);
                continue;
            }
            const auto &card = m_cards[i];
            m_locate[i]->SetWindowPos(nullptr, card.right - Px(82), card.bottom - m_scroll - Px(36), Px(68), Px(26),
                                      SWP_NOZORDER | SWP_NOACTIVATE);
            m_locate[i]->ShowWindow(SW_SHOW);
        }
        Invalidate(FALSE);
    }

    void Paint(CDC &dc) {
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect client;
        GetClientRect(client);
        dc.FillSolidRect(client, colors.section);
        UiStyle::Rounded(dc, client, colors.background, colors.sectionBorder, Px(UiStyle::ControlRadius));
        const int saved = dc.SaveDC();
        dc.IntersectClipRect(1, 1, client.right - 1, client.bottom - 1);
        dc.SetBkMode(TRANSPARENT);
        auto *old = dc.SelectObject(m_text);
        for (std::size_t i = 0; i < m_cards.size(); ++i) {
            auto card = m_cards[i];
            card.OffsetRect(0, -m_scroll);
            if (card.bottom < 0 || card.top > client.bottom)
                continue;
            const auto &element = m_elements[i];
            const auto ink = element.severity == Presentation::Severity::Error ? colors.danger : colors.amber;
            UiStyle::Rounded(dc, card, UiStyle::SecondarySurface(colors), colors.sectionBorder,
                             Px(UiStyle::ControlRadius));
            dc.SelectObject(m_heading);
            dc.SetTextColor(colors.bright);
            CRect title(card.left + Px(14), card.top + Px(10), card.right - Px(92), card.top + Px(32));
            dc.DrawText(element.elementId, title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            dc.SelectObject(m_text);
            NetworkAnalysisDrawing::Badge(
                dc, CRect(card.right - Px(86), card.top + Px(11), card.right - Px(14), card.top + Px(31)),
                element.severity == Presentation::Severity::Error ? L"Error" : L"Warning", ink,
                UiStyle::SecondarySurface(colors));
            int y = card.top + Px(40);
            dc.SetTextColor(colors.muted);
            for (const auto &message : element.messages) {
                const int height = MessageHeight(dc, message, card.Width() - Px(28));
                CRect text(card.left + Px(14), y, card.right - Px(14), y + height);
                dc.DrawText(CString(L"\x2022 ") + message, text, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
                y += height + Px(4);
            }
        }
        dc.SelectObject(old);
        dc.RestoreDC(saved);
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

    afx_msg void OnSize(UINT type, int cx, int cy) {
        CWnd::OnSize(type, cx, cy);
        LayoutCards();
    }

    afx_msg void OnVScroll(UINT code, UINT, CScrollBar *) {
        CRect client;
        GetClientRect(client);
        switch (code) {
        case SB_LINEUP:
            m_scroll -= Px(28);
            break;
        case SB_LINEDOWN:
            m_scroll += Px(28);
            break;
        case SB_PAGEUP:
            m_scroll -= client.Height();
            break;
        case SB_PAGEDOWN:
            m_scroll += client.Height();
            break;
        case SB_TOP:
            m_scroll = 0;
            break;
        case SB_BOTTOM:
            m_scroll = m_content;
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: {
            SCROLLINFO info{sizeof(SCROLLINFO), SIF_TRACKPOS};
            GetScrollInfo(SB_VERT, &info);
            m_scroll = info.nTrackPos;
            break;
        }
        default:
            return;
        }
        LayoutCards();
    }

    afx_msg LRESULT OnRailScroll(WPARAM position, LPARAM) {
        m_scroll = static_cast<int>(position);
        LayoutCards();
        return 0;
    }

    afx_msg BOOL OnMouseWheel(UINT, short delta, CPoint) {
        m_scroll -= MulDiv(delta, Px(72), WHEEL_DELTA);
        LayoutCards();
        return TRUE;
    }

    BOOL OnCommand(WPARAM wp, LPARAM lp) override {
        const auto index = static_cast<std::size_t>(LOWORD(wp)) - 1;
        if (HIWORD(wp) == BN_CLICKED && index < m_elements.size()) {
            const CString item = m_elements[index].elementId;
            if (!NetworkActions::RequestAnalysisLocate(std::string(CStringA(item).GetString()), GetSafeHwnd()))
                NetworkSession::Notify();
            return TRUE;
        }
        return CWnd::OnCommand(wp, lp);
    }

public:
    bool Create(CWnd *parent, CFont &text, CFont &heading, CFont &button) {
        m_text = &text;
        m_heading = &heading;
        m_button = &button;
        if (!CreateEx(0, AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW)), L"Analysis issues",
                      WS_CHILD | WS_CLIPCHILDREN, CRect(0, 0, 1, 1), parent, 1))
            return false;
        return m_scrollRail.Create(this) != FALSE;
    }

    int ScrollPosition() const {
        return m_scroll;
    }

    int DesiredHeight(int logicalWidth) const {
        CClientDC dc(const_cast<NetworkAnalysisIssueList *>(this));
        auto *old = dc.SelectObject(m_text);
        int height = Px(16);
        const auto elements = NetworkSession::Current().analysisUi.Elements();
        for (std::size_t i = 0; i < min(elements.size(), Presentation::CardLimit); ++i) {
            height += Px(88);
            for (const auto &message : elements[i].messages)
                height += MessageHeight(dc, message, Px(logicalWidth - 82)) + Px(4);
        }
        dc.SelectObject(old);
        return min(300, MulDiv(max(0, height - Px(8)), 96, GetDpiForWindow(m_hWnd)));
    }

    void Refresh() {
        auto elements = NetworkSession::Current().analysisUi.Elements();
        if (elements.size() > Presentation::CardLimit)
            elements.resize(Presentation::CardLimit);
        m_elements = std::move(elements);
        while (m_locate.size() < m_elements.size()) {
            auto button = std::make_unique<UiButton>();
            if (!button->Create(L"Locate", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, CRect(0, 0, 1, 1), this,
                                static_cast<UINT>(m_locate.size() + 1)))
                AfxThrowResourceException();
            button->SetFont(m_button);
            button->SetSurface(UiStyle::SecondarySurface(UiStyle::Colors(m_hWnd)));
            m_locate.push_back(std::move(button));
        }
        for (std::size_t i = 0; i < m_elements.size(); ++i) {
            const auto &item = m_elements[i].elementId;
            m_locate[i]->EnableWindow(
                NetworkActions::CanLocateAnalysisElement(std::string(CStringA(item).GetString())));
        }
        if (NetworkSession::Current().analysisUi.Running())
            m_scroll = 0;
        LayoutCards();
    }
    DECLARE_MESSAGE_MAP()
};

class NetworkAnalysisResults : public CWnd {
    using Presentation = NetworkAnalysisPresentation;
    CFont *m_text = nullptr, *m_heading = nullptr;
    bool m_animating = false;
    CToolTipCtrl m_skipTips;
    NetworkAnalysisIssueList m_issues;

    int Px(int value) const {
        return UiStyle::Px(m_hWnd, value);
    }

    int HeaderHeight() const {
        const auto &view = NetworkSession::Current().analysisUi;
        return 120 + (!view.Running() && view.HasSkipped() ? 40 : 0) +
               (view.phase == Presentation::Phase::Outdated ? 42 : 0) +
               (view.Elements().size() > Presentation::CardLimit ? 60 : 0);
    }

    void LayoutIssues() {
        if (!m_issues.GetSafeHwnd())
            return;
        CRect rect;
        GetClientRect(rect);
        if (m_skipTips.GetSafeHwnd()) {
            CRect tip = rect;
            tip.bottom = Px(HeaderHeight());
            m_skipTips.SetToolRect(this, 2, tip);
        }
        const auto &view = NetworkSession::Current().analysisUi;
        const bool show = !view.Running() && !view.issues.empty();
        m_issues.ShowWindow(show ? SW_SHOW : SW_HIDE);
        if (show)
            m_issues.SetWindowPos(nullptr, Px(12), Px(HeaderHeight()), max(1, rect.Width() - Px(24)),
                                  max(1, rect.Height() - Px(HeaderHeight() + 12)), SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void Paint(CDC &dc) {
        const auto &view = NetworkSession::Current().analysisUi;
        const auto &colors = UiStyle::Colors(m_hWnd);
        CRect rect;
        GetClientRect(rect);
        dc.FillSolidRect(rect, colors.background);
        UiStyle::Rounded(dc, rect, colors.section, colors.sectionBorder, Px(UiStyle::ControlRadius));
        dc.SetBkMode(TRANSPARENT);
        auto *old = dc.SelectObject(m_heading);
        dc.SetTextColor(colors.bright);
        CRect title(Px(16), Px(12), rect.right - Px(128), Px(40));
        dc.DrawText(L"Analysis Results", title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        dc.SelectObject(m_text);
        const bool successful = view.IssueCount(Presentation::Severity::Error) == 0;
        const auto status = view.Running() ? L"Running" : successful ? L"Successful" : L"Failed";
        const auto statusInk = view.Running() ? colors.accent : successful ? colors.success : colors.danger;
        NetworkAnalysisDrawing::Badge(dc, CRect(rect.right - Px(120), Px(16), rect.right - Px(16), Px(36)), status,
                                      statusInk, colors.section);
        int y = 52;
        if (view.Running()) {
            for (std::size_t i = 0; i < view.checks.size(); ++i, y += 28) {
                const auto state = view.checks[i];
                const auto ink = state == Presentation::Check::Passed     ? colors.success
                                 : state == Presentation::Check::Failed   ? colors.danger
                                 : state == Presentation::Check::Checking ? colors.accent
                                                                          : colors.muted;
                const auto result = state == Presentation::Check::Passed     ? L"Passed"
                                    : state == Presentation::Check::Failed   ? L"Failed"
                                    : state == Presentation::Check::Checking ? L"Checking"
                                    : state == Presentation::Check::NotRun   ? L"Not Run"
                                                                             : L"Pending";
                CRect indicator(Px(16), Px(y + 4), Px(32), Px(y + 20));
                if (state == Presentation::Check::Checking)
                    UiStyle::Spinner(dc, indicator, ink);
                else {
                    dc.SetTextColor(ink);
                    dc.DrawText(state == Presentation::Check::Passed ? L"\x2713" : L"\x25CB", indicator,
                                DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                CRect label(Px(40), Px(y), rect.right - Px(84), Px(y + 24));
                dc.SetTextColor(colors.bright);
                dc.DrawText(Presentation::Labels[i], label,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                CRect value(rect.right - Px(84), Px(y), rect.right - Px(16), Px(y + 24));
                dc.SetTextColor(ink);
                dc.DrawText(result, value, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        } else {
            const std::size_t counts[] = {view.PassedCount(), view.IssueCount(Presentation::Severity::Error),
                                          view.IssueCount(Presentation::Severity::Warning)};
            const wchar_t *labels[] = {L"Passed", L"Errors", L"Warnings"};
            const COLORREF inks[] = {colors.success, colors.danger, colors.amber};
            const int width = (rect.Width() - Px(32 + 16)) / 3;
            for (int i = 0; i < 3; ++i) {
                CRect indicator(Px(16) + i * (width + Px(8)), Px(y), Px(16) + i * (width + Px(8)) + width, Px(y + 36));
                CString text;
                text.Format(L"%zu %s", counts[i], labels[i]);
                // Same neutral surface as the network choice cards; semantic color belongs to the label.
                UiStyle::Rounded(dc, indicator, UiStyle::SecondarySurface(colors), colors.border, Px(8));
                dc.SetTextColor(inks[i]);
                dc.DrawText(text, indicator, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            y += 52;
            if (view.HasSkipped()) {
                CString skipped;
                skipped.Format(L"%zu checks skipped · %zu dependent checks skipped.", view.SkippedCount(),
                               view.skippedChecks.size());
                CRect note(Px(16), Px(y), rect.right - Px(16), Px(y + 36));
                dc.SetTextColor(colors.muted);
                dc.DrawText(skipped, note, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
                y += 40;
            }
            if (view.phase == Presentation::Phase::Outdated) {
                CRect note(Px(16), Px(y), rect.right - Px(16), Px(y + 38));
                dc.SetTextColor(colors.amber);
                dc.DrawText(L"Draft changed. Showing previous results; analyze again before registering.", note,
                            DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
                y += 42;
            }
            const auto total = view.Elements().size();
            if (total > Presentation::CardLimit) {
                CString text;
                text.Format(L"Showing 50 of %zu problematic elements. The remaining %zu are not displayed.", total,
                            total - Presentation::CardLimit);
                CRect note(Px(16), Px(y), rect.right - Px(16), Px(y + 56));
                dc.SetTextColor(colors.muted);
                dc.DrawText(text, note, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
            } else if (view.issues.empty()) {
                CRect note(Px(16), Px(y), rect.right - Px(16), Px(y + 24));
                dc.SetTextColor(colors.success);
                dc.DrawText(L"All checks passed.", note, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            }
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

    afx_msg void OnSize(UINT type, int cx, int cy) {
        CWnd::OnSize(type, cx, cy);
        LayoutIssues();
    }

    afx_msg void OnTimer(UINT_PTR id) {
        if (id == 92)
            Invalidate(FALSE);
        else
            CWnd::OnTimer(id);
    }

public:
    bool Create(CWnd *parent, UINT id, CFont &text, CFont &heading, CFont &element, CFont &button) {
        m_text = &text;
        m_heading = &heading;
        if (!CreateEx(0, AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW)), L"Network Analysis",
                      WS_CHILD | WS_CLIPCHILDREN, CRect(0, 0, 1, 1), parent, id))
            return false;
        if (!m_issues.Create(this, text, element, button))
            return false;
        if (!m_skipTips.Create(this, TTS_ALWAYSTIP))
            return false;
        SetWindowTheme(m_skipTips.GetSafeHwnd(), L"", L"");
        m_skipTips.SetTipBkColor(UiStyle::SecondarySurface(UiStyle::Colors(m_hWnd)));
        m_skipTips.SetTipTextColor(UiStyle::Colors(m_hWnd).bright);
        m_skipTips.SetFont(m_text);
        m_skipTips.SetMaxTipWidth(Px(360));
        m_skipTips.SetDelayTime(TTDT_AUTOPOP, 20000);
        CRect tip(0, 0, 1, 1);
        m_skipTips.AddTool(this, L"", &tip, 2);
        return true;
    }

    BOOL PreTranslateMessage(MSG *message) override {
        if (m_skipTips.GetSafeHwnd())
            m_skipTips.RelayEvent(message);
        return CWnd::PreTranslateMessage(message);
    }

    int Height(int width) const {
        const auto &view = NetworkSession::Current().analysisUi;
        return view.Running() ? 52 + static_cast<int>(view.checks.size()) * 28 + 16
                              : HeaderHeight() + (view.issues.empty() ? 24 : m_issues.DesiredHeight(width) + 12);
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
        m_issues.Refresh();
        if (m_skipTips.GetSafeHwnd()) {
            const auto &view = NetworkSession::Current().analysisUi;
            m_skipTips.Activate(!view.Running() && view.HasSkipped());
            m_skipTips.UpdateTipText(view.SkippedExplanation(), this, 2);
            CRect client;
            GetClientRect(client);
            client.bottom = Px(HeaderHeight());
            m_skipTips.SetToolRect(this, 2, client);
        }
        LayoutIssues();
        Invalidate(FALSE);
    }
    DECLARE_MESSAGE_MAP()
};
