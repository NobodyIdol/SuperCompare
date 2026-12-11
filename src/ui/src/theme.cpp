#include "theme.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QPalette>
#include <QSettings>
#include <QStringList>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QtGlobal>

#include <algorithm>

namespace sc::ui {
namespace {

/// One colour scheme, as literal colours. The tokens above are filled from the
/// selected palette, so the style sheet, the palette and the painting code all
/// agree on the same values.
struct Palette {
  const char* background;
  const char* surface;
  const char* surfaceHover;
  const char* surfaceSunken;
  const char* border;
  const char* borderStrong;
  const char* text;
  const char* textDim;
  const char* textDisabled;
  const char* accent;
  const char* accentHover;
  const char* accentPressed;
  const char* selection;
  const char* onAccent;
  const char* onSelection;
  const char* statusDifferent;
  const char* statusNewer;
  const char* statusOlder;
  const char* statusLeftOnly;
  const char* statusRightOnly;
  const char* statusError;
};

constexpr Palette kDarkPalette{
    /* background      */ "#1E1F22",
    /* surface         */ "#2B2D30",
    /* surfaceHover    */ "#32353A",
    /* surfaceSunken   */ "#26282B",
    /* border          */ "#3C3F41",
    /* borderStrong    */ "#4A4D52",
    /* text            */ "#DFE1E5",
    /* textDim         */ "#9DA0A7",
    /* textDisabled    */ "#6B6E76",
    /* accent          */ "#4C8DFF",
    /* accentHover     */ "#639BFF",
    /* accentPressed   */ "#3A7AE0",
    /* selection       */ "#2D3E5C",
    /* onAccent        */ "#FFFFFF",
    /* onSelection     */ "#FFFFFF",
    /* statusDifferent */ "#F14C4C",
    /* statusNewer     */ "#D29922",
    /* statusOlder     */ "#D29922",
    /* statusLeftOnly  */ "#4C8DFF",
    /* statusRightOnly */ "#B180D7",
    /* statusError     */ "#8B949E",
};

/// Day mode: warm pale-yellow surfaces with a golden accent. The accent is a
/// bright yellow, so text drawn on it is dark brown rather than white.
constexpr Palette kLightPalette{
    /* background      */ "#FBF7E8",
    /* surface         */ "#FFFFFF",
    /* surfaceHover    */ "#FFF3CF",
    /* surfaceSunken   */ "#F4EDD8",
    /* border          */ "#E2D6AE",
    /* borderStrong    */ "#C8B77C",
    /* text            */ "#2F2A1C",
    /* textDim         */ "#7A7053",
    /* textDisabled    */ "#A79D82",
    /* accent          */ "#F2C230",
    /* accentHover     */ "#F7D25C",
    /* accentPressed   */ "#DDA91B",
    /* selection       */ "#FFE9A8",
    /* onAccent        */ "#3A2E08",
    /* onSelection     */ "#3A2E08",
    /* statusDifferent */ "#C0392B",
    /* statusNewer     */ "#A8760A",
    /* statusOlder     */ "#A8760A",
    /* statusLeftOnly  */ "#1F63C4",
    /* statusRightOnly */ "#7B4EA8",
    /* statusError     */ "#8A8578",
};

const Palette& paletteFor(ThemeMode mode) {
  return mode == ThemeMode::Light ? kLightPalette : kDarkPalette;
}

void publishTokens(const Palette& palette) {
  tokens::kBackground = QString::fromLatin1(palette.background);
  tokens::kSurface = QString::fromLatin1(palette.surface);
  tokens::kSurfaceHover = QString::fromLatin1(palette.surfaceHover);
  tokens::kSurfaceSunken = QString::fromLatin1(palette.surfaceSunken);
  tokens::kBorder = QString::fromLatin1(palette.border);
  tokens::kBorderStrong = QString::fromLatin1(palette.borderStrong);
  tokens::kText = QString::fromLatin1(palette.text);
  tokens::kTextDim = QString::fromLatin1(palette.textDim);
  tokens::kTextDisabled = QString::fromLatin1(palette.textDisabled);
  tokens::kAccent = QString::fromLatin1(palette.accent);
  tokens::kAccentHover = QString::fromLatin1(palette.accentHover);
  tokens::kAccentPressed = QString::fromLatin1(palette.accentPressed);
  tokens::kSelection = QString::fromLatin1(palette.selection);
  tokens::kOnAccent = QString::fromLatin1(palette.onAccent);
  tokens::kOnSelection = QString::fromLatin1(palette.onSelection);
  tokens::kStatusDifferent = QString::fromLatin1(palette.statusDifferent);
  tokens::kStatusNewer = QString::fromLatin1(palette.statusNewer);
  tokens::kStatusOlder = QString::fromLatin1(palette.statusOlder);
  tokens::kStatusLeftOnly = QString::fromLatin1(palette.statusLeftOnly);
  tokens::kStatusRightOnly = QString::fromLatin1(palette.statusRightOnly);
  tokens::kStatusError = QString::fromLatin1(palette.statusError);
}

QPalette buildPalette(const Palette& colors) {
  const auto color = [](const char* value) { return QColor::fromString(QLatin1String(value)); };

  const QColor background = color(colors.background);
  const QColor surface = color(colors.surface);
  const QColor surfaceSunken = color(colors.surfaceSunken);
  const QColor border = color(colors.border);
  const QColor text = color(colors.text);
  const QColor textDim = color(colors.textDim);
  const QColor textDisabled = color(colors.textDisabled);
  const QColor accent = color(colors.accent);
  const QColor accentPressed = color(colors.accentPressed);
  const QColor selection = color(colors.selection);
  const QColor onSelection = color(colors.onSelection);

  QPalette palette;
  palette.setColor(QPalette::Window, background);
  palette.setColor(QPalette::WindowText, text);
  palette.setColor(QPalette::Base, background);
  palette.setColor(QPalette::AlternateBase, surface);
  palette.setColor(QPalette::ToolTipBase, surface);
  palette.setColor(QPalette::ToolTipText, text);
  palette.setColor(QPalette::Text, text);
  palette.setColor(QPalette::PlaceholderText, textDisabled);
  palette.setColor(QPalette::Button, surface);
  palette.setColor(QPalette::ButtonText, text);
  palette.setColor(QPalette::BrightText, QColor(Qt::white));
  palette.setColor(QPalette::Light, border);
  palette.setColor(QPalette::Midlight, surface);
  palette.setColor(QPalette::Dark, background);
  palette.setColor(QPalette::Mid, border);
  palette.setColor(QPalette::Shadow, QColor(0x11, 0x12, 0x14));
  palette.setColor(QPalette::Highlight, selection);
  palette.setColor(QPalette::HighlightedText, onSelection);
  palette.setColor(QPalette::Link, accent);
  palette.setColor(QPalette::LinkVisited, accentPressed);

  palette.setColor(QPalette::Disabled, QPalette::WindowText, textDim);
  palette.setColor(QPalette::Disabled, QPalette::Text, textDisabled);
  palette.setColor(QPalette::Disabled, QPalette::ButtonText, textDisabled);
  palette.setColor(QPalette::Disabled, QPalette::Highlight, surfaceSunken);
  palette.setColor(QPalette::Disabled, QPalette::HighlightedText, textDisabled);
  return palette;
}

QFont buildFont(const QFont& current) {
  QFont font = current;
  font.setFamilies(QStringList{QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei UI"),
                               QStringLiteral("Microsoft YaHei"),
                               QStringLiteral("Noto Sans CJK SC")});
  font.setPixelSize(tokens::kUiFontPx);
  return font;
}

/// Replaces every `@name@` placeholder in the style sheet with its token value.
QString substituteTokens(QString qss) {
  struct Pair {
    const char* placeholder;
    const QString* value;
  };
  const Pair pairs[] = {
      {"@bg@", &tokens::kBackground},
      {"@surface@", &tokens::kSurface},
      {"@surfaceHover@", &tokens::kSurfaceHover},
      {"@surfaceSunken@", &tokens::kSurfaceSunken},
      {"@border@", &tokens::kBorder},
      {"@borderStrong@", &tokens::kBorderStrong},
      {"@text@", &tokens::kText},
      {"@textDim@", &tokens::kTextDim},
      {"@textDisabled@", &tokens::kTextDisabled},
      {"@accent@", &tokens::kAccent},
      {"@accentHover@", &tokens::kAccentHover},
      {"@accentPressed@", &tokens::kAccentPressed},
      {"@selection@", &tokens::kSelection},
      {"@onAccent@", &tokens::kOnAccent},
      {"@onSelection@", &tokens::kOnSelection},
      {"@statusDifferent@", &tokens::kStatusDifferent},
      {"@statusNewer@", &tokens::kStatusNewer},
  };
  for (const auto& pair : pairs) {
    qss.replace(QLatin1String(pair.placeholder), *pair.value);
  }
  return qss;
}

/// Where the style sheet template was read from; see styleSheetSource().
QString g_styleSheetSource;

/// The style sheet template, before token substitution.
///
/// The packaged copy under `<exe>/ui-pack/theme/base.qss` wins, so a ui-pack can
/// restyle the whole application without rebuilding it. The copy embedded in the
/// executable (:/ui-pack/theme/base.qss) is the fallback: a deleted or damaged
/// pack must never leave the UI unstyled.
QString styleSheetTemplate() {
  const QString external =
      QCoreApplication::applicationDirPath() + QStringLiteral("/ui-pack/theme/base.qss");
  const QString embedded = QStringLiteral(":/ui-pack/theme/base.qss");

  for (const QString& path : {external, embedded}) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      continue;
    }
    const QString text = QString::fromUtf8(file.readAll());
    if (text.trimmed().isEmpty()) {
      continue;
    }
    g_styleSheetSource = path;
    return text;
  }

