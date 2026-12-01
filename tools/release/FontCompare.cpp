#include "FontCompare.h"

#include "Archive.h"

#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace verity::release::fontcompare {

namespace {

// The sample line, in Windows-1252: "Endless Online: Wanderer 0123456789 (hp 40/40) Ägir's café, ok!"
constexpr std::string_view kSample = "Endless Online: Wanderer 0123456789 (hp 40/40) \xC4gir's caf\xE9, ok!";
constexpr int kScale = 2;
constexpr int kGap = 4;

constexpr Rgb kPaper = {255, 255, 255};
constexpr Rgb kInk = {0, 0, 0};
constexpr Rgb kRed = {220, 40, 40};
constexpr Rgb kBlue = {40, 80, 230};
constexpr Rgb kRule = {200, 200, 200};

bool Printable(int c)
{
    return c >= 32 && c != 127 && !(c >= 128 && c < 160);
}

std::string PathText(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::int32_t I32At(const std::string& bytes, std::size_t at, const fs::path& path)
{
    if (at + 4 > bytes.size()) {
        throw std::runtime_error(PathText(path) + ": the .eofont is cut short");
    }
    std::uint32_t value = 0;
    for (std::size_t i = 4; i-- > 0;) {
        value = value << 8U | static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + i]));
    }
    return static_cast<std::int32_t>(value);
}

using Ink = std::vector<std::vector<bool>>;

// The sample line as GDI drew it: true where there is ink.
Ink Draw(const Face& face, int width)
{
    Ink rows(static_cast<std::size_t>(std::max(face.height, 0)), std::vector<bool>(static_cast<std::size_t>(width)));
    int pen = 0;
    for (const char byte : kSample) {
        const Glyph& glyph = face.glyphs[static_cast<unsigned char>(byte)];
        for (int y = 0; y < glyph.rows; ++y) {
            for (int x = 0; x < glyph.width; ++x) {
                const int column = pen + glyph.left + x;
                const std::size_t pixel =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(glyph.width)) + static_cast<std::size_t>(x);
                if (glyph.pixels[pixel] != 0 && column >= 0 && column < width &&
                    static_cast<std::size_t>(y) < rows.size()) {
                    rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(column)] = true;
                }
            }
        }
        pen += glyph.advance;
    }
    return rows;
}

void Chunk(std::string& out, std::string_view kind, std::string_view body)
{
    auto big = [&](std::uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            out += static_cast<char>((value >> static_cast<unsigned>(shift)) & 0xFFU);
        }
    };
    big(static_cast<std::uint32_t>(body.size()));
    const std::string typed = std::string(kind) + std::string(body);
    out += typed;
    big(Crc32(typed));
}

} // namespace

const std::vector<std::pair<std::string, std::string>>& UsedFaces()
{
    static const std::vector<std::pair<std::string, std::string>> used = {
        {"MS_Sans_Serif-7", "MS Sans Serif 7 pt"},
        {"MS_Sans_Serif-8", "MS Sans Serif 8 pt"},
        {"MS_Sans_Serif-8-bold", "MS Sans Serif 8 pt bold"},
        {"MS_Sans_Serif-10", "MS Sans Serif 10 pt"},
        {"Arial-7", "Arial 7 pt"},
        {"Arial-9", "Arial 9 pt"},
        {"Arial-16", "Arial 16 pt"},
        {"Arial-20", "Arial 20 pt"},
    };
    return used;
}

