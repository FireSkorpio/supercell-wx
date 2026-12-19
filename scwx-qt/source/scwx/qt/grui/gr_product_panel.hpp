#pragma once

#include <scwx/qt/grui/gr_products.hpp>

#include <functional>
#include <map>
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
   void SetTiltHandler(std::function<void(const Tilt&)> handler);

   void Update(map::MapWidget* map);
   void UpdateReadout(const Readout& readout);

private:
   void UpdateTilts(const std::vector<Tilt>& tilts);

   std::function<void(const Product&)> productHandler_ {};
   std::function<void(const Tilt&)>    tiltHandler_ {};

   std::map<std::string, QLabel*>      values_ {};
   std::map<std::string, QPushButton*> productButtons_ {};
   std::vector<QPushButton*>           tiltButtons_ {};
   std::vector<Tilt>                   tilts_ {};
   QGridLayout*                        tiltLayout_ {nullptr};
   QLabel*                             noTiltsLabel_ {nullptr};
};

} // namespace scwx::qt::grui
