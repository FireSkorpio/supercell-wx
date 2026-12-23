#include <scwx/qt/grui/gr_outlook_page.hpp>
#include <scwx/qt/grui/gr_outlook_manager.hpp>
#include <scwx/qt/grui/gr_outlook_map.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <map>
#include <optional>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QTimeZone>
#include <QToolTip>
#include <QVBoxLayout>

// Qt parents own the widgets created here
// NOLINTBEGIN(cppcoreguidelines-owning-memory)

namespace scwx::qt::grui
{

static constexpr int kSideWidth_ = 400;

static const QString kButtonStyle_ {QStringLiteral(
   "QPushButton { background: %1; color: %2; border: 1px solid %3; "
   "border-radius: 6px; padding: 3px 6px; }"
   "QPushButton:hover { background: %4; }"
   "QPushButton:checked { background: %5; border-color: %6; color: %6; }")
                                       .arg(color::kToolBar,
                                            color::kText,
                                            color::kBorder,
                                            color::kHover,
                                            color::kActive,
                                            color::kAccent)};

static QString GetTimeText(outlook::TimePoint time)
{
   // No seconds, they are always zero
   QString text = QString::fromStdString(
      scwx::util::TimeString(time,
                             scwx::util::time::default_clock_format(),
                             scwx::util::time::current_time_zone(),
                             false));
   static const QRegularExpression kSeconds_ {
      QStringLiteral("(\\d\\d:\\d\\d):\\d\\d")};
   return text.replace(kSeconds_, QStringLiteral("\\1"));
}

/**
 * The Weather Service breaks its lines at 69 letters. Joins them again, so that
 * they fit the column. Short lines are lists and tables, those stay.
 */
static QString JoinLines(const QString& text)
{
   static constexpr qsizetype kLongLine_ = 52;

   QString     joined {};
   const auto& lines = text.split(QLatin1Char {'\n'});
   for (qsizetype i = 0; i < lines.size(); ++i)
   {
      QString line = lines[i];
      while (line.endsWith(QLatin1Char {' '}) ||
             line.endsWith(QLatin1Char {'\r'}))
      {
         line.chop(1);
      }
      joined += line;
      const bool goesOn =
         line.size() >= kLongLine_ && i + 1 < lines.size() &&
         !lines[i + 1].isEmpty() && lines[i + 1].front().isLetterOrNumber() &&
         !line.startsWith(QLatin1Char {' '});
      joined += goesOn ? QLatin1Char {' '} : QLatin1Char {'\n'};
   }
   return joined;
}

static QPixmap MakeSwatch(const outlook::Area& area, const QSize& size)
{
   QPixmap  pixmap {size};
   QPainter painter {&pixmap};
   painter.fillRect(pixmap.rect(), QColor {QStringLiteral("#303030")});
   if (area.fill_.empty() && area.hatch_ == 0)
   {
      const int middle = pixmap.height() / 2;
      painter.setPen(QPen {QColor {QString::fromStdString(area.line_)},
                           static_cast<double>(area.width_)});
      painter.drawLine(0, middle, pixmap.width(), middle);
      return pixmap;
   }
   painter.setOpacity(area.opacity_);
   painter.fillRect(pixmap.rect(),
                    area.fill_.empty() ?
                       QColor {QStringLiteral("#a0a0a0")} :
                       QColor {QString::fromStdString(area.fill_)});
   painter.setOpacity(1.0);
   if (area.hatch_ > 0)
   {
      painter.fillRect(pixmap.rect(), QBrush {MakeHatch(area.hatch_)});
   }
   painter.setPen(QPen {QColor {QString::fromStdString(area.line_)}, 2.0});
   painter.drawRect(pixmap.rect().adjusted(1, 1, -1, -1));
   return pixmap;
}

class OutlookPage::Impl
{
public:
   explicit Impl(OutlookPage* self) : self_ {self} {}

   using Bulletin = std::shared_ptr<const outlook::Bulletin>;

