#include "Png.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace verity::branding {

namespace {

std::uint32_t BigEndian32(std::string_view b, std::size_t at)
{
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        v = (v << 8U) | static_cast<unsigned char>(b[at + i]);
    }
    return v;
}

void Little(std::string& out, std::uint32_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i) {
        out += static_cast<char>((v >> (8U * static_cast<unsigned>(i))) & 0xFFU);
    }
}

} // namespace

PngSize ReadPngSize(std::string_view bytes)
{
    constexpr std::string_view kSignature("\x89PNG\r\n\x1a\n", 8);
    if (bytes.size() < 24 || bytes.substr(0, 8) != kSignature || bytes.substr(12, 4) != "IHDR") {
        throw std::runtime_error("not a PNG");
    }
    return {BigEndian32(bytes, 16), BigEndian32(bytes, 20)};
}

std::string PackIco(const std::vector<IcoImage>& images)
{
    struct Entry {
        PngSize size;
        const std::string* png;
    };
    std::vector<Entry> entries;
    for (const IcoImage& image : images) {
        PngSize size;
        try {
            size = ReadPngSize(image.png);
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(image.name + ": " + e.what());
        }
        if (size.width > 256 || size.height > 256) {
            throw std::runtime_error(image.name + ": " + std::to_string(size.width) + "x" +
                                     std::to_string(size.height) + " is larger than 256");
        }
        entries.push_back({size, &image.png});
    }
    if (entries.size() > 0xFFFF) {
        throw std::runtime_error("an .ico holds at most 65535 images");
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const Entry& a, const Entry& b) { return a.size.width < b.size.width; });
    std::string out;
    Little(out, 0, 2); // reserved
    Little(out, 1, 2); // an icon
    Little(out, static_cast<std::uint32_t>(entries.size()), 2);
    std::size_t offset = 6 + 16 * entries.size();
    for (const Entry& e : entries) {
        if (offset + e.png->size() > 0xFFFFFFFFu) {
            throw std::runtime_error("the images are too large for an .ico");
        }
        Little(out, e.size.width % 256, 1);
        Little(out, e.size.height % 256, 1);
        Little(out, 0, 1);  // no palette
        Little(out, 0, 1);  // reserved
        Little(out, 1, 2);  // planes
        Little(out, 32, 2); // bits per pixel
        Little(out, static_cast<std::uint32_t>(e.png->size()), 4);
        Little(out, static_cast<std::uint32_t>(offset), 4);
        offset += e.png->size();
    }
    for (const Entry& e : entries) {
        out += *e.png;
    }
    return out;
}

} // namespace verity::branding
