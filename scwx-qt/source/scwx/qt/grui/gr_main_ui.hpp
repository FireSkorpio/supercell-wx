#pragma once

#include <scwx/qt/grui/gr_panel_link.hpp>
#include <scwx/common/geographic.hpp>
#include <scwx/common/products.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <QByteArray>
#include <QObject>

class QAction;
class QDockWidget;
class QMainWindow;
class QMenu;

namespace scwx::qt::map
{
class MapWidget;
}

namespace scwx::qt::ui
{
class AlertDockWidget;
}

namespace scwx::qt::grui
{

/**
 * What the GR-style interface needs from the main window. Going through this
 * keeps the edits in main_window.cpp to a few lines.
 */
struct MainUiHost
{
   QMainWindow*         window_ {nullptr};
   QDockWidget*         radarToolbox_ {nullptr};
   ui::AlertDockWidget* alertDock_ {nullptr};
   QMenu*               siteFavorites_ {nullptr};

   std::function<map::MapWidget*()>              activeMap_ {};
   std::function<std::vector<map::MapWidget*>()> maps_ {};
   /** The panels that move together with the active one, itself included. */
   std::function<std::vector<map::MapWidget*>()> linkedMaps_ {};

   std::function<void(map::MapWidget*,
                      common::RadarProductGroup,
                      const std::string& productName)>
                                                       selectProduct_ {};
   std::function<void(map::MapWidget*, float)>         selectElevation_ {};
   std::function<void(std::int64_t width, std::int64_t height)> applyGrid_ {};
   /** To call after changing the radar site of the active map. */
   std::function<void()> radarSiteChanged_ {};
};

/**
 * GR-style menus, toolbar, Product/Tilt panel, warnings window and status bar.
 *
 * Controls for features that do not exist yet are created disabled, with a tool
 * tip that says so. They are never left out.
 */
class MainUi : public QObject
{
public:
   explicit MainUi(MainUiHost host);
   ~MainUi() override;

   MainUi(const MainUi&)            = delete;
   MainUi& operator=(const MainUi&) = delete;
   MainUi(MainUi&&)                 = delete;
   MainUi& operator=(MainUi&&)      = delete;

   /** Brings every control in line with the active panel. Cheap to call. */
   void Refresh();

   void UpdateCursor(const common::Coordinate& coordinate);

   /** For changes made outside of this interface, such as the Radar Toolbox. */
   [[nodiscard]] const PanelLink& panel_link() const;

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

/** Whether the main window should use the GR-style interface. */
bool IsLayoutEnabled();

/**
 * Version for QMainWindow::saveState. The two layouts have different docks and
 * toolbars, so one must not restore the state of the other.
 */
int WindowStateVersion();

/** Adds the way back to the GR-style layout to a menu of the original one. */
void AddLayoutSwitch(QMenu* menu);

} // namespace scwx::qt::grui
