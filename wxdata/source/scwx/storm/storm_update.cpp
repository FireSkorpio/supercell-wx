#include <scwx/storm/storm_update.hpp>
#include <scwx/spotter/spotter_tracker.hpp>

#include <regex>

#include <fmt/format.h>

namespace scwx::storm
{

static constexpr double kMphPerKnot_ = 1.150779448;

WarningTags ParseWarningTags(const std::vector<std::string>& lines)
{
   // HAIL...1.75IN     MAX HAIL SIZE...1.75 IN     HAIL...<.75IN
   static const std::regex kHail_ {
      R"(^(?:MAX )?HAIL(?: SIZE)?\.\.\.\s*([<>]?)\s*(\d*\.?\d+)\s*IN\b.*)"};
   // WIND...70MPH      MAX WIND GUST...70 MPH      WIND...>34KTS
   static const std::regex kWind_ {
      R"(^(?:MAX )?WIND(?: GUST)?\.\.\.\s*([<>]?)\s*(\d+)\s*(MPH|KTS|KT)\b.*)"};

   WarningTags tags {};
   for (const std::string& line : lines)
   {
      std::smatch match;
      if (std::regex_match(line, match, kHail_))
      {
         // "Smaller than" and zero both mean it is not expected to matter
         const double inches = std::stod(match[2]);
         if (match[1] != "<" && inches > 0.0)
         {
            tags.hailInches_ = inches;
         }
      }
      else if (std::regex_match(line, match, kWind_))
      {
         const double speed = std::stod(match[2]);
         if (match[1] != "<" && speed > 0.0)
         {
            tags.windMph_ = static_cast<int>(
               match[3] == "MPH" ? speed : speed * kMphPerKnot_ + 0.5);
         }
      }
   }
   return tags;
}

std::string
GetClockText(TimePoint time, const util::time_zone* timeZone, bool withZone)
{
   // "2026-12-19 09:46:31 PM CST" or "2026-12-19 21:46:31 CST"
   static const std::regex kTime_ {
      R"(^\S+ 0?(\d+:\d\d):\d\d( [AP]M)? ?(.*)$)"};

   const std::string text = util::TimeString(
      time, util::time::default_clock_format(), timeZone, false);

   std::smatch match;
   if (!std::regex_match(text, match, kTime_))
   {
      return text;
   }

   std::string clock = match[1].str() + match[2].str();
   if (withZone && match[3].length() > 0)
   {
      clock += " " + match[3].str();
   }
   return clock;
}

std::string GetMotionText(const Motion& motion)
{
   static constexpr double kStoppedMph_ = 3.0;
   if (motion.speedMph_ < kStoppedMph_)
   {
      return "nearly stationary";
   }
   return fmt::format("{} at {:.0f} mph",
                      spotter::GetCompassPoint(motion.headingDegrees_),
                      motion.speedMph_);
}

std::string GetInchesText(double inches)
{
   return fmt::format("{:.2f} in", inches);
}

std::string GetStormUpdateText(const StormUpdate& update)
{
   std::string text =
      fmt::format("STORM UPDATE {}, {}\n",
                  GetClockText(update.time_, update.timeZone_, true),
                  update.title_);

   text += fmt::format("{}: {}{:.3f}, {:.3f}\n",
                       update.atRotation_ ? "Rotation at" : "Location",
                       update.place_.empty() ? "" : update.place_ + " / ",
                       update.position_.latitude_,
                       update.position_.longitude_);

   text += "Moving: " +
           (update.motion_.has_value() ? GetMotionText(*update.motion_) :
                                         std::string {"not known yet"}) +
           "\n";

   if (!update.towns_.empty())
   {
      text += "Passes near: ";
      for (std::size_t i = 0; i < update.towns_.size(); ++i)
      {
         const TownArrival& arrival = update.towns_[i];
         text += fmt::format(
            "{}{} {}",
            i == 0 ? "" : ", ",
            arrival.town_.name_,
            GetClockText(
               update.time_ + std::chrono::seconds {static_cast<std::int64_t>(
                                 arrival.minutes_ * 60.0)},
               update.timeZone_,
               false));
      }
      text += "\n";
   }

   if (!update.warningsKnown_)
   {
      text += "Warnings: not loaded\n";
   }
   else if (update.warnings_.empty())
   {
      text += "Warnings: none at this spot\n";
   }
   for (const WarningSummary& warning : update.warnings_)
   {
      text += fmt::format(
         "Warning: {}{} until {}\n",
         warning.name_,
         warning.note_.empty() ? "" : " (" + warning.note_ + ")",
         GetClockText(warning.end_, update.timeZone_, false));
   }

   std::string hail {};
   if (update.hail_.has_value())
   {
      const Hail& radar = *update.hail_;
      hail = radar.inches_ <= 0.0 ?
                "none on radar" :
                fmt::format("radar {}{} ({}% severe)",
                            radar.lessThan_ ? "under " : "up to ",
                            GetInchesText(radar.inches_),
                            radar.severePercent_);
   }
   std::optional<double> warnedHail {};
   std::optional<int>    warnedWind {};
   for (const WarningSummary& warning : update.warnings_)
   {
      if (warning.tags_.hailInches_ > warnedHail)
      {
         warnedHail = warning.tags_.hailInches_;
      }
      if (warning.tags_.windMph_ > warnedWind)
      {
         warnedWind = warning.tags_.windMph_;
      }
   }
   if (warnedHail.has_value())
   {
      hail += fmt::format("{}warned for {}",
                          hail.empty() ? "" : ", ",
                          GetInchesText(*warnedHail));
   }
   if (!hail.empty())
   {
      text += "Hail: " + hail + "\n";
   }
   if (warnedWind.has_value())
   {
      text += fmt::format("Wind: warned for {} mph\n", *warnedWind);
   }

   if (update.rotation_.has_value())
   {
      const Rotation& rotation = *update.rotation_;
      text += fmt::format("Rotation: {} kt low-level, strength rank {}{}\n",
                          rotation.lowLevelKnots_,
                          rotation.rankText_,
                          rotation.tvs_ ? ", TVS" : "");
   }
   else if (update.rotationKnown_)
   {
      text += "Rotation: none found by radar\n";
   }

   if (update.scanTime_.has_value())
   {
      text += fmt::format(
         "Radar scan: {}{}{}\n",
         GetClockText(*update.scanTime_, update.timeZone_, false),
         update.maxDbz_.has_value() ?
            fmt::format(", {} dBZ max", *update.maxDbz_) :
            "",
         update.lost_ ? ", not found since then" : "");
   }

   text.pop_back();
   return text;
}

} // namespace scwx::storm
