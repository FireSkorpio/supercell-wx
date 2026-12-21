#include <scwx/qt/grui/gr_warnings_window.hpp>
#include <scwx/awips/impact_based_warnings.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/qt/model/alert_model.hpp>
#include <scwx/qt/types/qt_types.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <chrono>

#include <QApplication>
#include <QDateTime>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSizeGrip>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

// Qt parents own the widgets created here
// NOLINTBEGIN(cppcoreguidelines-owning-memory)

namespace scwx::qt::grui
{

using Column = model::AlertModel::Column;

static constexpr int kDefaultWidth_  = 520;
static constexpr int kDefaultHeight_ = 210;
static constexpr int kMinimumWidth_  = 320;
static constexpr int kFoldedWidth_   = 230;
static constexpr int kMargin_        = 12;
static constexpr int kRefreshMs_     = 15000;

static int ToInt(Column column)
{
   return static_cast<int>(column);
}

/** Active warnings only, nearest first, with short names. */
class WarningsProxyModel : public QSortFilterProxyModel
{
public:
   explicit WarningsProxyModel(QObject* parent) : QSortFilterProxyModel(parent)
   {
      setSortRole(types::ItemDataRole::SortRole);
   }

   [[nodiscard]] WarningType TypeOfRow(int sourceRow) const
   {
      const auto* alertModel = static_cast<model::AlertModel*>(sourceModel());
      const auto  key        = alertModel->key(alertModel->index(sourceRow, 0));

      if (key.significance_ != awips::Significance::Warning)
      {
         return WarningType::Unknown;
      }

      switch (key.phenomenon_)
      {
      case awips::Phenomenon::SnowSquall:
         return WarningType::SnowSquall;
      case awips::Phenomenon::Marine:
         return WarningType::Marine;
      case awips::Phenomenon::FlashFlood:
         return WarningType::FlashFlood;
      case awips::Phenomenon::SevereThunderstorm:
         return WarningType::SevereThunderstorm;
      case awips::Phenomenon::Tornado:
         break;
      default:
         return WarningType::Unknown;
      }

      const int threat =
         alertModel
            ->data(alertModel->index(sourceRow, ToInt(Column::ThreatCategory)),
                   types::ItemDataRole::SortRole)
            .toInt();
      if (threat == static_cast<int>(awips::ibw::ThreatCategory::Catastrophic))
      {
         return WarningType::TornadoEmergency;
      }

      // The tornado column is only filled when there is a tag
      const bool observed =
         alertModel
            ->data(alertModel->index(sourceRow, ToInt(Column::Tornado)),
                   Qt::DisplayRole)
            .isValid();

      return observed ? WarningType::TornadoReported : WarningType::Tornado;
   }

   [[nodiscard]] QVariant data(const QModelIndex& index,
                               int                role) const override
   {
      const QModelIndex sourceIndex = mapToSource(index);

      if (role == Qt::ForegroundRole &&
          index.column() == ToInt(Column::Phenomenon))
      {
         return QColor {ColorOf(TypeOfRow(sourceIndex.row()))};
      }

      if (role == Qt::DisplayRole)
      {
         if (index.column() == ToInt(Column::Phenomenon))
         {
            return NameOf(TypeOfRow(sourceIndex.row()));
         }
         if (index.column() == ToInt(Column::EndTime))
         {
            return QString::fromStdString(scwx::util::TimeString(
                      Time(sourceIndex.row(), Column::EndTime),
                      scwx::util::time::default_clock_format(),
                      scwx::util::time::current_time_zone(),
                      false))
               .section(QLatin1Char {' '}, 1);
         }
      }

      if (role == Qt::ToolTipRole)
      {
         // The whole row, for what does not fit
         return QObject::tr("%1\n%2\nUntil %3")
            .arg(NameOf(TypeOfRow(sourceIndex.row())),
                 QSortFilterProxyModel::data(
                    index.siblingAtColumn(ToInt(Column::Counties)),
                    Qt::DisplayRole)
                    .toString(),
                 data(index.siblingAtColumn(ToInt(Column::EndTime)),
                      Qt::DisplayRole)
                    .toString());
      }

      return QSortFilterProxyModel::data(index, role);
   }

   [[nodiscard]] QVariant headerData(int             section,
                                     Qt::Orientation orientation,
                                     int             role) const override
   {
      if (role == Qt::DisplayRole && orientation == Qt::Horizontal)
      {
         if (section == ToInt(Column::Phenomenon))
         {
            return QObject::tr("Type");
         }
         if (section == ToInt(Column::Counties))
         {
            return QObject::tr("Counties");
         }
         if (section == ToInt(Column::EndTime))
         {
            return QObject::tr("Expires");
         }
      }
      if (role == Qt::SizeHintRole)
      {
         return {};
      }
      return QSortFilterProxyModel::headerData(section, orientation, role);
   }

