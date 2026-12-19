#include <scwx/qt/grui/gr_product_panel.hpp>
#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/grui/gr_readout.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/qt/view/radar_product_view.hpp>
#include <scwx/util/time.hpp>

#include <QFontDatabase>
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

         label->setStyleSheet(
            QStringLiteral("color: %1;").arg(color::kMuted));
         value->setFont(valueFont);
         value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

         grid->addWidget(label, row, 0);
         grid->addWidget(value, row, 1);
         values_.emplace(name, value);
      }

      layout->addLayout(grid);
      layout->addSpacing(kSection_);
   };

   addHeading(tr("INFO"));
   addValues({"Site", "VST", "Prod", "VCP", "SMV", "Tilt"});

   values_.at("SMV")->setText(tr("not built yet"));
   values_.at("SMV")->setStyleSheet(
      QStringLiteral("color: %1;").arg(color::kDisabled));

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

void ProductPanel::SetTiltHandler(std::function<void(const Tilt&)> handler)
{
   tiltHandler_ = std::move(handler);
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
   if (view != nullptr &&
       view->sweep_time() != std::chrono::system_clock::time_point {})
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
                             QString::fromStdString(map->GetRadarProductName()),
         level2 ? QStringLiteral("L2") :
                  QStringLiteral("L3 ") +
                     QString::fromStdString(map->GetRadarProductName()));
   }
   set("Prod", productText);

   const std::uint16_t vcp = (map != nullptr) ? map->GetVcp() : 0u;
   set("VCP", vcp != 0 ? QString::number(vcp) : QString {});

   const std::optional<float> elevation =
      (map != nullptr) ? map->GetElevation() : std::nullopt;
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
      button->setToolTip(
         !product.built() ?
            tr("%1 (not built yet)").arg(product.name_) :
         available ? QString {product.name_} :
                     tr("%1 (this radar is not sending it right now)")
                        .arg(product.name_));
   }

   UpdateTilts(map != nullptr ? GetTilts(*map) : std::vector<Tilt> {});

   if (map != nullptr)
   {
      const auto [maximum, minimum] = GetSweepRange(*map);
      set("Max", maximum);
      set("Min", minimum);
   }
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
         button->setToolTip(QString::fromStdString(tilts_.at(i).awipsId_));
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
