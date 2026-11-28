// TDx Draw stand-in: the DirectDraw 7 component wrappers of the TDx library v1.70 that the 0.0.28 client uses,
// with their original names, members and meanings, drawn in software on verity::gfx::PixelBuffer.
//
// Semantics kept from DirectDraw (docs/client/SEMANTICS.md): BltFast and Blt do not clip on a surface without a
// clipper; a rectangle that leaves either surface fails with DDERR_INVALIDRECT and draws nothing. A source colour
// key is a range [low, high] of raw pixel values. Lock exposes the real pixel memory (lpSurface, lPitch) in the
// surface's own format. Every member returns false and sets ErrorValue on failure, as TDx did.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"
#include <compat/Classes.h>

#include <verity/gfx/Blit.h>
#include <verity/gfx/PixelBuffer.h>

#include <functional>
#include <memory>
#include <optional>

typedef DWORD dword; // NOLINT(modernize-use-using): TDx's spelling

// DirectDraw constants with their ddraw.h values.
#define DD_OK ((HRESULT)0)
#define DDERR_GENERIC ((HRESULT)0x80004005L)
#define DDERR_INVALIDRECT ((HRESULT)0x88760096L)
#define DDERR_INVALIDPARAMS ((HRESULT)0x80070057L)
#define DDERR_SURFACELOST ((HRESULT)0x887601C2L)
#define DDERR_NOTLOCKED ((HRESULT)0x88760248L)
#define DDERR_INVALIDPIXELFORMAT ((HRESULT)0x88760091L)
#define DDERR_INVALIDOBJECT ((HRESULT)0x88760082L)
#define DDERR_BLTFASTCANTCLIP ((HRESULT)0x8876023EL)
#define DDERR_NOTFLIPPABLE ((HRESULT)0x88760246L)
#define DDERR_LOCKEDSURFACES ((HRESULT)0x887600E0L)
#define DDERR_SURFACEBUSY ((HRESULT)0x887601AEL)
#define DDERR_NOCOLORKEY ((HRESULT)0x887600D7L)
#define DDERR_OUTOFMEMORY ((HRESULT)0x8007000EL)

#define DDSD_CAPS 0x00000001L
#define DDSD_HEIGHT 0x00000002L
#define DDSD_WIDTH 0x00000004L
#define DDSD_PITCH 0x00000008L
#define DDSD_BACKBUFFERCOUNT 0x00000020L
#define DDSD_PIXELFORMAT 0x00001000L

#define DDSCAPS_BACKBUFFER 0x00000004L
#define DDSCAPS_COMPLEX 0x00000008L
#define DDSCAPS_FLIP 0x00000010L
#define DDSCAPS_OFFSCREENPLAIN 0x00000040L
#define DDSCAPS_PRIMARYSURFACE 0x00000200L
#define DDSCAPS_SYSTEMMEMORY 0x00000800L
#define DDSCAPS_VIDEOMEMORY 0x00004000L

#define DDBLTFAST_NOCOLORKEY 0x00000000
#define DDBLTFAST_SRCCOLORKEY 0x00000001
#define DDBLTFAST_DESTCOLORKEY 0x00000002
#define DDBLTFAST_WAIT 0x00000010

#define DDBLT_COLORFILL 0x00000400L
#define DDBLT_DDFX 0x00000800L
#define DDBLT_KEYSRC 0x00008000L
#define DDBLT_WAIT 0x01000000L

#define DDBLTFX_MIRRORLEFTRIGHT 0x00000002L
#define DDBLTFX_MIRRORUPDOWN 0x00000004L

#define DDCKEY_SRCBLT 0x00000008L

#define DDLOCK_WAIT 0x00000001L

#define DDFLIP_WAIT 0x00000001L

#define DDSCL_FULLSCREEN 0x00000001L
#define DDSCL_NORMAL 0x00000008L
#define DDSCL_EXCLUSIVE 0x00000010L

#define DDWAITVB_BLOCKBEGIN 0x00000001L

#define DDPF_RGB 0x00000040L

