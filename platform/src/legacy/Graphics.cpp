// VCL Graphics stand-ins: TCanvas drawing on a DC, TBitmap loaded from .egf resources (Graphics.hpp).
#include <vcl.h>

#include "Runtime.h"

#include <verity/gfx/Blit.h>
#include <verity/gfx/Convert.h>
#include <verity/gfx/Shapes.h>
#include <verity/res/Dib.h>
#include <verity/text/FontLibrary.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

namespace {

using verity::gfx::ColorRef;
using verity::gfx::PixelBuffer;
using verity::legacy::DeviceContext;

constexpr std::uint32_t kColorMask = 0x00FFFFFFU;
constexpr std::uint32_t kSystemColorFlag = 0x80000000U;
constexpr int kSystemColorIndexMask = 0xFF;

// Windows XP classic system colours (GetSysColor) for the clXxx values the VCL resolves (COLOR_* index).
ColorRef SystemColor(int index)
{
    switch (index) {
    case 5: // COLOR_WINDOW
        return 0xFFFFFFU;
    case 8: // COLOR_WINDOWTEXT
        return 0x000000U;
    case 15: // COLOR_BTNFACE
        return 0xC8D0D4U;
    default:
        return 0x000000U;
    }
}

// ColorToRGB: a TColor as the COLORREF GDI gets.
ColorRef ToRgb(Graphics::TColor color)
{
    const auto value = static_cast<std::uint32_t>(color);
    if (value & kSystemColorFlag)
        return SystemColor(static_cast<int>(value & kSystemColorIndexMask));
    return value & kColorMask;
}

PixelBuffer* Target(HDC dc)
{
    auto* context = verity::legacy::FindDeviceContext(dc);
    return context ? context->target.get() : nullptr;
}

void PutPixel(PixelBuffer& buffer, int x, int y, ColorRef color)
{
    if (x < 0 || y < 0 || x >= buffer.width() || y >= buffer.height())
        return;
    buffer.Set(x, y, verity::gfx::FromColorRef(color, buffer.format()));
}

// Glyph ink over what is there: full coverage is the ink colour (the only case at the default text quality,
// SEMANTICS.md #18); partial coverage mixes each channel the way GDI's grey smoothing does.
void BlendPixel(PixelBuffer& buffer, int x, int y, ColorRef ink, std::uint8_t coverage)
{
    if (coverage == 0 || x < 0 || y < 0 || x >= buffer.width() || y >= buffer.height())
        return;
    if (coverage == UINT8_MAX) {
        PutPixel(buffer, x, y, ink);
        return;
    }
    const ColorRef under = verity::gfx::ToColorRef(buffer.Get(x, y), buffer.format());
    ColorRef mixed = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const unsigned a = (ink >> shift) & 0xFFU;
        const unsigned b = (under >> shift) & 0xFFU;
        mixed |= ((a * coverage + b * (UINT8_MAX - coverage) + UINT8_MAX / 2) / UINT8_MAX) << shift;
    }
    PutPixel(buffer, x, y, mixed);
}

void FillSpan(PixelBuffer& buffer, int left, int right, int y, ColorRef color)
{
    for (int x = left; x < right; ++x)
        PutPixel(buffer, x, y, color);
}

// GDI's cosmetic pen line: Bresenham from (x0, y0) towards (x1, y1), the last point not drawn.
void DrawLine(PixelBuffer& buffer, int x0, int y0, int x1, int y1, ColorRef color)
{
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int step_x = x0 < x1 ? 1 : -1;
    const int step_y = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    while (x0 != x1 || y0 != y1) {
        PutPixel(buffer, x0, y0, color);
        const int twice = 2 * error;
        if (twice >= dy) {
            error += dy;
            x0 += step_x;
        }
        if (twice <= dx) {
            error += dx;
            y0 += step_y;
        }
    }
}

verity::gfx::PixelFormat FormatOf(const verity::res::DibImage& image)
{
    if (image.bits_per_pixel == 24)
        return verity::gfx::kFormatBgr24;
    return verity::gfx::PixelFormat{image.bits_per_pixel, image.red_mask, image.green_mask, image.blue_mask};
}

