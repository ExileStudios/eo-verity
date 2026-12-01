// gdi32 / msimg32 stand-ins: memory DCs, SelectObject, BitBlt and TransparentBlt on the platform's pixel buffers.
//
// GDI clips every operation to both bitmaps and never fails a blit for leaving them; a blit between formats
// converts each pixel through its RGB colour (verity/gfx/Convert.h, SEMANTICS.md #17).
#include "Runtime.h"

#include <verity/gfx/Blit.h>
#include <verity/gfx/Convert.h>

#include <vcl.h>

namespace {

using verity::gfx::PixelBuffer;
using verity::gfx::Rect;
using verity::legacy::DeviceContext;
using verity::legacy::GdiBitmap;
using verity::legacy::HandleTable;

HandleTable<DeviceContext>& Contexts()
{
    // Never destroyed: an object destroyed at exit (a TBitmap's canvas DC, say) may still free its handle.
    static auto* table = new HandleTable<DeviceContext>();
    return *table;
}

DeviceContext* Context(HDC dc)
{
    return verity::legacy::FindDeviceContext(dc);
}

// Copies a w x h block from (sx, sy) of source to (x, y) of dest, clipped to both, converting the format.
// `keep` decides per source pixel whether it is drawn.
template <class Keep>
void CopyClipped(PixelBuffer& dest, int x, int y, int width, int height, const PixelBuffer& source, int sx, int sy,
                 Keep keep)
{
    const Rect wanted{x, y, x + width, y + height};
    const Rect visible = verity::gfx::Intersect(wanted, verity::gfx::Bounds(dest));
    const bool same = dest.format() == source.format();
    for (int dy = visible.top; dy < visible.bottom; ++dy) {
        const int row = sy + (dy - y);
        if (row < 0 || row >= source.height())
            continue;
        for (int dx = visible.left; dx < visible.right; ++dx) {
            const int column = sx + (dx - x);
            if (column < 0 || column >= source.width())
                continue;
            const std::uint32_t raw = source.Get(column, row);
            if (!keep(raw))
                continue;
            dest.Set(dx, dy,
                     same ? raw
                          : verity::gfx::FromColorRef(verity::gfx::ToColorRef(raw, source.format()), dest.format()));
        }
    }
}

} // namespace

namespace verity::legacy {

void* AddDeviceContext(std::unique_ptr<DeviceContext> context)
{
    return ToHandle<void*>(Contexts().Add(std::move(context)));
}

bool RemoveDeviceContext(const void* dc)
{
    return Contexts().Remove(HandleNumber(dc));
}

DeviceContext* FindDeviceContext(const void* dc)
{
    return Contexts().Find(HandleNumber(dc));
}

} // namespace verity::legacy

HDC CreateCompatibleDC(HDC)
{
    return verity::legacy::AddDeviceContext(std::make_unique<DeviceContext>());
}

BOOL DeleteDC(HDC dc)
{
    return verity::legacy::RemoveDeviceContext(dc) ? 1 : 0;
}

HGDIOBJ SelectObject(HDC dc, HGDIOBJ object)
{
    DeviceContext* context = Context(dc);
    if (!context)
        return nullptr;
    HGDIOBJ previous = context->selected;
    context->selected = object;
    context->target = object ? static_cast<GdiBitmap*>(object)->pixels : nullptr;
    return previous;
}

BOOL BitBlt(HDC dest, int x, int y, int width, int height, HDC source, int source_x, int source_y, DWORD rop)
{
    DeviceContext* to = Context(dest);
    DeviceContext* from = Context(source);
    if (rop != SRCCOPY || !to || !from || !to->target || !from->target)
        return 0;
    CopyClipped(*to->target, x, y, width, height, *from->target, source_x, source_y,
                [](std::uint32_t) { return true; });
    verity::legacy::Display::Instance().Invalidate();
    return 1;
}

BOOL TransparentBlt(HDC dest, int x, int y, int width, int height, HDC source, int source_x, int source_y,
                    int source_width, int source_height, UINT transparent_colour)
{
    DeviceContext* to = Context(dest);
    DeviceContext* from = Context(source);
    if (!to || !from || !to->target || !from->target)
        return 0;
    // The colour is matched in the source's own format: the value it has there, as GDI's colour-to-mask step did.
    const std::uint32_t key = verity::gfx::FromColorRef(transparent_colour, from->target->format());
    if (width == source_width && height == source_height) {
        CopyClipped(*to->target, x, y, width, height, *from->target, source_x, source_y,
                    [key](std::uint32_t raw) { return raw != key; });
    } else {
        // Stretched: sample nearest pixels into a buffer of the source format, then copy it. A source rectangle
        // outside the bitmap fails the call, as it did in msimg32.
        const Rect source_rect{source_x, source_y, source_x + source_width, source_y + source_height};
        if (width <= 0 || height <= 0 || !verity::gfx::Contains(*from->target, source_rect))
            return 0;
        PixelBuffer scaled(width, height, from->target->format());
        verity::gfx::StretchOptions options;
        verity::gfx::Stretch(scaled, verity::gfx::Bounds(scaled), *from->target, source_rect, options,
                             verity::gfx::Bounds(scaled));
        CopyClipped(*to->target, x, y, width, height, scaled, 0, 0, [key](std::uint32_t raw) { return raw != key; });
    }
    verity::legacy::Display::Instance().Invalidate();
    return 1;
}
