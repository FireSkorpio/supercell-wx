#pragma once

#include <QIcon>
#include <QString>

namespace scwx::qt::grui
{

namespace color
{
inline constexpr const char* kWindow     = "#06080b";
inline constexpr const char* kPanel      = "#0b0e12";
inline constexpr const char* kToolBar    = "#12161c";
inline constexpr const char* kBorder     = "#1c222b";
inline constexpr const char* kHover      = "#1a2029";
inline constexpr const char* kText       = "#e4e9ef";
inline constexpr const char* kMuted      = "#8a95a3";
inline constexpr const char* kDisabled   = "#4a525d";
inline constexpr const char* kIcon       = "#b7c0cb";
inline constexpr const char* kActive     = "#16324a";
inline constexpr const char* kAccent     = "#4fb3ff";
inline constexpr const char* kGood       = "#4ade80";
inline constexpr const char* kAttention  = "#f5c542";
inline constexpr int         kIconSize   = 16;
} // namespace color

/**
 * Applies the dark theme on top of the theme from the settings dialog, or takes
 * it away when it is turned off.
 */
void ApplyThemeOverride();

/**
 * Creates a 16x16 line icon.
 *
 * @param [in] shapes SVG shapes drawn in a 16x16 box
 */
QIcon MakeIcon(const QString& shapes);

/** Hover label of one sentence. */
QString MakeToolTip(const QString& text);

/** Hover label: what something is called, and what it is or does. */
QString MakeToolTip(const QString& name, const QString& description);

} // namespace scwx::qt::grui
