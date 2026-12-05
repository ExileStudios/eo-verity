// A-WARPLEVELS: [game] ignore_warp_levels, on the map files' bytes as MapContainer reads them (verity_port.h).
#include "verity_port.h"

#include "maps/WarpLevels.h"

#include <vcl.h>

#include <atomic>
#include <string>
#include <string_view>

namespace verity::port {

namespace {
// Set once at start-up, before the form loads the maps.
std::atomic<bool> gIgnoreWarpLevels{false};
} // namespace

bool IgnoreWarpLevels()
{
    return gIgnoreWarpLevels.load();
}

void SetIgnoreWarpLevels(bool ignore)
{
    gIgnoreWarpLevels.store(ignore);
}

void MapFileRead(AnsiString& bytes)
{
    if (!gIgnoreWarpLevels.load()) {
        return;
    }
    std::string file = bytes.str();
    if (maps::ClearWarpLevels(file)) {
        bytes = AnsiString(std::string_view(file));
    }
}

} // namespace verity::port
