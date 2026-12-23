#include <scwx/outlook/outlook.hpp>
#include <scwx/outlook/climate_outlook.hpp>
#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/outlook/rain_outlook.hpp>
#include <scwx/outlook/tropics.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <array>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::outlook
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::outlook::outlook";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kSpcUrl_ {"https://www.spc.noaa.gov/products/outlook"};
static const std::string kIemUrl_ {
   "https://mesonet.agron.iastate.edu/api/1/nws/spc_outlook.geojson"};
static const std::string kIemTextUrl_ {
   "https://mesonet.agron.iastate.edu/cgi-bin/afos/retrieve.py"};

struct AreaStyle
{
   std::string_view label_; // As in the files
   std::string_view shown_; // As in the legend
   std::string_view name_;
   std::string_view fill_;
   std::string_view line_;
   int              hatch_ {0};
};

// The colors that the Storm Prediction Center uses. The files of 2020 to 2026
// have the same ones, and the archive has none.
static constexpr std::array kCategories_ {
   AreaStyle {
      "TSTM", "TSTM", "Thunderstorms, not severe", "#C1E9C1", "#55BB55"},
   AreaStyle {"MRGL", "MRGL", "Marginal risk (1 of 5)", "#66A366", "#005500"},
   AreaStyle {"SLGT", "SLGT", "Slight risk (2 of 5)", "#FFE066", "#DDAA00"},
   AreaStyle {"ENH", "ENH", "Enhanced risk (3 of 5)", "#FFA366", "#FF6600"},
   AreaStyle {"MDT", "MDT", "Moderate risk (4 of 5)", "#E06666", "#CC0000"},
   AreaStyle {"HIGH", "HIGH", "High risk (5 of 5)", "#EE99EE", "#CC00CC"}};

static constexpr std::array kTornado_ {
   AreaStyle {"0.02", "2%", "", "#79BA7A", "#1A731D"},
   AreaStyle {"0.05", "5%", "", "#BD998A", "#7F3F27"},
   AreaStyle {"0.10", "10%", "", "#FFE481", "#FD8A2B"},
   AreaStyle {"0.15", "15%", "", "#FF8080", "#FF0000"},
   AreaStyle {"0.30", "30%", "", "#EE99EE", "#CC00CC"},
   AreaStyle {"0.45", "45%", "", "#D633FF", "#A300CC"},
   AreaStyle {"0.60", "60%", "", "#5C85D6", "#1A3C8C"}};

static constexpr std::array kOther_ {
   AreaStyle {"0.05", "5%", "", "#C5A392", "#8B4726"},
   AreaStyle {"0.15", "15%", "", "#FFEB7F", "#FF9600"},
   AreaStyle {"0.30", "30%", "", "#FF7F7F", "#FF0000"},
   AreaStyle {"0.45", "45%", "", "#EE99EE", "#CC00CC"},
   AreaStyle {"0.60", "60%", "", "#D633FF", "#A300CC"}};

// Hatched on top of the others. SIGN was until March 2026.
static constexpr std::array kHatched_ {
   AreaStyle {"SIGN", "Sig", "10% or more, significant", "", "#000000", 1},
   AreaStyle {"CIG1", "CIG1", "Intensity group 1", "", "#000000", 1},
   AreaStyle {"CIG2", "CIG2", "Intensity group 2", "", "#000000", 2},
   AreaStyle {"CIG3", "CIG3", "Intensity group 3", "", "#000000", 3}};

static std::string GetHazardName(Hazard hazard)
{
   switch (hazard)
   {
   case Hazard::Tornado: return "tornado";
   case Hazard::Wind: return "damaging wind";
   case Hazard::Hail: return "large hail";
   case Hazard::AnySevere: return "severe storm";
   default: return {};
   }
}

