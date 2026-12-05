#include "arenas/ArenaFile.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace verity::arenas {

namespace {

constexpr int kNumberBase = 253;
constexpr unsigned char kNumberEmpty = 254;

// DecodeNumber (Constants.h) for the `width` bytes at `at`: base 253, each digit + 1; a 254, or a 0, ends it.
int decode(std::string_view data, std::size_t at, std::size_t width)
{
    int value = 0;
    int scale = 1;
    for (std::size_t i = 0; i < width; ++i) {
        const auto digit = static_cast<unsigned char>(data[at + i]);
        if (digit == kNumberEmpty || digit == 0) {
            break;
        }
        value += (digit - 1) * scale;
        scale *= kNumberBase;
    }
    return value;
}

// EncodeNumber: the unused digits 254.
std::string encode(int value, int width, const char* field)
{
    int largest = 1;
    for (int i = 0; i < width; ++i) {
        largest *= kNumberBase;
    }
    if (value < 0 || value > largest - 1) {
        throw std::out_of_range(std::string("arena file: ") + field + " " + std::to_string(value) +
                                " does not fit in " + std::to_string(width) + " byte(s)");
    }
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || i == 0) {
            out += static_cast<char>(value % kNumberBase + 1);
            value /= kNumberBase;
        } else {
            out += static_cast<char>(kNumberEmpty);
        }
    }
    return out;
}

} // namespace

ArenaFile Parse(std::string_view bytes)
{
    if (bytes.size() < kHeaderSize) {
        throw ArenaFileError("the file has " + std::to_string(bytes.size()) + " bytes, shorter than the " +
                             std::to_string(kHeaderSize) + "-byte header");
    }
    if (bytes.substr(0, kTag.size()) != kTag) {
        throw ArenaFileError("the file does not start with \"" + std::string(kTag) + "\"");
    }
    ArenaFile file;
    file.rid1 = decode(bytes, 3, 2);
    file.rid2 = decode(bytes, 5, 2);
    const int count = decode(bytes, 7, 2);
    file.version = decode(bytes, 9, 1);
    std::size_t at = kHeaderSize;
    for (int n = 1; n <= count; ++n) {
        const std::string record = "arena " + std::to_string(n);
        if (at + kArenaSize > bytes.size()) {
            throw ArenaFileError(record + " of " + std::to_string(count) + " runs past the end of the file");
        }
        Arena arena;
        arena.map = decode(bytes, at, 2);
        arena.active = decode(bytes, at + 2, 1);
        arena.spawnTime = decode(bytes, at + 3, 1);
        arena.minPlayers = decode(bytes, at + 4, 1);
        const int spawns = decode(bytes, at + 5, 1);
        at += kArenaSize;
        for (int s = 1; s <= spawns; ++s) {
            if (at + kSpawnSize > bytes.size()) {
                throw ArenaFileError(record + " (map " + std::to_string(arena.map) + "): spawn " + std::to_string(s) +
                                     " of " + std::to_string(spawns) + " runs past the end of the file");
            }
            arena.spawns.push_back(ArenaSpawn{decode(bytes, at, 1), decode(bytes, at + 1, 1), decode(bytes, at + 2, 1),
                                              decode(bytes, at + 3, 1)});
            at += kSpawnSize;
        }
        file.arenas.push_back(std::move(arena));
    }
    if (at != bytes.size()) {
        throw ArenaFileError("the header counts " + std::to_string(count) + " arenas, and " +
                             std::to_string(bytes.size() - at) + " bytes follow the last of them");
    }
    return file;
}

std::string Encode(const ArenaFile& file)
{
    std::string out(kTag);
    out += encode(file.rid1, 2, "rid1");
    out += encode(file.rid2, 2, "rid2");
    out += encode(static_cast<int>(file.arenas.size()), 2, "arena count");
    out += encode(file.version, 1, "version");
    for (const Arena& arena : file.arenas) {
        out += encode(arena.map, 2, "map");
        out += encode(arena.active, 1, "active");
        out += encode(arena.spawnTime, 1, "spawn_time");
        out += encode(arena.minPlayers, 1, "min_players");
        out += encode(static_cast<int>(arena.spawns.size()), 1, "spawns");
        for (const ArenaSpawn& spawn : arena.spawns) {
            out += encode(spawn.originX, 1, "origin x");
            out += encode(spawn.originY, 1, "origin y");
            out += encode(spawn.destinationX, 1, "destination x");
            out += encode(spawn.destinationY, 1, "destination y");
        }
    }
    return out;
}

std::optional<ArenaFile> Load(const std::filesystem::path& pubFolder)
{
    const std::filesystem::path path = pubFolder / kFileName;
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw ArenaFileError(path.generic_string() + ": cannot be read");
    }
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    try {
        return Parse(bytes);
    } catch (const ArenaFileError& e) {
        throw ArenaFileError(path.generic_string() + ": " + e.what());
    }
}

} // namespace verity::arenas
