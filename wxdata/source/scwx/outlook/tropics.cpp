#include <scwx/outlook/tropics.hpp>
#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/outlook/shapefile.hpp>
#include <scwx/util/json.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <fmt/chrono.h>
#include <fmt/format.h>
#include <re2/re2.h>

namespace scwx::outlook
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::outlook::tropics";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kNhcUrl_ {"https://www.nhc.noaa.gov"};
static const std::string kForecastUrl_ {kNhcUrl_ + "/gis/forecast/archive/"};
static const std::string kListUrl_ {
   "https://ftp.nhc.noaa.gov/atcf/index/storm_list.txt"};

// Every six hours, and up to a bit late. After that the storm is over.
static constexpr auto kAdvisoryInterval_ = 6h;
static constexpr auto kLongestAdvisory_  = 9h;
static constexpr auto kLongestGenesis_   = 12h;

static std::optional<double> GetNumber(const boost::json::object& properties,
                                       std::string_view           key)
{
   const std::string text  = GetText(properties, key);
   double            value = 0.0;
   const auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), value);
   // 9999 is for not known
   static constexpr double kUnknown_ = 9999.0;
   if (error != std::errc {} || !(std::abs(value) < kUnknown_))
   {
      return std::nullopt;
   }
   return value;
}

static std::optional<int> GetWhole(const boost::json::object& properties,
                                   std::string_view           key)
{
   const auto value = GetNumber(properties, key);
   return value.has_value() ?
             std::optional<int> {static_cast<int>(std::lround(*value))} :
             std::nullopt;
}

std::optional<TimePoint> ParseAdvisoryTime(const std::string& text)
{
   if (text.find('/') != std::string::npos)
   {
      const auto time = util::TryParseDateTime<std::chrono::seconds>(
         "%Y%m%d/%H%M", "20" + text);
      return time.has_value() ? std::optional<TimePoint> {*time} : std::nullopt;
   }

   static const std::map<std::string, int> kZones_ {
      {"UTC", 0},   {"GMT", 0},   {"AST", -4}, {"ADT", -3}, {"EST", -5},
      {"EDT", -4},  {"CST", -6},  {"CDT", -5}, {"MST", -7}, {"MDT", -6},
      {"PST", -8},  {"PDT", -7},  {"HST", -10}, {"CVT", -1}, {"SST", -11}};

   std::istringstream stream {text};
   int                clock = 0;
   std::string        half {};
   std::string        zone {};
   std::string        weekday {};
   std::string        month {};
   int                day  = 0;
   int                year = 0;
   stream >> clock >> half >> zone >> weekday >> month >> day >> year;

   const auto offset = kZones_.find(zone);
   if (stream.fail() || offset == kZones_.cend())
   {
      logger_->warn("Unknown time: {}", text);
      return std::nullopt;
   }
   const auto date = util::TryParseDateTime<std::chrono::seconds>(
      "%Y-%b-%d %H:%M", fmt::format("{}-{}-{:02} 00:00", year, month, day));
   if (!date.has_value())
   {
      return std::nullopt;
   }
   const std::chrono::hours hours {clock / 100 % 12 + (half == "PM" ? 12 : 0) -
                                   offset->second};
   return *date + hours + std::chrono::minutes {clock % 100};
}

int GetHurricaneCategory(int windKnots)
{
   static constexpr std::array<int, 5> kLowest_ {64, 83, 96, 113, 137};
   return static_cast<int>(
      std::ranges::upper_bound(kLowest_, windKnots) - kLowest_.cbegin());
}

/** "26/1800", the first one from a bit before the advisory on. */
static TimePoint GetValidTime(const std::string& text, TimePoint issued)
{
   int day   = 0;
   int clock = 0;
   if (!RE2::FullMatch(text, R"((\d{2})/(\d{4}))", &day, &clock))
   {
      return {};
   }
   static constexpr int kLongest_ = 10;
   const auto           first =
      std::chrono::floor<std::chrono::days>(issued - std::chrono::hours {12});
   for (int i = 0; i <= kLongest_; ++i)
   {
      const auto date = first + std::chrono::days {i};
      if (static_cast<unsigned>(std::chrono::year_month_day {date}.day()) ==
          static_cast<unsigned>(day))
      {
         return date + std::chrono::hours {clock / 100} +
                std::chrono::minutes {clock % 100};
      }
   }
   return {};
}

