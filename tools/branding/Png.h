// The PNG files the branding tools take as they are: a Windows .ico packed from them, and the screenshot frame's
// page sized from one (Frame.h).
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
std::string PackIco(const std::vector<IcoImage>& images);

} // namespace verity::branding
