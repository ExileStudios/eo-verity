// Map ids a client names, and a player with no map, in the in-process world: A-WELCOMEMAP, A-WARPACCEPT, A-NOMAP,
// A-ADMINTARGET and A-RELOADMAP. The original reads maps[id - 1] for the map file a Welcome Agree names, for the warp
// a Warp Take or a Warp Accept names (a warp that a new player never had, whose fields its constructor leaves unset),
// and for a player whose map_id is 0 between a warp's Warp Take and its Warp Accept; an admin's $w, $j and wall check
// find a connection still at the login by its name (empty, or its selected character's); $r map reads the next map's
// record. Each world but the last test's has 282 maps, as eshost's: the map list then takes 184 KB, which glibc maps
// on its own, so a read before it (maps[-1]) faults.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Mapcontrol.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "Shopvalues.h" // MapCoord

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace verity::test {
namespace {

constexpr int kItem = 1;

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

std::string Named(const std::string& what, bool viewEdge)
{
    return what + (viewEdge ? ", view edge on" : ", view edge off");
}

// Maps 1 and 2 (20 x 20) of maxMaps; the jail is map 2.
World::Options Options(bool viewEdge, int maxMaps = 282)
{
    World::Options o;
    o.viewEdgeUpdates = viewEdge;
    o.data.items = {{"Stone", {}, {}}, {"Last", {}, {}}};
    o.data.maps[1] = MapSpec{20, 20};
    o.data.maps[2] = MapSpec{20, 20};
    o.prepareFolder = [maxMaps](const std::filesystem::path& root) {
        std::ofstream ini(root / "config" / "server.ini", std::ios::binary);
        ini << "maxmaps=" << maxMaps << "\r\njailmap=2\r\njailx=5\r\njaily=5\r\n";
    };
    return o;
}

void ExpectNoException(World& world, const std::string& what)
{
    for (const std::string& line : world.log()) {
        EXPECT_EQ(line.find("unhandled exception"), std::string::npos) << what << ": " << line;
        EXPECT_EQ(line.find("Access violation"), std::string::npos) << what << ": " << line;
    }
}

Player& Server(World& world, Client& c)
{
    Player* player = world.gui().players->GetById(c.playerId);
    EXPECT_NE(player, nullptr);
    return *player;
}

// A connection logged in to account walk<label>, its character walker<label> selected (WELCOME REQUEST) but not in
// the game: the welcome's session id.
struct Selected {
    Client* client = nullptr;
    int session = 0;
};
Selected AtTheWelcome(World& world, const std::string& label, const std::string& address)
{
    const std::string account = "walk" + label;
    const std::string name = "walker" + label;
    Client& c = world.connect(address);
    c.init();
    EXPECT_EQ(CreateAccount(world, c, {account}), AccountReply_Created) << account;
    world.settle();
    InsertCharacter(world, account,
                    {{"ident_guild", "0"},
                     {"ident_class", "1"},
                     {"name", name},
                     {"signup", "2007-01-01"},
                     {"gender", "1"},
                     {"hairmodal", "2"},
                     {"haircolor", "1"},
                     {"skincolor", "1"},
                     {"nav_map", "1"},
                     {"nav_x", "9"},
                     {"nav_y", "9"},
                     {"hp_max", "10"},
                     {"hp_now", "10"},
                     {"mp_max", "10"},
                     {"mp_now", "10"},
                     {"sp_max", "20"},
                     {"clientusge", "0"},
                     {"money_bank", "0"}});
    const LoginResult login = Login(c, account, "secret1");
    EXPECT_EQ(login.code, LoginReply_Ok) << account;
    const std::optional<int> id = IdInList(login.data, name);
    EXPECT_TRUE(id.has_value()) << name;
    c.send(OP_PLAY, AC_REQUEST, n(id.value_or(0), 4));
    const Packet selected = c.expect(OP_PLAY, AC_RESULT);
    EXPECT_EQ(at(selected.data, 0, 2), 1) << name;
    return {&c, at(selected.data, 2, 2)};
}

// Welcome Agree for the map file `map`.
std::optional<std::string> MapFile(Client& c, int session, int map)
{
    c.send(OP_PLAY, AC_UPDATE, n(PubFileType_Emf, 1) + n(session, 2) + n(map, 2));
    return c.nextRaw(20);
}

// The welcome's map file request names a map: one that is not (0, past maxmaps) gets no file, as an item, npc,
// spell or class index that is not one gets none; the connection stays. The original read maps[id - 1].buf.
TEST(WorldClientMaps, AWelcomeMapRequestOutsideTheMapsGetsNoFile)
{
    for (const bool on : {false, true}) {
        World world(Options(on));
        Selected s = AtTheWelcome(world, "files", "10.99.0.1");
        for (const int map : {0, 283, 64008}) {
            const std::string what = Named("the map file of map " + std::to_string(map), on);
            EXPECT_FALSE(MapFile(*s.client, s.session, map).has_value()) << what;
            EXPECT_FALSE(s.client->closed()) << what;
            ExpectNoException(world, what);
        }
        EXPECT_TRUE(MapFile(*s.client, s.session, 1).has_value()) << Named("the map file of map 1", on);
    }
}

// Before a login there is no welcome: the request drops the connection, as Welcome Request and Welcome Msg do. The
// original sent the file to any connection that named its session id.
TEST(WorldClientMaps, AWelcomeMapRequestBeforeALoginDropsTheConnection)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("a map file before a login", on);
        World world(Options(on));
        Client& c = world.connect("10.99.0.2");
        c.init();
        const int session = Server(world, c).session_id;
        EXPECT_FALSE(MapFile(c, session, 1).has_value()) << what;
        world.tick(10);
        EXPECT_TRUE(c.closed()) << what;
        ExpectNoException(world, what);
    }
}

