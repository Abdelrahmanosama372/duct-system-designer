#pragma once
#include "autocad/ui/style/Theme.h"

class UiEdit : public CEdit {
    CString m_placeholder;

    void Placeholder(CDC &dc) {
        if (m_placeholder.IsEmpty() || GetWindowTextLength() != 0)
            return;
        // Use the native edit formatting origin for both hint and entered text.
        CRect rect;
        GetRect(&rect);
        auto old = dc.SelectObject(GetFont());
        dc.SetBkMode(TRANSPARENT);
        dc.SetTextColor(UiStyle::PlaceholderInk(UiStyle::Colors(m_hWnd)));
        dc.DrawText(m_placeholder, rect, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc.SelectObject(old);
    }

    void Border(CDC &dc, bool excludeClient) {
        CRect window, client;
        GetWindowRect(&window);
        GetClientRect(&client);
        ClientToScreen(&client);
        client.OffsetRect(-window.left, -window.top);
        window.OffsetRect(-window.TopLeft());
        const int saved = dc.SaveDC();
        if (excludeClient)
            dc.ExcludeClipRect(client);
        dc.FillSolidRect(window, UiStyle::ControlSurface(m_hWnd));
        UiStyle::Rounded(dc, window, UiStyle::Colors(m_hWnd).input,
                         GetFocus() == this ? UiStyle::Colors(m_hWnd).accent : UiStyle::Colors(m_hWnd).border,
                         UiStyle::Px(m_hWnd, 6));
        dc.RestoreDC(saved);
    }

protected:
    afx_msg void OnNcCalcSize(BOOL calc, NCCALCSIZE_PARAMS *params) {
        CEdit::OnNcCalcSize(calc, params);
        CRect rect = params->rgrc[0];
        if (rect.Height() > UiStyle::Px(m_hWnd, 24) && rect.Width() > UiStyle::Px(m_hWnd, 24)) {
            rect.DeflateRect(UiStyle::Px(m_hWnd, 11), UiStyle::Px(m_hWnd, 6));
            if (!(GetStyle() & ES_MULTILINE)) {
                // A single-line Win32 edit paints at the top of its client area.
                // Center that area on the font line rather than centering only the hint.
                CClientDC dc(this);
                CFont *font = GetFont();
                CFont *old = font ? dc.SelectObject(font) : nullptr;
                TEXTMETRIC metrics{};
                dc.GetTextMetrics(&metrics);
                if (old)
                    dc.SelectObject(old);
                const int lineHeight = min(rect.Height(), static_cast<int>(metrics.tmHeight));
                rect.top += (rect.Height() - lineHeight) / 2;
                rect.bottom = rect.top + lineHeight;
            }
            params->rgrc[0] = rect;
        }
    }

    afx_msg void OnPaint() {
        Default();
        CClientDC dc(this);
        Placeholder(dc);
    }

    afx_msg void OnNcPaint() {
        CWindowDC dc(this);
        Border(dc, true);
    }

    afx_msg void OnSetFocus(CWnd *old) {
        CEdit::OnSetFocus(old);
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    }

    afx_msg void OnKillFocus(CWnd *next) {
        CEdit::OnKillFocus(next);
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    }

    afx_msg LRESULT OnPrint(WPARAM wp, LPARAM flags) {
        CDC *dc = CDC::FromHandle(reinterpret_cast<HDC>(wp));
        Border(*dc, false);
        CRect window, client;
        GetWindowRect(&window);
        GetClientRect(&client);
        ClientToScreen(&client);
        client.OffsetRect(-window.left, -window.top);
        const int saved = dc->SaveDC();
        dc->OffsetViewportOrg(client.left, client.top);
        dc->IntersectClipRect(0, 0, client.Width(), client.Height());
        LRESULT result = DefWindowProc(WM_PRINTCLIENT, wp, flags | PRF_CLIENT);
        Placeholder(*dc);
        dc->RestoreDC(saved);
        return result;
    }

public:
    void SetPlaceholder(LPCTSTR text) {
        // Native cue banners and custom placeholders must never paint together.
        SendMessage(EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L""));
        m_placeholder = text;
        Invalidate(FALSE);
    }
    DECLARE_MESSAGE_MAP()
};
