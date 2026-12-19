#pragma once
#include "autocad/ui/style/Theme.h"

// A noninteractive status pill; the native static control keeps it out of the
// tab order.
class UiStatusBadge : public CStatic {
    bool m_outlined = false;
    COLORREF m_ink = CLR_INVALID;

public:
    void SetOutlined(COLORREF ink, bool outlined = true) {
        m_outlined = outlined;
        m_ink = outlined ? ink : CLR_INVALID;
        if (m_hWnd)
            Invalidate(FALSE);
    }

    void DrawItem(LPDRAWITEMSTRUCT item) override {
        CDC *dc = CDC::FromHandle(item->hDC);
        CRect rect(item->rcItem);
        const auto &colors = UiStyle::Colors(m_hWnd);
        CString text;
        GetWindowText(text);
        const COLORREF ink = m_ink == CLR_INVALID ? UiStyle::NetworkStatusInk(colors, text) : m_ink;
        dc->FillSolidRect(rect, colors.card);
        CRect pill = rect;
        pill.DeflateRect(0, UiStyle::Px(m_hWnd, 5));
        const auto fill = m_outlined ? colors.card : UiStyle::Blend(colors.card, ink, 16);
        UiStyle::Rounded(*dc, pill, fill, m_outlined ? ink : fill, UiStyle::Px(m_hWnd, 8));
        auto *oldFont = dc->SelectObject(GetFont());
        dc->SetBkMode(TRANSPARENT);
        dc->SetTextColor(ink);
        dc->DrawText(text, pill, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc->SelectObject(oldFont);
    }
};
