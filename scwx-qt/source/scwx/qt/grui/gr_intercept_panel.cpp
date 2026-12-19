#include <scwx/qt/grui/gr_intercept_panel.hpp>
#include <scwx/qt/grui/gr_chaser_manager.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_storm_manager.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/spotter/spotter_tracker.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

// Qt parents own the widgets created here
// NOLINTBEGIN(cppcoreguidelines-owning-memory)

namespace scwx::qt::grui
{

// Entries of the start box that are not a spotter number
static const QString kFollowedStart_ {""};
static const QString kPointStart_ {"point"};

static QString GetDirectionText(double degrees)
{
   return QStringLiteral("%1 (%2\u00b0)")
      .arg(QString::fromStdString(spotter::GetCompassPoint(degrees)))
      .arg(std::lround(degrees) % 360);
}

InterceptPanel::InterceptPanel(QWidget* parent) :
    QDockWidget(tr("Intercept"), parent),
    chaserManager_ {ChaserManager::Instance()},
    stormManager_ {StormManager::Instance()}
{
   setObjectName("grInterceptPanel");
   setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

   static constexpr int kMargin_       = 8;
   static constexpr int kMinimumWidth_ = 300;

   auto* contents = new QWidget(this);
   auto* layout   = new QVBoxLayout(contents);
   layout->setContentsMargins(kMargin_, kMargin_, kMargin_, kMargin_);
   contents->setMinimumWidth(kMinimumWidth_);

   const auto addHeading = [&](const QString& text)
   {
      auto* label = new QLabel(text, contents);
      label->setStyleSheet(
         QStringLiteral("color: %1; font-size: 11px; font-weight: 600;")
            .arg(color::kMuted));
      layout->addWidget(label);
   };
   const auto makeButton = [&](const QString& text, const QString& toolTip)
   {
      auto* button = new QPushButton(text, contents);
      button->setToolTip(toolTip);
      button->setFocusPolicy(Qt::NoFocus);
      return button;
   };

   // Who drives
   addHeading(tr("DRIVING FROM"));
   auto* startLayout = new QHBoxLayout();
   startBox_         = new QComboBox(contents);
   startBox_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
   startBox_->setMinimumContentsLength(1);
   startBox_->setToolTip(tr("Who is driving to the storm"));
   pickStartButton_ =
      makeButton(tr("On map"), tr("Click a starting point on the map"));
   pickStartButton_->setCheckable(true);
   startLayout->addWidget(startBox_, 1);
   startLayout->addWidget(pickStartButton_);
   layout->addLayout(startLayout);

   // Storms
   addHeading(tr("STORM"));
   stormList_ = new QTreeWidget(contents);
   stormList_->setHeaderLabels(
      {tr("ID"), tr("Moves"), tr("dBZ"), tr("Rotation"), tr("Hail")});
   stormList_->headerItem()->setToolTip(
      0, tr("Names are given by this radar. Strongest rotation first, then in "
            "the order of the radar."));
   stormList_->headerItem()->setToolTip(
      1, tr("Direction and speed in %1").arg(GetSpeedUnit()));
   stormList_->headerItem()->setToolTip(
      2, tr("Strongest reflectivity in the storm"));
   stormList_->headerItem()->setToolTip(
      3, tr("Rotational velocity near the ground, in knots"));
   stormList_->headerItem()->setToolTip(
      4, tr("Largest size the radar expects. Not available for past events."));
   stormList_->setRootIsDecorated(false);
   stormList_->setUniformRowHeights(true);
   stormList_->setAllColumnsShowFocus(true);
   stormList_->header()->setStretchLastSection(false);
   stormList_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
   stormList_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
   layout->addWidget(stormList_, 1);

   auto* stormButtons = new QHBoxLayout();
   pickStormButton_ =
      makeButton(tr("Mark on map"),
                 tr("Click the part of the storm you care about, such as the "
                    "hook. It moves like the nearest tracked storm."));
   pickStormButton_->setCheckable(true);
   clearButton_ = makeButton(tr("Clear"), tr("Select no storm"));
   stormButtons->addWidget(pickStormButton_, 1);
   stormButtons->addWidget(clearButton_);
   layout->addLayout(stormButtons);

   motionLabel_ = new QLabel(contents);
   motionLabel_->setWordWrap(true);
   layout->addWidget(motionLabel_);

   auto* handLayout = new QHBoxLayout();
   handBox_         = new QCheckBox(tr("Set motion"), contents);
   handBox_->setToolTip(tr("Use your own storm motion"));
   headingBox_ = new QSpinBox(contents);
   headingBox_->setRange(0, 359);
   headingBox_->setWrapping(true);
   headingBox_->setPrefix(tr("to "));
   headingBox_->setSuffix(QStringLiteral("\u00b0"));
   headingBox_->setToolTip(
      tr("Direction the storm moves toward. 90 is east."));
   speedBox_ = new QSpinBox(contents);
   speedBox_->setRange(0, 120);
   speedBox_->setSuffix(tr(" mph"));
   handLayout->addWidget(handBox_);
   handLayout->addWidget(headingBox_, 1);
   handLayout->addWidget(speedBox_, 1);
   layout->addLayout(handLayout);

   rotationBox_ = new QCheckBox(tr("Track the rotation, when there is any"),
                                contents);
   rotationBox_->setToolTip(
      tr("Off: track the middle of the storm. The rotation is often a few miles "
         "from it."));
   layout->addWidget(rotationBox_);

   // Driving
   auto& grSettings = GrSettings::Instance();

   auto* form = new QFormLayout();
   driveBox_  = new QSpinBox(contents);
   driveBox_->setRange(5, 100);
   driveBox_->setSuffix(tr(" mph"));
   driveBox_->setValue(static_cast<int>(
      grSettings.intercept_drive_mph().GetStagedOrValue()));
   driveBox_->setToolTip(
      tr("Average speed in a straight line. Real roads are longer, so use less "
         "than you will drive."));
   leadBox_ = new QSpinBox(contents);
   leadBox_->setRange(0, 60);
   leadBox_->setSuffix(tr(" min early"));
   leadBox_->setValue(static_cast<int>(
      grSettings.intercept_lead_minutes().GetStagedOrValue()));
   leadBox_->setToolTip(
      tr("How long before the middle of the storm to be there"));
   form->addRow(tr("Straight-line speed"), driveBox_);
   form->addRow(tr("Be there"), leadBox_);
   layout->addLayout(form);

   // Result
   addHeading(tr("INTERCEPT"));
   resultLabel_ = new QLabel(contents);
   resultLabel_->setTextFormat(Qt::PlainText);
   resultLabel_->setWordWrap(true);
   resultLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
   layout->addWidget(resultLabel_);
   warningLabel_ = new QLabel(contents);
   warningLabel_->setTextFormat(Qt::PlainText);
   warningLabel_->setWordWrap(true);
   warningLabel_->setStyleSheet(
      QStringLiteral("color: %1;").arg(color::kAttention));
   layout->addWidget(warningLabel_);

   // Storm update
   const QString key = QString::fromStdString(
      grSettings.storm_update_key().GetStagedOrValue());
   copyButton_ = makeButton(
      key.isEmpty() ? tr("Copy storm update") :
                      tr("Copy storm update (%1)").arg(key),
      tr("Copies the text below, ready to paste in a chat"));
   layout->addWidget(copyButton_);
   updateText_ = new QPlainTextEdit(contents);
   updateText_->setReadOnly(true);
   updateText_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
   static constexpr int kTextHeight_ = 170;
   updateText_->setFixedHeight(kTextHeight_);
   updateText_->setStyleSheet(QStringLiteral("font-size: 11px;"));
   layout->addWidget(updateText_);

   statusLabel_ = new QLabel(contents);
   statusLabel_->setWordWrap(true);
   statusLabel_->setStyleSheet(
      QStringLiteral("color: %1; font-size: 11px;").arg(color::kMuted));
   layout->addWidget(statusLabel_);

   setWidget(contents);

   rotationBox_->setChecked(
      grSettings.intercept_use_rotation().GetStagedOrValue());

   // From here on, changes come from the person
   connect(startBox_,
           &QComboBox::activated,
           this,
           [this](int index)
           {
              const QString data = startBox_->itemData(index).toString();
              if (data == kPointStart_)
              {
                 stormManager_->UseStartPoint();
              }
              else
              {
                 stormManager_->SetStartMarker(data.toStdString());
              }
           });
   connect(pickStartButton_,
           &QPushButton::clicked,
           this,
           [this](bool checked)
           {
              stormManager_->SetPickMode(checked ? PickMode::Start :
                                                   PickMode::None);
           });
   connect(pickStormButton_,
           &QPushButton::clicked,
           this,
           [this](bool checked)
           {
              stormManager_->SetPickMode(checked ? PickMode::Storm :
                                                   PickMode::None);
           });
   connect(clearButton_,
           &QPushButton::clicked,
           this,
           [this]() { stormManager_->ClearStorm(); });
   connect(stormList_,
           &QTreeWidget::currentItemChanged,
           this,
           [this](QTreeWidgetItem* item, QTreeWidgetItem*)
           {
              if (!updating_ && item != nullptr)
              {
                 // Not right now, because it rebuilds this list
                 QTimer::singleShot(
                    0,
                    this,
                    [this, id = item->text(0).toStdString()]()
                    { stormManager_->SelectStorm(id); });
              }
           });

   const auto setMotion = [this]()
   {
      if (!updating_)
      {
         stormManager_->SetMotionByHand(
            handBox_->isChecked() ?
               std::optional<storm::Motion> {storm::Motion {
                  static_cast<double>(headingBox_->value()),
                  static_cast<double>(speedBox_->value())}} :
               std::nullopt);
      }
   };
   connect(handBox_, &QCheckBox::toggled, this, setMotion);
   connect(headingBox_, &QSpinBox::valueChanged, this, setMotion);
   connect(speedBox_, &QSpinBox::valueChanged, this, setMotion);

   connect(rotationBox_,
           &QCheckBox::toggled,
           this,
           [this, &grSettings](bool checked)
           {
              grSettings.intercept_use_rotation().StageValue(checked);
              Q_EMIT stormManager_->Updated();
           });
   connect(driveBox_,
           &QSpinBox::valueChanged,
           this,
           [this, &grSettings](int value)
           {
              grSettings.intercept_drive_mph().StageValue(value);
              Q_EMIT stormManager_->Updated();
           });
   connect(leadBox_,
           &QSpinBox::valueChanged,
           this,
           [this, &grSettings](int value)
           {
              grSettings.intercept_lead_minutes().StageValue(value);
              Q_EMIT stormManager_->Updated();
           });
   connect(copyButton_, &QPushButton::clicked, this, [this]() { CopyUpdate(); });

   // Several things change at once. Do the work one time.
   updateTimer_.setSingleShot(true);
   updateTimer_.setInterval(0);
   connect(&updateTimer_, &QTimer::timeout, this, [this]() { Update(); });
   connect(stormManager_.get(),
           &StormManager::Updated,
           this,
           [this]() { updateTimer_.start(); });

   // The storm moves between scans
   static constexpr int kAgeIntervalMs_ = 5000;
   connect(&ageTimer_,
           &QTimer::timeout,
           this,
           [this]()
           {
              if (isVisible() || stormManager_->GetTarget().has_value())
              {
                 Q_EMIT stormManager_->Updated();
              }
           });
   ageTimer_.start(kAgeIntervalMs_);

   // Open also means open behind another tab. Minimizing does not count.
   connect(toggleViewAction(),
           &QAction::toggled,
           this,
           [this](bool open) { stormManager_->SetWindowOpen(open); });

   Update();
}

void InterceptPanel::CopyUpdate()
{
   const QString text = QString::fromStdString(stormManager_->GetUpdateText());

   if (text.isEmpty())
   {
      copied_ = tr("Nothing copied. Pick a storm first.");
      show();
      raise();
   }
   else
   {
      QGuiApplication::clipboard()->setText(text);
      copied_ = tr("Storm update copied at %1.")
                   .arg(stormManager_->GetClockText(0.0));
   }
   updateTimer_.start();
}

void InterceptPanel::Update()
{
   if (updating_)
   {
      return;
   }

   updating_ = true;
   UpdateStart();
   UpdateStorms();
   UpdateMotion();
   UpdateResult();

   const QString status = stormManager_->GetStatusText();
   statusLabel_->setText(copied_.isEmpty() ? status : copied_ + "\n" + status);
   updating_ = false;
}

void InterceptPanel::UpdateStart()
{
   pickStartButton_->setChecked(stormManager_->pick_mode() == PickMode::Start);

   if (startBox_->view()->isVisible())
   {
      return;
   }

   const std::string selected = stormManager_->has_start_point() ?
                                   kPointStart_.toStdString() :
                                   stormManager_->start_marker();

   startBox_->clear();

   std::string followed = chaserManager_->followed();
   if (followed.empty())
   {
      followed = chaserManager_->selected();
   }
   const spotter::Chaser* followedChaser = chaserManager_->Find(followed);
   startBox_->addItem(
      followedChaser != nullptr ?
         tr("Selected chaser: %1").arg(GetChaserName(*followedChaser)) :
         tr("Selected chaser (nobody)"),
      kFollowedStart_);

   bool found = selected.empty();
   for (const std::string& marker : chaserManager_->team())
   {
      const spotter::Chaser* chaser = chaserManager_->Find(marker);
      if (chaser != nullptr)
      {
         startBox_->addItem(GetChaserName(*chaser),
                            QString::fromStdString(marker));
         found = found || marker == selected;
      }
   }
   startBox_->addItem(tr("Point on the map"), kPointStart_);
   found = found || stormManager_->has_start_point();

   // Someone who was picked and then left the list
   if (!found)
   {
      startBox_->addItem(QStringLiteral("#%1").arg(
                            QString::fromStdString(selected)),
                         QString::fromStdString(selected));
   }
   startBox_->setCurrentIndex(
      startBox_->findData(QString::fromStdString(selected)));
}

void InterceptPanel::UpdateStorms()
{
   const auto target = stormManager_->GetTarget();
   const int  scroll = stormList_->verticalScrollBar()->value();

   pickStormButton_->setChecked(stormManager_->pick_mode() == PickMode::Storm);
   clearButton_->setEnabled(target.has_value());

   stormList_->clear();
   std::vector<storm::StormCell> cells = stormManager_->cells();
   std::ranges::stable_sort(cells,
                            std::greater {},
                            [](const storm::StormCell& cell)
                            {
                               return cell.rotation_.has_value() ?
                                         cell.rotation_->lowLevelKnots_ :
                                         -1;
                            });
   for (const storm::StormCell& cell : cells)
   {
      auto* item = new QTreeWidgetItem(stormList_);
      item->setText(0, QString::fromStdString(cell.id_));
      item->setText(1,
                    cell.motion_.has_value() ?
                       GetShortMotionText(*cell.motion_) :
                       tr("new"));
      if (cell.maxDbz_.has_value())
      {
         item->setText(2, QString::number(*cell.maxDbz_));
      }
      item->setText(3, GetRotationSummary(cell));
      item->setText(4, GetHailSummary(cell));
      if (cell.rotation_.has_value() && cell.rotation_->tvs_)
      {
         item->setForeground(3, QColor {color::kAttention});
      }
      if (target.has_value() && target->name_ == cell.id_)
      {
         stormList_->setCurrentItem(item);
      }
   }
   stormList_->verticalScrollBar()->setValue(scroll);
}

void InterceptPanel::UpdateMotion()
{
   const auto target = stormManager_->GetTarget();
   const bool byHand = stormManager_->motion_by_hand().has_value();

   handBox_->setEnabled(target.has_value());
   handBox_->setChecked(byHand);
   headingBox_->setEnabled(byHand);
   speedBox_->setEnabled(byHand);

   if (!target.has_value())
   {
      motionLabel_->setText(tr("Pick a storm here or on the map."));
      return;
   }

   // Start from the known motion when it is switched to by hand
   if (!byHand && target->motion_.has_value())
   {
      headingBox_->setValue(static_cast<int>(
         std::lround(target->motion_->headingDegrees_) % 360));
      speedBox_->setValue(
         static_cast<int>(std::lround(target->motion_->speedMph_)));
   }

   const QString name =
      target->name_.empty() ?
         tr("Marked storm") :
         tr("Storm %1").arg(QString::fromStdString(target->name_));
   QString source {};
   switch (target->motionSource_)
   {
   case MotionSource::Radar:
      source = tr("from radar tracking");
      break;
   case MotionSource::Warning:
      source = tr("from the warning");
      break;
   case MotionSource::Hand:
      source = tr("set by you");
      break;
   case MotionSource::None:
      break;
   }
   motionLabel_->setText(
      target->motion_.has_value() ?
         tr("%1: %2, %3")
            .arg(name, GetStormMotionText(*target->motion_), source) :
         (target->name_.empty() ?
             tr("%1: no storm with a known motion is near. Set it below.") :
             tr("%1: motion not known yet. Set it below, or wait for the next "
                "scan."))
            .arg(name));
}

void InterceptPanel::UpdateResult()
{
   const auto target    = stormManager_->GetTarget();
   const auto start     = stormManager_->GetStart();
   const auto intercept = stormManager_->GetIntercept();

   QStringList result {};
   QStringList warnings {};

   if (target.has_value() && start.has_value())
   {
      const auto& from = start->position_;
      const auto& to   = target->position_;
      result << (target->atRotation_ ? tr("Rotation is %1 %2 of %3") :
                                       tr("Storm is %1 %2 of %3"))
                   .arg(GetDistanceText(spotter::GetDistanceMiles(
                           from.latitude_,
                           from.longitude_,
                           to.latitude_,
                           to.longitude_)),
                        GetDirectionText(spotter::GetBearingDegrees(
                           from.latitude_,
                           from.longitude_,
                           to.latitude_,
                           to.longitude_)),
                        start->name_);

      if (start->stale_)
      {
         warnings << tr("The position of %1 is old.").arg(start->name_);
      }
   }
   else if (target.has_value())
   {
      result << tr("Pick who is driving, or a point on the map.");
   }

   if (intercept.has_value())
   {
      result << tr("Go %1 %2")
                   .arg(GetDistanceText(intercept->miles_),
                        GetDirectionText(intercept->bearingDegrees_));
      const QString place = QString::fromStdString(
         stormManager_->towns().Describe(intercept->point_));
      result << tr("To %1%2, %3")
                   .arg(place.isEmpty() ? QString {} :
                                          place + QStringLiteral("\n"))
                   .arg(intercept->point_.latitude_, 0, 'f', 4)
                   .arg(intercept->point_.longitude_, 0, 'f', 4);
      result << tr("You arrive %1 (%2 min), storm %3")
                   .arg(stormManager_->GetClockText(intercept->driveMinutes_))
                   .arg(std::lround(intercept->driveMinutes_))
                   .arg(stormManager_->GetClockText(intercept->stormMinutes_));

      static constexpr double kTooCloseMiles_ = 5.0;
      if (intercept->nearestMiles_ < kTooCloseMiles_)
      {
         warnings << tr("The way there comes within %1 of the storm.")
                        .arg(GetDistanceText(intercept->nearestMiles_));
      }
   }
   else if (target.has_value() && start.has_value() &&
            target->motion_.has_value())
   {
      warnings << tr("Can't get ahead of this storm within 3 hours at this "
                     "speed.");
   }

   if (target.has_value() && start.has_value() && target->motion_.has_value())
   {
      const auto closest = storm::FindClosestApproach(
         start->position_, target->position_, *target->motion_);
      result << (closest.minutes_ < 1.0 ?
                    tr("Staying put: the storm is moving away") :
                    tr("Staying put: it passes %1 %2 at %3")
                       .arg(GetDistanceText(closest.miles_),
                            QString::fromStdString(spotter::GetCompassPoint(
                               closest.bearingDegrees_)),
                            stormManager_->GetClockText(closest.minutes_)));
   }

   if (target.has_value() && target->lost_)
   {
      warnings << tr("Not in the newest scan. This is an estimate from the "
                     "last time it was seen.");
   }

   if (result.isEmpty())
   {
      result << tr("--");
   }
   resultLabel_->setText(result.join('\n'));
   warningLabel_->setText(warnings.join('\n'));
   warningLabel_->setVisible(!warnings.isEmpty());

   const QString text = QString::fromStdString(stormManager_->GetUpdateText());
   copyButton_->setEnabled(!text.isEmpty());
   // Keeps a text selection while nothing changed
   if (updateText_->toPlainText() != text)
   {
      updateText_->setPlainText(text);
   }
}

// NOLINTEND(cppcoreguidelines-owning-memory)

} // namespace scwx::qt::grui
