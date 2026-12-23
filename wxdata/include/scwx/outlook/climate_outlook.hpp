#pragma once

#include <scwx/outlook/outlook.hpp>

namespace scwx::outlook
{

/**
 * Temperature and precipitation outlooks of the Climate Prediction Center: the
 * chance of more or less than usual. Only the latest are to be had.
 */
std::optional<Outlook> ParseCpcOutlook(std::string_view text, Hazard hazard);

std::optional<Outlook> DownloadCpcOutlook(const Product&           product,
                                          const std::atomic<bool>& running);

/** "JFM 2027" as "Jan to Mar 2027". Others stay as they are. */
std::string GetSeasonName(const std::string& season);

} // namespace scwx::outlook
