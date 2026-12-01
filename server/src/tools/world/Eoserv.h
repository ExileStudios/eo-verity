// The import of an EOSERV or etheos world (docs/server/EOSERV_IMPORT.md sections 4, 5 and 8.3).
//
// The source's own settings name its files (config.ini and what it includes, as EOSERV reads them, with EOSERV's
// defaults). Everything is converted in memory first (Convert), with every issue recorded in the report; only then
// is anything written (Write), into a new folder: a copy of the operator's 0.0.28 GameServer folder (--base) with the
// converted world laid over it.
//
//   pub/ client pubs    re-split into 900-record parts (250 for classes), the header copied (Pubs.h)
//   maps/               copied, NNNNN.emf, maps 1 to Maps
//   pub/dts001.esf      shops.ini; a trade's max amount is min(MaxShopBuy, 100), since the original bans a player who
//                       buys more than 100 at once [code: Packets.cpp AC_BUY]
//   pub/dsm001.emf      skills.ini
//   pub/dtd001.edf      drops.ini; odds as DropRateMode 3 gives them: one roll, at most one drop, in proportion
//   pub/din001.eid      home.ini; the default inn is record 0; an inn's record is its innkeeper's vendor id - 1
//   pub/ttd001.etf      etheos's speech.ini: each NPC's chance and phrases (empty for EOSERV, which has no npc talk)
//   config/news.ini     news.txt's news lines (its first line is the welcome message: joinmessage)
//   import/world-map.json, import/server.ini.proposed   for the database import, and the operator
//   client-overlay/     the client pubs and maps again, byte for byte, for the site (assets --overlay)
//   quests-source/      every source quest the import does not translate, as it was
//
// The REOSERV import (Reoserv.h) builds on this one: it reads its own sources and keeps the rest.
#pragma once

#include "tools/world/EoservSettings.h"
#include "tools/world/Pubs.h"
#include "tools/world/Report.h"
#include "tools/world/ServerPubs.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace verity::tools::world {

// The source cannot be read as the kind given (exit 5).
class SourceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The last map id the import writes: the original names a map with five digits (maps/NNNNN.emf). Its two-byte field
// ends sooner (FieldMax(2)), and both bounds apply.
inline constexpr std::int64_t kLastMapId = 99999;

// The folder of the client files a site carries (assets --overlay).
inline constexpr const char* kOverlay = "client-overlay";

struct ImportOptions {
    std::string kind;                 // eoserv, etheos or reoserv
    std::filesystem::path source;     // --from
    std::filesystem::path base;       // --base
    std::string quests = "translate"; // translate or skip
    bool writeConfig = false;         // --write-config
    bool writePort = false;           // --write-port: --write-config writes port as well
};

class EoservImport {
public:
    EoservImport(ImportOptions options, Report& report);
    virtual ~EoservImport() = default;
    EoservImport(const EoservImport&) = delete;
    EoservImport& operator=(const EoservImport&) = delete;

    // Reads and converts the source; every problem is an issue in the report. Throws SourceError.
    virtual void Convert();
    // Writes the new folder `to` (empty or missing). Throws FileError, std::filesystem::filesystem_error or
    // std::runtime_error.
    void Write(const std::filesystem::path& to);

protected:
    // The quests a source server loads, (id, file name) by id, and the .eqf files it does not, (file name, why).
    struct QuestFiles {
        std::vector<std::pair<std::int64_t, std::string>> loaded;
        std::vector<std::pair<std::string, std::string>> ignored;
    };

    // The source's file for a setting (NewsFile, QuestDir, MapDir, ...).
    virtual std::filesystem::path pathOf(const std::string& key) const;
    // A text file of the source as the original's bytes. EOSERV's files are those bytes.
    virtual std::string readText(const std::filesystem::path& path);
    // A news line as the source server sends it. EOSERV trims it ([E] handlers/Welcome.cpp, util::trim).
    virtual std::string newsLine(const std::string& line) const;
    virtual QuestFiles questFiles(const std::filesystem::path& folder) const;
    virtual void reportNotCarried();
    virtual void proposeConfig();

    // The records in index order: vendor V at V - 1, an empty record wherever no vendor has one. The loaders stop
    // when 9 bytes or fewer are left, so a last record that small (a shop or master with no name and nothing to sell
    // or teach) would not be read: it carries nothing, and is left off.
    template <typename Record, typename Writer>
    static std::vector<Record> byIndex(const std::map<std::int64_t, Record>& entries, Writer write)
    {
        std::vector<Record> records;
        const std::int64_t top = entries.empty() ? 0 : entries.rbegin()->first;
        for (std::int64_t vendor = 1; vendor <= top; ++vendor) {
            const auto found = entries.find(vendor);
            if (found != entries.end()) {
                records.push_back(found->second);
            } else {
                Record empty;
                empty.vendor = vendor;
                records.push_back(empty);
            }
        }
        while (!records.empty() && write(std::vector<Record>{records.back()}).size() - 3 <= 9) {
            records.pop_back();
        }
        return records;
    }