Face ReadFace(const fs::path& path)
{
    const std::string data = tools::ReadFile(path);
    if (data.size() < 9 || data.compare(0, 4, "EOFN") != 0) {
        throw std::runtime_error(PathText(path) + ": not an .eofont");
    }
    std::size_t at = 9 + static_cast<unsigned char>(data[8]) + 5; // the name, then the point size and bold
    Face face;
    face.height = I32At(data, at, path);
    face.ascent = I32At(data, at + 4, path);
    face.overhang = I32At(data, at + 16, path);
    at += 20;
    for (int i = 0; i < 256; ++i) {
        Glyph glyph;
        glyph.advance = I32At(data, at, path);
        glyph.left = I32At(data, at + 4, path);
        glyph.width = I32At(data, at + 8, path);
        glyph.rows = I32At(data, at + 12, path);
        at += 16;
        if (glyph.width < 0 || glyph.rows < 0) {
            throw std::runtime_error(PathText(path) + ": a glyph of negative size");
        }
        const auto size = static_cast<std::size_t>(glyph.width) * static_cast<std::size_t>(glyph.rows);
        if (at + size > data.size()) {
            throw std::runtime_error(PathText(path) + ": the .eofont is cut short");
        }
        glyph.pixels = data.substr(at, size);
        at += size;
        face.glyphs.push_back(std::move(glyph));
    }
    return face;
}

int LineWidth(const Face& face)
{
    int width = face.overhang;
    for (const char byte : kSample) {
        width += face.glyphs[static_cast<unsigned char>(byte)].advance;
    }
    return width;
}

Comparison Compare(const Face& original, const Face& other)
{
    Comparison result;
    for (int c = 0; c < 256; ++c) {
        if (!Printable(c)) {
            continue;
        }
        ++result.glyphs;
        const Glyph& a = original.glyphs[static_cast<std::size_t>(c)];
        const Glyph& b = other.glyphs[static_cast<std::size_t>(c)];
        if (a == b) {
            ++result.identical;
        } else if (a.advance != b.advance) {
            ++result.otherAdvance;
        } else {
            ++result.pixelsOnly;
        }
    }
    result.height = {original.height, other.height};
    result.ascent = {original.ascent, other.ascent};
    result.sampleWidth = {LineWidth(original), LineWidth(other)};
    return result;
}

std::vector<std::vector<Rgb>> Sheet(const std::vector<std::pair<Face, Face>>& pairs)
{
    int widest = 0;
    for (const auto& [original, other] : pairs) {
        widest = std::max({widest, LineWidth(original), LineWidth(other)});
    }
    const int width = widest + 2;
    const auto columns = static_cast<std::size_t>(width);
    std::vector<std::vector<Rgb>> out;
    auto plain = [&](const Rgb& colour, int count) {
        for (int i = 0; i < count; ++i) {
            out.emplace_back(columns, colour);
        }
    };
    for (const auto& [original, other] : pairs) {
        Ink first = Draw(original, width);
        Ink second = Draw(other, width);
        const std::size_t rows = std::max(first.size(), second.size());
        first.resize(rows, std::vector<bool>(columns));
        second.resize(rows, std::vector<bool>(columns));
        for (const Ink* line : {&first, &second}) {
            for (const auto& row : *line) {
                std::vector<Rgb> pixels;
                for (const bool ink : row) {
                    pixels.push_back(ink ? kInk : kPaper);
                }
                out.push_back(std::move(pixels));
            }
            plain(kPaper, kGap / 2);
        }
        for (std::size_t y = 0; y < rows; ++y) {
            std::vector<Rgb> pixels;
            for (std::size_t x = 0; x < columns; ++x) {
                const bool a = first[y][x];
                const bool b = second[y][x];
                pixels.push_back(a && b ? kInk : a ? kRed : b ? kBlue : kPaper);
            }
            out.push_back(std::move(pixels));
        }
        plain(kRule, 1);
        plain(kPaper, kGap);
    }
    std::vector<std::vector<Rgb>> scaled;
    for (const auto& row : out) {
        std::vector<Rgb> wide;
        for (const Rgb& pixel : row) {
            wide.insert(wide.end(), kScale, pixel);
        }
        scaled.insert(scaled.end(), kScale, wide);
    }
    return scaled;
}

