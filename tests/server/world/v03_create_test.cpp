// The character create for the 0.3.29K client, in the in-process world (the live twins: verity-flow v03's CreateLimits,
// names): A-V03-CREATE's limits from [v03] for a 0.3 connection and the original's for a 0.0.28 one, and
// A-V03-NAMES's capitals.
#include "world/Flows.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"

#include <gtest/gtest.h>

#include <optional>

namespace verity::test {
namespace {

// A create on an account of its own (one create a connection, one connection an address): the reply's code, or
// nullopt when the server dropped the connection; and the names the reply lists.
struct Made {
    std::optional<int> code;
    std::string list;
};

Made Create(World& world, int minor, int patch, const std::string& name, int style, int skin)
{
    static int n = 0;
    ++n;
    Client& c = world.connect("10.9.0." + std::to_string(n));
    c.init(0, minor, patch);
    const std::string account =
        "make" + std::string(1, static_cast<char>('a' + n / 26 % 26)) + std::string(1, static_cast<char>('a' + n % 26));
    EXPECT_EQ(CreateAccount(world, c, {account}), AccountReply_Created) << account;
    EXPECT_EQ(Login(c, account, "secret1").code, LoginReply_Ok) << account;
    const CharacterResult r = CreateCharacter(world, c, {name, 0, style, 0, skin});
    if (!r.reply) {
        return {};
    }
    return {r.code, r.reply->data};
}

World::Options Limits()
{
    World::Options o;
    o.clients.v0329 = true;
    o.v03.skins = 6;
    o.v03.hairStyles = 30;
    o.v03.nameMaxLength = 14;
    return o;
}

TEST(WorldV03Create, AZeroThreeConnectionTakesTheV03LimitsAndDropsWhatIsPastThem)
{
    World world(Limits());
    EXPECT_EQ(Create(world, 3, 29, "abcdefghijklmn", 30, 5).code, CharacterReply_Ok) << "14 letters, style 30, skin 5";
    EXPECT_EQ(Create(world, 3, 29, "baldplayer", 0, 0).code, CharacterReply_Ok) << "bald";
    EXPECT_FALSE(Create(world, 3, 29, "skinsixplayer", 1, 6).code.has_value()) << "skin 6";
    EXPECT_FALSE(Create(world, 3, 29, "stylepastlimit", 31, 0).code.has_value()) << "style 31";
    EXPECT_FALSE(Create(world, 3, 29, "abcdefghijklmno", 1, 0).code.has_value()) << "15 letters";
}

TEST(WorldV03Create, AZeroZeroConnectionKeepsTheOriginalsLimitsWhateverTheKeysSay)
{
    World world(Limits());
    EXPECT_EQ(Create(world, 0, 28, "oldcharacter", 20, 3).code, CharacterReply_Ok);
    EXPECT_FALSE(Create(world, 0, 28, "oldskinfour", 1, 4).code.has_value()) << "skin 4";
    EXPECT_FALSE(Create(world, 0, 28, "oldstyletoo", 21, 0).code.has_value()) << "style 21";
    EXPECT_FALSE(Create(world, 0, 28, "oldthirteenab", 1, 0).code.has_value()) << "13 letters";
    EXPECT_FALSE(Create(world, 0, 28, "oldbaldplayer", 0, 0).code.has_value()) << "bald";
}

bool Lists(const Made& made, const std::string& name)
{
    return made.list.find(name + static_cast<char>(eo::kBreak)) != std::string::npos;
}

TEST(WorldV03Names, AZeroThreeNameKeepsUpToTwoCapitalsAndIsUniqueInAnyCase)
{
    World::Options o;
    o.clients.v0329 = true;
    World world(o);
    const Made john = Create(world, 3, 29, "JoHnsmith", 1, 0);
    EXPECT_EQ(john.code, CharacterReply_Ok);
    EXPECT_TRUE(Lists(john, "JoHnsmith")) << eo::Hex(john.list);
    EXPECT_EQ(Create(world, 3, 29, "johnsmith", 1, 0).code, CharacterReply_Exists) << "taken, in any case";
    const Made johnny = Create(world, 3, 29, "JOhnny", 1, 0);
    EXPECT_TRUE(Lists(johnny, "johnny")) << "two capitals in a row: lower case";
    const Made abc = Create(world, 3, 29, "AbCdEf", 1, 0);
    EXPECT_TRUE(Lists(abc, "abcdef")) << "three capitals: lower case";
    const Made mary = Create(world, 0, 28, "MaRy", 1, 0);
    EXPECT_TRUE(Lists(mary, "mary") && !Lists(mary, "MaRy")) << "0.0.28: the original's lower case";
}

} // namespace
} // namespace verity::test
