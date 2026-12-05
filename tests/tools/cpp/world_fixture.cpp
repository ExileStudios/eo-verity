#include "world_fixture.h"

#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace verity::worldfixture {

namespace {

using tools::JsonValue;

std::string Numbered(int number, int digits)
{
    std::string text = std::to_string(number);
    if (text.size() < static_cast<std::size_t>(digits)) {
        text.insert(0, static_cast<std::size_t>(digits) - text.size(), '0');
    }
    return text;
}

std::string MapName(int id)
{
    return Numbered(id, 5) + ".emf";
}

std::string Upper(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
    return out;
}

std::string Size1(std::size_t size)
{
    return Encode(static_cast<std::int64_t>(size), 1);
}

// The EOSERV world's client pubs: items with a graphic, spells with an icon and a shout, classes.
std::vector<std::string> Items()
{
    std::vector<std::string> items;
    for (int i = 1; i <= kItems; ++i) {
        items.push_back(Record("eif", "Item " + std::to_string(i), {{0, {i % 300, 2}}}));
    }
    return items;
}

std::vector<std::string> NpcRecords()
{
    std::vector<std::string> npcs;
    for (const NpcSpec& npc : Npcs()) {
        npcs.push_back(Npc(npc.name, npc.type, npc.vendor));
    }
    return npcs;
}

std::vector<std::string> Spells()
{
    std::vector<std::string> spells;
    for (int i = 1; i <= 5; ++i) {
        spells.push_back(Record("esf", "Spell " + std::to_string(i), {{0, {i, 2}}}, "shout " + std::to_string(i)));
    }
    return spells;
}

std::vector<std::string> Classes()
{
    std::vector<std::string> classes;
    for (int i = 1; i <= 3; ++i) {
        classes.push_back(Record("ecf", "Class " + std::to_string(i)));
    }
    return classes;
}

// The source quests into `folder` (a server's quest folder), under the names `rename` gives.
void CopyQuests(const fs::path& quests, const fs::path& folder, const std::map<std::string, std::string>& rename = {})
{
    fs::create_directories(folder);
    for (const fs::directory_entry& entry : fs::directory_iterator(quests / "source")) {
        const std::string name = entry.path().filename().string();
        const auto renamed = rename.find(name);
        tools::CopyFileOver(entry.path(), folder / (renamed == rename.end() ? name : renamed->second));
    }
}

// The source's config files: config.ini includes config/*.ini, and a config_local file overrides one key.
std::vector<std::pair<std::string, std::string>> EoservConfig(std::string_view kind)
{
    std::string files = "EIF = ./data/pub/dat001.eif\nENF = ./data/pub/dtn001.enf\nESF = ./data/pub/dsl001.esf\n"
                        "ECF = ./data/pub/dat001.ecf\nAutoSplitPubFiles = yes\nMaps = 3\n";
    if (kind == "etheos") {
        files += "SpeechFile = ./data/speech.ini\n";
    }
    return {
        {"config.ini", "# EOSERV settings\nINCLUDE = ./config/server.ini\nINCLUDE = ./config/files.ini\n"
                       "INCLUDE = ./config/misc.ini\nINCLUDE_NOWARN = ./config_local/server.ini\n"
                       "INCLUDE_NOWARN = ./config_local/missing.ini\n"},
        {"config/server.ini", "Host = 0.0.0.0\nPort = 8079\nMaxPlayers = 150\nMaxConnections = 300\n"
                              "PasswordSalt = not-for-the-report\nTimedSave = 5m\n"},
        {"config_local/server.ini", "MaxPlayers = 175\n"},
        {"config/files.ini", files},
        {"config/misc.ini", "StartMap = 2\nStartX = 4\nStartY = 5\nJailMap = 2\nJailX = 1\nJailY = 1\n"
                            "MaxShopBuy = 250\nDropRateMode = 3\n"},
    };
}

constexpr std::string_view kShops = "# Shop information\n"
                                    "Version = 2\n"
                                    "3.name = Potion Shop\n"
                                    "3.trade = 2,100,50, 3,200,100, 4, 20000000, 10\n"
                                    "3.craft = 4,2,5,3,1,0,0,0,0\n"
                                    "5.name=  Smithy\n"
                                    "5.trade = 7,1k,500\n";
constexpr std::string_view kSkills =
    "Version = 2\n"
    "2.name = Anundo Skill Master\n"
    "2.learn = 3,2000,5,2,7,0,0,0,0,12,4,0,0,0, 4,9000000000,300,0,0,0,0,0,0,0,0,0,0,0\n";
constexpr std::string_view kDrops = "# NPC drop information\n"
                                    "1 = 2,3,4,0.5, 1,1,10,100\n"
                                    "8 = 5,1,1,60, 6,1,1,60\n"
                                    "2 = 1,1,1\n";
constexpr std::string_view kHomes = "Version = 2\n"
                                    "newbland.name = Wanderer\n"
                                    "newbland.location = 1, 3,4\n"
                                    "newbland.innkeeper = 1\n"
                                    "newbland.question1 = Is this the start?\n"
                                    "newbland.answer1 = yes\n"
                                    "aeven.name = Aeven\n"
                                    "aeven.location = 2,5,6\n"
                                    "aeven.innkeeper = 3\n"
                                    "aeven.question1 = Q1\n"
                                    "aeven.answer1 = A1\n"
                                    "aeven.question2 = Q2\n"
                                    "aeven.answer2 = A2\n"
                                    "aeven.question3 = Q3\n"
                                    "aeven.answer3 = A3\n"
                                    "camp.name = Camp\n"
                                    "camp.location = 2,1,1\n"
                                    "level.0 = newbland\n"
                                    "level.10 = aeven\n"
                                    "level.20 = camp\n";
constexpr std::string_view kNews = "Welcome to the source server!\nFirst news\n\n# not a comment\nSecond news\n";

// UTF-8, as REOSERV reads its files.
constexpr std::string_view kReoservToml = "# made up for the tests, in REOSERV's Config.toml layout\n"
                                          "[server]\n"
                                          "host = \"0.0.0.0\"\n"
                                          "port = \"8077\"\n"
                                          "max_connections = 300\n"
                                          "max_players = 120\n"
                                          "generate_pub = false\n"
                                          "min_version = \"0.0.28\"\n"
                                          "max_version = \"0.3.29\"\n"
                                          "\n"
                                          "[database]\n"
                                          "driver = \"sqlite\"\n"
                                          "password = \"not-for-the-report\"\n"
                                          "\n"
                                          "[sln]\n"
                                          "enabled = false\n"
                                          "server_name = \"Caf\xc3\xa9 Reo\"\n"
                                          "\n"
                                          "[new_character]\n"
                                          "spawn_map = 2\n"
                                          "spawn_x = 6\n"
                                          "spawn_y = 7\n"
                                          "spawn_direction = 0\n"
                                          "home = \"Wanderer\"\n"
                                          "\n"
                                          "[jail]\n"
                                          "map = 2\n"
                                          "x = 1\n"
                                          "y = 2\n"
                                          "\n"
                                          "[world]\n"
                                          "drop_distance = 2\n"
                                          "exp_multiplier = 1\n"
                                          "\n"
                                          "[combat]\n"
                                          "weapon_ranges = [\n"
                                          "  { weapon = 297, range = 5, arrows = true },\n"
                                          "]\n";
constexpr std::string_view kReoservNews = "Welcome to Reo \xe2\x98\x85\r\nFirst news, caf\xc3\xa9\r\nSecond news\r\n";

const std::vector<Shop>& ReoservShops()
{
    static const std::vector<Shop> shops = {
        {5, "Smithy", 0, 0, 0, {{7, 1000, 500, 200}}, {}},
        {3, "Potion Shop", 0, 0, 0, {{2, 100, 50, 10}}, {{4, {{{2, 5}, {3, 1}, {0, 0}, {0, 0}}}}}},
    };
    return shops;
}

const std::vector<Master>& ReoservMasters()
{
    static const std::vector<Master> masters = {
        {2, "Anundo", 0, 0, 0, {{3, 5, 2, 2000, {0, 0, 0, 0}, {12, 4, 0, 0, 0, 0}}}},
    };
    return masters;
}

const std::vector<Inn>& ReoservInns()
{
    static const std::vector<Inn> inns = {
        {3, "Aeven", {2, 5, 6}, {2, 7, 7}, 0, {}, {"Q1", "Q2", "Q3"}, {"A1", "A2", "A3"}},
        {0, "Wanderer", {1, 3, 4}, {1, 3, 4}, 1, {2, 5, 6}, {}, {}},
        {0, "Camp", {2, 1, 1}, {2, 1, 1}, 0, {}, {}, {}},
    };
    return inns;
}

const std::map<std::int64_t, std::vector<Drop>>& ReoservDrops()
{
    static const std::map<std::int64_t, std::vector<Drop>> drops = {
        {1, {{1, 1, 10, 32000}, {2, 3, 4, 320}}},
        {8, {{5, 1, 1, 6400}}},
    };
    return drops;
}

const std::vector<Talk>& ReoservTalk()
{
    static const std::vector<Talk> talk = {{8, 90, {"Beh", "Behhh"}}};
    return talk;
}

JsonValue Number(std::int64_t value)
{
    return JsonValue::Integer(value);
}

JsonValue Text(std::string_view value)
{
    return JsonValue::String(std::string(value));
}

void PutJson(const fs::path& pub, std::string_view kind, int number, const JsonValue& value)
{
    tools::JsonWriting writing;
    writing.indent = 2;
    writing.ensureAscii = false;
    WriteBytes(pub / kind / (Numbered(number, 5) + ".json"), tools::WriteJson(value, writing));
}

// The REOSERV world as REOSERV's JSON pubs: a file a record ([R] src/utils/load_*_file.rs, load_json).
void ReoservJsonPubs(const fs::path& pub)
{
    for (int i = 1; i <= kItems; ++i) {
        JsonValue item = JsonValue::Object();
        item.set("name", Text("Item " + std::to_string(i)));
        item.set("graphic_id", Number(i % 300));
        PutJson(pub, "items", i, item);
    }
    int number = 0;
    for (const NpcSpec& spec : Npcs()) {
        ++number;
        JsonValue npc = JsonValue::Object();
        npc.set("name", Text(spec.name));
        npc.set("type", Number(spec.type));
        npc.set("behavior_id", Number(spec.vendor));
        JsonValue& drops = npc.set("drops", JsonValue::Array());
        if (const auto found = ReoservDrops().find(number); found != ReoservDrops().end()) {
            for (const Drop& d : found->second) {
                JsonValue& drop = drops.push(JsonValue::Object());
                drop.set("item_id", Number(d.item));
                drop.set("min_amount", Number(d.minAmount));
                drop.set("max_amount", Number(d.maxAmount));
                drop.set("rate", Number(d.rate));
            }
        }
        const auto talk = std::find_if(ReoservTalk().begin(), ReoservTalk().end(),
                                       [number](const Talk& t) { return t.npc == number; });
        npc.set("talk_rate", Number(talk == ReoservTalk().end() ? 0 : talk->rate));
        JsonValue& messages = npc.set("talk_messages", JsonValue::Array());
        if (talk != ReoservTalk().end()) {
            for (const std::string& message : talk->messages) {
                messages.push(JsonValue::Object()).set("message", Text(message));
            }
        }
        PutJson(pub, "npcs", number, npc);
    }
    for (int i = 1; i <= 5; ++i) {
        JsonValue spell = JsonValue::Object();
        spell.set("name", Text("Spell " + std::to_string(i)));
        spell.set("chant", Text("shout " + std::to_string(i)));
        spell.set("icon_id", Number(i));
        PutJson(pub, "spells", i, spell);
    }
    for (int i = 1; i <= 3; ++i) {
        JsonValue cls = JsonValue::Object();
        cls.set("name", Text("Class " + std::to_string(i)));
        PutJson(pub, "classes", i, cls);
    }
    number = 0;
    for (const Shop& shop : ReoservShops()) {
        JsonValue value = JsonValue::Object();
        value.set("behavior_id", Number(shop.vendor));
        value.set("name", Text(shop.name));
        JsonValue& trades = value.set("trades", JsonValue::Array());
        for (const Trade& t : shop.trades) {
            JsonValue& trade = trades.push(JsonValue::Object());
            trade.set("item_id", Number(t.item));
            trade.set("buy_price", Number(t.buy));
            trade.set("sell_price", Number(t.sell));
            trade.set("max_amount", Number(t.maxAmount));
        }
        JsonValue& crafts = value.set("crafts", JsonValue::Array());
        for (const Craft& c : shop.crafts) {
            JsonValue& craft = crafts.push(JsonValue::Object());
            craft.set("itemId", Number(c.item)); // REOSERV's own spelling of this one key
            JsonValue& ingredients = craft.set("ingredients", JsonValue::Array());
            for (const auto& [item, amount] : c.ingredients) {
                JsonValue& ingredient = ingredients.push(JsonValue::Object());
                ingredient.set("item_id", Number(item));
                ingredient.set("amount", Number(amount));
            }
        }
        PutJson(pub, "shops", ++number, value);
    }
    number = 0;
    for (const Master& master : ReoservMasters()) {
        JsonValue value = JsonValue::Object();
        value.set("behavior_id", Number(master.vendor));
        value.set("name", Text(master.name));
        JsonValue& skills = value.set("skills", JsonValue::Array());
        for (const Skill& k : master.skills) {
            JsonValue& skill = skills.push(JsonValue::Object());
            skill.set("id", Number(k.spell));
            skill.set("level_requirement", Number(k.levelReq));
            skill.set("class_requirement", Number(k.classReq));
            skill.set("price", Number(k.price));
            JsonValue& spells = skill.set("skill_requirements", JsonValue::Array());
            for (const std::int64_t spell : k.spellReqs) {
                spells.push(Number(spell));
            }
            constexpr std::array<std::string_view, 6> kStats = {"str", "int", "wis", "agi", "con", "cha"};
            for (std::size_t i = 0; i < kStats.size(); ++i) {
                skill.set(std::string(kStats[i]) + "_requirement", Number(k.statReqs[i]));
            }
        }
        PutJson(pub, "skill_masters", ++number, value);
    }
    number = 0;
    for (const Inn& inn : ReoservInns()) {
        JsonValue value = JsonValue::Object();
        value.set("behavior_id", Number(inn.vendor));
        value.set("name", Text(inn.name));
        value.set("alternate_spawn_enabled", JsonValue::Bool(inn.alternateLevel > 0));
        JsonValue& questions = value.set("questions", JsonValue::Array());
        for (std::size_t i = 0; i < inn.questions.size(); ++i) {
            JsonValue& question = questions.push(JsonValue::Object());
            question.set("question", Text(inn.questions[i]));
            question.set("answer", Text(inn.answers[i]));
        }
        const std::array<std::pair<std::string, Place>, 3> places = {
            {{"spawn", inn.spawn}, {"sleep", inn.sleep}, {"alternate_spawn", inn.alternate}}};
        for (const auto& [prefix, place] : places) {
            value.set(prefix + "_map", Number(place.map));
            value.set(prefix + "_x", Number(place.x));
            value.set(prefix + "_y", Number(place.y));
        }
        PutJson(pub, "inns", ++number, value);
    }
}

} // namespace

