#include <scwx/outlook/bulletins.hpp>
#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <cctype>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/replace.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/json.hpp>
#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::outlook
{

using namespace std::chrono_literals;

static const std::string kApi_ {"https://mesonet.agron.iastate.edu/api/1"};

static TimePoint GetTime(const boost::json::object& properties,
                         std::string_view           key)
{
   const auto time = util::TryParseDateTime<std::chrono::seconds>(
      "%Y-%m-%dT%H:%M:%SZ", GetText(properties, key));
   return time.has_value() ? TimePoint {*time} : TimePoint {};
}

static std::optional<int> GetInteger(const boost::json::object& properties,
                                     std::string_view           key)
{
   const auto* value = properties.if_contains(key);
   return value != nullptr && value->is_number() ?
             std::optional {static_cast<int>(value->to_number<double>())} :
             std::nullopt;
}

/** "SEVERE POTENTIAL...WATCH LIKELY" to "Severe potential, watch likely" */
static std::string MakeReadable(std::string text)
{
   boost::algorithm::replace_all(text, "...", ", ");
   boost::algorithm::to_lower(text);
   boost::algorithm::trim_if(text,
                             [](char c)
                             { return c == ' ' || c == ',' || c == '.'; });
   if (!text.empty())
   {
      text.front() = static_cast<char>(
         std::toupper(static_cast<unsigned char>(text.front())));
   }
   return text;
}

template<typename Read>
static std::optional<std::vector<Bulletin>> Parse(std::string_view text,
                                                  Read             read)
{
   auto features = ParseFeatures(text);
   if (!features.has_value())
   {
      return std::nullopt;
   }

   std::vector<Bulletin> bulletins {};
   for (Feature& feature : *features)
   {
      const auto number = GetInteger(feature.properties_, "num");
      if (!number.has_value() || feature.shapes_.empty())
      {
         continue;
      }
      Bulletin bulletin {};
      bulletin.number_ = *number;
      read(feature.properties_, bulletin);
      bulletin.shapes_ = std::move(feature.shapes_);
      bulletins.push_back(std::move(bulletin));
   }
   std::ranges::stable_sort(bulletins, {}, &Bulletin::number_);
   return bulletins;
}

std::optional<std::vector<Bulletin>> ParseWatches(std::string_view text)
{
   return Parse(text,
                [](const boost::json::object& properties, Bulletin& watch)
                {
                   watch.type_  = GetText(properties, "type") == "TOR" ?
                                     BulletinType::TornadoWatch :
                                     BulletinType::SevereWatch;
                   watch.begin_ = GetTime(properties, "utc_issued");
                   watch.end_   = GetTime(properties, "utc_expired");
                   watch.textId_ = GetText(properties, "sel");
                });
}

std::optional<std::vector<Bulletin>> ParseDiscussions(std::string_view text)
{
   return Parse(text,
                [](const boost::json::object& properties, Bulletin& discussion)
                {
                   discussion.type_   = BulletinType::Discussion;
                   discussion.begin_  = GetTime(properties, "issue");
                   discussion.end_    = GetTime(properties, "expire");
                   discussion.textId_ = GetText(properties, "product_id");
                   discussion.concerning_ =
                      MakeReadable(GetText(properties, "concerning"));
                   discussion.watchChance_ =
                      GetInteger(properties, "watch_confidence");
                });
}

std::optional<std::vector<Bulletin>>
DownloadBulletins(TimePoint time, const std::atomic<bool>& running)
{
   const std::string valid = fmt::format(
      "{:%Y-%m-%dT%H:%M:00Z}", std::chrono::floor<std::chrono::minutes>(time));

   const auto watchText = Download(
      kApi_ + "/spc_watch_outline.geojson", {{"valid", valid}}, running);
   const auto discussionText =
      Download(kApi_ + "/nws/spc_mcd.geojson", {{"valid", valid}}, running);
   if (!watchText.has_value() || !discussionText.has_value())
   {
      return std::nullopt;
   }

   auto watches     = ParseWatches(*watchText);
   auto discussions = ParseDiscussions(*discussionText);
   if (!watches.has_value() || !discussions.has_value())
   {
      return std::nullopt;
   }
   std::ranges::move(*discussions, std::back_inserter(*watches));
   return watches;
}

std::string GetBulletinName(const Bulletin& bulletin)
{
   switch (bulletin.type_)
   {
   case BulletinType::TornadoWatch:
      return fmt::format("Tornado Watch {}", bulletin.number_);
   case BulletinType::SevereWatch:
      return fmt::format("Severe Thunderstorm Watch {}", bulletin.number_);
   default: return fmt::format("Mesoscale Discussion {}", bulletin.number_);
   }
}

std::optional<std::string>
DownloadBulletinText(const Bulletin& bulletin, const std::atomic<bool>& running)
{
   if (bulletin.type_ == BulletinType::Discussion)
   {
      auto text =
         Download(kApi_ + "/nwstext/" + bulletin.textId_, {}, running);
      if (text.has_value())
      {
         std::erase_if(*text,
                       [](char c) {
                          return static_cast<unsigned char>(c) < 0x20 &&
                                 c != '\n';
                       });
         boost::algorithm::trim(*text);
      }
      return text;
   }
   // The name is used again after ten watches, and the text can come out a
   // while after the start
   return DownloadText(bulletin.textId_, bulletin.begin_ + 30min, running);
}

} // namespace scwx::outlook