const verity::text::FontFace* FaceOf(const Graphics::TFont& font)
{
    return verity::text::FontLibrary::Instance().Find(font.Name.c_str(), font.Size, font.Style.Contains(fsBold));
}

} // namespace

namespace Graphics {

// TCanvas

TCanvas::TCanvas()
    : font_(std::make_unique<TFont>()), brush_(std::make_unique<TBrush>()), pen_(std::make_unique<TPen>())
{
    Font = font_.get();
    Brush = brush_.get();
    Pen = pen_.get();
}

TCanvas::~TCanvas() = default;

void __fastcall TCanvas::TextOut(int x, int y, const AnsiString& text)
{
    PixelBuffer* buffer = Target(Handle);
    const verity::text::FontFace* face = FaceOf(*Font);
    if (!buffer || !face)
        return;
    const std::string bytes = text.c_str();
    const int width = face->Width(bytes);
    const int height = face->metrics().height;
    if (Brush->Style == bsSolid)
        for (int row = 0; row < height; ++row)
            FillSpan(*buffer, x, x + width, y + row, ToRgb(Brush->Color));
    const ColorRef ink = ToRgb(Font->Color);
    int pen = x;
    for (const char c : bytes) {
        const verity::text::Glyph& glyph = face->Get(static_cast<unsigned char>(c));
        for (int row = 0; row < glyph.height; ++row)
            for (int column = 0; column < glyph.width; ++column)
                BlendPixel(*buffer, pen + glyph.left + column, y + row, ink,
                           glyph.coverage[static_cast<std::size_t>(row * glyph.width + column)]);
        pen += glyph.advance;
    }
    if (Font->Style.Contains(fsUnderline)) {
        const verity::text::FaceMetrics& metrics = face->metrics();
        for (int row = 0; row < metrics.underline_thickness; ++row)
            FillSpan(*buffer, x, x + width, y + metrics.underline_top + row, ink);
    }
    PenPos = TPoint(x + width, y);
    verity::legacy::Display::Instance().Invalidate();
}

int __fastcall TCanvas::TextWidth(const AnsiString& text)
{
    const verity::text::FontFace* face = FaceOf(*Font);
    return face ? face->Width(text.c_str()) : 0;
}

int __fastcall TCanvas::TextHeight(const AnsiString&)
{
    const verity::text::FontFace* face = FaceOf(*Font);
    return face ? face->metrics().height : 0;
}

void __fastcall TCanvas::Draw(int x, int y, TGraphic* graphic)
{
    if (graphic)
        graphic->DrawOn(*this, x, y);
}

void __fastcall TCanvas::Polyline(const TPoint* points, int points_size)
{
    PixelBuffer* buffer = Target(Handle);
    if (!buffer || points_size < 0)
        return;
    if (Pen->Style != psClear)
        for (int i = 0; i < points_size; ++i)
            DrawLine(*buffer, points[i].x, points[i].y, points[i + 1].x, points[i + 1].y, ToRgb(Pen->Color));
    PenPos = points[points_size];
    verity::legacy::Display::Instance().Invalidate();
}

void __fastcall TCanvas::MoveTo(int x, int y)
{
    PenPos = TPoint(x, y);
}

void __fastcall TCanvas::LineTo(int x, int y)
{
    PixelBuffer* buffer = Target(Handle);
    if (buffer && Pen->Style != psClear)
        DrawLine(*buffer, PenPos.x, PenPos.y, x, y, ToRgb(Pen->Color));
    PenPos = TPoint(x, y);
    verity::legacy::Display::Instance().Invalidate();
}

void __fastcall TCanvas::Rectangle(int x1, int y1, int x2, int y2)
{
    PixelBuffer* buffer = Target(Handle);
    if (!buffer)
        return;
    // GDI: the interior is filled with the brush, the outline drawn inside [x1, x2) x [y1, y2) with the pen.
    if (Brush->Style == bsSolid)
        for (int y = y1; y < y2; ++y)
            FillSpan(*buffer, x1, x2, y, ToRgb(Brush->Color));
    if (Pen->Style != psClear) {
        const ColorRef color = ToRgb(Pen->Color);
        FillSpan(*buffer, x1, x2, y1, color);
        FillSpan(*buffer, x1, x2, y2 - 1, color);
        for (int y = y1; y < y2; ++y) {
            PutPixel(*buffer, x1, y, color);
            PutPixel(*buffer, x2 - 1, y, color);
        }
    }
    verity::legacy::Display::Instance().Invalidate();
}

void __fastcall TCanvas::RoundRect(int x1, int y1, int x2, int y2, int x3, int y3)
{
    PixelBuffer* buffer = Target(Handle);
    if (!buffer)
        return;
    // GDI's shape (SEMANTICS.md #23: measured corners, checked by the GDI oracle), in this pen and brush.
    const int width = x2 - x1;
    const int height = y2 - y1;
    const std::vector<std::uint8_t> shape = verity::gfx::RoundRectShape(width, height, x3, y3);
    const ColorRef brush = ToRgb(Brush->Color);
    const ColorRef pen = ToRgb(Pen->Color);
    const bool fill = Brush->Style == bsSolid;
    const bool outline = Pen->Style != psClear;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const std::uint8_t part = shape[static_cast<std::size_t>(y * width + x)];
            if (part == verity::gfx::kShapePen && outline)
                PutPixel(*buffer, x1 + x, y1 + y, pen);
            else if (part != verity::gfx::kShapeOutside && fill)
                PutPixel(*buffer, x1 + x, y1 + y, brush);
        }
    verity::legacy::Display::Instance().Invalidate();
}