class TDx_Draw;
class TDx_DrawSurface;
class TDx_DrawClipper;
class TDDPixelFormat;
class TDDSCaps;

// The DirectDraw structures the game reads through TDDSurfaceDesc::Internal_DDSURFACEDESC2_Ptr.
struct DDPIXELFORMAT {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwFourCC;
    DWORD dwRGBBitCount;
    DWORD dwRBitMask;
    DWORD dwGBitMask;
    DWORD dwBBitMask;
    DWORD dwRGBAlphaBitMask;
};

struct DDSURFACEDESC2 {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwHeight;
    DWORD dwWidth;
    LONG lPitch;
    DWORD dwBackBufferCount;
    DWORD dwRefreshRate;
    void* lpSurface;
    DDPIXELFORMAT ddpfPixelFormat;
    DWORD dwCaps;
};

// TDx exposes several DirectDraw fields as indexed properties (an array of structures); the client only ever
// reads index 0. IndexedDword gives `Property[0]` reads and writes of one stored value.
class IndexedDword {
public:
    DWORD& operator[](DWORD) { return value_; }
    DWORD operator[](DWORD) const { return value_; }

private:
    DWORD value_ = 0;
};

class TDDSCaps : public Classes::TComponent {
public:
    explicit TDDSCaps(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    dword Caps = 0;
    void __fastcall Clear() { Caps = 0; }
};

class TDDPixelFormat : public Classes::TComponent {
public:
    explicit TDDPixelFormat(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    IndexedDword Flags;
    IndexedDword RGBBitCount;
    IndexedDword RBitMask;
    IndexedDword GBitMask;
    IndexedDword BBitMask;
    IndexedDword AlphaBitDepth;
    IndexedDword BumpBitCount;
    IndexedDword YUVBitCount;
    void __fastcall Clear();
    void Assign(const verity::gfx::PixelFormat& format);
};

class TDDColorKey : public Classes::TComponent {
public:
    explicit TDDColorKey(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    dword ColorSpaceLowValue = 0;
    dword ColorSpaceHighValue = 0;
    void __fastcall Clear()
    {
        ColorSpaceLowValue = 0;
        ColorSpaceHighValue = 0;
    }
};

class TDDBltFX : public Classes::TComponent {
public:
    explicit TDDBltFX(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    dword FillColor = 0;
    dword FX = 0;
    void __fastcall Clear()
    {
        FillColor = 0;
        FX = 0;
    }
};

class TDDSurfaceDesc : public Classes::TComponent {
public:
    explicit TDDSurfaceDesc(Classes::TComponent* owner = nullptr);
    ~TDDSurfaceDesc() override;
    dword Flags = 0;
    dword Width = 0;
    dword Height = 0;
    long Pitch = 0;
    dword BackBufferCount = 0;
    dword RefreshRate = 0;
    TDDSCaps* SCaps = nullptr;
    TDDPixelFormat* PixelFormat = nullptr;
    DDSURFACEDESC2* Internal_DDSURFACEDESC2_Ptr = nullptr;
    void __fastcall Clear();

private:
    DDSURFACEDESC2 internal_{};
    std::unique_ptr<TDDPixelFormat> own_pixel_format_;
};

using TDx_Event = Classes::TNotifyEvent;
using TDx_EnumDisplayModesEvent =
    std::function<void(System::TObject* sender, TDDSurfaceDesc* surface_desc, void* context, bool& finished)>;

class TDx_Draw : public Classes::TComponent {
public:
    explicit TDx_Draw(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    ~TDx_Draw() override;

    TDx_Event OnCreate;
    TDx_Event OnDestroy;
    TDx_EnumDisplayModesEvent OnEnumDisplayModes;

    bool Created = false;
    HRESULT ErrorValue = DD_OK;

    bool __fastcall Create(GUID* driver);
    bool __fastcall Destroy();
    bool __fastcall SetCooperativeLevel(HWND window, dword flags);
    bool __fastcall SetDisplayMode(dword width, dword height, dword bits_per_pixel, dword refresh_rate, dword flags);
    bool __fastcall EnumDisplayModes(dword flags, TDDSurfaceDesc* surface_desc, void* context);
    bool __fastcall RestoreAllSurfaces();
    bool __fastcall FlipToGDISurface();
    bool __fastcall WaitForVerticalBlank(dword flags);

    // The pixel format every surface this object creates gets: the display mode's (16 bpp RGB565 after
    // SetDisplayMode(..., 16, ...)), otherwise the desktop's (32 bpp X8R8G8B8).
    const verity::gfx::PixelFormat& DisplayFormat() const { return display_format_; }
    bool IsFullscreen() const { return fullscreen_; }

private:
    verity::gfx::PixelFormat display_format_ = verity::gfx::kFormatXrgb32;
    bool fullscreen_ = false;
};

class TDx_DrawClipper : public Classes::TComponent {
public:
    explicit TDx_DrawClipper(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    bool Created = false;
    HRESULT ErrorValue = DD_OK;
    bool __fastcall Create(TDx_Draw* draw);
    bool __fastcall Destroy();
    bool __fastcall SetHWnd(HWND window);
    HWND window() const { return window_; }

private:
    HWND window_ = nullptr;
};

class TDx_DrawSurface : public Classes::TComponent {
public:
    explicit TDx_DrawSurface(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    ~TDx_DrawSurface() override;

    TDx_Event OnCreate;
    TDx_Event OnDestroy;
    TDx_Event OnSurfaceLost;

    bool Created = false;
    HRESULT ErrorValue = DD_OK;

    bool __fastcall Create(TDDSurfaceDesc* surface_desc, TDx_Draw* draw);
    bool __fastcall Destroy();
    bool __fastcall Restore();
    bool __fastcall GetSurfaceDesc(TDDSurfaceDesc* surface_desc);
    bool __fastcall GetPixelFormat(TDDPixelFormat* pixel_format);
    bool __fastcall GetAttachedSurface(TDDSCaps* caps, TDx_DrawSurface* attached);
    bool __fastcall SetClipper(TDx_DrawClipper* clipper);
    bool __fastcall SetColorKey(dword flags, TDDColorKey* color_key);
    bool __fastcall BltFast(dword x, dword y, TDx_DrawSurface* source, TRect* source_rect, dword flags);
    bool __fastcall Blt(TRect* dest_rect, TDx_DrawSurface* source, TRect* source_rect, dword flags, TDDBltFX* fx);
    bool __fastcall Flip(TDx_DrawSurface* target_override, dword flags);
    bool __fastcall Lock(TRect* rect, TDDSurfaceDesc* surface_desc, dword flags, HANDLE event = nullptr);
    bool __fastcall Unlock(TRect* rect);
    bool __fastcall GetDC(HDC* dc);
    bool __fastcall ReleaseDC(HDC dc);
    bool __fastcall SaveToFile(TDx_Draw* draw, AnsiString file_name);

    // Platform access: the pixels, and whether this is the primary surface (what the player sees).
    verity::gfx::PixelBuffer& pixels() { return *buffer_; }
    bool IsPrimary() const { return primary_; }

private:
    bool Fail(HRESULT error);
    std::optional<verity::gfx::ColorKey> SourceKey() const;
    void Touched();
    void DetachFromChain();

    std::shared_ptr<verity::gfx::PixelBuffer> buffer_;
    std::shared_ptr<verity::gfx::PixelBuffer> back_buffer_; // a flipping primary's back buffer
    bool primary_ = false;
    bool flippable_ = false;
    bool color_key_set_ = false;
    dword color_key_low_ = 0;
    dword color_key_high_ = 0;
    bool locked_ = false;
    HDC dc_ = nullptr;
    TDx_Draw* draw_ = nullptr;
    TDx_DrawClipper* clipper_ = nullptr;
    TDx_DrawSurface* attached_ = nullptr;    // the back-buffer surface of this flipping primary
    TDx_DrawSurface* chain_owner_ = nullptr; // the primary this back buffer belongs to
};
