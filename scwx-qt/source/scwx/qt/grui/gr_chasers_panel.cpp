#include <scwx/qt/grui/gr_chasers_panel.hpp>
#include <scwx/qt/grui/gr_chaser_manager.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_theme.hpp>

#include <algorithm>

#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

// Qt parents own the widgets created here
// NOLINTBEGIN(cppcoreguidelines-owning-memory)

namespace scwx::qt::grui
{

static constexpr int kMarkerRole_    = Qt::UserRole;
static constexpr int kLatitudeRole_  = Qt::UserRole + 1;
static constexpr int kLongitudeRole_ = Qt::UserRole + 2;

static constexpr int kNameColumn_   = 0;
static constexpr int kMotionColumn_ = 1;
static constexpr int kAgeColumn_    = 2;

ChasersPanel::ChasersPanel(QWidget* parent) :
    QDockWidget(tr("Chasers"), parent),
    chaserManager_ {ChaserManager::Instance()}
{
   setObjectName("grChasersPanel");
   setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

   static constexpr int kMargin_       = 8;
   static constexpr int kMinimumWidth_ = 300;

   auto* contents = new QWidget(this);
   auto* layout   = new QVBoxLayout(contents);
   layout->setContentsMargins(kMargin_, kMargin_, kMargin_, kMargin_);
   contents->setMinimumWidth(kMinimumWidth_);

   filterEdit_ = new QLineEdit(contents);
   filterEdit_->setPlaceholderText(tr("Find a name or spotter number"));
   filterEdit_->setClearButtonEnabled(true);
   layout->addWidget(filterEdit_);

   tabs_ = new QTabWidget(contents);
   tabs_->setDocumentMode(true);
   tabs_->setFocusPolicy(Qt::NoFocus);
   layout->addWidget(tabs_, 1);

   const QStringList chaserHeaders {tr("Name"), tr("Moving"), tr("Updated")};
   teamList_   = MakeList(chaserHeaders);
   allList_    = MakeList(chaserHeaders);
   reportList_ = MakeList({tr("Report"), tr("Age"), tr("Place")});
   // The place is the long one here, and the kind of report must stay readable
   reportList_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
   reportList_->header()->setSectionResizeMode(2, QHeaderView::Stretch);

   auto* teamPage   = new QWidget(tabs_);
   auto* teamLayout = new QVBoxLayout(teamPage);
   teamLayout->setContentsMargins(0, 0, 0, 0);
   teamHintLabel_ =
      new QLabel(tr("Nobody is on your team yet. Check the box next to a "
                    "name under All, or click someone on the map and choose "
                    "Add to team."),
                 teamPage);
   teamHintLabel_->setWordWrap(true);
   teamHintLabel_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
   teamHintLabel_->setStyleSheet(
      QStringLiteral("color: %1; padding: 8px;").arg(color::kMuted));
   teamLayout->addWidget(teamHintLabel_);
   teamLayout->addWidget(teamList_, 1);

   tabs_->addTab(teamPage, tr("Team"));
   tabs_->addTab(allList_, tr("All"));
   tabs_->addTab(reportList_, tr("Reports"));

   // Details
   nameLabel_ = new QLabel(contents);
   nameLabel_->setTextFormat(Qt::PlainText);
   nameLabel_->setWordWrap(true);
   nameLabel_->setStyleSheet(QStringLiteral("font-weight: 600;"));
   detailLabel_ = new QLabel(contents);
   detailLabel_->setTextFormat(Qt::PlainText);
   detailLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
   detailLabel_->setWordWrap(true);
   layout->addWidget(nameLabel_);
   layout->addWidget(detailLabel_);

   auto*      buttonLayout = new QHBoxLayout();
   const auto addButton    = [&](const QString& text)
   {
      auto* button = new QPushButton(text, contents);
      button->setFocusPolicy(Qt::NoFocus);
      buttonLayout->addWidget(button);
      return button;
   };
   goButton_     = addButton(tr("Go to"));
   followButton_ = addButton(tr("Follow"));
   teamButton_   = addButton(tr("Add to team"));
   followButton_->setCheckable(true);
   goButton_->setToolTip(tr("Center the map here, on the nearest radar"));
   followButton_->setToolTip(
      tr("Keep the map on this chaser. It moves when a new position comes in, "
         "about once a minute."));
   layout->addLayout(buttonLayout);

   statusLabel_ = new QLabel(contents);
   statusLabel_->setWordWrap(true);
   layout->addWidget(statusLabel_);

   setWidget(contents);

   AddChaserList(teamList_, true);
   AddChaserList(allList_, false);

   connect(reportList_,
           &QTreeWidget::itemDoubleClicked,
           this,
           [this](QTreeWidgetItem* item, int)
           {
              if (moveHandler_)
              {
                 moveHandler_(item->data(0, kLatitudeRole_).toDouble(),
                              item->data(0, kLongitudeRole_).toDouble());
              }
           });
   connect(filterEdit_,
           &QLineEdit::textChanged,
           this,
           [this](const QString& text)
           {
              // Someone new to the team is only under All
              if (!text.isEmpty() && tabs_->currentIndex() != 1)
              {
                 tabs_->setCurrentIndex(1);
              }
              Update();
           });
   connect(goButton_,
           &QPushButton::clicked,
           this,
           [this]() { ShowChaser(chaserManager_->selected()); });
   connect(followButton_,
           &QPushButton::clicked,
           this,
           [this](bool checked)
           {
              chaserManager_->Follow(checked ? chaserManager_->selected() :
                                               std::string {});
           });
   connect(teamButton_,
           &QPushButton::clicked,
           this,
           [this]()
           {
              const std::string marker = chaserManager_->selected();
              chaserManager_->SetOnTeam(marker,
                                        !chaserManager_->IsOnTeam(marker));
           });

   connect(chaserManager_.get(),
           &ChaserManager::Updated,
           this,
           [this]() { Update(); });

   // Keeps the ages right between updates
   static constexpr int kAgeIntervalMs_ = 5000;
   connect(&ageTimer_, &QTimer::timeout, this, [this]() { Update(); });
   ageTimer_.start(kAgeIntervalMs_);

   Update();
}

void ChasersPanel::SetMoveHandler(std::function<void(double, double)> handler)
{
   moveHandler_ = std::move(handler);
}

QTreeWidget* ChasersPanel::MakeList(const QStringList& headers)
{
   auto* list = new QTreeWidget(this);
   list->setHeaderLabels(headers);
   list->setRootIsDecorated(false);
   list->setUniformRowHeights(true);
   list->setAllColumnsShowFocus(true);
   list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

   QHeaderView* header = list->header();
   header->setStretchLastSection(false);
   header->setSectionResizeMode(0, QHeaderView::Stretch);
   header->setSectionResizeMode(1, QHeaderView::ResizeToContents);
   header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
   return list;
}

void ChasersPanel::AddChaserList(QTreeWidget* list, bool teamOnly)
{
   list->headerItem()->setToolTip(
      kNameColumn_,
      teamOnly ? tr("Uncheck a name to take them off your team") :
                 tr("Check a name to put them on your team"));

   connect(list,
           &QTreeWidget::itemChanged,
           this,
           [this](QTreeWidgetItem* item, int column)
           {
              if (!updating_ && column == kNameColumn_)
              {
                 const std::string marker =
                    item->data(0, kMarkerRole_).toString().toStdString();
                 const bool onTeam = item->checkState(0) == Qt::Checked;

                 // Not right now, because it rebuilds this list
                 QTimer::singleShot(0,
                                    this,
                                    [this, marker, onTeam]() {
                                       chaserManager_->SetOnTeam(marker,
                                                                 onTeam);
                                    });
              }
           });
   connect(list,
           &QTreeWidget::currentItemChanged,
           this,
           [this](QTreeWidgetItem* item, QTreeWidgetItem*)
           {
              if (!updating_ && item != nullptr)
              {
                 const std::string marker =
                    item->data(0, kMarkerRole_).toString().toStdString();
                 QTimer::singleShot(0,
                                    this,
                                    [this, marker]()
                                    { chaserManager_->Select(marker); });
              }
           });
   connect(list,
           &QTreeWidget::itemDoubleClicked,
           this,
           [this](QTreeWidgetItem* item, int)
           {
              ShowChaser(item->data(0, kMarkerRole_).toString().toStdString());
           });
}

void ChasersPanel::ShowChaser(const std::string& marker)
{
   const spotter::Chaser* chaser = chaserManager_->Find(marker);

   if (chaser != nullptr && moveHandler_)
   {
      moveHandler_(chaser->position_.latitude_, chaser->position_.longitude_);
   }
}

void ChasersPanel::showEvent(QShowEvent* event)
{
   QDockWidget::showEvent(event);
   Update();
}

void ChasersPanel::Update()
{
   if (!isVisible() || updating_)
   {
      return;
   }

   updating_ = true;
   UpdateChasers(teamList_, true);
   UpdateChasers(allList_, false);
   UpdateReports();
   updating_ = false;

   const bool emptyTeam = chaserManager_->team().empty();
   teamHintLabel_->setVisible(emptyTeam);
   teamList_->setVisible(!emptyTeam);

   UpdateDetails();

   statusLabel_->setText(chaserManager_->GetStatusText());
   statusLabel_->setStyleSheet(
      QStringLiteral("color: %1; font-size: 11px;")
         .arg(chaserManager_->HasProblem() ? color::kAttention : color::kMuted));
}

void ChasersPanel::UpdateChasers(QTreeWidget* list, bool teamOnly)
{
   const QString     filter   = filterEdit_->text().trimmed();
   const std::string selected = chaserManager_->selected();
   const int         scroll   = list->verticalScrollBar()->value();

   std::vector<const spotter::Chaser*> chasers {};
   for (const auto& [marker, chaser] : chaserManager_->chasers())
   {
      if ((!teamOnly || chaserManager_->IsOnTeam(marker)) &&
          (teamOnly || filter.isEmpty() ||
           GetChaserName(chaser).contains(filter, Qt::CaseInsensitive) ||
           QString::fromStdString(marker).startsWith(filter)))
      {
         chasers.push_back(&chaser);
      }
   }
   std::ranges::sort(chasers,
                     [](const spotter::Chaser* a, const spotter::Chaser* b)
                     {
                        return GetChaserName(*a).localeAwareCompare(
                                  GetChaserName(*b)) < 0;
                     });

   list->clear();

   const auto addItem = [&](const std::string& marker, const QString& name)
   {
      auto* item = new QTreeWidgetItem(list);
      item->setText(kNameColumn_, name);
      item->setData(0, kMarkerRole_, QString::fromStdString(marker));
      item->setCheckState(0,
                          chaserManager_->IsOnTeam(marker) ? Qt::Checked :
                                                             Qt::Unchecked);
      if (marker == selected)
      {
         list->setCurrentItem(item);
      }
      return item;
   };

   for (const spotter::Chaser* chaser : chasers)
   {
      QTreeWidgetItem* item =
         addItem(chaser->position_.marker_, GetChaserName(*chaser));
      item->setText(kMotionColumn_, GetMotionText(*chaser));
      item->setText(kAgeColumn_, GetAgeText(chaser->position_.time_));

      if (chaserManager_->IsStale(*chaser))
      {
         item->setForeground(kAgeColumn_, QColor {color::kAttention});
         item->setToolTip(kAgeColumn_,
                          tr("No new position for a while. They may have lost "
                             "signal or stopped sharing."));
      }
   }

   // Someone who has no position at all still belongs in the team list
   if (teamOnly)
   {
      for (const std::string& marker : chaserManager_->team())
      {
         if (chaserManager_->Find(marker) == nullptr)
         {
            QTreeWidgetItem* item = addItem(
               marker,
               QStringLiteral("#%1").arg(QString::fromStdString(marker)));
            item->setText(kAgeColumn_, tr("no position"));
            item->setForeground(kAgeColumn_, QColor {color::kMuted});
         }
      }
   }

   list->verticalScrollBar()->setValue(scroll);
}

void ChasersPanel::UpdateReports()
{
   const auto& reports = chaserManager_->reports();
   const int   scroll  = reportList_->verticalScrollBar()->value();

   reportList_->clear();

   for (const spotter::Report& report : reports)
   {
      auto* item = new QTreeWidgetItem(reportList_);
      item->setText(0, QString::fromStdString(GetReportSummary(report)));
      item->setText(1, GetAgeText(report.time_));
      item->setText(2, QString::fromStdString(report.place_));
      item->setData(0, kLatitudeRole_, report.latitude_);
      item->setData(0, kLongitudeRole_, report.longitude_);

      // Spotters write this, so it must not be read as HTML
      const QString narrative =
         QString::fromStdString(report.name_ + "\n" + report.narrative_)
            .toHtmlEscaped()
            .replace(QLatin1Char {'\n'}, QStringLiteral("<br>"));
      for (int column = 0; column < reportList_->columnCount(); ++column)
      {
         item->setToolTip(column,
                          QStringLiteral("<span>%1</span>").arg(narrative));
      }
   }

   reportList_->verticalScrollBar()->setValue(scroll);
   tabs_->setTabText(2,
                     reports.empty() ? tr("Reports") :
                                       tr("Reports (%1)").arg(reports.size()));
}

void ChasersPanel::UpdateDetails()
{
   const std::string&     marker = chaserManager_->selected();
   const spotter::Chaser* chaser = chaserManager_->Find(marker);

   goButton_->setEnabled(chaser != nullptr);
   followButton_->setEnabled(chaser != nullptr);
   teamButton_->setEnabled(!marker.empty());
   followButton_->setChecked(!marker.empty() &&
                             chaserManager_->followed() == marker);
   followButton_->setText(followButton_->isChecked() ? tr("Following") :
                                                       tr("Follow"));
   teamButton_->setText(chaserManager_->IsOnTeam(marker) ?
                           tr("Remove") :
                           tr("Add to team"));
   teamButton_->setToolTip(tr("Your team is drawn bigger, with names and "
                              "trails. This list is saved."));

   if (chaser == nullptr)
   {
      nameLabel_->setText(
         marker.empty() ?
            tr("Nobody selected") :
            QStringLiteral("#%1").arg(QString::fromStdString(marker)));
      detailLabel_->setText(marker.empty() ?
                               tr("Click a chaser on the map or in the list") :
                               tr("No position from this spotter"));
      return;
   }

   const spotter::Position& position = chaser->position_;

   nameLabel_->setText(GetChaserName(*chaser));
   QStringList lines {
      tr("Spotter #%1").arg(QString::fromStdString(position.marker_)),
      tr("Moving: %1").arg(GetMotionText(*chaser)),
      QStringLiteral("%1, %2")
         .arg(position.latitude_, 0, 'f', 4)
         .arg(position.longitude_, 0, 'f', 4) +
         (position.gps_ ? QString {} : tr(" (entered by hand)")),
      tr("Updated %1 ago").arg(GetAgeText(position.time_))};
   if (chaserManager_->IsStale(*chaser))
   {
      lines.push_back(tr("This position is old. They may have lost signal."));
   }
   detailLabel_->setText(lines.join(QLatin1Char {'\n'}));
   detailLabel_->setStyleSheet(
      QStringLiteral("color: %1;")
         .arg(chaserManager_->IsStale(*chaser) ? color::kAttention :
                                                 color::kMuted));
}

} // namespace scwx::qt::grui

// NOLINTEND(cppcoreguidelines-owning-memory)
