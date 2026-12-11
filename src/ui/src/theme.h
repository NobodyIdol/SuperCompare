#pragma once

#include <QColor>
#include <QObject>
#include <QString>

class QApplication;

namespace sc::ui {

/// The colour schemes the application ships with.
enum class ThemeMode {
  Dark,   ///< The original dark theme.
  Light,  ///< Day mode: warm pale-yellow surfaces with a golden accent.
};

/// Notifier for widgets that cache token colours in their own style sheets,
/// icons or item-model colours. Anything that paints with the tokens directly
/// follows a theme change without help; this signal is only for the caches.
class ThemeNotifier final : public QObject {
  Q_OBJECT

 public:
  static ThemeNotifier& instance();

 signals:
  void themeChanged();

 private:
  ThemeNotifier() = default;
};

/// Design tokens of the current theme.
///
/// They are runtime values rewritten by applyTheme() rather than compile-time
/// constants, so a theme switch only has to re-polish the widgets that cached
/// them. Painting code reads these directly and therefore follows the switch.
namespace tokens {

// Surfaces.
inline QString kBackground;
inline QString kSurface;
inline QString kSurfaceHover;
inline QString kSurfaceSunken;
inline QString kBorder;
inline QString kBorderStrong;

// Text.
inline QString kText;
inline QString kTextDim;
inline QString kTextDisabled;

// Accent.
inline QString kAccent;
inline QString kAccentHover;
inline QString kAccentPressed;
inline QString kSelection;
/// Text drawn on top of kAccent / kSelection; white in the dark theme, a dark
/// brown in day mode where the yellow is too bright for white text.
inline QString kOnAccent;
inline QString kOnSelection;

// Entry status colours (foreground).
inline QString kStatusDifferent;
inline QString kStatusNewer;
inline QString kStatusOlder;
inline QString kStatusLeftOnly;
inline QString kStatusRightOnly;
inline QString kStatusError;

// Metrics (theme independent).
inline constexpr int kRadius = 6;
inline constexpr int kUiFontPx = 13;
inline constexpr int kMonoFontPx = 12;

}  // namespace tokens

/// The complete application style sheet for the current tokens.
QString styleSheet();

/// Where the style sheet template was read from: the packaged
/// `<exe>/ui-pack/theme/base.qss` when it exists, the embedded copy
/// (`:/ui-pack/theme/base.qss`) otherwise, or `(missing)` when neither could be
/// read. `--diagnose` prints it, which is also how a ui-pack update is verified.
QString styleSheetSource();

/// Applies `mode` to `app`: the Fusion style, palette, font and style sheet,
/// then publishes the colours through the tokens and notifies the caches.
void applyTheme(QApplication& app, ThemeMode mode);

/// The theme last applied through applyTheme().
ThemeMode currentThemeMode();

/// The colour scheme the operating system reports, or Dark when it does not
/// report one.
ThemeMode systemThemeMode();

/// Persisted preference: an explicit theme plus a "follow the OS" flag.
struct ThemePreference {
  ThemeMode mode = ThemeMode::Dark;
  bool followSystem = false;
};

/// The preference stored in QSettings (dark theme when nothing is stored).
ThemePreference themePreference();

/// Stores `preference` in QSettings. Does not apply it.
void setThemePreference(const ThemePreference& preference);

/// Applies themePreference(): the OS scheme when following it, the stored
/// explicit theme otherwise.
void applySavedTheme(QApplication& app);

}  // namespace sc::ui