static Area MakeArea(const std::string& label, Hazard hazard)
{
   static constexpr int kAboveAll_ = 1000;

   const auto make = [&](const auto& styles, int base) -> std::optional<Area>
   {
      const auto it = std::ranges::find(styles, label, &AreaStyle::label_);
      if (it == styles.end())
      {
         return std::nullopt;
      }
      Area area {.label_ = std::string {it->shown_},
                 .name_  = std::string {it->name_},
                 .fill_  = std::string {it->fill_},
                 .line_  = std::string {it->line_},
                 .hatch_ = it->hatch_,
                 .order_ = base + static_cast<int>(it - styles.begin())};
      if (area.name_.empty())
      {
         area.name_ = fmt::format(
            "{} chance of {}{}",
            area.label_,
            hazard == Hazard::Tornado || hazard == Hazard::AnySevere ? "a " :
                                                                       "",
            GetHazardName(hazard));
      }
      else if (area.hatch_ > 0)
      {
         area.name_ += fmt::format(" ({})", GetHazardName(hazard));
      }
      return area;
   };

   auto area = make(kHatched_, kAboveAll_);
   if (!area.has_value())
   {
      area = hazard == Hazard::Category ? make(kCategories_, 0) :
             hazard == Hazard::Tornado  ? make(kTornado_, 0) :
                                          make(kOther_, 0);
   }
   if (!area.has_value())
   {
      // Better to show it plainly than to leave out a new kind of risk
      logger_->warn("Unknown area: {}", label);
      area = Area {.label_ = label,
                   .name_  = label,
                   .fill_  = "#AAAAAA",
                   .line_  = "#555555",
                   .order_ = kAboveAll_ - 1};
   }
   return *area;
}

static TimePoint GetTime(const boost::json::object& properties,
                         std::string_view           key)
{
   // With "Z" or "+00:00" at the end
   static constexpr std::size_t kLength_ = 19;
   const std::string            text     = GetText(properties, key);
   if (text.size() < kLength_)
   {
      return {};
   }
   const auto time = util::TryParseDateTime<std::chrono::seconds>(
      "%Y-%m-%dT%H:%M:%S", text.substr(0, kLength_));
   return time.has_value() ? TimePoint {*time} : TimePoint {};
}

void AddArea(Outlook& outlook, Area area)
{
   const auto it =
      std::ranges::find(outlook.areas_, area.label_, &Area::label_);
   if (it != outlook.areas_.end())
   {
      std::ranges::move(area.shapes_, std::back_inserter(it->shapes_));
      return;
   }
   outlook.areas_.push_back(std::move(area));
}

static void AddArea(Outlook&           outlook,
                    const std::string& label,
                    Hazard             hazard,
                    std::vector<Shape> shapes)
{
   Area area    = MakeArea(label, hazard);
   area.shapes_ = std::move(shapes);
   AddArea(outlook, std::move(area));
}

std::optional<Outlook> ParseSpcOutlook(std::string_view text, Hazard hazard)
{
   auto features = ParseFeatures(text);
   if (!features.has_value())
   {
      return std::nullopt;
   }

   Outlook outlook {};
   for (Feature& feature : *features)
   {
      const auto& properties = feature.properties_;
      outlook.issued_        = GetTime(properties, "ISSUE_ISO");
      outlook.begin_         = GetTime(properties, "VALID_ISO");
      outlook.end_           = GetTime(properties, "EXPIRE_ISO");

      const std::string label = GetText(properties, "LABEL");
      if (feature.shapes_.empty())
      {
         // Such as "Less Than 2% All Areas"
         outlook.note_ = label;
         continue;
      }
      AddArea(outlook, label, hazard, std::move(feature.shapes_));
   }

   if (outlook.end_ == TimePoint {})
   {
      logger_->warn("An outlook without a time");
      return std::nullopt;
   }
   if (!outlook.empty())
   {
      outlook.note_.clear();
   }
   std::ranges::stable_sort(outlook.areas_, {}, &Area::order_);
   return outlook;
}

