#pragma once

#include <scwx/qt/grui/gr_custom_products.hpp>
#include <scwx/qt/grui/gr_freezing_level.hpp>
#include <scwx/qt/grui/gr_precip_types.hpp>
#include <scwx/qt/grui/gr_products.hpp>
#include <scwx/qt/grui/gr_storm_motion.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QDockWidget>

class QGridLayout;
class QLabel;
class QPushButton;

namespace scwx::qt::grui
{

struct Readout;

/** The Product/Tilt panel on the right side of the window. */
class ProductPanel : public QDockWidget
{
public:
   explicit ProductPanel(QWidget* parent = nullptr);
   ~ProductPanel() override = default;

   void SetProductHandler(std::function<void(const Product&)> handler);
   void SetCustomProductHandler(
      std::function<void(common::Level2Product)> handler);
   void SetTiltHandler(std::function<void(const Tilt&)> handler);

   void Update(map::MapWidget* map);
   void UpdateReadout(const Readout& readout);

private:
   void UpdateStormMotion(const std::optional<StormMotion::Current>& motion);
   void UpdateFreezingLevel(const std::optional<FreezingLevels::Current>& level);
   void UpdatePrecipTypes(const map::MapWidget* map, const Product* active);
   void UpdateCustomProducts(const map::MapWidget* map);
   void UpdateTilts(const std::vector<Tilt>& tilts);

   std::function<void(const Product&)> productHandler_ {};
   std::function<void(common::Level2Product)> customProductHandler_ {};
   std::function<void(const Tilt&)>    tiltHandler_ {};

   std::shared_ptr<StormMotion>    stormMotion_ {StormMotion::Instance()};
   std::shared_ptr<FreezingLevels> freezingLevels_ {FreezingLevels::Instance()};
   std::shared_ptr<PrecipTypes>    precipTypes_ {PrecipTypes::Instance()};

   std::shared_ptr<CustomProducts> customProducts_ {CustomProducts::Instance()};

   std::map<std::string, QLabel*>      values_ {};
   std::map<std::string, QPushButton*> productButtons_ {};
   std::vector<QPushButton*>           customButtons_ {}; // By slot
   std::vector<QPushButton*>           tiltButtons_ {};
   std::vector<Tilt>                   tilts_ {};
   QGridLayout*                        customLayout_ {nullptr};
   QLabel*                             noCustomLabel_ {nullptr};
   QGridLayout*                        tiltLayout_ {nullptr};
   QLabel*                             noTiltsLabel_ {nullptr};
};

} // namespace scwx::qt::grui
