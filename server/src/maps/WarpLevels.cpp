// A-WARPLEVELS: a map file with its warp levels cleared (WarpLevels.h).
#include "maps/WarpLevels.h"

#include <cstddef>

namespace verity::maps {

namespace {

constexpr int kBase = 253;
constexpr int kTwoByteRange = kBase * kBase; // 0 to 64008
constexpr unsigned char kEmpty = 254;
constexpr std::size_t kHeaderSize = 46; // LoadMap: map_buf.Delete(1, 46)
constexpr std::size_t kNpcSpawnSize = 8;
constexpr std::size_t kDoorKeySize = 4;
constexpr std::size_t kChestSpawnSize = 12;
constexpr std::size_t kTileSpecSize = 2;
constexpr std::size_t kWarpSize = 8;
constexpr std::size_t kWarpLevelOffset = 5; // x, map (2), to x, to y, level, door (2)

// The original's DecodeNumber (Packets.cpp, and MapContainer's own): base 253, each byte one more than its digit,
// ending at the first 254 or 0.
int Decode(const std::string& bytes, std::size_t at, std::size_t width)
{
    int result = 0;
    int scale = 1;
    for (std::size_t i = 0; i < width; ++i) {
        const auto byte = static_cast<unsigned char>(bytes[at + i]);
        if (byte == kEmpty || byte == 0) {
            break;
        }
        result += (byte - 1) * scale;
        scale *= kBase;
    }
    return result;
}

// The original's EO_EncodeNumber of a value that fits `width` bytes: the digits, then 254 for each byte left.
void Encode(std::string& bytes, std::size_t at, std::size_t width, int value)
{
    bool more = true;
    for (std::size_t i = 0; i < width; ++i) {
        if (more) {
            bytes[at + i] = static_cast<char>(value % kBase + 1);
            value /= kBase;
            more = value > 0;
        } else {
            bytes[at + i] = static_cast<char>(kEmpty);
        }
    }
}

// Reads the file's sections up to its warps as LoadMap does, and calls `warp(offset of the record)` for each warp.
// False when the file is not EMF or ends before its last warp.
template <typename Warp> bool EachWarp(const std::string& emf, Warp warp)
{
    if (emf.size() < kHeaderSize || emf.compare(0, 3, "EMF") != 0) {
        return false;
    }
    std::size_t at = kHeaderSize;
    auto has = [&](std::size_t bytes) { return emf.size() >= at && emf.size() - at >= bytes; };
    // the npc spawns, the door keys and the chest spawns: a count, then records of a fixed size
    for (const std::size_t record : {kNpcSpawnSize, kDoorKeySize, kChestSpawnSize}) {
        if (!has(1)) {
            return false;
        }
        const auto count = static_cast<std::size_t>(Decode(emf, at, 1));
        at += 1;
        if (!has(count * record)) {
            return false;
        }
        at += count * record;
    }
    // the special tiles and then the warps: a count of rows, each its y, a count, and that many records
    for (const std::size_t record : {kTileSpecSize, kWarpSize}) {
        if (!has(1)) {
            return false;
        }
        const int rows = Decode(emf, at, 1);
        at += 1;
        for (int row = 0; row < rows; ++row) {
            if (!has(2)) {
                return false;
            }
            const auto count = static_cast<std::size_t>(Decode(emf, at + 1, 1));
            at += 2;
            if (!has(count * record)) {
                return false;
            }
            if (record == kWarpSize) {
                for (std::size_t i = 0; i < count; ++i) {
                    warp(at + i * kWarpSize);
                }
            }
            at += count * record;
        }
    }
    return true;
}

} // namespace

MapId ChangedMapId(MapId original)
{
    return {(original.high + kTwoByteRange / 2) % kTwoByteRange, original.low};
}

bool ClearWarpLevels(std::string& emf)
{
    bool levelled = false;
    const bool whole = EachWarp(
        emf, [&](std::size_t record) { levelled = levelled || Decode(emf, record + kWarpLevelOffset, 1) > 0; });
    if (!whole || !levelled) {
        return false;
    }
    EachWarp(emf, [&](std::size_t record) {
        if (Decode(emf, record + kWarpLevelOffset, 1) > 0) {
            Encode(emf, record + kWarpLevelOffset, 1, 0);
        }
    });
    const MapId id = ChangedMapId({Decode(emf, 3, 2), Decode(emf, 5, 2)});
    Encode(emf, 3, 2, id.high);
    Encode(emf, 5, 2, id.low);
    return true;
}

} // namespace verity::maps
