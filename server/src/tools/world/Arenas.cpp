// The arenas of an EOSERV, etheos or REOSERV world as the server's arena file, pub/dta001.eaf (A-ARENAS;
// docs/server/EOSERV_IMPORT.md 5 and 13). Each source arena is one record of the file, field for field: its map, on or
// off, the time between its rounds (real seconds in EOSERV and REOSERV, the original's seconds in the file: 1.5625
// real s each at the default tick_ms), its block (min_players) and its spawns (origin and destination tiles). What the
// file or the new world's maps cannot hold, and the ways each source runs its rounds differently from the original's
// event tick [code: Eventcontrol.cpp Tick], are losses in the report.
#include "tools/world/Eoserv.h"
#include "tools/world/Files.h"
#include "tools/world/Reoserv.h"
#include "tools/world/Ron.h"

#include "arenas/ArenaFile.h"
#include "arenas/BuiltIn.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace verity::tools::world {

namespace fs = std::filesystem;
namespace eaf = verity::arenas;

namespace {

std::string number(std::int64_t value)
{
    return std::to_string(value);
}

bool isFileName(const fs::path& folder, const std::string& name)
{
    std::error_code error;
    return fs::is_regular_file(folder / PathFromUtf8(name), error);
}

std::string tile(std::int64_t x, std::int64_t y)
{
    return "(" + number(x) + ", " + number(y) + ")";
}

// The tag of Data Studio's first exports of the arena file (tests/fixtures/arenas/data_studio_adf.epf).
constexpr std::string_view kOldTag = "ADF";

// The spawns a file's arena holds: its count is one byte.
constexpr std::size_t kMaxSpawns = 252;

// EOSERV's flag (util::variant GetBool on a text, [E] src/util/variant.cpp:186-191): "yes", "true" or "enabled" in any
// case, or a leading number (sscanf "%d") that is not 0.
bool eoservFlag(const std::string& text)
{
    const std::string low = Lower(text);
    if (low == "yes" || low == "true" || low == "enabled") {
        return true;
    }
    std::size_t at = low.find_first_not_of(" \t\n\v\f\r");
    if (at == std::string::npos) {
        return false;
    }
    if (low[at] == '+' || low[at] == '-') {
        ++at;
    }
    for (; at < low.size() && low[at] >= '0' && low[at] <= '9'; ++at) {
        if (low[at] != '0') {
            return true;
        }
    }
    return false;
}

// EOSERV keeps a spawn's tile in an unsigned char ([E] src/arena.hpp Arena_Spawn), from util::to_int ([E]
// src/map.cpp:395-411): the low 8 bits of the number.
std::int64_t eoservTile(const std::string& piece)
{
    const std::int64_t value = ToInt(Trim(piece));
    return ((value % 256) + 256) % 256;
}

const char* const kEoservTiming =
    "EOSERV sends the held notice (ARENA DROP) at every round it holds while someone waits on a spawn tile, and holds "
    "its first round the full time after start ([E] src/arena.cpp:38-68, src/timer.cpp:167-185); the original sends "
    "it at every second held round, whoever waits, and draws its first round at random within the period [code: "
    "Eventcontrol.cpp Tick, Mapcontrol.cpp AddArenaSpawn]";
const char* const kBlockTwo = "with one fighter inside, the original's block-2 arena takes one more player only "
                              "[code: Eventcontrol.cpp Tick]";

// [server] tick_ms's default (app/Settings.h Settings::tickMs; SEMANTICS.md S-TIMER).
constexpr double kDefaultTickMs = 15.625;

// A number for the report: at most `places` decimals, no trailing zeros ("59.38", "60", "15.625").
std::string decimal(double value, int places)
{
    char text[400];
    std::snprintf(text, sizeof text, "%.*f", places, value);
    std::string shown = text;
    if (shown.find('.') != std::string::npos) {
        while (shown.back() == '0') {
            shown.pop_back();
        }
        if (shown.back() == '.') {
            shown.pop_back();
        }
    }
    return shown;
}

// The server's trim (app/Settings.cpp trim): isspace at both ends.
std::string settingTrim(std::string_view text)
{
    std::size_t a = 0;
    std::size_t b = text.size();
    while (a < b && std::isspace(static_cast<unsigned char>(text[a])) != 0) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1])) != 0) {
        --b;
    }
    return std::string(text.substr(a, b - a));
}

