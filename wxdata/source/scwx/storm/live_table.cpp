#include <scwx/storm/live_table.hpp>
#include <scwx/network/cpr.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/wsr88d/level3_file.hpp>

#include <sstream>

#include <boost/algorithm/string/case_conv.hpp>
#include <cpr/cpr.h>
#include <fmt/format.h>

namespace scwx::storm
{

static const std::string logPrefix_ = "scwx::storm::live_table";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kServer_ {
   "https://tgftp.nws.noaa.gov/SL.us008001/DF.of/DC.radar"};

std::shared_ptr<wsr88d::rpg::Level3Message>
DownloadLiveTable(const std::string&       radarId,
                  LiveTable                table,
                  const std::atomic<bool>& running)
{
   const std::string url = fmt::format(
      "{}/{}/SI.{}/sn.last",
      kServer_,
      table == LiveTable::Hail ? "DS.p59hi" : "DS.61tvs",
      boost::algorithm::to_lower_copy(radarId));

   const auto response =
      ::cpr::Get(::cpr::Url {url},
                 network::cpr::GetHeader(),
                 network::cpr::GetDefaultTimeout(),
                 network::cpr::GetDefaultConnectTimeout(),
                 network::cpr::GetDefaultLowSpeed(),
                 network::cpr::GetDefaultProgressCallback(running));

   if (response.status_code != ::cpr::status::HTTP_OK)
   {
      // Some radars have none
      if (running && response.status_code != ::cpr::status::HTTP_NOT_FOUND)
      {
         logger_->warn("Request for {} failed: {} ({})",
                       url,
                       response.status_code == 0 ? response.error.message :
                                                   response.status_line,
                       response.status_code);
      }
      return nullptr;
   }

   std::istringstream  is {response.text};
   wsr88d::Level3File file {};
   return file.LoadData(is) ? file.message() : nullptr;
}

} // namespace scwx::storm
