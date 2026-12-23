#include <scwx/qt/grui/gr_product_panel.hpp>
#include <scwx/qt/grui/gr_panel_link.hpp>
#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/grui/gr_readout.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/qt/view/radar_product_view.hpp>
#include <scwx/util/time.hpp>

#include <QFontDatabase>
#include <unordered_map>

#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

// Qt parents own the widgets created here
// NOLINTBEGIN(cppcoreguidelines-owning-memory)

namespace scwx::qt::grui
{

static constexpr int kColumns_      = 4;
static constexpr int kPanelWidth_   = 236;
static constexpr int kButtonHeight_ = 24;

static const QString kEmpty_ {QStringLiteral("--")};

static QString ButtonStyleSheet()
{
   return QStringLiteral(
             "QPushButton { background: %1; color: %2; border: 1px solid %3; "
             "border-radius: 5px; padding: 0; }"
             "QPushButton:hover { background: %4; }"
             "QPushButton:checked { background: %5; color: %6; border-color: "
             "%6; }"
             "QPushButton:disabled { color: %7; background: transparent; }")
      .arg(color::kWindow,
           color::kText,
           color::kBorder,
           color::kHover,
           color::kActive,
           color::kAccent,
           color::kDisabled);
}

static QPushButton* MakeButton(const QString& text, QWidget* parent)
{
   auto* button = new QPushButton(text, parent);
   button->setCheckable(true);
   button->setFixedHeight(kButtonHeight_);
   button->setMinimumWidth(1);
   // Keep keyboard shortcuts going to the map
   button->setFocusPolicy(Qt::NoFocus);
   return button;
}

static QString GetValueToolTip(const std::string& name)
{
   static const std::unordered_map<std::string, const char*> kToolTips_ {
      {"Site", "The radar this panel shows"},
      {"VST", "When the radar made this scan"},
      {"Prod", "The product, and whether it is Level 2 or Level 3 data"},
      {"VCP",
       "Volume coverage pattern: the set of tilts the radar scans. 12, 212 and "
       "215 are for storms, 31 and 35 for clear air."},
      {"SMV", "Storm motion, used for storm relative velocity"},
      {"0/-20C",
       "How high the air is at 0 and at -20 degrees Celsius, above sea level. "
       "POSH and MEHS are worked out with it."},
      {"Type",
       "Precipitation type at the ground, for the colors of BR. It is from "
       "NOAA's HRRR forecast model, for this hour. The bar under the map shows "
       "the colors for rain, sleet or mix, freezing rain and snow, in that "
       "order."},
      {"Tilt", "How far up the radar looks"},
      {"Max", "Highest value in this scan"},
      {"Min", "Lowest value in this scan"},
      {"Az", "Direction from the radar to the cursor"},
      {"Ran", "Distance from the radar to the cursor"}};

   const auto it = kToolTips_.find(name);
   return (it != kToolTips_.cend()) ? QObject::tr(it->second) : QString {};
}

/** What the author wrote at the top of a custom product. */
static QString GetComment(const std::string& text)
{
   QStringList lines {};
   for (const QString& line : QString::fromStdString(text).split('\n'))
   {
      const QString trimmed = line.trimmed();
      if (!trimmed.startsWith(QStringLiteral("//")))
      {
         break;
      }
      const QString comment = trimmed.mid(2).trimmed();
      if (comment.isEmpty())
      {
         break;
      }
      lines.push_back(comment);
   }
   return lines.join(QLatin1Char {' '});
}

ProductPanel::ProductPanel(QWidget* parent) :
    QDockWidget(tr("Product / Tilt"), parent)
{
   setObjectName("grProductPanel");
   setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

   auto* scrollArea = new QScrollArea(this);
   auto* contents   = new QWidget(scrollArea);
   auto* layout     = new QVBoxLayout(contents);

   static constexpr int kMargin_  = 12;
   static constexpr int kSpacing_ = 4;
   static constexpr int kSection_ = 12;

   layout->setContentsMargins(kMargin_, kMargin_, kMargin_, kMargin_);
   layout->setSpacing(kSpacing_);
   contents->setStyleSheet(ButtonStyleSheet());

   const auto addHeading = [&](const QString& text)
   {
      auto* heading = new QLabel(text, contents);
      heading->setStyleSheet(
         QStringLiteral("color: %1; font-size: 10px; font-weight: 700; "
                        "letter-spacing: 1px;")
            .arg(color::kMuted));
      layout->addWidget(heading);
   };

   const QFont valueFont =
      QFontDatabase::systemFont(QFontDatabase::SystemFont::FixedFont);

   const auto addValues = [&](const std::vector<std::string>& names)
   {
      auto* grid = new QGridLayout();
      grid->setVerticalSpacing(2);
      grid->setColumnStretch(1, 1);

      for (const std::string& name : names)
      {
         const int row   = grid->rowCount();
         auto*     label = new QLabel(QString::fromStdString(name), contents);
         auto*     value = new QLabel(kEmpty_, contents);

         // Only the label. Its hover text would get the color too.
         label->setStyleSheet(
            QStringLiteral(".QLabel { color: %1; }").arg(color::kMuted));
         value->setFont(valueFont);
         value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

         grid->addWidget(label, row, 0);
         grid->addWidget(value, row, 1);
         values_.emplace(name, value);

         const QString toolTip = MakeToolTip(GetValueToolTip(name));
         label->setToolTip(toolTip);
         value->setToolTip(toolTip);
      }

      layout->addLayout(grid);
      layout->addSpacing(kSection_);
   };

   addHeading(tr("INFO"));
   addValues({"Site", "VST", "Prod", "VCP", "SMV", "0/-20C", "Type", "Tilt"});

   addHeading(tr("PRODUCT"));

   auto* productLayout = new QGridLayout();
   productLayout->setSpacing(kSpacing_);

   int index = 0;
   for (const Product& product : GetProducts())
   {
      QPushButton* button = MakeButton(product.label_, contents);

      button->setEnabled(false);
      productLayout->addWidget(button, index / kColumns_, index % kColumns_);
      productButtons_.emplace(product.label_, button);
      ++index;

      connect(button,
              &QPushButton::clicked,
              this,
              [this, &product, button]()
              {
                 // The check mark follows the map, not the click
                 button->setChecked(false);
                 if (productHandler_)
                 {
                    productHandler_(product);
                 }
              });
   }
   layout->addLayout(productLayout);
   layout->addSpacing(kSection_);

   addHeading(tr("CUSTOM PRODUCTS"));
   customLayout_ = new QGridLayout();
   customLayout_->setSpacing(kSpacing_);
   noCustomLabel_ = new QLabel(tr("None in the folder"), contents);
   noCustomLabel_->setStyleSheet(
      QStringLiteral("color: %1;").arg(color::kDisabled));
   for (std::size_t slot = 0; slot < common::kCustomSlots_; ++slot)
   {
      QPushButton* button = MakeButton({}, contents);
      button->setVisible(false);
      customButtons_.push_back(button);
      connect(button,
              &QPushButton::clicked,
              this,
              [this, slot, button]()
              {
                 button->setChecked(false);
                 if (customProductHandler_)
                 {
                    customProductHandler_(common::GetCustomProduct(slot));
                 }
              });
   }
   layout->addLayout(customLayout_);
   layout->addWidget(noCustomLabel_);
   layout->addSpacing(kSection_);

   addHeading(tr("TILT"));
   tiltLayout_ = new QGridLayout();
   tiltLayout_->setSpacing(kSpacing_);
   noTiltsLabel_ = new QLabel(tr("No tilts for this product"), contents);
   noTiltsLabel_->setStyleSheet(
      QStringLiteral("color: %1;").arg(color::kDisabled));
   layout->addLayout(tiltLayout_);
   layout->addWidget(noTiltsLabel_);
   layout->addSpacing(kSection_);

   addHeading(tr("PRODUCT DETAILS"));
   addValues({"Max", "Min", "Az", "Ran"});

   layout->addStretch(1);

   scrollArea->setWidget(contents);
   scrollArea->setWidgetResizable(true);
   scrollArea->setFrameShape(QFrame::NoFrame);
   scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
   scrollArea->setMinimumWidth(kPanelWidth_);
   setWidget(scrollArea);
}

void ProductPanel::SetProductHandler(
   std::function<void(const Product&)> handler)
{
   productHandler_ = std::move(handler);
}

void ProductPanel::SetCustomProductHandler(
   std::function<void(common::Level2Product)> handler)
{
   customProductHandler_ = std::move(handler);
}

void ProductPanel::SetTiltHandler(std::function<void(const Tilt&)> handler)
{
   tiltHandler_ = std::move(handler);
}

static bool UsesTemperature(const map::MapWidget& map,
                            const Product*        active,
                            const CustomProducts& customProducts)
{
   if (active != nullptr)
   {
      return active->level2_ == common::Level2Product::SevereHailProbability ||
             active->level2_ == common::Level2Product::HailSize;
   }
   const auto custom =
      map.GetRadarProductGroup() == common::RadarProductGroup::Level2 ?
         customProducts.Get(
            common::GetLevel2Product(map.GetRadarProductName())) :
         nullptr;
   return custom != nullptr && custom->UsesTemperature();
}

void ProductPanel::Update(map::MapWidget* map)
{
   const auto set = [this](const std::string& name, const QString& text)
   { values_.at(name)->setText(text.isEmpty() ? kEmpty_ : text); };

   const auto radarSite = (map != nullptr) ? map->GetRadarSite() : nullptr;
   const auto view = (map != nullptr) ? map->radar_product_view() : nullptr;
   const Product* active =
      (map != nullptr) ? GetActiveProduct(*map) : nullptr;

   set("Site",
       radarSite != nullptr ? QString::fromStdString(radarSite->id()) :
                              QString {});

   QString sweepTime {};
   const bool hasSweep = map != nullptr && HasSweep(*map);
   if (hasSweep && view->sweep_time() !=
                      std::chrono::system_clock::time_point {})
   {
      sweepTime = QString::fromStdString(scwx::util::TimeString(
         view->sweep_time(),
         scwx::util::time::default_clock_format(),
         scwx::util::time::current_time_zone(),
         false));
      // Time of day is enough here. The map shows the full date.
      sweepTime = sweepTime.section(QLatin1Char {' '}, 1);
   }
   set("VST", sweepTime);

   QString productText {};
   if (map != nullptr && view != nullptr)
   {
      const bool level2 =
         map->GetRadarProductGroup() == common::RadarProductGroup::Level2;
      productText = QStringLiteral("%1 (%2)").arg(
         active != nullptr ? QString {active->label_} :
                             QString::fromStdString(view->GetRadarProductLabel()),
         level2 ? QStringLiteral("L2") :
                  QStringLiteral("L3 ") +
                     QString::fromStdString(map->GetRadarProductName()));
   }
   set("Prod", productText);

   const std::uint16_t vcp = (map != nullptr) ? map->GetVcp() : 0u;
   set("VCP", vcp != 0 ? QString::number(vcp) : QString {});

   UpdateStormMotion(radarSite != nullptr ?
                        stormMotion_->Get(radarSite->id(),
                                          GetSweepTime(*map)) :
                        std::nullopt);
   UpdateFreezingLevel(
      radarSite != nullptr && UsesTemperature(*map, active, *customProducts_) ?
         freezingLevels_->Get(radarSite->id(),
                              {radarSite->latitude(), radarSite->longitude()},
                              GetSweepTime(*map)) :
         std::nullopt);

   UpdatePrecipTypes(map, active);

   const std::optional<float> elevation =
      hasSweep ? map->GetElevation() : std::nullopt;
   set("Tilt",
       elevation.has_value() ?
          QStringLiteral("%1\u00b0").arg(*elevation, 0, 'f', 1) :
          QString {});

   for (const Product& product : GetProducts())
   {
      QPushButton* button = productButtons_.at(product.label_);
      const bool   available =
         map != nullptr && ResolveProduct(*map, product).has_value();

      button->setEnabled(available);
      button->setChecked(&product == active);
      button->setToolTip(MakeToolTip(
         !product.built() ?
            tr("%1 (not built yet)").arg(product.name_) :
         available ? QString {product.name_} :
                     tr("%1 (this radar is not sending it right now)")
                        .arg(product.name_),
         product.description_));
   }

   UpdateCustomProducts(map);

   UpdateTilts(map != nullptr ? GetTilts(*map) : std::vector<Tilt> {});

   if (map != nullptr)
   {
      const auto [maximum, minimum] = GetSweepRange(*map);
      set("Max", maximum);
      set("Min", minimum);
   }
}

void ProductPanel::UpdateStormMotion(
   const std::optional<StormMotion::Current>& motion)
{
   using Mode = StormMotion::Mode;

   QLabel* value = values_.at("SMV");
   value->setText(motion.has_value() ? GetFromMotionText(motion->motion_) :
                                       kEmpty_);

   // Stands out while it is not the radar's own
   const bool    own   = motion.has_value() && motion->mode_ != Mode::Automatic;
   const QString style = own ? QStringLiteral(".QLabel { color: %1; }")
                                  .arg(color::kAccent) :
                               QString {};
   if (value->styleSheet() != style)
   {
      value->setStyleSheet(style);
   }

   const QString source =
      !motion.has_value() ?
         tr("This radar has not sent one. Set it with the storm motion button "
            "in the toolbar to see SRV.") :
      motion->mode_ == Mode::Hand ? tr("Set by hand.") :
      motion->mode_ == Mode::Storm ?
                                  tr("From the selected storm %1.")
                                     .arg(QString::fromStdString(motion->storm_)) :
      GetKnots(motion->motion_) == 0.0 ?
                                  tr("The radar is not tracking any storms, so "
                                     "SRV looks the same as velocity."):
                                  tr("Average of all storms, from the radar.");
   value->setToolTip(MakeToolTip(
      tr("Storm motion: where storms come from, and how fast"), source));
}

void ProductPanel::UpdateFreezingLevel(
   const std::optional<FreezingLevels::Current>& level)
{
   using Source = FreezingLevels::Source;

   QLabel* value = values_.at("0/-20C");
   value->setText(level.has_value() ? GetFreezingLevelText(level->level_) :
                                      kEmpty_);

   // Stands out while it was set by hand
   const bool    own   = level.has_value() && level->source_ == Source::Hand;
   const QString style = own ? QStringLiteral(".QLabel { color: %1; }")
                                  .arg(color::kAccent) :
                               QString {};
   if (value->styleSheet() != style)
   {
      value->setStyleSheet(style);
   }

   const QString source =
      !level.has_value() ?
         tr("Shown while the panel has POSH, MEHS or a custom product that uses "
            "it.") :
      level->source_ == Source::Hand ?
         tr("Set by hand in Algorithms, Environment Settings.") :
      level->source_ == Source::Radar ?
         tr("What the radar uses for its own hail numbers.") :
         tr("From the nearest weather balloons.");
   value->setToolTip(MakeToolTip(GetValueToolTip("0/-20C"), source));
}

void ProductPanel::UpdatePrecipTypes(const map::MapWidget* map,
                                     const Product*        active)
{
   QString text {};
   if (precipTypes_->enabled() && map != nullptr && active != nullptr &&
       active->level2_ == common::Level2Product::Reflectivity)
   {
      const bool level2 =
         map->GetRadarProductGroup() == common::RadarProductGroup::Level2;
      const auto current = level2 ? precipTypes_->Get(GetSweepTime(*map)) :
                                    std::nullopt;
      text               = current.has_value() ?
                              QString::fromStdString(
                    scwx::util::TimeString(
                       current->hour_,
                       scwx::util::time::default_clock_format(),
                       scwx::util::time::current_time_zone(),
                       false))
                                 .section(QLatin1Char {' '}, 1) :
                    level2 ? tr("not there yet") :
                              tr("only for L2");
   }
   values_.at("Type")->setText(text.isEmpty() ? kEmpty_ : text);
}

void ProductPanel::UpdateCustomProducts(const map::MapWidget* map)
{
   const bool available = CanShowCustomProducts(map);
   const auto active =
      map != nullptr &&
            map->GetRadarProductGroup() == common::RadarProductGroup::Level2 ?
         common::GetLevel2Product(map->GetRadarProductName()) :
         common::Level2Product::Unknown;

   // In the order of their files, with only the used buttons
   std::vector<bool> used(customButtons_.size(), false);
   int               index = 0;
   for (const CustomProducts::Entry& entry : customProducts_->GetAll())
   {
      if (!entry.slot_.has_value())
      {
         continue;
      }
      QPushButton*  button = customButtons_.at(*entry.slot_);
      const QString file   = QString::fromStdString(entry.file_);
      const bool    works  = entry.product_ != nullptr;

      used.at(*entry.slot_) = true;
      customLayout_->addWidget(button, index / kColumns_, index % kColumns_);
      ++index;

      button->setText(works ? QString::fromStdString(entry.product_->name()) :
                              file.section(QLatin1Char {'.'}, 0, 0));
      button->setEnabled(works && available);
      button->setChecked(common::GetCustomProduct(*entry.slot_) == active);
      button->setToolTip(MakeToolTip(
         file,
         !works     ? QString::fromStdString(entry.error_) :
         !available ? tr("This radar has no Level 2 data") :
                      GetComment(entry.text_)));
      button->setVisible(true);
   }
   for (std::size_t slot = 0; slot < customButtons_.size(); ++slot)
   {
      if (!used.at(slot))
      {
         customButtons_.at(slot)->setVisible(false);
      }
   }
   noCustomLabel_->setVisible(index == 0);
}

void ProductPanel::UpdateTilts(const std::vector<Tilt>& tilts)
{
   while (tiltButtons_.size() < tilts.size())
   {
      const std::size_t index  = tiltButtons_.size();
      QPushButton*      button = MakeButton({}, widget());

      button->setStyleSheet(ButtonStyleSheet());
      tiltLayout_->addWidget(button,
                             static_cast<int>(index) / kColumns_,
                             static_cast<int>(index) % kColumns_);
      tiltButtons_.push_back(button);

      connect(button,
              &QPushButton::clicked,
              this,
              [this, index, button]()
              {
                 button->setChecked(false);
                 if (tiltHandler_ && index < tilts_.size())
                 {
                    tiltHandler_(tilts_.at(index));
                 }
              });
   }

   tilts_ = tilts;

   for (std::size_t i = 0; i < tiltButtons_.size(); ++i)
   {
      QPushButton* button = tiltButtons_.at(i);
      button->setVisible(i < tilts_.size());

      if (i < tilts_.size())
      {
         button->setText(QString::fromStdString(tilts_.at(i).label_));
         button->setChecked(tilts_.at(i).selected_);

         const auto    angle = GetTiltAngle(tilts_.at(i));
         const QString awipsId =
            QString::fromStdString(tilts_.at(i).awipsId_);
         const QString name =
            !angle.has_value() ? tr("Tilt %1").arg(i + 1) :
            awipsId.isEmpty() ?
                                 tr("Tilt %1\u00b0").arg(*angle, 0, 'f', 1) :
                                 tr("Tilt %1, about %2\u00b0")
                                    .arg(i + 1)
                                    .arg(*angle, 0, 'f', 1);
         button->setToolTip(MakeToolTip(
            awipsId.isEmpty() ? name :
                                QStringLiteral("%1 (%2)").arg(name, awipsId),
            tr("How far up the radar looks. A higher tilt shows a higher part "
               "of the storm.")));
      }
   }

   noTiltsLabel_->setVisible(tilts_.empty());
}

void ProductPanel::UpdateReadout(const Readout& readout)
{
   values_.at("Az")->setText(readout.azimuth_.isEmpty() ? kEmpty_ :
                                                          readout.azimuth_);
   values_.at("Ran")->setText(readout.range_.isEmpty() ? kEmpty_ :
                                                         readout.range_);
}

} // namespace scwx::qt::grui

// NOLINTEND(cppcoreguidelines-owning-memory)
