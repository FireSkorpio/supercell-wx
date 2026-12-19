#pragma once

#include <functional>
#include <memory>
#include <string>

#include <QDockWidget>
#include <QTimer>

class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace scwx::qt::grui
{

class ChaserManager;

/**
 * Chasers window: the team, everyone, storm reports, and details of the
 * selected chaser.
 */
class ChasersPanel : public QDockWidget
{
public:
   explicit ChasersPanel(QWidget* parent);
   ~ChasersPanel() override = default;

   /** Called to show a place on the map. */
   void SetMoveHandler(std::function<void(double latitude, double longitude)>
                          handler);

protected:
   void showEvent(QShowEvent* event) override;

private:
   QTreeWidget* MakeList(const QStringList& headers);
   void         AddChaserList(QTreeWidget* list, bool teamOnly);

   void Update();
   void UpdateChasers(QTreeWidget* list, bool teamOnly);
   void UpdateReports();
   void UpdateDetails();
   void ShowChaser(const std::string& marker);

   std::shared_ptr<ChaserManager>      chaserManager_;
   std::function<void(double, double)> moveHandler_ {};

   QLineEdit*   filterEdit_ {nullptr};
   QTabWidget*  tabs_ {nullptr};
   QTreeWidget* teamList_ {nullptr};
   QTreeWidget* allList_ {nullptr};
   QTreeWidget* reportList_ {nullptr};
   QLabel*      teamHintLabel_ {nullptr};
   QLabel*      nameLabel_ {nullptr};
   QLabel*      detailLabel_ {nullptr};
   QPushButton* goButton_ {nullptr};
   QPushButton* followButton_ {nullptr};
   QPushButton* teamButton_ {nullptr};
   QLabel*      statusLabel_ {nullptr};

   QTimer ageTimer_ {};
   bool   updating_ {false};
};

} // namespace scwx::qt::grui
