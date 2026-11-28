// <Graphics.hpp> of C++Builder 5: TColor, TFont, TBrush, TPen, TCanvas and TBitmap, as far as the 0.0.28 client
// uses them.
//
// A canvas draws on whatever DC its Handle holds at the time of the call (the game binds a surface's DC, draws,
// and sets Handle back to 0). Text is drawn from the glyph bitmaps the asset step took from GDI
// (SEMANTICS.md #18); bitmaps load from the .egf resource libraries the way VCL's ReadDIB did and keep their own
// pixel format until a blit converts them (SEMANTICS.md #17).
#pragma once

#include "sysset.h"
#include "verity_legacy_win32.h"

#include <compat/Classes.h>
#include <compat/Property.h>

#include <memory>

namespace verity::legacy {
struct GdiBitmap;
}

namespace verity::gfx {
class PixelBuffer;
}

namespace Classes {
// Raised by TBitmap::LoadFromResourceID for a resource the library does not have.
class EResNotFound : public Sysutils::Exception {
public:
    using Exception::Exception;
};
} // namespace Classes

namespace Graphics {

// TColor is an int-sized enum. The original assigns plain ints to colour properties (BCB only warned), so the
// properties take both.
enum TColor : int { clMin = -0x7fffffff - 1, clMax = 0x7fffffff };

inline constexpr TColor clBlack = static_cast<TColor>(0x000000);
inline constexpr TColor clMaroon = static_cast<TColor>(0x000080);
inline constexpr TColor clGreen = static_cast<TColor>(0x008000);
inline constexpr TColor clOlive = static_cast<TColor>(0x008080);
inline constexpr TColor clNavy = static_cast<TColor>(0x800000);
inline constexpr TColor clPurple = static_cast<TColor>(0x800080);
inline constexpr TColor clTeal = static_cast<TColor>(0x808000);
inline constexpr TColor clGray = static_cast<TColor>(0x808080);
inline constexpr TColor clSilver = static_cast<TColor>(0xC0C0C0);
inline constexpr TColor clRed = static_cast<TColor>(0x0000FF);
inline constexpr TColor clLime = static_cast<TColor>(0x00FF00);
inline constexpr TColor clYellow = static_cast<TColor>(0x00FFFF);
inline constexpr TColor clBlue = static_cast<TColor>(0xFF0000);
inline constexpr TColor clFuchsia = static_cast<TColor>(0xFF00FF);
inline constexpr TColor clAqua = static_cast<TColor>(0xFFFF00);
inline constexpr TColor clWhite = static_cast<TColor>(0xFFFFFF);
// System colours: COLOR_* | 0x80000000, resolved through GetSysColor (Windows XP classic values).
inline constexpr TColor clBtnFace = static_cast<TColor>(static_cast<int>(0x8000000FU));
inline constexpr TColor clWindowText = static_cast<TColor>(static_cast<int>(0x80000008U));
inline constexpr TColor clWindow = static_cast<TColor>(static_cast<int>(0x80000005U));

// A colour property: reads give a TColor, writes take a TColor or a plain int.
class TColorValue {
public:
    constexpr TColorValue() = default;
    constexpr TColorValue(TColor color) : value_(color) {} // NOLINT(google-explicit-constructor): VCL property
    TColorValue& operator=(TColor color)
    {
        value_ = color;
        return *this;
    }
    TColorValue& operator=(int color)
    {
        value_ = static_cast<TColor>(color);
        return *this;
    }
    TColorValue& operator=(unsigned int color)
    {
        value_ = static_cast<TColor>(static_cast<int>(color));
        return *this;
    }
    TColorValue& operator=(unsigned long color)
    {
        value_ = static_cast<TColor>(static_cast<int>(color));
        return *this;
    }
    constexpr operator TColor() const { return value_; } // NOLINT(google-explicit-constructor)

private:
    TColor value_ = clBlack;
};

enum TFontStyle { fsBold, fsItalic, fsUnderline, fsStrikeOut };
using TFontStyles = Set<TFontStyle, fsBold, fsStrikeOut>;

enum TFontPitch { fpDefault, fpVariable, fpFixed };

enum TBrushStyle { bsSolid, bsClear, bsHorizontal, bsVertical, bsFDiagonal, bsBDiagonal, bsCross, bsDiagCross };

enum TPenStyle { psSolid, psDash, psDot, psDashDot, psDashDotDot, psClear, psInsideFrame };

enum TPenMode { pmBlack, pmWhite, pmNop, pmNot, pmCopy };

enum TTransparentMode { tmAuto, tmFixed };

using TFontCharset = unsigned char;
inline constexpr TFontCharset kDefaultCharset = 1; // DEFAULT_CHARSET

class TFont : public Classes::TPersistent {
public:
    TColorValue Color = clWindowText;
    // Size is in points; GDI asks for -Size * 96 / 72 pixels (the screen's 96 pixels per inch).
    int Size = 8;
    AnsiString Name = "MS Sans Serif";
    TFontStyles Style;
    TFontCharset Charset = kDefaultCharset;
    TFontPitch Pitch = fpDefault;
};

class TBrush : public Classes::TPersistent {
public:
    TColorValue Color = clWhite;
    TBrushStyle Style = bsSolid;
};

class TPen : public Classes::TPersistent {
public:
    TColorValue Color = clBlack;
    TPenStyle Style = psSolid;
    TPenMode Mode = pmCopy;
    int Width = 1;
};

class TCanvas;

class TGraphic : public Classes::TPersistent {
public:
    virtual int GetWidth() const = 0;
    virtual int GetHeight() const = 0;
    // Draws the graphic with its top-left corner at (x, y) of the canvas's DC.
    virtual void DrawOn(TCanvas& canvas, int x, int y) = 0;
};

class TCanvas : public Classes::TPersistent {
public:
    TCanvas();
    ~TCanvas() override;

