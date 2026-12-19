#pragma once

#include <scwx/spotter/spotter_types.hpp>

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace scwx::spotter
{

struct TrackPoint
{
   double    latitude_ {};
   double    longitude_ {};
   TimePoint time_ {};
};

/** A spotter, with what can be worked out from where they have been. */
struct Chaser
{
   Position                position_ {}; // The newest one
   std::vector<TrackPoint> track_ {};    // Oldest first, newest included
   // Worked out from the track, because the feed has no speed. Empty until
   // there are two positions to compare.
   std::optional<double> speedMph_ {};
   // From the track while moving, otherwise from the spotter's software
   std::optional<double> heading_ {};
};

/**
 * Turns position lists into chasers that keep their track. Not thread safe.
 */
class SpotterTracker
{
public:
   using ChaserMap = std::map<std::string, Chaser>; // By marker

   /** Longest track. Spotter Network allows keeping data for 48 hours. */
   static constexpr std::chrono::hours kTrackLength_ {3};

   /**
    * Takes in a list of positions.
    *
    * @param [in] positions Positions, in any order
    * @param [in] now Current time
    * @param [in] keep Markers to keep however old they are. Others are dropped
    * once they are older than the track length.
    */
   void Update(const std::vector<Position>&    positions,
               TimePoint                       now,
               const std::vector<std::string>& keep = {});

   void Clear();

   [[nodiscard]] const ChaserMap& chasers() const;
   [[nodiscard]] const Chaser*    Find(const std::string& marker) const;

private:
   static void UpdateMotion(Chaser& chaser);

   ChaserMap chasers_ {};
};

/** Great circle distance in miles. */
double GetDistanceMiles(double latitude1,
                        double longitude1,
                        double latitude2,
                        double longitude2);

/** Starting direction from the first point to the second, 0 to 360. */
double GetBearingDegrees(double latitude1,
                         double longitude1,
                         double latitude2,
                         double longitude2);

/** Compass point for a direction, such as "NE". */
std::string GetCompassPoint(double degrees);

} // namespace scwx::spotter
