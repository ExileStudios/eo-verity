// The character create for the 0.3.29K client, in the in-process world (the live twins: verity-flow v03's CreateLimits,
// names): A-V03-CREATE's limits from [v03] for a 0.3 connection and the original's for a 0.0.28 one, and
// A-V03-NAMES's capitals; each of 12 skins; and A-CREATE-RETRY: a player's next try after a refused name.
#include "world/Flows.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"
#include "Playercommand.h"
#include "db/Database.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <optional>
#include <string>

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

// eshost's [v03] skins = 12: each of the twelve skins, with the second hair style, on a fresh connection each.
TEST(WorldV03Create, TwelveSkinsTakeEverySkin)
{
    World::Options o;
    o.clients.v0329 = true;
    o.v03.skins = 12;
    World world(o);
    for (int skin = 0; skin < 12; ++skin) {
        const std::string name = std::string("Skinplayer") + static_cast<char>('a' + skin);
        EXPECT_EQ(Create(world, 3, 29, name, 2, skin).code, CharacterReply_Ok) << "skin " << skin;
    }
}

// The character form as a client keeps it: CHARACTER REQUEST opens it once, and each OK sends CHARACTER NEW with that
// form's session; after "already exists" or "not approved" the form stays open for another try [code: K, 0.0.28
// Packetproces.cpp OP_CHARACTER AC_RESULT, replies 1 and 4; K Packetoperations.cpp SendCharacterCreate].
class Form {
public:
    Form(World& world, Client& c) : world_(world), c_(c)
    {
        c_.send(OP_CHARACTER, AC_REQUEST, "NEW" + std::string(1, static_cast<char>(eo::kBreak)));
        session_ = eo::DecodeNumber(c_.expect(OP_CHARACTER, AC_RESULT).data.substr(0, 2));
    }
    // A form already open with this session.
    Form(World& world, Client& c, unsigned long session) : world_(world), c_(c), session_(session) {}

    // OK: the reply's code, or nullopt when the server closed the connection.
    std::optional<int> ok(const std::string& name, int style, int skin)
    {
        world_.tick(3 * kTicksPerSecond); // the player's pause, past the last create's cooldown
        const std::string brk(1, static_cast<char>(eo::kBreak));
        c_.send(OP_CHARACTER, AC_NEW,
                eo::EncodeNumber(session_, 2) + eo::EncodeNumber(0, 2) +
                    eo::EncodeNumber(static_cast<unsigned long>(style), 2) + eo::EncodeNumber(0, 2) +
                    eo::EncodeNumber(static_cast<unsigned long>(skin), 2) + brk + name + brk);
        for (int i = 0; i < 300 && !c_.closed(); ++i) {
            auto p = c_.next(0);
            while (p && !(p->family == OP_CHARACTER && p->action == AC_RESULT)) {
                p = c_.next(0);
            }
            if (p) {
                return static_cast<int>(eo::DecodeNumber(p->data.substr(0, 2)));
            }
            world_.tick();
        }
        return std::nullopt;
    }

private:
    World& world_;
    Client& c_;
    unsigned long session_ = 0;
};

Client& LoggedIn(World& world, int minor, int patch, const std::string& account)
{
    Client& c = world.connect("10.9.2." + std::to_string(account.size() + 10 * minor));
    c.init(0, minor, patch);
    EXPECT_EQ(CreateAccount(world, c, {account}), AccountReply_Created) << account;
    EXPECT_EQ(Login(c, account, "secret1").code, LoginReply_Ok) << account;
    return c;
}

// eshost's world has the original's word filter, "devil" among its words (the live report, Dec 2 2026: "DevilDan",
// skin 11, dropped at the character screen). Through the port's connection: the table's trigger calls its MYSQL_CHAR.
World::Options Filtered()
{
    World::Options o;
    o.clients.v0329 = true;
    o.v03.skins = 12;
    o.prepareDatabase = [](const std::filesystem::path& sqlite) {
        auto c = db::MakeSqliteConnection(sqlite.string());
        c->open();
        c->exec("INSERT INTO endl_wordfilter (word) VALUES ('devil')");
    };
    return o;
}

// A-CREATE-RETRY. The live report's sequence on eshost (whose world holds an old "danzo" and filters "devil"): a
// taken name, then a filtered one, then a good one, in one form. The original dropped the second try.
void TriesAgain(int minor, int patch, const std::string& account, int skin)
{
    World world(Filtered());
    EXPECT_EQ(Create(world, 3, 29, "danzo", 2, 0).code, CharacterReply_Ok);
    Client& c = LoggedIn(world, minor, patch, account);
    Form form(world, c);
    EXPECT_EQ(form.ok("Danzo", 2, skin), CharacterReply_Exists);
    EXPECT_EQ(form.ok("DevilDan", 2, skin), CharacterReply_NotApproved) << "the second try: refused, not dropped";
    EXPECT_EQ(form.ok("DevilDan", 2, skin), CharacterReply_NotApproved);
    EXPECT_EQ(form.ok("Danzo", 2, skin), CharacterReply_Exists);
    EXPECT_EQ(form.ok("DanTheMan", 2, skin), CharacterReply_Ok) << "then a good name is created";
    EXPECT_FALSE(c.closed());
}

TEST(WorldCreateRetry, AZeroThreePlayerTriesAgainAfterATakenOrFilteredName)
{
    TriesAgain(3, 29, "danzoacct", 11);
}

TEST(WorldCreateRetry, AZeroZeroPlayerTriesAgainAfterATakenOrFilteredName)
{
    TriesAgain(0, 28, "oldplayer", 0);
}

// "Full" (the slots filled while a form was open) also lets the name go: after a delete, a create of that name is
// taken. The session for the create comes from the delete's question (CHARACTER GET's reply), as a client holding
// an open form would have it.
TEST(WorldCreateRetry, AFullAccountsNameIsLetGoForTheCreateAfterADelete)
{
    World world(Filtered());
    Client& c = LoggedIn(world, 0, 28, "fullacct");
    int first = 0;
    for (const char* name : {"firstone", "secondone", "thirdone"}) {
        const CharacterResult made = CreateCharacter(world, c, {name});
        ASSERT_TRUE(made.id.has_value()) << name;
        first = first ? first : *made.id;
    }
    c.send(OP_CHARACTER, AC_GET, eo::EncodeNumber(static_cast<unsigned long>(first), 4));
    const unsigned long session = eo::DecodeNumber(c.expect(OP_CHARACTER, AC_SET).data.substr(0, 2));
    Form full(world, c, session);
    EXPECT_EQ(full.ok("fourthone", 2, 0), CharacterReply_Full);
    c.send(OP_CHARACTER, AC_DELETE,
           eo::EncodeNumber(session, 2) + eo::EncodeNumber(static_cast<unsigned long>(first), 4));
    EXPECT_EQ(eo::DecodeNumber(c.expect(OP_CHARACTER, AC_RESULT).data.substr(0, 2)),
              static_cast<unsigned long>(CharacterReply_Deleted));
    Form form(world, c);
    EXPECT_EQ(form.ok("fourthone", 2, 0), CharacterReply_Ok);
    EXPECT_FALSE(c.closed());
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
