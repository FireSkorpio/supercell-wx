#pragma once

#include <scwx/common/geographic.hpp>
#include <scwx/storm/hail.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include <QObject>
#include <QString>

namespace scwx::qt::grui
{

/**
 * How high the air is at freezing and at 20 below, which POSH and MEHS need. The
 * same for every panel.
 */
class FreezingLevels : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(FreezingLevels)

public:
   enum class Source
   {
      Radar,    // What the radar uses itself. Only live.
      Balloons, // Weather balloons near the radar
      Hand
   };

   struct Current
   {
      storm::FreezingLevel level_ {};
      Source               source_ {Source::Radar};
   };

   explicit FreezingLevels();
   ~FreezingLevels() override;

   void Shutdown();
   /** Without it nothing new is asked of the radar. */
   void SetPolling(bool polling);

   void SetAutomatic();
   /** Until the app closes, or it is made automatic again. */
   void               SetByHand(const storm::FreezingLevel& level);
   [[nodiscard]] bool by_hand() const;

   /**
    * Can be called from any thread. Starts to load what is missing, and Changed
    * follows.
    *
    * @param [in] place Where the radar is
    * @param [in] time When the radar made the scan
    *
    * @return Empty while it is not known
    */
   [[nodiscard]] std::optional<Current>
   Get(const std::string&                    radarId,
       const common::Coordinate&             place,
       std::chrono::system_clock::time_point time);

   static std::shared_ptr<FreezingLevels> Instance();

signals:
   void Changed();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

/** Such as "13.9 / 23.1 kft", freezing first. */
QString GetFreezingLevelText(const storm::FreezingLevel& level);

double GetKilofeet(double meters);
double GetMetersFromKilofeet(double kilofeet);

} // namespace scwx::qt::grui
