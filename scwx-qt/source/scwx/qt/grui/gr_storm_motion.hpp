#pragma once

#include <scwx/storm/storm_math.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include <QObject>
#include <QString>

namespace scwx::qt::grui
{

/**
 * The storm motion that storm relative velocity takes out, and whether folded
 * velocity is corrected. Both are the same for every panel.
 */
class StormMotion : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(StormMotion)

public:
   enum class Mode
   {
      Automatic, // The average of all storms, worked out by the radar
      Storm,     // The storm selected in the intercept tool
      Hand
   };

   struct Current
   {
      storm::Motion motion_ {};
      Mode          mode_ {Mode::Automatic}; // Where it really came from
      std::string   storm_ {};               // "T3"
   };

   explicit StormMotion();
   ~StormMotion() override;

   void Shutdown();

   [[nodiscard]] Mode mode() const;
   void               SetMode(Mode mode);
   /** Also changes to this motion. */
   void SetByHand(const storm::Motion& motion);

   [[nodiscard]] bool dealias() const;
   void               SetDealias(bool enabled);

   /**
    * Can be called from any thread. The first call for a radar starts to load
    * what it needs, and Changed follows.
    *
    * @param [in] time When the radar made the sweep
    *
    * @return Empty while it is not known
    */
   [[nodiscard]] std::optional<Current>
   Get(const std::string& radarId, std::chrono::system_clock::time_point time);

   static std::shared_ptr<StormMotion> Instance();

signals:
   void Changed();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

/** Such as "224° / 38 kt", with the direction it comes from. */
QString GetFromMotionText(const storm::Motion& motion);

/** Knots, and the direction something comes from. */
storm::Motion MakeMotionFrom(double directionDegrees, double knots);
double        GetFromDirection(const storm::Motion& motion);
double        GetKnots(const storm::Motion& motion);

} // namespace scwx::qt::grui
