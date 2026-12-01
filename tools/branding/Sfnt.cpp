#include "Sfnt.h"

#include "Number.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <utility>

namespace verity::branding {

namespace {

struct OutlinePoint {
    double x = 0.0;
    double y = 0.0;
    bool on = true;
};

std::string Pt(double x, double y)
{
    return Num(x) + " " + Num(-y); // font units grow up; the artwork's y grows down
}

// One contour as path data: from its first on-curve point (or, when it has none, the midpoint of its last and first
// points), lines to on-curve points, quadratics through off-curve ones, an implied on-curve point between two
// off-curve points.
std::string ContourPath(const std::vector<OutlinePoint>& points)
{
    const std::size_t n = points.size();
    if (n == 0) {
        return {};
    }
    const auto first = std::find_if(points.begin(), points.end(), [](const OutlinePoint& p) { return p.on; });
    std::vector<OutlinePoint> sequence;
    OutlinePoint start;
    if (first != points.end()) {
        start = *first;
        sequence.insert(sequence.end(), first + 1, points.end());
        sequence.insert(sequence.end(), points.begin(), first);
    } else {
        start = {(points.back().x + points.front().x) / 2, (points.back().y + points.front().y) / 2, true};
        sequence = points;
    }
    sequence.push_back(start);
    std::string out = "M" + Pt(start.x, start.y);
    bool pending = false;
    OutlinePoint control;
    for (std::size_t i = 0; i < sequence.size(); ++i) {
        const OutlinePoint& p = sequence[i];
        const bool closing = i + 1 == sequence.size();
        if (p.on) {
            if (pending) {
                out += "Q" + Pt(control.x, control.y) + " " + Pt(p.x, p.y);
                pending = false;
            } else if (!closing) {
                out += "L" + Pt(p.x, p.y);
            }
        } else if (pending) {
            const double mx = (control.x + p.x) / 2;
            const double my = (control.y + p.y) / 2;
            out += "Q" + Pt(control.x, control.y) + " " + Pt(mx, my);
            control = p;
        } else {
            control = p;
            pending = true;
        }
    }
    return out + "Z";
}

std::string Tag(std::string_view tag)
{
    if (tag.size() != 4) {
        throw std::runtime_error("an OpenType tag is four characters");
    }
    return std::string(tag);
}

// The bytes a GPOS value record of `format` takes.
std::size_t ValueSize(std::uint16_t format)
{
    return 2 * static_cast<std::size_t>(std::popcount(format & 0xFFU));
}

// The x-advance a value record of `format` at `at` holds (bit 0x0004), after its x and y placements.
template <typename Read16> int XAdvance(const Read16& s16, std::size_t at, std::uint16_t format)
{
    if ((format & 0x4U) == 0) {
        return 0;
    }
    return s16(at + ValueSize(static_cast<std::uint16_t>(format & 0x3U)));
}

} // namespace

Sfnt::Sfnt(std::string bytes) : bytes_(std::move(bytes))
{
    if (bytes_.size() < 12 || u32(0) != 0x00010000U) {
        throw std::runtime_error("not a TrueType font (sfnt version 1.0)");
    }
    const Table head = table("head");
    unitsPerEm_ = u16(head.offset + 18);
    longLoca_ = s16(head.offset + 50) == 1;
    glyphCount_ = u16(table("maxp").offset + 4);
    metrics_ = u16(table("hhea").offset + 34);
    const Table os2 = table("OS/2");
    if (u16(os2.offset) < 2) {
        throw std::runtime_error("the OS/2 table has no cap height (version 2 or later)");
    }
    capHeight_ = s16(os2.offset + 88);
    // the character map: Windows Unicode full (3, 10, format 12), else BMP (3, 1, format 4)
    const std::size_t cmap = table("cmap").offset;
    std::size_t bmp = 0;
    for (std::size_t i = 0; i < u16(cmap + 2); ++i) {
        const std::size_t record = cmap + 4 + 8 * i;
        const std::uint16_t platform = u16(record);
        const std::uint16_t encoding = u16(record + 2);
        const std::size_t at = cmap + u32(record + 4);
        if (platform == 3 && encoding == 10 && u16(at) == 12) {
            cmap_ = at;
        } else if (platform == 3 && encoding == 1 && u16(at) == 4) {
            bmp = at;
        }
    }
    if (cmap_ == 0) {
        cmap_ = bmp;
    }
    if (cmap_ == 0) {
        throw std::runtime_error("the font has no Windows Unicode character map");
    }
    table("glyf");
    table("loca");
    table("hmtx");
}

std::uint8_t Sfnt::u8(std::size_t at) const
{
    if (at >= bytes_.size()) {
        throw std::runtime_error("the font ends early");
    }
    return static_cast<std::uint8_t>(bytes_[at]);
}

std::uint16_t Sfnt::u16(std::size_t at) const
{
    return static_cast<std::uint16_t>((static_cast<unsigned>(u8(at)) << 8U) | u8(at + 1));
}

std::int16_t Sfnt::s16(std::size_t at) const
{
    return static_cast<std::int16_t>(u16(at));
}

std::uint32_t Sfnt::u32(std::size_t at) const
{
    return (static_cast<std::uint32_t>(u16(at)) << 16U) | u16(at + 2);
}

Sfnt::Table Sfnt::table(std::string_view tag) const
{
    const std::string want = Tag(tag);
    for (std::size_t i = 0; i < u16(4); ++i) {
        const std::size_t record = 12 + 16 * i;
        if (bytes_.compare(record, 4, want) == 0) {
            const Table t{u32(record + 8), u32(record + 12)};
            if (t.offset + t.length > bytes_.size()) {
                throw std::runtime_error("the font's " + want + " table runs past its end");
            }
            return t;
        }
    }
    throw std::runtime_error("the font has no " + want + " table");
}

std::uint16_t Sfnt::glyph(char32_t c) const
{
    if (u16(cmap_) == 12) {
        const std::size_t groups = u32(cmap_ + 12);
        for (std::size_t i = 0; i < groups; ++i) {
            const std::size_t g = cmap_ + 16 + 12 * i;
            if (c >= u32(g) && c <= u32(g + 4)) {
                return static_cast<std::uint16_t>(u32(g + 8) + (c - u32(g)));
            }
        }
        return 0;
    }
    if (c > 0xFFFFU) {
        return 0;
    }
    const std::size_t segments = u16(cmap_ + 6) / 2;
    const std::size_t ends = cmap_ + 14;
    const std::size_t starts = ends + 2 * segments + 2;
    const std::size_t deltas = starts + 2 * segments;
    const std::size_t ranges = deltas + 2 * segments;
    for (std::size_t i = 0; i < segments; ++i) {
        if (c > u16(ends + 2 * i)) {
            continue;
        }
        const std::uint16_t first = u16(starts + 2 * i);
        if (c < first) {
            return 0;
        }
        const std::uint16_t delta = u16(deltas + 2 * i);
        const std::uint16_t range = u16(ranges + 2 * i);
        if (range == 0) {
            return static_cast<std::uint16_t>(c + delta);
        }
        const std::uint16_t g = u16(ranges + 2 * i + range + 2 * static_cast<std::size_t>(c - first));
        return g == 0 ? 0 : static_cast<std::uint16_t>(g + delta);
    }
    return 0;
}

std::uint16_t Sfnt::advance(std::uint16_t g) const
{
    const std::size_t hmtx = table("hmtx").offset;
    const std::size_t i = std::min<std::size_t>(g, metrics_ - 1U);
    return u16(hmtx + 4 * i);
}

std::size_t Sfnt::glyphOffset(std::uint16_t g, std::size_t& length) const
{
    if (g >= glyphCount_) {
        throw std::runtime_error("glyph " + std::to_string(g) + " is past the font's glyphs");
    }
    const std::size_t loca = table("loca").offset;
    const std::size_t at = longLoca_ ? u32(loca + 4 * std::size_t{g}) : 2 * std::size_t{u16(loca + 2 * std::size_t{g})};
    const std::size_t next =
        longLoca_ ? u32(loca + 4 * (std::size_t{g} + 1)) : 2 * std::size_t{u16(loca + 2 * (std::size_t{g} + 1))};
    length = next - at;
    return table("glyf").offset + at;
}

void Sfnt::appendOutline(std::uint16_t g, double a, double b, double c, double d, double dx, double dy, int depth,
                         std::string& out) const
{
    if (depth > 8) {
        throw std::runtime_error("a composite glyph nests too deep");
    }
    std::size_t length = 0;
    const std::size_t at = glyphOffset(g, length);
    if (length == 0) {
        return; // no outline (a space)
    }
    const int contours = s16(at);
    if (contours < 0) {
        // a composite: its components, each moved (and scaled) into place
        std::size_t p = at + 10;
        for (bool more = true; more;) {
            const std::uint16_t flags = u16(p);
            const std::uint16_t component = u16(p + 2);
            p += 4;
            if ((flags & 0x2U) == 0) {
                throw std::runtime_error("a composite glyph places a component by its points");
            }
            double ox = 0;
            double oy = 0;
            if ((flags & 0x1U) != 0) {
                ox = s16(p);
                oy = s16(p + 2);
                p += 4;
            } else {
                ox = static_cast<std::int8_t>(u8(p));
                oy = static_cast<std::int8_t>(u8(p + 1));
                p += 2;
            }
            const auto f2dot14 = [&](std::size_t q) { return s16(q) / 16384.0; };
            double ca = 1;
            double cb = 0;
            double cc = 0;
            double cd = 1;
            if ((flags & 0x8U) != 0) {
                ca = cd = f2dot14(p);
                p += 2;
            } else if ((flags & 0x40U) != 0) {
                ca = f2dot14(p);
                cd = f2dot14(p + 2);
                p += 4;
            } else if ((flags & 0x80U) != 0) {
                ca = f2dot14(p);
                cb = f2dot14(p + 2);
                cc = f2dot14(p + 4);
                cd = f2dot14(p + 6);
                p += 8;
            }
            appendOutline(component, a * ca + c * cb, b * ca + d * cb, a * cc + c * cd, b * cc + d * cd,
                          a * ox + c * oy + dx, b * ox + d * oy + dy, depth + 1, out);
            more = (flags & 0x20U) != 0;
        }
        return;
    }
    // a simple glyph: the contours' last points, the instructions (skipped), the flags, then the x and y deltas
    std::vector<std::size_t> ends;
    ends.reserve(static_cast<std::size_t>(contours));
    for (int i = 0; i < contours; ++i) {
        ends.push_back(u16(at + 10 + 2 * static_cast<std::size_t>(i)));
    }
    const std::size_t count = ends.empty() ? 0 : ends.back() + 1;
    std::size_t p = at + 10 + 2 * static_cast<std::size_t>(contours);
    p += 2 + std::size_t{u16(p)};
    std::vector<std::uint8_t> flags;
    while (flags.size() < count) {
        const std::uint8_t f = u8(p++);
        flags.push_back(f);
        if ((f & 0x8U) != 0) {
            for (std::uint8_t r = u8(p++); r > 0 && flags.size() < count; --r) {
                flags.push_back(f);
            }
        }
    }
    const auto deltas = [&](std::uint8_t shortBit, std::uint8_t sameBit) {
        std::vector<int> values;
        int v = 0;
        for (const std::uint8_t f : flags) {
            if ((f & shortBit) != 0) {
                const int step = u8(p++);
                v += (f & sameBit) != 0 ? step : -step;
            } else if ((f & sameBit) == 0) {
                v += s16(p);
                p += 2;
            }
            values.push_back(v);
        }
        return values;
    };
    const std::vector<int> xs = deltas(0x2U, 0x10U);
    const std::vector<int> ys = deltas(0x4U, 0x20U);
    std::size_t begin = 0;
    for (const std::size_t end : ends) {
        std::vector<OutlinePoint> points;
        for (std::size_t i = begin; i <= end; ++i) {
            const double x = xs[i];
            const double y = ys[i];
            points.push_back({a * x + c * y + dx, b * x + d * y + dy, (flags[i] & 0x1U) != 0});
        }
        out += ContourPath(points);
        begin = end + 1;
    }
}

std::string Sfnt::outline(std::uint16_t g) const
{
    std::string out;
    appendOutline(g, 1, 0, 0, 1, 0, 0, 0, out);
    return out;
}

std::vector<std::size_t> Sfnt::lookups(std::size_t base, std::string_view tag) const
{
    const std::string want = Tag(tag);
    const std::size_t scripts = base + u16(base + 4);
    const std::size_t features = base + u16(base + 6);
    const std::size_t lookupList = base + u16(base + 8);
    // latn's default language system, else DFLT's
    std::size_t langSys = 0;
    for (const char* script : {"latn", "DFLT"}) {
        for (std::size_t i = 0; i < u16(scripts) && langSys == 0; ++i) {
            const std::size_t record = scripts + 2 + 6 * i;
            if (bytes_.compare(record, 4, script) == 0) {
                const std::size_t s = scripts + u16(record + 4);
                if (u16(s) != 0) {
                    langSys = s + u16(s);
                }
            }
        }
        if (langSys != 0) {
            break;
        }
    }
    std::vector<std::uint16_t> indices;
    if (langSys != 0) {
        for (std::size_t i = 0; i < u16(langSys + 4); ++i) {
            const std::size_t record = features + 2 + 6 * std::size_t{u16(langSys + 6 + 2 * i)};
            if (bytes_.compare(record, 4, want) == 0) {
                const std::size_t feature = features + u16(record + 4);
                for (std::size_t j = 0; j < u16(feature + 2); ++j) {
                    indices.push_back(u16(feature + 4 + 2 * j));
                }
            }
        }
    }
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    std::vector<std::size_t> out;
    out.reserve(indices.size());
    for (const std::uint16_t i : indices) {
        out.push_back(lookupList + u16(lookupList + 2 + 2 * std::size_t{i}));
    }
    return out;
}

std::vector<std::pair<std::uint16_t, std::size_t>> Sfnt::subtables(std::size_t lookup, std::uint16_t extension) const
{
    std::vector<std::pair<std::uint16_t, std::size_t>> out;
    const std::uint16_t type = u16(lookup);
    for (std::size_t i = 0; i < u16(lookup + 4); ++i) {
        const std::size_t at = lookup + u16(lookup + 6 + 2 * i);
        if (type == extension) {
            out.emplace_back(u16(at + 2), at + u32(at + 4));
        } else {
            out.emplace_back(type, at);
        }
    }
    return out;
}

int Sfnt::coverage(std::size_t at, std::uint16_t g) const
{
    const std::uint16_t format = u16(at);
    if (format == 1) {
        for (std::size_t i = 0; i < u16(at + 2); ++i) {
            if (u16(at + 4 + 2 * i) == g) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
    if (format == 2) {
        for (std::size_t i = 0; i < u16(at + 2); ++i) {
            const std::size_t r = at + 4 + 6 * i;
            if (g >= u16(r) && g <= u16(r + 2)) {
                return u16(r + 4) + (g - u16(r));
            }
        }
        return -1;
    }
    throw std::runtime_error("a coverage table of an unknown format");
}

std::uint16_t Sfnt::glyphClass(std::size_t at, std::uint16_t g) const
{
    const std::uint16_t format = u16(at);
    if (format == 1) {
        const std::uint16_t first = u16(at + 2);
        return g >= first && g - first < u16(at + 4)
                   ? u16(at + 6 + 2 * std::size_t{static_cast<std::uint16_t>(g - first)})
                   : 0;
    }
    if (format == 2) {
        for (std::size_t i = 0; i < u16(at + 2); ++i) {
            const std::size_t r = at + 4 + 6 * i;
            if (g >= u16(r) && g <= u16(r + 2)) {
                return u16(r + 4);
            }
        }
        return 0;
    }
    throw std::runtime_error("a class definition of an unknown format");
}

std::uint16_t Sfnt::substitute(std::uint16_t g, std::string_view tag) const
{
    const std::size_t gsub = table("GSUB").offset;
    for (const std::size_t lookup : lookups(gsub, tag)) {
        for (const auto& [type, at] : subtables(lookup, 7)) {
            if (type != 1) {
                throw std::runtime_error("the feature " + std::string(tag) + " is not a single substitution");
            }
            const int index = coverage(at + u16(at + 2), g);
            if (index < 0) {
                continue;
            }
            g = u16(at) == 1 ? static_cast<std::uint16_t>(g + s16(at + 4))
                             : u16(at + 6 + 2 * static_cast<std::size_t>(index));
            break;
        }
    }
    return g;
}

int Sfnt::kerning(std::uint16_t left, std::uint16_t right) const
{
    const std::size_t gpos = table("GPOS").offset;
    const auto s16At = [this](std::size_t at) { return static_cast<int>(s16(at)); };
    int total = 0;
    for (const std::size_t lookup : lookups(gpos, "kern")) {
        for (const auto& [type, at] : subtables(lookup, 9)) {
            if (type != 2) {
                continue; // not pair positioning
            }
            const int index = coverage(at + u16(at + 2), left);
            if (index < 0) {
                continue;
            }
            const std::uint16_t f1 = u16(at + 4);
            const std::uint16_t f2 = u16(at + 6);
            const std::size_t recordSize = ValueSize(f1) + ValueSize(f2);
            if (u16(at) == 1) {
                const std::size_t set = at + u16(at + 10 + 2 * static_cast<std::size_t>(index));
                bool found = false;
                for (std::size_t i = 0; i < u16(set); ++i) {
                    const std::size_t r = set + 2 + i * (2 + recordSize);
                    if (u16(r) == right) {
                        total += XAdvance(s16At, r + 2, f1);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    continue; // the next subtable may have the pair
                }
            } else if (u16(at) == 2) {
                const std::uint16_t c1 = glyphClass(at + u16(at + 8), left);
                const std::uint16_t c2 = glyphClass(at + u16(at + 10), right);
                const std::size_t r = at + 16 + (std::size_t{c1} * u16(at + 14) + c2) * recordSize;
                total += XAdvance(s16At, r, f1);
            } else {
                throw std::runtime_error("a pair positioning subtable of an unknown format");
            }
            break; // the lookup has applied
        }
    }
    return total;
}

} // namespace verity::branding
