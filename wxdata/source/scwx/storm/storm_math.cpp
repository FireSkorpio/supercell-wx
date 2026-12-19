#include <scwx/storm/storm_math.hpp>
#include <scwx/spotter/spotter_tracker.hpp>

#include <algorithm>
#include <cmath>

namespace scwx::storm
{

static constexpr double kEarthRadiusMiles_ = 3958.7613;
static constexpr double kMinutesPerHour_   = 60.0;
static constexpr double kMaxMinutes_       = 180.0;
static constexpr double kHalfCircle_       = 180.0;
static constexpr double kFullCircle_       = 360.0;

static double GetMiles(const common::Coordinate& a, const common::Coordinate& b)
{
   return spotter::GetDistanceMiles(
      a.latitude_, a.longitude_, b.latitude_, b.longitude_);
}

static double GetBearing(const common::Coordinate& from,
                         const common::Coordinate& to)
{
   return spotter::GetBearingDegrees(
      from.latitude_, from.longitude_, to.latitude_, to.longitude_);
}

common::Coordinate MoveAlong(const common::Coordinate& start,
                             double                    headingDegrees,
                             double                    miles)
{
   const double angle     = miles / kEarthRadiusMiles_;
   const double heading   = headingDegrees * common::kDegreesToRadians;
   const double latitude  = start.latitude_ * common::kDegreesToRadians;
   const double longitude = start.longitude_ * common::kDegreesToRadians;

   const double newLatitude =
      std::asin(std::sin(latitude) * std::cos(angle) +
                std::cos(latitude) * std::sin(angle) * std::cos(heading));
   const double newLongitude =
      longitude +
      std::atan2(std::sin(heading) * std::sin(angle) * std::cos(latitude),
                 std::cos(angle) - std::sin(latitude) * std::sin(newLatitude));

   const double degrees = newLongitude / common::kDegreesToRadians;

   return {newLatitude / common::kDegreesToRadians,
           std::fmod(degrees + kFullCircle_ + kHalfCircle_, kFullCircle_) -
              kHalfCircle_};
}

common::Coordinate
MoveAlong(const common::Coordinate& start, const Motion& motion, double minutes)
{
   return MoveAlong(start,
                    motion.headingDegrees_,
                    motion.speedMph_ * minutes / kMinutesPerHour_);
}

std::optional<Intercept> FindIntercept(const common::Coordinate& start,
                                       const common::Coordinate& stormNow,
                                       const Motion&             motion,
                                       double                    driveMph,
                                       double                    leadMinutes)
{
   if (driveMph <= 0.0)
   {
      return std::nullopt;
   }

   // How far short of the meeting point the drive is after so many minutes
   const auto milesShort = [&](double minutes)
   {
      return GetMiles(start, MoveAlong(stormNow, motion, minutes + leadMinutes)) -
             driveMph * minutes / kMinutesPerHour_;
   };

   static constexpr double kStep_ = 0.5;

   double after = 0.0;
   while (milesShort(after) > 0.0)
   {
      after += kStep_;
      if (after > kMaxMinutes_)
      {
         return std::nullopt;
      }
   }

   double before = std::max(0.0, after - kStep_);

   static constexpr int kHalvings_ = 20;
   for (int i = 0; i < kHalvings_ && after > 0.0; ++i)
   {
      const double middle = (before + after) / 2.0;
      (milesShort(middle) > 0.0 ? before : after) = middle;
   }

   Intercept intercept {};
   intercept.driveMinutes_   = after;
   intercept.stormMinutes_   = after + leadMinutes;
   intercept.point_          = MoveAlong(stormNow, motion, after + leadMinutes);
   intercept.miles_          = GetMiles(start, intercept.point_);
   intercept.bearingDegrees_ = GetBearing(start, intercept.point_);
   intercept.nearestMiles_   = GetMiles(start, stormNow);

   static constexpr int kChecks_ = 200;
   for (int i = 1; i <= kChecks_; ++i)
   {
      const double part    = static_cast<double>(i) / kChecks_;
      intercept.nearestMiles_ = std::min(
         intercept.nearestMiles_,
         GetMiles(MoveAlong(start,
                            intercept.bearingDegrees_,
                            intercept.miles_ * part),
                  MoveAlong(stormNow, motion, after * part)));
   }

   return intercept;
}

ClosestApproach FindClosestApproach(const common::Coordinate& place,
                                    const common::Coordinate& stormNow,
                                    const Motion&             motion)
{
   static constexpr double kStep_ = 0.25;

   ClosestApproach closest {GetMiles(place, stormNow), 0.0, 0.0};

   for (double minutes = kStep_; minutes <= kMaxMinutes_; minutes += kStep_)
   {
      const double miles =
         GetMiles(place, MoveAlong(stormNow, motion, minutes));
      if (miles < closest.miles_)
      {
         closest.miles_   = miles;
         closest.minutes_ = minutes;
      }
   }

   closest.bearingDegrees_ =
      GetBearing(place, MoveAlong(stormNow, motion, closest.minutes_));
   return closest;
}

} // namespace scwx::storm