// The new world's game timer period. The new folder is a copy of the base, so its tick_ms is the one in the base's
// config/verity.ini, read as the server reads it (app/Settings.cpp LoadSettings and the server.tick_ms setter): in
// [server], the last tick_ms wins; a number from 1 to 1000, fractions allowed; the first the server refuses stops it.
// A file it cannot open sets nothing, as there.
struct GameTick {
    double ms = kDefaultTickMs;
    std::string where;   // "config/verity.ini:N", the line that sets it, or "" for the default
    std::string refused; // the value the server refuses (it then does not start), or ""
};

GameTick newWorldTick(const fs::path& base)
{
    GameTick tick;
    std::string bytes;
    try {
        bytes = ReadBytes(base / "config" / "verity.ini");
    } catch (const FileError&) {
        return tick;
    }
    std::string section;
    std::size_t start = 0;
    int line = 0;
    while (start < bytes.size()) {
        std::size_t end = bytes.find('\n', start);
        if (end == std::string::npos) {
            end = bytes.size();
        }
        const std::string text = settingTrim(std::string_view(bytes).substr(start, end - start));
        start = end + 1;
        ++line;
        if (text.empty() || text[0] == '#' || text[0] == ';') {
            continue;
        }
        if (text[0] == '[') {
            section = text.back() == ']' ? Lower(settingTrim(std::string_view(text).substr(1, text.size() - 2))) : "";
            continue;
        }
        const std::size_t eq = text.find('=');
        if (section != "server" || eq == std::string::npos ||
            Lower(settingTrim(std::string_view(text).substr(0, eq))) != "tick_ms") {
            continue;
        }
        const std::string value = settingTrim(std::string_view(text).substr(eq + 1));
        double ms = 0;
        try {
            std::size_t used = 0;
            ms = std::stod(value, &used);
            if (used != value.size()) {
                ms = 0;
            }
        } catch (const std::exception&) {
            ms = 0;
        }
        tick.where = "config/verity.ini:" + std::to_string(line);
        if (!(ms >= 1.0 && ms <= 1000.0)) {
            tick.ms = kDefaultTickMs;
            tick.refused = value;
            return tick;
        }
        tick.ms = ms;
    }
    return tick;
}

} // namespace

std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>> EoservImport::mapSizes() const
{
    std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>> sizes;
    for (const auto& [from, to] : copies_) {
        if (to.rfind("maps/", 0) != 0 || to.size() != 14) {
            continue;
        }
        const std::int64_t id = std::stoll(to.substr(5, 5));
        std::string bytes;
        try {
            bytes = ReadBytes(from);
        } catch (const FileError&) {
            continue;
        }
        // Mapcontrol.cpp LoadMap: the tag "EMF", then the width - 1 and height - 1 at bytes 38 and 39 (1-based)
        if (bytes.size() < 39 || bytes.compare(0, 3, "EMF") != 0) {
            continue;
        }
        sizes[id] = {DecodeField(bytes.substr(37, 1)) + 1, DecodeField(bytes.substr(38, 1)) + 1};
    }
    return sizes;
}