std::string Png(const std::vector<std::vector<Rgb>>& pixels)
{
    const auto height = static_cast<std::uint32_t>(pixels.size());
    const auto width = static_cast<std::uint32_t>(pixels.empty() ? 0 : pixels[0].size());
    std::string raw;
    for (const auto& row : pixels) {
        raw += '\0';
        for (const Rgb& pixel : row) {
            raw.append(reinterpret_cast<const char*>(pixel.data()), pixel.size());
        }
    }
    uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
    std::string packed(packedSize, '\0');
    if (compress2(reinterpret_cast<Bytef*>(packed.data()), &packedSize, reinterpret_cast<const Bytef*>(raw.data()),
                  static_cast<uLong>(raw.size()), 9) != Z_OK) {
        throw std::runtime_error("zlib: the PNG's pixels did not compress");
    }
    packed.resize(packedSize);
    std::string header;
    for (const std::uint32_t value : {width, height}) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            header += static_cast<char>((value >> static_cast<unsigned>(shift)) & 0xFFU);
        }
    }
    header.append({8, 2, 0, 0, 0}); // 8 bits, RGB, deflate, no filter, no interlace
    std::string out("\x89PNG\r\n\x1A\n", 8);
    Chunk(out, "IHDR", header);
    Chunk(out, "IDAT", packed);
    Chunk(out, "IEND", "");
    return out;
}

int CompareCommand(const std::vector<std::string>& arguments)
{
    std::vector<fs::path> folders;
    fs::path png;
    fs::path json;
    const char* usage = "usage: verity-release font-compare ORIGINAL OTHER [--png FILE] [--json FILE]";
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto path = [&] { return fs::path(reinterpret_cast<const char8_t*>(arguments[++i].c_str())); };
        if ((arguments[i] == "--png" || arguments[i] == "--json") && i + 1 < arguments.size()) {
            fs::path& target = arguments[i] == "--png" ? png : json; // before path() moves past the option
            target = path();
        } else if (arguments[i].rfind('-', 0) != 0 && folders.size() < 2) {
            folders.emplace_back(reinterpret_cast<const char8_t*>(arguments[i].c_str()));
        } else {
            throw std::invalid_argument(usage);
        }
    }
    if (folders.size() != 2) {
        throw std::invalid_argument(usage);
    }
    tools::JsonValue report = tools::JsonValue::Object();
    std::vector<std::pair<Face, Face>> pairs;
    for (const auto& [stem, label] : UsedFaces()) {
        Face original = ReadFace(folders[0] / (stem + ".eofont"));
        Face other = ReadFace(folders[1] / (stem + ".eofont"));
        const Comparison r = Compare(original, other);
        auto both = [](const std::pair<int, int>& values) {
            tools::JsonValue list = tools::JsonValue::Array();
            list.push(tools::JsonValue::Integer(values.first));
            list.push(tools::JsonValue::Integer(values.second));
            return list;
        };
        tools::JsonValue entry = tools::JsonValue::Object();
        entry.set("glyphs", tools::JsonValue::Integer(r.glyphs));
        entry.set("identical", tools::JsonValue::Integer(r.identical));
        entry.set("pixels_only", tools::JsonValue::Integer(r.pixelsOnly));
        entry.set("other_advance", tools::JsonValue::Integer(r.otherAdvance));
        entry.set("height", both(r.height));
        entry.set("ascent", both(r.ascent));
        entry.set("sample_width", both(r.sampleWidth));
        report.set(label, std::move(entry));
        std::printf("%s: %d/%d identical, %d differ in pixels only, %d in advance; height %d/%d, ascent %d/%d; "
                    "sample %d/%d px\n",
                    label.c_str(), r.identical, r.glyphs, r.pixelsOnly, r.otherAdvance, r.height.first, r.height.second,
                    r.ascent.first, r.ascent.second, r.sampleWidth.first, r.sampleWidth.second);
        pairs.emplace_back(std::move(original), std::move(other));
    }
    if (!png.empty()) {
        tools::WriteFile(png, Png(Sheet(pairs)));
    }
    if (!json.empty()) {
        tools::JsonWriting writing;
        writing.indent = 1;
        tools::WriteFile(json, tools::WriteJson(report, writing) + "\n");
    }
    return 0;
}

} // namespace verity::release::fontcompare
