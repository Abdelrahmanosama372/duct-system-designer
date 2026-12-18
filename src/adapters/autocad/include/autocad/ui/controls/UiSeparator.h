#pragma once
#include "autocad/ui/style/Theme.h"

class UiSeparator : public CStatic {
    bool m_subtle = false;

    void Paint(CDC &dc) {
        CRect r;
        GetClientRect(&r);
        const auto &colors = UiStyle::Colors(m_hWnd);
        dc.FillSolidRect(r, m_subtle ? UiStyle::Blend(colors.section, colors.border, 35) : colors.border);
    }

    afx_msg void OnPaint() {
        CPaintDC dc(this);
        Paint(dc);
    }

    afx_msg LRESULT OnPrintClient(WPARAM wp, LPARAM) {
        Paint(*CDC::FromHandle(reinterpret_cast<HDC>(wp)));
        return 0;
    }

public:
    void SetSubtle() {
        m_subtle = true;
        Invalidate(FALSE);
    }
    DECLARE_MESSAGE_MAP()
};
