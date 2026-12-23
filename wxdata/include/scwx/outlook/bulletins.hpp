#pragma once

#include <scwx/outlook/outlook.hpp>

namespace scwx::outlook
{

enum class BulletinType
{
   TornadoWatch,
   SevereWatch,
   Discussion // Mesoscale discussion
};

/** A watch or a mesoscale discussion of the Storm Prediction Center. */
struct Bulletin
{
   BulletinType       type_ {BulletinType::Discussion};
   int                number_ {};
   TimePoint          begin_ {};
   TimePoint          end_ {};
   std::string        concerning_ {}; // "Severe potential, watch possible"
   std::optional<int> watchChance_ {}; // In percent, for a discussion
   std::string        textId_ {};     // To get the text with
   std::vector<Shape> shapes_ {};

};

/** These read the answers of the Iowa Environmental Mesonet. */
std::optional<std::vector<Bulletin>> ParseWatches(std::string_view text);
std::optional<std::vector<Bulletin>> ParseDiscussions(std::string_view text);

/** What was in effect at a time, now or in the past. Blocks. */
std::optional<std::vector<Bulletin>>
DownloadBulletins(TimePoint time, const std::atomic<bool>& running);

/** "Tornado Watch 738" or "Discussion 2580" */
std::string GetBulletinName(const Bulletin& bulletin);

std::optional<std::string>
DownloadBulletinText(const Bulletin& bulletin, const std::atomic<bool>& running);

} // namespace scwx::outlook
