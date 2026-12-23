#include <scwx/qt/grui/gr_outlook_page.hpp>
#include <scwx/qt/grui/gr_outlook_manager.hpp>
#include <scwx/qt/grui/gr_outlook_map.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <map>

#include <QCheckBox>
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
   painter.fillRect(pixmap.rect(),
                    area.fill_.empty() ?
                       QColor {QStringLiteral("#a0a0a0")} :
                       QColor {QString::fromStdString(area.fill_)});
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
   QLayout* BuildButtons();
   void Update();
   void UpdateInfo();
   void UpdateLegend();
   void UpdateText();
   void SelectBulletin(const Bulletin& bulletin);

   [[nodiscard]] QString GetHoverText(const common::Coordinate& place) const;
   [[nodiscard]] static bool Contains(const outlook::Bulletin&  bulletin,
                                      const common::Coordinate& place);

   OutlookPage* self_;

   std::shared_ptr<OutlookManager> manager_ {OutlookManager::Instance()};

   OutlookMap*                         map_ {nullptr};
   std::map<std::string, QPushButton*> buttons_ {};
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

QLayout* OutlookPage::Impl::BuildButtons()
{
   auto* grid = new QGridLayout();
   grid->setSpacing(4);
   grid->setColumnStretch(0, 0);

   std::string period {};
   int         row    = -1;
   int         column = 0;
   for (const outlook::Product& product : outlook::GetProducts())
   {
      if (product.period_ != period)
      {
         period = product.period_;
         column = 1;
         ++row;
         auto* label = new QLabel(QString::fromStdString(period));
         label->setStyleSheet(
            QStringLiteral("color: %1;").arg(color::kMuted));
         grid->addWidget(label, row, 0);
      }
      auto* button = new QPushButton(QString::fromStdString(product.name_));
      button->setCheckable(true);
      button->setFocusPolicy(Qt::NoFocus);
      button->setStyleSheet(kButtonStyle_);
      connect(button,
              &QPushButton::clicked,
              self_,
              [this, id = product.id_]() { manager_->SelectProduct(id); });
      grid->addWidget(button, row, column++);
      buttons_.emplace(product.id_, button);
   }
   return grid;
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

   const auto addTitle = [&](const QString& text)
   {
      auto* label = new QLabel(text, side);
      label->setStyleSheet(QStringLiteral("color: %1; font-weight: 600; "
                                          "font-size: 11px; letter-spacing: 1px;")
                              .arg(color::kMuted));
      return label;
   };

   sideLayout->addWidget(addTitle(tr("STORM PREDICTION CENTER")));
   sideLayout->addLayout(BuildButtons());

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
   textTitle_    = addTitle({});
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
      const auto [area, hatched] = outlook::FindAreas(*shown_, place);
      for (const outlook::Area* found : {area, hatched})
      {
         if (found != nullptr)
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

void OutlookPage::Impl::UpdateInfo()
{
   const auto& product = manager_->GetProduct();
   const auto  shown   = manager_->GetOutlook();

   QString text = QStringLiteral("%1, %2").arg(
      QString::fromStdString(product.period_),
      QString::fromStdString(product.name_));
   bool attention = false;

   if (shown.outlook_ != nullptr)
   {
      const outlook::Outlook& outlook = *shown.outlook_;
      if (outlook.end_ == outlook::TimePoint {})
      {
         text += tr("\nNo risk areas, or the archive does not have it.");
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
         if (manager_->IsLive() && outlook.end_ < scwx::util::time::now())
         {
            text += tr("\nThis one is over. A newer one could not be found.");
            attention = true;
         }
      }
      if (!manager_->IsLive())
      {
         text += tr("\nAs it was at the time that the radar shows");
      }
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
           ++it, ++row)
      {
         auto* swatch = new QLabel(legend_);
         swatch->setFixedSize(26, 14);
         swatch->setPixmap(MakeSwatch(*it, swatch->size()));
         auto* label = new QLabel(QString::fromStdString(it->name_), legend_);
         grid->addWidget(swatch, row, 0);
         grid->addWidget(label, row, 1);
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