static std::vector<StormPosition>
GetPositions(const std::vector<Feature>& features, TimePoint issued)
{
   std::vector<StormPosition> positions {};
   for (const Feature& feature : features)
   {
      if (feature.shapes_.empty() ||
          feature.shapes_.front().type_ != ShapeType::Point)
      {
         continue;
      }
      const auto&       properties = feature.properties_;
      const std::string source     = GetText(properties, "STORMSRC");
      positions.push_back(
         {.place_      = feature.shapes_.front().rings_.front().front(),
          .time_       = GetValidTime(GetText(properties, "VALIDTIME"), issued),
          .hours_      = GetWhole(properties, "TAU").value_or(0),
          .windKnots_  = GetWhole(properties, "MAXWIND").value_or(0),
          .gustKnots_  = GetWhole(properties, "GUST").value_or(0),
          .pressure_   = GetWhole(properties, "MSLP"),
          .direction_  = GetWhole(properties, "TCDIR"),
          .speedKnots_ = GetWhole(properties, "TCSPD"),
          .tropical_   = source.empty() || source == "Tropical Cyclone"});
   }
   std::ranges::stable_sort(positions, {}, &StormPosition::hours_);
   return positions;
}

std::optional<StormAdvisory> ParseStormAdvisory(const std::string& zip)
{
   auto files = ReadZippedShapefiles(zip);
   if (!files.has_value())
   {
      return std::nullopt;
   }

   StormAdvisory         advisory {};
   std::vector<Feature>* points = nullptr;
   for (auto& [name, features] : *files)
   {
      if (features.empty())
      {
         continue;
      }
      if (name.ends_with("_pts"))
      {
         points = &features;
      }
      else if (name.ends_with("_pgn"))
      {
         advisory.cone_ = std::move(features.front().shapes_);
      }
      else if (name.ends_with("_lin"))
      {
         advisory.track_ = std::move(features.front().shapes_);
      }
      else if (name.ends_with("_wwlin"))
      {
         for (Feature& feature : features)
         {
            const std::string kind = GetText(feature.properties_, "TCWW");
            advisory.coast_.push_back(
               {.kind_ = kind, .shapes_ = std::move(feature.shapes_)});
         }
      }
   }
   if (points == nullptr)
   {
      logger_->warn("An advisory without places");
      return std::nullopt;
   }

   const auto& properties = points->front().properties_;
   const auto  issued     = ParseAdvisoryTime(GetText(properties, "ADVDATE"));
   if (!issued.has_value())
   {
      return std::nullopt;
   }
   advisory.issued_    = *issued;
   advisory.name_      = GetText(properties, "STORMNAME");
   advisory.number_    = GetWhole(properties, "STORMNUM").value_or(0);
   advisory.basin_     = boost::algorithm::to_upper_copy(
      GetText(properties, "BASIN"));
   advisory.positions_ = GetPositions(*points, *issued);

   // Old files have "IKE" instead of "Hurricane Ike"
   if (advisory.name_.find(' ') == std::string::npos &&
       !advisory.name_.empty() && !advisory.positions_.empty())
   {
      const int   wind = advisory.positions_.front().windKnots_;
      std::string name = boost::algorithm::to_lower_copy(advisory.name_);
      name.front() = advisory.name_.front();
      static constexpr int kStorm_ = 34;
      advisory.name_ = fmt::format("{} {}",
                                   GetHurricaneCategory(wind) > 0 ?
                                      "Hurricane" :
                                   wind >= kStorm_ ? "Tropical Storm" :
                                                     "Tropical Depression",
                                   name);
   }
   return advisory;
}