    HDC Handle = nullptr;
    TFont* Font;
    TBrush* Brush;
    TPen* Pen;
    TPoint PenPos{0, 0};

    // `Canvas->Pixels[x][y]`: the colour of one pixel of the DC, read, or written (the 0.3 clients write it).
    class PixelsProperty {
    public:
        class Pixel {
        public:
            Pixel(TCanvas* canvas, int x, int y) : canvas_(canvas), x_(x), y_(y) {}
            operator TColor() const { return canvas_->GetPixel(x_, y_); } // NOLINT(google-explicit-constructor)
            const Pixel& operator=(TColor color) const
            {
                canvas_->SetPixel(x_, y_, color);
                return *this;
            }

        private:
            TCanvas* canvas_;
            int x_;
            int y_;
        };
        class Column {
        public:
            Column(TCanvas* canvas, int x) : canvas_(canvas), x_(x) {}
            Pixel operator[](int y) const { return Pixel(canvas_, x_, y); }

        private:
            TCanvas* canvas_;
            int x_;
        };
        explicit PixelsProperty(TCanvas* canvas) : canvas_(canvas) {}
        Column operator[](int x) const { return Column(canvas_, x); }

    private:
        TCanvas* canvas_;
    };
    PixelsProperty Pixels{this};

    void __fastcall TextOut(int x, int y, const AnsiString& text);
    int __fastcall TextWidth(const AnsiString& text);
    int __fastcall TextHeight(const AnsiString& text);
    void __fastcall Draw(int x, int y, TGraphic* graphic);
    // Points_Size is the index of the last point, as in the VCL (an open array's high bound).
    void __fastcall Polyline(const TPoint* points, int points_size);
    void __fastcall MoveTo(int x, int y);
    void __fastcall LineTo(int x, int y);
    void __fastcall Rectangle(int x1, int y1, int x2, int y2);
    void __fastcall RoundRect(int x1, int y1, int x2, int y2, int x3, int y3);
    void __fastcall FillRect(const TRect& rect);

    TColor GetPixel(int x, int y);
    void SetPixel(int x, int y, TColor color);

private:
    std::unique_ptr<TFont> font_;
    std::unique_ptr<TBrush> brush_;
    std::unique_ptr<TPen> pen_;
};

class TBitmap : public TGraphic {
public:
    TBitmap();
    ~TBitmap() override;

    int GetWidth() const override;
    int GetHeight() const override;
    void DrawOn(TCanvas& canvas, int x, int y) override;

    // Writing Width or Height resizes the bitmap (Width = 0 and Height = 0 empty it, as the game does before each
    // load).
    void SetWidth(int value);
    void SetHeight(int value);
    compat::Property<TBitmap, int, &TBitmap::GetWidth, &TBitmap::SetWidth> Width{this};
    compat::Property<TBitmap, int, &TBitmap::GetHeight, &TBitmap::SetHeight> Height{this};

    bool Transparent = false;
    TTransparentMode TransparentMode = tmAuto;

    // Setting TransparentColor switches the mode to tmFixed, as the VCL's setter did.
    class TransparentColorProperty {
    public:
        explicit TransparentColorProperty(TBitmap* owner) : owner_(owner) {}
        TransparentColorProperty& operator=(TColor color)
        {
            owner_->SetTransparentColor(color);
            return *this;
        }
        operator TColor() const { return owner_->GetTransparentColor(); } // NOLINT(google-explicit-constructor)

    private:
        TBitmap* owner_;
    };
    TransparentColorProperty TransparentColor{this};

    // The DIB section handle (for SelectObject) and a canvas on it.
    class HandleProperty {
    public:
        explicit HandleProperty(TBitmap* owner) : owner_(owner) {}
        operator HBITMAP() const { return owner_->GetHandle(); } // NOLINT(google-explicit-constructor)

    private:
        TBitmap* owner_;
    };
    HandleProperty Handle{this};

    class CanvasProperty {
    public:
        explicit CanvasProperty(TBitmap* owner) : owner_(owner) {}
        TCanvas* operator->() const { return owner_->GetCanvas(); }
        operator TCanvas*() const { return owner_->GetCanvas(); } // NOLINT(google-explicit-constructor)

    private:
        TBitmap* owner_;
    };
    CanvasProperty Canvas{this};

    // Loads an RT_BITMAP resource from a library opened with LoadLibraryA, whose handle the VCL took as an integer
    // (THandle); throws EResNotFound if it is absent.
    void __fastcall LoadFromResourceID(unsigned instance, int resource_id);

    void SetTransparentColor(TColor color);
    TColor GetTransparentColor() const;
    HBITMAP GetHandle();
    TCanvas* GetCanvas();

private:
    std::shared_ptr<verity::gfx::PixelBuffer> pixels_;
    TColor transparent_color_ = clBlack;
    std::unique_ptr<verity::legacy::GdiBitmap> handle_;
    std::unique_ptr<TCanvas> canvas_;
    HDC canvas_dc_ = nullptr;
};

} // namespace Graphics

using namespace Graphics; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