   void Reevaluate() { invalidate(); }

protected:
   [[nodiscard]] bool
   filterAcceptsRow(int                sourceRow,
                    const QModelIndex& /* sourceParent */) const override
   {
      if (TypeOfRow(sourceRow) == WarningType::Unknown)
      {
         return false;
      }

      // For a past event, what was active then
      const auto selected = timelineManager_->GetSelectedTime();
      return selected == std::chrono::system_clock::time_point {} ?
                Time(sourceRow, Column::EndTime) >= scwx::util::time::now() :
                Time(sourceRow, Column::StartTime) <= selected &&
                   Time(sourceRow, Column::EndTime) >= selected;
   }

private:
   [[nodiscard]] std::chrono::system_clock::time_point
   Time(int sourceRow, Column column) const
   {
      return sourceModel()
         ->data(sourceModel()->index(sourceRow, ToInt(column)),
                types::ItemDataRole::TimePointRole)
         .value<std::chrono::system_clock::time_point>();
   }

   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};

   static QString NameOf(WarningType type)
   {
      switch (type)
      {
      case WarningType::SnowSquall:
         return QObject::tr("Snow Squall Warning");
      case WarningType::Marine:
         return QObject::tr("Special Marine Warning");
      case WarningType::FlashFlood:
         return QObject::tr("Flash Flood Warning");
      case WarningType::SevereThunderstorm:
         return QObject::tr("Severe Thunderstorm Warning");
      case WarningType::Tornado:
         return QObject::tr("Tornado Warning");
      case WarningType::TornadoReported:
         return QObject::tr("Tornado Warning (confirmed)");
      case WarningType::TornadoEmergency:
         return QObject::tr("Tornado Emergency");
      default:
         return {};
      }
   }

   static const char* ColorOf(WarningType type)
   {
      switch (type)
      {
      case WarningType::SnowSquall:
         return "#38bdf8";
      case WarningType::Marine:
         return "#ffa94d";
      case WarningType::FlashFlood:
         return "#4ade80";
      case WarningType::SevereThunderstorm:
         return "#ffe14d";
      case WarningType::Tornado:
         return "#ff5c5c";
      case WarningType::TornadoReported:
         return "#ff7ad9";
      case WarningType::TornadoEmergency:
         return "#e879ff";
      default:
         return color::kText;
      }
   }
};

