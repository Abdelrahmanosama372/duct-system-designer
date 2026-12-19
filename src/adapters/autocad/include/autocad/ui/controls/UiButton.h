#pragma once
#include "autocad/ui/style/Theme.h"

class UiButton : public CButton {
public:
    enum class Icon {
        None,
        Eye,
        EyeOff,
        More,
        SingleLevel,
        MultiLevel,
        Risers,
        Delete,
        Edit,
        Close,
        Scissors,
        AlertTriangle,
        FolderOpen,
        Refresh
    };

private:
    bool m_hasActionColors = false;
    UiStyle::ActionColors m_actionColors{};
    Icon m_icon = Icon::None;
    std::unique_ptr<Gdiplus::Bitmap> m_iconImage;
    void PaintIcon(CDC &dc, const CRect &rect, COLORREF ink);
    void PaintIconWithText(CDC &dc, const CRect &rect, const CString &text, COLORREF ink);
    bool m_iconWithText = false, m_loading = false;
    bool m_hover = false, m_primary = false, m_flat = false, m_disclosure = false;
    bool m_selectionComplete = false, m_accentOutline = false, m_removalHoverOnly = false;
    CString m_disclosureStatus;
    CFont m_statusFont;
    UiStyle::ButtonRole m_role = UiStyle::ButtonRole::Secondary;
    CFont m_actionFont, m_descriptionFont;
    CString m_choiceDescription, m_choiceStatus, m_choiceSummary;
    bool m_selected = false, m_compactChoice = false;
    void PaintChoice(CDC &dc, const CRect &rect, COLORREF surface);
    COLORREF m_surface = UiStyle::Colors(m_hWnd).background;