void __fastcall TCanvas::FillRect(const TRect& rect)
{
    PixelBuffer* buffer = Target(Handle);
    if (!buffer || Brush->Style == bsClear)
        return;
    for (int y = rect.top; y < rect.bottom; ++y)
        FillSpan(*buffer, rect.left, rect.right, y, ToRgb(Brush->Color));
    verity::legacy::Display::Instance().Invalidate();
}

TColor TCanvas::GetPixel(int x, int y)
{
    PixelBuffer* buffer = Target(Handle);
    if (!buffer || x < 0 || y < 0 || x >= buffer->width() || y >= buffer->height())
        return static_cast<TColor>(-1); // CLR_INVALID
    return static_cast<TColor>(verity::gfx::ToColorRef(buffer->Get(x, y), buffer->format()));
}

void TCanvas::SetPixel(int x, int y, TColor color)
{
    if (PixelBuffer* buffer = Target(Handle))
        PutPixel(*buffer, x, y, ToRgb(color));
}

// TBitmap

TBitmap::TBitmap() = default;

TBitmap::~TBitmap()
{
    if (canvas_dc_)
        verity::legacy::RemoveDeviceContext(canvas_dc_);
}

int TBitmap::GetWidth() const
{
    return pixels_ ? pixels_->width() : 0;
}

int TBitmap::GetHeight() const
{
    return pixels_ ? pixels_->height() : 0;
}

void TBitmap::SetWidth(int value)
{
    const int height = GetHeight();
    if (value == GetWidth())
        return;
    if (value <= 0 || height <= 0) {
        // An empty bitmap keeps its format but has no pixels.
        pixels_ = std::make_shared<PixelBuffer>(std::max(value, 0), height,
                                                pixels_ ? pixels_->format() : verity::gfx::kFormatXrgb32);
    } else {
        auto resized = std::make_shared<PixelBuffer>(value, height, pixels_->format());
        verity::gfx::Copy(*resized, 0, 0, *pixels_, verity::gfx::Rect{0, 0, std::min(value, pixels_->width()), height},
                          std::nullopt);
        pixels_ = resized;
    }
    handle_.reset();
}

void TBitmap::SetHeight(int value)
{
    const int width = GetWidth();
    if (value == GetHeight())
        return;
    if (value <= 0 || width <= 0) {
        pixels_ = std::make_shared<PixelBuffer>(width, std::max(value, 0),
                                                pixels_ ? pixels_->format() : verity::gfx::kFormatXrgb32);
    } else {
        auto resized = std::make_shared<PixelBuffer>(width, value, pixels_->format());
        verity::gfx::Copy(*resized, 0, 0, *pixels_, verity::gfx::Rect{0, 0, width, std::min(value, pixels_->height())},
                          std::nullopt);
        pixels_ = resized;
    }
    handle_.reset();
}

