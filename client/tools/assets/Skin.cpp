#include "Skin.h"

#include "Egf.h"
#include "Files.h"
#include "SkinArt.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace fs = std::filesystem;

namespace verity::tools::assets {

namespace {

// A colour channel inside a pixel value: its mask, read and written as 0 to 255.
struct Channel {
    std::uint32_t mask;
    int shift = mask == 0 ? 0 : std::countr_zero(mask);
    std::uint32_t max = mask == 0 ? 0 : mask >> shift;

    std::uint8_t Read(std::uint32_t value) const
    {
        return max == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(((value & mask) >> shift) * 255U / max);
    }
    std::uint32_t Quantize(std::uint8_t colour) const
    {
        return max == 0 ? 0U : static_cast<std::uint32_t>(std::lround(colour * static_cast<double>(max) / 255.0));
    }
};

constexpr std::uint32_t kBiRgb = 0;
constexpr std::uint32_t kBiBitfields = 3;

// Where a DIB's pixels lie and how they are packed.
struct Layout {
    int width = 0;
    int height = 0; // negative: rows from the top
    std::size_t rows = 0;
    std::size_t pixels = 0; // the offset of the first stored row
    std::size_t stride = 0;
    std::size_t bytes = 0; // a pixel's
    std::array<Channel, 3> rgb{Channel{0}, Channel{0}, Channel{0}};

    std::size_t RowAt(int top) const // the stored row of the picture's row `top`
    {
        const auto t = static_cast<std::size_t>(top);
        return pixels + (height > 0 ? rows - 1 - t : t) * stride;
    }
};

Layout ReadLayout(const std::string& dib)
{
    Layout l;
    const std::uint32_t headerSize = U32(dib, 0, "the bitmap header");
    if (headerSize < 40) {
        throw AssetError("a bitmap with a " + std::to_string(headerSize) + "-byte header");
    }
    l.width = static_cast<std::int32_t>(U32(dib, 4, "the bitmap header"));
    l.height = static_cast<std::int32_t>(U32(dib, 8, "the bitmap header"));
    const std::uint16_t bits = U16(dib, 14, "the bitmap header");
    const std::uint32_t compression = U32(dib, 16, "the bitmap header");
    const std::uint32_t coloursUsed = U32(dib, 32, "the bitmap header");
    if (l.width <= 0 || l.height == 0) {
        throw AssetError("a bitmap of " + std::to_string(l.width) + " x " + std::to_string(l.height));
    }
    std::array<std::uint32_t, 3> masks{};
    if (bits == 16) {
        masks = {0x7C00U, 0x03E0U, 0x001FU};
    } else if (bits == 24 || bits == 32) {
        masks = {0xFF0000U, 0xFF00U, 0xFFU};
    } else {
        throw AssetError("a bitmap of " + std::to_string(bits) + " bits a pixel");
    }
    std::size_t at = headerSize;
    if (compression == kBiBitfields && bits != 24) {
        // BITMAPINFOHEADER: the three masks follow it; a V4 or V5 header holds them itself.
        const std::size_t maskAt = headerSize >= 52 ? 40 : headerSize;
        for (std::size_t i = 0; i < 3; ++i) {
            masks[i] = U32(dib, maskAt + 4 * i, "the bitmap's masks");
        }
        if (headerSize < 52) {
            at += 12;
        }
    } else if (compression != kBiRgb) {
        throw AssetError("a " + std::to_string(bits) + "-bit bitmap compressed as " + std::to_string(compression));
    }
    at += std::size_t{coloursUsed} * 4; // a true-colour bitmap's optional palette: unused for its pixels
    l.rgb = {Channel{masks[0]}, Channel{masks[1]}, Channel{masks[2]}};
    l.rows = static_cast<std::size_t>(l.height < 0 ? -static_cast<std::int64_t>(l.height) : l.height);
    l.pixels = at;
    l.stride = (static_cast<std::size_t>(l.width) * bits + 31) / 32 * 4;
    l.bytes = bits / 8U;
    if (l.pixels + l.stride * l.rows > dib.size()) {
        throw AssetError("a bitmap shorter than its " + std::to_string(l.width) + " x " + std::to_string(l.rows) +
                         " pixels");
    }
    return l;
}

std::uint32_t ValueAt(const std::string& dib, std::size_t at, std::size_t bytes)
{
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < bytes; ++i) {
        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(dib[at + i])) << (8 * i);
    }
    return value;
}