void ParseWindFields(const std::string& zip, StormAdvisory& advisory)
{
   auto files = ReadZippedShapefiles(zip);
   if (!files.has_value())
   {
      return;
   }
   for (auto& [name, features] : *files)
   {
      // The forecast has the current one too, at 0 hours
      if (!name.ends_with("_forecastradii"))
      {
         continue;
      }
      for (Feature& feature : features)
      {
         const auto& properties = feature.properties_;
         advisory.winds_.push_back(
            {.knots_  = GetWhole(properties, "RADII").value_or(0),
             .hours_  = GetWhole(properties, "TAU").value_or(0),
             .shapes_ = std::move(feature.shapes_)});
      }
   }
}

static constexpr double kMphPerKnot_ = 1.15078;

/** Like in the advisories, to the nearest 5. */
static int GetMph(int knots)
{
   return static_cast<int>(std::lround(knots * kMphPerKnot_ / 5.0)) * 5;
}

struct Strength
{
   std::string_view symbol_;
   std::string_view name_;
   std::string_view color_;
};

static Strength GetStrength(const StormPosition& position)
{
   static constexpr std::array kHurricanes_ {
      Strength {"1", "Category 1 hurricane", "#FFFFCC"},
      Strength {"2", "Category 2 hurricane", "#FFE775"},
      Strength {"3", "Category 3 hurricane", "#FFC140"},
      Strength {"4", "Category 4 hurricane", "#FF8F20"},
      Strength {"5", "Category 5 hurricane", "#FF6060"}};
   static constexpr int kStorm_ = 34;

   if (!position.tropical_)
   {
      return {"L", "No longer tropical", "#C0C0C0"};
   }
   if (const int category = GetHurricaneCategory(position.windKnots_);
       category > 0)
   {
      return kHurricanes_.at(static_cast<std::size_t>(category) - 1);
   }
   return position.windKnots_ >= kStorm_ ?
             Strength {"S", "Tropical storm", "#00FAF4"} :
             Strength {"D", "Tropical depression", "#5EBAFF"};
}

static std::string GetCompassName(int degrees)
{
   static constexpr std::array kNames_ {"N",  "NNE", "NE", "ENE", "E",  "ESE",
                                        "SE", "SSE", "S",  "SSW", "SW", "WSW",
                                        "W",  "WNW", "NW", "NNW"};
   static constexpr double     kStep_ = 22.5;
   const auto index = static_cast<std::size_t>(std::lround(degrees / kStep_));
   return kNames_.at(index % kNames_.size());
}

/** "Hurricane Helene: 90 mph (80 kt), category 1, 966 mb, NNE at 12 mph" */
static std::string GetSummary(const StormAdvisory& storm)
{
   std::string text = storm.name_;
   if (storm.positions_.empty())
   {
      return text;
   }
   const StormPosition& now = storm.positions_.front();
   text += fmt::format(
      ": {} mph ({} kt)", GetMph(now.windKnots_), now.windKnots_);
   if (const int category = GetHurricaneCategory(now.windKnots_); category > 0)
   {
      text += fmt::format(", category {}", category);
   }
   if (now.pressure_.has_value())
   {
      text += fmt::format(", {} mb", *now.pressure_);
   }
   if (now.direction_.has_value() && now.speedKnots_.value_or(0) > 0 &&
       *now.direction_ >= 0)
   {
      text += fmt::format(
         ", {} at {} mph",
         GetCompassName(*now.direction_),
         std::lround(*now.speedKnots_ * kMphPerKnot_));
   }
   return text;
}

