// TDx Draw stand-in: DirectDraw surfaces in software (TDx_Draw_Library_Install.H).
#include <TDx_Draw_Library_Install.H>

#include "Runtime.h"

#include <compat/Paths.h>
#include <verity/gfx/Blit.h>
#include <verity/gfx/Convert.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

using verity::gfx::PixelBuffer;
using verity::gfx::PixelFormat;
using verity::gfx::Rect;

constexpr int kFullscreenWidth = 640;
constexpr int kFullscreenHeight = 480;
constexpr int kFullscreenBitsPerPixel = 16;
constexpr int kFullscreenRefreshRate = 60;
// The largest system-memory surface Create makes. XP's DirectDraw kept such a surface in the process's 2 GB address
// space and refused one it could not place with DDERR_OUTOFMEMORY; the program's surfaces are at most a few MB (the
// 640x480 frame, the map's buffers), so these bounds only turn away a garbage size, as XP did.
constexpr dword kMaxSurfaceSide = 16384;
constexpr std::uint64_t kMaxSurfaceBytes = 256ULL * 1024 * 1024;

Rect ToRect(const TRect* rect, const PixelBuffer& whole)
{
    if (!rect)
        return verity::gfx::Bounds(whole);
    return Rect{rect->left, rect->top, rect->right, rect->bottom};
}

void FillPixelFormat(DDPIXELFORMAT& out, const PixelFormat& format)
{
    out.dwSize = sizeof(DDPIXELFORMAT);
    out.dwFlags = DDPF_RGB;
    out.dwFourCC = 0;
    out.dwRGBBitCount = static_cast<DWORD>(format.bits_per_pixel);
    out.dwRBitMask = format.red_mask;
    out.dwGBitMask = format.green_mask;
    out.dwBBitMask = format.blue_mask;
    out.dwRGBAlphaBitMask = 0;
}

} // namespace

// TDDPixelFormat / TDDSurfaceDesc

void __fastcall TDDPixelFormat::Clear()
{
    Flags[0] = 0;
    RGBBitCount[0] = 0;
    RBitMask[0] = 0;
    GBitMask[0] = 0;
    BBitMask[0] = 0;
    AlphaBitDepth[0] = 0;
    BumpBitCount[0] = 0;
    YUVBitCount[0] = 0;
}

void TDDPixelFormat::Assign(const PixelFormat& format)
{
    Clear();
    Flags[0] = DDPF_RGB;
    RGBBitCount[0] = static_cast<DWORD>(format.bits_per_pixel);
    RBitMask[0] = format.red_mask;
    GBitMask[0] = format.green_mask;
    BBitMask[0] = format.blue_mask;
}

TDDSurfaceDesc::TDDSurfaceDesc(Classes::TComponent* owner)
    : TComponent(owner), own_pixel_format_(std::make_unique<TDDPixelFormat>(this))
{
    PixelFormat = own_pixel_format_.get();
    Internal_DDSURFACEDESC2_Ptr = &internal_;
    internal_.dwSize = sizeof(DDSURFACEDESC2);
}

TDDSurfaceDesc::~TDDSurfaceDesc() = default;

void __fastcall TDDSurfaceDesc::Clear()
{
    Flags = 0;
    Width = 0;
    Height = 0;
    Pitch = 0;
    BackBufferCount = 0;
    RefreshRate = 0;
    PixelFormat->Clear();
    internal_ = DDSURFACEDESC2{};
    internal_.dwSize = sizeof(DDSURFACEDESC2);
}

// TDx_Draw

TDx_Draw::~TDx_Draw()
{
    if (Created)
        Destroy();
}

bool __fastcall TDx_Draw::Create(GUID*)
{
    if (Created)
        Destroy();
    Created = true;
    ErrorValue = DD_OK;
    fullscreen_ = false;
    display_format_ = verity::gfx::kFormatXrgb32;
    if (OnCreate)
        OnCreate(this);
    return true;
}

bool __fastcall TDx_Draw::Destroy()
{
    if (!Created)
        return false;
    if (OnDestroy)
        OnDestroy(this);
    Created = false;
    verity::legacy::Display::Instance().ClearPrimary();
    return true;
}

