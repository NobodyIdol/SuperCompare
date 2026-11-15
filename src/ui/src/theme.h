#pragma once

#include <QColor>
#include <QString>

class QApplication;

namespace sc::ui {

/// Design tokens for the SuperCompare dark theme.
///
/// Defined once here (as `constexpr` C++ strings) so the stylesheet, the
/// palette and the item model all agree on the same colours.
namespace tokens {

// Surfaces.
inline constexpr char kBackground[] = "#1E1F22";
inline constexpr char kSurface[] = "#2B2D30";
inline constexpr char kSurfaceHover[] = "#32353A";
inline constexpr char kSurfaceSunken[] = "#26282B";
inline constexpr char kBorder[] = "#3C3F41";
inline constexpr char kBorderStrong[] = "#4A4D52";

// Text.
inline constexpr char kText[] = "#DFE1E5";
inline constexpr char kTextDim[] = "#9DA0A7";
inline constexpr char kTextDisabled[] = "#6B6E76";

// Accent.
inline constexpr char kAccent[] = "#4C8DFF";
inline constexpr char kAccentHover[] = "#639BFF";
inline constexpr char kAccentPressed[] = "#3A7AE0";
inline constexpr char kSelection[] = "#2D3E5C";

// Entry status colours (foreground).
inline constexpr char kStatusDifferent[] = "#F14C4C";
inline constexpr char kStatusNewer[] = "#D29922";
inline constexpr char kStatusOlder[] = "#D29922";
inline constexpr char kStatusLeftOnly[] = "#4C8DFF";
inline constexpr char kStatusRightOnly[] = "#B180D7";
inline constexpr char kStatusError[] = "#8B949E";

// Metrics.
inline constexpr int kRadius = 6;
inline constexpr int kUiFontPx = 13;
inline constexpr int kMonoFontPx = 12;

}  // namespace tokens

/// The complete application style sheet for the dark theme.
QString styleSheet();

/// Installs a Fusion-based dark palette and the 13px UI font on `app`.
///
/// Fusion is forced so that style-sheet styling and the palette agree on every
/// widget; the native Windows style paints several controls with its own
/// hard-coded light colours regardless of the palette.
void applyDarkPalette(QApplication& app);

}  // namespace sc::ui
