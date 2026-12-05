// verity-worldtool's converted server pubs, each read back as the original's loader reads it: EOSERV's shops, drops,
// homes and etheos's speech.ini (EOSERV_IMPORT.md 5), and REOSERV's world (5 and 7.2): Config.toml, the server pubs
// laid out again by vendor id, drops converted to the original's single roll, UTF-8 text, the RON files reported,
// and its JSON pubs (generate_pub = true), built as REOSERV builds them at start-up.
#include "world_program.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <set>
#include <tuple>

namespace {

using namespace verity::worldprogram;
using verity::tools::JsonValue;

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

bool AnyDetail(const std::vector<Json>& issues, std::string_view part)
{
    return std::any_of(issues.begin(), issues.end(),
                       [part](const Json& issue) { return Contains(issue["detail"].Str(), part); });
}

bool AnyKey(const std::vector<Json>& issues, std::string_view key)
{
    return std::any_of(issues.begin(), issues.end(), [key](const Json& issue) { return issue["key"].Str() == key; });
}

using Clamp = std::tuple<std::string, std::int64_t, std::int64_t>; // field, value, used

std::set<Clamp> Clamped(const Json& report)
{
    std::set<Clamp> out;
    for (const Json& issue : Issues(report, "value_clamped")) {
        out.insert({issue["field"].Str(), issue["value"].Int(), issue["used"].Int()});
    }
    return out;
}

std::vector<std::int64_t> Rates(const std::vector<fx::Drop>& drops)
{
    std::vector<std::int64_t> rates;
    rates.reserve(drops.size());
    for (const fx::Drop& drop : drops) {
        rates.push_back(drop.rate);
    }
    return rates;
}

class ShopTest : public ProgramTest {
protected:
    std::vector<fx::Shop> Shops() const { return ReadShops(Read("pub/dts001.esf")); }
};

TEST_F(ShopTest, Version2ByVendorId)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss"});
    const std::vector<fx::Shop> shops = Shops();
    ASSERT_EQ(shops.size(), 5u);
    for (std::size_t i = 0; i < shops.size(); ++i) {
        EXPECT_EQ(shops[i].vendor, static_cast<std::int64_t>(i + 1)); // vendor V at index V - 1
    }
    const fx::Shop& potion = shops[2];
    EXPECT_EQ(potion.name, "Potion Shop");
    EXPECT_EQ(potion.trades, (std::vector<fx::Trade>{{2, 100, 50, 100}, {3, 200, 100, 100}, {4, 16194276, 10, 100}}));
    ASSERT_EQ(potion.crafts.size(), 1u);
    EXPECT_EQ(potion.crafts[0].ingredients, (decltype(potion.crafts[0].ingredients){{{2, 5}, {3, 1}, {0, 0}, {0, 0}}}));
    EXPECT_EQ(shops[4].trades.at(0).buy, 1000); // "1k"
    EXPECT_TRUE(shops[0].trades.empty());
    const std::set<Clamp> clamped = Clamped(run.Report());
    EXPECT_TRUE(clamped.contains({"MaxShopBuy", 250, 100}));
    EXPECT_TRUE(clamped.contains({"buy price", 20000000, 16194276}));
}

TEST_F(ShopTest, Version1ByNpcId)
{
    Source();
    Write("data/shops.ini", "Version = 1\n2.name = Potions\n2.trade = 2,10,5\n3.name = Smith\n"
                            "3.trade = 7,1,1\n1.name = Rat shop\n1.trade = 9,9,9\n");
    Write("config/misc.ini", "MaxShopBuy = 4\n");
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const std::vector<fx::Shop> shops = Shops();
    ASSERT_GE(shops.size(), 6u);
    EXPECT_EQ(shops[2].name, "Potions"); // NPC 2 has vendor 3
    EXPECT_EQ(shops[4].name, "Smith");   // NPC 3 has vendor 5
    EXPECT_EQ(shops[2].trades.at(0).maxAmount, 4);
    const std::vector<Json> assigned = Issues(run.Report(), "vendor_id_assigned"); // NPC 1 (vendor 0) gets its own
    ASSERT_EQ(assigned.size(), 1u);
    EXPECT_EQ(assigned[0]["npc"].Int(), 1);
    EXPECT_EQ(assigned[0]["vendor"].Int(), 6);
    EXPECT_EQ(shops[5].name, "Rat shop");
    EXPECT_EQ(Pub("enf", to / "pub").Field(0, fx::kEnfVendor), 6); // in the converted ENF too
}

TEST_F(ShopTest, ALastShopTheLoaderWouldNotRead)
{
    // Found by the mutation run: a last shop with no name and no trades is 9 bytes, which the loader never reads.
    Source();
    Write("data/shops.ini", "Version = 2\n3.name = Potions\n3.trade = 2,10,5\n5.name =\n");
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    std::vector<std::int64_t> vendors;
    for (const fx::Shop& shop : Shops()) {
        vendors.push_back(shop.vendor);
    }
    EXPECT_EQ(vendors, (std::vector<std::int64_t>{1, 2, 3}));
}