static void AddCones(Outlook& outlook, const std::vector<StormAdvisory>& storms)
{
   struct Coast
   {
      std::string_view kind_;
      std::string_view name_;
      std::string_view color_;
   };
   // The least serious first
   static constexpr std::array kCoasts_ {
      Coast {"TWA", "Tropical storm watch", "#FFFF00"},
      Coast {"TWR", "Tropical storm warning", "#3D7BFF"},
      Coast {"HWA", "Hurricane watch", "#FF7FBF"},
      Coast {"HWR", "Hurricane warning", "#FF0000"}};

   Area cone {.label_   = "Cone",
              .name_    = "Where the center may go",
              .fill_    = "#FFFFFF",
              .line_    = "#FFFFFF",
              .order_   = 0,
              .opacity_ = 0.25};
   for (const StormAdvisory& storm : storms)
   {
      std::ranges::copy(storm.cone_, std::back_inserter(cone.shapes_));
   }
   if (!cone.shapes_.empty())
   {
      outlook.areas_.push_back(std::move(cone));
   }

   int order = 20;
   for (const Coast& coast : kCoasts_)
   {
      Area area {.label_ = std::string {coast.kind_},
                 .name_  = std::string {coast.name_},
                 .line_  = std::string {coast.color_},
                 .order_ = ++order,
                 .width_ = 5};
      for (const StormAdvisory& storm : storms)
      {
         for (const CoastWarning& warning : storm.coast_)
         {
            if (warning.kind_ == coast.kind_)
            {
               std::ranges::copy(warning.shapes_,
                                 std::back_inserter(area.shapes_));
            }
         }
      }
      if (!area.shapes_.empty())
      {
         outlook.areas_.push_back(std::move(area));
      }
   }
}

static void AddWinds(Outlook& outlook, const std::vector<StormAdvisory>& storms)
{
   struct Wind
   {
      int              knots_;
      std::string_view name_;
      std::string_view color_;
   };
   static constexpr std::array kWinds_ {
      Wind {34, "winds over 39 mph (34 kt)", "#FFD37F"},
      Wind {50, "winds over 58 mph (50 kt)", "#E69800"},
      Wind {64, "winds over 74 mph (64 kt)", "#FF3030"}};

   int order = 0;
   for (const bool now : {false, true})
   {
      for (const Wind& wind : kWinds_)
      {
         Area area {
            .label_   = fmt::format("{} {}", now ? "Now" : "Later", wind.knots_),
            .name_    = fmt::format(
               "{}, {}", now ? "Now" : "In the next days", wind.name_),
            .fill_    = std::string {wind.color_},
            .line_    = std::string {wind.color_},
            .order_   = ++order,
            .opacity_ = now ? 0.6 : 0.12,
            .width_   = now ? 2 : 1};
         for (const StormAdvisory& storm : storms)
         {
            for (const WindField& field : storm.winds_)
            {
               if (field.knots_ == wind.knots_ && (field.hours_ == 0) == now)
               {
                  std::ranges::copy(field.shapes_,
                                    std::back_inserter(area.shapes_));
               }
            }
         }
         if (!area.shapes_.empty())
         {
            outlook.areas_.push_back(std::move(area));
         }
      }
   }
}

/** The same storm has the same one of five names for its texts. */
static std::string GetTextId(const StormAdvisory& storm)
{
   static constexpr int kNames_ = 5;
   return fmt::format("TCD{}{}",
                      storm.basin_ == "EP" ? "EP" :
                      storm.basin_ == "CP" ? "CP" :
                                             "AT",
                      (std::max(storm.number_, 1) - 1) % kNames_ + 1);
}