// The session id a player in the game warps with.
int Session(World& world, InGame& p)
{
    return Server(world, *p.client).session_id;
}

// Warp Accept and Warp Take with no warp sent: a new player's warp fields were never set, so the original's accept
// put the player on map warp_map (whatever the heap held: 0 reads maps[-1]) and its take sent that map's file.
TEST(WorldWarpAccept, AnAcceptOrATakeWithNoWarpIsIgnored)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("no warp", on);
        World world(Options(on));
        InGame p = Join(world, "nowarp", {{"nav_x", "3"}, {"nav_y", "3"}});
        p.client->send(OP_MAP, AC_CONFIRM, n(0, 2) + n(Session(world, p), 2));
        EXPECT_TRUE(Only(p.client->during(10), OP_MAP, AC_UPDATE).empty()) << what;
        p.client->send(OP_MAP, AC_GET, n(0, 2) + n(Session(world, p), 2));
        EXPECT_FALSE(p.client->nextRaw(10).has_value()) << what;
        EXPECT_EQ(Server(world, *p.client).map_id, 1) << what;
        EXPECT_EQ(Server(world, *p.client).x, 3) << what;
        EXPECT_FALSE(p.client->closed()) << what;
        ExpectNoException(world, what);
    }
}

// A warp to map 2 from the server; its MAP REQUEST's session id.
int WarpTo2(World& world, InGame& p)
{
    MapCoord to;
    to.x = 5;
    to.y = 6;
    world.gui().server_ctrl->Player_Warp(&Server(world, *p.client), 2, to, WarpEffect_None, false);
    const Packet warp = p.client->expect(OP_MAP, AC_REQUEST);
    EXPECT_EQ(at(warp.data, 0, 1), WarpType_MapSwitch);
    EXPECT_EQ(at(warp.data, 1, 2), 2);
    return at(warp.data, 10, 2);
}

// Once a warp is accepted, its take again is ignored: the original sent the file again and took the player off its
// map (map_id 0) until another accept.
TEST(WorldWarpAccept, ATakeOfAnAcceptedWarpIsIgnored)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("a take after the accept", on);
        World world(Options(on));
        InGame p = Join(world, "again", {{"nav_x", "3"}, {"nav_y", "3"}});
        const int session = WarpTo2(world, p);
        p.client->send(OP_MAP, AC_CONFIRM, n(2, 2) + n(session, 2));
        p.client->expect(OP_MAP, AC_UPDATE);
        EXPECT_EQ(Server(world, *p.client).map_id, 2) << what;
        p.client->send(OP_MAP, AC_GET, n(2, 2) + n(session, 2));
        EXPECT_FALSE(p.client->nextRaw(10).has_value()) << what;
        EXPECT_EQ(Server(world, *p.client).map_id, 2) << what;
        EXPECT_FALSE(Server(world, *p.client).map_switch_pending) << what;
        ExpectNoException(world, what);
    }
}