void __fastcall TBitmap::LoadFromResourceID(unsigned instance, int resource_id)
{
    // The game passes the HMODULE it keeps in an int (SEMANTICS.md #21): a module table number (Runtime.h).
    const auto* module = verity::legacy::FindModule(instance);
    std::span<const std::uint8_t> data;
    std::vector<std::uint8_t> fetched;
    if (module && resource_id >= 0 && resource_id <= 0xFFFF)
        data = module->FindBitmap(static_cast<std::uint16_t>(resource_id), fetched);
    verity::res::DibImage image;
    if (data.empty() || verity::res::ParsePackedDib(data, image) != verity::res::DibError::None)
        throw EResNotFound("Resource " + IntToStr(resource_id) + " not found");
    auto pixels = std::make_shared<PixelBuffer>(image.width, image.height, FormatOf(image));
    const std::size_t row_bytes =
        static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.bits_per_pixel / 8);
    for (int y = 0; y < image.height; ++y)
        std::memcpy(pixels->Row(y), image.Pixel(0, y), row_bytes);
    pixels_ = std::move(pixels);
    handle_.reset();
}

void TBitmap::DrawOn(TCanvas& canvas, int x, int y)
{
    PixelBuffer* dest = Target(canvas.Handle);
    if (!dest || !pixels_ || pixels_->empty())
        return;
    // TBitmap.Draw: a transparent bitmap leaves out the pixels of its transparent colour, matched in the bitmap's
    // own format; otherwise a plain copy converting the format (StretchBlt at 1:1).
    const bool transparent = Transparent;
    const std::uint32_t key = verity::gfx::FromColorRef(ToRgb(GetTransparentColor()), pixels_->format());
    const verity::gfx::Rect area = verity::gfx::Intersect(
        verity::gfx::Rect{x, y, x + pixels_->width(), y + pixels_->height()}, verity::gfx::Bounds(*dest));
    const bool same = dest->format() == pixels_->format();
    for (int dy = area.top; dy < area.bottom; ++dy)
        for (int dx = area.left; dx < area.right; ++dx) {
            const std::uint32_t raw = pixels_->Get(dx - x, dy - y);
            if (transparent && raw == key)
                continue;
            dest->Set(dx, dy,
                      same
                          ? raw
                          : verity::gfx::FromColorRef(verity::gfx::ToColorRef(raw, pixels_->format()), dest->format()));
        }
    verity::legacy::Display::Instance().Invalidate();
}

void TBitmap::SetTransparentColor(TColor color)
{
    transparent_color_ = color;
    TransparentMode = tmFixed;
}

TColor TBitmap::GetTransparentColor() const
{
    if (TransparentMode == tmFixed)
        return transparent_color_;
    // tmAuto: the colour of the bottom-left pixel.
    if (!pixels_ || pixels_->empty())
        return clBlack;
    return static_cast<TColor>(verity::gfx::ToColorRef(pixels_->Get(0, pixels_->height() - 1), pixels_->format()));
}

HBITMAP TBitmap::GetHandle()
{
    if (!pixels_)
        pixels_ = std::make_shared<PixelBuffer>(0, 0, verity::gfx::kFormatXrgb32);
    if (!handle_)
        handle_ = std::make_unique<verity::legacy::GdiBitmap>(verity::legacy::GdiBitmap{pixels_});
    return handle_.get();
}

TCanvas* TBitmap::GetCanvas()
{
    if (!canvas_)
        canvas_ = std::make_unique<TCanvas>();
    if (!canvas_dc_)
        canvas_dc_ = verity::legacy::AddDeviceContext(std::make_unique<DeviceContext>());
    verity::legacy::FindDeviceContext(canvas_dc_)->target = pixels_;
    canvas_->Handle = canvas_dc_;
    return canvas_.get();
}

} // namespace Graphics
