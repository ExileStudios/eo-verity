#pragma once

// How far the multimedia ticks may run while a text key is held in a text box (SEMANTICS.md #13).
//
// The game reads the keyboard only at its ticks, and a key it sees held long enough repeats: 0.0.28 types it again
// after 40 ticks of 12 ms, 0.3.29K after 74 of 6 ms. On XP DirectInput read the device as it stood at each tick, so
// the game saw a key held exactly as long as it was. In a browser a key's release can reach the page late while the
// page runs on (a machine under load, a throttled tab): the ticks that ran meanwhile saw the key still held, and past
// the repeat point they typed it again ("Secret12" became "SSeccret122", and the login was refused).
//
// So while the game has a text box focused (Loop.h, TextEntry), the ticks stop at kHoldMs past a held text key's
// press until its release arrives or the system's own key repeat shows it is still held; after each repeat, they may
// run kRepeatSlackMs past it. A key held in a text box then repeats at the system's repeat point, as text boxes do.
// A key that neither repeats nor is let go within kGiveUpMs (a system that sends no repeats) holds nothing back after
// that. Walking, the F-keys and every other key outside text entry keep their timing.

#include <verity/host/Host.h>

#include <array>
#include <cstdint>

namespace verity::legacy {

class TypingHold {
public:
    static constexpr std::uint64_t kHoldMs = 250;
    static constexpr std::uint64_t kRepeatSlackMs = 50;
    static constexpr std::uint64_t kGiveUpMs = 1000;

    // Records a key event the loop has applied: a text key's press, its system repeats and its release.
    void Applied(const host::Event& event);

    // The time the ticks may run up to: `known` (how far the input is known), or less while a text key is held in
    // text entry and its release might still be on its way. `now` is the host's clock.
    [[nodiscard]] std::uint64_t Limit(std::uint64_t known, std::uint64_t now, bool text_entry) const;

    // When the hold lifts by itself (kGiveUpMs after the press of the oldest held key that has not repeated), or 0
    // when no such key is held.
    [[nodiscard]] std::uint64_t GivesUpAtMs() const;

    // The keys that type in a text box: letters, digits, signs, Space and Backspace (DirectInput scan codes).
    [[nodiscard]] static bool IsTextKey(int scan_code);

private:
    struct Held {
        bool down = false;
        bool repeated = false;
        std::uint64_t pressed_ms = 0;
        std::uint64_t last_seen_ms = 0; // the press, or the latest system repeat
    };
    std::array<Held, 256> held_{};
};

} // namespace verity::legacy