std::string Encode(std::int64_t value, int width)
{
    std::int64_t limit = 1;
    for (int i = 0; i < width; ++i) {
        limit *= 253;
    }
    if (width < 1 || value < 0 || value > limit - 1) {
        throw std::out_of_range(std::to_string(value) + " does not fit " + std::to_string(width) + " byte(s)");
    }
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || i == 0) {
            out += static_cast<char>(value % 253 + 1);
            value /= 253;
        } else {
            out += static_cast<char>(254);
        }
    }
    return out;
}

std::size_t FixedBytes(std::string_view kind)
{
    if (kind == "eif") {
        return 58;
    }
    if (kind == "enf") {
        return 39;
    }
    if (kind == "esf") {
        return 51;
    }
    if (kind == "ecf") {
        return 14;
    }
    throw std::invalid_argument("no client pub kind " + std::string(kind));
}

std::string Record(std::string_view kind, std::string_view name, const Fields& fields, std::string_view shout)
{
    std::string fixed(FixedBytes(kind), Encode(0, 1)[0]);
    for (const auto& [offset, field] : fields) {
        fixed.replace(offset, static_cast<std::size_t>(field.second), Encode(field.first, field.second));
    }
    if (kind == "esf") {
        return Size1(name.size()) + Size1(shout.size()) + std::string(name) + std::string(shout) + fixed;
    }
    return Size1(name.size()) + std::string(name) + fixed;
}