TEST_F(ShopTest, AListThatIsNotWhole)
{
    Source();
    Write("data/shops.ini", "Version = 2\n3.name = Broken\n3.trade = 2,100\n");
    const ImportRun run = RunImport({"--accept-loss"});
    EXPECT_TRUE(Shops().at(2).trades.empty());
    std::vector<Json> dropped;
    for (const Json& issue : Issues(run.Report(), "field_dropped")) {
        if (issue["file"].Str() == "data/shops.ini") {
            dropped.push_back(issue);
        }
    }
    ASSERT_EQ(dropped.size(), 1u);
    EXPECT_EQ(dropped[0]["severity"].Str(), "loss");
    EXPECT_EQ(dropped[0]["key"].Str(), "3");
    EXPECT_TRUE(Contains(dropped[0]["detail"].Str(), "sells and crafts nothing")) << dropped[0]["detail"].Str();
}

TEST_F(ShopTest, ADropListThatIsNotWholeIsALoss)
{
    Source();
    Write("data/drops.ini", "3 = 9,1,3\n");
    const ImportRun run = RunImport();
    EXPECT_EQ(run.code, 3); // not accepted: a loss
    std::vector<Json> dropped;
    for (const Json& issue : Issues(run.Report(), "field_dropped")) {
        if (issue["key"].Str() == "3") {
            dropped.push_back(issue);
        }
    }
    ASSERT_EQ(dropped.size(), 1u);
    EXPECT_EQ(dropped[0]["severity"].Str(), "loss");
    EXPECT_EQ(dropped[0]["lost"].Str(), "9,1,3");
    EXPECT_TRUE(Contains(dropped[0]["detail"].Str(), "drops nothing")) << dropped[0]["detail"].Str();
}

class DropTest : public ProgramTest {
protected:
    std::map<std::int64_t, std::vector<fx::Drop>> Drops() const { return ReadDrops(Read("pub/dtd001.edf")); }
};

TEST_F(DropTest, Mode3Odds)
{
    Source();
    Write("data/drops.ini", "1 = 2,3,4,0.5, 1,1,10,50\n8 = 5,1,1,60, 6,1,1,60, 7,1,1,0.0001\n2 = 1,1,1,33.3333\n");
    ImportRun run = RunImport({"--accept-loss"});
    auto drops = Drops();
    // The original's first drop also takes roll 0 (sum >= roll, Npcvalues.cpp GetDrop): its rate is one less.
    EXPECT_EQ(Rates(drops[1]), (std::vector<std::int64_t>{319, 32000})); // under 100%: x 640, nothing else drops
    const std::vector<std::int64_t> rates8 = Rates(drops[8]);
    std::int64_t sum = 0;
    for (const std::int64_t rate : rates8) {
        sum += rate;
    }
    EXPECT_EQ(sum, 63999); // over 100%: scaled to all 64,000 rolls, one roll
    ASSERT_EQ(rates8.size(), 3u);
    EXPECT_EQ(rates8[0], 31999); // the minimum of 1 comes off a tie
    EXPECT_EQ(rates8[1], 31999);
    EXPECT_EQ(rates8[2], 1);               // a chance stays a chance
    EXPECT_EQ(drops[2].at(0).rate, 21332); // 21,333 rolls
    const std::vector<Json> changed = Issues(run.Report(), "drop_odds_changed");
    ASSERT_EQ(changed.size(), 1u);
    EXPECT_EQ(changed[0]["key"].Str(), "8");
    EXPECT_EQ(changed[0]["value"].Str(), "0.0001%");                       // 1 in 64,000 is 10x that
    const std::vector<Json> kept = Issues(run.Report(), "drop_odds_kept"); // the mode, said once
    ASSERT_EQ(kept.size(), 1u);
    EXPECT_EQ(kept[0]["severity"].Str(), "info");
    EXPECT_EQ(kept[0]["key"].Str(), "DropRateMode");
    EXPECT_TRUE(Contains(kept[0]["detail"].Str(), "DropRateMode 3: EOSERV's odds kept")) << kept[0]["detail"].Str();
    EXPECT_TRUE(Contains(kept[0]["detail"].Str(), "chances over 100% scaled in proportion for 1 npc(s)"));
    Write("data/drops.ini", "1 = 2,3,4,0.5, 1,1,10,50\n");
    fs::remove_all(to);
    run = RunImport({"--accept-loss"});
    EXPECT_TRUE(Contains(Issues(run.Report(), "drop_odds_kept").at(0)["detail"].Str(), "no scaling was needed"));
}

TEST_F(DropTest, AnAmountOf0AndAChanceOf0)
{
    // EOSERV gives nothing when the amount rolls 0 (abort_drop), and the original nothing for a min of 0: a min of 0
    // becomes 1 and the chance loses the share of rolling 0. A drop that can never come is left out.
    Source();
    Write("data/drops.ini", "3 = 9,0,3,40, 8,1,1,0, 7,0,0,10, 6,2,2,10\n");
    const ImportRun run = RunImport({"--accept-loss"});
    EXPECT_EQ(Drops()[3], (std::vector<fx::Drop>{{9, 1, 3, 19199}, {6, 2, 2, 6400}}));
    std::vector<std::string> leftOut;
    for (const Json& issue : Issues(run.Report(), "defaulted")) {
        if (issue["key"].Str() == "3") {
            leftOut.push_back(issue["detail"].Str());
        }
    }
    ASSERT_EQ(leftOut.size(), 2u);
    EXPECT_TRUE(Contains(leftOut[0], "item 8 (0.0%) never drops")) << leftOut[0];
}