WarningsWindow::WarningsWindow(model::AlertModel* alertModel, QWidget* parent) :
    QFrame(parent),
    alertModel_ {alertModel},
    proxyModel_ {new WarningsProxyModel(this)}
{
   setObjectName("grWarningsWindow");
   setAttribute(Qt::WA_StyledBackground);
   setMinimumWidth(kMinimumWidth_);
   setStyleSheet(
      QStringLiteral("#grWarningsWindow { background: %1; border: 1px solid "
                     "%2; border-radius: 6px; }"
                     "QToolButton { border: 0; color: %3; padding: 2px 6px; }"
                     "QToolButton:hover { color: %4; }"
                     "QTreeView { background: transparent; border: 0; }")
         .arg(color::kPanel, color::kBorder, color::kMuted, color::kText));

   auto* layout = new QVBoxLayout(this);
   layout->setContentsMargins(1, 1, 1, 1);
   layout->setSpacing(0);

   // Header
   header_            = new QWidget(this);
   auto* headerLayout = new QHBoxLayout(header_);
   headerLayout->setContentsMargins(10, 4, 4, 4);

   titleLabel_ = new QLabel(tr("Active Warnings"), header_);
   titleLabel_->setStyleSheet(QStringLiteral("font-weight: 600;"));
   countLabel_ = new QLabel(QStringLiteral("0"), header_);
   countLabel_->setStyleSheet(QStringLiteral("color: %1;").arg(color::kMuted));

   const auto addButton = [&](const QString& text, const QString& toolTip)
   {
      auto* button = new QToolButton(header_);
      button->setText(text);
      button->setToolTip(toolTip);
      button->setFocusPolicy(Qt::NoFocus);
      return button;
   };
   QToolButton* foldButton =
      addButton(QStringLiteral("\u2013"), tr("Fold to the title"));
   QToolButton* closeButton =
      addButton(QStringLiteral("\u2715"),
                tr("Close. Open it again from the Windows menu."));

   headerLayout->addWidget(titleLabel_);
   headerLayout->addWidget(countLabel_);
   headerLayout->addStretch(1);
   headerLayout->addWidget(foldButton);
   headerLayout->addWidget(closeButton);
   header_->setCursor(Qt::SizeAllCursor);
   foldButton->setCursor(Qt::ArrowCursor);
   closeButton->setCursor(Qt::ArrowCursor);
   layout->addWidget(header_);

   // List
   proxyModel_->setSourceModel(alertModel_);
   view_ = new QTreeView(this);
   view_->setModel(proxyModel_);
   view_->setRootIsDecorated(false);
   view_->setUniformRowHeights(true);
   view_->setAllColumnsShowFocus(true);
   view_->setFocusPolicy(Qt::NoFocus);
   view_->setContextMenuPolicy(Qt::CustomContextMenu);
   view_->setTextElideMode(Qt::ElideRight);

   for (int column = 0; column < proxyModel_->columnCount(); ++column)
   {
      view_->setColumnHidden(column,
                             column != ToInt(Column::Phenomenon) &&
                                column != ToInt(Column::State) &&
                                column != ToInt(Column::Counties) &&
                                column != ToInt(Column::EndTime));
   }

   static constexpr int kTypeWidth_    = 190;
   static constexpr int kStateWidth_   = 56;
   static constexpr int kExpiresWidth_ = 92;

   QHeaderView* columns = view_->header();
   columns->setStretchLastSection(false);
   columns->setSectionResizeMode(QHeaderView::Interactive);
   columns->setSectionResizeMode(ToInt(Column::Counties),
                                 QHeaderView::Stretch);
   columns->resizeSection(ToInt(Column::Phenomenon), kTypeWidth_);
   columns->resizeSection(ToInt(Column::State), kStateWidth_);
   columns->resizeSection(ToInt(Column::EndTime), kExpiresWidth_);

   proxyModel_->sort(ToInt(Column::Distance), Qt::AscendingOrder);
   layout->addWidget(view_, 1);

   // Footer
   auto* footer       = new QWidget(this);
   auto* footerLayout = new QHBoxLayout(footer);
   footerLayout->setContentsMargins(10, 2, 2, 2);
   helpLabel_ = new QLabel(tr("Nearest first. Click for the full text, "
                              "double-click to go there."),
                           footer);
   helpLabel_->setStyleSheet(
      QStringLiteral("color: %1; font-size: 11px;").arg(color::kMuted));
   footerLayout->addWidget(helpLabel_, 1);
   footerLayout->addWidget(
      new QSizeGrip(footer), 0, Qt::AlignRight | Qt::AlignBottom);
   layout->addWidget(footer);

   // A click opens the text, unless it turns out to be a double click
   auto* clickTimer = new QTimer(this);
   clickTimer->setSingleShot(true);
   auto clickedKey = std::make_shared<types::TextEventKey>();

   connect(clickTimer,
           &QTimer::timeout,
           this,
           [this, clickedKey]()
           {
              if (readHandler_)
              {
                 readHandler_(*clickedKey);
              }
           });
   connect(view_,
           &QTreeView::clicked,
           this,
           [this, clickTimer, clickedKey](const QModelIndex& index)
           {
              *clickedKey = alertModel_->key(proxyModel_->mapToSource(index));
              clickTimer->start(QApplication::doubleClickInterval());
           });
   connect(view_,
           &QTreeView::doubleClicked,
           this,
           [this, clickTimer](const QModelIndex& index)
           {
              clickTimer->stop();

              const auto centroid = alertModel_->centroid(
                 alertModel_->key(proxyModel_->mapToSource(index)));
              if (moveHandler_ && centroid != common::Coordinate {0.0, 0.0})
              {
                 moveHandler_(centroid.latitude_, centroid.longitude_);
              }
           });
   connect(view_,
           &QTreeView::customContextMenuRequested,
           this,
           &WarningsWindow::ShowContextMenu);
   connect(foldButton,
           &QToolButton::clicked,
           this,
           [this]()
           {
              // From here on it stays the way it was put
              foldedWhenEmpty_ = false;
              keepOpen_        = folded_;
              SetFolded(!folded_);
           });
   connect(closeButton,
           &QToolButton::clicked,
           this,
           [this]()
           {
              if (closeHandler_)
              {
                 closeHandler_();
              }
           });

   // Counts follow the list, gathered up so a burst of warnings is one update
   auto* countTimer = new QTimer(this);
   countTimer->setSingleShot(true);
   countTimer->setInterval(0);
   connect(
      countTimer, &QTimer::timeout, this, [this]() { UpdateCounts(); });

   const auto scheduleCounts = [countTimer]() { countTimer->start(); };
   connect(
      proxyModel_, &QAbstractItemModel::rowsInserted, this, scheduleCounts);
   connect(proxyModel_, &QAbstractItemModel::rowsRemoved, this, scheduleCounts);
   connect(proxyModel_, &QAbstractItemModel::dataChanged, this, scheduleCounts);
   connect(proxyModel_, &QAbstractItemModel::modelReset, this, scheduleCounts);
   connect(
      proxyModel_, &QAbstractItemModel::layoutChanged, this, scheduleCounts);

   // Drop warnings as they expire
   auto* refreshTimer = new QTimer(this);
   connect(refreshTimer,
           &QTimer::timeout,
           this,
           [this]() { proxyModel_->Reevaluate(); });
   refreshTimer->start(kRefreshMs_);
   connect(manager::TimelineManager::Instance().get(),
           &manager::TimelineManager::SelectedTimeUpdated,
           this,
           [this]() { proxyModel_->Reevaluate(); });

   resize(kDefaultWidth_, kDefaultHeight_);
   openWidth_  = kDefaultWidth_;
   openHeight_ = kDefaultHeight_;

   parent->installEventFilter(this);
}

