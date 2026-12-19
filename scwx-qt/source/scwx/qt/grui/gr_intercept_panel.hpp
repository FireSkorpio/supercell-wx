#pragma once

#include <memory>

#include <QDockWidget>
#include <QTimer>

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTreeWidget;

namespace scwx::qt::grui
{

class ChaserManager;
class StormManager;

/**
 * Intercept window: who drives, which storm, where and when they meet, and the
 * storm update text.
 */
class InterceptPanel : public QDockWidget
{
public:
   explicit InterceptPanel(QWidget* parent);
   ~InterceptPanel() override = default;

   /** Copies the storm update, or says what is missing. */
   void CopyUpdate();

private:
   void Update();
   void UpdateStart();
   void UpdateStorms();
   void UpdateMotion();
   void UpdateResult();

   std::shared_ptr<ChaserManager> chaserManager_;
   std::shared_ptr<StormManager>  stormManager_;

   QComboBox*      startBox_ {nullptr};
   QPushButton*    pickStartButton_ {nullptr};
   QTreeWidget*    stormList_ {nullptr};
   QPushButton*    pickStormButton_ {nullptr};
   QPushButton*    clearButton_ {nullptr};
   QLabel*         motionLabel_ {nullptr};
   QCheckBox*      handBox_ {nullptr};
   QSpinBox*       headingBox_ {nullptr};
   QSpinBox*       speedBox_ {nullptr};
   QCheckBox*      rotationBox_ {nullptr};
   QSpinBox*       driveBox_ {nullptr};
   QSpinBox*       leadBox_ {nullptr};
   QLabel*         resultLabel_ {nullptr};
   QLabel*         warningLabel_ {nullptr};
   QPushButton*    copyButton_ {nullptr};
   QPlainTextEdit* updateText_ {nullptr};
   QLabel*         statusLabel_ {nullptr};

   QTimer  updateTimer_ {};
   QTimer  ageTimer_ {};
   QString copied_ {};
   bool    updating_ {false};
};

} // namespace scwx::qt::grui