std::string Header(std::string_view kind, std::int64_t count, std::int64_t version)
{
    return Upper(kind) + Encode(7, 2) + Encode(9, 2) + Encode(count, 2) + Encode(version, 1);
}

void WritePub(const fs::path& folder, const std::string& fileName, std::string_view kind,
              const std::vector<std::string>& records, std::size_t perFile, std::int64_t version)
{
    fs::create_directories(folder);
    const std::string head = Header(kind, static_cast<std::int64_t>(records.size()), version);
    const std::size_t per = perFile == 0 ? std::max<std::size_t>(records.size(), 1) : perFile;
    const std::size_t at = fileName.find("001");
    int number = 1;
    for (std::size_t start = 0; start < std::max<std::size_t>(records.size(), 1); start += per, ++number) {
        const std::string name =
            number == 1 ? fileName : fileName.substr(0, at) + Numbered(number, 3) + fileName.substr(at + 3);
        std::string data = head;
        for (std::size_t i = start; i < std::min(start + per, records.size()); ++i) {
            data += records[i];
        }
        WriteBytes(folder / name, data);
    }
}

std::string Npc(std::string_view name, int type, int vendor)
{
    return Record("enf", name,
                  {{kEnfType.first, {type, kEnfType.second}}, {kEnfVendor.first, {vendor, kEnfVendor.second}}});
}

