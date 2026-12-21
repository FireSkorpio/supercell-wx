#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/qt/grui/gr_settings.hpp>

#include <array>

#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QStyle>
#include <QStyleHints>
#include <QSvgRenderer>

namespace scwx::qt::grui
{

static const QString kStyleSheet_ {QStringLiteral(R"(
QMainWindow { background: @window; }
QMainWindow::separator { background: @border; width: 1px; height: 1px; }
QMenuBar { background: @panel; border-bottom: 1px solid @border; padding: 2px 4px; }
QMenuBar::item { padding: 4px 7px; border-radius: 5px; background: transparent; color: @text; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: @hover; }
QMenuBar::item:disabled { color: @disabled; }
QMenu { background: @panel; border: 1px solid @border; padding: 4px; color: @text; }
QMenu::item { padding: 5px 24px 5px 24px; border-radius: 4px; }
QMenu::item:selected { background: @active; }
QMenu::item:disabled { color: @disabled; background: transparent; }
QMenu::separator { height: 1px; background: @border; margin: 4px 6px; }
QToolBar { background: @toolbar; border: 0; border-bottom: 1px solid @border; spacing: 2px; padding: 4px 6px; }
QToolBar::separator { background: @border; width: 1px; margin: 5px 5px; }
QToolBar QToolButton { border: 0; border-radius: 6px; padding: 5px; background: transparent; color: @text; }
QToolBar QToolButton:hover { background: @hover; }
QToolBar QToolButton:checked, QToolBar QToolButton:pressed { background: @active; }
QToolBar QToolButton:disabled { color: @disabled; background: transparent; }
QDockWidget { color: @muted; }
QDockWidget::title { background: @panel; border-bottom: 1px solid @border; padding: 5px 8px; }
QStatusBar { background: @panel; border-top: 1px solid @border; color: @muted; }
QStatusBar::item { border: 0; }
QHeaderView::section { background: @panel; color: @muted; border: 0; border-bottom: 1px solid @border; padding: 4px 8px; }
QTreeView::indicator { width: 11px; height: 11px; border: 1px solid @muted; border-radius: 3px; }
QTreeView::indicator:checked { background: @accent; border-color: @accent; }
QToolTip { background: @toolbar; color: @text; border: 1px solid @border; padding: 4px; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle { background: #2a323d; border-radius: 4px; margin: 1px; min-height: 24px; min-width: 24px; }
QScrollBar::handle:hover { background: #3a4552; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QSplitter::handle { background: @border; }
)")};

static QString BuildStyleSheet()
{
   QString styleSheet = kStyleSheet_;

   // Names are distinct from one another, so order does not matter
   static const std::array<std::pair<const char*, const char*>, 10> kColors_ {
      {{"@window", color::kWindow},
       {"@panel", color::kPanel},
       {"@toolbar", color::kToolBar},
       {"@border", color::kBorder},
       {"@hover", color::kHover},
       {"@text", color::kText},
       {"@muted", color::kMuted},
       {"@disabled", color::kDisabled},
       {"@active", color::kActive},
       {"@accent", color::kAccent}}};

   for (const auto& [name, value] : kColors_)
   {
      styleSheet.replace(QLatin1String {name}, QLatin1String {value});
   }

   return styleSheet;
}

static QPalette BuildPalette()
{
   const QColor window {color::kPanel};
   const QColor base {color::kWindow};
   const QColor text {color::kText};
   const QColor muted {color::kMuted};
   const QColor disabled {color::kDisabled};
   const QColor button {color::kToolBar};

   QPalette palette {button, window};

   palette.setColor(QPalette::Window, window);
   palette.setColor(QPalette::WindowText, text);
   palette.setColor(QPalette::Base, base);
   palette.setColor(QPalette::AlternateBase, QColor {color::kToolBar});
   palette.setColor(QPalette::Text, text);
   palette.setColor(QPalette::Button, button);
   palette.setColor(QPalette::ButtonText, text);
   palette.setColor(QPalette::BrightText, Qt::white);
   palette.setColor(QPalette::PlaceholderText, muted);
   palette.setColor(QPalette::ToolTipBase, button);
   palette.setColor(QPalette::ToolTipText, text);
   palette.setColor(QPalette::Highlight, QColor {color::kActive});
   palette.setColor(QPalette::HighlightedText, text);
   palette.setColor(QPalette::Accent, QColor {color::kAccent});
   palette.setColor(QPalette::Link, QColor {color::kAccent});
   palette.setColor(QPalette::LinkVisited, QColor {color::kAccent});

   for (const auto role : {QPalette::WindowText,
                           QPalette::Text,
                           QPalette::ButtonText,
                           QPalette::HighlightedText})
   {
      palette.setColor(QPalette::Disabled, role, disabled);
   }

   return palette;
}

void ApplyThemeOverride()
{
   static bool applied = false;

   const auto& grSettings = GrSettings::Instance();
   const bool  enabled    = grSettings.layout_enabled().GetValue() &&
                        grSettings.dark_theme().GetStagedOrValue();

   if (enabled)
   {
      QApplication::setStyle(QStringLiteral("fusion"));
      QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
      QApplication::setPalette(BuildPalette());
      qApp->setStyleSheet(BuildStyleSheet());
   }
   else if (applied)
   {
      qApp->setStyleSheet({});
   }

   applied = enabled;
}

static QPixmap
RenderIcon(const QString& shapes, const char* iconColor, int scale)
{
   const QString svg =
      QStringLiteral(
         "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16' "
         "fill='none' stroke='%1' stroke-width='1.5' stroke-linecap='round' "
         "stroke-linejoin='round'>%2</svg>")
         .arg(QLatin1String {iconColor},
              QString {shapes}.replace(QStringLiteral("currentColor"),
                                       QLatin1String {iconColor}));

   QSvgRenderer renderer {svg.toUtf8()};
   QPixmap      pixmap {color::kIconSize * scale, color::kIconSize * scale};
   pixmap.fill(Qt::transparent);

   QPainter painter {&pixmap};
   renderer.render(&painter);
   painter.end();

   pixmap.setDevicePixelRatio(scale);

   return pixmap;
}

QIcon MakeIcon(const QString& shapes)
{
   QIcon icon {};

   for (const int scale : {1, 2, 3})
   {
      icon.addPixmap(
         RenderIcon(shapes, color::kIcon, scale), QIcon::Normal, QIcon::Off);
      icon.addPixmap(
         RenderIcon(shapes, color::kAccent, scale), QIcon::Normal, QIcon::On);
      icon.addPixmap(RenderIcon(shapes, color::kDisabled, scale),
                     QIcon::Disabled,
                     QIcon::Off);
      icon.addPixmap(RenderIcon(shapes, color::kDisabled, scale),
                     QIcon::Disabled,
                     QIcon::On);
   }

   return icon;
}

QString MakeToolTip(const QString& text)
{
   return QStringLiteral("<p style='white-space: normal'>%1</p>")
      .arg(text.toHtmlEscaped());
}

QString MakeToolTip(const QString& name, const QString& description)
{
   // Rich text, so that long ones wrap
   return QStringLiteral("<p style='white-space: normal'><b>%1</b><br>%2</p>")
      .arg(name.toHtmlEscaped(), description.toHtmlEscaped());
}

} // namespace scwx::qt::grui