TEST_F(DropTest, Modes1And2ChangeTheOdds)
{
    Source();
    Write("config/misc.ini", "DropRateMode = 1\n");
    const ImportRun run = RunImport({"--accept-loss"});
    const std::vector<Json> changed = Issues(run.Report(), "drop_odds_changed");
    ASSERT_EQ(changed.size(), 1u);
    EXPECT_TRUE(Issues(run.Report(), "drop_odds_kept").empty()); // the mode is a loss here, not kept
    EXPECT_EQ(changed[0]["key"].Str(), "DropRateMode");
    EXPECT_TRUE(Contains(changed[0]["detail"].Str(), "EOSERV rolled each drop separately"));
    EXPECT_TRUE(Contains(changed[0]["detail"].Str(), "at most one drop per kill"));
    EXPECT_EQ(Rates(Drops()[1]), (std::vector<std::int64_t>{317, 63682})); // 0.5% and 100%: over 100%, one roll
}

class HomeTest : public ProgramTest {
protected:
    std::vector<fx::Inn> Inns() const { return ReadInns(Read("pub/din001.eid")); }
    std::map<std::string, std::int64_t> Homes() const
    {
        const JsonValue map = ParseJson(Read("import/world-map.json"));
        std::map<std::string, std::int64_t> homes;
        for (const std::string& key : Json(&map)["homes"].Keys()) {
            homes[key] = Json(&map)["homes"][key].Int();
        }
        return homes;
    }
};

TEST_F(HomeTest, InnsByVendorAndTheLevelTiers)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss"});
    const std::vector<fx::Inn> inns = Inns();
    EXPECT_EQ(Homes(), (std::map<std::string, std::int64_t>{{"newbland", 0}, {"aeven", 2}, {"camp", 3}}));
    ASSERT_GE(inns.size(), 4u);
    EXPECT_EQ(inns[0].name, "Wanderer"); // level.0, then level.10 from level 10 on
    EXPECT_EQ(inns[0].spawn, (fx::Place{1, 3, 4}));
    EXPECT_EQ(inns[0].alternateLevel, 10);
    EXPECT_EQ(inns[0].alternate, (fx::Place{2, 5, 6}));
    EXPECT_EQ(inns[0].questions[0], "Is this the start?");
    EXPECT_EQ(inns[1].name, ""); // no inn for vendor 2
    EXPECT_EQ(inns[1].spawn, (fx::Place{1, 3, 4}));
    EXPECT_EQ(inns[2].vendor, 3);
    EXPECT_EQ(inns[2].name, "Aeven");
    EXPECT_EQ(inns[2].answers, (std::array<std::string, 3>{"A1", "A2", "A3"}));
    EXPECT_EQ(inns[3].name, "Camp");
    EXPECT_EQ(Issues(run.Report(), "level_tiers_not_carried").at(0)["lost"].Strings(),
              std::vector<std::string>{"level.20 = camp"});
}

TEST_F(HomeTest, Conflicts)
{
    Source();
    Write("data/home.ini", "Version = 2\nhome.location = 1,1,1\nhome.innkeeper = 3\na.location = 2,2,2\n"
                           "a.innkeeper = 3\nb.location = 3,3,3\nb.innkeeper = 1\nlevel.0 = home\n");
    const ImportRun run = RunImport({"--accept-loss"});
    std::vector<std::string> keys;
    for (const Json& issue : Issues(run.Report(), "inn_index_conflict")) {
        keys.push_back(issue["key"].Str());
    }
    EXPECT_EQ(keys, (std::vector<std::string>{"a.innkeeper", "b.innkeeper"}));
    const auto homes = Homes();
    EXPECT_EQ(homes.at("home"), 2); // the default home's citizens: its inn, vendor 3
    EXPECT_GT(homes.at("a"), 2);
    EXPECT_EQ(Inns().at(0).spawn, (fx::Place{1, 1, 1})); // the default spawn: a copy of the default home's
}

TEST_F(HomeTest, Version1InnkeeperWithVendor0)
{
    Source();
    Write("data/home.ini", "Version = 1\nlost.location = 2,9,9\nlost.innkeeper = 7\nlevel.0 = lost\n");
    const ImportRun run = RunImport({"--accept-loss"});
    const std::vector<Json> assigned = Issues(run.Report(), "vendor_id_assigned");
    ASSERT_EQ(assigned.size(), 1u);
    EXPECT_EQ(assigned[0]["npc"].Int(), 7); // past the inns' vendors 3 and 1
    EXPECT_EQ(assigned[0]["vendor"].Int(), 4);
    EXPECT_EQ(Homes(), (std::map<std::string, std::int64_t>{{"lost", 3}}));
    EXPECT_EQ(Inns().at(3).spawn, (fx::Place{2, 9, 9}));
}

TEST_F(HomeTest, EtheosSleepAndRaceSpawns)
{
    Source("etheos");
    const ImportRun run = RunImport({"--accept-loss"}, "etheos");
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(run.Report()["source"]["schema"].Str(), "etheos-0.7");
    EXPECT_EQ(Inns().at(2).sleep, (fx::Place{2, 7, 7}));
    EXPECT_EQ(Issues(run.Report(), "race_spawns_not_carried").at(0)["lost"].Strings(),
              std::vector<std::string>{"race.0 = aeven"});
}

// etheos's speech.ini as pub/ttd001.etf (EOSERV_IMPORT.md 5).
class SpeechTest : public ProgramTest {};

