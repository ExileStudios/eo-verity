// The PNG files the branding tools take as they are: a Windows .ico packed from them, and the screenshot frame's
// page sized from one (brand.md, "Screenshot frame").
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace verity::branding {

struct PngSize {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

// The size in a PNG's IHDR chunk; throws std::runtime_error("not a PNG") when `bytes` has no PNG signature followed
// by an IHDR chunk.
PngSize ReadPngSize(std::string_view bytes);

struct IcoImage {
    std::string name; // for a message
    std::string png;  // the file's bytes
};

// A Windows .ico (PNG-compressed entries, Windows Vista and later): the directory, sorted by width (images of the
// same width keep their order), then each PNG byte for byte. A side of 256 is written as 0; colour count 0, one
// plane, 32 bits per pixel. Throws std::runtime_error for a file that is not a PNG ("NAME: not a PNG") or has a side
// over 256 ("NAME: WxH is larger than 256").
std::string PackIco(std::vector<IcoImage> images);

// The screenshot frame's page: a navy mat with a gold hairline, and a footer strip that carries the caption (left)
// and the horizontal wordmark (right). The screenshot is never scaled, cropped or covered.
struct FramePage {
    long long width = 0; // the page's size, for the renderer's window
    long long height = 0;
    std::string html;
};

// The page around a `shot`-sized screenshot at `imageUrl`, with `caption` as given (HTML). The wordmark is
// ../wordmark-horizontal-on-dark.svg, so the page goes in a folder beside the branding files (work/).
FramePage MakeFrame(PngSize shot, const std::string& imageUrl, const std::string& caption);

} // namespace verity::branding