bool __fastcall TDx_Draw::SetCooperativeLevel(HWND, dword flags)
{
    if (!Created) {
        ErrorValue = DDERR_INVALIDOBJECT;
        return false;
    }
    fullscreen_ = (flags & DDSCL_FULLSCREEN) != 0;
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_Draw::SetDisplayMode(dword width, dword height, dword bits_per_pixel, dword, dword)
{
    // The display has one full-screen mode: the 640 x 480 x 16 the client asks for (RGB565, the format of the
    // 16-bit modes of the cards of its time).
    if (!Created || width != kFullscreenWidth || height != kFullscreenHeight ||
        bits_per_pixel != kFullscreenBitsPerPixel) {
        ErrorValue = DDERR_INVALIDPARAMS;
        return false;
    }
    display_format_ = verity::gfx::kFormatRgb565;
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_Draw::EnumDisplayModes(dword, TDDSurfaceDesc*, void* context)
{
    // The display offers one mode, the one the client asks for. The handler receives a description of it (TDx
    // passed its own TDDSurfaceDesc per mode; the filter description is not used by the client, which passes 0).
    if (!Created) {
        ErrorValue = DDERR_INVALIDOBJECT;
        return false;
    }
    if (OnEnumDisplayModes) {
        TDDSurfaceDesc mode(nullptr);
        mode.Flags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        mode.Width = kFullscreenWidth;
        mode.Height = kFullscreenHeight;
        mode.RefreshRate = kFullscreenRefreshRate;
        mode.PixelFormat->Assign(verity::gfx::kFormatRgb565);
        bool finished = false;
        OnEnumDisplayModes(this, &mode, context, finished);
    }
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_Draw::RestoreAllSurfaces()
{
    ErrorValue = DD_OK;
    return Created;
}

bool __fastcall TDx_Draw::FlipToGDISurface()
{
    ErrorValue = DD_OK;
    return Created;
}

bool __fastcall TDx_Draw::WaitForVerticalBlank(dword)
{
    // The software display has no beam to wait for; presentation is paced by the application loop.
    ErrorValue = DD_OK;
    return Created;
}

// TDx_DrawClipper

bool __fastcall TDx_DrawClipper::Create(TDx_Draw* draw)
{
    Created = draw && draw->Created;
    ErrorValue = Created ? DD_OK : DDERR_INVALIDOBJECT;
    return Created;
}

bool __fastcall TDx_DrawClipper::Destroy()
{
    if (!Created)
        return false;
    Created = false;
    window_ = nullptr;
    return true;
}

bool __fastcall TDx_DrawClipper::SetHWnd(HWND window)
{
    window_ = window;
    ErrorValue = DD_OK;
    return Created;
}

// TDx_DrawSurface

TDx_DrawSurface::~TDx_DrawSurface()
{
    if (Created)
        Destroy();
}

bool TDx_DrawSurface::Fail(HRESULT error)
{
    ErrorValue = error;
    return false;
}

bool __fastcall TDx_DrawSurface::Create(TDDSurfaceDesc* surface_desc, TDx_Draw* draw)
{
    if (Created)
        Destroy();
    if (!surface_desc || !draw || !draw->Created)
        return Fail(DDERR_INVALIDPARAMS);
    const dword caps = surface_desc->SCaps ? surface_desc->SCaps->Caps : 0;
    const verity::gfx::PixelFormat format = draw->DisplayFormat();
    draw_ = draw;
    primary_ = (caps & DDSCAPS_PRIMARYSURFACE) != 0;
    if (primary_) {
        const int width = draw->IsFullscreen() ? kFullscreenWidth : verity::legacy::kDesktopWidth;
        const int height = draw->IsFullscreen() ? kFullscreenHeight : verity::legacy::kDesktopHeight;
        buffer_ = std::make_shared<PixelBuffer>(width, height, format);
        verity::legacy::Display::Instance().SetPrimary(buffer_, draw->IsFullscreen());
        // A flipping chain: the back buffer is a second surface of the same size, attached to this one.
        flippable_ = (caps & DDSCAPS_FLIP) != 0 && (surface_desc->Flags & DDSD_BACKBUFFERCOUNT) != 0 &&
                     surface_desc->BackBufferCount > 0;
        if (flippable_)
            back_buffer_ = std::make_shared<PixelBuffer>(width, height, format);
    } else {
        if ((surface_desc->Flags & (DDSD_WIDTH | DDSD_HEIGHT)) != (DDSD_WIDTH | DDSD_HEIGHT) ||
            surface_desc->Width == 0 || surface_desc->Height == 0)
            return Fail(DDERR_INVALIDPARAMS);
        // A size no system-memory surface could have (a width or height read from an uninitialised value): XP's
        // DirectDraw refused it with DDERR_OUTOFMEMORY and the surface stayed uncreated, which the program's later
        // calls on it then ignore. Refused the same way here, before any memory is taken.
        const std::uint64_t bytes = static_cast<std::uint64_t>(surface_desc->Width) * surface_desc->Height *
                                    static_cast<std::uint64_t>(format.BytesPerPixel());
        if (surface_desc->Width > kMaxSurfaceSide || surface_desc->Height > kMaxSurfaceSide || bytes > kMaxSurfaceBytes)
            return Fail(DDERR_OUTOFMEMORY);
        buffer_ = std::make_shared<PixelBuffer>(static_cast<int>(surface_desc->Width),
                                                static_cast<int>(surface_desc->Height), format);
    }
    color_key_set_ = false;
    locked_ = false;
    Created = true;
    ErrorValue = DD_OK;
    if (OnCreate)
        OnCreate(this);
    return true;
}

bool __fastcall TDx_DrawSurface::Destroy()
{
    if (!Created)
        return false;
    if (OnDestroy)
        OnDestroy(this);
    if (primary_)
        verity::legacy::Display::Instance().ClearPrimary();
    if (attached_)
        attached_->DetachFromChain();
    buffer_.reset();
    back_buffer_.reset();
    attached_ = nullptr;
    Created = false;
    return true;
}

void TDx_DrawSurface::DetachFromChain()
{
    chain_owner_ = nullptr;
    buffer_.reset();
    Created = false;
}

bool __fastcall TDx_DrawSurface::Restore()
{
    if (!Created)
        return Fail(DDERR_INVALIDOBJECT);
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::GetSurfaceDesc(TDDSurfaceDesc* surface_desc)
{
    if (!Created || !surface_desc)
        return Fail(DDERR_INVALIDOBJECT);
    surface_desc->Width = static_cast<dword>(buffer_->width());
    surface_desc->Height = static_cast<dword>(buffer_->height());
    surface_desc->Pitch = buffer_->pitch();
    surface_desc->PixelFormat->Assign(buffer_->format());
    DDSURFACEDESC2& raw = *surface_desc->Internal_DDSURFACEDESC2_Ptr;
    raw.dwWidth = surface_desc->Width;
    raw.dwHeight = surface_desc->Height;
    raw.lPitch = buffer_->pitch();
    FillPixelFormat(raw.ddpfPixelFormat, buffer_->format());
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::GetPixelFormat(TDDPixelFormat* pixel_format)
{
    if (!Created || !pixel_format)
        return Fail(DDERR_INVALIDOBJECT);
    pixel_format->Assign(buffer_->format());
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::GetAttachedSurface(TDDSCaps* caps, TDx_DrawSurface* attached)
{
    if (!Created || !attached || !caps || !(caps->Caps & DDSCAPS_BACKBUFFER) || !flippable_)
        return Fail(DDERR_INVALIDPARAMS);
    if (attached->Created)
        attached->Destroy();
    attached->buffer_ = back_buffer_;
    attached->chain_owner_ = this;
    attached->draw_ = draw_;
    attached->Created = true;
    attached->ErrorValue = DD_OK;
    attached_ = attached;
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::SetClipper(TDx_DrawClipper* clipper)
{
    if (!Created)
        return Fail(DDERR_INVALIDOBJECT);
    clipper_ = clipper;
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::SetColorKey(dword flags, TDDColorKey* color_key)
{
    if (!Created || !(flags & DDCKEY_SRCBLT))
        return Fail(DDERR_INVALIDPARAMS);
    color_key_set_ = color_key != nullptr;
    if (color_key) {
        color_key_low_ = color_key->ColorSpaceLowValue;
        color_key_high_ = color_key->ColorSpaceHighValue;
    }
    ErrorValue = DD_OK;
    return true;
}

std::optional<verity::gfx::ColorKey> TDx_DrawSurface::SourceKey() const
{
    if (!color_key_set_)
        return std::nullopt;
    return verity::gfx::ColorKey{color_key_low_, color_key_high_};
}

void TDx_DrawSurface::Touched()
{
    if (primary_)
        verity::legacy::Display::Instance().Invalidate();
}

bool __fastcall TDx_DrawSurface::BltFast(dword x, dword y, TDx_DrawSurface* source, TRect* source_rect, dword flags)
{
    if (!Created || !source || !source->Created)
        return Fail(DDERR_INVALIDOBJECT);
    if (clipper_)
        return Fail(DDERR_BLTFASTCANTCLIP);
    if (locked_ || source->locked_)
        return Fail(DDERR_SURFACEBUSY);
    if (!(source->buffer_->format() == buffer_->format()))
        return Fail(DDERR_INVALIDPIXELFORMAT);
    const Rect from = ToRect(source_rect, *source->buffer_);
    // dword coordinates: a negative int passed by the game arrives as a huge value and fails the test, as it did.
    const long long dx = static_cast<long long>(x);
    const long long dy = static_cast<long long>(y);
    if (!verity::gfx::Contains(*source->buffer_, from) || dx + from.Width() > buffer_->width() ||
        dy + from.Height() > buffer_->height())
        return Fail(DDERR_INVALIDRECT);
    std::optional<verity::gfx::ColorKey> key;
    if (flags & DDBLTFAST_SRCCOLORKEY) {
        key = source->SourceKey();
        if (!key)
            return Fail(DDERR_NOCOLORKEY);
    }
    verity::gfx::Copy(*buffer_, static_cast<int>(dx), static_cast<int>(dy), *source->buffer_, from, key);
    Touched();
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::Blt(TRect* dest_rect, TDx_DrawSurface* source, TRect* source_rect, dword flags,
                                     TDDBltFX* fx)
{
    if (!Created)
        return Fail(DDERR_INVALIDOBJECT);
    if (locked_ || (source && source->locked_))
        return Fail(DDERR_SURFACEBUSY);
    const Rect to = ToRect(dest_rect, *buffer_);
    // With a clipper the destination is clipped to the window's client area; without one it must fit.
    Rect clip = verity::gfx::Bounds(*buffer_);
    if (clipper_)
        clip = verity::gfx::Intersect(clip, Rect{0, verity::legacy::kCaptionHeight, verity::legacy::kDesktopWidth,
                                                 verity::legacy::kDesktopHeight});
    else if (!verity::gfx::Contains(*buffer_, to))
        return Fail(DDERR_INVALIDRECT);
    if (flags & DDBLT_COLORFILL) {
        if (!fx)
            return Fail(DDERR_INVALIDPARAMS);
        const Rect fill = verity::gfx::Intersect(to, clip);
        buffer_->Fill(fill.left, fill.top, fill.right, fill.bottom, fx->FillColor);
        Touched();
        ErrorValue = DD_OK;
        return true;
    }
    if (!source || !source->Created)
        return Fail(DDERR_INVALIDPARAMS);
    if (!(source->buffer_->format() == buffer_->format()))
        return Fail(DDERR_INVALIDPIXELFORMAT);
    const Rect from = ToRect(source_rect, *source->buffer_);
    if (!verity::gfx::Contains(*source->buffer_, from))
        return Fail(DDERR_INVALIDRECT);
    verity::gfx::StretchOptions options;
    if ((flags & DDBLT_DDFX) && fx) {
        options.mirror_left_right = (fx->FX & DDBLTFX_MIRRORLEFTRIGHT) != 0;
        options.mirror_up_down = (fx->FX & DDBLTFX_MIRRORUPDOWN) != 0;
    }
    if (flags & DDBLT_KEYSRC) {
        options.key = source->SourceKey();
        if (!options.key)
            return Fail(DDERR_NOCOLORKEY);
    }
    verity::gfx::Stretch(*buffer_, to, *source->buffer_, from, options, clip);
    Touched();
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::Flip(TDx_DrawSurface*, dword)
{
    if (!Created)
        return Fail(DDERR_INVALIDOBJECT);
    if (!primary_ || !flippable_ || !attached_)
        return Fail(DDERR_NOTFLIPPABLE);
    // The front and back buffers trade memory, as a flip did; the attached surface now names the old front.
    std::swap(buffer_, back_buffer_);
    attached_->buffer_ = back_buffer_;
    verity::legacy::Display::Instance().SetPrimary(buffer_, true);
    Touched();
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::Lock(TRect* rect, TDDSurfaceDesc* surface_desc, dword, HANDLE)
{
    if (!Created || !surface_desc)
        return Fail(DDERR_INVALIDPARAMS);
    if (locked_)
        return Fail(DDERR_SURFACEBUSY);
    const Rect area = ToRect(rect, *buffer_);
    if (!verity::gfx::Contains(*buffer_, area))
        return Fail(DDERR_INVALIDRECT);
    GetSurfaceDesc(surface_desc);
    DDSURFACEDESC2& raw = *surface_desc->Internal_DDSURFACEDESC2_Ptr;
    raw.lpSurface = buffer_->Row(area.top) + static_cast<std::ptrdiff_t>(area.left) * buffer_->format().BytesPerPixel();
    locked_ = true;
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::Unlock(TRect*)
{
    if (!Created || !locked_)
        return Fail(DDERR_NOTLOCKED);
    locked_ = false;
    Touched();
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::GetDC(HDC* dc)
{
    if (!Created || !dc)
        return Fail(DDERR_INVALIDPARAMS);
    if (locked_ || dc_)
        return Fail(DDERR_SURFACEBUSY);
    dc_ = verity::legacy::AddDeviceContext(
        std::make_unique<verity::legacy::DeviceContext>(verity::legacy::DeviceContext{buffer_, nullptr}));
    *dc = dc_;
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::ReleaseDC(HDC dc)
{
    if (!Created || !dc_ || dc != dc_)
        return Fail(DDERR_INVALIDPARAMS);
    verity::legacy::RemoveDeviceContext(dc_);
    dc_ = nullptr;
    Touched();
    ErrorValue = DD_OK;
    return true;
}

bool __fastcall TDx_DrawSurface::SaveToFile(TDx_Draw* draw, AnsiString file_name)
{
    // TDx's SaveToFile: no TDx_Draw or no name is a bad call, and a file that already exists is left alone. Otherwise
    // the surface is copied through its DC into a TBitmap of the screen's depth and saved as a standard BMP; on the
    // 32-bit desktops the game ran on that is a 54-byte header and every pixel as blue, green, red and a zero byte,
    // the bottom row first (the screen folder's shipped ENDL001.BMP is one).
    if (!draw || file_name.Length() == 0 || !Created)
        return Fail(DDERR_INVALIDPARAMS);
    const std::string path = compat::ResolvePath(file_name.c_str());
    if (std::FILE* existing = std::fopen(path.c_str(), "rb")) {
        std::fclose(existing);
        return Fail(DDERR_GENERIC);
    }
    const PixelBuffer& pixels = *buffer_;
    const auto width = static_cast<std::uint32_t>(pixels.width());
    const auto height = static_cast<std::uint32_t>(pixels.height());
    const std::uint32_t image_bytes = width * height * 4;
    std::vector<std::uint8_t> file;
    file.reserve(54 + image_bytes);
    const auto put = [&file](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            file.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    put(0x4D42, 2);           // "BM"
    put(54 + image_bytes, 4); // file size
    put(0, 4);                // reserved
    put(54, 4);               // offset of the pixels
    put(40, 4);               // BITMAPINFOHEADER
    put(width, 4);            // width
    put(height, 4);           // height, positive: the bottom row first
    put(1, 2);                // planes
    put(32, 2);               // bits a pixel
    put(0, 4);                // BI_RGB
    put(image_bytes, 4);      // image size
    for (int field = 0; field < 4; ++field)
        put(0, 4); // resolution and palette counts, zero
    for (int y = pixels.height() - 1; y >= 0; --y) {
        for (int x = 0; x < pixels.width(); ++x) {
            const verity::gfx::ColorRef color = verity::gfx::ToColorRef(pixels.Get(x, y), pixels.format());
            put(((color & 0xFF) << 16) | (color & 0xFF00) | ((color >> 16) & 0xFF), 4);
        }
    }
    std::FILE* out = std::fopen(path.c_str(), "wb");
    if (!out)
        return Fail(DDERR_GENERIC);
    const bool written = std::fwrite(file.data(), 1, file.size(), out) == file.size();
    const bool closed = std::fclose(out) == 0;
    if (!written || !closed) {
        std::remove(path.c_str());
        return Fail(DDERR_GENERIC);
    }
    ErrorValue = DD_OK;
    return true;
}