TEST_F(SpeechTest, ChancePhrasesAndFrequency)
{
    Source("etheos");
    Write("data/speech.ini", "8.frequency = 60s\n8.chance = 90%\n8.speech.1 = Beh\n8.speech.2 = Behhh\n"
                             "8.speech.4 = never read: 3 is missing\n2.chance = 0.255\n2.speech.1 = Potions!\n"
                             "1.chance = 150%\n1.speech.1 = Squeak\n5.frequency = 2m\n5.chance = 10%\n"
                             "40.chance = 50%\n40.speech.1 = no such npc\n");
    const ImportRun run = RunImport({"--accept-loss"}, "etheos");
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(ReadTalk(Read("pub/ttd001.etf")),
              (std::vector<fx::Talk>{{1, 100, {"Squeak"}}, {2, 26, {"Potions!"}}, {8, 90, {"Beh", "Behhh"}}}));
    EXPECT_EQ(Issues(run.Report(), "speech_frequency_not_carried").at(0)["lost"].Strings(),
              (std::vector<std::string>{"5.frequency = 2m", "8.frequency = 60s"}));
    EXPECT_TRUE(Clamped(run.Report()).contains({"speech chance", 150, 100}));
    EXPECT_TRUE(AnyKey(Issues(run.Report(), "defaulted"), "40"));
    EXPECT_EQ(Counts(run.Report(), "speech"), (std::array<std::int64_t, 3>{5, 3, 2}));
}

TEST_F(SpeechTest, EoservHasNoTalk)
{
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    EXPECT_EQ(Read("pub/ttd001.etf"), "ETF");
}

std::string ReadGolden(const std::string& name)
{
    return ReadBytes(fs::path(VERITY_SOURCE_DIR) / "tests" / "fixtures" / "import" / "world" / name);
}

// A serv_*.epf file as REOSERV's load_pub reads one: the magic, two shorts, the count, a char, the records.
std::string Epf(std::string_view magic, std::int64_t count, const std::string& body)
{
    return std::string(magic) + fx::Encode(1, 2) + fx::Encode(1, 2) + fx::Encode(count, 2) + fx::Encode(0, 1) + body;
}

class ReoservTest : public ProgramTest {
protected:
    void SetUp() override
    {
        ProgramTest::SetUp();
        src = tmp / "reoserv";
        fx::MakeReoserv(src);
    }
    ImportRun Reo() { return RunImport({"--accept-loss"}, "reoserv"); }
    fs::path PubPath(std::string_view name) const { return src / "data" / "pub" / name; }
    void WriteDrops(const std::string& data) const { fx::WriteBytes(PubPath(fx::kDropsFile), data); }
};

TEST_F(ReoservTest, WorldMapMatchesTheGoldenFile)
{
    ASSERT_EQ(Reo().code, 0);
    const JsonValue golden = ParseJson(ReadGolden("world-map-reoserv.json"));
    EXPECT_TRUE(SameJson(ParseJson(Read("import/world-map.json")), golden)) << Read("import/world-map.json");
    const Json homes = Json(&golden)["homes"];
    EXPECT_EQ(homes.Size(), 3u);
    EXPECT_EQ(homes["Aeven"].Int(), 2);
    EXPECT_EQ(homes["Wanderer"].Int(), 0);
    EXPECT_EQ(homes["Camp"].Int(), 3);
    EXPECT_EQ(RunTool({"verify", "--server", Text(to)}).code, 0);
}

TEST_F(ReoservTest, ServerPubsByVendorId)
{
    const ImportRun run = Reo();
    const std::vector<fx::Shop> shops = ReadShops(Read("pub/dts001.esf"));
    std::vector<std::pair<std::int64_t, std::string>> named;
    named.reserve(shops.size());
    for (const fx::Shop& shop : shops) {
        named.emplace_back(shop.vendor, shop.name);
    }
    EXPECT_EQ(named, (std::vector<std::pair<std::int64_t, std::string>>{
                         {1, ""}, {2, ""}, {3, "Potion Shop"}, {4, ""}, {5, "Smithy"}}));
    EXPECT_EQ(shops.at(4).trades.at(0).maxAmount, 100); // 200 at once: the original bans over 100
    const Json clamped = Issues(run.Report(), "value_clamped").at(0);
    EXPECT_EQ(Clamp(clamped["field"].Str(), clamped["value"].Int(), clamped["used"].Int()),
              Clamp("max amount", 200, 100));
    EXPECT_EQ(ReadMasters(Read("pub/dsm001.emf")).at(1).name, "Anundo");
    const std::vector<fx::Inn> inns = ReadInns(Read("pub/din001.eid"));
    std::vector<std::pair<std::string, std::int64_t>> innNames;
    innNames.reserve(inns.size());
    for (const fx::Inn& inn : inns) {
        innNames.emplace_back(inn.name, inn.vendor);
    }
    EXPECT_EQ(innNames,
              (std::vector<std::pair<std::string, std::int64_t>>{{"Wanderer", 0}, {"", 2}, {"Aeven", 3}, {"Camp", 0}}));
    EXPECT_EQ(inns.at(0).alternateLevel, 1); // REOSERV: level > 0
    EXPECT_EQ(inns.at(0).alternate, (fx::Place{2, 5, 6}));
    EXPECT_EQ(inns.at(1).spawn, (fx::Place{1, 3, 4}));
    EXPECT_EQ(ReadTalk(Read("pub/ttd001.etf")), (std::vector<fx::Talk>{{8, 90, {"Beh", "Behhh"}}}));
}

std::vector<std::pair<std::int64_t, std::int64_t>> ItemRates(const std::vector<fx::Drop>& drops)
{
    std::vector<std::pair<std::int64_t, std::int64_t>> out;
    out.reserve(drops.size());
    for (const fx::Drop& drop : drops) {
        out.emplace_back(drop.item, drop.rate);
    }
    return out;
}