Outlook MakeStormOutlook(const std::vector<StormAdvisory>& storms,
                         Hazard                            hazard)
{
   Outlook outlook {};
   if (storms.empty())
   {
      outlook.note_ = "No storms in the Atlantic or the eastern Pacific";
      return outlook;
   }

   if (hazard == Hazard::StormWind)
   {
      AddWinds(outlook, storms);
   }
   else
   {
      AddCones(outlook, storms);
   }

   static constexpr int kTrackOrder_ = 30;

   Area track {.label_  = "Track",
               .name_   = "Forecast track of the center",
               .line_   = "#FFFFFF",
               .order_  = kTrackOrder_,
               .width_  = 3,
               .legend_ = false};
   for (const StormAdvisory& storm : storms)
   {
      std::ranges::copy(storm.track_, std::back_inserter(track.shapes_));
      outlook.issued_ = std::max(outlook.issued_, storm.issued_);
      outlook.note_ +=
         (outlook.note_.empty() ? "" : "\n") + GetSummary(storm);
      if (hazard == Hazard::StormWind && storm.winds_.empty())
      {
         outlook.note_ += " (no wind fields for this one)";
      }
      outlook.textId_ +=
         (outlook.textId_.empty() ? "" : ",") + GetTextId(storm);
   }
   if (!track.shapes_.empty())
   {
      outlook.areas_.push_back(std::move(track));
   }

   int order = kTrackOrder_;
   for (const StormAdvisory& storm : storms)
   {
      for (const StormPosition& position : storm.positions_)
      {
         const Strength strength = GetStrength(position);
         outlook.areas_.push_back(
            {.label_ = fmt::format("{} {}", storm.name_, position.hours_),
             .name_  = fmt::format("{}\n{}, {} mph ({} kt), gusts {} mph",
                                  storm.name_,
                                  strength.name_,
                                  GetMph(position.windKnots_),
                                  position.windKnots_,
                                  GetMph(position.gustKnots_)),
             .fill_  = std::string {strength.color_},
             .line_  = "#101010",
             .order_ = ++order,
             .shapes_ = {{.type_  = ShapeType::Point,
                          .rings_ = {{position.place_}}}},
             .symbol_ = std::string {strength.symbol_},
             .time_   = position.time_,
             .legend_ = false});
      }
   }
   outlook.begin_ = outlook.issued_;
   outlook.end_   = outlook.issued_ + kLongestAdvisory_;
   return outlook;
}

std::optional<Outlook> ParseGenesisOutlook(const std::string& zip)
{
   auto files = ReadZippedShapefiles(zip);
   if (!files.has_value())
   {
      return std::nullopt;
   }

   Outlook outlook {};
   for (auto& [name, features] : *files)
   {
      std::string time {};
      if (!RE2::PartialMatch(name, R"(_(\d{12})$)", &time))
      {
         continue;
      }
      if (const auto issued = util::TryParseDateTime<std::chrono::seconds>(
             "%Y%m%d%H%M", time);
          issued.has_value())
      {
         outlook.issued_ = *issued;
      }

      for (Feature& feature : features)
      {
         if (feature.shapes_.empty())
         {
            continue;
         }
         const auto&       properties = feature.properties_;
         const std::string week       = GetText(properties, "PROB7DAY");
         const int         chance     = std::atoi(week.c_str());

         static constexpr int kMedium_ = 40;
         static constexpr int kHigh_   = 70;
         const std::string    color    = chance >= kHigh_   ? "#FF3030" :
                                         chance >= kMedium_ ? "#FFA500" :
                                                              "#FFFF00";

         const ShapeType type = feature.shapes_.front().type_;
         Area            area {
            .label_ = fmt::format("{} {} {}",
                                  GetText(properties, "BASIN"),
                                  GetText(properties, "AREA"),
                                  static_cast<int>(type)),
            .name_ = fmt::format("{} {}: {} chance of a storm in 7 days, "
                                            "{} in 2 days",
                                 GetText(properties, "BASIN"),
                                 GetText(properties, "AREA"),
                                 week,
                                 GetText(properties, "PROB2DAY")),
            .line_   = color,
            .order_  = chance + (type == ShapeType::Point ? 200 :
                                 type == ShapeType::Line  ? 100 :
                                                            0),
            .shapes_ = std::move(feature.shapes_)};
         if (type == ShapeType::Polygon)
         {
            area.fill_    = color;
            area.opacity_ = 0.4;
         }
         else
         {
            area.legend_ = false;
            area.width_  = 3;
         }
         if (type == ShapeType::Point)
         {
            area.fill_   = color;
            area.symbol_ = "X";
         }
         outlook.areas_.push_back(std::move(area));
      }
   }
   if (outlook.issued_ == TimePoint {})
   {
      logger_->warn("A tropical outlook without a time");
      return std::nullopt;
   }
   outlook.begin_ = outlook.issued_;
   outlook.end_   = outlook.issued_ + kLongestGenesis_;
   if (outlook.empty())
   {
      outlook.note_ = "No places where a storm may form";
   }
   std::ranges::stable_sort(outlook.areas_, {}, &Area::order_);
   return outlook;
}

