// ADAPTATIONS.md A-IDTABLE: `Players::by_id`, the players by socket handle, as BCB5 laid it out.
//
// In the original, `Player *by_id[MAX_PLAYER_ID]` follows `vector<Player *> players` in `Players`. BCB5's
// Rogue Wave vector (with the GameServer's flags) is 32 bytes: buffer size, start, finish, then the end-of-storage
// basis (allocator, pointer) aligned to 8, so its last 4 bytes are padding that nothing writes. The units read
// `by_id[player->trade_partner_id]` while the id is still -1 (no partner); that read lands on those padding bytes.
// `Players` is a single block of about 400 KB allocated at start-up from fresh pages, so the padding is zero:
// `by_id[-1]` is a null player, and a write to it (a closed socket's handle is -1) stays there for the next read.
// Every other index outside the array is unreachable from the protocol (ids are two EO digits, 0..64008); it is
// raised as the access violation the read could have been (SEMANTICS.md S-AV).
#pragma once

#include <array>
#include <cstddef>
#include <string>

#include <compat/SysUtils.h>

namespace verity::port {

template <class T, int N> class IdTable {
public:
    T*& operator[](int id)
    {
        if (id >= 0 && id < N) {
            return slots_[static_cast<std::size_t>(id)];
        }
        if (id == -1) {
            return padding_;
        }
        const std::string text = "Access violation: Players::by_id[" + std::to_string(id) + "]";
        throw Sysutils::EAccessViolation(System::AnsiString(text.c_str()));
    }

private:
    T* padding_ = nullptr; // the vector's last 4 bytes in BCB5's layout
    std::array<T*, N> slots_{};
};

} // namespace verity::port
