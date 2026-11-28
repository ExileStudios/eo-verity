// SEMANTICS.md S-UNINIT (members): every allocation starts zeroed, as fresh BCB5 heap memory did, so a member the
// constructor leaves unset reads 0 (src/app/ZeroedHeap.cpp, linked into the server and these tests).
#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "Player.h"
#include "net/Connection.h"

namespace {

class NoConnection final : public verity::net::Connection {
public:
    void start(Handlers /*handlers*/) override {}
    void send(std::string /*bytes*/) override {}
    void close() override {}
    std::string remoteAddress() const override { return "127.0.0.1"; }
    bool isWebSocket() const override { return false; }
};

} // namespace

TEST(ZeroedHeap, AnArrayStartsAtZero)
{
    for (int round = 0; round < 3; ++round) {
        // a block freed with data in it and taken again still starts zeroed
        auto* block = new int[64];
        for (int i = 0; i < 64; ++i) {
            EXPECT_EQ(block[i], 0);
            block[i] = -1;
        }
        delete[] block;
    }
}

// The oracle's run C: a player's first warp draws no new session id, so its warp_effect, never set by the
// constructor, was not negative (Packets.cpp Player_Warp: `if (player->warp_effect < 0) session_id = random(...)`).
TEST(ZeroedHeap, ANewPlayersWarpEffectIsZero)
{
    TCustomWinSocket socket(nullptr, std::make_shared<NoConnection>(), 1204);
    for (int round = 0; round < 2; ++round) {
        auto* player = new Player(&socket);
        EXPECT_EQ(player->warp_effect, 0);
        player->warp_effect = -7; // what a reused block could hold, if the heap did not zero it
        delete player;
    }
}