std::optional<std::vector<ActiveStorm>> ParseActiveStorms(const std::string& text)
{
   const boost::json::value json   = util::json::ReadJsonString(text);
   const auto*              object = json.if_object();
   const auto*              value =
      object != nullptr ? object->if_contains("activeStorms") : nullptr;
   const auto* list = value != nullptr ? value->if_array() : nullptr;
   if (list == nullptr)
   {
      logger_->warn("Unexpected answer, no list of storms");
      return std::nullopt;
   }

   std::vector<ActiveStorm> storms {};
   for (const auto& item : *list)
   {
      const auto* storm   = item.if_object();
      const auto  getFile = [&](std::string_view key) -> std::string
      {
         const auto* entry = storm != nullptr ? storm->if_contains(key) : nullptr;
         const auto* files = entry != nullptr ? entry->if_object() : nullptr;
         std::string url =
            files != nullptr ? GetText(*files, "zipFile") : std::string {};
         return url.starts_with(kNhcUrl_ + "/") ? url : std::string {};
      };
      ActiveStorm active {.coneUrl_ = getFile("trackCone"),
                          .windUrl_ = getFile("forecastWindRadiiGIS")};
      if (!active.coneUrl_.empty()) // None before the first forecast
      {
         storms.push_back(std::move(active));
      }
   }
   return storms;
}

std::vector<ListedStorm> FindListedStorms(std::string_view list, TimePoint time)
{
   static constexpr std::size_t kBasin_  = 1;
   static constexpr std::size_t kNumber_ = 7;
   static constexpr std::size_t kYear_   = 8;
   static constexpr std::size_t kBegin_  = 11;
   static constexpr std::size_t kEnd_    = 12;
   static constexpr int         kLast_   = 49; // Higher ones are not storms yet

   // The list may never get an end for a storm, and none lasted longer
   static constexpr auto kLongest_ = std::chrono::days {40};
   static constexpr auto kBefore_  = 24h;

   const auto getTime = [](const std::string& text)
   { return util::TryParseDateTime<std::chrono::seconds>("%Y%m%d%H", text); };

   std::vector<ListedStorm> storms {};
   std::istringstream       stream {std::string {list}};
   std::string              line {};
   while (std::getline(stream, line))
   {
      std::vector<std::string> fields {};
      std::istringstream       parts {line};
      std::string              field {};
      while (std::getline(parts, field, ','))
      {
         fields.push_back(boost::algorithm::trim_copy(field));
      }
      if (fields.size() <= kEnd_)
      {
         continue;
      }

      const std::string& basin  = fields[kBasin_];
      const int          number = std::atoi(fields[kNumber_].c_str());
      const auto         begin  = getTime(fields[kBegin_]);
      if ((basin != "AL" && basin != "EP" && basin != "CP") || number < 1 ||
          number > kLast_ || !begin.has_value())
      {
         continue;
      }
      const auto      end = getTime(fields[kEnd_]);
      const TimePoint latest =
         // Some have an end that is before the start
         end.has_value() && *begin <= *end && *end < *begin + kLongest_ ?
            TimePoint {*end + kLongestAdvisory_} :
            TimePoint {*begin + kLongest_};
      if (*begin - kBefore_ <= time && time <= latest)
      {
         storms.push_back(
            {.id_    = boost::algorithm::to_lower_copy(basin) +
                       fields[kNumber_] + fields[kYear_],
             .begin_ = *begin,
             .end_   = latest});
      }
   }
   return storms;
}

