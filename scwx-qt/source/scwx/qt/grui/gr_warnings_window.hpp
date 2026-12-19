#pragma once

#include <scwx/qt/types/text_event_key.hpp>

#include <functional>
#include <map>

#include <QFrame>

class QAbstractItemModel;
class QLabel;
class QTreeView;

namespace scwx::qt::model
{
class AlertModel;
}

namespace scwx::qt::grui
{

/** The warning types with their own checkbox in the toolbar. */
enum class WarningType
{
   SnowSquall,
   Marine,
   FlashFlood,
   SevereThunderstorm,
   Tornado,          // Radar indicated
   TornadoReported,  // Confirmed
   TornadoEmergency, // Catastrophic
   Unknown
};

class WarningsProxyModel;

/**
 * Active Warnings window, floating over the map. It can be dragged by its
 * header, resized from its corner and folded to the header. It folds by itself
 * while there are no warnings.
 */
class WarningsWindow : public QFrame
{
public:
   explicit WarningsWindow(model::AlertModel* alertModel, QWidget* parent);
   ~WarningsWindow() override = default;

   void SetCountsHandler(
      std::function<void(const std::map<WarningType, int>&)> handler);
   void SetReadHandler(std::function<void(const types::TextEventKey&)> handler);
   void
   SetMoveHandler(std::function<void(double latitude, double longitude)> handler);
   void SetCloseHandler(std::function<void()> handler);

   void UpdateCounts();

   /** Puts the window back in its saved place, inside the map area. */
   void RestorePlace();

protected:
   bool eventFilter(QObject* object, QEvent* event) override;
   void mousePressEvent(QMouseEvent* event) override;
   void mouseMoveEvent(QMouseEvent* event) override;
   void mouseReleaseEvent(QMouseEvent* event) override;
   void resizeEvent(QResizeEvent* event) override;

private:
   void KeepInside();
   void SavePlace();
   void SetFolded(bool folded);
   void FoldWhenEmpty();
   void ShowContextMenu(const QPoint& position);

   model::AlertModel*  alertModel_;
   WarningsProxyModel* proxyModel_;
   QTreeView*          view_ {nullptr};
   QWidget*            header_ {nullptr};
   QLabel*             titleLabel_ {nullptr};
   QLabel*             countLabel_ {nullptr};
   QLabel*             helpLabel_ {nullptr};

   std::function<void(const std::map<WarningType, int>&)> countsHandler_ {};
   std::function<void(const types::TextEventKey&)>        readHandler_ {};
   std::function<void(double, double)>                    moveHandler_ {};
   std::function<void()>                                  closeHandler_ {};

   bool   folded_ {false};
   bool   foldedWhenEmpty_ {false}; // Folded by itself, so opens by itself
   bool   keepOpen_ {false};        // Opened by hand while empty
   bool   dragging_ {false};
   bool   placed_ {false};
   int    openWidth_ {0};
   int    openHeight_ {0};
   QPoint dragOffset_ {};
};

} // namespace scwx::qt::grui