synchro::Picture ReadPicture(const std::string& dib, const Layout& l)
{
    synchro::Picture p;
    p.width = l.width;
    p.height = static_cast<int>(l.rows);
    p.pixels.resize(static_cast<std::size_t>(p.width) * l.rows);
    p.opaque.resize(p.pixels.size());
    const std::uint32_t colourBits = l.rgb[0].mask | l.rgb[1].mask | l.rgb[2].mask;
    for (int y = 0; y < p.height; ++y) {
        const std::size_t row = l.RowAt(y);
        for (int x = 0; x < p.width; ++x) {
            const std::uint32_t v = ValueAt(dib, row + static_cast<std::size_t>(x) * l.bytes, l.bytes);
            p.pixels[p.At(x, y)] = {l.rgb[0].Read(v), l.rgb[1].Read(v), l.rgb[2].Read(v)};
            p.opaque[p.At(x, y)] = (v & colourBits) != 0 ? 1 : 0;
        }
    }
    return p;
}

// The picture into the DIB's own pixel format: a transparent pixel all black, a drawn one never.
void WritePicture(std::string& dib, const Layout& l, const synchro::Picture& p)
{
    const std::uint32_t colourBits = l.rgb[0].mask | l.rgb[1].mask | l.rgb[2].mask;
    for (int y = 0; y < p.height; ++y) {
        const std::size_t row = l.RowAt(y);
        for (int x = 0; x < p.width; ++x) {
            const std::size_t at = row + static_cast<std::size_t>(x) * l.bytes;
            std::uint32_t value = ValueAt(dib, at, l.bytes) & ~colourBits;
            if (p.opaque[p.At(x, y)] != 0) {
                const synchro::Colour c = p.pixels[p.At(x, y)];
                std::array<std::uint32_t, 3> parts{l.rgb[0].Quantize(c.r), l.rgb[1].Quantize(c.g),
                                                   l.rgb[2].Quantize(c.b)};
                if (parts[0] == 0 && parts[1] == 0 && parts[2] == 0) {
                    parts[0] = 1; // the least red there is, not the transparent black
                }
                for (std::size_t i = 0; i < 3; ++i) {
                    if (l.rgb[i].mask != 0) {
                        value |= parts[i] << l.rgb[i].shift;
                    }
                }
            }
            for (std::size_t i = 0; i < l.bytes; ++i) {
                dib[at + i] = static_cast<char>((value >> (8 * i)) & 0xFFU);
            }
        }
    }
}

} // namespace

void SynchroDib(std::string& dib, int library, std::uint32_t id, synchro::Variant variant)
{
    const Layout layout = ReadLayout(dib);
    WritePicture(dib, layout, synchro::Draw(library, id, ReadPicture(dib, layout), variant));
}

std::string SynchroLibrary(std::string_view egf, int library, synchro::Variant variant)
{
    std::string out(egf);
    for (const BitmapResource& resource : BitmapResources(egf)) {
        std::string dib = out.substr(resource.offset, resource.size);
        try {
            SynchroDib(dib, library, resource.id, variant);
        } catch (const AssetError& e) {
            throw AssetError("bitmap " + std::to_string(resource.id) + ": " + e.what());
        }
        out.replace(resource.offset, resource.size, dib);
    }
    return out;
}

