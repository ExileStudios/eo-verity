// The GDI oracle (SEMANTICS.md #17 and #23): asks this machine's GDI what it does, and checks the platform's rules
// against it. Windows only; draws into memory DIBs, never a window.
//
//   colour  every 16-bit pixel (RGB565 bitfields and RGB555) and a sweep of 24-bit pixels drawn by GDI onto a
//           32-bit DIB, compared with verity::gfx::ToColorRef under the expansion rule in force
//   round   RoundRect with the client's two corner sizes (4 x 4 and 10 x 10) over rectangles up to 64 x 40,
//           compared with verity::gfx::RoundRectShape
//
// Exit code 0 when every comparison holds; otherwise the first differences are printed.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <verity/gfx/Convert.h>
#include <verity/gfx/Shapes.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

int g_reported = 0; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): caps the differences printed

struct Dib {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    void* bits = nullptr;

    Dib(int width, int height, int bpp, const DWORD* masks)
    {
        struct {
            BITMAPINFOHEADER header;
            DWORD masks[3];
        } info{};
        info.header.biSize = sizeof(info.header);
        info.header.biWidth = width;
        info.header.biHeight = -height;
        info.header.biPlanes = 1;
        info.header.biBitCount = static_cast<WORD>(bpp);
        info.header.biCompression = masks ? BI_BITFIELDS : BI_RGB;
        if (masks)
            std::memcpy(info.masks, masks, sizeof(info.masks));
        dc = CreateCompatibleDC(nullptr);
        bitmap = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&info), DIB_RGB_COLORS, &bits, nullptr, 0);
        old = SelectObject(dc, bitmap);
    }
    ~Dib()
    {
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    Dib(const Dib&) = delete;
    Dib& operator=(const Dib&) = delete;
};

int CheckColour(const char* name, const verity::gfx::PixelFormat& format, const DWORD* masks, int bpp, int count)
{
    constexpr int kWidth = 256;
    const int height = (count + kWidth - 1) / kWidth;
    Dib source(kWidth, height, bpp, masks);
    Dib dest(kWidth, height, 32, nullptr);
    const int bytes = bpp / 8;
    const int pitch = ((kWidth * bytes) + 3) & ~3;
    auto* src = static_cast<std::uint8_t*>(source.bits);
    for (int i = 0; i < count; ++i) {
        std::uint8_t* at = src + (i / kWidth) * pitch + (i % kWidth) * bytes;
        const auto raw = static_cast<std::uint32_t>(bpp == 24 ? (i * 0x010101U * 37U + static_cast<unsigned>(i)) : i);
        for (int b = 0; b < bytes; ++b)
            at[b] = static_cast<std::uint8_t>(raw >> (8 * b));
    }
    GdiFlush();
    BitBlt(dest.dc, 0, 0, kWidth, height, source.dc, 0, 0, SRCCOPY);
    GdiFlush();
    int wrong = 0;
    const auto* out = static_cast<const std::uint32_t*>(dest.bits);
    for (int i = 0; i < count; ++i) {
        const std::uint8_t* at = src + (i / kWidth) * pitch + (i % kWidth) * bytes;
        std::uint32_t raw = 0;
        for (int b = 0; b < bytes; ++b)
            raw |= static_cast<std::uint32_t>(at[b]) << (8 * b);
        const std::uint32_t gdi = out[i] & 0xFFFFFFU; // 0x00RRGGBB
        const verity::gfx::ColorRef ours = verity::gfx::ToColorRef(raw, format);
        const std::uint32_t ours_rgb = ((ours & 0xFFU) << 16) | (ours & 0xFF00U) | ((ours >> 16) & 0xFFU);
        if (gdi != ours_rgb && wrong++ < 5)
            std::printf("  %s raw %06X: GDI %06X, platform %06X\n", name, raw, gdi, ours_rgb);
    }
    std::printf("colour %s: %d of %d differ\n", name, wrong, count);
    return wrong;
}