TEST_F(ReoservTest, DropsKeepReoservsOdds)
{
    // REOSERV rolls the rarest (320) first: rand_range(0..64000) has 64,001 values (eolib-rs src/rng.rs, its end
    // included), so it hits with 321 / 64,001, giving 320.995 of the original's 64,000 rolls. The 32000 drop comes
    // only after a miss: 64,000 x 32,001/64,001 x 63,680/64,001 = 31,839.99999. Rounded, 321 and 31,840 rolls, and the
    // original's first drop takes roll 0 as well: rates 320 and 31,840.
    const ImportRun run = Reo();
    auto drops = ReadDrops(Read("pub/dtd001.edf"));
    using Rated = std::vector<std::pair<std::int64_t, std::int64_t>>;
    EXPECT_EQ(ItemRates(drops[1]), (Rated{{2, 320}, {1, 31840}}));
    EXPECT_EQ(ItemRates(drops[8]), (Rated{{5, 6400}})); // 6,401 / 64,001 x 64,000 = 6,400.9
    EXPECT_TRUE(Issues(run.Report(), "drop_odds_changed").empty());
}

TEST_F(ReoservTest, TheRollBounds)
{
    // Rate 0 still hits once in 64,001 (roll 0): one of the original's rolls, which its first drop takes with rate 0.
    // Rate 64,000 always hits: every roll, rate 63,999. A min of 0 rolls an amount of 0 (nothing, and on to the next
    // drop) once in max + 1.
    WriteDrops(
        fx::WriteDrops({{1, {{2, 1, 1, 0}}}, {2, {{3, 1, 1, 64000}}}, {8, {{4, 0, 3, 64000}, {5, 1, 1, 64000}}}}));
    Reo();
    auto drops = ReadDrops(Read("pub/dtd001.edf"));
    EXPECT_EQ(Rates(drops[1]), std::vector<std::int64_t>{0});
    EXPECT_EQ(Rates(drops[2]), std::vector<std::int64_t>{63999});
    EXPECT_EQ(drops[8], (std::vector<fx::Drop>{{4, 1, 3, 47999}, {5, 1, 1, 16000}}));
}

TEST_F(ReoservTest, ASecondDropRecordForAnNpc)
{
    const std::string first = fx::WriteDrops({{8, {{5, 1, 1, 6400}}}});
    const std::string second = fx::WriteDrops({{8, {{6, 2, 2, 100}, {7, 1, 1, 50}}}});
    WriteDrops(first + second.substr(3));
    const ImportRun run = Reo();
    using Rated = std::vector<std::pair<std::int64_t, std::int64_t>>;
    EXPECT_EQ(ItemRates(ReadDrops(Read("pub/dtd001.edf"))[8]), (Rated{{5, 6400}})); // REOSERV finds the first record
    std::vector<Json> dropped;
    for (const Json& issue : Issues(run.Report(), "field_dropped")) {
        if (issue["key"].Str() == "8") {
            dropped.push_back(issue);
        }
    }
    ASSERT_EQ(dropped.size(), 1u);
    EXPECT_TRUE(Contains(dropped[0]["detail"].Str(), "npc 8: a second drop record (2 drop(s): items 6, 7)"))
        << dropped[0]["detail"].Str();
}

TEST_F(ReoservTest, NewsAsReoservSendsIt)
{
    fx::WriteBytes(src / "data" / "news.txt",
                   "  Hello there  \r\n x\r\n#tag\r\n\r\n  indented news  \r\nbroken\rline\r\n");
    Reo();
    // the original's reader skips the leading spaces
    EXPECT_TRUE(Contains(Read("import/server.ini.proposed"), "joinmessage=  Hello there  \r\n"));
    EXPECT_EQ(Read("config/news.ini"), " x\r\n #tag\r\n  \r\n  indented news  \r\nbroken line\r\n");
    fx::WriteBytes(src / "data" / "news.txt", "   \r\nnews\r\n");
    fs::remove_all(to);
    const ImportRun run = Reo();
    EXPECT_FALSE(Contains(Read("import/server.ini.proposed"), "joinmessage"));
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "defaulted"), "welcome line is empty"));
}

TEST_F(ReoservTest, MapsNewsAndConfig)
{
    const ImportRun run = Reo();
    const Json report = run.Report();
    EXPECT_EQ(Names(to / "maps"), (std::vector<std::string>{"00001.emf", "00002.emf", "00005.emf"}));
    EXPECT_TRUE(AnyDetail(Issues(report, "defaulted"), "00003.emf"));             // the base's map 3
    EXPECT_EQ(Read("config/news.ini"), "First news, caf\xe9\r\nSecond news\r\n"); // Windows-1252
    const std::string proposed = Read("import/server.ini.proposed");
    for (const char* line : {"joinmessage=Welcome to Reo ?", "servername=Caf\xe9 Reo", "port=8077", "maxplayers=120",
                             "maxmaps=5", "startmap=2", "startx=6", "starty=7", "jailmap=2", "jaily=2"}) {
        EXPECT_TRUE(Contains(proposed, std::string(line) + "\r\n")) << line;
    }
    EXPECT_EQ(Issues(report, "text_unmappable").at(0)["file"].Str(), "data/news.txt");
    std::map<std::string, std::vector<std::string>> lost;
    for (const Json& issue : Issues(report, "config_not_carried")) {
        lost[issue["file"].Str()] = issue["lost"].Strings();
    }
    EXPECT_EQ(lost["config"],
              (std::vector<std::string>{"config/Commands.ron", "config/GlobalDrops.ron", "config/lang/"}));
    const std::vector<std::string>& toml = lost["config/Config.toml"];
    EXPECT_NE(std::find(toml.begin(), toml.end(), "combat.weapon_ranges"), toml.end());
    EXPECT_TRUE(
        std::none_of(toml.begin(), toml.end(), [](const std::string& key) { return key.starts_with("database."); }));
    EXPECT_TRUE(Issues(report, "arenas_not_carried").empty()); // Arenas.ron is carried (world_program_arenas_test.cpp)
    EXPECT_EQ(Issues(report, "formulas_not_carried").size(), 1u);
    EXPECT_FALSE(Contains(verity::tools::WriteJson(run.report), "not-for-the-report"));
    EXPECT_TRUE(fs::is_regular_file(to / "quests-source" / "00003.eqf"));
    std::string golden = GoldenQuest("00007.txt");
    for (std::size_t at = golden.find("EOSERV"); at != std::string::npos; at = golden.find("EOSERV", at + 7)) {
        golden.replace(at, 6, "REOSERV");
    }
    EXPECT_EQ(Read("quests/00007.txt"), golden);
}

