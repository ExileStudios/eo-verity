#include "TypingHold.h"

#include <algorithm>

namespace verity::legacy {

bool TypingHold::IsTextKey(int scan_code)
{
    // DIK_1 .. DIK_BACK (digits, - and =, Backspace), DIK_Q .. DIK_RBRACKET, DIK_A .. DIK_GRAVE,
    // DIK_BACKSLASH .. DIK_SLASH, DIK_SPACE.
    return (scan_code >= 0x02 && scan_code <= 0x0E) || (scan_code >= 0x10 && scan_code <= 0x1B) ||
           (scan_code >= 0x1E && scan_code <= 0x29) || (scan_code >= 0x2B && scan_code <= 0x35) || scan_code == 0x39;
}

void TypingHold::Applied(const host::Event& event)
{
    if (!IsTextKey(event.scan_code))
        return;
    Held& key = held_[static_cast<std::size_t>(event.scan_code)];
    if (event.type == host::EventType::kKeyUp) {
        key = Held{};
    } else if (event.type == host::EventType::kKeyDown) {
        if (!key.down) {
            key = Held{true, false, event.time_ms, event.time_ms};
        } else if (event.repeat) {
            key.repeated = true;
            key.last_seen_ms = std::max(key.last_seen_ms, event.time_ms);
        }
    }
}

std::uint64_t TypingHold::Limit(std::uint64_t known, std::uint64_t now, bool text_entry) const
{
    if (!text_entry)
        return known;
    std::uint64_t limit = known;
    for (const Held& key : held_) {
        if (!key.down || (!key.repeated && now >= key.pressed_ms + kGiveUpMs))
            continue;
        const std::uint64_t allowed = key.repeated ? key.last_seen_ms + kRepeatSlackMs : key.pressed_ms + kHoldMs;
        limit = std::min(limit, allowed);
    }
    return limit;
}

std::uint64_t TypingHold::GivesUpAtMs() const
{
    std::uint64_t at = 0;
    for (const Held& key : held_) {
        if (key.down && !key.repeated && (at == 0 || key.pressed_ms + kGiveUpMs < at))
            at = key.pressed_ms + kGiveUpMs;
    }
    return at;
}

} // namespace verity::legacy