    void Paint(CDC &dc) {
        CRect rect;
        GetClientRect(&rect);
        const COLORREF surface = UiStyle::ControlSurface(m_hWnd, m_surface);
        const auto type = GetStyle() & BS_TYPEMASK;
        const bool radio = type == BS_AUTORADIOBUTTON;
        const bool checkbox = type == BS_AUTOCHECKBOX;
        const bool down = (GetState() & BST_PUSHED) != 0;
        const bool focus = (GetState() & BST_FOCUS) != 0;
        CString text;
        GetWindowText(text);
        CFont *font = GetFont();
        if ((m_primary || m_role == UiStyle::ButtonRole::Generation) && font) {
            if (!m_actionFont.GetSafeHandle()) {
                LOGFONT value = {};
                font->GetLogFont(&value);
                value.lfWeight = FW_SEMIBOLD;
                lstrcpyn(value.lfFaceName, Fonts::Face(FW_SEMIBOLD), LF_FACESIZE);
                m_actionFont.CreateFontIndirect(&value);
            }
            if (m_actionFont.GetSafeHandle())
                font = &m_actionFont;
        }
        CFont *oldFont = dc.SelectObject(font);
        dc.SetBkMode(TRANSPARENT);
        if (!m_choiceDescription.IsEmpty())
            PaintChoice(dc, rect, surface);
        else if (checkbox || radio) {
            dc.FillSolidRect(rect, surface);
            const int side = UiStyle::Px(m_hWnd, 15);
            CRect box(rect.left + 1, rect.CenterPoint().y - side / 2, rect.left + side + 1,
                      rect.CenterPoint().y + (side + 1) / 2);
            UiStyle::Rounded(dc, box, UiStyle::Colors(m_hWnd).input,
                             m_hover || focus ? UiStyle::Colors(m_hWnd).accent : UiStyle::Colors(m_hWnd).border,
                             UiStyle::Px(m_hWnd, radio ? 8 : 3));
            if (radio && GetCheck() == BST_CHECKED) {
                CRect dot = box;
                dot.DeflateRect(UiStyle::Px(m_hWnd, 4), UiStyle::Px(m_hWnd, 4));
                UiStyle::Rounded(dc, dot, UiStyle::Colors(m_hWnd).accent, UiStyle::Colors(m_hWnd).accent,
                                 UiStyle::Px(m_hWnd, 4));
            } else if (!radio && GetCheck() == BST_CHECKED) {
                CPen pen(PS_SOLID, max(1, UiStyle::Px(m_hWnd, 2)), UiStyle::Colors(m_hWnd).accent);
                CPen *old = dc.SelectObject(&pen);
                dc.MoveTo(box.left + UiStyle::Px(m_hWnd, 3), box.CenterPoint().y);
                dc.LineTo(box.left + UiStyle::Px(m_hWnd, 6), box.bottom - UiStyle::Px(m_hWnd, 4));
                dc.LineTo(box.right - UiStyle::Px(m_hWnd, 3), box.top + UiStyle::Px(m_hWnd, 4));
                dc.SelectObject(old);
            }
            rect.left = box.right + UiStyle::Px(m_hWnd, 10);
            dc.SetTextColor(IsWindowEnabled() ? UiStyle::Colors(m_hWnd).bright : UiStyle::Colors(m_hWnd).disabled);
            dc.DrawText(text, rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        } else {
            const bool enabled = IsWindowEnabled() != FALSE;
            const bool generation = m_role == UiStyle::ButtonRole::Generation;
            const bool removal = m_role == UiStyle::ButtonRole::Removal;
            const bool primary = m_primary || generation;
            const COLORREF accent = generation
                                        ? UiStyle::Colors(m_hWnd).green
                                        : (removal ? UiStyle::Colors(m_hWnd).danger : UiStyle::Colors(m_hWnd).accent);
            const COLORREF base =
                (m_disclosure || m_flat) ? surface : UiStyle::SecondarySurface(UiStyle::Colors(m_hWnd));
            COLORREF fill = primary ? accent : base;
            if (m_iconWithText && m_selected)
                fill = UiStyle::Blend(base, accent, 10);
            if (enabled && down)
                fill = UiStyle::Blend(fill, UiStyle::Colors(m_hWnd).input, 20);
            else if (enabled && m_hover)
                fill = UiStyle::Blend(fill, (primary || m_disclosure) ? UiStyle::Colors(m_hWnd).bright : accent,
                                      m_disclosure ? 4 : (primary ? 10 : 12));
            // Explicit state colors are opt-in through the scoped palette.
            const auto &stateColors = UiStyle::Colors(m_hWnd);
            if (enabled && m_primary && !generation && stateColors.accentHover != CLR_INVALID) {
                if (down)
                    fill = stateColors.accentPressed;
                else if (m_hover)
                    fill = stateColors.accentHover;
            }
            if (!enabled)
                fill = UiStyle::Colors(m_hWnd).background;
            COLORREF border =
                m_flat
                    ? fill
                    : (!enabled ? UiStyle::Colors(m_hWnd).border
                                : (primary || removal || focus || m_accentOutline
                                       ? accent
                                       : (m_hover ? UiStyle::Colors(m_hWnd).muted : UiStyle::Colors(m_hWnd).border)));
            if (m_iconWithText) {
                const auto &colors = UiStyle::Colors(m_hWnd);
                border = enabled && m_selected ? UiStyle::Blend(colors.border, accent, 55) : colors.border;
                // This optional treatment keeps inactive toggles neutral, including
                // focus.
                if (enabled && !down && m_hover)
                    fill = UiStyle::Blend(m_selected ? UiStyle::Blend(base, accent, 10) : base,
                                          m_selected ? accent : colors.bright, 4);
            }
            if (m_disclosure)
                border = focus ? accent : fill;
            if (enabled && m_selectionComplete)
                border = UiStyle::Colors(m_hWnd).green;
            if (enabled && m_hasActionColors) {
                fill = down ? m_actionColors.pressed : (m_hover ? m_actionColors.hover : m_actionColors.background);
                border = m_actionColors.border;
            }
            dc.FillSolidRect(rect, surface);
            UiStyle::Rounded(dc, rect, fill, border, UiStyle::Px(m_hWnd, UiStyle::ControlRadius));
            // Filled actions use dark text for contrast; removal keeps a restrained
            // red outline.
            dc.SetTextColor(!enabled ? UiStyle::Colors(m_hWnd).disabled
                                     : (primary && UiStyle::Colors(m_hWnd).darkPrimaryText
                                            ? UiStyle::Colors(m_hWnd).input
                                            : (m_accentOutline ? accent : UiStyle::Colors(m_hWnd).bright)));
            if (enabled && m_hasActionColors)
                dc.SetTextColor(m_actionColors.text);
            rect.DeflateRect(UiStyle::Px(m_hWnd, m_flat ? 2 : (m_hasActionColors ? 6 : 12)), 0);
            if ((m_flat || m_disclosure) && !text.IsEmpty() && (text[0] == 0x25BC || text[0] == 0x25B6)) {
                const bool expanded = text[0] == 0x25BC;
                text.Delete(0, 1);
                text.TrimLeft();
                const int x = rect.left + UiStyle::Px(m_hWnd, 7), y = rect.CenterPoint().y;
                const int extent = UiStyle::Px(m_hWnd, 4);
                CPen chevron(PS_SOLID, max(1, UiStyle::Px(m_hWnd, 2)),
                             focus ? UiStyle::Colors(m_hWnd).accent : UiStyle::Colors(m_hWnd).text);
                CPen *oldPen = dc.SelectObject(&chevron);
                if (expanded) {
                    dc.MoveTo(x - extent, y - extent / 2);
                    dc.LineTo(x, y + extent / 2);
                    dc.LineTo(x + extent, y - extent / 2);
                } else {
                    dc.MoveTo(x - extent / 2, y - extent);
                    dc.LineTo(x + extent / 2, y);
                    dc.LineTo(x - extent / 2, y + extent);
                }
                dc.SelectObject(oldPen);
                rect.left += UiStyle::Px(m_hWnd, 24);
            }
            if (m_disclosure && m_icon != Icon::None) {
                CRect iconRect(rect.left, rect.top, rect.left + UiStyle::Px(m_hWnd, 24), rect.bottom);
                PaintIcon(dc, iconRect, UiStyle::Colors(m_hWnd).muted);
                rect.left += UiStyle::Px(m_hWnd, 30);
            }
            if (m_disclosure && !m_disclosureStatus.IsEmpty()) {
                const auto &colors = UiStyle::Colors(m_hWnd);
                if (!m_statusFont.GetSafeHandle()) {
                    LOGFONT value{};
                    font->GetLogFont(&value);
                    value.lfHeight = -UiStyle::Px(m_hWnd, 12);
                    value.lfWeight = FW_MEDIUM;
                    m_statusFont.CreateFontIndirect(&value);
                }
                auto *before = dc.SelectObject(&m_statusFont);
                const CString status =
                    (m_disclosureStatus == L"Configured"
                         ? CString(L"\x2713  ")
                         : (m_disclosureStatus == L"Incomplete" ? CString(L"\x25F7  ") : CString())) +
                    m_disclosureStatus;
                const auto ink = UiStyle::ConfigurationStatusInk(colors, m_disclosureStatus);
                const int width = dc.GetTextExtent(status).cx + UiStyle::Px(m_hWnd, 14);
                CRect badge(rect.right - width, rect.CenterPoint().y - UiStyle::Px(m_hWnd, 12), rect.right,
                            rect.CenterPoint().y + UiStyle::Px(m_hWnd, 12));
                const auto badgeFill = UiStyle::Blend(fill, ink, 12);
                UiStyle::Rounded(dc, badge, badgeFill, badgeFill, UiStyle::Px(m_hWnd, 12));
                dc.SetTextColor(ink);
                dc.DrawText(status, badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                dc.SelectObject(before);
                dc.SetTextColor(enabled ? colors.bright : colors.disabled);
                rect.right = badge.left - UiStyle::Px(m_hWnd, 8);
            }
            if (m_loading) {
                const int side = UiStyle::Px(m_hWnd, 18), gap = UiStyle::Px(m_hWnd, 8);
                const int width = min(dc.GetTextExtent(text).cx, max(0, rect.Width() - side - gap));
                const int left = rect.CenterPoint().x - (side + gap + width) / 2;
                CRect spinner(left, rect.CenterPoint().y - side / 2, left + side,
                              rect.CenterPoint().y + (side + 1) / 2);
                UiStyle::Spinner(dc, spinner, UiStyle::Colors(m_hWnd).accent);
                CRect caption(left + side + gap, rect.top, left + side + gap + width, rect.bottom);
                dc.SetTextColor(UiStyle::Colors(m_hWnd).bright);
                dc.DrawText(text, caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            } else if (m_iconWithText && m_icon != Icon::None) {
                const auto &colors = UiStyle::Colors(m_hWnd);
                PaintIconWithText(
                    dc, rect, text,
                    !enabled ? colors.disabled
                             : (m_hasActionColors ? m_actionColors.text : (m_selected ? colors.accent : colors.muted)));
            } else if (m_icon != Icon::None && !m_disclosure) {
                const auto &colors = UiStyle::Colors(m_hWnd);
                const bool emphasized = m_hover || focus;
                const COLORREF removalInk = m_removalHoverOnly && !emphasized ? colors.muted : colors.danger;
                const COLORREF ink =
                    !enabled ? colors.disabled : (removal ? removalInk : (emphasized ? colors.accent : colors.muted));
                PaintIcon(dc, rect, enabled && m_hasActionColors ? m_actionColors.text : ink);
                if (focus && enabled)
                    dc.DrawFocusRect(rect);
            } else
                dc.DrawText(text, rect,
                            ((GetStyle() & BS_LEFT) ? DT_LEFT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE |
                                DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        dc.SelectObject(oldFont);
    }

protected:
    afx_msg void OnTimer(UINT_PTR id) {
        if (id == 91 && m_loading)
            Invalidate(FALSE);
        else
            CButton::OnTimer(id);
    }

    afx_msg void OnPaint() {
        CPaintDC dc(this);
        Paint(dc);
    }

    afx_msg LRESULT OnPrintClient(WPARAM wp, LPARAM) {
        CDC *dc = CDC::FromHandle(reinterpret_cast<HDC>(wp));
        Paint(*dc);
        return 0;
    }

    afx_msg BOOL OnEraseBkgnd(CDC *) {
        return TRUE;
    }

    afx_msg void OnMouseMove(UINT flags, CPoint point) {
        if (!m_hover) {
            m_hover = true;
            TRACKMOUSEEVENT event = {sizeof(event), TME_LEAVE, m_hWnd, 0};
            TrackMouseEvent(&event);
            Invalidate(FALSE);
        }
        CButton::OnMouseMove(flags, point);
    }

    afx_msg LRESULT OnMouseLeave(WPARAM, LPARAM) {
        m_hover = false;
        Invalidate(FALSE);
        return 0;
    }

    afx_msg void OnSetFocus(CWnd *old) {
        CButton::OnSetFocus(old);
        Invalidate(FALSE);
    }

    afx_msg void OnKillFocus(CWnd *next) {
        CButton::OnKillFocus(next);
        Invalidate(FALSE);
    }

public:
    afx_msg void OnEnable(BOOL enabled) {
        CButton::OnEnable(enabled);
        Invalidate(FALSE);
    }

    void SetLoading(bool value) {
        if (m_loading == value)
            return;
        m_loading = value;
        if (value)
            SetTimer(91, 80, nullptr);
        else
            KillTimer(91);
        Invalidate(FALSE);
    }

    bool Loading() const {
        return m_loading;
    }

    void SetCompactChoice(bool compact = true) {
        m_compactChoice = compact;
        Invalidate(FALSE);
    }

    void SetChoiceDescription(LPCTSTR description) {
        m_choiceDescription = description;
        Invalidate(FALSE);
    }

    void SetChoiceSummary(LPCTSTR status, LPCTSTR summary) {
        m_choiceStatus = status;
        m_choiceSummary = summary;
        Invalidate(FALSE);
    }

    const CString &ChoiceStatus() const {
        return m_choiceStatus;
    }

    const CString &ChoiceSummary() const {
        return m_choiceSummary;
    }

    void SetSelected(bool selected) {
        m_selected = selected;
        SetCheck(selected ? BST_CHECKED : BST_UNCHECKED);
        Invalidate(FALSE);
    }

    bool Selected() const {
        return m_selected;
    }

    void SetActionColors(const UiStyle::ActionColors &colors) {
        m_actionColors = colors;
        m_hasActionColors = true;
        Invalidate(FALSE);
    }

    void SetIcon(Icon icon);

    void SetIconWithText(Icon icon) {
        m_iconWithText = true;
        SetIcon(icon);
        Invalidate(FALSE);
    }

    Icon GetIcon() const {
        return m_icon;
    }

    void SetDisclosureStatus(LPCTSTR status) {
        m_disclosureStatus = status;
        Invalidate(FALSE);
    }

    void SetAccentOutline() {
        m_accentOutline = true;
        Invalidate(FALSE);
    }

    void SetDisclosure() {
        m_disclosure = true;
        m_flat = false;
        Invalidate(FALSE);
    }

    void SetFlat(bool value) {
        m_flat = value;
        Invalidate(FALSE);
    }

    void SetSelectionComplete(bool value) {
        m_selectionComplete = value;
        Invalidate(FALSE);
    }

    bool SelectionComplete() const {
        return m_selectionComplete;
    }

    void SetPrimary(bool value) {
        m_primary = value;
        m_role = value ? UiStyle::ButtonRole::Primary : UiStyle::ButtonRole::Secondary;
        Invalidate(FALSE);
    }

    void SetRemovalHoverOnly(bool value) {
        m_removalHoverOnly = value;
        Invalidate(FALSE);
    }

    void SetRole(UiStyle::ButtonRole role) {
        m_role = role;
        m_primary = role == UiStyle::ButtonRole::Primary;
        Invalidate(FALSE);
    }

    UiStyle::ButtonRole Role() const {
        return m_role;
    }

    void SetSurface(COLORREF color) {
        m_surface = color;
    }
    DECLARE_MESSAGE_MAP()
};
