// In the game, in the in-process world: A-RESPAWNHP, [game] restore_hp_on_respawn. A player with 1 hp stands on a
// spike tile (Effectcontrol.cpp: a fifth of the max hp each second) and dies; Player_Respawn warps them to the start
// (level 0: the start map's spot). Off (the default): they respawn with 0 hp, as in the original, and the logout
// saves hp_now = 0, which the next login reads back as it is. On: the respawn sets hp to the max hp and sends the
// minute recovery's hp and tp packet (GAMEBAR SET), and the saved record differs from the original's in hp_now only.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Players.h"

#include "db/Database.h"

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

namespace verity::test {
namespace {

constexpr int kSpikeX = 3;
constexpr int kSpikeY = 3;
constexpr int kSpikeCode = 34; // in the map file: LoadMap keeps 33, a spike tile (Mapcontrol.cpp)

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return static_cast<int>(eo::DecodeNumber(d.substr(from, width)));
}

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

World::Options SpikeWorld(bool restore)
{
    World::Options o;
    o.restoreHpOnRespawn = restore;
    o.data.maps[1].tiles = {TileSpec{kSpikeX, kSpikeY, kSpikeCode}};
    return o;
}

// The character's whole stored row, column by column (text form; "NULL" for NULL).
std::map<std::string, std::string> Row(World& world, int characterId)
{
    std::map<std::string, std::string> row;
    auto db = db::MakeSqliteConnection(world.database().string());
    db->open();
    const auto result = db->query("SELECT * FROM endl_characters WHERE ident = " + std::to_string(characterId));
    EXPECT_EQ(result->rows.size(), 1U);
    if (result->rows.size() == 1U) {
        for (std::size_t i = 0; i < result->names.size(); ++i) {
            const auto& cell = result->rows[0][i];
            row[result->names[i]] = cell ? *cell : "NULL";
        }
    }
    return row;
}

struct Death {
    bool died = false;
    int maxHp = 0;
    int hpAfterRespawn = -1;       // in memory, once the respawn's warp is accepted
    std::vector<int> gamebarSetHp; // the hp of each GAMEBAR SET the player got from the death to the accept
    int x = -1;                    // where the respawn put them
    int y = -1;
    std::map<std::string, std::string> saved; // the row the logout saved
};

Death DieOnTheSpikes(bool restore)
{
    Death d;
    World world(SpikeWorld(restore));
    InGame p = Join(world, "spiked",
                    {{"nav_map", "1"},
                     {"nav_x", std::to_string(kSpikeX)},
                     {"nav_y", std::to_string(kSpikeY)},
                     {"level", "0"},
                     {"hp_max", "10"},
                     {"hp_now", "1"}});
    Player* player = world.gui().players->GetById(p.client->playerId);
    if (player == nullptr) {
        ADD_FAILURE() << "not in the game";
        return d;
    }
    d.maxHp = player->max_hp;
    EXPECT_GT(d.maxHp, 1);
    std::vector<Packet> got = p.client->during(3 * kTicksPerSecond); // the spikes hurt once a second
    bool offered = false;
    std::vector<Packet> afterAccept;
    for (const Packet& packet : got) {
        if (packet.family == OP_EFFECT && packet.action == AC_HIT) {
            d.died = d.died || at(packet.data, 3, 2) == 0; // type, damage, the hp left, the max hp
        }
        if (packet.family == OP_MAP && packet.action == AC_REQUEST && !offered) {
            offered = true;
            EXPECT_EQ(at(packet.data, 0, 1), WarpType_Local) << "the start is on this map";
            p.client->send(OP_MAP, AC_CONFIRM, n(at(packet.data, 1, 2), 2) + n(at(packet.data, 3, 2), 2));
            afterAccept = p.client->during(10);
        }
    }
    got.insert(got.end(), afterAccept.begin(), afterAccept.end());
    EXPECT_TRUE(offered) << "the respawn's warp";
    for (const Packet& packet : Only(got, OP_GAMEBAR, AC_SET)) {
        d.gamebarSetHp.push_back(at(packet.data, 0, 2));
    }
    d.hpAfterRespawn = player->hp;
    d.x = player->x;
    d.y = player->y;
    p.client->connection().peerClosed(); // the logout saves the character
    for (int i = 0; i < 10 && Column(world, p.characterId, "hp_now") == "1"; ++i) {
        world.tick(kTicksPerSecond);
    }
    d.saved = Row(world, p.characterId);
    return d;
}

TEST(WorldRespawnHp, OffAPlayerRespawnsWithZeroHpAndTheLogoutSavesZeroAsTheOriginal)
{
    const Death off = DieOnTheSpikes(false);
    ASSERT_TRUE(off.died);
    EXPECT_EQ(off.x, 1) << "respawned at the start";
    EXPECT_EQ(off.y, 1);
    EXPECT_EQ(off.hpAfterRespawn, 0) << "the original's: no hp after the respawn";
    EXPECT_TRUE(off.gamebarSetHp.empty()) << "no packet added";
    EXPECT_EQ(off.saved.at("hp_now"), "0") << "saved as 0, read back as 0 at the next login";
}

TEST(WorldRespawnHp, OnAPlayerRespawnsWithMaxHpTheClientIsToldAndOnlyHpNowIsSavedDifferently)
{
    const Death on = DieOnTheSpikes(true);
    const Death off = DieOnTheSpikes(false);
    ASSERT_TRUE(on.died);
    EXPECT_EQ(on.x, 1);
    EXPECT_EQ(on.y, 1);
    EXPECT_EQ(on.hpAfterRespawn, on.maxHp) << "full hp after the respawn";
    EXPECT_EQ(on.gamebarSetHp, std::vector<int>{on.maxHp}) << "one GAMEBAR SET with the new hp";
    EXPECT_EQ(on.saved.at("hp_now"), std::to_string(on.maxHp));
    std::map<std::string, std::string> onRest = on.saved;
    std::map<std::string, std::string> offRest = off.saved;
    onRest.erase("hp_now");
    offRest.erase("hp_now");
    EXPECT_EQ(onRest, offRest) << "every other column as the original saves it";
}

} // namespace
} // namespace verity::test
