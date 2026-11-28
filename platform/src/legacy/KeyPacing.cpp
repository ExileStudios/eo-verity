#include "KeyPacing.h"

namespace verity::legacy {

namespace {

constexpr int kLeftShift = 0x2A;
constexpr int kRightShift = 0x36;
constexpr int kLeftControl = 0x1D;
constexpr int kRightControl = 0x9D;
constexpr int kLeftAlt = 0x38;
constexpr int kRightAlt = 0xB8;

bool InRange(int scan_code)
{
    return scan_code > 0 && scan_code < 256;
}

} // namespace

bool KeyPacing::IsModifier(int scan_code)
{
    switch (scan_code) {
    case kLeftShift:
    case kRightShift:
    case kLeftControl:
    case kRightControl:
    case kLeftAlt:
    case kRightAlt:
        return true;
    default:
        return false;
    }
}

bool KeyPacing::MustWait(const host::Event& change, Ticks ticks) const
{
    if (!InRange(change.scan_code))
        return false;
    return key_changed_at_[static_cast<std::size_t>(change.scan_code)] == ticks || lone_key_at_ == ticks;
}

void KeyPacing::Applied(const host::Event& change, Ticks ticks, int typing_keys_down)
{
    if (!InRange(change.scan_code))
        return;
    key_changed_at_[static_cast<std::size_t>(change.scan_code)] = ticks;
    if (typing_keys_down == 1)
        lone_key_at_ = ticks;
}

} // namespace verity::legacy
