#pragma once

#include <scwx/grib/lambert_grid.hpp>

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace scwx::grib
{

/** One field of a forecast model, such as the temperature near the ground. */
struct GribField
{
   std::uint8_t       category_ {};
   std::uint8_t       number_ {};
   LambertGrid        grid_;
   std::vector<float> values_ {}; // South to north, each row west to east
};

/**
 * Reads GRIB edition 2 messages that follow one another.
 *
 * Covers what the HRRR model is sent in: a Lambert conformal grid without
 * missing values, packed simply (template 5.0) or in groups with spatial
 * differencing (5.2 and 5.3).
 *
 * @return Empty when anything is damaged or packed in another way
 */
std::optional<std::vector<GribField>> ParseGrib(std::string_view data);

} // namespace scwx::grib