TEST_F(ReoservTest, TheOlderEpfFilesComeFirst)
{
    const auto n = fx::Encode;
    const std::string shop = n(4, 2) + fx::TextField("Epf shop") + n(300, 2) + n(5, 2) + n(0, 1) + n(1, 2) + n(0, 1) +
                             n(9, 2) + n(10, 3) + n(5, 3) + n(50, 1);
    const std::string inn = n(3, 2) + fx::TextField("Epf inn") + n(25, 3) + n(1, 2) + n(2, 1) + n(2, 1) + n(3, 2) +
                            n(4, 1) + n(4, 1) + n(0, 2) + n(0, 2) + n(0, 1) + n(0, 1) + n(1, 1) + fx::TextField("Q?") +
                            fx::TextField("A");
    const std::string drop = n(8, 2) + n(1, 2) + n(5, 2) + n(1, 3) + n(2, 3) + n(5000, 2);
    fx::WriteBytes(PubPath("serv_shops.epf"), Epf("ESF", 1, shop));
    fx::WriteBytes(PubPath("serv_inns.epf"), Epf("EID", 1, inn));
    fx::WriteBytes(PubPath("serv_drops.epf"), Epf("EDF", 1, drop));
    const ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    const std::vector<fx::Shop> shops = ReadShops(Read("pub/dts001.esf"));
    ASSERT_EQ(shops.size(), 4u);
    EXPECT_EQ(shops[3].name, "Epf shop");
    EXPECT_EQ(shops[3].minLevel, 252);
    const std::vector<fx::Inn> inns = ReadInns(Read("pub/din001.eid"));
    ASSERT_GE(inns.size(), 3u);
    EXPECT_EQ(inns[2].name, "Epf inn");
    EXPECT_EQ(inns[2].spawn, (fx::Place{3, 4, 4}));
    EXPECT_EQ(inns[2].sleep, (fx::Place{1, 2, 2}));
    EXPECT_EQ(inns[2].questions[0], "Q?");
    std::vector<std::string> lost;
    for (const Json& issue : Issues(run.Report(), "config_not_carried")) {
        for (const std::string& entry : issue["lost"].Strings()) {
            lost.push_back(entry);
        }
    }
    EXPECT_NE(std::find(lost.begin(), lost.end(), "Epf inn: 25"), lost.end());
    // 5000 in 10,000: REOSERV rate 32000, 32,000.5 of 64,000 rolls
    EXPECT_EQ(ReadDrops(Read("pub/dtd001.edf"))[8].at(0).rate, 31999);
    const std::vector<Json> clamped = Issues(run.Report(), "value_clamped");
    EXPECT_TRUE(std::any_of(clamped.begin(), clamped.end(), [](const Json& issue) {
        return issue["field"].Str() == "min level" && issue["value"].Int() == 300;
    }));
}

TEST_F(ReoservTest, InnConflicts)
{
    fx::WriteBytes(PubPath(fx::kInnsFile), fx::WriteInns({{0, "Wanderer", {1, 3, 4}, {1, 3, 4}, 0, {}, {}, {}},
                                                          {3, "A", {2, 2, 2}, {}, 0, {}, {}, {}},
                                                          {3, "B", {3, 3, 3}, {}, 0, {}, {}, {}},
                                                          {1, "C", {4, 4, 4}, {}, 0, {}, {}, {}}}));
    const ImportRun run = Reo();
    std::vector<std::string> keys;
    for (const Json& issue : Issues(run.Report(), "inn_index_conflict")) {
        keys.push_back(issue["key"].Str());
    }
    EXPECT_EQ(keys, (std::vector<std::string>{"B", "C"}));
    const JsonValue map = ParseJson(Read("import/world-map.json"));
    const Json homes = Json(&map)["homes"];
    EXPECT_EQ(homes.Keys().size(), 4u);
    EXPECT_EQ(homes["Wanderer"].Int(), 0);
    EXPECT_EQ(homes["A"].Int(), 2);
    EXPECT_EQ(homes["B"].Int(), 3);
    EXPECT_EQ(homes["C"].Int(), 4);
}