   void Build();
   void BuildButtons(QVBoxLayout* layout);
   QPushButton* MakeButton(const outlook::Product& product, const QString& text);
   void SelectSeason(outlook::Hazard hazard, int season);
   void Update();
   void UpdateInfo();
   void UpdateLegend();
   void UpdateView();
   void UpdateText();
   void SelectBulletin(const Bulletin& bulletin);

   [[nodiscard]] QString GetHoverText(const common::Coordinate& place) const;
   [[nodiscard]] static bool Contains(const outlook::Bulletin&  bulletin,
                                      const common::Coordinate& place);

   OutlookPage* self_;

   std::shared_ptr<OutlookManager> manager_ {OutlookManager::Instance()};

   OutlookMap*                         map_ {nullptr};
   std::map<std::string, QPushButton*> buttons_ {};
   QComboBox*                          seasonBox_ {nullptr};
   QPushButton* seasonTemperatureButton_ {nullptr};
   QPushButton* seasonPrecipitationButton_ {nullptr};
   QCheckBox*                          bulletinsBox_ {nullptr};
   QLabel*                             infoLabel_ {nullptr};
   QWidget*                            legend_ {nullptr};
   QListWidget*                        bulletinList_ {nullptr};
   QLabel*                             textTitle_ {nullptr};
   QPushButton*                        backButton_ {nullptr};
   QPlainTextEdit*                     text_ {nullptr};

   std::shared_ptr<const outlook::Outlook> shown_ {};
   std::vector<Bulletin>                   bulletins_ {};
   Bulletin                                selected_ {};
   std::string                             productId_ {};

