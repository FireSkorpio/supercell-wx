#pragma once

#include <scwx/common/geographic.hpp>

#include <optional>

namespace scwx::storm
{

/** Where something is heading, not where it comes from. */
struct Motion
{
   double headingDegrees_ {};
   double speedMph_ {};
};

/** The point a distance away from another one, along a great circle. */
common::Coordinate MoveAlong(const common::Coordinate& start,
                             double                    headingDegrees,
                             double                    miles);

common::Coordinate
MoveAlong(const common::Coordinate& start, const Motion& motion, double minutes);

struct Intercept
{
   common::Coordinate point_ {};
   double             miles_ {};
   double             bearingDegrees_ {};
   double             driveMinutes_ {};
   // When the storm gets to the same point
   double stormMinutes_ {};
   // Nearest the straight line comes to the center of the storm on the way
   double nearestMiles_ {};
};

/**
 * The first point on the path of a storm that can be reached ahead of it.
 *
 * Everything is a straight line. Roads are not considered, so the driving speed
 * has to be lower than what the road allows.
 *
 * @param [in] start Where the drive starts
 * @param [in] stormNow Where the storm is now
 * @param [in] motion Motion of the storm
 * @param [in] driveMph Average speed along the straight line
 * @param [in] leadMinutes How long before the storm to get there
 *
 * @return Empty when there is no such point within three hours
 */
std::optional<Intercept> FindIntercept(const common::Coordinate& start,
                                       const common::Coordinate& stormNow,
                                       const Motion&             motion,
                                       double                    driveMph,
                                       double                    leadMinutes);

struct ClosestApproach
{
   double miles_ {};
   double minutes_ {};        // Zero when the storm is moving away
   double bearingDegrees_ {}; // From the place to the storm at that time
};

/** When a storm comes nearest to a place, within the next three hours. */
ClosestApproach FindClosestApproach(const common::Coordinate& place,
                                    const common::Coordinate& stormNow,
                                    const Motion&             motion);

} // namespace scwx::storm
