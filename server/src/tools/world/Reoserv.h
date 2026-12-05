// The import of a REOSERV world (docs/server/EOSERV_IMPORT.md sections 5 and 7.2).
//
// REOSERV keeps its settings in config/Config.toml (and config/Config.local.toml over it) and its world under data/:
// the client pubs as single files (data/pub/dat001.eif, dtn001.enf, dsl001.esf, dat001.ecf), the maps as
// data/maps/N.emf, news.txt, quests/, and the five server pubs in the original's own byte layout (dts001.esf,
// dsm001.emf, din001.eid, dtd001.edf, ttd001.etf), or in the older serv_*.epf files, which REOSERV reads first when
// they are there ([R] src/utils/load_*_file.rs). Its own files are read as eolib reads them.
//
// What differs from the original, and how the import makes up for it:
//   shops, skill masters, inns  REOSERV finds a record by its behaviour id; the original by its position, the NPC's
//                               vendor id - 1. The records are laid out again by vendor id, as the EOSERV import
//                               does.
//   inns, homes                 a character's home is an inn's name; new characters get new_character.home, which
//                               becomes the default inn (record 0).
//   drops                       REOSERV rolls each drop on its own, rarest first, and gives the first that hits
//                               ([R] src/map/map/utils/attack_npc_replies.rs get_drop); the original rolls once over
//                               the summed rates. Each drop's rate becomes REOSERV's chance of giving exactly that
//                               drop, so the odds stay as they were.
//   trades                      a trade's max amount over 100 is cut to 100: the original bans a player who buys
//                               more at once.
//   text                        REOSERV's text is UTF-8; the original's is Windows-1252.
//   quests                      the same .eqf language as EOSERV's, translated the same way (Quests.h); REOSERV
//                               loads any data/quests/N.eqf whose name before the dot is a number.
//   pubs                        the binary files, or with generate_pub the JSON REOSERV builds them from at start-up
//                               (ReoservJson.h), every pub, client and server.
//   arenas                      config/Arenas.ron (and Arenas.local.ron over it), read by a strict RON reader
//                               (Ron.h), becomes pub/dta001.eaf (A-ARENAS; Arenas.cpp).
// The other RON files have no counterpart.
#pragma once

#include "tools/world/Eoserv.h"
#include "tools/world/ReoservJson.h"

#include "verity/tools/Config.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools::world {

class ReoservImport final : public EoservImport {
public:
    ReoservImport(ImportOptions options, Report& report);

    void Convert() override;

private:
    // REOSERV's records of every server pub, built from the JSON (generate_pub).
    struct JsonServerPubs {
        std::vector<Shop> shops;
        std::vector<Master> masters;
        std::vector<std::pair<Inn, std::int64_t>> inns; // with a sleep cost, which the JSON has none of
        std::vector<NpcDrops> drops;
        std::vector<Talk> talk;
    };
    // The file a server pub came from ("dts001.esf", or the JSON's folder), and its records.
    template <typename Record> struct ServerPub {
        std::optional<std::string> file;
        std::vector<Record> records;
    };

    std::filesystem::path pathOf(const std::string& key) const override;
    std::string readText(const std::filesystem::path& path) override;
    std::string newsLine(const std::string& line) const override;
    QuestFiles questFiles(const std::filesystem::path& folder) const override;
    void reportNotCarried() override;
    void proposeConfig() override;
    void convertArenas() override;

    // UTF-8 text as the original's Windows-1252 bytes: a character it lacks (or a broken UTF-8 sequence) becomes '?',
    // reported as text_unmappable.
    std::string toOriginal(const std::string& utf8, const std::string& what, const IssueValue& file,
                           const IssueValue& key = {});
    const TomlSetting* tomlSetting(const std::string& key) const;
    // A setting as REOSERV's i32 field takes it, within the original's field of `width` bytes; 0 when it has none.
    std::int64_t settingNumber(const std::string& key, int width);

    template <typename Record>
    ServerPub<Record> serverPub(const std::string& what, const char* name,
                                const std::vector<Record>& (*json)(const JsonServerPubs&),
                                std::optional<std::vector<Record>> (*read)(std::string_view),
                                std::optional<std::vector<Record>> (*readEpf)(std::string_view));
    template <typename Record>
    std::map<std::int64_t, Record> byVendor(const std::string& what, const std::vector<Record>& records,
                                            const IssueValue& file);
    template <typename Record> void levels(Record& record, const IssueValue& file, const std::string& what);

    bool jsonPubs();
    std::vector<std::pair<std::string, JsonValue>> jsonFiles(const std::string& folder);
    std::string jsonText(const JsonValue& value, const std::string& key, const std::string& where);
    std::int64_t jsonNumber(const JsonValue& value, const std::string& key, int width, const std::string& where);
    Pub jsonClientPub(const std::string& kind, const std::string& folder, const std::vector<JsonPubField>& fields);
    Shop jsonShop(const JsonValue& v, const std::string& where);
    Master jsonMaster(const JsonValue& v, const std::string& where);
    Inn jsonInn(const JsonValue& v, const std::string& where);

    void convertShops();
    void convertSkills();
    void convertHomes();
    void convertDrops();
    void convertTalk();
    void convertMaps();

    std::filesystem::path pubFolder_;
    TomlSettings settings_;
    std::optional<JsonServerPubs> json_;
    std::int64_t maxMap_ = 0;
};

// config-rs's conversions of a TOML value (config 0.15, src/value.rs), as REOSERV's settings take them: into_int
// (a bool 0 or 1, a float rounded, a text "true", "on", "yes" 1, "false", "off", "no" 0, else Rust's i64 parse),
// into_bool, and into_string (a float as Rust's Display writes it). Nothing where config-rs refuses.
std::optional<std::int64_t> SettingAsInt(const TomlSetting& setting);
std::optional<bool> SettingAsBool(const TomlSetting& setting);
std::optional<std::string> SettingAsString(const TomlSetting& setting);

// A double as Rust's Display writes it: the shortest digits that read back the same, never an exponent.
std::string RustFloat(double value);

// UTF-8 as Windows-1252 bytes; each maximal broken subsequence (Unicode's recommended practice for replacement) and
// each character Windows-1252 lacks becomes '?', and sets `unmappable`.
std::string Utf8ToWindows1252(const std::string& utf8, bool& unmappable);

// Windows-1252 bytes as UTF-8 for a message; the five bytes the code page leaves undefined are U+FFFD.
std::string Windows1252Shown(const std::string& bytes);

} // namespace verity::tools::world
