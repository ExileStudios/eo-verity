// Unattended input for native runs (VERITY_STEPS): a script in the e2e flows' step format (tests/e2e/flows/*.steps),
// played into the host's event queue on its own clock. It belongs with VERITY_EXIT_AFTER_MS and VERITY_SCREENSHOT,
// the other variables for a run with nobody at the keyboard (Entry.cpp); a program started without it sees only the
// player's input.
//
// The subset natively: `click:X,Y` (a left click at game pixels X,Y), `type:TEXT` (letters, digits and the printable
// ASCII a US keyboard types, shift held for capitals and shifted symbols), `key:NAME` (Tab, Enter, Escape, Space,
// Backspace, Up, Down, Left, Right, F1-F12, or one character), `wait:MS`, `shot:NAME` (the frame on screen, as
// NAME.bmp in VERITY_SHOTS) and `close` (ask the window to close). Blank lines and lines starting with # are skipped;
// any other step (the browser's packet: waits, say) is ignored, so a native script waits with wait: instead.
#pragma once

#include <verity/host/Host.h>

#include <cstdint>
#include <string>
#include <vector>

namespace verity::host {

struct ScriptedInput {
    std::uint64_t at_ms = 0; // after the script's start
    enum class Kind { kEvent, kShot } kind = Kind::kEvent;
    Event event;
    std::string shot; // kShot: the file name, without the folder
};

// The script's input in time order. Throws std::runtime_error naming the line for a step that cannot be played.
std::vector<ScriptedInput> ParseSteps(const std::string& text);

} // namespace verity::host
