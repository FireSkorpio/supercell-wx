#pragma once

#include <memory>

#include <QWidget>

namespace scwx::qt::grui
{

/** The Outlooks tab: a map, what can be shown on it, and the text with it. */
class OutlookPage : public QWidget
{
public:
   explicit OutlookPage(QWidget* parent = nullptr);
   ~OutlookPage() override;

   OutlookPage(const OutlookPage&)            = delete;
   OutlookPage& operator=(const OutlookPage&) = delete;
   OutlookPage(OutlookPage&&)                 = delete;
   OutlookPage& operator=(OutlookPage&&)      = delete;

   void ResetView();
   void Zoom(double delta);

protected:
   void showEvent(QShowEvent* event) override;
   void hideEvent(QHideEvent* event) override;

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
