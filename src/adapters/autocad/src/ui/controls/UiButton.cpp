#include "autocad/ui/controls/UiButton.h"

BEGIN_MESSAGE_MAP(UiButton, CButton)
ON_WM_PAINT()
ON_WM_TIMER()
ON_WM_ERASEBKGND()
ON_WM_MOUSEMOVE()
ON_WM_SETFOCUS()
ON_WM_KILLFOCUS()
ON_WM_ENABLE()
ON_MESSAGE(WM_MOUSELEAVE, OnMouseLeave)
ON_MESSAGE(WM_PRINTCLIENT, OnPrintClient)
END_MESSAGE_MAP()

namespace {
// Resolve beside this DLL/EXE rather than using AutoCAD's working directory.
void IconModuleAnchor() {
}

std::wstring IconAssetPath(const wchar_t *name) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&IconModuleAnchor), &module))
        return {};
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size())
        return {};
    path.resize(length);
    const auto separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos)
        return {};
    return path.substr(0, separator + 1) + L"icons\\" + name;
}
} // namespace

void UiButton::SetIcon(Icon icon) {
    const wchar_t *asset = nullptr;
    switch (icon) {
    case Icon::Eye:
        asset = L"eye.png";
        break;
    case Icon::EyeOff:
        asset = L"eye-off.png";
        break;
    case Icon::SingleLevel:
        asset = L"scope-single-level.png";
        break;
    case Icon::MultiLevel:
        asset = L"scope-multi-level.png";
        break;
    case Icon::Risers:
        asset = L"risers.png";
        break;
    case Icon::Delete:
        asset = L"delete.png";
        break;
    case Icon::Edit:
        asset = L"edit.png";
        break;
    default:
        break;
    }
    if (icon == m_icon && (m_iconImage || !asset))
        return;
    m_icon = icon;
    m_iconImage.reset();
    if (asset) {
        const auto path = IconAssetPath(asset);
        auto image = std::make_unique<Gdiplus::Bitmap>(path.c_str());
        if (image->GetLastStatus() == Gdiplus::Ok)
            m_iconImage = std::move(image);
    }
    Invalidate(FALSE);
}

void UiButton::PaintIcon(CDC &dc, const CRect &rect, COLORREF ink) {
    const int x = rect.CenterPoint().x, y = rect.CenterPoint().y;
    auto px = [this](int value) { return UiStyle::Px(m_hWnd, value); };
    if (m_icon == Icon::Close) {
        // A native vector icon remains sharp at every palette DPI and needs no font glyph.
        CPen pen(PS_SOLID, max(1, px(2)), ink);
        auto *previous = dc.SelectObject(&pen);
        const int extent = px(4);
        dc.MoveTo(x - extent, y - extent);
        dc.LineTo(x + extent + 1, y + extent + 1);
        dc.MoveTo(x - extent, y + extent);
        dc.LineTo(x + extent + 1, y - extent - 1);
        dc.SelectObject(previous);
        return;
    }
    if (m_icon == Icon::More) {
        CPen pen(PS_SOLID, 1, ink);
        CBrush dots(ink);
        auto *oldPen = dc.SelectObject(&pen);
        auto *oldBrush = dc.SelectObject(&dots);
        for (int offset = -5; offset <= 5; offset += 5)
            dc.Ellipse(x - px(1), y + px(offset) - px(1), x + px(2), y + px(offset) + px(2));
        dc.SelectObject(oldBrush);
        dc.SelectObject(oldPen);
        return;
    }
    if (!m_iconImage)
        return;
    Gdiplus::Graphics graphics(dc.GetSafeHdc());
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    // Preserve PNG transparency while applying the native button state color.
    Gdiplus::ColorMatrix tint = {{{0, 0, 0, 0, 0},
                                  {0, 0, 0, 0, 0},
                                  {0, 0, 0, 0, 0},
                                  {0, 0, 0, 1, 0},
                                  {GetRValue(ink) / 255.f, GetGValue(ink) / 255.f, GetBValue(ink) / 255.f, 0, 1}}};
    Gdiplus::ImageAttributes attributes;
    attributes.SetColorMatrix(&tint);
    const int size = px(m_icon == Icon::SingleLevel || m_icon == Icon::MultiLevel || m_icon == Icon::Risers ? 24 : 18);
    graphics.DrawImage(m_iconImage.get(), Gdiplus::Rect(x - size / 2, y - size / 2, size, size), 0, 0,
                       m_iconImage->GetWidth(), m_iconImage->GetHeight(), Gdiplus::UnitPixel, &attributes);
}