  g_styleSheetSource = QStringLiteral("(missing)");
  return QString();
}

ThemeMode g_currentMode = ThemeMode::Dark;

}  // namespace

ThemeNotifier& ThemeNotifier::instance() {
  static ThemeNotifier notifier;
  return notifier;
}

QString styleSheet() { return substituteTokens(styleSheetTemplate()); }

QString styleSheetSource() { return g_styleSheetSource; }

void applyTheme(QApplication& app, ThemeMode mode) {
  const Palette& palette = paletteFor(mode);
  g_currentMode = mode;
  publishTokens(palette);

  // Fusion honours the palette and the style sheet consistently; the native
  // Windows style hard-codes colours for several controls. Re-creating it on
  // every switch is what makes a theme change repaint every widget.
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    app.setStyle(fusion);
  }
  app.setPalette(buildPalette(palette));
  app.setFont(buildFont(app.font()));
  app.setStyleSheet(styleSheet());

  emit ThemeNotifier::instance().themeChanged();
}

ThemeMode currentThemeMode() { return g_currentMode; }

ThemeMode systemThemeMode() {
  const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
  return scheme == Qt::ColorScheme::Light ? ThemeMode::Light : ThemeMode::Dark;
}

ThemePreference themePreference() {
  QSettings settings;
  settings.beginGroup(QStringLiteral("theme"));
  ThemePreference preference;
  preference.followSystem = settings.value(QStringLiteral("followSystem"), false).toBool();
  const QString mode = settings.value(QStringLiteral("mode"), QStringLiteral("dark")).toString();
  preference.mode = mode == QStringLiteral("light") ? ThemeMode::Light : ThemeMode::Dark;
  return preference;
}

void setThemePreference(const ThemePreference& preference) {
  QSettings settings;
  settings.beginGroup(QStringLiteral("theme"));
  settings.setValue(QStringLiteral("followSystem"), preference.followSystem);
  settings.setValue(QStringLiteral("mode"),
                    preference.mode == ThemeMode::Light ? QStringLiteral("light")
                                                        : QStringLiteral("dark"));
}

void applySavedTheme(QApplication& app) {
  const ThemePreference preference = themePreference();
  applyTheme(app, preference.followSystem ? systemThemeMode() : preference.mode);
}

}  // namespace sc::ui
