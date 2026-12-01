// The 0.3.29K client's item uses and the title, in the in-process world (the live twin: verity-flow v03's ItemTypes):
// A-V03-ITEMS and A-V03-TITLE.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace verity::test {
namespace {

// The items, by id: 1 static (type 0), 2 a transformation to skin 2 (type 5), 3 a skill book of spell 1 (type 7),
// 4 a title certificate (type 28), 5 a hair tool to style 5 (type 29), 6 a shaver (type 29, spec value 0).
enum Item : std::uint8_t { kStatic = 1, kTransform, kBook, kCertificate, kHairTool, kShaver };

World::Options Items()
{
    World::Options o;
    o.clients.v0329 = true;
    o.data.items = {{"Rock", {{"type", 0}}, {}},
                    {"Mask", {{"type", 5}, {"spec_value", 2}}, {}},
                    {"Tome", {{"type", 7}, {"spec_value", 1}}, {}},
                    {"Deed", {{"type", 28}}, {}},
                    {"Comb", {{"type", 29}, {"spec_value", 5}}, {}},
                    {"Razor", {{"type", 29}, {"spec_value", 0}}, {}},
                    {"Last", {}, {}}}; // GetType answers 0 for the last record (it needs GetCount() > item_id)
    o.data.spells = {{"Spark", {}, "zap"}};
    return o;
}

const std::map<std::string, std::string>& heldItems()
{
    static const std::map<std::string, std::string> fields{{"invblob", "1:2:2:1:3:1:4:1:5:1:6:2:EOF"},
                                                           {"title", "Ann's;X"}};
    return fields;
}

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

std::vector<Packet> Use(InGame& p, int action, const std::string& data)
{
    p.client->send(OP_ITEM, action, data);
    return p.client->during(kActionGapTicks);
}

std::string ShownTitle(InGame& p)
{
    p.client->send(OP_PAPERDOLL, AC_REQUEST, n(p.client->playerId, 2));
    const std::string d = p.client->expect(OP_PAPERDOLL, AC_RESULT).data;
    // the name, the home, the partner, the title, ... each before a break
    std::size_t pos = 0;
    for (int field = 0; field < 3; ++field) {
        pos = d.find(static_cast<char>(eo::kBreak), pos) + 1;
    }
    return d.substr(pos, d.find(static_cast<char>(eo::kBreak), pos) - pos);
}

TEST(WorldV03Items, EachZeroThreeTypeDoesWhatTheClientShowsAndAStaticItemIsKept)
{
    World world(Items());
    InGame p = Join(world, "items", heldItems(), 0, 3, 29);
    EXPECT_EQ(ShownTitle(p), "Ann'sX") << "A-V03-TITLE: as saved, without the ';'";

    EXPECT_TRUE(Only(Use(p, AC_DO, n(kStatic, 2)), OP_ITEM, AC_RESULT).empty()) << "a static item: no reply";
    const auto junk = Only(Use(p, AC_JUNK, n(kStatic, 2) + n(1, 3)), OP_ITEM, AC_JUNK);
    ASSERT_EQ(junk.size(), 1U);
    EXPECT_EQ(at(junk[0].data, 5, 4), 1) << "and kept: one of two left after junking one";

    const auto skin = Only(Use(p, AC_DO, n(kTransform, 2)), OP_ITEM, AC_RESULT);
    ASSERT_EQ(skin.size(), 1U);
    EXPECT_EQ(at(skin[0].data, 0, 1), 5);
    EXPECT_EQ(at(skin[0].data, 1, 2), kTransform);
    EXPECT_EQ(at(skin[0].data, 9, 1), 2) << "the new skin";

    const auto book = Only(Use(p, AC_DO, n(kBook, 2)), OP_ITEM, AC_RESULT);
    ASSERT_EQ(book.size(), 1U);
    EXPECT_EQ(at(book[0].data, 0, 1), 7);
    EXPECT_EQ(at(book[0].data, 9, 2), 1) << "the spell learnt";

    const auto hair = Use(p, AC_DO, n(kHairTool, 2));
    ASSERT_EQ(Only(hair, OP_ITEM, AC_RESULT).size(), 1U);
    const auto own = Only(hair, OP_PLAYER, AC_UPDATE);
    ASSERT_EQ(own.size(), 1U) << "the player's own PLAYER UPDATE";
    EXPECT_EQ(at(own[0].data, 2, 1), 2);
    EXPECT_EQ(at(own[0].data, 4, 1), 5) << "style 5";

    const auto shaved = Use(p, AC_DO, n(kShaver, 2));
    const auto bald = Only(shaved, OP_PLAYER, AC_UPDATE);
    ASSERT_EQ(bald.size(), 1U);
    EXPECT_EQ(at(bald[0].data, 4, 1), 0) << "a shaver: bald";
    EXPECT_TRUE(Only(Use(p, AC_DO, n(kShaver, 2)), OP_ITEM, AC_RESULT).empty()) << "bald already: kept, no reply";

    const std::string br(1, static_cast<char>(eo::kBreak));
    EXPECT_TRUE(Only(Use(p, AC_PUBLIC, n(kCertificate, 2) + br), OP_ITEM, AC_RESULT).empty()) << "an empty title";
    EXPECT_TRUE(Only(Use(p, AC_PUBLIC, n(kCertificate, 2) + br + "a;1"), OP_ITEM, AC_RESULT).empty()) << "a ';'";
    const auto titled = Only(Use(p, AC_PUBLIC, n(kCertificate, 2) + br + "Bob's \\ x"), OP_ITEM, AC_RESULT);
    ASSERT_EQ(titled.size(), 1U);
    EXPECT_EQ(at(titled[0].data, 0, 1), 28);
    EXPECT_FALSE(p.client->closed());

    p.client->connection().peerClosed(); // the logout saves the character
    for (int i = 0; i < 10 && Column(world, p.characterId, "title") != "Bob's \\ x"; ++i) {
        world.tick(kTicksPerSecond);
    }
    EXPECT_EQ(Column(world, p.characterId, "title"), "Bob's \\ x") << "saved as typed";
}

TEST(WorldV03Items, AZeroZeroPlayerGetsTheOriginalsCutTitleAndADroppedConnectionForAStaticItem)
{
    World world(Items());
    InGame p = Join(world, "oldie", heldItems());
    EXPECT_EQ(ShownTitle(p), "annsx");
    Use(p, AC_DO, n(kStatic, 2));
    p.client->during(kActionGapTicks * 4);
    EXPECT_TRUE(p.client->closed()) << "the original's ITEM DO falls through to a dropped connection";
}

} // namespace
} // namespace verity::test