   enum class View
   {
      Country,
      Storms,
      Tropics
   };
   View view_ {View::Country};
};

OutlookPage::OutlookPage(QWidget* parent) :
    QWidget(parent), p(std::make_unique<Impl>(this))
{
   p->Build();
   connect(p->manager_.get(),
           &OutlookManager::Changed,
           this,
           [this]()
           {
              if (isVisible())
              {
                 p->Update();
              }
           });
   connect(p->manager_.get(),
           &OutlookManager::TextChanged,
           this,
           [this]() { p->UpdateText(); });
}

OutlookPage::~OutlookPage() = default;

void OutlookPage::ResetView()
{
   p->map_->ResetView();
}

void OutlookPage::Zoom(double delta)
{
   p->map_->Zoom(delta);
}

void OutlookPage::showEvent(QShowEvent* event)
{
   QWidget::showEvent(event);
   p->manager_->SetPageOpen(true);
   p->Update();
}

void OutlookPage::hideEvent(QHideEvent* event)
{
   QWidget::hideEvent(event);
   p->manager_->SetPageOpen(false);
}

static QLabel* MakeTitle(const QString& text)
{
   auto* label = new QLabel(text);
   label->setStyleSheet(QStringLiteral("color: %1; font-weight: 600; "
                                       "font-size: 11px; letter-spacing: 1px;")
                           .arg(color::kMuted));
   return label;
}

QPushButton* OutlookPage::Impl::MakeButton(const outlook::Product& product,
                                           const QString&          text)
{
   auto* button = new QPushButton(text);
   button->setCheckable(true);
   button->setFocusPolicy(Qt::NoFocus);
   button->setStyleSheet(kButtonStyle_);
   button->setToolTip(QStringLiteral("%1, %2").arg(
      QString::fromStdString(product.period_),
      QString::fromStdString(product.name_).toLower()));
   return button;
}

void OutlookPage::Impl::BuildButtons(QVBoxLayout* layout)
{
   QGridLayout* grid   = nullptr;
   int          row    = -1;
   int          column = 0;

   const auto addGrid = [&](const QString& title)
   {
      layout->addWidget(MakeTitle(title));
      grid = new QGridLayout();
      grid->setSpacing(4);
      layout->addLayout(grid);
      row = -1;
   };
   const auto addRow = [&](const QString& name)
   {
      static constexpr int kLabelWidth_ = 72;

      auto* label = new QLabel(name);
      label->setStyleSheet(QStringLiteral("color: %1;").arg(color::kMuted));
      label->setMinimumWidth(kLabelWidth_);
      grid->addWidget(label, ++row, 0);
      column = 1;
   };

   // Each row has its own number of buttons, so they share these columns
   static constexpr int kColumns_ = 60;
   const auto addButton = [&](const outlook::Product& product,
                              const QString&          text,
                              int                     buttonsInRow)
   {
      auto*     button = MakeButton(product, text);
      const int span   = kColumns_ / buttonsInRow;
      grid->addWidget(button, row, column, 1, span);
      column += span;
      return button;
   };

   static constexpr int kFirstLaterDay_ = 4;

   std::optional<outlook::Center> center {};
   std::string                    period {};
   for (const outlook::Product& product : outlook::GetProducts())
   {
      if (product.season_ > 1)
      {
         continue; // One pair of buttons, and a list to choose from
      }
      if (product.center_ != center)
      {
         center = product.center_;
         period.clear();
         addGrid(product.center_ == outlook::Center::Spc ?
                    tr("SEVERE STORMS (SPC)") :
                 product.center_ == outlook::Center::Wpc ?
                    tr("EXCESSIVE RAIN (WPC)") :
                 product.center_ == outlook::Center::Nhc ?
                    tr("TROPICS (NHC)") :
                    tr("CLIMATE (CPC)"));
      }

      const QString name   = QString::fromStdString(product.name_);
      const QString day    = QString::number(product.day_);
      QPushButton*  button = nullptr;
      if (product.center_ == outlook::Center::Wpc)
      {
         static constexpr int kDays_ = 5;
         if (period.empty())
         {
            addRow(tr("Days 1-5"));
         }
         button = addButton(product, day, kDays_);
      }
      else if (product.center_ == outlook::Center::Spc &&
               product.day_ >= kFirstLaterDay_)
      {
         static constexpr int kDays_ = 5;
         if (product.day_ == kFirstLaterDay_)
         {
            addRow(tr("Days 4-8"));
         }
         button = addButton(product, day, kDays_);
      }
      else
      {
         if (product.period_ != period)
         {
            addRow(QString::fromStdString(product.period_));
         }
         button = addButton(product,
                            name,
                            product.center_ == outlook::Center::Nhc ? 3 :
                            product.center_ == outlook::Center::Cpc ||
                                  product.day_ == 3 ?
                               2 :
                               4);
      }
      period = product.period_;

      if (product.season_ == 0)
      {
         connect(button,
                 &QPushButton::clicked,
                 self_,
                 [this, id = product.id_]() { manager_->SelectProduct(id); });
         buttons_.emplace(product.id_, button);
         continue;
      }

      auto& seasonButton = product.hazard_ == outlook::Hazard::Temperature ?
                              seasonTemperatureButton_ :
                              seasonPrecipitationButton_;
      seasonButton       = button;
      connect(button,
              &QPushButton::clicked,
              self_,
              [this, hazard = product.hazard_]()
              { SelectSeason(hazard, seasonBox_->currentIndex() + 1); });
   }

   seasonBox_ = new QComboBox();
   seasonBox_->setFocusPolicy(Qt::NoFocus);
   seasonBox_->addItem(tr("The next 3 months"));
   seasonBox_->addItem(tr("1 month later"));
   static constexpr int kSeasons_ = 13;
   for (int later = 2; later < kSeasons_; ++later)
   {
      seasonBox_->addItem(tr("%1 months later").arg(later));
   }
   connect(seasonBox_,
           &QComboBox::activated,
           self_,
           [this](int index)
           {
              SelectSeason(seasonPrecipitationButton_->isChecked() ?
                              outlook::Hazard::Precipitation :
                              outlook::Hazard::Temperature,
                           index + 1);
           });
   grid->addWidget(seasonBox_, ++row, 1, 1, kColumns_);
}

void OutlookPage::Impl::SelectSeason(outlook::Hazard hazard, int season)
{
   for (const outlook::Product& product : outlook::GetProducts())
   {
      if (product.season_ == season && product.hazard_ == hazard)
      {
         manager_->SelectProduct(product.id_);
         return;
      }
   }
}

void OutlookPage::Impl::Build()
{
   auto* layout = new QHBoxLayout(self_);
   layout->setContentsMargins(0, 0, 0, 0);
   auto* splitter = new QSplitter(self_);
   splitter->setHandleWidth(1);
   splitter->setChildrenCollapsible(false);
   layout->addWidget(splitter);

   map_ = new OutlookMap(splitter);
   splitter->addWidget(map_);

   auto* side       = new QWidget(splitter);
   auto* sideLayout = new QVBoxLayout(side);
   sideLayout->setContentsMargins(10, 8, 10, 8);
   sideLayout->setSpacing(8);
   splitter->addWidget(side);
   splitter->setStretchFactor(0, 1);
   splitter->setStretchFactor(1, 0);
   side->setMinimumWidth(kSideWidth_ * 3 / 4);
   splitter->setSizes({kSideWidth_ * 4, kSideWidth_});

   BuildButtons(sideLayout);

   infoLabel_ = new QLabel(side);
   infoLabel_->setWordWrap(true);
   infoLabel_->setTextFormat(Qt::PlainText);
   sideLayout->addWidget(infoLabel_);

   legend_ = new QWidget(side);
   sideLayout->addWidget(legend_);

   bulletinsBox_ = new QCheckBox(tr("Watches and mesoscale discussions"), side);
   bulletinsBox_->setFocusPolicy(Qt::NoFocus);
   bulletinsBox_->setToolTip(
      MakeToolTip(tr("Shows the ones that are in effect on the map. Click one to "
                     "read it.")));
   connect(bulletinsBox_,
           &QCheckBox::clicked,
           self_,
           [this](bool checked)
           {
              GrSettings::Instance().outlook_bulletins().StageValue(checked);
              Update();
           });
   sideLayout->addWidget(bulletinsBox_);

   bulletinList_ = new QListWidget(side);
   bulletinList_->setFrameShape(QFrame::NoFrame);
   bulletinList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
   connect(bulletinList_,
           &QListWidget::itemClicked,
           self_,
           [this](QListWidgetItem* item)
           {
              const auto row =
                 static_cast<std::size_t>(bulletinList_->row(item));
              if (row < bulletins_.size())
              {
                 SelectBulletin(bulletins_[row]);
              }
           });
   sideLayout->addWidget(bulletinList_);

   auto* textRow = new QHBoxLayout();
   textTitle_    = MakeTitle({});
   textRow->addWidget(textTitle_, 1);
   backButton_ = new QPushButton(tr("Back to the outlook"), side);
   backButton_->setFocusPolicy(Qt::NoFocus);
   backButton_->setStyleSheet(kButtonStyle_);
   connect(backButton_,
           &QPushButton::clicked,
           self_,
           [this]() { SelectBulletin(nullptr); });
   textRow->addWidget(backButton_);
   sideLayout->addLayout(textRow);

   text_ = new QPlainTextEdit(side);
   text_->setReadOnly(true);
   text_->setFrameShape(QFrame::NoFrame);
   QFont font = QFontDatabase::systemFont(QFontDatabase::SystemFont::FixedFont);
   static constexpr int kTextSize_ = 11;
   font.setPixelSize(kTextSize_);
   text_->setFont(font);
   sideLayout->addWidget(text_, 1);

   map_->SetHoverHandler(
      [this](const common::Coordinate& place, const QPoint& global)
      {
         const QString text = GetHoverText(place);
         if (text.isEmpty())
         {
            QToolTip::hideText();
         }
         else
         {
            QToolTip::showText(global, text, map_);
         }
      });
   map_->SetClickHandler(
      [this](const common::Coordinate& place, const QPoint&)
      {
         if (!GrSettings::Instance().outlook_bulletins().GetStagedOrValue())
         {
            return;
         }
         // Discussions come last, and are smaller than most watches
         for (auto it = bulletins_.crbegin(); it != bulletins_.crend(); ++it)
         {
            if (Contains(**it, place))
            {
               SelectBulletin(*it);
               return;
            }
         }
      });
}

bool OutlookPage::Impl::Contains(const outlook::Bulletin&  bulletin,
                                 const common::Coordinate& place)
{
   return std::ranges::any_of(bulletin.shapes_,
                              [&](const outlook::Shape& shape)
                              { return outlook::IsInside(shape, place); });
}

QString OutlookPage::Impl::GetHoverText(const common::Coordinate& place) const
{
   QStringList lines {};
   if (shown_ != nullptr)
   {
      // The nearest one, some are close together
      static constexpr double kNear_   = 14.0;
      const outlook::Area*    nearest  = nullptr;
      double                  distance = kNear_;
      for (const outlook::Area& area : shown_->areas_)
      {
         if (area.symbol_.empty())
         {
            continue;
         }
         for (const outlook::Shape& shape : area.shapes_)
         {
            const double away =
               map_->GetDistance(place, shape.rings_.front().front());
            if (away < distance)
            {
               distance = away;
               nearest  = &area;
            }
         }
      }
      if (nearest != nullptr)
      {
         lines.append(QString::fromStdString(nearest->name_));
         if (nearest->time_ != outlook::TimePoint {})
         {
            lines.append(GetTimeText(nearest->time_));
         }
      }

      const auto [area, hatched] = outlook::FindAreas(*shown_, place);
      for (const outlook::Area* found : {area, hatched})
      {
         if (found != nullptr && nearest == nullptr)
         {
            lines.append(QString::fromStdString(found->name_));
         }
      }
   }
   if (GrSettings::Instance().outlook_bulletins().GetStagedOrValue())
   {
      for (const auto& bulletin : bulletins_)
      {
         if (Contains(*bulletin, place))
         {
            lines.append(tr("%1, click to read")
                            .arg(QString::fromStdString(
                               outlook::GetBulletinName(*bulletin))));
         }
      }
   }
   return lines.join(QLatin1Char {'\n'}).toHtmlEscaped().replace(
      QLatin1Char {'\n'}, QStringLiteral("<br>"));
}

void OutlookPage::Impl::SelectBulletin(const Bulletin& bulletin)
{
   selected_ = bulletin;
   manager_->RequestText(bulletin);
   UpdateText();
}

void OutlookPage::Impl::Update()
{
   const outlook::Product& product = manager_->GetProduct();
   for (const auto& [id, button] : buttons_)
   {
      button->setChecked(id == product.id_);
   }
   if (product.season_ > 0)
   {
      seasonBox_->setCurrentIndex(product.season_ - 1);
   }
   seasonTemperatureButton_->setChecked(
      product.season_ > 0 && product.hazard_ == outlook::Hazard::Temperature);
   seasonPrecipitationButton_->setChecked(
      product.season_ > 0 && product.hazard_ == outlook::Hazard::Precipitation);
   if (product.id_ != productId_)
   {
      productId_ = product.id_;
      selected_  = nullptr;
   }

   const auto shown = manager_->GetOutlook().outlook_;
   if (shown != shown_)
   {
      shown_ = shown;
      map_->SetOutlook(shown_);
      UpdateLegend();
   }
   UpdateView();
   UpdateInfo();

   const bool showBulletins =
      GrSettings::Instance().outlook_bulletins().GetStagedOrValue();
   bulletinsBox_->setChecked(showBulletins);
   auto bulletins = showBulletins ? manager_->GetBulletins() :
                                    std::vector<Bulletin> {};
   if (bulletins != bulletins_)
   {
      bulletins_ = std::move(bulletins);
      // An update of the list is not a reason to stop reading, the end is
      const auto selected =
         std::ranges::find_if(bulletins_,
                              [this](const Bulletin& bulletin)
                              {
                                 return selected_ != nullptr &&
                                        bulletin->type_ == selected_->type_ &&
                                        bulletin->number_ == selected_->number_;
                              });
      if (selected_ != nullptr && selected == bulletins_.cend())
      {
         SelectBulletin(nullptr);
      }
      map_->SetBulletins(bulletins_);

      bulletinList_->clear();
      for (const auto& bulletin : bulletins_)
      {
         QString text =
            tr("%1, until %2")
               .arg(QString::fromStdString(outlook::GetBulletinName(*bulletin)),
                    GetTimeText(bulletin->end_).section(QLatin1Char {' '}, 1));
         if (!bulletin->concerning_.empty())
         {
            text += QStringLiteral("\n    ") +
                    QString::fromStdString(bulletin->concerning_);
            if (bulletin->watchChance_.has_value())
            {
               text += tr(" (%1%)").arg(*bulletin->watchChance_);
            }
         }
         auto* item = new QListWidgetItem(text, bulletinList_);
         item->setForeground(QColor {GetBulletinColor(bulletin->type_)});
         item->setToolTip(tr("Click to read it"));
      }
   }

   static constexpr int kMostRows_ = 6;
   int                  height     = 0;
   for (int row = 0; row < std::min(bulletinList_->count(), kMostRows_); ++row)
   {
      height += bulletinList_->sizeHintForRow(row);
   }
   bulletinList_->setFixedHeight(height + 4);
   bulletinList_->setVisible(bulletinList_->count() > 0);
   UpdateText();
}

/** Storms can be anywhere, everything else is about the country. */
void OutlookPage::Impl::UpdateView()
{
   static const common::Coordinate kTropicsSouthWest_ {2.0, -142.0};
   static const common::Coordinate kTropicsNorthEast_ {46.0, -12.0};

   const auto& product = manager_->GetProduct();
   View        view    = View::Country;
   if (product.center_ != outlook::Center::Nhc)
   {
      map_->SetDefaultHome();
   }
   else if (shown_ == nullptr)
   {
      return; // Goes there when it is known where
   }
   else if (product.hazard_ == outlook::Hazard::StormGenesis || shown_->empty())
   {
      view = View::Tropics;
      map_->SetHome(kTropicsSouthWest_, kTropicsNorthEast_);
   }
   else
   {
      view = View::Storms;
      common::Coordinate southWest {90.0, 180.0};
      common::Coordinate northEast {-90.0, -180.0};
      for (const outlook::Area& area : shown_->areas_)
      {
         for (const outlook::Shape& shape : area.shapes_)
         {
            for (const common::Coordinate& place : shape.rings_.front())
            {
               southWest.latitude_ =
                  std::min(southWest.latitude_, place.latitude_);
               southWest.longitude_ =
                  std::min(southWest.longitude_, place.longitude_);
               northEast.latitude_ =
                  std::max(northEast.latitude_, place.latitude_);
               northEast.longitude_ =
                  std::max(northEast.longitude_, place.longitude_);
            }
         }
      }
      static constexpr double kMargin_  = 2.0; // Degrees
      static constexpr double kFarthest_ = 85.0;
      southWest.latitude_ -= kMargin_;
      southWest.longitude_ -= kMargin_;
      northEast.latitude_ = std::min(northEast.latitude_ + kMargin_, kFarthest_);
      northEast.longitude_ += kMargin_;
      map_->SetHome(southWest, northEast);
   }
   if (view != view_)
   {
      view_ = view;
      map_->ResetView();
   }
}

void OutlookPage::Impl::UpdateInfo()
{
   const auto& product = manager_->GetProduct();
   const auto  shown   = manager_->GetOutlook();

   QString text = QStringLiteral("%1, %2").arg(
      QString::fromStdString(product.period_),
      QString::fromStdString(product.name_));
   bool attention = false;
   const auto getDate = [](outlook::TimePoint time)
   {
      return QDateTime::fromSecsSinceEpoch(
                std::chrono::duration_cast<std::chrono::seconds>(
                   time.time_since_epoch())
                   .count(),
                QTimeZone::UTC)
         .toString(QStringLiteral("MMM d, yyyy"));
   };

   if (shown.outlook_ != nullptr)
   {
      const outlook::Outlook& outlook = *shown.outlook_;
      if (!outlook.period_.empty())
      {
         text += tr("\nFor %1\nIssued %2")
                    .arg(QString::fromStdString(outlook.period_),
                         getDate(outlook.issued_));
      }
      else if (outlook.end_ == outlook::TimePoint {})
      {
         text += QLatin1Char {'\n'} +
                 (outlook.note_.empty() ?
                     tr("No risk areas, or the archive does not have it.") :
                     QString::fromStdString(outlook.note_));
      }
      else if (product.center_ == outlook::Center::Nhc)
      {
         text += tr("\nIssued %1").arg(GetTimeText(outlook.issued_));
         if (!outlook.note_.empty())
         {
            text += QLatin1Char {'\n'} + QString::fromStdString(outlook.note_);
         }
      }
      else
      {
         text += tr("\nValid %1 to %2\nIssued %3")
                    .arg(GetTimeText(outlook.begin_),
                         GetTimeText(outlook.end_),
                         GetTimeText(outlook.issued_));
         if (outlook.empty())
         {
            text += QLatin1Char {'\n'} +
                    (outlook.note_.empty() ?
                        tr("No risk areas") :
                        QString::fromStdString(outlook.note_));
         }
      }
      if (manager_->IsLive() && outlook.end_ != outlook::TimePoint {} &&
          outlook.end_ < scwx::util::time::now())
      {
         text += tr("\nThis one is over. A newer one could not be found.");
         attention = true;
      }
      if (!manager_->IsLive())
      {
         text += tr("\nAs it was at the time that the radar shows");
      }
   }
   else if (shown.state_ == OutlookManager::State::OnlyLive)
   {
      text += tr("\nOnly the latest one is available, not one from the past. Go "
                 "back to live to see it.");
      attention = true;
   }
   else if (shown.state_ == OutlookManager::State::Failed)
   {
      text += tr("\nThe download failed. The app keeps trying.");
      attention = true;
   }
   else
   {
      text += tr("\nLoading...");
   }

   infoLabel_->setText(text);
   infoLabel_->setStyleSheet(
      QStringLiteral("color: %1;")
         .arg(attention ? color::kAttention : color::kText));
}

void OutlookPage::Impl::UpdateLegend()
{
   delete legend_->layout();
   qDeleteAll(
      legend_->findChildren<QWidget*>(QString {}, Qt::FindDirectChildrenOnly));

   auto* grid = new QGridLayout(legend_);
   grid->setContentsMargins(0, 0, 0, 0);
   grid->setHorizontalSpacing(8);
   grid->setVerticalSpacing(3);
   grid->setColumnStretch(1, 1);

   int row = 0;
   if (shown_ != nullptr)
   {
      // The highest first, like on the map
      for (auto it = shown_->areas_.crbegin(); it != shown_->areas_.crend();
           ++it)
      {
         if (!it->legend_)
         {
            continue;
         }
         auto* swatch = new QLabel(legend_);
         swatch->setFixedSize(26, 14);
         swatch->setPixmap(MakeSwatch(*it, swatch->size()));
         auto* label = new QLabel(QString::fromStdString(it->name_), legend_);
         grid->addWidget(swatch, row, 0);
         label->setWordWrap(true);
         grid->addWidget(label, row++, 1);
      }
   }
   legend_->setVisible(row > 0);
}

void OutlookPage::Impl::UpdateText()
{
   const auto& product = manager_->GetProduct();
   textTitle_->setText(
      selected_ != nullptr ?
         QString::fromStdString(outlook::GetBulletinName(*selected_)).toUpper() :
         tr("DISCUSSION, %1")
            .arg(QString::fromStdString(product.period_).toUpper()));
   backButton_->setVisible(selected_ != nullptr);

   const QString text =
      JoinLines(QString::fromStdString(manager_->GetText())).trimmed();
   if (text != text_->toPlainText())
   {
      text_->setPlainText(text);
   }
}

} // namespace scwx::qt::grui

// NOLINTEND(cppcoreguidelines-owning-memory)