std::optional<Outlook> ParseIemOutlook(std::string_view text, Hazard hazard)
{
   auto features = ParseFeatures(text);
   if (!features.has_value())
   {
      return std::nullopt;
   }

   const std::string_view category =
      hazard == Hazard::Category ? "CATEGORICAL" :
      hazard == Hazard::Tornado  ? "TORNADO" :
      hazard == Hazard::Wind     ? "WIND" :
      hazard == Hazard::Hail     ? "HAIL" :
                                   "ANY SEVERE";

   Outlook outlook {};
   for (Feature& feature : *features)
   {
      const auto& properties = feature.properties_;
      outlook.issued_        = GetTime(properties, "product_issue");
      outlook.begin_         = GetTime(properties, "issue");
      outlook.end_           = GetTime(properties, "expire");
      if (GetText(properties, "category") == category &&
          !feature.shapes_.empty())
      {
         AddArea(outlook,
                 GetText(properties, "threshold"),
                 hazard,
                 std::move(feature.shapes_));
      }
   }
   std::ranges::stable_sort(outlook.areas_, {}, &Area::order_);
   return outlook;
}

static std::vector<Product> MakeProducts()
{
   std::vector<Product> products {};

   struct Kind
   {
      const char* id_;
      Hazard      hazard_;
      const char* name_;
   };
   static constexpr std::array kFirstDays_ {
      Kind {"cat", Hazard::Category, "Categorical"},
      Kind {"torn", Hazard::Tornado, "Tornado"},
      Kind {"wind", Hazard::Wind, "Wind"},
      Kind {"hail", Hazard::Hail, "Hail"}};
   static constexpr std::array kThirdDay_ {
      Kind {"cat", Hazard::Category, "Categorical"},
      Kind {"prob", Hazard::AnySevere, "Any severe"}};

   const auto add = [&](int day, const Kind& kind, std::string textId)
   {
      products.push_back({.id_     = fmt::format("spc{}{}", day, kind.id_),
                          .center_ = Center::Spc,
                          .hazard_ = kind.hazard_,
                          .day_    = day,
                          .period_ = fmt::format("Day {}", day),
                          .name_   = kind.name_,
                          .textId_ = std::move(textId)});
   };

   for (int day = 1; day <= 2; ++day)
   {
      for (const Kind& kind : kFirstDays_)
      {
         add(day, kind, fmt::format("SWODY{}", day));
      }
   }
   for (const Kind& kind : kThirdDay_)
   {
      add(3, kind, "SWODY3");
   }
   static constexpr int kLastDay_ = 8;
   for (int day = 4; day <= kLastDay_; ++day)
   {
      add(day, kThirdDay_[1], "SWOD48");
   }

   static constexpr int kLastRainDay_ = 5;
   for (int day = 1; day <= kLastRainDay_; ++day)
   {
      products.push_back({.id_     = fmt::format("wpc{}rain", day),
                          .center_ = Center::Wpc,
                          .hazard_ = Hazard::ExcessiveRain,
                          .day_    = day,
                          .period_ = fmt::format("Day {}", day),
                          .name_   = "Excessive rain",
                          .textId_ = "QPFERD"});
   }

   const auto addTropics =
      [&](const std::string& id, Hazard hazard, const std::string& name)
   {
      products.push_back({.id_     = id,
                          .center_ = Center::Nhc,
                          .hazard_ = hazard,
                          .period_ = "Tropics",
                          .name_   = name,
                          .textId_ = "TWOAT,TWOEP"});
   };
   addTropics("nhctrack", Hazard::StormTrack, "Storm tracks");
   addTropics("nhcwind", Hazard::StormWind, "Wind fields");
   addTropics("nhcgenesis", Hazard::StormGenesis, "Next 7 days");

   const auto addClimate = [&](const std::string& id,
                               const std::string& period,
                               const std::string& textId,
                               const std::string& temperatureLayer,
                               const std::string& precipitationLayer,
                               int                season = 0)
   {
      Product product {.id_     = "cpc" + id + "temp",
                       .center_ = Center::Cpc,
                       .hazard_ = Hazard::Temperature,
                       .period_ = period,
                       .name_   = "Temperature",
                       .textId_ = textId,
                       .layer_  = temperatureLayer,
                       .season_ = season};
      products.push_back(product);
      product.id_     = "cpc" + id + "prcp";
      product.hazard_ = Hazard::Precipitation;
      product.name_   = "Precipitation";
      product.layer_  = precipitationLayer;
      products.push_back(product);
   };
   addClimate("6",
              "6-10 days",
              "PMDMRD",
              "cpc_6_10_day_outlk/MapServer/0",
              "cpc_6_10_day_outlk/MapServer/1");
   addClimate("8",
              "8-14 days",
              "PMDMRD",
              "cpc_8_14_day_outlk/MapServer/0",
              "cpc_8_14_day_outlk/MapServer/1");
   addClimate("month",
              "Next month",
              "PMD30D",
              "cpc_mthly_temp_outlk/MapServer/0",
              "cpc_mthly_precip_outlk/MapServer/0");
   static constexpr int kSeasons_ = 13;
   for (int season = 1; season <= kSeasons_; ++season)
   {
      addClimate(fmt::format("season{}", season),
                 "3 months",
                 "PMD90D",
                 fmt::format("cpc_sea_temp_outlk/MapServer/{}", season - 1),
                 fmt::format("cpc_sea_precip_outlk/MapServer/{}", season - 1),
                 season);
   }
   return products;
}