void WarningsWindow::SetCountsHandler(
   std::function<void(const std::map<WarningType, int>&)> handler)
{
   countsHandler_ = std::move(handler);
}

void WarningsWindow::SetReadHandler(
   std::function<void(const types::TextEventKey&)> handler)
{
   readHandler_ = std::move(handler);
}

void WarningsWindow::SetMoveHandler(
   std::function<void(double, double)> handler)
{
   moveHandler_ = std::move(handler);
}

void WarningsWindow::SetCloseHandler(std::function<void()> handler)
{
   closeHandler_ = std::move(handler);
}

void WarningsWindow::UpdateCounts()
{
   std::map<WarningType, int> counts {};

   for (int row = 0; row < proxyModel_->rowCount(); ++row)
   {
      const QModelIndex index =
         proxyModel_->mapToSource(proxyModel_->index(row, 0));
      ++counts[proxyModel_->TypeOfRow(index.row())];
   }

   const int total = proxyModel_->rowCount();
   titleLabel_->setText(total > 0 ? tr("Active Warnings") :
                                    tr("No active warnings"));
   countLabel_->setText(total > 0 ? QString::number(total) : QString {});

   FoldWhenEmpty();

   if (countsHandler_)
   {
      countsHandler_(counts);
   }
}

void WarningsWindow::ShowContextMenu(const QPoint& position)
{
   const QModelIndex index = view_->indexAt(position);

   if (!index.isValid())
   {
      return;
   }

   const types::TextEventKey key =
      alertModel_->key(proxyModel_->mapToSource(index));
   const common::Coordinate centroid = alertModel_->centroid(key);

   auto* menu = new QMenu(this);
   menu->setAttribute(Qt::WA_DeleteOnClose);
   menu->setToolTipsVisible(true);

   connect(menu->addAction(tr("Show full text")),
           &QAction::triggered,
           this,
           [this, key]()
           {
              if (readHandler_)
              {
                 readHandler_(key);
              }
           });
   connect(menu->addAction(tr("Go to nearest radar")),
           &QAction::triggered,
           this,
           [this, centroid]()
           {
              if (moveHandler_ && centroid != common::Coordinate {0.0, 0.0})
              {
                 moveHandler_(centroid.latitude_, centroid.longitude_);
              }
           });

   QAction* hideAction = menu->addAction(tr("Hide this warning"));
   hideAction->setEnabled(false);
   hideAction->setToolTip(tr("Not built yet"));

   menu->popup(view_->viewport()->mapToGlobal(position));
}

void WarningsWindow::FoldWhenEmpty()
{
   if (!placed_)
   {
      return;
   }

   if (proxyModel_->rowCount() > 0)
   {
      keepOpen_ = false;
      if (foldedWhenEmpty_)
      {
         foldedWhenEmpty_ = false;
         SetFolded(false);
      }
   }
   else if (!folded_ && !keepOpen_)
   {
      foldedWhenEmpty_ = true;
      SetFolded(true);
   }
}

