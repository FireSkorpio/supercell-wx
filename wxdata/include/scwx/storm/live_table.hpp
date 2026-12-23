#pragma once

#include <atomic>
#include <memory>
#include <string>

namespace scwx::wsr88d::rpg
{
class Level3Message;
} // namespace scwx::wsr88d::rpg

namespace scwx::storm
{

/**
 * Tables that the public archive does not have, only the web server of the
 * Weather Service.
 */
enum class LiveTable
{
   Hail,            // NHI
   TornadoSignature // NTV
};

/**
 * The newest table of a radar. Blocks. Null when the radar has none, or it did
 * not work.
 */
std::shared_ptr<wsr88d::rpg::Level3Message>
DownloadLiveTable(const std::string&       radarId,
                  LiveTable                table,
                  const std::atomic<bool>& running);

} // namespace scwx::storm
