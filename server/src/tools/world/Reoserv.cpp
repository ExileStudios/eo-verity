#include "tools/world/Reoserv.h"

#include "tools/world/Files.h"
#include "tools/world/Quests.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <system_error>

// gcc 13 warns on JsonArray(value, "key", ...) but has no [[gnu::no_dangling]] to say the array is part of `value`
// (ReoservJson.h marks it for gcc 14 and later), so the warning is off for this file on gcc 13 only.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 13
#pragma GCC diagnostic ignored "-Wdangling-reference"
#endif

namespace verity::tools::world {

namespace fs = std::filesystem;

namespace {

constexpr std::int64_t kMaxBuyAtOnce = 100; // the original bans a player who buys more [code: Packets.cpp AC_BUY]
constexpr double kDropTotal = 64000.0;      // the original rolls once in 64,000 [code: Npcvalues.cpp GetDrop]
constexpr std::int64_t kRolls = 64001; // rand_range(0..64000): eolib's range includes its end ([L] src/rng.rs:222-229)

// Config.toml keys the import carries, or reads to carry something; [database] is the database import's.
const std::set<std::string>& carriedKeys()
{
    static const std::set<std::string> table{"server.port",
                                             "server.max_players",
                                             "server.max_connections",
                                             "server.generate_pub",
                                             "server.min_version",
                                             "server.max_version",
                                             "sln.server_name",
                                             "new_character.spawn_map",
                                             "new_character.spawn_x",
                                             "new_character.spawn_y",
                                             "new_character.home",
                                             "jail.map",
                                             "jail.x",
                                             "jail.y"};
    return table;
}

std::string number(std::int64_t value)
{
    return std::to_string(value);
}

std::string u8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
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

bool asciiDigits(const std::string& text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// The digits of a whole number without its leading zeros ("0" for none): its plain decimal value, whatever
// its size.
std::string withoutLeadingZeros(const std::string& digits)
{
    const std::size_t first = digits.find_first_not_of('0');
    return first == std::string::npos ? "0" : digits.substr(first);
}

// Rust's i64::from_str: an optional sign, then ASCII digits, and nothing else.
std::optional<std::int64_t> rustI64(const std::string& text)
{
    const std::size_t start = !text.empty() && (text[0] == '+' || text[0] == '-') ? 1 : 0;
    if (!asciiDigits(text.substr(start))) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    const char* first = text.data() + (text[0] == '+' ? 1 : 0);
    const auto [end, error] = std::from_chars(first, text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

IssueValue pubFile(const std::optional<std::string>& file)
{
    return file ? IssueValue("data/pub/" + *file) : IssueValue();
}

// eolib's EoReader over one of REOSERV's own files: numbers (DecodeEolibNumber) and strings in order; past the end
// a number is 0 and a string empty.
class Cursor {
public:
    explicit Cursor(std::string_view data) : data_(data) {}

    std::string_view Take(std::int64_t length)
    {
        const std::size_t from = std::min(at_, data_.size());
        const std::size_t count = length > 0 ? static_cast<std::size_t>(length) : 0;
        at_ += count;
        return data_.substr(from, count);
    }
    std::int64_t Num(int width) { return DecodeEolibNumber(Take(width)); }
    std::string Text() { return std::string(Take(Num(1))); }
    bool AtEnd() const { return at_ >= data_.size(); }

private:
    std::string_view data_;
    std::size_t at_ = 0;
};

// An .epf file's records cursor and count: the magic, two shorts, the count, a char ([R] load_pub).
std::optional<std::pair<Cursor, std::int64_t>> epf(std::string_view data, std::string_view magic)
{
    if (data.substr(0, 3) != magic) {
        return std::nullopt;
    }
    Cursor c(data);
    c.Take(3);
    c.Num(2);
    c.Num(2);
    const std::int64_t count = c.Num(2);
    c.Num(1);
    return std::pair{c, count};
}

std::optional<std::vector<Shop>> readEpfShops(std::string_view data)
{
    auto found = epf(data, "ESF");
    if (!found) {
        return std::nullopt;
    }
    auto& [c, count] = *found;
    std::vector<Shop> shops;
    for (std::int64_t n = 0; n < count; ++n) {
        Shop shop;
        shop.vendor = c.Num(2);
        shop.name = c.Text();
        shop.minLevel = c.Num(2);
        shop.maxLevel = c.Num(2);
        shop.classReq = c.Num(1);
        const std::int64_t trades = c.Num(2);
        const std::int64_t crafts = c.Num(1);
        for (std::int64_t k = 0; k < trades; ++k) {
            Trade trade;
            trade.item = c.Num(2);
            trade.buy = c.Num(3);
            trade.sell = c.Num(3);
            trade.maxAmount = c.Num(1);
            shop.trades.push_back(trade);
        }
        for (std::int64_t k = 0; k < crafts; ++k) {
            Craft craft;
            craft.item = c.Num(2);
            for (auto& ingredient : craft.ingredients) {
                ingredient.first = c.Num(2);
                ingredient.second = c.Num(1);
            }
            shop.crafts.push_back(craft);
        }
        shops.push_back(std::move(shop));
    }
    return shops;
}

std::optional<std::vector<Master>> readEpfMasters(std::string_view data)
{
    auto found = epf(data, "ETF"); // serv_trainers.epf starts ETF ([R] load_skill_master_file.rs)
    if (!found) {
        return std::nullopt;
    }
    auto& [c, count] = *found;
    std::vector<Master> masters;
    for (std::int64_t n = 0; n < count; ++n) {
        Master master;
        master.vendor = c.Num(2);
        master.name = c.Text();
        master.minLevel = c.Num(2);
        master.maxLevel = c.Num(2);
        master.classReq = c.Num(1);
        const std::int64_t skills = c.Num(2);
        for (std::int64_t k = 0; k < skills; ++k) {
            Skill skill;
            skill.spell = c.Num(2);
            skill.levelReq = c.Num(2);
            skill.classReq = c.Num(1);
            skill.price = c.Num(3);
            for (std::int64_t& need : skill.spellReqs) {
                need = c.Num(2);
            }
            for (std::int64_t& stat : skill.statReqs) {
                stat = c.Num(2);
            }
            master.skills.push_back(skill);
        }
        masters.push_back(std::move(master));
    }
    return masters;
}

Place readPlace(Cursor& c)
{
    Place place;
    place.map = c.Num(2);
    place.x = c.Num(1);
    place.y = c.Num(1);
    return place;
}

// Inns and each one's sleep cost (which the original has no field for).
std::optional<std::vector<std::pair<Inn, std::int64_t>>> readEpfInns(std::string_view data)
{
    auto found = epf(data, "EID");
    if (!found) {
        return std::nullopt;
    }
    auto& [c, count] = *found;
    std::vector<std::pair<Inn, std::int64_t>> inns;
    for (std::int64_t n = 0; n < count; ++n) {
        Inn inn;
        inn.vendor = c.Num(2);
        inn.name = c.Text();
        const std::int64_t cost = c.Num(3);
        inn.sleep = readPlace(c);
        inn.spawn = readPlace(c);
        inn.alternateLevel = c.Num(2) != 0 ? 1 : 0;
        inn.alternate = readPlace(c);
        const std::int64_t questions = std::min<std::int64_t>(c.Num(1), 3);
        for (std::int64_t i = 0; i < questions; ++i) {
            inn.questions[static_cast<std::size_t>(i)] = c.Text();
            inn.answers[static_cast<std::size_t>(i)] = c.Text();
        }
        inns.emplace_back(std::move(inn), cost);
    }
    return inns;
}

std::optional<std::vector<std::pair<Inn, std::int64_t>>> readInnRecords(std::string_view data)
{
    std::optional<std::vector<Inn>> inns = ReadInns(data, true);
    if (!inns) {
        return std::nullopt;
    }
    std::vector<std::pair<Inn, std::int64_t>> out;
    for (Inn& inn : *inns) {
        out.emplace_back(std::move(inn), 0);
    }
    return out;
}

// A drop record each, (npc id, drops); the rate is stored in 10,000 and REOSERV reads it as
// floor(rate / 10,000 x 64,000) in f32.
std::optional<std::vector<NpcDrops>> readEpfDrops(std::string_view data)
{
    auto found = epf(data, "EDF");
    if (!found) {
        return std::nullopt;
    }
    auto& [c, count] = *found;
    std::vector<NpcDrops> records;
    for (std::int64_t n = 0; n < count; ++n) {
        NpcDrops record;
        record.npc = c.Num(2);
        const std::int64_t drops = c.Num(2);
        for (std::int64_t k = 0; k < drops; ++k) {
            Drop drop;
            drop.item = c.Num(2);
            drop.minAmount = c.Num(3);
            drop.maxAmount = c.Num(3);
            const float stored = static_cast<float>(c.Num(2));
            drop.rate = static_cast<std::int64_t>(std::floor(stored / 10000.0F * 64000.0F));
            record.drops.push_back(drop);
        }
        records.push_back(std::move(record));
    }
    return records;
}

// dtd001.edf as eolib's DropFile reads it: a drop record each, while any bytes are left.
std::optional<std::vector<NpcDrops>> readDropRecords(std::string_view data)
{
    if (data.substr(0, 3) != "EDF") {
        return std::nullopt;
    }
    Cursor c(data);
    c.Take(3);
    std::vector<NpcDrops> records;
    while (!c.AtEnd()) {
        NpcDrops record;
        record.npc = c.Num(2);
        const std::int64_t drops = c.Num(2);
        for (std::int64_t k = 0; k < drops; ++k) {
            Drop drop;
            drop.item = c.Num(2);
            drop.minAmount = c.Num(3);
            drop.maxAmount = c.Num(3);
            drop.rate = c.Num(2);
            record.drops.push_back(drop);
        }
        records.push_back(std::move(record));
    }
    return records;
}

std::optional<std::vector<Talk>> readEpfTalk(std::string_view data)
{
    auto found = epf(data, "ETF");
    if (!found) {
        return std::nullopt;
    }
    auto& [c, count] = *found;
    std::vector<Talk> talk;
    for (std::int64_t n = 0; n < count; ++n) {
        Talk entry;
        entry.npc = c.Num(2);
        c.Num(1);
        entry.rate = c.Num(1);
        const std::int64_t messages = c.Num(1);
        for (std::int64_t k = 0; k < messages; ++k) {
            entry.messages.push_back(c.Text());
        }
        talk.push_back(std::move(entry));
    }
    return talk;
}

std::string epfName(const std::string& what)
{
    // REOSERV's older server pub files, read before the original's names when they are there.
    if (what == "shops") {
        return "serv_shops.epf";
    }
    if (what == "masters") {
        return "serv_trainers.epf";
    }
    if (what == "inns") {
        return "serv_inns.epf";
    }
    return what == "drops" ? "serv_drops.epf" : "serv_chats.epf";
}

} // namespace

// -- config-rs's conversions --

std::optional<std::int64_t> SettingAsInt(const TomlSetting& setting)
{
    switch (setting.kind) {
    case TomlSetting::Kind::Integer:
        return setting.integer;
    case TomlSetting::Kind::Boolean:
        return setting.boolean ? 1 : 0;
    case TomlSetting::Kind::Float: {
        // `value.round() as i64`: half away from zero, then Rust's saturating cast (NaN is 0).
        const double rounded = std::round(setting.number);
        if (std::isnan(rounded)) {
            return 0;
        }
        if (rounded >= 9223372036854775807.0) {
            return std::numeric_limits<std::int64_t>::max();
        }
        if (rounded <= -9223372036854775808.0) {
            return std::numeric_limits<std::int64_t>::min();
        }
        return static_cast<std::int64_t>(rounded);
    }
    case TomlSetting::Kind::String: {
        const std::string low = Lower(setting.text);
        if (low == "true" || low == "on" || low == "yes") {
            return 1;
        }
        if (low == "false" || low == "off" || low == "no") {
            return 0;
        }
        return rustI64(setting.text);
    }
    default:
        return std::nullopt;
    }
}

std::optional<bool> SettingAsBool(const TomlSetting& setting)
{
    switch (setting.kind) {
    case TomlSetting::Kind::Boolean:
        return setting.boolean;
    case TomlSetting::Kind::Integer:
        return setting.integer != 0;
    case TomlSetting::Kind::Float:
        return setting.number != 0.0;
    case TomlSetting::Kind::String: {
        const std::string low = Lower(setting.text);
        if (low == "1" || low == "true" || low == "on" || low == "yes") {
            return true;
        }
        if (low == "0" || low == "false" || low == "off" || low == "no") {
            return false;
        }
        return std::nullopt;
    }
    default:
        return std::nullopt;
    }
}

std::optional<std::string> SettingAsString(const TomlSetting& setting)
{
    switch (setting.kind) {
    case TomlSetting::Kind::String:
        return setting.text;
    case TomlSetting::Kind::Boolean:
        return std::string(setting.boolean ? "true" : "false");
    case TomlSetting::Kind::Integer:
        return std::to_string(setting.integer);
    case TomlSetting::Kind::Float:
        return RustFloat(setting.number);
    case TomlSetting::Kind::Array:
        return std::nullopt;
    default: // a date or time: config-rs takes it as its TOML text
        return setting.text;
    }
}

std::string RustFloat(double value)
{
    if (std::isnan(value)) {
        return "NaN";
    }
    if (std::isinf(value)) {
        return value < 0 ? "-inf" : "inf";
    }
    char buffer[64];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::scientific);
    std::string text(buffer, end); // "-d.ddde+XX", the shortest digits that read back the same
    std::string sign;
    if (text[0] == '-') {
        sign = "-";
        text.erase(0, 1);
    }
    const std::size_t e = text.find('e');
    const int exponent = std::stoi(text.substr(e + 1));
    std::string digits = text.substr(0, e);
    digits.erase(std::remove(digits.begin(), digits.end(), '.'), digits.end());
    const int point = exponent + 1; // digits before the decimal point
    const int length = static_cast<int>(digits.size());
    if (point <= 0) {
        return sign + "0." + std::string(static_cast<std::size_t>(-point), '0') + digits;
    }
    if (point >= length) {
        return sign + digits + std::string(static_cast<std::size_t>(point - length), '0');
    }
    return sign + digits.substr(0, static_cast<std::size_t>(point)) + "." +
           digits.substr(static_cast<std::size_t>(point));
}

std::string Utf8ToWindows1252(const std::string& utf8, bool& unmappable)
{
    std::string out;
    const std::size_t n = utf8.size();
    std::size_t i = 0;
    while (i < n) {
        const auto b = static_cast<unsigned char>(utf8[i]);
        if (b < 0x80) {
            out += static_cast<char>(b);
            ++i;
            continue;
        }
        int need = 0;
        unsigned low = 0x80;
        unsigned high = 0xBF;
        unsigned code = 0;
        if (b >= 0xC2 && b <= 0xDF) {
            need = 1;
            code = b & 0x1FU;
        } else if (b == 0xE0) {
            need = 2;
            low = 0xA0;
            code = b & 0x0FU;
        } else if ((b >= 0xE1 && b <= 0xEC) || b == 0xEE || b == 0xEF) {
            need = 2;
            code = b & 0x0FU;
        } else if (b == 0xED) {
            need = 2;
            high = 0x9F;
            code = b & 0x0FU;
        } else if (b == 0xF0) {
            need = 3;
            low = 0x90;
            code = b & 0x07U;
        } else if (b >= 0xF1 && b <= 0xF3) {
            need = 3;
            code = b & 0x07U;
        } else if (b == 0xF4) {
            need = 3;
            high = 0x8F;
            code = b & 0x07U;
        } else {
            out += '?';
            unmappable = true;
            ++i;
            continue;
        }
        std::size_t j = i + 1;
        bool whole = true;
        for (int k = 0; k < need; ++k, ++j) {
            const auto c = j < n ? static_cast<unsigned char>(utf8[j]) : 0U;
            if (j >= n || c < low || c > high) {
                whole = false;
                break;
            }
            code = (code << 6U) | (c & 0x3FU);
            low = 0x80;
            high = 0xBF;
        }
        const int mapped = whole ? Cp1252Of(code) : -1;
        if (mapped < 0) {
            out += '?';
            unmappable = true;
        } else {
            out += static_cast<char>(mapped);
        }
        i = j;
    }
    return out;
}

std::string Windows1252Shown(const std::string& bytes)
{
    std::string out;
    for (const char c : bytes) {
        const auto b = static_cast<unsigned char>(c);
        if (b == 0x81 || b == 0x8D || b == 0x8F || b == 0x90 || b == 0x9D) {
            out += "\xEF\xBF\xBD";
        } else {
            out += Cp1252ToUtf8(std::string(1, c));
        }
    }
    return out;
}

// -- the import --

ReoservImport::ReoservImport(ImportOptions options, Report& report)
    : EoservImport(std::move(options), report), pubFolder_(source_ / "data" / "pub")
{
}

fs::path ReoservImport::pathOf(const std::string& key) const
{
    if (key == "NewsFile") {
        return source_ / "data" / "news.txt";
    }
    if (key == "QuestDir") {
        return source_ / "data" / "quests";
    }
    if (key == "MapDir") {
        return source_ / "data" / "maps";
    }
    throw std::logic_error("REOSERV has no " + key);
}

// REOSERV's text is UTF-8: each character becomes its Windows-1252 byte, and one Windows-1252 lacks becomes "?",
// reported as text_unmappable.
std::string ReoservImport::readText(const fs::path& path)
{
    return toOriginal(ReadBytes(path), "text", rel(path));
}

std::string ReoservImport::toOriginal(const std::string& utf8, const std::string& what, const IssueValue& file,
                                      const IssueValue& key)
{
    bool unmappable = false;
    std::string out = Utf8ToWindows1252(utf8, unmappable);
    if (unmappable) {
        report_.Add("text_unmappable", what + ": a character Windows-1252 does not have becomes ?",
                    {{"file", file}, {"key", key}, {"field", what}});
    }
    return out;
}

// A news.txt line as REOSERV sends it: untrimmed, the line ending gone ([R] enter_game.rs get_news, tokio's
// lines()).
std::string ReoservImport::newsLine(const std::string& line) const
{
    return line;
}

const TomlSetting* ReoservImport::tomlSetting(const std::string& key) const
{
    return settings_.find(key);
}

std::int64_t ReoservImport::settingNumber(const std::string& key, int width)
{
    std::int64_t value = 0;
    if (const TomlSetting* found = tomlSetting(key)) {
        // REOSERV's field is an i32: a value config-rs cannot give as one is 0 here.
        const std::optional<std::int64_t> converted = SettingAsInt(*found);
        if (converted && *converted >= std::numeric_limits<std::int32_t>::min() &&
            *converted <= std::numeric_limits<std::int32_t>::max()) {
            value = *converted;
        }
    }
    return clamp(value, width, key, "config/Config.toml", key);
}

void ReoservImport::Convert()
{
    report_.source = JsonValue::Object();
    report_.source.set("kind", JsonValue::String("reoserv"));
    report_.source.set("schema", JsonValue::String("reoserv"));
    report_.source.set("engine", JsonValue::String("files"));
    report_.source.set("path", JsonValue::String(u8(source_)));
    const fs::path path = source_ / "config" / "Config.toml";
    if (!isFile(path)) {
        throw SourceError(u8(source_) + ": no REOSERV settings (config/Config.toml)");
    }
    use(path);
    try {
        settings_ = ReadReoservSettings(source_);
    } catch (const ConfigError& error) {
        const std::string what = error.what();
        const std::size_t colon = what.find(": ");
        report_.Add("source_unreadable", what,
                    {{"file", colon == std::string::npos ? std::string("config/Config.toml") : what.substr(0, colon)}});
        return;
    }
    for (const std::string& file : settings_.files) {
        use(source_ / PathFromUtf8(file));
    }
    const TomlSetting* generate = tomlSetting("server.generate_pub");
    if (generate != nullptr && SettingAsBool(*generate).value_or(false) && !jsonPubs()) {
        return;
    }
    if (!json_) {
        const std::pair<const char*, const char*> clientPubs[] = {
            {"eif", "dat001.eif"}, {"enf", "dtn001.enf"}, {"esf", "dsl001.esf"}, {"ecf", "dat001.ecf"}};
        for (const auto& [name, file] : clientPubs) {
            const fs::path pubPath = pubFolder_ / file;
            const std::string where = std::string("data/pub/") + file;
            if (!isFile(pubPath)) {
                report_.Add("source_unreadable", where + " is not there", {{"file", where}});
                continue;
            }
            try {
                Pub read = ReadSourcePub(PubKindNamed(name), pubPath);
                for (const fs::path& part : read.partsRead) {
                    use(part);
                }
                pubs_.emplace_back(name, std::move(read));
            } catch (const FileError& error) {
                report_.Add("source_unreadable", error.what(), {{"file", rel(pubPath)}});
            } catch (const PubError& error) {
                report_.Add("source_unreadable", error.what(), {{"file", rel(pubPath)}});
            }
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
    convertShops();
    convertSkills();
    convertHomes();
    convertDrops();
    convertTalk();
    convertPubs();
    convertMaps();
    convertNews();
    convertQuests();
    reportNotCarried();
    proposeConfig();
    finish();
}

// REOSERV's records of one server pub (none when it has none), from serv_*.epf when that is there, as REOSERV reads
// it, else from the original's file name; with generate_pub, the records REOSERV builds from the JSON.
template <typename Record>
ReoservImport::ServerPub<Record>
ReoservImport::serverPub(const std::string& what, const char* name,
                         const std::vector<Record>& (*json)(const JsonServerPubs&),
                         std::optional<std::vector<Record>> (*read)(std::string_view),
                         std::optional<std::vector<Record>> (*readEpf)(std::string_view))
{
    if (json_) {
        return {JsonServerFolder(what) + "/", json(*json_)};
    }
    const std::pair<std::string, std::optional<std::vector<Record>> (*)(std::string_view)> readers[] = {
        {epfName(what), readEpf}, {name, read}};
    for (const auto& [file, reader] : readers) {
        const fs::path path = pubFolder_ / file;
        if (!isFile(path)) {
            continue;
        }
        use(path);
        std::optional<std::vector<Record>> records = reader(ReadBytes(path));
        if (!records) {
            report_.Add("source_unreadable",
                        "data/pub/" + file +
                            " does not start as REOSERV reads it; REOSERV does not start with it either",
                        {{"file", "data/pub/" + file}});
            return {file, {}};
        }
        return {file, std::move(*records)};
    }
    return {std::nullopt, {}};
}

// Records by behaviour (vendor) id, in the order read; REOSERV takes the first of two with one id, and none has id 0.
template <typename Record>
std::map<std::int64_t, Record> ReoservImport::byVendor(const std::string& what, const std::vector<Record>& records,
                                                       const IssueValue& file)
{
    std::map<std::int64_t, Record> found;
    for (const Record& record : records) {
        report_.Count(what, 1);
        if (record.vendor < 1 || found.count(record.vendor) != 0) {
            std::string message = what;
            if (record.vendor < 1) {
                message.append(": behaviour id 0, which no NPC of a kind that uses it has");
            } else {
                message.append(": a second record for behaviour id ").append(number(record.vendor));
                message.append("; REOSERV uses the first");
            }
            message.append("; it is left out");
            report_.Add("defaulted", message, {{"file", file}, {"key", number(record.vendor)}});
            report_.Count(what, 0, 0, 1);
            continue;
        }
        found.emplace(record.vendor, record);
        report_.Count(what, 0, 1);
    }
    return found;
}

template <typename Record> void ReoservImport::levels(Record& record, const IssueValue& file, const std::string& what)
{
    const std::string at = what + " " + number(record.vendor) + " ";
    record.minLevel = clamp(record.minLevel, 1, "min level", file, at + "min level");
    record.maxLevel = clamp(record.maxLevel, 1, "max level", file, at + "max level");
    record.classReq = clamp(record.classReq, 1, "class req", file, at + "class req");
}

// -- shops, skill masters --

void ReoservImport::convertShops()
{
    auto [file, records] = serverPub<Shop>(
        "shops", kShopsFile, [](const JsonServerPubs& j) -> const std::vector<Shop>& { return j.shops; },
        [](std::string_view data) { return ReadShops(data, true); }, readEpfShops);
    const IssueValue where = pubFile(file);
    std::map<std::int64_t, Shop> shops = byVendor("shops", records, where);
    std::int64_t most = 0;
    std::int64_t cut = 0;
    // In the order read (the issues in that order).
    std::vector<std::int64_t> order;
    for (const Shop& read : records) {
        if (read.vendor >= 1 && std::find(order.begin(), order.end(), read.vendor) == order.end()) {
            order.push_back(read.vendor);
        }
    }
    for (const std::int64_t vendor : order) {
        Shop& shop = shops.at(vendor);
        levels(shop, where, "shop");
        for (Trade& trade : shop.trades) {
            if (trade.maxAmount > kMaxBuyAtOnce) {
                most = std::max(most, trade.maxAmount);
                ++cut;
                trade.maxAmount = kMaxBuyAtOnce;
            }
        }
    }
    if (cut != 0) {
        report_.Add("value_clamped",
                    number(cut) + " trade(s) sell up to " + number(most) +
                        " at once; the original bans a player who "
                        "buys more than " +
                        number(kMaxBuyAtOnce) + ", so " + number(kMaxBuyAtOnce) + " is used",
                    {{"file", where}, {"field", "max amount"}, {"value", most}, {"used", kMaxBuyAtOnce}});
    }
    files_[std::string("pub/") + kShopsFile] = WriteShops(byIndex(shops, WriteShops));
}

void ReoservImport::convertSkills()
{
    auto [file, records] = serverPub<Master>(
        "masters", kMastersFile, [](const JsonServerPubs& j) -> const std::vector<Master>& { return j.masters; },
        [](std::string_view data) { return ReadMasters(data, true); }, readEpfMasters);
    const IssueValue where = pubFile(file);
    std::map<std::int64_t, Master> masters = byVendor("skills", records, where);
    std::vector<std::int64_t> order;
    for (const Master& read : records) {
        if (read.vendor >= 1 && std::find(order.begin(), order.end(), read.vendor) == order.end()) {
            order.push_back(read.vendor);
        }
    }
    for (const std::int64_t vendor : order) {
        Master& master = masters.at(vendor);
        levels(master, where, "skill master");
        for (Skill& skill : master.skills) {
            skill.levelReq = clamp(skill.levelReq, 1, "level requirement", where,
                                   "skill master " + number(master.vendor) + " spell " + number(skill.spell));
        }
    }
    files_[std::string("pub/") + kMastersFile] = WriteMasters(byIndex(masters, WriteMasters));
}

// -- inns and homes --

// Each inn at its innkeeper's vendor id - 1; the default inn (new_character.home) at record 0, as the EOSERV import
// places home.ini's homes (inn_index_conflict for an inn that cannot have its place).
void ReoservImport::convertHomes()
{
    auto [file, records] = serverPub<std::pair<Inn, std::int64_t>>(
        "inns", kInnsFile,
        [](const JsonServerPubs& j) -> const std::vector<std::pair<Inn, std::int64_t>>& { return j.inns; },
        readInnRecords, readEpfInns);
    const IssueValue where = pubFile(file);
    std::vector<std::string> costs;
    std::vector<Inn> inns;
    for (const auto& [inn, cost] : records) {
        if (cost != 0) {
            costs.push_back(Windows1252Shown(inn.name) + ": " + number(cost));
        }
        inns.push_back(inn);
    }
    if (!costs.empty()) {
        report_.Add("config_not_carried",
                    number(static_cast<std::int64_t>(costs.size())) +
                        " inn sleep cost(s): the original's sleep has no cost field",
                    {{"file", where}, {"lost", TextList(costs)}});
    }
    const TomlSetting* home = tomlSetting("new_character.home");
    const std::string defaultName = home != nullptr ? SettingAsString(*home).value_or("") : "";
    const std::string defaultBytes = toOriginal(defaultName, "home", "config/Config.toml", "new_character.home");
    std::optional<std::size_t> defaultInn;
    for (std::size_t i = 0; i < inns.size() && !defaultInn; ++i) {
        if (inns[i].name == defaultBytes) {
            defaultInn = i;
        }
    }
    if (!defaultInn) {
        report_.Add("defaulted",
                    "new_character.home is \"" + defaultName +
                        "\", which no inn is: the default inn spawns at new_character's spawn point",
                    {{"file", "config/Config.toml"}, {"key", "new_character.home"}});
    }
    std::map<std::size_t, std::int64_t> indexOf;
    std::map<std::int64_t, std::string> taken;
    for (std::size_t i = 0; i < inns.size(); ++i) {
        report_.Count("homes", 1);
        const std::string label = Windows1252Shown(inns[i].name);
        const std::int64_t vendor = inns[i].vendor;
        if (vendor < 1) {
            continue;
        }
        if (taken.count(vendor) != 0) {
            std::string message = label;
            message.append(" and ").append(taken[vendor]).append(" both have behaviour id ").append(number(vendor));
            message.append("; ").append(label).append(" keeps no innkeeper");
            report_.Add("inn_index_conflict", message, {{"file", where}, {"key", label}});
            continue;
        }
        if (vendor == 1 && defaultInn != i) {
            std::string message = label;
            message.append("'s innkeeper has vendor id 1, whose inn is the default inn (record 0); ");
            message.append(label).append(" keeps no innkeeper");
            report_.Add("inn_index_conflict", message, {{"file", where}, {"key", label}});
            continue;
        }
        taken[vendor] = label;
        indexOf[i] = vendor - 1;
    }
    std::int64_t after = 1;
    for (const auto& [i, index] : indexOf) {
        after = std::max(after, index + 1);
    }
    for (const auto& [npc, vendor] : vendorIds_) {
        const auto type = npcTypes_.find(npc);
        if (type != npcTypes_.end() && type->second == kNpcInn) {
            after = std::max(after, vendor);
        }
    }
    std::map<std::int64_t, Inn> placed;
    for (std::size_t i = 0; i < inns.size(); ++i) {
        const std::string label = Windows1252Shown(inns[i].name);
        if (homesIndex_.find(label) != nullptr) {
            report_.Add("defaulted",
                        "a second inn named " + label + "; REOSERV finds a home by name and takes the first",
                        {{"file", where}, {"key", label}});
        }
        const bool atVendor = indexOf.count(i) != 0; // at its innkeeper's vendor id - 1
        if (!atVendor) {
            indexOf[i] = defaultInn == i ? 0 : after;
            after += defaultInn == i ? 0 : 1;
        }
        const std::int64_t index = indexOf[i];
        inns[i].vendor = atVendor ? index + 1 : 0;
        if (homesIndex_.find(label) == nullptr) {
            homesIndex_.set(label, JsonValue::Integer(index));
        }
        placed[index] = inns[i];
        report_.Count("homes", 0, 1);
    }
    Place start;
    start.map = settingNumber("new_character.spawn_map", 2);
    start.x = settingNumber("new_character.spawn_x", 1);
    start.y = settingNumber("new_character.spawn_y", 1);
    if (placed.count(0) == 0) {
        Inn source;
        if (defaultInn) {
            source = inns[*defaultInn];
        } else {
            source.spawn = start;
            source.sleep = start;
        }
        source.vendor = 0;
        placed[0] = source;
    }
    const std::int64_t top = placed.rbegin()->first;
    const Place spawn = placed[0].spawn;
    std::vector<Inn> out;
    for (std::int64_t i = 0; i <= top; ++i) {
        const auto found = placed.find(i);
        if (found != placed.end()) {
            out.push_back(found->second);
        } else {
            Inn empty;
            empty.vendor = i + 1;
            empty.spawn = spawn;
            out.push_back(empty);
        }
    }
    files_[std::string("pub/") + kInnsFile] = WriteInns(out);
}

// -- drops, talk --

// REOSERV finds an NPC's first drop record (drop_db.npcs.iter().find), sorts its drops by rate and, rarest first,
// rolls rand_range(0..64000) for each, which eolib makes inclusive: 64,001 values, 0 to 64,000 ([L] src/rng.rs:222-229,
// the same at 3.2.0, the version REOSERV's Cargo.lock pins). A roll <= rate hits, so a drop hits with
// (rate + 1) / 64,001; then its amount is rand_range(min..max), and an amount of 0 moves on to the next drop
// ([R] get_drop). Drop i therefore comes with its hit chance times the chance that every rarer one gave nothing, and
// that, in 64,000, is what the original's record gets (originalDrops).
void ReoservImport::convertDrops()
{
    auto [file, records] = serverPub<NpcDrops>(
        "drops", kDropsFile, [](const JsonServerPubs& j) -> const std::vector<NpcDrops>& { return j.drops; },
        readDropRecords, readEpfDrops);
    const IssueValue where = pubFile(file);
    std::map<std::int64_t, std::vector<Drop>> first;
    for (const NpcDrops& record : records) {
        report_.Count("drops", 1);
        if (first.count(record.npc) != 0) {
            std::string items;
            for (const Drop& drop : record.drops) {
                items += (items.empty() ? "" : ", ") + number(drop.item);
            }
            report_.Add("field_dropped",
                        "npc " + number(record.npc) + ": a second drop record (" +
                            number(static_cast<std::int64_t>(record.drops.size())) + " drop(s): items " +
                            (items.empty() ? "none" : items) + "); REOSERV uses the first, so it is left out",
                        {{"file", where}, {"key", number(record.npc)}});
            report_.Count("drops", 0, 0, 1);
            continue;
        }
        first.emplace(record.npc, record.drops);
    }
    DropTable out;
    for (const auto& [npc, drops] : first) {
        std::vector<Drop> order = drops;
        std::stable_sort(order.begin(), order.end(), [](const Drop& a, const Drop& b) { return a.rate < b.rate; });
        double nothingYet = 1.0;
        std::vector<double> quotas;
        std::vector<std::string> labels;
        for (const Drop& drop : order) {
            const double hit = static_cast<double>(std::min(std::max<std::int64_t>(drop.rate, 0) + 1, kRolls)) /
                               static_cast<double>(kRolls);
            const double gives = hit * AmountShare(drop.minAmount, drop.maxAmount);
            quotas.push_back(kDropTotal * gives * nothingYet);
            nothingYet *= 1 - gives;
            labels.push_back("rate " + number(drop.rate));
        }
        std::vector<Drop> kept = originalDrops(npc, order, quotas, labels, where, true);
        if (!kept.empty()) {
            out.push_back(NpcDrops{npc, std::move(kept)});
            report_.Count("drops", 0, 1);
        }
    }
    files_[std::string("pub/") + kDropsFile] = WriteDrops(out);
}

void ReoservImport::convertTalk()
{
    auto [file, records] = serverPub<Talk>(
        "talk", kTalkFile, [](const JsonServerPubs& j) -> const std::vector<Talk>& { return j.talk; },
        [](std::string_view data) { return ReadTalk(data, true); }, readEpfTalk);
    std::vector<Talk> talk = records;
    std::stable_sort(talk.begin(), talk.end(), [](const Talk& a, const Talk& b) { return a.npc < b.npc; });
    for (Talk& t : talk) {
        t.rate = clamp(t.rate, 1, "speech chance", pubFile(file), number(t.npc), 0, 100);
    }
    report_.Count("speech", static_cast<std::int64_t>(talk.size()), static_cast<std::int64_t>(talk.size()));
    files_[std::string("pub/") + kTalkFile] = WriteTalk(talk);
}

// -- maps, quests, the rest --

// Every data/maps/N.emf as REOSERV loads them (glob("data/maps/*.emf"), which matches the case as written; the name
// before the first dot all ASCII digits: [R] src/world/load_maps.rs), as maps/NNNNN.emf.
void ReoservImport::convertMaps()
{
    const fs::path folder = pathOf("MapDir");
    maxMap_ = 0;
    for (const std::string& name : NamesIn(folder)) {
        const std::string stem = name.substr(0, name.find('.'));
        if (!endsWith(name, ".emf") || !asciiDigits(stem)) {
            continue;
        }
        report_.Count("maps", 1);
        const std::string shown = withoutLeadingZeros(stem);
        const std::int64_t id = shown.size() > 6 ? -1 : std::stoll(shown);
        if (id < 1 || id > FieldMax(2) || id > kLastMapId) {
            report_.Add("field_dropped", "map " + shown + ": past the original's map ids; left out",
                        {{"file", "data/maps/" + name}, {"key", shown}});
            report_.Count("maps", 0, 0, 1);
            continue;
        }
        const fs::path path = folder / PathFromUtf8(name);
        use(path);
        char target[32];
        std::snprintf(target, sizeof target, "maps/%05lld.emf", static_cast<long long>(id));
        copies_.emplace_back(path, target);
        maxMap_ = std::max(maxMap_, id);
        report_.Count("maps", 0, 1);
    }
    mapCount_ = maxMap_;
}

// REOSERV loads every data/quests/*.eqf (glob: the case as written) whose name before the first dot parses as an
// i32, the later of two with one id winning ([R] src/utils/load_quests.rs: glob order, a HashMap insert).
EoservImport::QuestFiles ReoservImport::questFiles(const fs::path& folder) const
{
    QuestFiles out;
    std::map<std::int64_t, std::string> found;
    for (const std::string& name : NamesIn(folder)) {
        if (!endsWith(name, ".eqf")) {
            continue;
        }
        const std::optional<std::int64_t> id = rustI64(name.substr(0, name.find('.')));
        if (!id || *id < std::numeric_limits<std::int32_t>::min() || *id > std::numeric_limits<std::int32_t>::max()) {
            out.ignored.emplace_back(name, "REOSERV loads only quests whose file name is a number");
            continue;
        }
        if (found.count(*id) != 0) {
            out.ignored.emplace_back(found[*id], "a second file for quest " + number(*id) + "; REOSERV uses " + name);
        }
        found[*id] = name;
    }
    out.loaded.assign(found.begin(), found.end());
    return out;
}

void ReoservImport::reportNotCarried()
{
    const fs::path config = source_ / "config";
    std::vector<std::string> other;
    for (const std::string& name : NamesIn(config)) {
        const std::string low = Lower(name);
        if (low == "arenas.ron") {
            report_.Add("arenas_not_carried", "config/" + name + ": the original's arenas are built in",
                        {{"file", "config/" + name}});
        } else if (low == "formulas.ron") {
            report_.Add("formulas_not_carried", "config/" + name + ": the original's formulas are built in",
                        {{"file", "config/" + name}});
        } else if (endsWith(low, ".ron")) {
            other.push_back("config/" + name);
        } else if (isFolder(config / PathFromUtf8(name))) {
            other.push_back("config/" + name + "/");
        }
    }
    if (!other.empty()) {
        report_.Add("config_not_carried",
                    number(static_cast<std::int64_t>(other.size())) +
                        " REOSERV setting file(s) have no counterpart in the original",
                    {{"file", "config"}, {"lost", TextList(other)}});
    }
    std::vector<std::string> lost;
    for (const auto& [key, value] : settings_.values) {
        if (carriedKeys().count(key) == 0 && key.rfind("database.", 0) != 0) {
            lost.push_back(key);
        }
    }
    if (!lost.empty()) {
        report_.Add("config_not_carried",
                    number(static_cast<std::int64_t>(lost.size())) +
                        " Config.toml setting(s) have no counterpart in the original's server.ini",
                    {{"file", "config/Config.toml"}, {"lost", TextList(lost)}});
    }
    const TomlSetting* top = tomlSetting("server.max_version");
    const std::string version = top != nullptr ? SettingAsString(*top).value_or("") : "";
    if (version.rfind("0.3", 0) == 0) {
        report_.notes.push_back("clients  REOSERV serves clients up to " + version +
                                ": set [game] clients = 0.0.28, 0.3.29 in config/verity.ini to serve them");
    }
}

void ReoservImport::proposeConfig()
{
    if (const TomlSetting* name = tomlSetting("sln.server_name")) {
        if (const std::optional<std::string> text = SettingAsString(*name)) {
            propose("servername", toOriginal(*text, "server name", "config/Config.toml", "sln.server_name"));
        } else {
            report_.Add("defaulted", "sln.server_name is not text; not proposed",
                        {{"file", "config/Config.toml"}, {"key", "sln.server_name"}});
        }
    }
    // port is a String to REOSERV, bound as "host:port" (a u16); max_players and max_connections are i32.
    const std::tuple<const char*, const char*, bool> counts[] = {{"server.port", "port", true},
                                                                 {"server.max_players", "maxplayers", false},
                                                                 {"server.max_connections", "maxconnections", false}};
    for (const auto& [key, ini, isPort] : counts) {
        const TomlSetting* value = tomlSetting(key);
        if (value == nullptr) {
            continue;
        }
        std::optional<std::int64_t> whole;
        if (isPort) {
            const std::optional<std::string> text = SettingAsString(*value);
            const std::optional<std::int64_t> port = text ? rustI64(*text) : std::nullopt;
            if (port && *port >= 0 && *port <= 65535 && (*text)[0] != '-') {
                whole = port;
            }
        } else {
            const std::optional<std::int64_t> count = SettingAsInt(*value);
            if (count && *count >= std::numeric_limits<std::int32_t>::min() &&
                *count <= std::numeric_limits<std::int32_t>::max()) {
                whole = count;
            }
        }
        if (whole) {
            propose(ini, number(*whole));
        } else {
            report_.Add("defaulted", std::string(key) + " is not a number; not proposed",
                        {{"file", "config/Config.toml"}, {"key", key}});
        }
    }
    propose("maxmaps", number(maxMap_));
    const TomlSetting* spawn = tomlSetting("new_character.spawn_map");
    if (spawn != nullptr && SettingAsInt(*spawn).value_or(0) != 0) {
        propose("startmap", number(settingNumber("new_character.spawn_map", 2)));
        propose("startx", number(settingNumber("new_character.spawn_x", 1)));
        propose("starty", number(settingNumber("new_character.spawn_y", 1)));
    }
    if (tomlSetting("jail.map") != nullptr) {
        propose("jailmap", number(settingNumber("jail.map", 2)));
        propose("jailx", number(settingNumber("jail.x", 1)));
        propose("jaily", number(settingNumber("jail.y", 1)));
    }
}

// -- generate_pub: the JSON --

// Every pub from data/pub's JSON, as REOSERV builds them at start-up (ReoservJson.h); false, with
// source_unreadable, when REOSERV would stop there.
bool ReoservImport::jsonPubs()
{
    JsonServerPubs& json = json_.emplace();
    try {
        for (const JsonClientPub& client : JsonClientPubs()) {
            pubs_.emplace_back(client.kind, jsonClientPub(client.kind, client.folder, *client.fields));
        }
        for (const auto& [name, value] : jsonFiles("shops")) {
            json.shops.push_back(jsonShop(value, "shops/" + name));
        }
        for (const auto& [name, value] : jsonFiles("skill_masters")) {
            json.masters.push_back(jsonMaster(value, "skill_masters/" + name));
        }
        for (const auto& [name, value] : jsonFiles("inns")) {
            json.inns.emplace_back(jsonInn(value, "inns/" + name), 0);
        }
        std::int64_t npc = 0; // (1..).zip(glob(...))
        for (const auto& [name, value] : jsonFiles("npcs")) {
            ++npc;
            const std::string where = "npcs/" + name;
            std::vector<Drop> drops;
            for (const JsonValue& d : JsonArray(value, "drops", where)) {
                Drop drop;
                drop.item = jsonNumber(d, "item_id", 2, where);
                drop.minAmount = jsonNumber(d, "min_amount", 3, where);
                drop.maxAmount = jsonNumber(d, "max_amount", 3, where);
                drop.rate = jsonNumber(d, "rate", 2, where);
                drops.push_back(drop);
            }
            EolibNumber(static_cast<std::int64_t>(drops.size()), 2, where + ": drops");
            if (!drops.empty()) {
                json.drops.push_back(NpcDrops{npc, std::move(drops)});
            }
            std::vector<std::string> messages;
            for (const JsonValue& m : JsonArray(value, "talk_messages", where)) {
                messages.push_back(jsonText(m, "message", where));
            }
            EolibNumber(static_cast<std::int64_t>(messages.size()), 1, where + ": talk_messages");
            if (!messages.empty()) {
                Talk talk;
                talk.npc = npc;
                talk.rate = jsonNumber(value, "talk_rate", 1, where);
                talk.messages = std::move(messages);
                json.talk.push_back(std::move(talk));
            }
        }
    } catch (const JsonPubError& error) {
        report_.Add("source_unreadable",
                    std::string("data/pub/") + error.what() +
                        ": REOSERV stops at start-up with it (generate_pub = true builds the pubs from this JSON)",
                    {{"file", "data/pub"}});
        return false;
    }
    return true;
}

std::vector<std::pair<std::string, JsonValue>> ReoservImport::jsonFiles(const std::string& folder)
{
    std::vector<std::pair<std::string, JsonValue>> files = LoadJsonFolder(pubFolder_ / folder, folder);
    for (const auto& [name, value] : files) {
        use(pubFolder_ / folder / PathFromUtf8(name));
    }
    return files;
}

std::string ReoservImport::jsonText(const JsonValue& value, const std::string& key, const std::string& where)
{
    const std::string utf8 = JsonText(value, key);
    JsonTextLength(utf8, where + ": " + key);
    const std::string file = "data/pub/" + where;
    return text(toOriginal(utf8, key, file, key), key, file, key);
}

// A number REOSERV keeps in memory, within the original's field (value_clamped when it is not).
std::int64_t ReoservImport::jsonNumber(const JsonValue& value, const std::string& key, int width,
                                       const std::string& where)
{
    return clamp(JsonNumber(value, key, width, where), width, key, "data/pub/" + where, key);
}

// A client pub as REOSERV writes it: the records in file order, then "eof", version 0, its rid the checksum of the
// file from the count on.
Pub ReoservImport::jsonClientPub(const std::string& kind, const std::string& folder,
                                 const std::vector<JsonPubField>& fields)
{
    std::vector<std::pair<std::string, JsonValue>> files = jsonFiles(folder);
    JsonValue eof = JsonValue::Object();
    eof.set("name", JsonValue::String("eof"));
    files.emplace_back("eof", std::move(eof));
    std::vector<std::string> records;
    for (const auto& [name, value] : files) {
        std::string where = folder;
        where.append("/").append(name);
        const JsonRecordFields fixed = JsonRecord(value, fields, where);
        for (const auto& [key, item, used] : fixed.changed) {
            std::string message = key;
            message.append(": ").append(number(item)).append(" is written as ").append(number(used));
            message.append(" (eolib's encoding of the top value), as REOSERV sends it");
            report_.Add("value_clamped", message,
                        {{"file", "data/pub/" + where}, {"key", key}, {"field", key}, {"value", item}, {"used", used}});
        }
        const std::string title = jsonText(value, "name", where);
        if (kind == "esf") {
            const std::string chant = jsonText(value, "chant", where);
            std::string record = EncodeField(static_cast<std::int64_t>(title.size()), 1);
            record.append(EncodeField(static_cast<std::int64_t>(chant.size()), 1)).append(title).append(chant);
            record.append(fixed.bytes);
            records.push_back(std::move(record));
        } else {
            records.push_back(EncodeField(static_cast<std::int64_t>(title.size()), 1) + title + fixed.bytes);
        }
    }
    if (static_cast<std::int64_t>(records.size()) > FieldMax(2)) {
        throw JsonPubError(folder + ": " + number(static_cast<std::int64_t>(records.size())) +
                           " records, more than a pub's count holds");
    }
    const std::string after = EncodeField(static_cast<std::int64_t>(records.size()), 2) + EncodeField(0, 1);
    std::string body = after;
    for (const std::string& record : records) {
        body += record;
    }
    std::optional<std::pair<std::int64_t, std::int64_t>> rid = RidFor(body);
    if (!rid) {
        const std::int64_t check = Cksum(body);
        rid = std::pair{check % 64009, check / 64009 % 64009};
        report_.Add("defaulted",
                    folder + ": the checksum does not fit eolib's number (REOSERV stops at start-up); the pub's id is "
                             "made from it another way",
                    {{"file", "data/pub/" + folder}});
    }
    Pub out;
    out.kind = &PubKindNamed(kind);
    out.header = out.kind->Magic() + EncodeField(rid->first, 2) + EncodeField(rid->second, 2) + after;
    out.records = std::move(records);
    return out;
}

Shop ReoservImport::jsonShop(const JsonValue& v, const std::string& where)
{
    const std::vector<JsonValue>& trades = JsonArray(v, "trades", where);
    const std::vector<JsonValue>& crafts = JsonArray(v, "crafts", where);
    EolibNumber(static_cast<std::int64_t>(trades.size()), 2, where + ": trades");
    EolibNumber(static_cast<std::int64_t>(crafts.size()), 1, where + ": crafts");
    Shop shop;
    shop.vendor = jsonNumber(v, "behavior_id", 2, where);
    shop.name = jsonText(v, "name", where);
    shop.minLevel = jsonNumber(v, "min_level", 1, where);
    shop.maxLevel = jsonNumber(v, "max_level", 1, where);
    shop.classReq = jsonNumber(v, "class_requirement", 1, where);
    for (const JsonValue& t : trades) {
        Trade trade;
        trade.item = jsonNumber(t, "item_id", 2, where);
        trade.buy = jsonNumber(t, "buy_price", 3, where);
        trade.sell = jsonNumber(t, "sell_price", 3, where);
        trade.maxAmount = jsonNumber(t, "max_amount", 1, where);
        shop.trades.push_back(trade);
    }
    for (const JsonValue& c : crafts) {
        Craft craft;
        craft.item = jsonNumber(c, "itemId", 2, where);
        const std::vector<JsonValue>& ingredients = JsonArray(c, "ingredients", where, 4);
        for (std::size_t i = 0; i < 4; ++i) {
            craft.ingredients[i].first = jsonNumber(ingredients[i], "item_id", 2, where);
            craft.ingredients[i].second = jsonNumber(ingredients[i], "amount", 1, where);
        }
        shop.crafts.push_back(craft);
    }
    return shop;
}

Master ReoservImport::jsonMaster(const JsonValue& v, const std::string& where)
{
    const std::vector<JsonValue>& skills = JsonArray(v, "skills", where);
    EolibNumber(static_cast<std::int64_t>(skills.size()), 2, where + ": skills");
    Master master;
    master.vendor = jsonNumber(v, "behavior_id", 2, where);
    master.name = jsonText(v, "name", where);
    master.minLevel = jsonNumber(v, "min_level", 1, where);
    master.maxLevel = jsonNumber(v, "max_level", 1, where);
    master.classReq = jsonNumber(v, "class_requirement", 1, where);
    for (const JsonValue& s : skills) {
        Skill skill;
        const std::vector<JsonValue>& needs = JsonArray(s, "skill_requirements", where, 4);
        for (std::size_t i = 0; i < 4; ++i) {
            JsonValue wrapped = JsonValue::Object();
            wrapped.set("v", needs[i]);
            skill.spellReqs[i] = jsonNumber(wrapped, "v", 2, where + ": skill_requirements");
        }
        skill.spell = jsonNumber(s, "id", 2, where);
        skill.levelReq = jsonNumber(s, "level_requirement", 1, where);
        skill.classReq = jsonNumber(s, "class_requirement", 1, where);
        skill.price = jsonNumber(s, "price", 4, where);
        const char* stats[] = {"str", "int", "wis", "agi", "con", "cha"};
        for (std::size_t i = 0; i < 6; ++i) {
            skill.statReqs[i] = jsonNumber(s, std::string(stats[i]) + "_requirement", 2, where);
        }
        master.skills.push_back(skill);
    }
    return master;
}

Inn ReoservImport::jsonInn(const JsonValue& v, const std::string& where)
{
    const std::vector<JsonValue>& questions = JsonArray(v, "questions", where, 3);
    const auto place = [&](const std::string& prefix) {
        Place out;
        out.map = jsonNumber(v, prefix + "_map", 2, where);
        out.x = jsonNumber(v, prefix + "_x", 1, where);
        out.y = jsonNumber(v, prefix + "_y", 1, where);
        return out;
    };
    Inn inn;
    inn.vendor = jsonNumber(v, "behavior_id", 2, where);
    inn.name = jsonText(v, "name", where);
    inn.spawn = place("spawn");
    inn.sleep = place("sleep");
    inn.alternateLevel = JsonFlag(v, "alternate_spawn_enabled") ? 1 : 0;
    inn.alternate = place("alternate_spawn");
    for (std::size_t i = 0; i < 3; ++i) {
        inn.questions[i] = jsonText(questions[i], "question", where);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        inn.answers[i] = jsonText(questions[i], "answer", where);
    }
    return inn;
}

} // namespace verity::tools::world
