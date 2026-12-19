#pragma once

#include <scwx/spotter/spotter_types.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace scwx::spotter
{

/**
 * Reads positions and storm reports from the Spotter Network developer API.
 *
 * https://www.spotternetwork.org/pages/api
 *
 * Reading needs no account. Their terms allow personal, non-commercial use and
 * keeping data for up to 48 hours, so nothing here is written to disk.
 */
class SpotterNetworkProvider
{
public:
   static const std::string kDefaultServer_;

   explicit SpotterNetworkProvider(std::string server = kDefaultServer_);
   ~SpotterNetworkProvider();

   SpotterNetworkProvider(const SpotterNetworkProvider&)            = delete;
   SpotterNetworkProvider& operator=(const SpotterNetworkProvider&) = delete;
   SpotterNetworkProvider(SpotterNetworkProvider&&)                 = delete;
   SpotterNetworkProvider& operator=(SpotterNetworkProvider&&)      = delete;

   /** Everyone who updated in the last 3 hours, or empty on failure. */
   std::optional<std::vector<Position>> GetPositions();

   /**
    * The last known positions of certain spotters, however old they are, or
    * empty on failure.
    */
   std::optional<std::vector<Position>>
   GetLastPositions(const std::vector<std::string>& markers);

   /** Reports from the last 3 hours, or empty on failure. */
   std::optional<std::vector<Report>> GetReports();

   /** Stops any request in progress. Later requests fail at once. */
   void Shutdown() noexcept;

   static std::optional<std::vector<Position>>
   ParsePositions(std::string_view text);
   static std::optional<std::vector<Report>> ParseReports(std::string_view text);

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::spotter