/** Keeps what does not change, so that a loop asks only once. */
class DownloadCache
{
public:
   std::optional<std::string> Get(const std::string&       url,
                                  std::chrono::seconds     age,
                                  const std::atomic<bool>& running,
                                  bool*                    missing = nullptr)
   {
      {
         const std::scoped_lock lock {mutex_};
         const auto             it = pages_.find(url);
         if (it != pages_.cend() &&
             std::chrono::steady_clock::now() - it->second.time_ < age)
         {
            return it->second.text_;
         }
      }
      auto text = Download(url, {}, running, missing);
      if (text.has_value())
      {
         static constexpr std::size_t kMost_ = 100;

         const std::scoped_lock lock {mutex_};
         if (pages_.size() >= kMost_)
         {
            pages_.erase(std::ranges::min_element(
               pages_, {}, [](const auto& page) { return page.second.time_; }));
         }
         pages_.insert_or_assign(
            url,
            Page {.text_ = *text, .time_ = std::chrono::steady_clock::now()});
      }
      return text;
   }

private:
   struct Page
   {
      std::string                           text_ {};
      std::chrono::steady_clock::time_point time_ {};
   };
   std::mutex                  mutex_ {};
   std::map<std::string, Page> pages_ {};
};

static DownloadCache& GetCache()
{
   static DownloadCache cache {};
   return cache;
}

static constexpr auto kForever_ = std::chrono::days {30};
static constexpr auto kLists_   = 6h;

static std::optional<StormAdvisory>
DownloadAdvisory(const std::string& url, const std::atomic<bool>& running)
{
   const auto zip = GetCache().Get(url, kForever_, running);
   return zip.has_value() ? ParseStormAdvisory(*zip) : std::nullopt;
}

static bool DownloadWinds(const std::string&       url,
                          StormAdvisory&           advisory,
                          const std::atomic<bool>& running)
{
   const auto zip = GetCache().Get(url, kForever_, running);
   if (zip.has_value())
   {
      ParseWindFields(*zip, advisory);
   }
   return zip.has_value();
}

std::optional<Outlook> DownloadTropics(const Product&           product,
                                       const std::atomic<bool>& running)
{
   if (product.hazard_ == Hazard::StormGenesis)
   {
      const auto zip =
         Download(kNhcUrl_ + "/xgtwo/gtwo_shapefiles.zip", {}, running);
      auto outlook =
         zip.has_value() ? ParseGenesisOutlook(*zip) : std::nullopt;
      // The last one of the season stays there all winter
      static constexpr auto kSeasonOver_ = 48h;
      if (outlook.has_value() &&
          util::time::now() - outlook->issued_ > kSeasonOver_)
      {
         outlook = Outlook {
            .note_ = "There is none now. They come out in the season, from "
                     "May 15 to November 30."};
      }
      return outlook;
   }

   const auto text = Download(kNhcUrl_ + "/CurrentStorms.json", {}, running);
   if (!text.has_value())
   {
      return std::nullopt;
   }
   const auto active = ParseActiveStorms(*text);
   if (!active.has_value())
   {
      return std::nullopt;
   }

   std::vector<StormAdvisory> storms {};
   for (const ActiveStorm& storm : *active)
   {
      auto advisory = DownloadAdvisory(storm.coneUrl_, running);
      if (!advisory.has_value())
      {
         return std::nullopt;
      }
      if (product.hazard_ == Hazard::StormWind && !storm.windUrl_.empty() &&
          !DownloadWinds(storm.windUrl_, *advisory, running))
      {
         return std::nullopt;
      }
      storms.push_back(std::move(*advisory));
   }
   return MakeStormOutlook(storms, product.hazard_);
}

/** Names of files on a page, in order. */
static std::vector<std::string> FindNames(const std::string& page,
                                          const std::string& pattern)
{
   std::set<std::string> names {};
   std::string_view      rest {page};
   std::string           name {};
   const RE2             re {"(" + pattern + ")"};
   while (RE2::FindAndConsume(&rest, re, &name))
   {
      names.insert(name);
   }
   return {names.cbegin(), names.cend()};
}

