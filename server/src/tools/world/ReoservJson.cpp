#include "tools/world/ReoservJson.h"

#include "tools/world/Files.h"

#include "verity/tools/Text.h"

#include <cmath>

namespace verity::tools::world {

namespace {

constexpr std::int64_t kEolibInt = 253LL * 253 * 253 * 253; // encode_number refuses this and more

std::int64_t eolibMax(int width)
{
    // eolib's add_char/short/three take 0 to these, both included.
    return width == 1 ? 253 : width == 2 ? 253 * 253 : 253 * 253 * 253;
}

const std::vector<JsonPubField>& eifFields()
{
    static const std::vector<JsonPubField> table{
        {"graphic_id", 2},
        {"type", 1},
        {"subtype", 1},
        {"special", 1},
        {"hp", 2},
        {"tp", 2},
        {"min_damage", 2},
        {"max_damage", 2},
        {"accuracy", 2},
        {"evade", 2},
        {"armor", 2},
        {"return_damage", 1},
        {"str", 1},
        {"intl", 1},
        {"wis", 1},
        {"agi", 1},
        {"con", 1},
        {"cha", 1},
        {"light_resistance", 1},
        {"dark_resistance", 1},
        {"earth_resistance", 1},
        {"air_resistance", 1},
        {"water_resistance", 1},
        {"fire_resistance", 1},
        {"spec1", 3},
        {"spec2", 1},
        {"spec3", 1},
        {"level_requirement", 2},
        {"class_requirement", 2},
        {"str_requirement", 2},
        {"int_requirement", 2},
        {"wis_requirement", 2},
        {"agi_requirement", 2},
        {"con_requirement", 2},
        {"cha_requirement", 2},
        {"element", 1},
        {"element_damage", 1},
        {"weight", 1},
        {nullptr, 1, false, 0},
        {"size", 1},
    };
    return table;
}
const std::vector<JsonPubField>& enfFields()
{
    static const std::vector<JsonPubField> table{
        {"graphic_id", 2},
        {"race", 1},
        {"boss", 2, true},
        {"child", 2, true},
        {"type", 2},
        {"behavior_id", 2},
        {"hp", 3},
        {"tp", 2},
        {"min_damage", 2},
        {"max_damage", 2},
        {"accuracy", 2},
        {"evade", 2},
        {"armor", 2},
        {"return_damage", 1},
        {"element", 2},
        {"element_damage", 2},
        {"element_weakness", 2},
        {"element_weakness_damage", 2},
        {"level", 1},
        {"experience", 3},
    };
    return table;
}
const std::vector<JsonPubField>& esfFields()
{
    static const std::vector<JsonPubField> table{
        {"icon_id", 2},
        {"graphic_id", 2},
        {"tp_cost", 2},
        {"sp_cost", 2},
        {"cast_time", 1},
        {"nature", 1},
        {nullptr, 1, false, 1},
        {"type", 3},
        {"element", 1},
        {"element_power", 2},
        {"target_restrict", 1},
        {"target_type", 1},
        {"target_time", 1},
        {nullptr, 1, false, 0},
        {"max_skill_level", 2},
        {"min_damage", 2},
        {"max_damage", 2},
        {"accuracy", 2},
        {"evade", 2},
        {"armor", 2},
        {"return_damage", 1},
        {"heal_hp", 2},
        {"heal_tp", 2},
        {"heal_sp", 1},
        {"str", 2},
        {"intl", 2},
        {"wis", 2},
        {"agi", 2},
        {"con", 2},
        {"cha", 2},
    };
    return table;
}
const std::vector<JsonPubField>& ecfFields()
{
    static const std::vector<JsonPubField> table{
        {"parent", 1}, {"stat_group", 1}, {"str", 2}, {"intl", 2}, {"wis", 2}, {"agi", 2}, {"con", 2}, {"cha", 2},
    };
    return table;
}

// A number past a double's range (a whole one too: serde_json reads one past 64 bits as a double): serde_json
// refuses it ("number out of range"), where a reader that gives it as infinity, or as a big integer, takes it.
bool outOfRange(const JsonValue& value)
{
    if (value.kind == JsonValue::Kind::Number) {
        return !std::isfinite(value.real);
    }
    for (const JsonValue& item : value.items) {
        if (outOfRange(item)) {
            return true;
        }
    }
    for (const auto& [key, member] : value.members) {
        if (outOfRange(member)) {
            return true;
        }
    }
    return false;
}

} // namespace

const std::vector<JsonClientPub>& JsonClientPubs()
{
    static const std::vector<JsonClientPub> pubs{
        {"eif", "items", &eifFields()},
        {"enf", "npcs", &enfFields()},
        {"esf", "spells", &esfFields()},
        {"ecf", "classes", &ecfFields()},
    };
    return pubs;
}

std::string JsonServerFolder(const std::string& what)
{
    if (what == "masters") {
        return "skill_masters";
    }
    if (what == "drops" || what == "talk") {
        return "npcs";
    }
    return what; // shops, inns
}

std::int64_t JsonAsI32(const JsonValue* value)
{
    if (value == nullptr) {
        return 0;
    }
    const std::optional<std::uint64_t> whole = value->asU64();
    if (!whole) {
        return 0;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(*whole));
}

std::string EolibNumber(std::int64_t value, int width, const std::string& where)
{
    if (width < 4) {
        if (value < 0 || value > eolibMax(width)) {
            throw JsonPubError(where + ": " + std::to_string(value) + " does not fit its " + std::to_string(width) +
                               "-byte field");
        }
    } else if (value < 0) {
        value = -value + 2147483647; // encode_number's negative i32
    }
    if (value >= kEolibInt) {
        throw JsonPubError(where + ": " + std::to_string(value) + " does not fit its 4-byte field");
    }
    std::int64_t out[4] = {254, 254, 254, 254};
    std::int64_t rest = value;
    const std::int64_t scale[4] = {1, 253, std::int64_t{253} * 253, std::int64_t{253} * 253 * 253};
    for (int place = 3; place >= 1; --place) {
        if (value >= scale[place]) {
            out[place] = rest / scale[place] + 1;
            rest %= scale[place];
        }
    }
    out[0] = rest + 1;
    std::string bytes;
    for (int i = 0; i < width; ++i) {
        bytes += static_cast<char>(out[i]);
    }
    return bytes;
}

std::uint32_t Cksum(std::string_view data)
{
    std::uint32_t crc = 0;
    for (const char c : data) {
        crc ^= static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 24U;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80000000U) != 0 ? (crc << 1U) ^ 0x04C11DB7U : crc << 1U;
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

std::optional<std::pair<std::int64_t, std::int64_t>> RidFor(std::string_view afterRid)
{
    std::int64_t value = Cksum(afterRid);
    if (value >= 2147483648LL) {
        value = (4294967296LL - value) + 2147483647; // as i32, then encode_number's negative
    }
    if (value >= kEolibInt) {
        return std::nullopt;
    }
    constexpr std::int64_t kPerHigh = std::int64_t{253} * 253;
    return std::pair{value % kPerHigh, value / kPerHigh};
}

std::vector<std::pair<std::string, JsonValue>> LoadJsonFolder(const std::filesystem::path& folder,
                                                              const std::string& label)
{
    std::vector<std::pair<std::string, JsonValue>> out;
    for (const std::string& name : NamesIn(folder)) {
        if (name.size() < 5 || name.compare(name.size() - 5, 5, ".json") != 0) {
            continue;
        }
        std::string where = label;
        where.append("/").append(name);
        std::string text;
        try {
            text = ReadBytes(folder / PathFromUtf8(name));
        } catch (const FileError& error) {
            std::string problem = where;
            problem.append(": not JSON as REOSERV reads it (").append(error.what()).append(")");
            throw JsonPubError(problem);
        }
        if (!IsUtf8(text)) {
            throw JsonPubError(where + ": not JSON as REOSERV reads it (not UTF-8)");
        }
        JsonValue value;
        try {
            value = ParseJson(text, JsonReading::Lenient());
        } catch (const JsonError& error) {
            throw JsonPubError(where + ": not JSON as REOSERV reads it (" + error.what() + ")");
        }
        if (outOfRange(value)) {
            throw JsonPubError(where + ": not JSON as REOSERV reads it (a number out of range)");
        }
        out.emplace_back(name, std::move(value));
    }
    return out;
}

const JsonValue* JsonGet(const JsonValue& value, const std::string& key)
{
    return value.kind == JsonValue::Kind::Object ? value.find(key) : nullptr;
}

const std::vector<JsonValue>& JsonArray(const JsonValue& value, const std::string& key, const std::string& where,
                                        std::optional<std::size_t> length)
{
    const JsonValue* items = JsonGet(value, key);
    if (items == nullptr || items->kind != JsonValue::Kind::Array) {
        throw JsonPubError(where + ": " + key + " is not an array");
    }
    if (length && items->items.size() != *length) {
        throw JsonPubError(where + ": " + key + " has " + std::to_string(items->items.size()) +
                           " entries, REOSERV takes exactly " + std::to_string(*length));
    }
    return items->items;
}

std::string JsonText(const JsonValue& value, const std::string& key)
{
    const JsonValue* item = JsonGet(value, key);
    return item != nullptr && item->kind == JsonValue::Kind::String ? item->text : std::string();
}

bool JsonFlag(const JsonValue& value, const std::string& key)
{
    const JsonValue* item = JsonGet(value, key);
    return item != nullptr && item->kind == JsonValue::Kind::Bool && item->boolean;
}

std::int64_t JsonNumber(const JsonValue& value, const std::string& key, int width, const std::string& where)
{
    const std::int64_t result = JsonAsI32(JsonGet(value, key));
    EolibNumber(result, width, where + ": " + key);
    return result;
}

void JsonTextLength(const std::string& utf8, const std::string& where)
{
    if (static_cast<std::int64_t>(utf8.size()) > eolibMax(1)) {
        throw JsonPubError(where + ": " + std::to_string(utf8.size()) + " bytes of text; eolib's length is one byte");
    }
}

JsonRecordFields JsonRecord(const JsonValue& value, const std::vector<JsonPubField>& fields, const std::string& where)
{
    JsonRecordFields out;
    for (const JsonPubField& field : fields) {
        if (field.key == nullptr) {
            out.bytes += EncodeField(field.constant, field.width);
            continue;
        }
        const std::int64_t item =
            field.flag ? (JsonFlag(value, field.key) ? 1 : 0) : JsonAsI32(JsonGet(value, field.key));
        const std::string data = EolibNumber(item, field.width, where + ": " + field.key);
        if (DecodeField(data) != item) {
            out.changed.emplace_back(field.key, item, DecodeField(data));
        }
        out.bytes += data;
    }
    return out;
}

} // namespace verity::tools::world
