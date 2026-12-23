#pragma once

#include <scwx/outlook/outlook.hpp>

namespace scwx::outlook
{

/**
 * Excessive rainfall outlooks of the Weather Prediction Center: the chance of
 * more rain than the ground can take, within 25 miles.
 */

/** Reads the GeoJSON files of the center, which only has the latest. */
std::optional<Outlook> ParseWpcOutlook(std::string_view text);

/**
 * Reads the zipped shapefile of the Iowa Environmental Mesonet, with everything
 * that came out in a period. Takes the last one before this time.
 */
std::optional<Outlook> ParsePastWpcOutlook(const std::string& zip,
                                           TimePoint          time);

std::optional<Outlook> DownloadWpcOutlook(const Product&           product,
                                          const std::atomic<bool>& running);
std::optional<Outlook> DownloadPastWpcOutlook(const Product& product,
                                              TimePoint      time,
                                              const std::atomic<bool>& running);

} // namespace scwx::outlook