void EoservImport::carryArenas(const std::vector<SourceArena>& arenas)
{
    const auto sizes = mapSizes();
    // The new world's tick_ms, read when a source counts real time.
    std::optional<GameTick> tick;
    const auto gameTick = [&]() -> const GameTick& {
        if (!tick) {
            tick = newWorldTick(base_);
            if (!tick->refused.empty()) {
                report_.Add("defaulted", "--base's " + tick->where + ": tick_ms '" + tick->refused +
                                             "' is not a number from 1 to 1000, so the server does not start with "
                                             "it; the arenas' times are counted at the default " +
                                             decimal(kDefaultTickMs, 3) + " ms");
            }
        }
        return *tick;
    };
    eaf::ArenaFile file;
    std::int64_t skipped = 0;
    std::set<std::int64_t> maps;
    for (const SourceArena& source : arenas) {
        const std::string key = number(source.map);
        if (!maps.insert(source.map).second) {
            report_.Add("arenas_not_carried",
                        "a second arena on map " + key + ": the server refuses a map named twice in its arena file",
                        {{"file", source.file}, {"key", key}});
            ++skipped;
            continue;
        }
        const auto size = sizes.find(source.map);
        if (size == sizes.end()) {
            char name[32];
            std::snprintf(name, sizeof name, "maps/%05lld.emf", static_cast<long long>(source.map));
            report_.Add("arenas_not_carried",
                        "the arena on map " + key + ": the new world has no " + name +
                            " the server loads, and the server refuses an arena on a map it has not loaded",
                        {{"file", source.file}, {"key", key}});
            ++skipped;
            continue;
        }
        const auto [width, height] = size->second;
        eaf::Arena arena;
        arena.map = static_cast<int>(source.map);
        arena.active = source.active ? 1 : 0;
        std::string timing = source.timing;
        if (source.realMs) {
            // spawn_time counts the original's seconds (eaf::SecondMs): the nearest whole number of them, at least 1
            // (0 in the file is 60).
            const GameTick& at = gameTick();
            const double secondMs = eaf::SecondMs(at.ms);
            const double real = *source.realMs;
            const double nearest = real > 0 ? std::max(std::floor(real / secondMs + 0.5), 1.0) : 0.0;
            const auto used = static_cast<std::int64_t>(std::clamp(nearest, 1.0, static_cast<double>(FieldMax(1))));
            const std::string ruler = decimal(secondMs / 1000, 4) + " real s each at tick_ms " + decimal(at.ms, 3) +
                                      (at.where.empty() || !at.refused.empty() ? "" : " (" + at.where + ")");
            const std::string from =
                decimal(real / 1000, 3) + " s" + (source.realHow.empty() ? "" : " (" + source.realHow + ")");
            if (static_cast<double>(used) != nearest) {
                const std::string counted = decimal(nearest, 0) + " of the original's seconds (" + ruler + ")";
                report_.Add("value_clamped",
                            source.timeField + ": " + from + " is " + counted +
                                ", which does not fit the original's field; " + number(used) + " is used",
                            {{"file", source.file},
                             {"key", key},
                             {"field", source.timeField},
                             {"value", source.timeValue},
                             {"used", used}});
            }
            arena.spawnTime = static_cast<int>(used);
            const std::string conversion = "the time between rounds, " + from + " -> " +
                                           decimal(static_cast<double>(used) * secondMs / 1000, 2) + " s: spawn_time " +
                                           number(used) + ", the original's seconds, " + ruler +
                                           " [code: MainForm.cpp TGUI::timerTimer, Eventcontrol.cpp Tick]";
            timing = timing.empty() ? conversion : conversion + "; and " + timing;
        } else {
            arena.spawnTime = static_cast<int>(clamp(source.seconds, 1, source.timeField, source.file, key, 1));
        }
        // A block below 0 holds every round, as 0 does: the same arena.
        arena.minPlayers =
            static_cast<int>(clamp(std::max<std::int64_t>(source.block, 0), 1, "block", source.file, key));
        for (std::size_t i = 0; i < source.spawns.size(); ++i) {
            const SourceArenaSpawn& spawn = source.spawns[i];
            const std::string which = "spawn " + number(static_cast<std::int64_t>(i) + 1);
            if (arena.spawns.size() == kMaxSpawns) {
                report_.Add("arena_spawn_not_carried",
                            "the arena on map " + key + ", " + which + ": past the " + number(kMaxSpawns) +
                                " spawns an arena of the file holds",
                            {{"file", source.file}, {"key", key}, {"field", "spawns"}});
                continue;
            }
            std::string outside;
            for (const auto& [what, x, y] :
                 {std::tuple{"origin", spawn.fromX, spawn.fromY}, std::tuple{"destination", spawn.toX, spawn.toY}}) {
                if (outside.empty() && (x < 0 || y < 0 || x >= width || y >= height)) {
                    outside = std::string("its ") + what + " " + tile(x, y) + " is outside map " + key +
                              ", whose tiles are (0, 0) to " + tile(width - 1, height - 1);
                }
            }
            if (!outside.empty()) {
                report_.Add("arena_spawn_not_carried",
                            "the arena on map " + key + ", " + which + ": " + outside +
                                "; the server refuses a spawn off its map",
                            {{"file", source.file}, {"key", key}, {"field", "spawns"}});
                continue;
            }
            arena.spawns.push_back(eaf::ArenaSpawn{static_cast<int>(spawn.fromX), static_cast<int>(spawn.fromY),
                                                   static_cast<int>(spawn.toX), static_cast<int>(spawn.toY)});
        }
        if (source.active && !timing.empty()) {
            report_.Add("arena_timing_changed", "the arena on map " + key + ": " + timing,
                        {{"file", source.file}, {"key", key}});
        }
        if (source.active && !source.entry.empty()) {
            report_.Add("arena_entry_changed", "the arena on map " + key + ": " + source.entry,
                        {{"file", source.file}, {"key", key}});
        }
        file.arenas.push_back(std::move(arena));
    }
    const std::string name = "pub/" + std::string(eaf::kFileName);
    if (eaf::RunsAsBuiltIn(file)) {
        report_.Add("defaulted", "the arenas are the original's built-in set: no " + name +
                                     " is written, and the server adds the same arenas without it");
        report_.Count("arenas", static_cast<std::int64_t>(arenas.size()), 0, skipped);
        return;
    }
    files_[name] = eaf::Encode(file);
    report_.Count("arenas", static_cast<std::int64_t>(arenas.size()), static_cast<std::int64_t>(file.arenas.size()),
                  skipped);
}

