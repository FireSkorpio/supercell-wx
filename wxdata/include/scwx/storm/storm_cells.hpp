#pragma once

#include <scwx/common/geographic.hpp>
#include <scwx/storm/storm_math.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace scwx::wsr88d::rpg
{
class GraphicProductMessage;
class StormTrackingInformationMessage;
} // namespace scwx::wsr88d::rpg

namespace scwx::storm
{

using TimePoint = std::chrono::system_clock::time_point;

/** Rotation the radar found near a storm. */
struct Rotation
{
   int                rank_ {};      // Strength rank, higher is stronger
   std::string        rankText_ {};  // With its letter, such as "14L"
   int                lowLevelKnots_ {}; // Rotational velocity
   int                maxKnots_ {};
   bool               tvs_ {false};  // Tornado vortex signature
   common::Coordinate position_ {};
   TimePoint          time_ {}; // When it was there, about
};

/** What the hail algorithm of the radar expects. */
struct Hail
{
   int    severePercent_ {};
   int    anyPercent_ {};
   double inches_ {};
   bool   lessThan_ {false}; // "Smaller than" the size
};

/** A storm found by the tracking of one radar. */
struct StormCell
{
   std::string              id_ {}; // Such as "T3". Other radars differ.
   common::Coordinate       position_ {};
   TimePoint                time_ {};
   std::optional<Motion>    motion_ {}; // Empty for a new storm
   std::optional<int>       maxDbz_ {};
   std::optional<int>       maxDbzFeet_ {};
   std::optional<Rotation>  rotation_ {};
   std::optional<Hail>      hail_ {};
};

/** Storms from the NST product, strongest first. */
std::vector<StormCell>
GetStormCells(const wsr88d::rpg::StormTrackingInformationMessage& message,
              const common::Coordinate&                          radar);

/** Adds rotation from the NMD product of the same scan. */
void AddRotation(std::vector<StormCell>&                   cells,
                 const wsr88d::rpg::GraphicProductMessage& message,
                 const common::Coordinate&                 radar);

/** Adds hail from the NHI product of the same scan. */
void AddHail(std::vector<StormCell>&                   cells,
             const wsr88d::rpg::GraphicProductMessage& message);

} // namespace scwx::storm
