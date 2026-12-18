#pragma once
#include "autocad/ui/platform/Mfc.h"
#include "autocad/ui/style/Fonts.h"
#include <gdiplus.h>
#include <uxtheme.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")

// Centralized interface styling tokens shared by all native controls. Layout
// and behavior stay in their pages.
namespace UiStyle {
// Graphite + Technical Blue interface tokens. Drawing entity colors are
// independent.
constexpr COLORREF MainBackground = RGB(25, 29, 36); // #191D24
constexpr COLORREF Background = MainBackground;
constexpr COLORREF SectionBackground = RGB(34, 40, 49); // #222831
constexpr COLORREF Panel = RGB(32, 39, 49);             // #202731 navigation
constexpr COLORREF Card = SectionBackground;
constexpr COLORREF Elevated = RGB(43, 51, 62); // #2B333E
constexpr COLORREF Input = RGB(23, 27, 33);    // #171B21
constexpr COLORREF Border = RGB(58, 67, 80);   // #3A4350
constexpr COLORREF Text = RGB(232, 237, 243);  // #E8EDF3
constexpr COLORREF Bright = Text;
constexpr COLORREF Muted = RGB(163, 173, 186);       // #A3ADBA
constexpr COLORREF Disabled = RGB(98, 109, 123);     // #626D7B
constexpr COLORREF Placeholder = RGB(119, 131, 146); // #778392
constexpr COLORREF Blue = RGB(57, 143, 229);         // #398FE5
constexpr COLORREF BlueHover = RGB(85, 162, 240);    // #55A2F0
constexpr COLORREF BluePressed = RGB(40, 118, 197);  // #2876C5
constexpr COLORREF Green = RGB(46, 170, 120);        // #2EAA78
constexpr COLORREF SuccessText = Green;
constexpr COLORREF Danger = RGB(224, 91, 91);       // #E05B5B
constexpr COLORREF Amber = RGB(217, 164, 65);       // #D9A441
constexpr COLORREF Information = RGB(66, 184, 200); // #42B8C8
constexpr COLORREF Purple = Blue;
constexpr int ControlRadius = 6;
inline COLORREF Blend(COLORREF base, COLORREF overlay, int percent) {
  return RGB(
      (GetRValue(base) * (100 - percent) + GetRValue(overlay) * percent) / 100,
      (GetGValue(base) * (100 - percent) + GetGValue(overlay) * percent) / 100,
      (GetBValue(base) * (100 - percent) + GetBValue(overlay) * percent) / 100);
}
enum class ButtonRole { Secondary, Primary, Generation, Removal };
struct ActionColors {
  COLORREF background, hover, pressed, text, border;
};
// Opt-in action treatments; existing controls retain their current appearance.
inline constexpr ActionColors PrimaryAction{Blue, BlueHover, BluePressed,
                                            RGB(255, 255, 255), Blue};
inline constexpr ActionColors GenerationAction{
    Green, RGB(57, 185, 135), RGB(37, 139, 99), RGB(255, 255, 255), Green};
inline constexpr ActionColors SecondaryAction{Elevated, RGB(52, 62, 75),
                                              RGB(37, 45, 55), Text, Border};
inline constexpr ActionColors DestructiveAction{
    RGB(42, 32, 37), RGB(57, 36, 42), RGB(72, 38, 44), Danger, Danger};
// A visual treatment can be scoped to a page without changing its controls or
// state.
struct VisualStyle {
  COLORREF background, section, panel, card, input, border, text, bright, muted,
      disabled;
  COLORREF accent, green, success, danger, amber, sectionBorder, badge;
  bool darkPrimaryText = false;
  // Additional presentation tokens used by shared native controls.
  COLORREF elevated = CLR_INVALID, placeholder = CLR_INVALID;
  COLORREF accentHover = CLR_INVALID, accentPressed = CLR_INVALID,
           information = CLR_INVALID;
};
// One shared application style keeps all panels and native controls consistent.
inline const VisualStyle GraphiteTechnicalBlueStyle = [] {
  VisualStyle style{};
  style.background = Background;
  style.section = SectionBackground;
  style.card = Card;
  style.elevated = style.badge = Elevated;
  style.panel = Panel;
  style.input = Input;
  style.border = style.sectionBorder = Border;
  style.text = Text;
  style.bright = Bright;
  style.muted = Muted;
  style.disabled = Disabled;
  style.placeholder = Placeholder;
  style.accent = Blue;
  style.accentHover = BlueHover;
  style.accentPressed = BluePressed;
  style.green = Green;
  style.success = SuccessText;
  style.amber = Amber;
  style.danger = Danger;
  style.information = Information;
  return style;
}();
inline const VisualStyle &DefaultStyle = GraphiteTechnicalBlueStyle;
inline COLORREF PlaceholderInk(const VisualStyle &style) {
  return style.placeholder == CLR_INVALID ? style.muted : style.placeholder;
}
inline COLORREF SecondarySurface(const VisualStyle &style) {
  return style.elevated == CLR_INVALID ? style.panel : style.elevated;
}
inline const VisualStyle &Colors(HWND window) {
  for (HWND current = window; current; current = ::GetParent(current))
    if (auto *style = reinterpret_cast<const VisualStyle *>(
            ::GetProp(current, L"DuctVisualStyle")))
      return *style;
  return DefaultStyle;
}
inline void SetVisualStyle(CWnd &window, const VisualStyle &style) {
  ::SetProp(window.m_hWnd, L"DuctVisualStyle",
            reinterpret_cast<HANDLE>(const_cast<VisualStyle *>(&style)));
}
inline ULONG_PTR graphicsToken = 0;
inline bool StartGraphics() {
  if (graphicsToken)
    return true;
  Gdiplus::GdiplusStartupInput startup;
  return Gdiplus::GdiplusStartup(&graphicsToken, &startup, nullptr) ==
         Gdiplus::Ok;
}
inline void StopGraphics() {
  if (graphicsToken) {
    Gdiplus::GdiplusShutdown(graphicsToken);
    graphicsToken = 0;
  }
}
inline Gdiplus::Color Color(COLORREF color) {
  return Gdiplus::Color(255, GetRValue(color), GetGValue(color),
                        GetBValue(color));
}
inline void Rounded(CDC &dc, const CRect &rect, COLORREF fill, COLORREF border,
                    int radius) {
  if (rect.Width() < 2 || rect.Height() < 2)
    return;
  if (!graphicsToken) {
    CBrush brush(fill);
    CPen pen(PS_SOLID, 1, border);
    auto oldBrush = dc.SelectObject(&brush);
    auto oldPen = dc.SelectObject(&pen);
    dc.RoundRect(rect, CPoint(radius * 2, radius * 2));
    dc.SelectObject(oldBrush);
    dc.SelectObject(oldPen);
    return;
  }
  Gdiplus::Graphics graphics(dc.GetSafeHdc());
  graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  const float x = static_cast<float>(rect.left) + 0.5f,
              y = static_cast<float>(rect.top) + 0.5f;
  const float w = static_cast<float>(rect.Width()) - 1,
              h = static_cast<float>(rect.Height()) - 1;
  const float diameter = min(static_cast<float>(radius * 2), min(w, h));
  Gdiplus::GraphicsPath path;
  path.AddArc(x, y, diameter, diameter, 180, 90);
  path.AddArc(x + w - diameter, y, diameter, diameter, 270, 90);
  path.AddArc(x + w - diameter, y + h - diameter, diameter, diameter, 0, 90);
  path.AddArc(x, y + h - diameter, diameter, diameter, 90, 90);
  path.CloseFigure();
  Gdiplus::SolidBrush brush(Color(fill));
  Gdiplus::Pen pen(Color(border), 1.0f);
  graphics.FillPath(&brush, &path);
  graphics.DrawPath(&pen, &path);
}
inline void Spinner(CDC &dc, const CRect &rect, COLORREF ink) {
  Gdiplus::Graphics graphics(dc.GetSafeHdc());
  graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  Gdiplus::Pen pen(Color(ink), 2.f);
  const float angle = static_cast<float>((GetTickCount64() / 4) % 360);
  graphics.DrawArc(&pen, static_cast<float>(rect.left + 2),
                   static_cast<float>(rect.top + 2),
                   static_cast<float>(rect.Width() - 4),
                   static_cast<float>(rect.Height() - 4), angle, 260.f);
}
inline COLORREF NetworkStatusInk(const VisualStyle &style,
                                 const CString &status) {
  // Preserve the existing styles until they opt into the expanded palette.
  if (style.information == CLR_INVALID)
    return status == L"Registered" || status == L"Analyzed" ? style.success
                                                            : style.amber;
  if (status == L"Registered" || status == L"Analyzed" ||
      status == L"Generated")
    return style.success;
  if (status == L"Failed" || status == L"Error")
    return style.danger;
  if (status == L"Inconsistent" || status == L"Incomplete")
    return style.amber;
  return style.information;
}
inline COLORREF ConfigurationStatusInk(const VisualStyle &colors,
                                       const CString &status) {
  return status == L"Configured"
             ? colors.success
             : (status == L"Incomplete" ? colors.amber : colors.muted);
}
inline int Px(HWND window, int value) {
  const int dpi = GetDpiForWindow(window);
  return MulDiv(value, dpi ? dpi : 96, 96);
}
inline COLORREF ControlSurface(HWND window, COLORREF fallback = Background) {
  const auto &style = Colors(window);
  return ::GetProp(window, L"FormSectionSurface")
             ? style.section
             : (fallback == Background ? style.background : fallback);
}
inline void Surface(CWnd &control) {
  ::SetProp(control.m_hWnd, L"NetworkCardSurface", reinterpret_cast<HANDLE>(1));
}
inline void TextColor(CWnd &control, COLORREF color) {
  ::SetProp(control.m_hWnd, L"NetworkTextColor",
            reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(color) + 1));
}
} // namespace UiStyle