TEST_F(ReoservTest, ADefaultHomeWithNoInn)
{
    fx::WriteBytes(PubPath(fx::kInnsFile), fx::WriteInns({{3, "Aeven", {2, 5, 6}, {2, 7, 7}, 0, {}, {}, {}}}));
    const ImportRun run = Reo();
    EXPECT_TRUE(AnyKey(Issues(run.Report(), "defaulted"), "new_character.home"));
    EXPECT_EQ(ReadInns(Read("pub/din001.eid")).at(0).spawn, (fx::Place{2, 6, 7})); // new_character's spawn point
}

TEST_F(ReoservTest, SourcesItCannotRead)
{
    fs::remove(src / "config" / "Config.toml");
    EXPECT_EQ(Reo().code, 5);
    fx::MakeReoserv(src);
    fs::remove(PubPath("dat001.eif"));
    ImportRun run = Reo();
    EXPECT_EQ(run.code, 1);
    EXPECT_EQ(Issues(run.Report(), "source_unreadable").at(0)["file"].Str(), "data/pub/dat001.eif");
    EXPECT_FALSE(fs::exists(to));
    fx::MakeReoserv(src);
    fx::WriteBytes(PubPath(fx::kShopsFile), "XYZ not a shop file");
    run = Reo();
    EXPECT_EQ(run.code, 1);
    EXPECT_EQ(Issues(run.Report(), "source_unreadable").at(0)["file"].Str(), "data/pub/dts001.esf");
}

// The client pubs' fields (widths in order; 0 for a constant byte eo-protocol writes, which REOSERV's JSON pubs do
// not hold): eo-protocol's xml/pub/protocol.xml, as REOSERV writes its pubs from JSON.
const std::map<std::string, std::vector<int>>& FieldWidths()
{
    static const std::map<std::string, std::vector<int>> widths = {
        {"eif", {2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                 1, 1, 1, 1, 3, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 0, 1}},
        {"enf", {2, 1, 2, 2, 2, 2, 3, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 1, 3}},
        {"esf", {2, 2, 2, 2, 1, 1, 0, 3, 1, 2, 1, 1, 1, 0, 2, 2, 2, 2, 2, 2, 1, 2, 2, 1, 2, 2, 2, 2, 2, 2}},
        {"ecf", {1, 1, 2, 2, 2, 2, 2, 2}},
    };
    return widths;
}