void UiButton::PaintIconWithText(CDC &dc, const CRect &rect, const CString &text, COLORREF ink) {
    const int iconWidth = UiStyle::Px(m_hWnd, 18), gap = UiStyle::Px(m_hWnd, 8);
    const int textWidth = min(dc.GetTextExtent(text).cx, max(0, rect.Width() - iconWidth - gap));
    const int left = rect.CenterPoint().x - (iconWidth + gap + textWidth) / 2;
    CRect icon(left, rect.top, left + iconWidth, rect.bottom);
    PaintIcon(dc, icon, ink);
    CRect caption(icon.right + gap, rect.top, icon.right + gap + textWidth, rect.bottom);
    dc.DrawText(text, caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

void UiButton::PaintChoice(CDC &dc, const CRect &bounds, COLORREF surface) {
    const auto &colors = UiStyle::Colors(m_hWnd);
    const bool enabled = IsWindowEnabled() != FALSE, focus = (GetState() & BST_FOCUS) != 0;
    auto px = [this](int value) { return UiStyle::Px(m_hWnd, value); };
    const auto base = UiStyle::SecondarySurface(colors);
    COLORREF fill = m_selected ? UiStyle::Blend(base, colors.accent, 6) : base;
    if (enabled && m_hover && !m_selected)
        fill = UiStyle::Blend(fill, colors.accent, 8);
    if (enabled && (GetState() & BST_PUSHED))
        fill = UiStyle::Blend(fill, colors.input, 18);
    dc.FillSolidRect(bounds, surface);
    UiStyle::Rounded(dc, bounds, fill, (m_selected || focus) ? colors.accent : colors.border, px(12));
    const int left = bounds.left + px(14), right = bounds.right - px(14);
    const COLORREF accent = enabled ? colors.accent : colors.disabled;
    PaintIcon(dc, CRect(left, bounds.top + px(14), left + px(24), bounds.top + px(38)),
              m_selected ? accent : (enabled ? colors.text : colors.disabled));
    CRect title(left, bounds.top + px(46), right, bounds.top + px(70));
    CString caption;
    GetWindowText(caption);
    dc.SetTextColor(enabled ? colors.bright : colors.disabled);
    dc.DrawText(caption, title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (!m_descriptionFont.GetSafeHandle()) {
        LOGFONT font{};
        GetFont()->GetLogFont(&font);
        font.lfWeight = FW_NORMAL;
        lstrcpyn(font.lfFaceName, Fonts::Face(FW_NORMAL), LF_FACESIZE);
        m_descriptionFont.CreateFontIndirect(&font);
    }
    auto *oldFont = dc.SelectObject(&m_descriptionFont);
    if (!m_choiceStatus.IsEmpty()) {
        const COLORREF ink = !enabled ? colors.disabled : UiStyle::ConfigurationStatusInk(colors, m_choiceStatus);
        const int width = dc.GetTextExtent(m_choiceStatus).cx + px(16);
        CRect badge(right - width, bounds.top + px(14), right, bounds.top + px(38));
        const auto badgeFill = UiStyle::Blend(fill, ink, 12);
        UiStyle::Rounded(dc, badge, badgeFill, badgeFill, px(12));
        dc.SetTextColor(ink);
        dc.DrawText(m_choiceStatus, badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    CRect description(left, bounds.top + px(78), right,
                      m_choiceStatus.IsEmpty() ? bounds.bottom - px(12) : bounds.top + px(136));
    dc.SetTextColor(enabled ? colors.muted : colors.disabled);
    dc.DrawText(m_choiceDescription, description, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    dc.SelectObject(oldFont);
    if (!m_choiceStatus.IsEmpty()) {
        CRect summary(left, bounds.top + px(148), right, bounds.bottom - px(12));
        dc.SetTextColor(enabled ? colors.bright : colors.disabled);
        dc.DrawText(m_choiceSummary, summary, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
}
