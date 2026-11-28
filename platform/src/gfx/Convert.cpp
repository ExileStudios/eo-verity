#include <verity/gfx/Convert.h>

#include <bit>

namespace verity::gfx {

namespace {

constexpr int kChannelBits = 8;
constexpr std::uint32_t kChannelMax = 0xFFU;

Expansion g_expansion = Expansion::kReplicate; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

// One channel of a raw pixel, scaled to 8 bits.
std::uint32_t Extract(std::uint32_t raw, std::uint32_t mask)
{
    if (mask == 0)
        return 0;
    const int shift = std::countr_zero(mask);
    const int bits = std::popcount(mask);
    const std::uint32_t value = (raw & mask) >> shift;
    if (bits >= kChannelBits)
        return (value >> (bits - kChannelBits)) & kChannelMax;
    if (g_expansion == Expansion::kZeroFill)
        return (value << (kChannelBits - bits)) & kChannelMax;
    // Copies of the value from the top down: 5 bits abcde -> abcdeabc, 6 bits abcdef -> abcdefab.
    std::uint32_t wide = 0;
    for (int position = kChannelBits - bits; position > -bits; position -= bits)
        wide |= position >= 0 ? value << position : value >> -position;
    return wide & kChannelMax;
}

// An 8-bit channel placed into a mask, keeping its high bits.
std::uint32_t Insert(std::uint32_t channel, std::uint32_t mask)
{
    if (mask == 0)
        return 0;
    const int shift = std::countr_zero(mask);
    const int bits = std::popcount(mask);
    const std::uint32_t value =
        bits >= kChannelBits ? channel << (bits - kChannelBits) : channel >> (kChannelBits - bits);
    return (value << shift) & mask;
}

} // namespace

Expansion CurrentExpansion()
{
    return g_expansion;
}

void SetExpansion(Expansion rule)
{
    g_expansion = rule;
}

ColorRef ToColorRef(std::uint32_t raw, const PixelFormat& format)
{
    return MakeColorRef(static_cast<std::uint8_t>(Extract(raw, format.red_mask)),
                        static_cast<std::uint8_t>(Extract(raw, format.green_mask)),
                        static_cast<std::uint8_t>(Extract(raw, format.blue_mask)));
}

std::uint32_t FromColorRef(ColorRef color, const PixelFormat& format)
{
    const std::uint32_t red = color & kChannelMax;
    const std::uint32_t green = (color >> kChannelBits) & kChannelMax;
    const std::uint32_t blue = (color >> (2 * kChannelBits)) & kChannelMax;
    return Insert(red, format.red_mask) | Insert(green, format.green_mask) | Insert(blue, format.blue_mask);
}

void ConvertInto(PixelBuffer& dest, const PixelBuffer& source)
{
    const bool same = dest.format() == source.format();
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x) {
            const std::uint32_t raw = source.Get(x, y);
            dest.Set(x, y, same ? raw : FromColorRef(ToColorRef(raw, source.format()), dest.format()));
        }
}

} // namespace verity::gfx
