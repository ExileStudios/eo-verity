#include "tools/world/Eoserv.h"

#include "tools/world/Files.h"
#include "tools/world/Quests.h"

#include "arenas/ArenaFile.h"

#include "verity/tools/Config.h"
#include "verity/tools/Fingerprint.h"
#include "verity/tools/OwnerOnlyFile.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <system_error>

namespace verity::tools::world {

namespace fs = std::filesystem;

namespace {

// EOSERV's defaults for the keys the import reads ([E] src/eoserv_config.cpp; etheos's are the same).
const std::map<std::string, std::string>& defaults()
{
    static const std::map<std::string, std::string> values{
        {"EIF", "./data/pub/dat001.eif"},
        {"ENF", "./data/pub/dtn001.enf"},
        {"ESF", "./data/pub/dsl001.esf"},
        {"ECF", "./data/pub/dat001.ecf"},
        {"NewsFile", "./data/news.txt"},
        {"DropsFile", "./data/drops.ini"},
        {"ShopsFile", "./data/shops.ini"},
        {"ArenasFile", "./data/arenas.ini"},
        {"FormulasFile", "./data/formulas.ini"},
        {"HomeFile", "./data/home.ini"},
        {"SkillsFile", "./data/skills.ini"},
        {"SpeechFile", "./data/speech.ini"},
        {"MapDir", "./data/maps/"},
        {"Maps", "278"},
        {"QuestDir", "./data/quests/"},
        {"Quests", "0"},
        {"StartMap", "0"},
        {"StartX", "0"},
        {"StartY", "0"},
        {"JailMap", "76"},
        {"JailX", "6"},
        {"JailY", "7"},
        {"MaxShopBuy", "4"},
        {"DropRateMode", "3"},
    };
    return values;
}

// The keys the world import carries or reads to carry something.
const std::set<std::string>& worldKeys()
{
    static const std::set<std::string> table{"EIF",
                                             "ENF",
                                             "ESF",
                                             "ECF",
                                             "AutoSplitPubFiles",
                                             "NewsFile",
                                             "DropsFile",
                                             "ShopsFile",
                                             "ArenasFile",
                                             "FormulasFile",
                                             "HomeFile",
                                             "SkillsFile",
                                             "SpeechFile",
                                             "MapDir",
                                             "Maps",
                                             "QuestDir",
                                             "Quests",
                                             "ServerName",
                                             "Port",
                                             "MaxPlayers",
                                             "MaxConnections",
                                             "StartMap",
                                             "StartX",
                                             "StartY",
                                             "JailMap",
                                             "JailX",
                                             "JailY",
                                             "MaxShopBuy",
                                             "DropRateMode",
                                             "DropRate"};
    return table;
}
// The keys the database import reads (verity-dbtool: the database, the password salt): not this report's to list.
const std::set<std::string>& databaseKeys()
{
    static const std::set<std::string> table{"DBType",         "DBHost",          "DBUser",        "DBPass",
                                             "DBName",         "DBPort",          "PasswordSalt",  "SeoseCompat",
                                             "SeoseCompatKey", "PasswordVersion", "BcryptWorkload"};
    return table;
}

constexpr std::int64_t kMaxBuyAtOnce = 100; // the original bans a player who buys more [code: Packets.cpp AC_BUY]
constexpr std::int64_t kIntMax = 2147483647;
constexpr double kDropTotal = 64000.0; // the original rolls once in 64,000 [code: Npcvalues.cpp GetDrop]
// The files the import writes that hold the source's settings, which only their owner may open.
const char* const kPrivate = "import/server.ini.proposed";
// The server.ini keys the converted world needs, written whatever --write-config says: the map and quest counts.
const std::set<std::string>& alwaysWritten()
{
    static const std::set<std::string> table{"maxmaps", "maxquests"};
    return table;
}

std::string u8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::string genericU8(const fs::path& path)
{
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

std::string nameOf(const fs::path& path)
{
    return u8(path.filename());
}

bool isFile(const fs::path& path)
{
    std::error_code error;
    return fs::is_regular_file(path, error);
}

bool isFolder(const fs::path& path)
{
    std::error_code error;
    return fs::is_directory(path, error);
}

bool endsWith(const std::string& text, const std::string& end)
{
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

bool isMapName(const std::string& name)
{
    return endsWith(Lower(name), ".emf");
}

std::string number(std::int64_t value)
{
    return std::to_string(value);
}

// A chance as the label writes it: its shortest form, and "inf" for a chance past what a double holds.
std::string chanceText(double value)
{
    return std::isinf(value) ? (value > 0 ? "inf" : "-inf") : WriteJson(JsonValue::Real(value));
}

// printf's %.4g, as the detail of a changed drop chance shows its rolls.
std::string fourDigits(double value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.4g", value);
    return buffer;
}

// A whole number of a double toward zero; a value past what 64 bits hold is the nearest that fits.
std::int64_t towardZero(double value)
{
    const double whole = std::trunc(value);
    constexpr double limit = 9223372036854775808.0; // 2^63
    if (!(whole < limit)) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (!(whole >= -limit)) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return static_cast<std::int64_t>(whole);
}

// The nearest whole number, a half to the even one.
std::int64_t nearest(double value)
{
    return towardZero(std::nearbyint(value));
}

// The nearest whole number, a half up (to the larger one).
std::int64_t nearestHalfUp(double value)
{
    const double whole = std::floor(value);
    return towardZero(value - whole >= 0.5 ? whole + 1 : whole);
}

// The trimming EOSERV gives a news line ([E] handlers/Welcome.cpp, util::trim).
std::string trimmed(const std::string& line)
{
    const char* const blanks = " \t\r\n\v\f";
    const std::size_t first = line.find_first_not_of(blanks);
    if (first == std::string::npos) {
        return "";
    }
    return line.substr(first, line.find_last_not_of(blanks) - first + 1);
}

std::string replaceAll(std::string text, const std::string& from, const std::string& to)
{
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// The lines of a text file as the original's TStringList reads them: each ends at CR, LF or CRLF.
std::vector<std::string> iniLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' || text[i] == '\n') {
            lines.push_back(text.substr(start, i - start));
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            start = i + 1;
        }
    }
    if (start < text.size()) {
        lines.push_back(text.substr(start));
    }
    return lines;
}

bool allDigits(const std::string& text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// A key's numeric id; an id of more digits than 64 bits hold is the largest that fits.
std::int64_t idOf(const std::string& digits)
{
    std::int64_t value = 0;
    for (char c : digits) {
        const int digit = c - '0';
        if (value > (std::numeric_limits<std::int64_t>::max() - digit) / 10) {
            return std::numeric_limits<std::int64_t>::max();
        }
        value = value * 10 + digit;
    }
    return value;
}

// The numeric ids an INI file has keys for ("12.name", "12.trade" ...), in file order.
std::vector<std::int64_t> keyedEntries(const EoservSettings& config)
{
    std::vector<std::int64_t> ids;
    std::set<std::int64_t> seen;
    for (const std::string& key : config.Keys()) {
        const std::size_t dot = key.find('.');
        if (dot == std::string::npos) {
            continue;
        }
        const std::string head = key.substr(0, dot);
        if (allDigits(head) && seen.insert(idOf(head)).second) {
            ids.push_back(idOf(head));
        }
    }
    return ids;
}

// The records the game has: a version-0 file's trailing "eof" record is not one ([E] eodata.cpp).
std::int64_t realCount(const Pub& pub)
{
    std::size_t count = pub.records.size();
    if (count != 0 && pub.header.size() > 9 && DecodeField(pub.header.substr(9, 1)) < 1 &&
        pub.NameOf(count - 1) == "eof") {
        --count;
    }
    return static_cast<std::int64_t>(count);
}

} // namespace

const std::string* EoservImport::Home::Field(const std::string& name) const
{
    for (const auto& [key, value] : fields) {
        if (key == name) {
            return &value;
        }
    }
    return nullptr;
}

void EoservImport::Home::Set(const std::string& name, const std::string& value)
{
    for (auto& [key, old] : fields) {
        if (key == name) {
            old = value;
            return;
        }
    }
    fields.emplace_back(name, value);
}

EoservImport::EoservImport(ImportOptions options, Report& report) : options_(std::move(options)), report_(report)
{
    const auto absolute = [](const fs::path& path) {
        fs::path out = fs::absolute(path).lexically_normal();
        if (!out.has_filename() && out.has_relative_path()) {
            out = out.parent_path();
        }
        return out;
    };
    source_ = absolute(options_.source);
    base_ = absolute(options_.base);
}

// -- reading --

void EoservImport::Convert()
{
    EoservSettings& read = config_.emplace(source_);
    try {
        read.Read("config.ini");
    } catch (const ConfigError& error) {
        throw SourceError(u8(source_) + ": no EOSERV settings: " + error.what());
    }
    for (const std::string& file : sourceConfig().Files()) {
        use(source_ / PathFromUtf8(file));
    }
    const bool hasSpeech = sourceConfig().Has("SpeechFile") || isFile(pathOf("SpeechFile"));
    report_.source = JsonValue::Object();
    report_.source.set("kind", JsonValue::String(options_.kind));
    report_.source.set("schema", JsonValue::String(hasSpeech ? "etheos-0.7" : "eoserv-0.7"));
    report_.source.set("engine", JsonValue::String("files"));
    report_.source.set("path", JsonValue::String(u8(source_)));
    if (options_.kind == "eoserv" && hasSpeech) {
        report_.Add("schema_unknown", "the source has etheos's speech.ini: run with --source etheos");
        return;
    }
    if (options_.kind == "etheos" && !hasSpeech) {
        report_.Add("schema_unknown", "the source has no speech.ini (etheos has one): run with --source eoserv");
        return;
    }
    const std::pair<const char*, const char*> pubKeys[] = {
        {"eif", "EIF"}, {"enf", "ENF"}, {"esf", "ESF"}, {"ecf", "ECF"}};
    for (const auto& [name, key] : pubKeys) {
        const fs::path path = pathOf(key);
        try {
            Pub pub = ReadSourcePub(PubKindNamed(name), path);
            for (const fs::path& part : pub.partsRead) {
                use(part);
            }
            pubs_.emplace_back(name, std::move(pub));
        } catch (const FileError& error) {
            report_.Add("source_unreadable", error.what(), {{"file", rel(path)}});
        } catch (const PubError& error) {
            report_.Add("source_unreadable", error.what(), {{"file", rel(path)}});
        }
    }
    if (pubs_.size() < 4) {
        return;
    }
    const Pub& enf = pub("enf");
    for (std::size_t i = 0; i < enf.records.size(); ++i) {
        vendorIds_[static_cast<std::int64_t>(i) + 1] = enf.Field(i, kEnfVendor);
        npcTypes_[static_cast<std::int64_t>(i) + 1] = enf.Field(i, kEnfType);
    }
    convertHomes();
    convertShops();
    convertSkills();
    convertDrops();
    convertPubs();
    convertMaps();
    convertNews();
    convertSpeech();
    convertQuests();
    convertArenas();
    reportNotCarried();
    proposeConfig();
    finish();
}

void EoservImport::finish()
{
    reportBaseMaps();
    JsonValue worldMap = JsonValue::Object();
    worldMap.set("format", JsonValue::Integer(1));
    worldMap.set("source", JsonValue::String(options_.kind));
    worldMap.set("default_home", JsonValue::Integer(0));
    worldMap.set("homes", homesIndex_);
    worldMap.set("quests", questMap_);
    JsonValue& counts = worldMap.set("pub_counts", JsonValue::Object());
    for (const auto& [name, read] : pubs_) {
        counts.set(name, JsonValue::Integer(realCount(read)));
    }
    // json.dumps(indent=2): ASCII, every other character as \uXXXX.
    JsonWriting layout;
    layout.indent = 2;
    files_["import/world-map.json"] = WriteJson(worldMap, layout) + "\n";
    files_["import/server.ini.proposed"] = proposedText();
    report_.source.set("fingerprint", JsonValue::String("sha256:" + fingerprint()));
}

void EoservImport::reportBaseMaps()
{
    std::set<std::string> source;
    for (const auto& [from, to] : copies_) {
        if (to.rfind("maps/", 0) == 0) {
            source.insert(Lower(to.substr(5)));
        }
    }
    std::vector<std::string> gone;
    for (const std::string& name : NamesIn(base_ / "maps")) {
        if (isMapName(name) && source.count(Lower(name)) == 0) {
            gone.push_back(name);
        }
    }
    if (gone.empty()) {
        return;
    }
    std::string shown;
    for (std::size_t i = 0; i < gone.size() && i < 10; ++i) {
        shown += (i == 0 ? "" : ", ") + gone[i];
    }
    if (gone.size() > 10) {
        shown += " and " + number(static_cast<std::int64_t>(gone.size()) - 10) + " more";
    }
    report_.Add("defaulted", number(static_cast<std::int64_t>(gone.size())) +
                                 " of the base folder's maps have no counterpart in the source and are left out of "
                                 "the new folder: " +
                                 shown);
}

// The source's settings, which Convert() reads before anything asks for them.
const EoservSettings& EoservImport::sourceConfig() const
{
    if (!config_) {
        throw std::logic_error("the EOSERV settings are asked for before they are read");
    }
    return *config_;
}

fs::path EoservImport::pathOf(const std::string& key) const
{
    return sourceConfig().PathOf(setting(key));
}

std::string EoservImport::setting(const std::string& key) const
{
    const auto found = defaults().find(key);
    return sourceConfig().Get(key, found == defaults().end() ? std::string() : found->second);
}

std::string EoservImport::readText(const fs::path& path)
{
    return ReadBytes(path);
}

std::string EoservImport::newsLine(const std::string& line) const
{
    return trimmed(line);
}

std::string EoservImport::rel(const fs::path& path) const
{
    return genericU8(path.lexically_normal().lexically_relative(source_));
}

void EoservImport::use(const fs::path& path)
{
    const fs::path normal = path.lexically_normal();
    used_.emplace(rel(normal), normal);
}

std::optional<EoservSettings> EoservImport::ini(const std::string& key)
{
    const fs::path path = pathOf(key);
    if (!isFile(path)) {
        return std::nullopt;
    }
    EoservSettings config(source_);
    config.Read(path.lexically_relative(source_));
    for (const std::string& file : config.Files()) {
        use(source_ / PathFromUtf8(file));
    }
    return config;
}

Pub& EoservImport::pub(const std::string& name)
{
    for (auto& [kind, read] : pubs_) {
        if (kind == name) {
            return read;
        }
    }
    throw std::logic_error("no " + name + " was read");
}

std::int64_t EoservImport::clamp(std::int64_t value, int width, const std::string& what, const IssueValue& file,
                                 const IssueValue& key, std::int64_t low, std::optional<std::int64_t> high)
{
    const std::int64_t top = high ? std::min(*high, FieldMax(width)) : FieldMax(width);
    const std::int64_t used = std::min(std::max(value, low), top);
    if (used != value) {
        report_.Add("value_clamped",
                    what + ": " + number(value) + " does not fit the original's field; " + number(used) + " is used",
                    {{"file", file}, {"key", key}, {"field", what}, {"value", value}, {"used", used}});
    }
    return used;
}

std::string EoservImport::text(const std::string& value, const std::string& what, const IssueValue& file,
                               const std::string& key, std::size_t limit)
{
    if (value.size() <= limit) {
        return value;
    }
    report_.Add("text_truncated",
                what + ": " + number(static_cast<std::int64_t>(value.size())) + " characters, the original holds " +
                    number(static_cast<std::int64_t>(limit)),
                {{"file", file}, {"key", ShownText(key)}, {"field", what}});
    return value.substr(0, limit);
}

std::string EoservImport::serverName() const
{
    return options_.kind == "eoserv" ? "EOSERV" : options_.kind == "etheos" ? "etheos" : "REOSERV";
}

void EoservImport::propose(const std::string& key, const std::string& value)
{
    for (auto& [name, old] : proposed_) {
        if (name == key) {
            old = value;
            return;
        }
    }
    proposed_.emplace_back(key, value);
}

bool EoservImport::proposed(const std::string& key) const
{
    return std::any_of(proposed_.begin(), proposed_.end(), [&](const auto& entry) { return entry.first == key; });
}

// -- vendors --

// Version 1 files name NPC ids: the vendor id the original finds that NPC's record by. An NPC with vendor 0, or with
// one another NPC of the file already took, gets the next free vendor id (in the converted ENF too), reported as
// vendor_id_assigned.
std::int64_t EoservImport::vendorFor(std::int64_t npc, std::int64_t wantedType, const IssueValue& file,
                                     std::map<std::int64_t, std::int64_t>& taken)
{
    const auto found = vendorIds_.find(npc);
    if (found == vendorIds_.end()) {
        report_.Add("defaulted", "NPC " + number(npc) + " is not in the ENF; EOSERV uses no entry for it either",
                    {{"file", file}, {"key", number(npc)}});
        return 0;
    }
    const std::int64_t vendor = found->second;
    const auto owner = taken.find(vendor);
    if (vendor >= 1 && (owner == taken.end() || owner->second == npc)) {
        taken[vendor] = npc;
        return vendor;
    }
    std::int64_t highest = 1;
    for (const auto& [id, value] : vendorIds_) {
        const auto type = npcTypes_.find(id);
        if (type != npcTypes_.end() && type->second == wantedType) {
            highest = std::max(highest, value);
        }
    }
    for (const auto& entry : taken) {
        highest = std::max(highest, entry.first);
    }
    const std::int64_t assigned = highest + 1;
    pub("enf").SetField(static_cast<std::size_t>(npc - 1), kEnfVendor, assigned);
    vendorIds_[npc] = assigned;
    taken[assigned] = npc;
    report_.Add("vendor_id_assigned",
                "NPC " + number(npc) + " had vendor id " + number(vendor) + "; it is given " + number(assigned),
                {{"file", file}, {"npc", npc}, {"vendor", assigned}});
    return assigned;
}

// -- shops, skill masters --

void EoservImport::convertShops()
{
    const std::string shopsFile = std::string("pub/") + kShopsFile;
    std::optional<EoservSettings> config = ini("ShopsFile");
    if (!config) {
        files_[shopsFile] = WriteShops({});
        return;
    }
    const IssueValue file = config->Files()[0];
    const std::int64_t version = ToInt(config->Get("Version", "0"));
    const std::int64_t maxBuy = ToInt(setting("MaxShopBuy"));
    const std::string maxBuyFile = sourceConfig().Where("MaxShopBuy");
    const std::int64_t maxAmount =
        clamp(maxBuy, 1, "MaxShopBuy", maxBuyFile.empty() ? "config.ini" : maxBuyFile, "MaxShopBuy", 0, kMaxBuyAtOnce);
    std::map<std::int64_t, Shop> shops;
    std::map<std::int64_t, std::int64_t> taken;
    for (const std::int64_t id : keyedEntries(*config)) {
        report_.Count("shops", 1);
        const std::int64_t vendor = version >= 2 ? id : vendorFor(id, kNpcShop, file, taken);
        if (vendor < 1 || vendor > FieldMax(2)) {
            report_.Count("shops", 0, 0, 1);
            continue;
        }
        const std::string key = number(id);
        Shop shop;
        shop.vendor = vendor;
        shop.name = text(config->Get(key + ".name", ""), "name", file, key + ".name");
        std::vector<std::string> trade = Explode(',', config->Get(key + ".trade", ""));
        std::vector<std::string> craft = Explode(',', config->Get(key + ".craft", ""));
        if ((trade.size() > 1 && trade.size() % 3 != 0) || (craft.size() > 1 && craft.size() % 9 != 0)) {
            report_.Add("field_dropped",
                        "the trade or craft list is not whole, so EOSERV skips this shop's lists, and so does the "
                        "import: the shop sells and crafts nothing",
                        {{"file", file}, {"key", key}});
            trade.clear();
            craft.clear();
        }
        const IssueValue tradeKey = key + ".trade";
        for (std::size_t i = 0; trade.size() > 1 && i < trade.size(); i += 3) {
            shop.trades.push_back(Trade{clamp(ToInt(trade[i]), 2, "item", file, tradeKey),
                                        clamp(ToInt(trade[i + 1]), 3, "buy price", file, tradeKey),
                                        clamp(ToInt(trade[i + 2]), 3, "sell price", file, tradeKey), maxAmount});
        }
        const IssueValue craftKey = key + ".craft";
        for (std::size_t i = 0; craft.size() > 1 && i < craft.size(); i += 9) {
            Craft made;
            for (std::size_t n = 0; n < 4; ++n) {
                made.ingredients[n].first = clamp(ToInt(craft[i + 1 + 2 * n]), 2, "ingredient", file, craftKey);
                made.ingredients[n].second = clamp(ToInt(craft[i + 2 + 2 * n]), 1, "ingredient amount", file, craftKey);
            }
            made.item = clamp(ToInt(craft[i]), 2, "item", file, craftKey);
            shop.crafts.push_back(made);
        }
        const std::size_t maxTrades = static_cast<std::size_t>(FieldMax(2));
        const std::size_t maxCrafts = static_cast<std::size_t>(FieldMax(1));
        if (shop.trades.size() > maxTrades || shop.crafts.size() > maxCrafts) {
            report_.Add("value_clamped", "more trades or crafts than the original's counts hold",
                        {{"file", file},
                         {"key", key},
                         {"field", "trades"},
                         {"value", shop.trades.size()},
                         {"used", std::min(shop.trades.size(), maxTrades)}});
            shop.trades.resize(std::min(shop.trades.size(), maxTrades));
            shop.crafts.resize(std::min(shop.crafts.size(), maxCrafts));
        }
        shops[vendor] = std::move(shop);
        report_.Count("shops", 0, 1);
    }
    files_[shopsFile] = WriteShops(byIndex(shops, WriteShops));
}

void EoservImport::convertSkills()
{
    const std::string mastersFile = std::string("pub/") + kMastersFile;
    std::optional<EoservSettings> config = ini("SkillsFile");
    if (!config) {
        files_[mastersFile] = WriteMasters({});
        return;
    }
    const IssueValue file = config->Files()[0];
    const std::int64_t version = ToInt(config->Get("Version", "0"));
    std::map<std::int64_t, Master> masters;
    std::map<std::int64_t, std::int64_t> taken;
    for (const std::int64_t id : keyedEntries(*config)) {
        report_.Count("skills", 1);
        const std::int64_t vendor = version >= 2 ? id : vendorFor(id, kNpcSkills, file, taken);
        if (vendor < 1 || vendor > FieldMax(2)) {
            report_.Count("skills", 0, 0, 1);
            continue;
        }
        const std::string key = number(id);
        Master master;
        master.vendor = vendor;
        master.name = text(config->Get(key + ".name", ""), "name", file, key + ".name");
        std::vector<std::string> learn = Explode(',', config->Get(key + ".learn", ""));
        if (learn.size() > 1 && learn.size() % 14 != 0) {
            report_.Add("field_dropped",
                        "the learn list is not whole, so EOSERV skips it, and so does the import: this skill master "
                        "teaches nothing",
                        {{"file", file}, {"key", key}});
            learn.clear();
        }
        const IssueValue where = key + ".learn";
        for (std::size_t i = 0; learn.size() > 1 && i < learn.size(); i += 14) {
            std::array<std::int64_t, 14> v{};
            for (std::size_t n = 0; n < 14; ++n) {
                v[n] = ToInt(learn[i + n]);
            }
            Skill skill;
            skill.spell = clamp(v[0], 2, "spell", file, where);
            skill.levelReq = clamp(v[2], 1, "level", file, where);
            skill.classReq = clamp(v[3], 1, "class", file, where);
            skill.price = clamp(v[1], 4, "cost", file, where, 0, kIntMax);
            for (std::size_t n = 0; n < 4; ++n) {
                skill.spellReqs[n] = clamp(v[4 + n], 2, "spell required", file, where);
            }
            for (std::size_t n = 0; n < 6; ++n) {
                skill.statReqs[n] = clamp(v[8 + n], 2, "stat required", file, where);
            }
            master.skills.push_back(skill);
        }
        masters[vendor] = std::move(master);
        report_.Count("skills", 0, 1);
    }
    files_[mastersFile] = WriteMasters(byIndex(masters, WriteMasters));
}

// -- drops --

void EoservImport::convertDrops()
{
    std::optional<EoservSettings> config = ini("DropsFile");
    DropTable drops;
    const std::int64_t mode = ToInt(setting("DropRateMode"));
    const IssueValue file = config ? IssueValue(config->Files()[0]) : IssueValue();
    std::int64_t scaled = 0; // npcs whose chances sum over 100%
    for (const auto& [npc, vendor] : vendorIds_) {
        const std::optional<std::string> value = config ? config->Get(number(npc)) : std::nullopt;
        if (!value) {
            continue;
        }
        report_.Count("drops", 1);
        const std::vector<std::string> parts = Explode(',', *value);
        if (parts.size() <= 1) {
            continue;
        }
        if (parts.size() % 4 != 0) {
            report_.Add("field_dropped",
                        "the drop list is not whole, so EOSERV skips it, and so does the import: this NPC drops "
                        "nothing",
                        {{"file", file}, {"key", number(npc)}, {"lost", ShownText(*value)}});
            report_.Count("drops", 0, 0, 1);
            continue;
        }
        const IssueValue where = number(npc);
        std::vector<DropRow> rows;
        double sum = 0.0;
        for (std::size_t i = 0; i < parts.size(); i += 4) {
            DropRow row{};
            row.item = clamp(ToInt(parts[i]), 2, "item", file, where);
            row.low = clamp(ToInt(parts[i + 1]), 3, "min amount", file, where);
            row.high = clamp(ToInt(parts[i + 2]), 3, "max amount", file, where);
            row.chance = std::max(TdParse(parts[i + 3]), 0.0);
            sum += row.chance;
            rows.push_back(row);
        }
        scaled += sum > 100.001 ? 1 : 0;
        DropsOf(drops, npc) = dropRates(npc, rows, mode, file);
        report_.Count("drops", 0, 1);
    }
    const std::string modeFile = sourceConfig().Where("DropRateMode");
    const IssueValue modeWhere = modeFile.empty() ? IssueValue() : IssueValue(modeFile);
    if ((mode == 1 || mode == 2) && !drops.empty()) {
        report_.Add("drop_odds_changed",
                    "DropRateMode " + number(mode) +
                        ": EOSERV rolled each drop separately, so a kill could drop several items; the original "
                        "picks at most one drop per kill, so an npc's items now share one roll: each keeps its "
                        "chance while they add up to 100% or less, and over 100% each is scaled down in proportion",
                    {{"file", modeWhere}, {"key", "DropRateMode"}});
    } else if (!drops.empty()) {
        // Mode 3 is the original's own roll: once, at most one drop, in proportion. Said once, so the report names
        // the mode it kept.
        const std::string how = scaled != 0 ? "chances over 100% scaled in proportion for " + number(scaled) + " npc(s)"
                                            : std::string("no npc's chances sum over 100%, so no scaling was needed");
        report_.Add("drop_odds_kept",
                    "DropRateMode " + number(mode) +
                        ": EOSERV's odds kept (one roll, at most one drop per kill, as the original rolls); " + how,
                    {{"file", modeWhere}, {"key", "DropRateMode"}});
    }
    files_[std::string("pub/") + kDropsFile] = WriteDrops(drops);
}

// An npc's drops (item, min, max, chance in %) as the original's records. As DropRateMode 3 rolls them
// ([E] npc.cpp): one roll over max(100, the sum), each drop a share in proportion; a drop whose amount rolls 0
// ([E] util::rand(min, max)) gives nothing (abort_drop). The sum is EOSERV's: each chance added in turn.
std::vector<Drop> EoservImport::dropRates(std::int64_t npc, const std::vector<DropRow>& rows, std::int64_t mode,
                                          const IssueValue& file)
{
    double total = 0.0;
    for (const DropRow& row : rows) {
        total += row.chance;
    }
    // EOSERV scales only a sum over 100.001% (npc_data.cpp LoadShopDrop); below that the roll is out of 100. Modes 1
    // and 2 roll each drop on its own, which the original cannot: their chances get mode 3's odds, and convertDrops
    // reports that once for the whole file, not per drop.
    const double scale = kDropTotal / (total > 100.001 ? total : 100.0);
    std::vector<Drop> drops;
    std::vector<double> quotas;
    std::vector<std::string> labels;
    for (const DropRow& row : rows) {
        drops.push_back(Drop{row.item, row.low, row.high, 0});
        quotas.push_back(row.chance * scale * AmountShare(row.low, row.high));
        labels.push_back(chanceText(row.chance) + "%");
    }
    return originalDrops(npc, std::move(drops), quotas, labels, file, mode != 1 && mode != 2);
}

// The original's records for drops whose exact chances, in 64,000, are `quotas` (EOSERV_IMPORT.md 13). The original
// rolls 0 to 63,999 once and gives the first drop whose running sum of rates reaches the roll (sum >= roll), and
// nothing when that drop's min amount is 0 [code: Npcvalues.cpp GetDrop]: so the first drop also takes roll 0 (its
// rate + 1 rolls), a min of 0 becomes 1 (its share of rolling 0 is in the quota), and a drop that can never come is
// left out. The rates are rounded by largest remainder; a chance moved by more than 1% (relative) is drop_odds_changed
// when `report`.
std::vector<Drop> EoservImport::originalDrops(std::int64_t npc, std::vector<Drop> drops,
                                              const std::vector<double>& quotas, const std::vector<std::string>& labels,
                                              const IssueValue& file, bool report)
{
    std::vector<Drop> kept;
    std::vector<double> keptQuotas;
    std::vector<std::string> keptLabels;
    for (std::size_t i = 0; i < drops.size(); ++i) {
        Drop drop = drops[i];
        if (quotas[i] <= 0) {
            report_.Add("defaulted",
                        "npc " + number(npc) + " item " + number(drop.item) + " (" + labels[i] +
                            ") never drops in the source; it is left out",
                        {{"file", file}, {"key", number(npc)}});
            continue;
        }
        drop.minAmount = std::max<std::int64_t>(drop.minAmount, 1);
        drop.maxAmount = std::max(drop.maxAmount, drop.minAmount);
        kept.push_back(drop);
        keptQuotas.push_back(quotas[i]);
        keptLabels.push_back(labels[i]);
    }
    std::vector<std::int64_t> rates = ShareOut(keptQuotas);
    if (!rates.empty()) {
        rates[0] -= 1;
    }
    for (std::size_t i = 0; i < kept.size(); ++i) {
        const std::int64_t rolls = rates[i] + (i == 0 ? 1 : 0);
        const double quota = keptQuotas[i];
        if (report && std::abs(static_cast<double>(rolls) - quota) / quota > 0.01) {
            report_.Add("drop_odds_changed",
                        "npc " + number(npc) + " item " + number(kept[i].item) + ": " + keptLabels[i] + " is " +
                            fourDigits(quota) + " rolls in 64,000; the original's rate gives " + number(rolls) +
                            ", more than 1% off",
                        {{"file", file}, {"key", number(npc)}, {"value", keptLabels[i]}, {"used", rolls}});
        }
        kept[i].rate = clamp(rates[i], 2, "drop rate", file, number(npc));
    }
    return kept;
}

// -- homes and inns --

void EoservImport::convertHomes()
{
    std::optional<EoservSettings> config = ini("HomeFile");
    const IssueValue file = config ? IssueValue(config->Files()[0]) : IssueValue();
    const std::int64_t version = config ? ToInt(config->Get("Version", "0")) : 0;
    std::vector<Home> homes; // in file order
    const auto findHome = [&](const std::string& id) -> Home* {
        for (Home& home : homes) {
            if (home.id == id) {
                return &home;
            }
        }
        return nullptr;
    };
    const auto touch = [&](const std::string& id) -> Home& {
        if (Home* home = findHome(id)) {
            return *home;
        }
        homes.push_back(Home{id, {}});
        return homes.back();
    };
    std::vector<std::pair<std::int64_t, std::string>> tiers; // (level, home id), in file order
    std::vector<std::pair<std::string, std::string>> races;
    if (config) {
        for (const std::string& key : config->Keys()) {
            const std::string value = *config->Get(key);
            const std::vector<std::string> parts = Explode('.', key);
            if (parts.size() < 2) {
                continue;
            }
            if (parts[0] == "level") {
                tiers.emplace_back(ToInt(parts[1]), value);
                touch(value);
                continue;
            }
            if (parts[0] == "race" && options_.kind == "etheos") {
                races.emplace_back(parts[1], value);
                touch(value);
                continue;
            }
            touch(parts[0]).Set(parts[1], value);
        }
    }
    if (!races.empty()) {
        std::vector<std::string> lost;
        lost.reserve(races.size());
        for (const auto& [race, home] : races) {
            std::string line = "race.";
            line.append(race).append(" = ").append(home);
            lost.push_back(ShownText(line));
        }
        report_.Add("race_spawns_not_carried",
                    number(static_cast<std::int64_t>(races.size())) +
                        " race spawn line(s): an inn has one spawn and one alternate by level",
                    {{"file", file}, {"lost", TextList(lost)}});
    }
    for (std::size_t i = 0; i < homes.size(); ++i) {
        report_.Count("homes", 1);
    }

    const auto place = [&](const std::string& id, const std::string& field) -> std::optional<Place> {
        const Home* home = findHome(id);
        const std::string* value = home ? home->Field(field) : nullptr;
        if (value == nullptr) {
            return std::nullopt;
        }
        const std::vector<std::string> loc = Explode(',', *value);
        const IssueValue where = ShownText(id + "." + field);
        Place at;
        at.map = clamp(ToInt(loc[0]), 2, "map", file, where);
        at.x = clamp(loc.size() >= 2 ? ToInt(loc[1]) : 0, 1, "x", file, where);
        at.y = clamp(loc.size() >= 3 ? ToInt(loc[2]) : 0, 1, "y", file, where);
        return at;
    };
    const auto location = [&](const std::string& id) {
        return place(id, "location").value_or(Place{1, 0, 0}); // EOSERV's Home(): map 1, 0, 0
    };

    // The default spawn (a character with no home): EOSERV takes the home of the highest level tier at or below the
    // character's level, from homes with no tier (level -1) when no tier is low enough (World::GetHome).
    std::stable_sort(tiers.begin(), tiers.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::set<std::string> seen;
    std::vector<std::pair<std::int64_t, std::string>> chain;
    for (const auto& tier : tiers) {
        if (seen.insert(tier.second).second) {
            chain.push_back(tier);
        }
    }
    std::vector<std::string> untiered;
    for (const Home& home : homes) {
        if (seen.count(home.id) == 0) {
            untiered.push_back(home.id);
        }
    }
    std::optional<std::string> defaultId;
    std::optional<std::pair<std::int64_t, std::string>> alternate;
    std::vector<std::pair<std::int64_t, std::string>> lostTiers;
    if (!chain.empty() && (chain[0].first <= 0 || untiered.empty())) {
        defaultId = chain[0].second;
        if (chain.size() > 1) {
            alternate = chain[1];
        }
        lostTiers.assign(chain.begin() + std::min<std::ptrdiff_t>(2, static_cast<std::ptrdiff_t>(chain.size())),
                         chain.end());
    } else if (!chain.empty()) {
        defaultId = untiered[0];
        alternate = chain[0];
        lostTiers.assign(chain.begin() + 1, chain.end());
        report_.Add("defaulted",
                    "the lowest level tier is level " + number(chain[0].first) +
                        "; below it EOSERV uses a home with no tier, and " + ShownText(*defaultId) + " is taken",
                    {{"file", file}});
    } else if (!homes.empty()) {
        defaultId = homes[0].id;
        report_.Add("defaulted",
                    "no level tier: EOSERV picks any home for a character with none; " + ShownText(*defaultId) +
                        " is taken",
                    {{"file", file}});
    } else {
        report_.Add("defaulted", "no home: the default inn spawns on map 1 at 0, 0, as EOSERV does", {{"file", file}});
    }
    if (!lostTiers.empty()) {
        std::vector<std::string> lost;
        lost.reserve(lostTiers.size());
        for (const auto& [level, home] : lostTiers) {
            std::string line = "level.";
            line.append(number(level)).append(" = ").append(home);
            lost.push_back(ShownText(line));
        }
        report_.Add("level_tiers_not_carried",
                    number(static_cast<std::int64_t>(lostTiers.size())) +
                        " level tier(s) past the first two: an inn has one spawn and one alternate by level",
                    {{"file", file}, {"lost", TextList(lost)}});
    }

    // Each inn's record: the innkeeper's vendor id - 1.
    std::map<std::int64_t, std::string> taken;                 // vendor -> home id
    std::vector<std::pair<std::string, std::int64_t>> indexOf; // home id -> record, in the order given
    const auto indexed = [&](const std::string& id) {
        return std::any_of(indexOf.begin(), indexOf.end(), [&](const auto& entry) { return entry.first == id; });
    };
    for (const Home& home : homes) {
        const std::string* keeper = home.Field("innkeeper");
        if (keeper == nullptr || ToInt(*keeper) < 1) {
            continue;
        }
        std::int64_t vendor = 0;
        if (version >= 2) {
            vendor = ToInt(*keeper);
        } else {
            std::map<std::int64_t, std::int64_t> fresh;
            vendor = vendorFor(ToInt(*keeper), kNpcInn, file, fresh);
        }
        if (vendor < 1 || vendor > FieldMax(2)) {
            continue;
        }
        const std::string shown = ShownText(home.id);
        if (taken.count(vendor) != 0) {
            std::string message = shown;
            message.append(" and ").append(ShownText(taken[vendor])).append(" both name vendor ");
            message.append(number(vendor)).append(" as innkeeper; ").append(shown).append(" keeps no innkeeper");
            report_.Add("inn_index_conflict", message, {{"file", file}, {"key", shown + ".innkeeper"}});
            continue;
        }
        if (vendor == 1 && home.id != defaultId) {
            std::string message = shown;
            message.append("'s innkeeper has vendor id 1, whose inn is the default inn (record 0); ");
            message.append(shown).append(" keeps no innkeeper");
            report_.Add("inn_index_conflict", message, {{"file", file}, {"key", shown + ".innkeeper"}});
            continue;
        }
        taken[vendor] = home.id;
        indexOf.emplace_back(home.id, vendor - 1);
    }
    std::int64_t after = 1;
    for (const auto& [id, index] : indexOf) {
        after = std::max(after, index + 1);
    }
    for (const auto& [npc, vendor] : vendorIds_) {
        const auto type = npcTypes_.find(npc);
        if (type != npcTypes_.end() && type->second == kNpcInn) {
            after = std::max(after, vendor);
        }
    }
    for (const Home& home : homes) {
        if (home.id == defaultId && !indexed(home.id)) {
            indexOf.emplace_back(home.id, 0);
        } else if (!indexed(home.id)) {
            indexOf.emplace_back(home.id, after);
            ++after;
        }
    }
    const Place defaultSpawn = defaultId && !defaultId->empty() ? location(*defaultId) : Place{1, 0, 0};
    std::set<std::string> keepers;
    for (const auto& [vendor, id] : taken) {
        keepers.insert(id);
    }
    std::map<std::int64_t, Inn> records;
    for (const auto& [id, index] : indexOf) {
        const Home& home = *findHome(id);
        const std::string* name = home.Field("name");
        Inn inn;
        inn.vendor = keepers.count(id) != 0 ? index + 1 : 0;
        inn.name = text(name != nullptr ? *name : id, "name", file, id + ".name");
        inn.spawn = location(id);
        const std::optional<Place> sleep = place(id, "sleep");
        inn.sleep = sleep ? *sleep : location(id);
        for (std::size_t n = 0; n < 3; ++n) {
            const std::string question = "question" + number(static_cast<std::int64_t>(n) + 1);
            const std::string answer = "answer" + number(static_cast<std::int64_t>(n) + 1);
            std::string questionKey = id;
            questionKey.append(".").append(question);
            std::string answerKey = id;
            answerKey.append(".").append(answer);
            const std::string* q = home.Field(question);
            inn.questions[n] = text(q != nullptr ? *q : "", "question", file, questionKey);
            const std::string* a = home.Field(answer);
            inn.answers[n] = text(a != nullptr ? *a : "", "answer", file, answerKey);
        }
        records[index] = std::move(inn);
        report_.Count("homes", 0, 1);
    }
    if (records.count(0) == 0) {
        std::string name;
        if (defaultId && !defaultId->empty()) {
            const Home* home = findHome(*defaultId);
            const std::string* field = home != nullptr ? home->Field("name") : nullptr;
            name = field != nullptr ? *field : *defaultId;
        }
        Inn inn;
        inn.name = text(name, "name", file, (defaultId ? *defaultId : std::string("None")) + ".name");
        inn.spawn = defaultSpawn;
        inn.sleep = defaultSpawn;
        records[0] = std::move(inn);
    }
    if (alternate) {
        const auto& [level, altId] = *alternate;
        records[0].alternateLevel = clamp(level, 1, "level", file, "level." + number(level), 1);
        records[0].alternate = location(altId);
    }
    const std::int64_t top = records.rbegin()->first;
    std::vector<Inn> inns;
    for (std::int64_t i = 0; i <= top; ++i) {
        const auto found = records.find(i);
        if (found != records.end()) {
            inns.push_back(found->second);
        } else {
            Inn empty;
            empty.vendor = i + 1;
            empty.spawn = defaultSpawn;
            inns.push_back(empty);
        }
    }
    files_[std::string("pub/") + kInnsFile] = WriteInns(inns);
    homesIndex_ = JsonValue::Object();
    for (const auto& [id, index] : indexOf) {
        homesIndex_.set(ShownText(id), JsonValue::Integer(index));
    }
}

// -- pubs, maps, news, quests --

void EoservImport::convertPubs()
{
    for (const auto& [name, read] : pubs_) {
        report_.Count(name, static_cast<std::int64_t>(read.records.size()));
        int index = 0;
        for (const std::string& data : SplitPub(read)) {
            const std::string part = read.kind->PartName(++index);
            files_["pub/" + part] = data;
            if (data.size() - kPubHeader > kPubSendLimit) {
                report_.Add("part_too_large_to_send",
                            std::to_string(data.size() - kPubHeader) +
                                " bytes of records; a client that lacks it cannot be sent it (the site's own copy "
                                "still works)",
                            {{"file", part}});
            }
        }
        report_.Count(name, 0, static_cast<std::int64_t>(read.records.size()));
    }
}

void EoservImport::convertMaps()
{
    const fs::path folder = pathOf("MapDir");
    // EOSERV makes a Map for every id up to Maps (world.cpp:424-430), so a huge value is a typo it cannot start with.
    // The original's map ids end where the REOSERV path's do: five digits in the file's name, two bytes on the wire.
    const std::int64_t given = ToInt(setting("Maps"));
    const std::string file = sourceConfig().Where("Maps");
    const std::int64_t count = clamp(given, 2, "Maps", file.empty() ? "config.ini" : file, "Maps",
                                     std::min<std::int64_t>(given, 0), kLastMapId);
    mapCount_ = std::max<std::int64_t>(count, 0);
    for (std::int64_t id = 1; id <= count; ++id) {
        char name[32];
        std::snprintf(name, sizeof name, "%05lld.emf", static_cast<long long>(id));
        const fs::path path = folder / name;
        report_.Count("maps", 1);
        if (!isFile(path)) {
            report_.Add("source_missing",
                        "Maps = " + number(count) + ", but the source has no map " + number(id) +
                            ": it is empty in the new world",
                        {{"file", rel(path)}, {"key", number(id)}});
            report_.Count("maps", 0, 0, 1);
            continue;
        }
        use(path);
        copies_.emplace_back(path, std::string("maps/") + name);
        report_.Count("maps", 0, 1);
    }
}

void EoservImport::convertNews()
{
    const fs::path path = pathOf("NewsFile");
    const IssueValue file = rel(path);
    if (!isFile(path)) {
        report_.Add("defaulted", "no news file: the base folder's config/news.ini is kept", {{"file", file}});
        return;
    }
    use(path);
    const std::string raw = replaceAll(readText(path), "\r\n", "\n");
    // EOSERV sends nine lines: the first as the welcome message, the next eight as news ([E] handlers/Welcome.cpp),
    // each trimmed and padded to two characters. The original sends server.ini's joinmessage in that first place
    // (read in Settings.cpp LoadConfig: ReadIniString("joinmessage", ...); sent in Packets.cpp's Welcome enter-game
    // reply before news_control's 8 lines), and news.ini's first eight lines, after dropping lines of one character
    // or less and lines that start with # (Newscontrol). Only what the original cannot hold is changed: a line it
    // would drop is padded or starts with a space, and a carriage return (a line break to its TStringList) is a
    // space.
    std::vector<std::string> lines = Explode('\n', raw);
    if (endsWith(raw, "\n")) {
        lines.pop_back();
    }
    if (lines.size() > 9) {
        lines.resize(9);
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        lines[i] = newsLine(lines[i]);
        if (lines[i].find('\r') != std::string::npos) {
            report_.Add("defaulted",
                        "news line " + number(static_cast<std::int64_t>(i) + 1) +
                            " holds a carriage return, which would split it in the original; it is a space",
                        {{"file", file}});
            std::replace(lines[i].begin(), lines[i].end(), '\r', ' ');
        }
    }
    if (!lines.empty() && lines[0].find_first_not_of(" =") == std::string::npos) {
        // ReadIniString skips the spaces and = after the key's =, and keeps the old value for an empty one.
        report_.Add("defaulted",
                    "the welcome line is empty, which server.ini cannot hold: the base's joinmessage stays",
                    {{"file", file}});
    } else if (!lines.empty()) {
        propose("joinmessage", lines[0]);
    }
    std::vector<std::string> news;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        std::string line = lines[i];
        if (line.size() < 2) {
            line.resize(2, ' ');
        }
        if (line[0] == '#') {
            report_.Add("defaulted",
                        "a news line starting with # would be dropped by the original; it starts with a "
                        "space",
                        {{"file", file}});
            line.insert(0, 1, ' ');
        }
        news.push_back(line);
    }
    std::string written;
    for (const std::string& line : news) {
        written += line + "\r\n";
    }
    files_["config/news.ini"] = written;
    // The welcome line goes to server.ini's joinmessage, the rest to news.ini: counted apart.
    if (!lines.empty()) {
        const bool welcome = proposed("joinmessage");
        report_.Count("welcome", 1, welcome ? 1 : 0, welcome ? 0 : 1);
    }
    report_.Count("news", static_cast<std::int64_t>(news.size()), static_cast<std::int64_t>(news.size()));
}

// etheos's speech.ini as pub/ttd001.etf. etheos tries every `frequency` seconds and speaks when rand(0, 1) <= chance
// ([T] src/npc.cpp, npc_data.cpp); the original's talk timing is fixed and it speaks when rate > random(100), so
// rate = the chance in whole percent [code: Npcvalues.cpp RollTalk]. The phrases are id.speech.1, .2 ... up to the
// first missing one, as etheos reads them.
void EoservImport::convertSpeech()
{
    if (options_.kind != "etheos") {
        return;
    }
    std::optional<EoservSettings> config = ini("SpeechFile");
    if (!config) {
        return;
    }
    const IssueValue file = config->Files()[0];
    std::vector<Talk> talk;
    std::vector<std::string> frequencies;
    const std::int64_t npcCount = static_cast<std::int64_t>(pub("enf").records.size());
    std::vector<std::int64_t> ids = keyedEntries(*config);
    std::sort(ids.begin(), ids.end());
    for (const std::int64_t npc : ids) {
        report_.Count("speech", 1);
        const std::string key = number(npc);
        if (const std::optional<std::string> frequency = config->Get(key + ".frequency")) {
            frequencies.push_back(ShownText(key + ".frequency = " + *frequency));
        }
        std::vector<std::string> phrases;
        for (;;) {
            const std::string phraseKey = key + ".speech." + number(static_cast<std::int64_t>(phrases.size()) + 1);
            const std::optional<std::string> phrase = config->Get(phraseKey);
            if (!phrase) {
                break;
            }
            phrases.push_back(text(*phrase, "phrase", file, phraseKey));
        }
        if (phrases.empty()) {
            report_.Count("speech", 0, 0, 1);
            continue;
        }
        if (npc < 1 || npc > npcCount) {
            report_.Add("defaulted", "NPC " + key + " is not in the ENF; etheos has no such NPC to speak either",
                        {{"file", file}, {"key", key}});
            report_.Count("speech", 0, 0, 1);
            continue;
        }
        const double chance = TdParse(config->Get(key + ".chance", "0"));
        // etheos speaks with probability `chance` itself: it never rounds it. The original's rate r speaks with
        // probability exactly r% (random(100) is 0 to 99, and it speaks when rate > roll), and its file holds whole
        // percent. So the closest odds are the nearest whole percent. An exact half is equally far from both
        // neighbours; etheos speaks on a roll equal to its chance (rand <= chance), so the tie goes to the larger
        // rate, where that roll still speaks.
        const std::int64_t rate = clamp(nearestHalfUp(chance * 100), 1, "speech chance", file, key + ".chance", 0, 100);
        const std::size_t maxPhrases = static_cast<std::size_t>(FieldMax(1));
        if (phrases.size() > maxPhrases) {
            report_.Add("value_clamped",
                        number(static_cast<std::int64_t>(phrases.size())) + " phrases; the original holds " +
                            number(FieldMax(1)),
                        {{"file", file},
                         {"key", key + ".speech"},
                         {"field", "phrases"},
                         {"value", phrases.size()},
                         {"used", FieldMax(1)}});
            phrases.resize(maxPhrases);
        }
        talk.push_back(Talk{npc, rate, phrases});
        report_.Count("speech", 0, 1);
    }
    if (!frequencies.empty()) {
        report_.Add("speech_frequency_not_carried",
                    number(static_cast<std::int64_t>(frequencies.size())) +
                        " NPC speech frequency setting(s): the original's talk timing is fixed",
                    {{"file", file}, {"lost", TextList(frequencies)}});
    }
    files_[std::string("pub/") + kTalkFile] = WriteTalk(talk);
}

// EOSERV opens quests/NNNNN.eqf for quests 0 to the highest of Quests and the quest NPCs' vendor ids ([E] world.cpp),
// so a file named otherwise is never read.
EoservImport::QuestFiles EoservImport::questFiles(const fs::path& folder) const
{
    QuestFiles out;
    for (const std::string& name : NamesIn(folder)) {
        if (!endsWith(Lower(name), ".eqf")) {
            continue;
        }
        if (name.size() == 9 && allDigits(name.substr(0, 5)) && Lower(name.substr(5)) == ".eqf") {
            out.loaded.emplace_back(idOf(name.substr(0, 5)), name);
        } else {
            out.ignored.emplace_back(name, serverName() + " loads only quests named NNNNN.eqf");
        }
    }
    return out;
}

// Each source quest translated into the original's language, or left out with the reason.
void EoservImport::convertQuests()
{
    const fs::path folder = pathOf("QuestDir");
    if (!isFolder(folder)) {
        return;
    }
    const auto [loaded, ignored] = questFiles(folder);
    for (const auto& [name, why] : ignored) {
        const fs::path path = folder / PathFromUtf8(name);
        use(path);
        copies_.emplace_back(path, "quests-source/" + name);
        report_.Count("quests", 1, 0, 1);
        report_.Quest("untranslatable");
        report_.Add("quest_not_carried", why + "; copied to quests-source/", {{"file", rel(path)}});
    }
    std::set<std::int64_t> vendors;
    for (const auto& [npc, vendor] : vendorIds_) {
        const auto type = npcTypes_.find(npc);
        if (type != npcTypes_.end() && type->second == kNpcQuest && vendor >= 1) {
            vendors.insert(vendor);
        }
    }
    for (const auto& [id, name] : loaded) {
        const fs::path path = folder / PathFromUtf8(name);
        use(path);
        report_.Count("quests", 1);
        if (options_.quests == "skip") {
            copies_.emplace_back(path, "quests-source/" + name);
            report_.Count("quests", 0, 0, 1);
            report_.Quest("skipped");
            report_.Add("quest_not_carried", "not translated (--quests skip); copied to quests-source/",
                        {{"file", rel(path)}, {"key", number(id)}});
            continue;
        }
        const TranslatedQuest result = TranslateQuest(readText(path), id, options_.kind, vendors, mapCount_);
        report_.Quest(result.cls);
        if (result.cls == "untranslatable") {
            copies_.emplace_back(path, "quests-source/" + name);
            report_.Count("quests", 0, 0, 1);
            report_.Add("quest_not_carried", ShownText(result.reason) + "; copied to quests-source/",
                        {{"file", rel(path)}, {"key", number(id)}});
            continue;
        }
        char written[32];
        std::snprintf(written, sizeof written, "quests/%05lld.txt", static_cast<long long>(id));
        files_[written] = result.text;
        JsonValue entry = JsonValue::Object();
        entry.set("id", JsonValue::Integer(id));
        entry.set("version", JsonValue::Integer(result.version));
        JsonValue& states = entry.set("states", JsonValue::Object());
        for (const auto& [state, index] : result.states) {
            states.set(ShownText(state), JsonValue::Integer(index));
        }
        JsonValue& counters = entry.set("counters", JsonValue::Object());
        for (const auto& [state, slot] : result.counters) {
            counters.set(ShownText(state), JsonValue::Integer(slot));
        }
        JsonValue& sourceStates = entry.set("source_states", JsonValue::Array());
        for (const std::string& state : result.sourceStates) {
            sourceStates.push(JsonValue::String(ShownText(state)));
        }
        questMap_.set(number(id), std::move(entry));
        report_.Count("quests", 0, 1);
        if (result.cls == "approximate") {
            copies_.emplace_back(path, "quests-source/" + name);
            std::string differences;
            for (std::size_t i = 0; i < result.differences.size(); ++i) {
                differences += (i == 0 ? "" : "; ") + result.differences[i];
            }
            report_.Add("quest_approximate",
                        "translated with " + number(static_cast<std::int64_t>(result.differences.size())) +
                            " difference(s) from " + serverName() + ": " + ShownText(differences) +
                            "; the source is in quests-source/",
                        {{"file", rel(path)}, {"key", number(id)}});
        }
    }
    if (questMap_.members.empty()) {
        return;
    }
    std::int64_t top = kDefaultMaxQuests;
    for (const auto& [id, entry] : questMap_.members) {
        top = std::max(top, entry.find("id")->number);
    }
    propose("maxquests", number(top));
}

void EoservImport::reportNotCarried()
{
    // (arenas.ini is carried: convertArenas)
    if (const std::optional<EoservSettings> config = ini("FormulasFile"); config && !config->Keys().empty()) {
        std::vector<std::string> lost;
        for (const std::string& name : config->Keys()) {
            lost.push_back(name);
        }
        std::sort(lost.begin(), lost.end());
        for (std::string& name : lost) {
            name = ShownText(name);
        }
        report_.Add("formulas_not_carried",
                    number(static_cast<std::int64_t>(lost.size())) +
                        " formulas setting(s): the original's formulas are built in",
                    {{"file", config->Files()[0]}, {"lost", TextList(lost)}});
    }
    std::vector<std::string> lost;
    for (const std::string& key : sourceConfig().Keys()) {
        if (worldKeys().count(key) == 0 && databaseKeys().count(key) == 0) {
            lost.push_back(key);
        }
    }
    std::sort(lost.begin(), lost.end());
    if (!lost.empty()) {
        for (std::string& name : lost) {
            name = ShownText(name);
        }
        report_.Add("config_not_carried",
                    number(static_cast<std::int64_t>(lost.size())) +
                        " setting(s) have no counterpart in the original's server.ini",
                    {{"file", "config.ini"}, {"lost", TextList(lost)}});
    }
}

void EoservImport::proposeConfig()
{
    if (const std::optional<std::string> name = sourceConfig().Get("ServerName")) {
        propose("servername", *name);
    }
    const std::pair<const char*, const char*> counts[] = {
        {"Port", "port"}, {"MaxPlayers", "maxplayers"}, {"MaxConnections", "maxconnections"}};
    for (const auto& [key, name] : counts) {
        if (const std::optional<std::string> value = sourceConfig().Get(key)) {
            propose(name, number(ToInt(*value)));
        }
    }
    propose("maxmaps", number(ToInt(setting("Maps"))));
    const std::int64_t start = ToInt(setting("StartMap"));
    if (start > 0) {
        propose("startmap", number(start));
        propose("startx", number(ToInt(setting("StartX"))));
        propose("starty", number(ToInt(setting("StartY"))));
    }
    propose("jailmap", number(ToInt(setting("JailMap"))));
    propose("jailx", number(ToInt(setting("JailX"))));
    propose("jaily", number(ToInt(setting("JailY"))));
}

std::string EoservImport::proposedText() const
{
    std::string out = "# server.ini keys the source server's settings give (verity-worldtool import). maxmaps and\r\n"
                      "# maxquests are always written into config/server.ini, since the world needs them; "
                      "--write-config\r\n"
                      "# writes the rest too, all but port (--write-port adds it); without it, copy the ones you "
                      "want.\r\n";
    for (const auto& [key, value] : proposed_) {
        out.append(key).append("=").append(value).append("\r\n");
    }
    return out;
}

// The source files read, by their path from the source (UTF-8, '/'), each name and then its bytes, then the run's
// options: the same source and options give the same fingerprint on every system.
std::string EoservImport::fingerprint() const
{
    Sha256 digest;
    for (const auto& [name, path] : used_) {
        digest.update(name);
        digest.update(std::string_view("\0", 1));
        digest.update(ReadBytes(path));
    }
    const auto flag = [](bool value) { return value ? "True" : "False"; };
    std::string options;
    for (const std::string& piece : {report_.Version(), options_.kind, options_.quests,
                                     std::string(flag(options_.writeConfig)), std::string(flag(options_.writePort))}) {
        options += '\0';
        options += piece;
    }
    digest.update(options);
    return digest.hex();
}

// -- writing --

void EoservImport::Write(const fs::path& to)
{
    fs::create_directories(to);
    CopyFolderInto(base_, to);
    const fs::path pubFolder = to / "pub";
    fs::create_directories(pubFolder);
    for (const PubKind& kind : PubKinds()) {
        RemovePubParts(kind, pubFolder);
    }
    const auto removeNamed = [](const fs::path& folder, const std::string& end) {
        for (const std::string& name : NamesIn(folder)) {
            if (endsWith(Lower(name), end)) {
                const fs::path path = folder / PathFromUtf8(name);
                if (isFolder(path)) {
                    throw FileError(Shown(path) + ": cannot be removed (a folder)");
                }
                fs::remove(path);
            }
        }
    };
    removeNamed(to / "maps", ".emf");
    // The base's arena file is its own world's (its maps); the source's arenas take its place, as a file or, when
    // they are the built-in set, as none.
    for (const std::string& name : NamesIn(pubFolder)) {
        if (Lower(name) == verity::arenas::kFileName && !isFolder(pubFolder / PathFromUtf8(name))) {
            fs::remove(pubFolder / PathFromUtf8(name));
        }
    }
    files_.emplace(std::string("pub/") + kTalkFile, WriteTalk({}));
    if (options_.quests == "translate") {
        // The base's quests are its own world's (its NPCs' behaviour ids); the source's take their place.
        removeNamed(to / "quests", ".txt");
    }
    for (const auto& [name, data] : files_) {
        const fs::path path = to / PathFromUtf8(name);
        fs::create_directories(path.parent_path());
        if (name == kPrivate) {
            if (isFolder(path)) {
                throw FileError(Shown(path) + ": cannot be written (a folder)");
            }
            WriteOwnerOnlyFile(path, data, false);
            continue;
        }
        WriteBytes(path, data);
    }
    for (const auto& [from, name] : copies_) {
        const fs::path path = to / PathFromUtf8(name);
        fs::create_directories(path.parent_path());
        WriteBytes(path, ReadBytes(from));
    }
    std::vector<std::pair<std::string, std::string>> values;
    for (const auto& [key, value] : proposed_) {
        if (options_.writeConfig ? key != "port" || options_.writePort : alwaysWritten().count(key) != 0) {
            values.emplace_back(key, value);
        }
    }
    if (!values.empty()) {
        WriteServerIni(to / "config" / "server.ini", values);
    }
    WriteOverlay(to);
}

void WriteServerIni(const fs::path& path, const std::vector<std::pair<std::string, std::string>>& values)
{
    std::vector<std::string> lines;
    try {
        lines = iniLines(ReadBytes(path));
    } catch (const FileError&) {
        lines.clear();
    }
    const auto valueOf = [&](const std::string& key) -> const std::string* {
        for (const auto& [name, value] : values) {
            if (name == key) {
                return &value;
            }
        }
        return nullptr;
    };
    std::set<std::string> done;
    for (std::string& line : lines) {
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string name;
        for (char c : line.substr(0, eq)) {
            if (c != ' ') {
                name += c;
            }
        }
        name = Lower(name);
        const std::string* value = valueOf(name);
        if (value != nullptr && done.count(name) == 0) {
            line = name + "=" + *value;
            done.insert(name);
        }
    }
    for (const auto& [name, value] : values) {
        if (done.count(name) == 0) {
            std::string line = name;
            line.append("=").append(value);
            lines.push_back(std::move(line));
        }
    }
    std::string out;
    for (const std::string& line : lines) {
        out += line + "\r\n";
    }
    WriteBytes(path, out);
}

std::vector<std::pair<std::string, fs::path>> OverlayFiles(const fs::path& server)
{
    std::vector<std::pair<std::string, fs::path>> files;
    const fs::path pubFolder = server / "pub";
    for (const PubKind& kind : PubKinds()) {
        for (const fs::path& part : PubPartFiles(kind, pubFolder)) {
            files.emplace_back("pub/" + nameOf(part), part);
        }
    }
    const fs::path maps = server / "maps";
    for (const std::string& name : NamesIn(maps)) {
        if (isMapName(name)) {
            files.emplace_back("maps/" + name, maps / PathFromUtf8(name));
        }
    }
    return files;
}

void WriteOverlay(const fs::path& to)
{
    for (const auto& [name, path] : OverlayFiles(to)) {
        const fs::path target = to / kOverlay / PathFromUtf8(name);
        fs::create_directories(target.parent_path());
        WriteBytes(target, ReadBytes(path));
    }
}

double AmountShare(std::int64_t low, std::int64_t high)
{
    if (low > 0) {
        return 1.0;
    }
    if (high <= 0) {
        return 0.0;
    }
    return static_cast<double>(high) / static_cast<double>(high + 1);
}

std::vector<std::int64_t> ShareOut(const std::vector<double>& quotas)
{
    std::vector<std::int64_t> rates;
    std::vector<std::size_t> shares; // the indexes of the non-zero shares
    double total = 0.0;
    for (std::size_t i = 0; i < quotas.size(); ++i) {
        const double quota = quotas[i];
        if (!std::isfinite(quota)) {
            throw std::domain_error("a drop's share of the roll is not a finite number");
        }
        rates.push_back(quota > 0 ? std::max<std::int64_t>(towardZero(quota), 1) : 0);
        if (quota > 0) {
            shares.push_back(i);
        }
        total += quota;
    }
    const std::int64_t target = std::max(std::min<std::int64_t>(static_cast<std::int64_t>(kDropTotal), nearest(total)),
                                         static_cast<std::int64_t>(shares.size()));
    std::int64_t sum = 0;
    for (const std::int64_t rate : rates) {
        sum += rate;
    }
    std::vector<std::size_t> up = shares;
    std::sort(up.begin(), up.end(), [&](std::size_t a, std::size_t b) {
        const double fa = -(quotas[a] - static_cast<double>(rates[a]));
        const double fb = -(quotas[b] - static_cast<double>(rates[b]));
        return fa != fb ? fa < fb : a < b;
    });
    std::vector<std::size_t> down = shares;
    std::sort(down.begin(), down.end(), [&](std::size_t a, std::size_t b) {
        const double fa = static_cast<double>(rates[a]) - quotas[a];
        const double fb = static_cast<double>(rates[b]) - quotas[b];
        return fa != fb ? fa > fb : a > b;
    });
    while (sum < target && !up.empty()) {
        for (const std::size_t i : up) {
            if (sum >= target) {
                break;
            }
            ++rates[i];
            ++sum;
        }
    }
    const auto anyAboveOne = [&] {
        return std::any_of(down.begin(), down.end(), [&](std::size_t i) { return rates[i] > 1; });
    };
    while (sum > target && anyAboveOne()) {
        for (const std::size_t i : down) {
            if (sum <= target) {
                break;
            }
            if (rates[i] > 1) {
                --rates[i];
                --sum;
            }
        }
    }
    return rates;
}

} // namespace verity::tools::world