// Between a warp's Warp Take (the client asks for the map's file) and its Warp Accept the player has no map
// (map_id 0). An item dropped then is refused; the original read maps[-1].ground_items. The warp then completes.
TEST(WorldNoMap, ADropBetweenTheTakeAndTheAcceptIsRefused)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("a drop with no map", on);
        World world(Options(on));
        InGame p = Join(world, "drop", {{"nav_x", "3"}, {"nav_y", "3"}, {"invblob", std::to_string(kItem) + ":5:EOF"}});
        const int session = WarpTo2(world, p);
        p.client->send(OP_MAP, AC_GET, n(2, 2) + n(session, 2));
        EXPECT_TRUE(p.client->nextRaw(20).has_value()) << what << ": the map's file";
        EXPECT_EQ(Server(world, *p.client).map_id, 0) << what;
        p.client->send(OP_ITEM, AC_DROP, n(kItem, 2) + n(1, 3) + n(3, 1) + n(3, 1));
        EXPECT_TRUE(Only(p.client->during(10), OP_ITEM, AC_DROP).empty()) << what;
        p.client->send(OP_MAP, AC_CONFIRM, n(2, 2) + n(session, 2));
        p.client->expect(OP_MAP, AC_UPDATE);
        EXPECT_EQ(Server(world, *p.client).map_id, 2) << what;
        EXPECT_EQ(Server(world, *p.client).x, 5) << what;
        EXPECT_EQ(Server(world, *p.client).y, 6) << what;
        ExpectNoException(world, what);
    }
}

// A fighter of an arena who leaves between the take and the accept: the original's leave read maps[-1].arena_enabled.
TEST(WorldNoMap, AnArenaFighterLeavingBetweenTheTakeAndTheAccept)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("an arena fighter leaving with no map", on);
        World world(Options(on));
        InGame p = Join(world, "fight", {{"nav_x", "3"}, {"nav_y", "3"}});
        Server(world, *p.client).in_arena = true;
        const int session = WarpTo2(world, p);
        p.client->send(OP_MAP, AC_GET, n(2, 2) + n(session, 2));
        EXPECT_TRUE(p.client->nextRaw(20).has_value()) << what << ": the map's file";
        p.client->connection().peerClosed();
        world.tick(20);
        EXPECT_EQ(world.gui().players->GetById(p.client->playerId), nullptr) << what;
        ExpectNoException(world, what);
    }
}

// A light guide's $w to a player between the take and the accept: the original read maps[-1] for a spot on the
// player's map. The admin stays; once the player has accepted, the $w goes to their map.
TEST(WorldNoMap, ALightGuideGoingToAPlayerBetweenTheTakeAndTheAccept)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("a light guide's $w to a player with no map", on);
        World world(Options(on));
        InGame guide = Join(world, "guide", {{"nav_x", "3"}, {"nav_y", "3"}});
        Server(world, *guide.client).admin_level = AdminLevel_LightGuide;
        InGame p = Join(world, "moving", {{"nav_x", "8"}, {"nav_y", "8"}});
        const int session = WarpTo2(world, p);
        p.client->send(OP_MAP, AC_GET, n(2, 2) + n(session, 2));
        EXPECT_TRUE(p.client->nextRaw(20).has_value()) << what << ": the map's file";
        guide.client->send(OP_CHAT, AC_PUBLIC, "$w walkermoving");
        EXPECT_TRUE(Only(guide.client->during(10), OP_MAP, AC_REQUEST).empty()) << what;
        EXPECT_EQ(Server(world, *guide.client).map_id, 1) << what;
        p.client->send(OP_MAP, AC_CONFIRM, n(2, 2) + n(session, 2));
        p.client->expect(OP_MAP, AC_UPDATE);
        guide.client->send(OP_CHAT, AC_PUBLIC, "$w walkermoving");
        const std::vector<Packet> warp = Only(guide.client->during(10), OP_MAP, AC_REQUEST);
        ASSERT_EQ(warp.size(), 1U) << what << ": the $w once the player is on map 2";
        EXPECT_EQ(at(warp[0].data, 1, 2), 2) << what;
        ExpectNoException(world, what);
    }
}