std::string Emf(int width, int height, const std::vector<Spawn>& npcs)
{
    std::string head(46, Encode(0, 1)[0]);
    head.replace(0, 3, "EMF");
    head.replace(3, 2, Encode(1, 2));
    head.replace(5, 2, Encode(1, 2));
    head.replace(37, 1, Encode(width - 1, 1));
    head.replace(38, 1, Encode(height - 1, 1));
    head.replace(42, 1, Encode(1, 1));
    std::string out = head + Size1(npcs.size());
    for (const Spawn& spawn : npcs) {
        out +=
            Encode(spawn.x, 1) + Encode(spawn.y, 1) + Encode(spawn.npc, 2) + Encode(7, 1) + Encode(1, 2) + Encode(1, 1);
    }
    return out + Encode(0, 1) + Encode(0, 1) + Encode(0, 1) + Encode(0, 1);
}

void WriteBytes(const fs::path& path, std::string_view bytes)
{
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path());
    }
    // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

std::string EmptyBoards()
{
    std::string out;
    for (int i = 0; i < 8; ++i) {
        out += "\x04\xfe\xfe\xfe";
    }
    for (int i = 0; i < 8; ++i) {
        out += "\x01\xfe\xff";
    }
    return out;
}

const std::vector<NpcSpec>& Npcs()
{
    static const std::vector<NpcSpec> npcs = {
        {"Rat", 1, 0},
        {"Potion seller", kNpcShop, 3},
        {"Smith", kNpcShop, 5},
        {"Wise man", kNpcSkills, 2},
        {"Innkeeper Aeven", kNpcInn, 3},
        {"Innkeeper Newb", kNpcInn, 1},
        {"Innkeeper Lost", kNpcInn, 0},
        {"Goat", 1, 0},
        {"Old man", kNpcQuest, 1}, // quest NPCs: talking to one starts the quest numbered by its vendor id
        {"Farmer", kNpcQuest, 2},
        {"Guard", kNpcQuest, 3},
        {"Hermit", kNpcQuest, 4},
        {"Scribe", kNpcQuest, 6},
        {"Hunter", kNpcQuest, 7},
    };
    return npcs;
}

