#include <scwx/outlook/rain_outlook.hpp>
#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/outlook/shapefile.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <array>

#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::outlook
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::outlook::rain_outlook";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kWpcUrl_ {
   "https://www.wpc.ncep.noaa.gov/exper/eromap/geojson"};
static const std::string kIemUrl_ {
   "https://mesonet.agron.iastate.edu/cgi-bin/request/gis/spc_outlooks.py"};

static const std::string kNoRisk_ {"No excessive rain expected"};

struct Risk
{
   std::string_view label_;
   std::string_view name_;
   std::string_view fill_;
   std::string_view line_;
};

// Colors of the map service of the Weather Service
static constexpr std::array kRisks_ {
   Risk {"MRGL", "Marginal risk (at least 5%)", "#38A800", "#00734C"},
   Risk {"SLGT", "Slight risk (at least 15%)", "#FFFE00", "#E69800"},
   Risk {"MDT", "Moderate risk (at least 40%)", "#F50000", "#8A0000"},
   Risk {"HIGH", "High risk (at least 70%)", "#FF69C5", "#FF00FF"}};

/** The marginal risk is 0. */
static void
AddRisk(Outlook& outlook, std::size_t index, std::vector<Shape> shapes)
{
   const Risk& risk = kRisks_.at(index);
   AddArea(outlook,
           {.label_  = std::string {risk.label_},
            .name_   = std::string {risk.name_},
            .fill_   = std::string {risk.fill_},
            .line_   = std::string {risk.line_},
            .order_  = static_cast<int>(index),
            .shapes_ = std::move(shapes)});
}

static void Finish(Outlook& outlook)
{
   std::ranges::stable_sort(outlook.areas_, {}, &Area::order_);
   if (outlook.empty())
   {
      outlook.note_ = kNoRisk_;
   }
}

static TimePoint ParseTime(const std::string& format, const std::string& text)
{
   const auto time = util::TryParseDateTime<std::chrono::seconds>(format, text);
   return time.has_value() ? TimePoint {*time} : TimePoint {};
}

std::optional<Outlook> ParseWpcOutlook(std::string_view text)
{
   auto features = ParseFeatures(text);
   if (!features.has_value())
   {
      return std::nullopt;
   }

   static const std::string kFormat_ {"%Y-%m-%d %H:%M:%S"};

   Outlook outlook {};
   for (Feature& feature : *features)
   {
      const auto& properties = feature.properties_;
      outlook.issued_ = ParseTime(kFormat_, GetText(properties, "ISSUE_TIME"));
      outlook.begin_  = ParseTime(kFormat_, GetText(properties, "START_TIME"));
      outlook.end_    = ParseTime(kFormat_, GetText(properties, "END_TIME"));

      // 0 is a point in the middle of nowhere, for no risk
      const auto* number = properties.if_contains("dn");
      if (number != nullptr && number->is_number())
      {
         const auto risk = number->to_number<double>();
         if (risk >= 1.0 && risk <= static_cast<double>(kRisks_.size()) &&
             !feature.shapes_.empty())
         {
            AddRisk(outlook,
                    static_cast<std::size_t>(risk) - 1,
                    std::move(feature.shapes_));
         }
      }
   }
   if (outlook.end_ == TimePoint {})
   {
      logger_->warn("A rain outlook without a time");
      return std::nullopt;
   }
   Finish(outlook);
   return outlook;
}

std::optional<Outlook> ParsePastWpcOutlook(const std::string& zip,
                                           TimePoint          time)
{
   auto features = ReadZippedShapefile(zip);
   if (!features.has_value())
   {
      return std::nullopt;
   }

   static const std::string kFormat_ {"%Y%m%d%H%M"};

   // Everything on one map has the same time of issue
   TimePoint latest {};
   for (const Feature& feature : *features)
   {
      const TimePoint issued =
         ParseTime(kFormat_, GetText(feature.properties_, "PRODISS"));
      if (issued <= time)
      {
         latest = std::max(latest, issued);
      }
   }
   if (latest == TimePoint {})
   {
      return Outlook {};
   }

   Outlook outlook {.issued_ = latest};
   for (Feature& feature : *features)
   {
      const auto& properties = feature.properties_;
      if (ParseTime(kFormat_, GetText(properties, "PRODISS")) != latest)
      {
         continue;
      }
      outlook.begin_ = ParseTime(kFormat_, GetText(properties, "ISSUE"));
      outlook.end_   = ParseTime(kFormat_, GetText(properties, "EXPIRE"));
      const auto risk = std::ranges::find(
         kRisks_, GetText(properties, "THRESHOLD"), &Risk::label_);
      if (risk != kRisks_.cend() && !feature.shapes_.empty())
      {
         AddRisk(outlook,
                 static_cast<std::size_t>(risk - kRisks_.cbegin()),
                 std::move(feature.shapes_));
      }
   }
   Finish(outlook);
   return outlook;
}

std::optional<Outlook> DownloadWpcOutlook(const Product&           product,
                                          const std::atomic<bool>& running)
{
   const auto text =
      Download(fmt::format("{}/Day{}_Latest.geojson", kWpcUrl_, product.day_),
               {},
               running);
   return text.has_value() ? ParseWpcOutlook(*text) : std::nullopt;
}

std::optional<Outlook>
DownloadPastWpcOutlook(const Product&           product,
                       TimePoint                time,
                       const std::atomic<bool>& running)
{
   // They come out at least twice a day
   static constexpr auto kLongest_ = 30h;

   const auto getTime = [](TimePoint value)
   {
      return fmt::format("{:%Y-%m-%dT%H:%MZ}",
                         std::chrono::floor<std::chrono::minutes>(value));
   };
   const auto zip = Download(kIemUrl_,
                             {{"d", std::to_string(product.day_)},
                              {"type", "E"},
                              {"sts", getTime(time - kLongest_)},
                              {"ets", getTime(time + 1min)}},
                             running);
   if (!zip.has_value())
   {
      return std::nullopt;
   }
   if (zip->starts_with("ERROR"))
   {
      return Outlook {}; // "no results found for your query"
   }
   return ParsePastWpcOutlook(*zip, time);
}

} // namespace scwx::outlook
