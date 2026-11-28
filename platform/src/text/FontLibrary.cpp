#include <verity/text/FontLibrary.h>

#include <verity/asset/Assets.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>

namespace verity::text {

namespace {
constexpr std::size_t kCharacterCount = 256;

constexpr std::uint32_t kFormatVersion = 1;
constexpr int kMaxGlyphSide = 256;

class Reader {
public:
    explicit Reader(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    bool Bytes(void* out, std::size_t count)
    {
        if (at_ + count > bytes_.size())
            return false;
        std::memcpy(out, bytes_.data() + at_, count);
        at_ += count;
        return true;
    }
    bool Int(int& value)
    {
        std::uint8_t b[4];
        if (!Bytes(b, sizeof(b)))
            return false;
        value = static_cast<int>(static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
                                 (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24));
        return true;
    }

private:
    std::vector<std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}
} // namespace

FontFace::FontFace(FaceMetrics metrics, std::vector<Glyph> glyphs) : metrics_(metrics), glyphs_(std::move(glyphs))
{
    glyphs_.resize(kCharacterCount);
}

int FontFace::Width(const std::string& text) const
{
    if (text.empty())
        return 0;
    int width = metrics_.overhang;
    for (const char c : text)
        width += Get(static_cast<unsigned char>(c)).advance;
    return width;
}

FontLibrary& FontLibrary::Instance()
{
    static FontLibrary library;
    return library;
}

const FontFace* FontLibrary::Find(const std::string& name, int point_size, bool bold) const
{
    const auto found = faces_.find({Lower(name), point_size, bold});
    return found == faces_.end() ? nullptr : found->second.get();
}

void FontLibrary::Add(const std::string& name, int point_size, bool bold, std::unique_ptr<FontFace> face)
{
    faces_[{Lower(name), point_size, bold}] = std::move(face);
}

bool FontLibrary::LoadFile(const std::string& path)
{
    std::vector<std::uint8_t> bytes;
    if (!verity::asset::ReadFile(path, bytes))
        return false;
    Reader reader(std::move(bytes));
    char magic[4];
    int version = 0;
    std::uint8_t name_length = 0;
    if (!reader.Bytes(magic, sizeof(magic)) || std::memcmp(magic, "EOFN", 4) != 0 || !reader.Int(version) ||
        static_cast<std::uint32_t>(version) != kFormatVersion || !reader.Bytes(&name_length, 1))
        return false;
    std::string name(name_length, 0);
    int point_size = 0;
    std::uint8_t bold = 0;
    FaceMetrics metrics;
    if (!reader.Bytes(name.data(), name_length) || !reader.Int(point_size) || !reader.Bytes(&bold, 1) ||
        !reader.Int(metrics.height) || !reader.Int(metrics.ascent) || !reader.Int(metrics.underline_top) ||
        !reader.Int(metrics.underline_thickness) || !reader.Int(metrics.overhang))
        return false;
    std::vector<Glyph> glyphs(kCharacterCount);
    for (Glyph& glyph : glyphs) {
        if (!reader.Int(glyph.advance) || !reader.Int(glyph.left) || !reader.Int(glyph.width) ||
            !reader.Int(glyph.height) || glyph.width < 0 || glyph.height < 0 || glyph.width > kMaxGlyphSide ||
            glyph.height > kMaxGlyphSide)
            return false;
        glyph.coverage.resize(static_cast<std::size_t>(glyph.width) * static_cast<std::size_t>(glyph.height));
        if (!reader.Bytes(glyph.coverage.data(), glyph.coverage.size()))
            return false;
    }
    Add(name, point_size, bold != 0, std::make_unique<FontFace>(metrics, std::move(glyphs)));
    return true;
}

int FontLibrary::LoadFolder(const std::string& folder)
{
    int loaded = 0;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        if (entry.path().extension() == ".eofont" && LoadFile(entry.path().string()))
            ++loaded;
    return loaded;
}

} // namespace verity::text