std::string TextField(std::string_view value)
{
    return Size1(value.size()) + std::string(value);
}

std::string WriteShops(const std::vector<Shop>& shops)
{
    std::string out = "ESF";
    for (const Shop& s : shops) {
        out += Encode(s.vendor, 2) + TextField(s.name) + Encode(s.minLevel, 1) + Encode(s.maxLevel, 1);
        out += Encode(s.classReq, 1) + Encode(static_cast<std::int64_t>(s.trades.size()), 2) + Size1(s.crafts.size());
        for (const Trade& t : s.trades) {
            out += Encode(t.item, 2) + Encode(t.buy, 3) + Encode(t.sell, 3) + Encode(t.maxAmount, 1);
        }
        for (const Craft& c : s.crafts) {
            out += Encode(c.item, 2);
            for (const auto& [item, amount] : c.ingredients) {
                out += Encode(item, 2) + Encode(amount, 1);
            }
        }
    }
    return out;
}

std::string WriteMasters(const std::vector<Master>& masters)
{
    std::string out = "EMF";
    for (const Master& m : masters) {
        out += Encode(m.vendor, 2) + TextField(m.name) + Encode(m.minLevel, 1) + Encode(m.maxLevel, 1);
        out += Encode(m.classReq, 1) + Encode(static_cast<std::int64_t>(m.skills.size()), 2);
        for (const Skill& s : m.skills) {
            out += Encode(s.spell, 2) + Encode(s.levelReq, 1) + Encode(s.classReq, 1) + Encode(s.price, 4);
            for (const std::int64_t spell : s.spellReqs) {
                out += Encode(spell, 2);
            }
            for (const std::int64_t stat : s.statReqs) {
                out += Encode(stat, 2);
            }
        }
    }
    return out;
}