// CRC-32/CKSUM (the crc crate's CRC_32_CKSUM): poly 0x04C11DB7, no reflection, init 0, out xor 0xFFFFFFFF.
std::uint32_t Cksum(std::string_view data)
{
    std::uint32_t crc = 0;
    for (const char c : data) {
        crc ^= static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 24U;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80000000u) != 0 ? (crc << 1U) ^ 0x04C11DB7u : crc << 1U;
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

class JsonPubTest : public ProgramTest {
protected:
    void SetUp() override
    {
        ProgramTest::SetUp();
        src = tmp / "reoserv";
        fx::MakeReoserv(src, true);
    }
    ImportRun Reo() { return RunImport({"--accept-loss"}, "reoserv"); }
    fs::path JsonPath(const std::string& kind, int number) const
    {
        std::string name = std::to_string(number);
        name.insert(0, 5 - name.size(), '0');
        return src / "data" / "pub" / kind / (name + ".json");
    }
    void Edit(const std::string& kind, int number, const std::function<void(JsonValue&)>& change) const
    {
        JsonValue value = ParseJson(ReadBytes(JsonPath(kind, number)));
        change(value);
        verity::tools::JsonWriting writing;
        writing.ensureAscii = false;
        fx::WriteBytes(JsonPath(kind, number), verity::tools::WriteJson(value, writing));
    }
    // A record's name (and shout) bytes, and its fields' numbers but the constant bytes.
    static std::pair<std::string, std::vector<std::int64_t>> Fields(const std::string& kind, const std::string& record)
    {
        const std::size_t fixedSize = fx::FixedBytes(kind);
        const std::string fixed = record.substr(record.size() - fixedSize);
        std::vector<std::int64_t> out;
        std::size_t at = 0;
        for (const int width : FieldWidths().at(kind)) {
            if (width != 0) {
                out.push_back(Decode(fixed.substr(at, static_cast<std::size_t>(width))));
            }
            at += width != 0 ? static_cast<std::size_t>(width) : 1;
        }
        return {record.substr(0, record.size() - fixedSize), out};
    }
};

TEST_F(JsonPubTest, TheSameWorldAsTheBinaryPubs)
{
    ASSERT_EQ(Reo().code, 0);
    const fs::path binary = tmp / "binary";
    fx::MakeReoserv(binary);
    const fs::path jsonOut = to;
    const fs::path jsonSrc = src;
    to = tmp / "out-binary";
    src = binary;
    ASSERT_EQ(Reo().code, 0);
    src = jsonSrc;
    to = jsonOut;
    const fs::path theirs = tmp / "out-binary";
    for (const auto& [name, bytes] : fx::ReoservServerPubs()) {
        EXPECT_EQ(Read("pub/" + name), ReadBytes(theirs / "pub" / name)) << name;
    }
    EXPECT_EQ(Read("import/world-map.json"), ReadBytes(theirs / "import" / "world-map.json"));
    for (const char* kind : {"eif", "enf", "esf", "ecf"}) {
        const Pub mine(kind, to / "pub");
        const Pub other(kind, theirs / "pub");
        ASSERT_FALSE(mine.records.empty()) << kind;
        EXPECT_EQ(mine.NameOf(mine.records.size() - 1), "eof") << kind; // REOSERV's own end record, version 0
        EXPECT_EQ(mine.header.substr(9, 1), fx::Encode(0, 1)) << kind;
        for (std::size_t i = 0; i < std::min(mine.records.size(), other.records.size()); ++i) {
            EXPECT_EQ(Fields(kind, mine.records[i]), Fields(kind, other.records[i])) << kind << " record " << i;
        }
    }
    EXPECT_EQ(VerifyProblems(to), std::vector<std::string>{});
}

TEST_F(JsonPubTest, TheRidIsReoservsChecksum)
{
    // The rid is the CRC-32/CKSUM of the file from its count on, as an i32 in 4 eolib bytes read back as two shorts
    // (the checksum's own check value, and eolib's numbers: WorldReoserv.JsonPubNumbersAndChecksum).
    EXPECT_EQ(Cksum("123456789"), 0x765E7680u); // CRC-32/CKSUM's check value: the test's own is right
    ASSERT_EQ(Reo().code, 0);
    for (const char* name : {"dat001.ecf", "dsl001.esf", "dtn001.enf"}) {
        const std::string data = Read(std::string("pub/") + name);
        constexpr std::int64_t kTwo31 = 2147483648LL;
        constexpr std::int64_t kTwo32 = 4294967296LL;
        constexpr std::int64_t kPerHigh = std::int64_t{253} * 253;
        std::int64_t value = Cksum(std::string_view(data).substr(7));
        if (value >= kTwo31) {
            value = (kTwo32 - value) + kTwo31 - 1;
        }
        EXPECT_EQ(data.substr(3, 4), fx::Encode(value % kPerHigh, 2) + fx::Encode(value / kPerHigh, 2)) << name;
    }
}

TEST_F(JsonPubTest, WhatReoservReadsAs0OrCannotStartWith)
{
    Edit("items", 1, [](JsonValue& v) {
        Member(v, "graphic_id") = JsonValue::Integer(-4);
        Member(v, "hp") = JsonValue::Real(2.5);
        Member(v, "weight") = JsonValue::String("9");
    });
    Edit("items", 2, [](JsonValue& v) { Member(v, "weight") = JsonValue::Integer(253); });
    // as_u64, then cut to 32 bits: 5
    Edit("items", 3, [](JsonValue& v) { Member(v, "graphic_id") = JsonValue::Integer(4294967296LL + 5); });
    Edit("spells", 1, [](JsonValue& v) {
        Member(v, "name") = JsonValue::String("Fire \xe2\x98\x85");
        Member(v, "chant") = JsonValue::String("\xc3\xa9");
    });
    ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    const Pub items("eif", to / "pub");
    const auto graphic = [&items](std::size_t i) {
        return items.records.at(i).substr(items.records.at(i).size() - 58, 2);
    };
    EXPECT_EQ(graphic(0), fx::Encode(0, 2)); // graphic id -4: 0
    EXPECT_EQ(graphic(2), fx::Encode(5, 2));
    std::vector<Json> weight;
    for (const Json& issue : Issues(run.Report(), "value_clamped")) {
        if (issue["field"].Str() == "weight") {
            weight.push_back(issue);
        }
    }
    ASSERT_FALSE(weight.empty());
    EXPECT_EQ(weight[0]["value"].Int(), 253);
    EXPECT_EQ(weight[0]["used"].Int(), 0);
    const Pub spells("esf", to / "pub");
    EXPECT_EQ(spells.records.at(0).substr(0, 9), fx::Encode(6, 1) + fx::Encode(1, 1) + "Fire ?\xe9");
    EXPECT_FALSE(Issues(run.Report(), "text_unmappable").empty());
    struct Case {
        std::string kind;
        int number;
        std::function<void(JsonValue&)> change;
        std::string why;
    };
    const std::vector<Case> cases = {
        {"npcs", 3, [](JsonValue& v) { RemoveMember(v, "drops"); }, "npcs/00003.json: drops is not an array"},
        {"inns", 1, [](JsonValue& v) { Member(v, "questions").items.pop_back(); },
         "questions has 2 entries, REOSERV takes exactly 3"},
        {"shops", 1,
         [](JsonValue& v) {
             Member(Member(v, "trades").items.at(0), "buy_price") = JsonValue::Integer(253 * 253 * 253 + 1);
         },
         "buy_price: 16194278"},
        {"classes", 2, [](JsonValue& v) { Member(v, "str") = JsonValue::Integer(70000); },
         "classes/00002.json: str: 70000"},
    };
    for (const Case& c : cases) {
        fs::remove_all(src);
        fx::MakeReoserv(src, true);
        Edit(c.kind, c.number, c.change);
        fs::remove_all(to);
        run = Reo();
        EXPECT_EQ(run.code, 1) << c.why;
        const std::vector<Json> found = Issues(run.Report(), "source_unreadable");
        ASSERT_FALSE(found.empty()) << c.why;
        EXPECT_TRUE(Contains(found[0]["detail"].Str(), c.why)) << found[0]["detail"].Str();
        EXPECT_TRUE(Contains(found[0]["detail"].Str(), "REOSERV stops at start-up")) << found[0]["detail"].Str();
        EXPECT_FALSE(fs::exists(to)) << c.why;
    }
    fx::WriteBytes(JsonPath("items", 5), "{ not json");
    fs::remove_all(to);
    run = Reo();
    EXPECT_TRUE(
        Contains(Issues(run.Report(), "source_unreadable").at(0)["detail"].Str(), "items/00005.json: not JSON"));
}

} // namespace
