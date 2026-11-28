#pragma once

// Which key changes must wait for a multimedia tick before they are applied (SEMANTICS.md #13).
//
// The game reads the keyboard only at its ticks (DirectInput's device state, polled every 12 ms), and on XP that timer
// thread ran in real time, so every state a person's keys held for 12 ms or more was polled at least once. The game
// acts on two kinds of state: one typing key down alone (it types that key; Shift decides its case) and a key's
// release before the same key goes down again (a doubled letter). In a browser input can reach the program late:
// under load several key changes arrive together, stamped before ticks that have already run. Applied one after the
// other with no tick between, they would skip those states, and a letter, a doubled letter or a capital vanishes.
//
// So a change waits for the next tick when, since the last tick, the same key has changed, or a change has left
// exactly one typing key down (Shift, Ctrl and Alt are not typing keys). Every other state in between (several keys
// down, only modifiers down) types nothing, so typing faster than the poll is spread about one tick per key.

#include <verity/host/Host.h>

#include <array>
#include <cstdint>

namespace verity::legacy {

class KeyPacing {
public:
    using Ticks = std::uint64_t;

    // Whether applying `change` (a key event that changes the keyboard: Keyboard::Down differs) now, after `ticks`
    // multimedia ticks, would replace a state no tick has polled yet.
    [[nodiscard]] bool MustWait(const host::Event& change, Ticks ticks) const;

    // Records `change` as applied after `ticks` ticks; `typing_keys_down` is how many typing keys are down after it.
    void Applied(const host::Event& change, Ticks ticks, int typing_keys_down);

    // Shift, Ctrl and Alt (either side), by DirectInput scan code.
    [[nodiscard]] static bool IsModifier(int scan_code);

private:
    static constexpr Ticks kNever = ~Ticks{0};
    std::array<Ticks, 256> key_changed_at_{[] {
        std::array<Ticks, 256> never{};
        never.fill(kNever);
        return never;
    }()};
    Ticks lone_key_at_ = kNever; // the tick count when a change last left exactly one typing key down
};

} // namespace verity::legacy
