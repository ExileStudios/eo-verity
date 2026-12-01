// SEMANTICS.md S-UNINIT (members): every allocation starts zeroed, as fresh BCB5 heap memory did, so a member the
// constructor leaves unset reads 0 (src/app/ZeroedHeap.cpp, linked into the server and these tests).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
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
        // a block freed with data in it and taken again still starts zeroed. Compared as bytes: the analyzer takes a
        // new block's ints for garbage, not knowing the replaced operator new zeroes it.
        constexpr std::size_t kCount = 64;
        auto* block = new int[kCount];
        const std::array<int, kCount> zeros{};
        EXPECT_EQ(std::memcmp(block, zeros.data(), sizeof zeros), 0) << "round " << round;
        std::fill_n(block, kCount, -1);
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