void EoservImport::carryArenaFile(const fs::path& path, const std::string& file)
{
    use(path);
    std::string bytes;
    eaf::ArenaFile parsed;
    try {
        bytes = ReadBytes(path);
        // Data Studio's first exports tagged the same layout "ADF", which the server refuses as any other wrong tag:
        // the import writes the server's tag over it, and says so.
        if (bytes.compare(0, kOldTag.size(), kOldTag) == 0) {
            bytes.replace(0, kOldTag.size(), eaf::kTag);
            report_.Add("defaulted",
                        file + ": tagged \"" + std::string(kOldTag) +
                            "\", as Data Studio's first exports were; written with the server's tag \"" +
                            std::string(eaf::kTag) + "\"",
                        {{"file", file}});
        }
        parsed = eaf::Parse(bytes);
    } catch (const FileError& error) {
        report_.Add("source_unreadable", error.what(), {{"file", file}});
        return;
    } catch (const eaf::ArenaFileError& error) {
        report_.Add("source_unreadable", file + ": " + error.what() + " (the server's arena file reader refuses it)",
                    {{"file", file}});
        return;
    }
    // What the server checks at start-up beyond the bytes (Arenas.cpp checkMaps): each map loaded and named once,
    // each tile on its map.
    const auto sizes = mapSizes();
    std::set<int> maps;
    bool fits = true;
    std::vector<SourceArena> records;
    for (const eaf::Arena& arena : parsed.arenas) {
        const auto size = sizes.find(arena.map);
        fits = fits && size != sizes.end() && maps.insert(arena.map).second;
        SourceArena source;
        source.map = arena.map;
        source.active = arena.active != 0;
        source.seconds = eaf::Seconds(arena.spawnTime);
        source.timeValue = arena.spawnTime;
        source.block = arena.minPlayers;
        source.file = file;
        source.timeField = "spawn_time";
        for (const eaf::ArenaSpawn& spawn : arena.spawns) {
            if (size != sizes.end()) {
                const auto [width, height] = size->second;
                fits = fits && spawn.originX < width && spawn.originY < height && spawn.destinationX < width &&
                       spawn.destinationY < height;
            }
            source.spawns.push_back(
                SourceArenaSpawn{spawn.originX, spawn.originY, spawn.destinationX, spawn.destinationY});
        }
        records.push_back(std::move(source));
    }
    if (!fits) {
        carryArenas(records);
        return;
    }
    files_["pub/" + std::string(eaf::kFileName)] = bytes;
    const auto count = static_cast<std::int64_t>(parsed.arenas.size());
    report_.Count("arenas", count, count);
}