const std::vector<Product>& GetProducts()
{
   static const std::vector<Product> products = MakeProducts();
   return products;
}

const Product& GetProduct(std::string_view id)
{
   const auto& products = GetProducts();
   const auto  it       = std::ranges::find(products, id, &Product::id_);
   return it != products.cend() ? *it : products.front();
}

bool HasArchive(const Product& product)
{
   return product.center_ != Center::Cpc;
}

static std::string GetSpcUrl(const Product& product)
{
   const std::string_view kind = product.hazard_ == Hazard::Category ? "cat" :
                                 product.hazard_ == Hazard::Tornado  ? "torn" :
                                 product.hazard_ == Hazard::Wind     ? "wind" :
                                 product.hazard_ == Hazard::Hail     ? "hail" :
                                                                       "prob";
   // Each area includes the higher ones inside of it, like in the archive.
   // Since December 2026 days 4 to 8 have the same names as the others.
   return fmt::format(
      "{}/day{}otlk_{}.lyr.geojson", kSpcUrl_, product.day_, kind);
}

std::optional<Outlook> DownloadOutlook(const Product&           product,
                                       const std::atomic<bool>& running)
{
   if (product.center_ == Center::Wpc)
   {
      return DownloadWpcOutlook(product, running);
   }
   if (product.center_ == Center::Nhc)
   {
      return DownloadTropics(product, running);
   }
   if (product.center_ == Center::Cpc)
   {
      return DownloadCpcOutlook(product, running);
   }

   const auto text = Download(GetSpcUrl(product), {}, running);
   return text.has_value() ? ParseSpcOutlook(*text, product.hazard_) :
                             std::nullopt;
}

std::vector<ArchiveIssuance> GetArchiveIssuances(int day, TimePoint time)
{
   // The hours the archive files them under, and when they come out at the
   // earliest, counted from midnight UTC of the first day
   struct Cycle
   {
      int                  cycle_;
      std::chrono::minutes earliest_;
   };
   static const std::vector<Cycle> kDay1_ {
      {1, 24h + 30min}, {20, 19h}, {16, 15h + 30min}, {13, 12h + 15min}, {6, 5h}};
   static const std::vector<Cycle> kDay2_ {{17, 16h + 30min}, {7, 5h}};
   static const std::vector<Cycle> kDay3_ {{20, 18h}, {8, 6h}};
   static const std::vector<Cycle> kLater_ {{21, 21h}, {10, 7h}};

   const auto& cycles = day == 1 ? kDay1_ :
                        day == 2 ? kDay2_ :
                        day == 3 ? kDay3_ :
                                   kLater_;

   std::vector<ArchiveIssuance> issuances {};
   const auto today = std::chrono::floor<std::chrono::days>(time);
   for (int ago = 0; ago <= 1; ++ago)
   {
      const auto issueDay = today - std::chrono::days {ago};
      for (const Cycle& cycle : cycles)
      {
         if (issueDay + cycle.earliest_ <= time)
         {
            issuances.push_back(
               {.date_ = fmt::format("{:%Y-%m-%d}",
                                     issueDay + std::chrono::days {day - 1}),
                .cycle_ = cycle.cycle_});
         }
      }
   }
   return issuances;
}