/** False when a download failed. */
static bool FindPastAdvisory(const ListedStorm&          listed,
                             TimePoint                   time,
                             bool                        winds,
                             std::vector<StormAdvisory>& storms,
                             const std::atomic<bool>&    running)
{
   const auto getUrl = [&](std::string_view kind, std::ptrdiff_t number)
   {
      return fmt::format(
         "{}{}_{}_{:03}.zip", kForecastUrl_, listed.id_, kind, number);
   };

   // The files have no times in their names, only numbers from 1 on. Guess, and
   // look closer. The page that lists them takes ten seconds for each storm.
   static constexpr std::ptrdiff_t kMost_ = 200;

   std::ptrdiff_t before = 0;
   std::ptrdiff_t after  = kMost_;
   std::ptrdiff_t guess  = 1 + (time - listed.begin_) / kAdvisoryInterval_;
   std::optional<StormAdvisory> found {};
   while (after - before > 1)
   {
      guess = std::clamp(guess, before + 1, after - 1);

      bool       missing = false;
      const auto zip =
         GetCache().Get(getUrl("5day", guess), kForever_, running, &missing);
      if (missing)
      {
         after = guess;
         guess = (before + after) / 2;
         continue;
      }
      auto advisory =
         zip.has_value() ? ParseStormAdvisory(*zip) : std::nullopt;
      if (!advisory.has_value())
      {
         return false;
      }
      const auto difference = time - advisory->issued_;
      if (difference >= 0s)
      {
         before = guess;
         found  = std::move(advisory);
      }
      else
      {
         after = guess;
      }
      guess += static_cast<std::ptrdiff_t>(
         std::floor(std::chrono::duration<double>(difference) /
                    std::chrono::duration<double>(kAdvisoryInterval_)));
   }
   if (!found.has_value() || time - found->issued_ > kLongestAdvisory_)
   {
      return true; // Not yet, or not anymore
   }

   if (winds)
   {
      bool       missing = false;
      const auto zip =
         GetCache().Get(getUrl("fcst", before), kForever_, running, &missing);
      if (zip.has_value())
      {
         ParseWindFields(*zip, *found);
      }
      else if (!missing)
      {
         return false;
      }
   }
   storms.push_back(std::move(*found));
   return true;
}

static std::optional<Outlook>
DownloadPastGenesis(TimePoint time, const std::atomic<bool>& running)
{
   const std::string folder = kNhcUrl_ + "/gis/gtwo/archive/";
   const auto        page   = GetCache().Get(folder, kLists_, running);
   if (!page.has_value())
   {
      return std::nullopt;
   }
   const auto getName = [](TimePoint value)
   {
      return fmt::format("{:%Y%m%d%H%M}_gtwo.zip",
                         std::chrono::floor<std::chrono::minutes>(value));
   };

   const auto names = FindNames(*page, R"(\d{12}_gtwo\.zip)");
   const auto next  = std::ranges::upper_bound(names, getName(time));
   if (next == names.cbegin() || *std::prev(next) < getName(time - kLongestGenesis_))
   {
      Outlook outlook {};
      outlook.note_ = "The archive has none for this time. It starts in May "
                      "2023, and is for the season from May 15 to November 30.";
      return outlook;
   }
   const auto zip =
      GetCache().Get(folder + *std::prev(next), kForever_, running);
   return zip.has_value() ? ParseGenesisOutlook(*zip) : std::nullopt;
}

std::optional<Outlook> DownloadPastTropics(const Product&           product,
                                           TimePoint                time,
                                           const std::atomic<bool>& running)
{
   if (product.hazard_ == Hazard::StormGenesis)
   {
      return DownloadPastGenesis(time, running);
   }

   if (time < std::chrono::sys_days {std::chrono::year {2008} / 1 / 1})
   {
      Outlook outlook {};
      outlook.note_ = "The archive starts in 2008.";
      return outlook;
   }

   const auto list = GetCache().Get(kListUrl_, kLists_, running);
   if (!list.has_value())
   {
      return std::nullopt;
   }
   std::vector<StormAdvisory> storms {};
   for (const ListedStorm& listed : FindListedStorms(*list, time))
   {
      if (!FindPastAdvisory(listed,
                            time,
                            product.hazard_ == Hazard::StormWind,
                            storms,
                            running))
      {
         return std::nullopt;
      }
   }
   return MakeStormOutlook(storms, product.hazard_);
}

} // namespace scwx::outlook