// An admin's $w and $j find a player in the game only. A connection gets its character's name when it enters the
// game, so the original's search by name found any connection still at the login by an empty name. $w with no name
// went to its map 0 (A-WARPGUARD stops that warp), and from a light guide read maps[-1] for a spot on it. $j with no
// name read its level, which nothing sets before the character enters: below 5 the admin was told it was protected,
// otherwise it was jailed (a warp sent to a connection with no player) and everyone told. A character selected but
// not yet in the game is not found by its name either way.
TEST(WorldAdminTarget, AConnectionAtTheLoginIsNotFound)
{
    for (const bool on : {false, true}) {
        World world(Options(on));
        InGame admin = Join(world, "admin", {{"nav_x", "3"}, {"nav_y", "3"}});
        Selected selected = AtTheWelcome(world, "target", "10.99.0.3");
        Client& fresh = world.connect("10.99.0.4");
        fresh.init();
        for (const int level : {AdminLevel_LightGuide, AdminLevel_HighGameMaster}) {
            Server(world, *admin.client).admin_level = level;
            for (const std::string& command : {std::string("$w "), std::string("$w walkertarget")}) {
                const std::string what = Named(command + " from admin level " + std::to_string(level), on);
                admin.client->send(OP_CHAT, AC_PUBLIC, command);
                EXPECT_TRUE(Only(admin.client->during(10), OP_MAP, AC_REQUEST).empty()) << what;
                EXPECT_EQ(Server(world, *admin.client).map_id, 1) << what;
                ExpectNoException(world, what);
            }
        }
        for (const std::string& command : {std::string("$j "), std::string("$j walkertarget")}) {
            const std::string what = Named(command, on);
            admin.client->send(OP_CHAT, AC_PUBLIC, command);
            EXPECT_TRUE(Only(admin.client->during(10), OP_CHAT, AC_SYSTEM).empty()) << what;
            for (Client* c : {selected.client, &fresh}) {
                EXPECT_TRUE(Only(c->during(10), OP_MAP, AC_REQUEST).empty()) << what;
                EXPECT_FALSE(Server(world, *c).warp_pending) << what;
            }
            ExpectNoException(world, what);
        }
    }
}

// $r map reads the admin's map again. The original's reset emptied the map's buffer by the length of the next map's,
// maps[map_id]: past the last map, a read past the maps' block (with exactly 2 maps, the block holds 2; valgrind with
// --redzone-size=128 shows it, as the size it reads sits 88 bytes past the block; a plain build reads what follows).
// The buffer's Delete from index 0 deletes nothing either way. The admin warps to the last map: the welcome lets no
// character in on it (the original's maps.size() <= map_id).
TEST(WorldReloadMap, AReloadOfTheLastMap)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("$r map on the last map", on);
        World world(Options(on, 2));
        ASSERT_EQ(world.gui().map_control->maps.size(), 2U) << what;
        InGame admin = Join(world, "reload", {{"nav_x", "3"}, {"nav_y", "3"}});
        Server(world, *admin.client).admin_level = AdminLevel_HighGameMaster;
        admin.client->send(OP_MAP, AC_CONFIRM, n(2, 2) + n(WarpTo2(world, admin), 2));
        admin.client->expect(OP_MAP, AC_UPDATE);
        ASSERT_EQ(Server(world, *admin.client).map_id, 2) << what;
        admin.client->send(OP_CHAT, AC_PUBLIC, "$r map");
        EXPECT_TRUE(admin.client->nextRaw(20).has_value()) << what << ": the map's file again";
        EXPECT_EQ(world.gui().map_control->maps[1].width, 20) << what;
        ExpectNoException(world, what);
    }
}

} // namespace
} // namespace verity::test