std::optional<Outlook> DownloadPastOutlook(const Product&           product,
                                           TimePoint                time,
                                           const std::atomic<bool>& running)
{
   if (product.center_ == Center::Wpc)
   {
      return DownloadPastWpcOutlook(product, time, running);
   }
   if (product.center_ == Center::Nhc)
   {
      return DownloadPastTropics(product, time, running);
   }
   if (!HasArchive(product))
   {
      return std::nullopt;
   }

   for (const auto& issuance : GetArchiveIssuances(product.day_, time))
   {
      const auto text =
         Download(kIemUrl_,
                  {{"day", std::to_string(product.day_)},
                   {"valid", issuance.date_},
                   {"cycle", std::to_string(issuance.cycle_)}},
                  running);
      if (!text.has_value())
      {
         return std::nullopt;
      }
      auto outlook = ParseIemOutlook(*text, product.hazard_);
      if (!outlook.has_value())
      {
         return std::nullopt;
      }
      // Without a time the archive does not have it, and it may have come out
      // later than usual
      if (outlook->issued_ != TimePoint {} && outlook->issued_ <= time)
      {
         return outlook;
      }
   }
   return Outlook {};
}

static std::optional<std::string>
DownloadOneText(const std::string&       textId,
                TimePoint                time,
                const std::atomic<bool>& running)
{
   // The longest between two of the same kind is a month
   static constexpr auto kLongest_ = std::chrono::days {35};

   const auto getTime = [](TimePoint value)
   {
      return fmt::format("{:%Y-%m-%dT%H:%MZ}",
                         std::chrono::floor<std::chrono::minutes>(value));
   };
   auto text = Download(kIemTextUrl_,
                        {{"pil", textId},
                         {"limit", "1"},
                         {"sdate", getTime(time - kLongest_)},
                         {"edate", getTime(time + 1min)}},
                        running);
   if (text.has_value())
   {
      // The old control characters around it
      std::erase_if(*text,
                    [](char c)
                    {
                       return static_cast<unsigned char>(c) < 0x20 && c != '\n';
                    });
      boost::algorithm::trim(*text);
   }
   return text;
}

std::optional<std::string> DownloadText(const std::string&       textId,
                                        TimePoint                time,
                                        const std::atomic<bool>& running)
{
   std::vector<std::string> ids {};
   boost::algorithm::split(ids, textId, boost::algorithm::is_any_of(","));
   if (ids.size() == 1)
   {
      return DownloadOneText(textId, time, running);
   }

   std::string all {};
   for (const std::string& id : ids)
   {
      const auto text = DownloadOneText(id, time, running);
      if (!text.has_value())
      {
         return std::nullopt;
      }
      if (!text->starts_with("ERROR")) // "Could not Find"
      {
         all += (all.empty() ? "" : "\n\n\n") + *text;
      }
   }
   return all.empty() ? "There is no text for this one." : all;
}

AreasAt FindAreas(const Outlook& outlook, const common::Coordinate& position)
{
   AreasAt found {};
   for (const Area& area : outlook.areas_) // The highest comes last
   {
      if (std::ranges::any_of(area.shapes_,
                              [&](const Shape& shape)
                              {
                                 return shape.type_ == ShapeType::Polygon &&
                                        IsInside(shape, position);
                              }))
      {
         (area.hatch_ > 0 ? found.hatched_ : found.area_) = &area;
      }
   }
   return found;
}

} // namespace scwx::outlook
