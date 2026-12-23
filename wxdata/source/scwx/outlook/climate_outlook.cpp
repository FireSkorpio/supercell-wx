#include <scwx/outlook/climate_outlook.hpp>
#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <array>

#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::outlook
{

static const std::string logPrefix_ = "scwx::outlook::climate_outlook";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kUrl_ {
   "https://mapservices.weather.noaa.gov/vector/rest/services/outlooks"};

static constexpr std::array<int, 7> kChances_ {33, 40, 50, 60, 70, 80, 90};

using Colors = std::array<std::string_view, kChances_.size()>;

// The colors of the center, from the lowest chance to the highest
static constexpr Colors kWarm_ {"#E7B168",
                                "#E38B4B",
                                "#DA5731",
                                "#C93B1A",
                                "#B32E05",
                                "#912600",
                                "#702100"};
static constexpr Colors kCold_ {"#BFCBE4",
                                "#A0C0DF",
                                "#77B5E2",
                                "#389FDC",
                                "#005DA1",
                                "#2E216F",
                                "#221852"};
static constexpr Colors kWet_ {"#B3D9AB",
                               "#95CE7F",
                               "#48B430",
                               "#009620",
                               "#007814",
                               "#28600A",
                               "#285300"};
static constexpr Colors kDry_ {"#F0D493",
                               "#D8A74F",
                               "#BB6D33",
                               "#9B5031",
                               "#934639",
                               "#804000",
                               "#4F2F2F"};

static constexpr std::string_view kNormalColor_ {"#A0A0A0"};
static constexpr std::string_view kEqualColor_ {"#4B525C"};
static constexpr std::string_view kLine_ {"#2A2F36"};

static double GetNumber(const boost::json::object& properties,
                        std::string_view           key)
{
   const auto* value = properties.if_contains(key);
   return value != nullptr && value->is_number() ? value->to_number<double>() :
                                                   0.0;
}

static TimePoint GetTime(const boost::json::object& properties,
                         std::string_view           key)
{
   return TimePoint {std::chrono::seconds {
      static_cast<std::int64_t>(GetNumber(properties, key) / 1000.0)}};
}

static std::string GetDate(TimePoint time)
{
   const std::chrono::year_month_day date {
      std::chrono::floor<std::chrono::days>(time)};
   return fmt::format("{:%b} {}, {}",
                      std::chrono::floor<std::chrono::seconds>(time),
                      static_cast<unsigned>(date.day()),
                      static_cast<int>(date.year()));
}

static Area
MakeArea(const std::string& category, double probability, Hazard hazard)
{
   Area area {.line_ = std::string {kLine_}};
   if (category == "EC")
   {
      area.label_ = "EC";
      area.name_  = "Equal chances of above, near and below normal";
      area.fill_  = kEqualColor_;
      area.order_ = -2;
      return area;
   }
   if (category != "Above" && category != "Below")
   {
      area.label_ = "Normal";
      area.name_  = "Near normal";
      area.fill_  = kNormalColor_;
      area.order_ = -1;
      return area;
   }

   const bool above = category == "Above";
   const bool rain  = hazard == Hazard::Precipitation;

   // The highest step that it reaches
   const auto  next = std::ranges::upper_bound(kChances_, probability);
   const auto  step = static_cast<std::size_t>(
      std::max<std::ptrdiff_t>(next - kChances_.cbegin() - 1, 0));
   const Colors& colors = rain ? (above ? kWet_ : kDry_) :
                                 (above ? kWarm_ : kCold_);

   const std::string chance =
      step + 1 < kChances_.size() ?
         fmt::format("{} to {}%", kChances_.at(step), kChances_.at(step + 1)) :
         fmt::format("over {}%", kChances_.at(step));
   area.label_ = fmt::format("{} {}", category, kChances_.at(step));
   area.name_  = fmt::format("{}, {} chance",
                            rain ? (above ? "Wetter" : "Drier") :
                                    (above ? "Warmer" : "Colder"),
                            chance);
   area.fill_ = colors.at(step);
   // Warmer and wetter come first in the legend, which starts at the end
   static constexpr int kBelow_ = 100;
   area.order_ = static_cast<int>(step) + (above ? kBelow_ : 0);
   return area;
}

std::string GetSeasonName(const std::string& season)
{
   static constexpr std::string_view kLetters_ {"JFMAMJJASONDJF"};
   static constexpr std::array       kMonths_ {"Jan",
                                         "Feb",
                                         "Mar",
                                         "Apr",
                                         "May",
                                         "Jun",
                                         "Jul",
                                         "Aug",
                                         "Sep",
                                         "Oct",
                                         "Nov",
                                         "Dec"};
   const auto space = season.find(' ');
   const auto first = space == 3 ? kLetters_.find(season.substr(0, space)) :
                                   std::string_view::npos;
   return first == std::string_view::npos ?
             season :
             fmt::format("{} to {}{}",
                         kMonths_.at(first),
                         kMonths_.at((first + 2) % kMonths_.size()),
                         season.substr(space));
}

std::optional<Outlook> ParseCpcOutlook(std::string_view text, Hazard hazard)
{
   auto features = ParseFeatures(text);
   if (!features.has_value() || features->empty())
   {
      return std::nullopt;
   }

   Outlook outlook {};
   for (Feature& feature : *features)
   {
      const auto& properties = feature.properties_;
      outlook.issued_        = GetTime(properties, "fcst_date");
      outlook.period_ = GetSeasonName(GetText(properties, "valid_seas"));
      if (const TimePoint end = GetTime(properties, "end_date");
          end != TimePoint {})
      {
         // Whole days, the last one included
         outlook.begin_  = GetTime(properties, "start_date");
         outlook.end_    = end + std::chrono::days {1};
         outlook.period_ =
            fmt::format("{} to {}", GetDate(outlook.begin_), GetDate(end));
      }
      if (feature.shapes_.empty())
      {
         continue;
      }

      Area area = MakeArea(
         GetText(properties, "cat"), GetNumber(properties, "prob"), hazard);
      area.shapes_ = std::move(feature.shapes_);
      AddArea(outlook, std::move(area));
   }

   if (outlook.period_.empty())
   {
      logger_->warn("A climate outlook without a time");
      return std::nullopt;
   }
   std::ranges::stable_sort(outlook.areas_, {}, &Area::order_);
   return outlook;
}

std::optional<Outlook> DownloadCpcOutlook(const Product&           product,
                                          const std::atomic<bool>& running)
{
   // Without these two, it is 12 MB of coastline
   const auto text = Download(fmt::format("{}/{}/query", kUrl_, product.layer_),
                              {{"where", "1=1"},
                               {"outFields", "*"},
                               {"maxAllowableOffset", "0.03"},
                               {"geometryPrecision", "2"},
                               {"f", "geojson"}},
                              running);
   return text.has_value() ? ParseCpcOutlook(*text, product.hazard_) :
                             std::nullopt;
}

} // namespace scwx::outlook