std::string WriteInns(const std::vector<Inn>& inns)
{
    std::string out = "EID";
    for (const Inn& i : inns) {
        out += Encode(i.vendor, 2) + TextField(i.name);
        for (const Place& place : {i.spawn, i.sleep}) {
            out += Encode(place.map, 2) + Encode(place.x, 1) + Encode(place.y, 1);
        }
        out += Encode(i.alternateLevel, 1);
        out += Encode(i.alternate.map, 2) + Encode(i.alternate.x, 1) + Encode(i.alternate.y, 1);
        for (std::size_t q = 0; q < i.questions.size(); ++q) {
            out += TextField(i.questions[q]) + TextField(i.answers[q]);
        }
    }
    return out;
}

std::string WriteDrops(const std::map<std::int64_t, std::vector<Drop>>& drops)
{
    std::string out = "EDF";
    for (const auto& [npc, list] : drops) {
        out += Encode(npc, 2) + Encode(static_cast<std::int64_t>(list.size()), 2);
        for (const Drop& d : list) {
            out += Encode(d.item, 2) + Encode(d.minAmount, 3) + Encode(d.maxAmount, 3) + Encode(d.rate, 2);
        }
    }
    return out;
}

std::string WriteTalk(const std::vector<Talk>& talk)
{
    std::string out = "ETF";
    for (const Talk& t : talk) {
        out += Encode(t.npc, 2) + Encode(t.rate, 1) + Size1(t.messages.size());
        for (const std::string& message : t.messages) {
            out += TextField(message);
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> ReoservServerPubs()
{
    return {{std::string(kShopsFile), WriteShops(ReoservShops())},
            {std::string(kMastersFile), WriteMasters(ReoservMasters())},
            {std::string(kInnsFile), WriteInns(ReoservInns())},
            {std::string(kDropsFile), WriteDrops(ReoservDrops())},
            {std::string(kTalkFile), WriteTalk(ReoservTalk())}};
}

void MakeBase(const fs::path& folder)
{
    fs::create_directories(folder / "cache");
    WriteBytes(folder / "config" / "server.ini",
               "servername=Base Server\r\nport=8090\r\nmaxplayers=100\r\nmaxmaps=3\r\nmaxquests=250\r\n"
               "joinmessage=Welcome to the base\r\nstartmap=1\r\nstartx=1\r\nstarty=1\r\n");
    WriteBytes(folder / "config" / "news.ini", "base news one\r\nbase news two\r\n");
    WriteBytes(folder / "config" / "serial.ini", "serial=base\r\n");
    const fs::path pub = folder / "pub";
    std::vector<std::string> items;
    for (int i = 1; i <= 3; ++i) {
        items.push_back(Record("eif", "Base item " + std::to_string(i)));
    }
    WritePub(pub, "dat001.eif", "eif", items);
    WritePub(pub, "dat002.eif", "eif", {Record("eif", "Stale part")});
    WritePub(pub, "dtn001.enf", "enf", {Npc("Base npc")});
    WritePub(pub, "dsl001.esf", "esf", {Record("esf", "Base spell", {}, "base!")});
    WritePub(pub, "dat001.ecf", "ecf", {Record("ecf", "Base class")});
    constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kServerPubs = {
        {{kShopsFile, "ESF"}, {kMastersFile, "EMF"}, {kInnsFile, "EID"}, {kDropsFile, "EDF"}, {kTalkFile, "ETF"}}};
    for (const auto& [name, magic] : kServerPubs) {
        WriteBytes(pub / name, std::string(magic) + "base");
    }
    WriteBytes(pub / "dbb001.ebf", EmptyBoards());
    for (const int id : {1, 2, 3}) {
        WriteBytes(folder / "maps" / MapName(id), Emf(5, 5));
    }
    WriteBytes(folder / "quests" / "00001.txt", "Main\r\n{\r\nquestname \"Base\"\r\nversion 1\r\n}\r\n");
}

void MakeEoserv(const fs::path& folder, std::string_view kind, const fs::path& quests)
{
    for (const auto& [rel, text] : EoservConfig(kind)) {
        WriteBytes(folder / rel, text);
    }
    const fs::path data = folder / "data";
    const fs::path pub = data / "pub";
    WritePub(pub, "dat001.eif", "eif", Items());
    WritePub(pub, "dtn001.enf", "enf", NpcRecords(), 5);
    WritePub(pub, "dsl001.esf", "esf", Spells());
    std::vector<std::string> classes = Classes();
    classes.push_back(Record("ecf", "eof"));
    WritePub(pub, "dat001.ecf", "ecf", classes, 0, 0);
    for (const int id : {1, 2}) {
        WriteBytes(data / "maps" / MapName(id), Emf(8, 8, {{1, 1, 1}}));
    }
    WriteBytes(data / "shops.ini", kShops);
    WriteBytes(data / "skills.ini", kSkills);
    WriteBytes(data / "drops.ini", kDrops);
    WriteBytes(data / "home.ini",
               std::string(kHomes) + (kind == "etheos" ? "race.0 = aeven\naeven.sleep = 2,7,7\n" : ""));
    WriteBytes(data / "news.txt", kNews);
    WriteBytes(data / "arenas.ini", kEoservArenas);
    WriteBytes(data / "formulas.ini", "# formulas\n");
    CopyQuests(quests, data / "quests");
    if (kind == "etheos") {
        WriteBytes(data / "speech.ini", "8.frequency = 60s\n8.chance = 90%\n8.speech.1 = Beh\n");
    }
}

void MakeReoserv(const fs::path& folder, bool jsonPubs, const fs::path& quests)
{
    std::string toml(kReoservToml);
    if (jsonPubs) {
        const std::string_view off = "generate_pub = false";
        toml.replace(toml.find(off), off.size(), "generate_pub = true");
    }
    WriteBytes(folder / "config" / "Config.toml", toml);
    WriteBytes(folder / "config" / "Arenas.ron", kReoservArenas);
    for (const std::string_view name : {"Formulas.ron", "GlobalDrops.ron", "Commands.ron"}) {
        WriteBytes(folder / "config" / name, "(\n)\n");
    }
    WriteBytes(folder / "config" / "lang" / "en.ron", "(\n)\n");
    const fs::path data = folder / "data";
    const fs::path pub = data / "pub";
    if (jsonPubs) {
        ReoservJsonPubs(pub);
    } else {
        WritePub(pub, "dat001.eif", "eif", Items());
        WritePub(pub, "dtn001.enf", "enf", NpcRecords());
        WritePub(pub, "dsl001.esf", "esf", Spells());
        WritePub(pub, "dat001.ecf", "ecf", Classes());
        for (const auto& [name, bytes] : ReoservServerPubs()) {
            WriteBytes(pub / name, bytes);
        }
    }
    for (const std::string_view name : {"00001.emf", "00002.emf", "5.emf"}) {
        WriteBytes(data / "maps" / name, Emf(8, 8, {{1, 1, 1}}));
    }
    WriteBytes(data / "news.txt", kReoservNews);
    CopyQuests(quests, data / "quests", {{"00007.eqf", "7.eqf"}}); // REOSERV reads any number as the name
}

fs::path QuestFixtures()
{
    return fs::path(VERITY_SOURCE_DIR) / "tests" / "fixtures" / "import" / "quests";
}

} // namespace verity::worldfixture
