#pragma once

#include <scwx/storm/velocity.hpp>

#include <vector>

namespace scwx::storm
{

/**
 * Azimuthal shear of dealiased velocity, in 1/s. Positive is counterclockwise
 * (cyclonic).
 *
 * At each bin a plane is fitted by least squares to the bins around it, 5 by 5
 * at half a degree (Smith and Elmore 2004). The shear is how fast the plane
 * changes across the beam.
 *
 * @return By radial, then gate, like the sweep. NaN where there is too little
 *         data.
 */
std::vector<float> GetAzimuthalShear(const VelocitySweep& sweep);

/**
 * Normalized rotation: shear made comparable at all distances, so that 1 is
 * significant and 2.5 extreme.
 *
 * Far from the radar the beam is wider than a tornado's circulation and
 * measures less shear, so beyond 30 km it is scaled up with the square root of
 * the distance. NaN within 10 km of the radar.
 */
float GetNormalizedRotation(float shear, float meters);

/** Replaces the velocity with normalized rotation. */
void MakeNormalizedRotation(VelocitySweep& sweep);

} // namespace scwx::storm
