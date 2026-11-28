// 0.3.29K never draws with Forte (docs/VERSIONS_PLAN.md 3.6, item 2): the source pins it.
//
// Fonts::DrawString, TextWidth and TextHeight map face 2 to "Forte", but every assignment of a face in the 0.3.29K
// units is 0 (Arial) or 1 (MS Sans Serif), and the Fonts constructor leaves `face` to the zero-filled heap (Arial). If
// a new face value ever appears, the release would need the face it names.
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

bool IsWord(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool IsBlank(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

std::string Trimmed(std::string text)
{
    const auto first = std::find_if_not(text.begin(), text.end(), IsBlank);
    const auto last = std::find_if_not(text.rbegin(), text.rend(), IsBlank).base();
    return first < last ? std::string(first, last) : std::string();
}

// The 0.3.29K tree's units (.cpp, .h) by name, their CRLF read as LF.
std::map<std::string, std::string> SourceFiles()
{
    std::map<std::string, std::string> files;
    for (const auto& entry : fs::directory_iterator(fs::path(VERITY_SOURCE_ROOT) / "client" / "game-0.3.29k")) {
        const std::string name = entry.path().filename().string();
        if (!name.ends_with(".cpp") && !name.ends_with(".h")) {
            continue;
        }
        std::ifstream in(entry.path(), std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::erase(text, '\r');
        files.emplace(name, std::move(text));
    }
    return files;
}

// Each "face = <value>;" (the word face, not part of another word; not "=="): the value, trimmed.
std::vector<std::string> FaceValues(const std::string& text)
{
    std::vector<std::string> values;
    for (std::size_t at = text.find("face"); at != std::string::npos; at = text.find("face", at + 1)) {
        if (at > 0 && IsWord(text[at - 1])) {
            continue;
        }
        std::size_t i = at + 4;
        while (i < text.size() && IsBlank(text[i])) {
            ++i;
        }
        if (i >= text.size() || text[i] != '=') {
            continue;
        }
        const std::size_t value = i + 1;
        std::size_t j = value;
        while (j < text.size() && IsBlank(text[j])) {
            ++j;
        }
        if (j < text.size() && text[j] == '=') {
            continue;
        }
        const std::size_t end = text.find(';', value);
        if (end == std::string::npos || end == value) {
            continue;
        }
        values.push_back(Trimmed(text.substr(value, end - value)));
        at = end;
    }
    return values;
}

TEST(ClientDevKFontFaces, EveryFaceAssignmentIsArialOrMsSansSerif)
{
    std::set<std::string> values;
    for (const auto& [name, text] : SourceFiles()) {
        for (const std::string& value : FaceValues(text)) {
            values.insert(value);
        }
    }
    ASSERT_FALSE(values.empty()) << "no face assignment found: the pattern no longer matches the source";
    EXPECT_EQ(values, (std::set<std::string>{"0", "1"}));
}

TEST(ClientDevKFontFaces, TheConstructorLeavesFaceToTheZeroFilledHeap)
{
    const std::string text = SourceFiles().at("Fonts.cpp");
    const std::size_t head = text.find("Fonts::Fonts(char enabled)");
    ASSERT_NE(head, std::string::npos);
    std::size_t open = head + std::string("Fonts::Fonts(char enabled)").size();
    while (open < text.size() && IsBlank(text[open])) {
        ++open;
    }
    ASSERT_LT(open, text.size());
    ASSERT_EQ(text[open], '{');
    const std::size_t end = text.find("\n}", open);
    ASSERT_NE(end, std::string::npos);
    EXPECT_EQ(text.substr(open + 1, end - open - 1).find("face"), std::string::npos);
}

TEST(ClientDevKFontFaces, ForteIsNamedOnlyInTheFaceMapping)
{
    for (const auto& [name, text] : SourceFiles()) {
        for (std::size_t from = 0; from < text.size();) {
            const std::size_t end = std::min(text.find('\n', from), text.size());
            const std::string line = text.substr(from, end - from);
            if (line.find("Forte") != std::string::npos) {
                EXPECT_EQ(name, "Fonts.cpp");
                EXPECT_EQ(Trimmed(line), "canvas->Font->Name = \"Forte\";");
            }
            from = end + 1;
        }
    }
}

} // namespace