namespace {

// The game's text colours on a variant's panels (light on dark: the default theme's black text would vanish on
// them), by the ini's keys in its order.
struct IniColour {
    const char* key;
    const char* original;
    const char* modern;
    const char* mono;
};

// clang-format off
constexpr std::array<IniColour, 26> kIniColours{{
    {"FontColorEdits",                "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorPopupEdits",           "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorChatEdit",             "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorMenu",                 "239,132,33",   "247,247,247",  "231,231,231"},
    {"FontColorMenuVersion",          "156,148,140",  "115,115,123",  "99,99,99"},
    {"FontColorTopBar",               "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorBottomBar",            "239,132,33",   "247,247,247",  "231,231,231"},
    {"FontColorPanel",                "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorPanelList",            "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorDialogCaption",        "239,132,33",   "247,247,247",  "231,231,231"},
    {"FontColorDialog",               "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorDialogSoft",           "156,148,140",  "156,156,173",  "165,165,165"},
    {"FontColorDialogLink",           "239,132,33",   "214,181,99",   "231,231,231"},
    {"FontColorDialogLinkOver",       "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorPopupCaption",         "239,132,33",   "247,247,247",  "231,231,231"},
    {"FontColorPopup",                "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorLockerItem",           "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorLockerItemHighlight",  "255,148,41",   "214,181,99",   "255,255,255"},
    {"FontColorChatDefault",          "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorChatPrivate",          "239,132,33",   "214,181,99",   "231,231,231"},
    {"FontColorChatSystem",           "90,231,156",   "107,206,148",  "255,255,255"},
    {"FontColorChatWarning",          "231,24,24",    "222,57,24",    "255,255,255"},
    {"FontColorChatGlobal",           "74,148,255",   "140,156,222",  "181,181,181"},
    {"FontColorChatAdmin",            "247,231,222",  "247,247,247",  "255,255,255"},
    {"FontColorChatTab",              "156,148,140",  "156,156,173",  "165,165,165"},
    {"FontColorChatTabActive",        "239,132,33",   "247,247,247",  "231,231,231"},
}};
// clang-format on

// The ini's sections: each begins before the key named.
struct IniSection {
    const char* firstKey;
    const char* title;
};
constexpr std::array<IniSection, 8> kIniSections{{
    {"FontColorEdits", "FONT COLORS :: EDIT FIELDS"},
    {"FontColorMenu", "FONT COLORS :: MENU"},
    {"FontColorTopBar", "FONT COLORS :: DROPDOWN/TOPBARS"},
    {"FontColorPanel", "FONT COLORS ::  PANELS"},
    {"FontColorDialogCaption", "FONT COLORS :: DIALOGS"},
    {"FontColorPopupCaption", "FONT COLORS :: POPUPS"},
    {"FontColorLockerItem", "FONT COLORS :: LOCKER LIST"},
    {"FontColorChatDefault", "FONT COLORS :: CHAT LINES"},
}};

const char* Describe(synchro::Variant variant)
{
    switch (variant) {
    case synchro::Variant::kModern:
        return "a console in charcoal and gold, muted hairline frames, sentence-case lettering";
    case synchro::Variant::kMono:
        return "a console in greys, lit in white";
    case synchro::Variant::kOriginal:
        break;
    }
    return "a console in black and amber, 1 px frames, condensed capitals";
}

} // namespace

std::string SynchroIni(const SynchroTheme& theme)
{
    std::string ini = "# Endless Online [ theme init file ]\n\n";
    ini += "# " + std::string(theme.name) + ": " + Describe(theme.variant) + ". Drawn by EO Verity's asset step\n";
    ini += "# (verity-assets): every interface bitmap new, laid out where this client's own are. Pick it in the web\n";
    ini += "# client's gear (Theme), or put ThemeFile=" + std::string(theme.stem) + "000.ini in config/setup.ini.\n\n";
    ini += "[ GENERAL ]\n\n";
    ini += "ThemeName = " + std::string(theme.name) + "\n";
    ini += "ThemeAuthor = EO Verity\n";
    ini += "ThemeDesc = " + std::string(Describe(theme.variant)) + "\n";
    ini += "ThemeVersion = 2.00\n\n";
    ini += "[ TARGET ]\n\nTargetMajorVersion = 0\nTargetMinorVersion = 3\n";
    for (const IniColour& colour : kIniColours) {
        for (const IniSection& section : kIniSections) {
            if (std::string_view(section.firstKey) == colour.key) {
                ini += "\n[ " + std::string(section.title) + " ]\n\n";
            }
        }
        const char* value = theme.variant == synchro::Variant::kModern ? colour.modern
                            : theme.variant == synchro::Variant::kMono ? colour.mono
                                                                       : colour.original;
        ini += std::string(colour.key) + " = " + value + "\n";
    }
    return ini;
}

std::size_t WriteSynchro(const fs::path& gfx)
{
    const fs::path themes = gfx / "themes";
    fs::create_directories(themes);
    std::array<std::string, 2> libraries;
    for (const int number : {1, 2}) {
        const fs::path library = gfx / (number == 1 ? "gfx001.egf" : "gfx002.egf");
        if (!IsFile(library)) {
            throw AssetError(Shown(library) + " is missing: Synchro is laid out on it");
        }
        libraries[static_cast<std::size_t>(number - 1)] = ReadBytes(library);
    }
    std::size_t drawn = 0;
    for (const SynchroTheme& theme : kSynchroThemes) {
        for (const int number : {1, 2}) {
            const std::string out =
                SynchroLibrary(libraries[static_cast<std::size_t>(number - 1)], number, theme.variant);
            drawn += BitmapResources(out).size();
            const fs::path target = themes / (std::string(theme.stem) + (number == 1 ? "001.egf" : "002.egf"));
            if (!(IsFile(target) && ReadBytes(target) == out)) {
                WriteBytes(target, out);
            }
        }
        const fs::path ini = themes / (std::string(theme.stem) + "000.ini");
        const std::string text = SynchroIni(theme);
        if (!(IsFile(ini) && ReadBytes(ini) == text)) {
            WriteBytes(ini, text);
        }
    }
    return drawn;
}

} // namespace verity::tools::assets