// EOSERV's arenas.ini ([E] data/arenas.ini): for each map from 1 to Maps, World's arenas_config gives the keys
// "<map>.enabled", ".time", ".block" and ".spawns" ([E] src/map.cpp:357-439 LoadArena). An enabled map with a spawn
// list of whole groups of four numbers becomes an Arena with a timer of `time` seconds ([E] src/arena.cpp:27-36); a
// list that is not is no arena ("Invalid arena spawn data"). EOSERV reads no other key.
void EoservImport::convertArenas()
{
    const fs::path path = pathOf("ArenasFile");
    const std::optional<EoservSettings> config = ini("ArenasFile");
    if (!config) {
        // Config::Read warns and reads nothing ([E] src/config.cpp:28-34): EOSERV runs no arena.
        report_.Add("defaulted",
                    "no arenas file: " + serverName() +
                        " runs no arenas, so the new world has none either (an empty pub/" +
                        std::string(eaf::kFileName) + ")",
                    {{"file", rel(path)}});
        carryArenas({});
        return;
    }
    const std::string file = config->Files().empty() ? rel(path) : config->Files()[0];
    std::set<std::string> read;
    std::vector<SourceArena> arenas;
    for (std::int64_t id = 1; id <= mapCount_; ++id) {
        const std::string head = number(id) + ".";
        bool any = false;
        for (const char* name : {"enabled", "time", "block", "spawns"}) {
            if (config->Has(head + name)) {
                read.insert(head + name);
                any = true;
            }
        }
        if (!any) {
            continue;
        }
        SourceArena arena;
        arena.map = id;
        arena.file = file;
        arena.timeField = "time";
        arena.active = eoservFlag(config->Get(head + "enabled", ""));
        // time: the arena's TimeEvent fires every `time` seconds, a round each ([E] src/arena.cpp:34, src/timer.cpp
        // 182-184), real seconds of the host's clock ([E] src/timer.cpp:32-50, 88-93: timeGetTime, clock_gettime),
        // which carryArenas turns into the original's seconds for the file's spawn_time. block: EOSERV holds a round
        // while `occupants >= block` ([E] src/arena.cpp:58), the original while `fighter_count >= arena_block` [code:
        // Eventcontrol.cpp Tick]: the same number. (data/arenas.ini's comment says "more than" the block; the code
        // holds at the block itself.) Who is inside counts alike: EOSERV's occupants are the characters a round warped
        // in, less those since warped out, killed out or gone ([E] src/character.cpp:1281-1292, 2093-2096,
        // src/arena.cpp:158-208); the original's are those with in_arena [code: Players.cpp CountArenaPlayers,
        // Packets.cpp Attack_Execute].
        arena.timeValue = ToInt(config->Get(head + "time", ""));
        arena.realMs = static_cast<double>(arena.timeValue) * 1000;
        arena.block = ToInt(config->Get(head + "block", ""));
        const std::vector<std::string> pieces = Explode(',', config->Get(head + "spawns", ""));
        if (pieces.size() % 4 != 0) {
            report_.Add("field_dropped",
                        "the arena on map " + number(id) + ": its spawns are " +
                            number(static_cast<std::int64_t>(pieces.size())) +
                            " numbers, not whole groups of four, so " + serverName() +
                            " runs no arena there ([E] src/map.cpp:380-384); left out",
                        {{"file", file}, {"key", number(id)}, {"field", "spawns"}});
            continue;
        }
        for (std::size_t i = 0; i + 3 < pieces.size(); i += 4) {
            arena.spawns.push_back(SourceArenaSpawn{eoservTile(pieces[i]), eoservTile(pieces[i + 1]),
                                                    eoservTile(pieces[i + 2]), eoservTile(pieces[i + 3])});
        }
        arena.timing = kEoservTiming;
        if (arena.block == 2) {
            arena.entry = std::string(kBlockTwo) + "; " + serverName() +
                          " takes the player waiting at every spawn ([E] src/arena.cpp:87-104)";
        }
        arenas.push_back(std::move(arena));
    }
    std::vector<std::string> unread;
    for (const std::string& key : config->Keys()) {
        if (read.count(key) == 0) {
            unread.push_back(ShownText(key));
        }
    }
    if (!unread.empty()) {
        report_.Add("field_dropped",
                    number(static_cast<std::int64_t>(unread.size())) + " arenas setting(s) " + serverName() +
                        " does not read: it reads <map>.enabled, .time, .block and .spawns for maps 1 to Maps",
                    {{"file", file}, {"lost", TextList(unread)}});
    }
    carryArenas(arenas);
}

// -- REOSERV --