void WarningsWindow::SetFolded(bool folded)
{
   if (folded_ == folded)
   {
      return;
   }

   if (folded)
   {
      openWidth_  = width();
      openHeight_ = height();
   }

   folded_ = folded;
   view_->setVisible(!folded);
   helpLabel_->parentWidget()->setVisible(!folded);

   // Keep the bottom edge still, since the window starts at the bottom
   const int bottom    = y() + height();
   const int newWidth  = folded ? kFoldedWidth_ : openWidth_;
   const int newHeight = folded ? header_->sizeHint().height() + 2 : openHeight_;
   setMinimumWidth(folded ? kFoldedWidth_ : kMinimumWidth_);
   setGeometry(x(), bottom - newHeight, newWidth, newHeight);
   KeepInside();
}

void WarningsWindow::KeepInside()
{
   const QWidget* area = parentWidget();

   if (area == nullptr || area->width() < kMinimumWidth_)
   {
      return;
   }

   const int newWidth  = std::min(width(), area->width());
   const int newHeight = std::min(height(), area->height());
   const int newX      = std::clamp(x(), 0, area->width() - newWidth);
   const int newY      = std::clamp(y(), 0, area->height() - newHeight);

   if (QRect {newX, newY, newWidth, newHeight} != geometry())
   {
      setGeometry(newX, newY, newWidth, newHeight);
   }
}

void WarningsWindow::SavePlace()
{
   if (!placed_)
   {
      return;
   }

   // Saved as the open window, whose bottom edge the folded one shares
   const int openWidth  = folded_ ? openWidth_ : width();
   const int openHeight = folded_ ? openHeight_ : height();

   GrSettings::Instance().warnings_window_geometry().StageValue(
      QStringLiteral("%1,%2,%3,%4")
         .arg(x())
         .arg(y() + height() - openHeight)
         .arg(openWidth)
         .arg(openHeight)
         .toStdString());
}

void WarningsWindow::RestorePlace()
{
   if (placed_)
   {
      // Only hidden, so it is still where it was
      KeepInside();
      return;
   }

   const QWidget* area = parentWidget();

   const QStringList saved =
      QString::fromStdString(GrSettings::Instance()
                                .warnings_window_geometry()
                                .GetStagedOrValue())
         .split(QLatin1Char {','}, Qt::SkipEmptyParts);

   static constexpr int kMinimumHeight_ = 80;
   static constexpr int kLegendSpace_   = 62;

   if (saved.size() == 4 && saved.at(2).toInt() >= kMinimumWidth_ &&
       saved.at(3).toInt() >= kMinimumHeight_)
   {
      setGeometry(saved.at(0).toInt(),
                  saved.at(1).toInt(),
                  saved.at(2).toInt(),
                  saved.at(3).toInt());
   }
   else
   {
      // Bottom left, above the color bar and the map logo
      move(kMargin_, area->height() - height() - kLegendSpace_ - kMargin_);
   }

   KeepInside();
   openWidth_  = width();
   openHeight_ = height();
   placed_     = true;

   UpdateCounts();
}

bool WarningsWindow::eventFilter(QObject* object, QEvent* event)
{
   if (object == parentWidget() && placed_ && event->type() == QEvent::Resize)
   {
      // Follow the nearest edges, so it keeps its place when the main window
      // changes size
      const auto* resized = static_cast<QResizeEvent*>(event);
      const QSize before  = resized->oldSize();
      const QSize grown   = resized->size() - before;

      if (before.isValid())
      {
         const bool right  = geometry().center().x() > before.width() / 2;
         const bool bottom = geometry().center().y() > before.height() / 2;
         move(x() + (right ? grown.width() : 0),
              y() + (bottom ? grown.height() : 0));
      }
      KeepInside();
   }

   return QFrame::eventFilter(object, event);
}

void WarningsWindow::mousePressEvent(QMouseEvent* event)
{
   if (event->button() == Qt::LeftButton &&
       header_->geometry().contains(event->position().toPoint()))
   {
      dragging_   = true;
      dragOffset_ = event->position().toPoint();
   }
   // Never let a click through to the map underneath
   event->accept();
}

void WarningsWindow::mouseMoveEvent(QMouseEvent* event)
{
   if (dragging_)
   {
      move(mapToParent(event->position().toPoint()) - dragOffset_);
      KeepInside();
   }
   event->accept();
}

void WarningsWindow::mouseReleaseEvent(QMouseEvent* event)
{
   if (dragging_)
   {
      dragging_ = false;
      SavePlace();
   }
   event->accept();
}

void WarningsWindow::resizeEvent(QResizeEvent* event)
{
   QFrame::resizeEvent(event);

   // Only a resize from the corner is worth remembering
   if (!folded_ && (QApplication::mouseButtons() & Qt::LeftButton) != 0 &&
       underMouse())
   {
      SavePlace();
   }
}

} // namespace scwx::qt::grui

// NOLINTEND(cppcoreguidelines-owning-memory)
