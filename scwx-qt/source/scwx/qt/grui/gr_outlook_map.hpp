#pragma once

#include <scwx/common/geographic.hpp>
#include <scwx/outlook/bulletins.hpp>
#include <scwx/outlook/outlook.hpp>

#include <functional>
#include <memory>
#include <vector>

#include <QImage>
#include <QOpenGLWidget>

namespace scwx::qt::grui
{

/** Red for a tornado watch, blue for a severe one, purple for a discussion. */
const char* GetBulletinColor(outlook::BulletinType type);

/** A circle with a letter or number in it, for a place on the map. */
QImage MakeSymbol(const outlook::Area& area);

/** Diagonal lines, closer together for 2 and 3. Repeats without a seam. */
QImage MakeHatch(int hatch);

/**
 * A plain map of the country with areas on it. Uses the map provider and key of
 * the radar maps. MapLibre draws the areas, below its own borders and names.
 */
class OutlookMap : public QOpenGLWidget
{
public:
   using Bulletins = std::vector<std::shared_ptr<const outlook::Bulletin>>;
   using CursorHandler =
      std::function<void(const common::Coordinate&, const QPoint& global)>;

   explicit OutlookMap(QWidget* parent = nullptr);
   ~OutlookMap() override;

   OutlookMap(const OutlookMap&)            = delete;
   OutlookMap& operator=(const OutlookMap&) = delete;
   OutlookMap(OutlookMap&&)                 = delete;
   OutlookMap& operator=(OutlookMap&&)      = delete;

   /** Null for none. */
   void SetOutlook(const std::shared_ptr<const outlook::Outlook>& outlook);
   void SetBulletins(const Bulletins& bulletins);

   /** What ResetView() shows, the lower 48 states if not set. */
   void SetHome(const common::Coordinate& southWest,
                const common::Coordinate& northEast);
   void SetDefaultHome();
   void ResetView();
   /** Around the middle, in zoom levels. */
   void Zoom(double delta);

   /** How far apart two places are on the screen, in pixels. */
   [[nodiscard]] double GetDistance(const common::Coordinate& one,
                                    const common::Coordinate& other) const;

   void SetHoverHandler(CursorHandler handler);
   void SetClickHandler(CursorHandler handler);

protected:
   void initializeGL() override;
   void paintGL() override;
   void resizeEvent(QResizeEvent* event) override;
   void mousePressEvent(QMouseEvent* event) override;
   void mouseMoveEvent(QMouseEvent* event) override;
   void mouseReleaseEvent(QMouseEvent* event) override;
   void wheelEvent(QWheelEvent* event) override;

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