namespace {

// A RON number as REOSERV's i32 field takes it through config-rs (into_int, then a checked i32: [R] src/arenas.rs;
// config 0.15 src/value.rs, src/de.rs), or nothing where REOSERV refuses the file.
std::optional<std::int64_t> ronI32(const RonValue& value)
{
    TomlSetting setting;
    switch (value.kind) {
    case RonValue::Kind::Integer:
        setting.kind = TomlSetting::Kind::Integer;
        setting.integer = value.integer;
        break;
    case RonValue::Kind::Float:
        setting.kind = TomlSetting::Kind::Float;
        setting.number = value.number;
        break;
    case RonValue::Kind::String:
        setting.kind = TomlSetting::Kind::String;
        setting.text = value.text;
        break;
    case RonValue::Kind::Bool:
        setting.kind = TomlSetting::Kind::Boolean;
        setting.boolean = value.boolean;
        break;
    default:
        return std::nullopt;
    }
    const std::optional<std::int64_t> converted = SettingAsInt(setting);
    if (!converted || *converted < std::numeric_limits<std::int32_t>::min() ||
        *converted > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }
    return converted;
}

// A file REOSERV refuses ("Failed to load arenas"): the message names where.
class ArenasUnreadable : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

} // namespace

// REOSERV's Arenas ([R] src/arenas.rs): config/Arenas.ron, with config/Arenas.local.ron over it (config-rs merges
// tables key by key and replaces a list whole: config 0.15 src/path/mod.rs set). Each arena's map, rate, block and
// spawns (from and to tiles) are read as serde reads them; a field it does not know is ignored. Each second (8 ticks
// of world.tick_rate ms) an arena map counts up, and at `rate` holds its round ([R] src/world/world/tick.rs:5-58,
// src/map/map/events/timed_arena.rs).
void ReoservImport::convertArenas()
{
    const fs::path folder = source_ / "config";
    std::optional<std::string> baseName;
    std::optional<std::string> localName;
    for (const std::string& name : NamesIn(folder)) {
        const std::string low = Lower(name);
        if (low == "arenas.ron" && isFileName(folder, name)) {
            baseName = name;
        } else if (low == "arenas.local.ron" && isFileName(folder, name)) {
            localName = name;
        }
    }
    // Data Studio's arena file, under either of its names (data/pub/serv_arenas.epf, as REOSERV's older serv_*.epf
    // server pubs are named, or data/pub/dta001.eaf). REOSERV itself reads neither: it runs Arenas.ron.
    std::vector<std::pair<std::string, fs::path>> arenaPubs; // serv_arenas.epf first, as REOSERV's epf files come first
    for (const char* wanted : {"serv_arenas.epf", eaf::kFileName.data()}) {
        for (const std::string& name : NamesIn(pubFolder_)) {
            if (Lower(name) == wanted && isFileName(pubFolder_, name)) {
                arenaPubs.emplace_back(rel(pubFolder_ / PathFromUtf8(name)), pubFolder_ / PathFromUtf8(name));
            }
        }
    }
    if (baseName) {
        for (const auto& [file, path] : arenaPubs) {
            use(path);
            report_.Add("arenas_not_carried",
                        file + ": REOSERV runs config/" + *baseName +
                            " ([R] src/arenas.rs:30-37), which is carried, and reads no arena pub; this file is left "
                            "out",
                        {{"file", file}});
        }
    } else if (!arenaPubs.empty()) {
        for (std::size_t i = 1; i < arenaPubs.size(); ++i) {
            use(arenaPubs[i].second);
            report_.Add("arenas_not_carried",
                        arenaPubs[i].first + ": a second arena file; " + arenaPubs[0].first +
                            " is carried, as REOSERV's serv_*.epf files come first; this one is left out",
                        {{"file", arenaPubs[i].first}});
        }
        carryArenaFile(arenaPubs[0].second, arenaPubs[0].first);
        return;
    } else {
        report_.Add("source_missing",
                    "config/Arenas.ron is not there, and REOSERV does not start without it ([R] src/arenas.rs:30-37); "
                    "the server keeps its built-in arenas",
                    {{"file", "config/Arenas.ron"}});
        return;
    }
    struct Read {
        std::string file;
        RonValue root;
    };
    std::vector<Read> reads;
    for (const std::optional<std::string>& name : {baseName, localName}) {
        if (!name) {
            continue;
        }
        const std::string file = "config/" + *name;
        const fs::path path = folder / PathFromUtf8(*name);
        use(path);
        try {
            RonValue root = ParseRon(ReadBytes(path));
            if (root.kind != RonValue::Kind::Struct) {
                throw RonError(root.Where() + ": the file must be a struct, not " + RonKindName(root.kind));
            }
            reads.push_back(Read{file, std::move(root)});
        } catch (const RonError& error) {
            report_.Add("source_unreadable", file + ": " + error.what(), {{"file", file}});
            return;
        } catch (const FileError& error) {
            report_.Add("source_unreadable", error.what(), {{"file", file}});
            return;
        }
    }
    // Fields serde ignores, by file.
    std::map<std::string, std::vector<std::string>> ignored;
    const RonValue* list = nullptr;
    std::string listFile;
    for (const Read& read : reads) {
        for (const auto& [name, value] : read.root.fields) {
            if (name == "arenas") {
                list = &value;
                listFile = read.file;
            } else {
                ignored[read.file].push_back(name);
            }
        }
    }
    std::vector<SourceArena> arenas;
    std::set<std::int64_t> maps;
    std::set<std::int64_t> loaded;
    for (const auto& [from, to] : copies_) {
        if (to.rfind("maps/", 0) == 0 && to.size() == 14) {
            loaded.insert(std::stoll(to.substr(5, 5)));
        }
    }
    std::int64_t tickRate = 125; // [R] src/settings.rs default_world_tick_rate
    if (const TomlSetting* found = tomlSetting("world.tick_rate")) {
        const std::optional<std::int64_t> value = SettingAsInt(*found);
        if (value && *value > 0 && *value <= std::numeric_limits<std::int32_t>::max()) {
            tickRate = *value;
        }
    }
    try {
        if (list != nullptr && list->kind != RonValue::Kind::List) {
            throw ArenasUnreadable(listFile + ": " + list->Where() + ": arenas must be a list, not " +
                                   RonKindName(list->kind));
        }
        const std::vector<RonValue> none;
        const std::vector<RonValue>& items = list != nullptr ? list->items : none;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const RonValue& item = items[i];
            const std::string where = listFile + ": " + item.Where() + ": arena " + number(static_cast<int>(i) + 1);
            if (item.kind != RonValue::Kind::Struct) {
                throw ArenasUnreadable(where + " must be a struct, not " + RonKindName(item.kind));
            }
            const auto field = [&](const RonValue& in, const std::string& name,
                                   const std::string& at) -> const RonValue& {
                const RonValue* found = in.Field(name);
                if (found == nullptr) {
                    throw ArenasUnreadable(at + ": " + name + " is missing");
                }
                return *found;
            };
            const auto i32 = [&](const RonValue& in, const std::string& name, const std::string& at) {
                const RonValue& value = field(in, name, at);
                const std::optional<std::int64_t> read = ronI32(value);
                if (!read) {
                    throw ArenasUnreadable(at + ": " + name + " (" + value.Where() + ") is not a 32-bit integer");
                }
                return *read;
            };
            const auto unknown = [&](const RonValue& in, const std::set<std::string>& known, const std::string& at) {
                for (const auto& [name, value] : in.fields) {
                    if (known.count(name) == 0) {
                        ignored[listFile].push_back(at + name);
                    }
                }
            };
            SourceArena arena;
            arena.map = i32(item, "map", where);
            const std::int64_t rate = i32(item, "rate", where);
            arena.block = i32(item, "block", where);
            const RonValue& spawns = field(item, "spawns", where);
            if (spawns.kind != RonValue::Kind::List) {
                throw ArenasUnreadable(where + ": spawns must be a list, not " + RonKindName(spawns.kind));
            }
            const std::string prefix = "arenas[" + number(static_cast<int>(i)) + "].";
            unknown(item, {"map", "rate", "block", "spawns"}, prefix);
            for (std::size_t s = 0; s < spawns.items.size(); ++s) {
                const RonValue& spawn = spawns.items[s];
                const std::string at = where + ", spawn " + number(static_cast<int>(s) + 1);
                if (spawn.kind != RonValue::Kind::Struct) {
                    throw ArenasUnreadable(at + " must be a struct, not " + RonKindName(spawn.kind));
                }
                const std::string spawnPrefix = prefix + "spawns[" + number(static_cast<int>(s)) + "].";
                unknown(spawn, {"from", "to"}, spawnPrefix);
                std::int64_t tiles[4] = {};
                int n = 0;
                for (const char* end : {"from", "to"}) {
                    const RonValue& coords = field(spawn, end, at);
                    if (coords.kind != RonValue::Kind::Struct) {
                        throw ArenasUnreadable(at + ": " + end + " must be a struct, not " + RonKindName(coords.kind));
                    }
                    unknown(coords, {"x", "y"}, spawnPrefix + end + ".");
                    tiles[n++] = i32(coords, "x", at + ", " + end);
                    tiles[n++] = i32(coords, "y", at + ", " + end);
                }
                arena.spawns.push_back(SourceArenaSpawn{tiles[0], tiles[1], tiles[2], tiles[3]});
            }
            const std::string key = number(arena.map);
            if (!maps.insert(arena.map).second) {
                report_.Add("field_dropped",
                            "arena " + number(static_cast<int>(i) + 1) + ": a second arena on map " + key +
                                "; REOSERV runs the first ([R] src/map/map/events/timed_arena.rs:16); left out",
                            {{"file", listFile}, {"key", key}});
                continue;
            }
            if (loaded.count(arena.map) == 0) {
                report_.Add("field_dropped",
                            "arena " + number(static_cast<int>(i) + 1) + ": REOSERV has no map " + key +
                                " (no data/maps file it loads), so it runs no arena there; left out",
                            {{"file", listFile}, {"key", key}});
                continue;
            }
            // block: REOSERV holds a round while `arena_players.len() >= block` ([R] timed_arena.rs:26), the
            // original while `fighter_count >= arena_block`: the same number. Its arena_players are those a round
            // warped in, less those killed out or gone ([R] src/map/map/character/attack.rs:284-312, leave.rs:28-38),
            // as the original's in_arena players are.
            // rate: REOSERV's arena counts REOSERV seconds, each 8 ticks of world.tick_rate real ms ([R] src/main.rs:
            // 202-210, src/world/world/tick.rs:5, 44-50), and a rate of 1 or less holds a round every one of them
            // ([R] timed_arena.rs:21-24: arena_ticks >= rate). carryArenas turns that real time into the original's
            // seconds for the file's spawn_time.
            arena.timeValue = rate;
            arena.realMs = static_cast<double>(std::max<std::int64_t>(rate, 1)) * 8 * static_cast<double>(tickRate);
            arena.realHow = "rate " + number(rate) + " x 8 ticks of world.tick_rate " + number(tickRate) + " ms";
            arena.file = listFile;
            arena.timeField = "rate";
            arena.timing = "REOSERV sends the held notice (ARENA DROP) at every round it holds, and holds its first "
                           "round the full rate after start ([R] src/map/map/events/timed_arena.rs:21-28); the "
                           "original sends it at every second held round, and draws its first round at random within "
                           "the period [code: Eventcontrol.cpp Tick, Mapcontrol.cpp AddArenaSpawn]";
            arena.entry = "REOSERV warps every player on a spawn tile (to the first spawn from it), and starts an "
                          "empty arena only with two or more waiting ([R] timed_arena.rs:30-84); the original warps "
                          "one player a spawn, and starts with one [code: Eventcontrol.cpp Tick]; and when the others "
                          "leave, REOSERV "
                          "sends the last fighter out ([R] src/map/map/character/leave.rs:28-38, "
                          "src/map/map/events/abandon_arena.rs), where the original keeps them inside "
                          "[code: Packets.cpp the warp's accept]";
            if (arena.block == 2) {
                arena.entry += std::string("; and ") + kBlockTwo;
            }
            arenas.push_back(std::move(arena));
        }
    } catch (const ArenasUnreadable& error) {
        report_.Add("source_unreadable", std::string(error.what()) + "; REOSERV does not start with it",
                    {{"file", listFile}});
        return;
    }
    for (const auto& [file, names] : ignored) {
        std::vector<std::string> shown = names;
        std::sort(shown.begin(), shown.end());
        report_.Add("field_dropped",
                    number(static_cast<std::int64_t>(shown.size())) +
                        " arenas field(s) REOSERV does not read (serde ignores them)",
                    {{"file", file}, {"lost", TextList(shown)}});
    }
    carryArenas(arenas);
}

} // namespace verity::tools::world