int CheckRoundRect(int width, int height, int corner)
{
    // Black pen, white brush on a grey background: 0 = untouched, 1 = brush, 2 = pen.
    const int margin = 2;
    Dib dib(width + 2 * margin, height + 2 * margin, 32, nullptr);
    auto* pixels = static_cast<std::uint32_t*>(dib.bits);
    const int stride = width + 2 * margin;
    for (int i = 0; i < stride * (height + 2 * margin); ++i)
        pixels[i] = 0x808080;
    HPEN pen = CreatePen(PS_SOLID, 0, RGB(0, 0, 0));
    HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
    HGDIOBJ old_pen = SelectObject(dib.dc, pen);
    HGDIOBJ old_brush = SelectObject(dib.dc, brush);
    RoundRect(dib.dc, margin, margin, margin + width, margin + height, corner, corner);
    GdiFlush();
    SelectObject(dib.dc, old_pen);
    SelectObject(dib.dc, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);
    const std::vector<std::uint8_t> ours = verity::gfx::RoundRectShape(width, height, corner, corner);
    if (width == 2 * corner + 4 && height == 2 * corner + 4) {
        std::printf("GDI corner %d (. outside, o brush, # pen):\n", corner);
        for (int y = 0; y < corner; ++y) {
            std::printf("  ");
            for (int x = 0; x < corner; ++x) {
                const std::uint32_t p = pixels[(y + margin) * stride + x + margin] & 0xFFFFFFU;
                std::putchar(p == 0x808080 ? '.' : (p == 0xFFFFFF ? 'o' : '#'));
            }
            std::putchar('\n');
        }
    }
    int wrong = 0;
    for (int y = -margin; y < height + margin; ++y)
        for (int x = -margin; x < width + margin; ++x) {
            const std::uint32_t p = pixels[(y + margin) * stride + x + margin] & 0xFFFFFFU;
            const int gdi = p == 0x808080 ? 0 : (p == 0xFFFFFF ? 1 : 2);
            const bool inside = x >= 0 && y >= 0 && x < width && y < height;
            const int mine = inside ? ours[static_cast<std::size_t>(y * width + x)] : 0;
            if (gdi != mine && wrong++ == 0 && g_reported++ < 12)
                std::printf("  RoundRect %dx%d corner %d at (%d,%d): GDI %d, platform %d\n", width, height, corner, x,
                            y, gdi, mine);
        }
    return wrong;
}

void PrintCorner(int corner)
{
    const int size = 2 * corner + 4;
    const std::vector<std::uint8_t> ours = verity::gfx::RoundRectShape(size, size, corner, corner);
    std::printf("platform corner %d (. outside, o brush, # pen):\n", corner);
    for (int y = 0; y < corner; ++y) {
        std::printf("  ");
        for (int x = 0; x < corner; ++x)
            std::putchar(".o#"[ours[static_cast<std::size_t>(y * size + x)]]);
        std::putchar('\n');
    }
}

} // namespace

int main()
{
    int failures = 0;
    const DWORD masks565[3] = {0xF800, 0x07E0, 0x001F};
    failures += CheckColour("RGB565", verity::gfx::kFormatRgb565, masks565, 16, 65536) != 0;
    failures += CheckColour("RGB555", verity::gfx::kFormatRgb555, nullptr, 16, 32768) != 0;
    failures += CheckColour("BGR24", verity::gfx::kFormatBgr24, nullptr, 24, 65536) != 0;
    for (const int corner : {4, 10}) {
        int wrong_sizes = 0;
        int sizes = 0;
        // Rectangles at least as large as the corner: the only ones the client draws (balloons are at least 15 x 22
        // with 10 x 10 corners). Below that GDI shrinks the corner ellipse to the rectangle, which the table does
        // not cover.
        for (int width = corner; width <= 64; ++width)
            for (int height = corner; height <= 40; ++height) {
                ++sizes;
                if (CheckRoundRect(width, height, corner) != 0) {
                    ++wrong_sizes;
                    if (std::getenv("VERITY_ORACLE_LIST"))
                        std::printf("  differs: %dx%d corner %d\n", width, height, corner);
                }
            }
        std::printf("RoundRect corner %d: %d of %d sizes differ\n", corner, wrong_sizes, sizes);
        failures += wrong_sizes != 0;
        PrintCorner(corner);
    }
    std::printf(failures == 0 ? "GDI ORACLE ok\n" : "GDI ORACLE differences\n");
    return failures == 0 ? 0 : 1;
}