    // A home of home.ini: its fields in the order they first appear.
    struct Home {
        std::string id;
        std::vector<std::pair<std::string, std::string>> fields;
        const std::string* Field(const std::string& name) const;
        void Set(const std::string& name, const std::string& value);
    };
    struct DropRow {
        std::int64_t item;
        std::int64_t low;
        std::int64_t high;
        double chance; // in %
    };

    std::string rel(const std::filesystem::path& path) const;
    std::optional<EoservSettings> ini(const std::string& key);
    void use(const std::filesystem::path& path);
    std::string setting(const std::string& key) const; // the source's value, or EOSERV's default
    std::int64_t clamp(std::int64_t value, int width, const std::string& what, const IssueValue& file,
                       const IssueValue& key, std::int64_t low = 0, std::optional<std::int64_t> high = std::nullopt);
    std::string text(const std::string& value, const std::string& what, const IssueValue& file, const std::string& key,
                     std::size_t limit = 252);
    std::int64_t vendorFor(std::int64_t npc, std::int64_t wantedType, const IssueValue& file,
                           std::map<std::int64_t, std::int64_t>& taken);
    std::string serverName() const;
    void propose(const std::string& key, const std::string& value);
    bool proposed(const std::string& key) const;

    void convertHomes();
    void convertShops();
    void convertSkills();
    void convertDrops();
    std::vector<Drop> dropRates(std::int64_t npc, const std::vector<DropRow>& rows, std::int64_t mode,
                                const IssueValue& file);
    std::vector<Drop> originalDrops(std::int64_t npc, std::vector<Drop> drops, const std::vector<double>& quotas,
                                    const std::vector<std::string>& labels, const IssueValue& file, bool report);
    void convertPubs();
    void convertMaps();
    void convertNews();
    void convertSpeech();
    void convertQuests();
    void finish();
    void reportBaseMaps();
    std::string proposedText() const;
    std::string fingerprint() const;

    Pub& pub(const std::string& name);
    const EoservSettings& sourceConfig() const;

    ImportOptions options_;
    std::filesystem::path source_;
    std::filesystem::path base_;
    Report& report_;
    std::optional<EoservSettings> config_;
    std::map<std::string, std::string> files_;                          // path in the new folder -> bytes
    std::vector<std::pair<std::filesystem::path, std::string>> copies_; // source file -> path in the new folder
    std::map<std::string, std::filesystem::path> used_;                 // source files read, by path from the source
    std::vector<std::pair<std::string, std::string>> proposed_;         // server.ini key -> value (latin-1)
    std::vector<std::pair<std::string, Pub>> pubs_;                     // eif, enf, esf, ecf
    std::map<std::int64_t, std::int64_t> vendorIds_;                    // npc id -> vendor id
    std::map<std::int64_t, std::int64_t> npcTypes_;                     // npc id -> type
    JsonValue homesIndex_ = JsonValue::Object();
    JsonValue questMap_ = JsonValue::Object();
    std::int64_t mapCount_ = 0;
};

// The share of a drop's amount rolls (low to high, both included) that are not 0: a 0 gives nothing.
double AmountShare(std::int64_t low, std::int64_t high);

// Whole rates in 64,000 for exact shares `quotas`: they sum to the rounded total (at most 64,000), and every non-zero
// share gets at least 1. Largest remainder: what the floors leave over goes to the largest fractions first; a sum
// over the total (from the minimum of 1) comes off the rates that rounding raised most, never below 1. Throws
// std::domain_error for a share that is not a finite number.
std::vector<std::int64_t> ShareOut(const std::vector<double>& quotas);

// Sets each key of `values` in the original's server.ini at `path`: the first line with that key (any case; the
// original reads the first) gets the new value, and a key with no line is added at the end. A line ends at CR, LF or
// CRLF, as the original's TStringList reads it.
void WriteServerIni(const std::filesystem::path& path, const std::vector<std::pair<std::string, std::string>>& values);

// What a site must carry for the server folder `server`: every client pub part, then every map, as
// ("pub/dat001.eif", path) and ("maps/00001.emf", path) (EOSERV_IMPORT.md 4.3).
std::vector<std::pair<std::string, std::filesystem::path>> OverlayFiles(const std::filesystem::path& server);

// client-overlay/pub/ and client-overlay/maps/: the folder's client pubs and maps again, byte for byte.
void WriteOverlay(const std::filesystem::path& to);

} // namespace verity::tools::world
