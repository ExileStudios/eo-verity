// A045 mapNameFull (client/adapt/MapName.h), on each tree's own units (client_game_tests and
// client_game_tests_0329k), built with the legacy prelude as in the game. A map file is written with a name in its
// 24-byte name field, obfuscated as the original's files keep it, and read back through the game's own
// Client::DeobfuscateString and the tree's cut: 16 characters in 0.0.28, 23 in 0.3.29K, all 24 with the fix on, each
// then cut at the first 0xFF. 0.0.28 also reads it through MapController::ReadMapName, the memo's Location.
#include <vcl.h>

#include "Fixes.h"
#include "MapName.h"
#include "Mapprotection.h"
#include "Packetcontrols.h"
#include "Tmainform.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdio>
#include <cstring>
// The legacy prelude's remove(path) macro would rewrite libc++'s std::filesystem::remove declarations on wasm
// (ConfigTest.cpp).
#pragma push_macro("remove")
#undef remove
#include <filesystem>
#pragma pop_macro("remove")
#include <fstream>
#include <new>
#include <string>

namespace {

#if defined(VERITY_GAME_0329K)
constexpr int kOriginalNameLength = 23; // 0.3.29K's MapController::LoadMap
#else
constexpr int kOriginalNameLength = 16; // 0.0.28's MapController::LoadMap and ReadMapName
#endif

constexpr int kFieldLength = 24;
constexpr unsigned char kFiller = 0xFF;

// One character of Client::DeobfuscateString's mirror, at 1-based `position` of the reversed text of `length`
// characters. Each mirror is its own inverse, so it also obfuscates.
unsigned char Mirror(unsigned char code, int position, int length)
{
    if (position % 2 == (length + 1) % 2)
        return code >= 34 && code <= 125 ? static_cast<unsigned char>(125 - code + 34) : code;
    if (code >= 34 && code <= 79)
        return static_cast<unsigned char>(79 - code + 34);
    if (code >= 80 && code <= 125)
        return static_cast<unsigned char>(125 - code + 80);
    return code;
}

// The name field as a map editor writes it: `name` padded with 0xFF to 24 bytes, mirrored by position, reversed.
std::string ObfuscatedField(const std::string& name)
{
    std::string plain = name;
    plain.resize(kFieldLength, static_cast<char>(kFiller));
    std::string mirrored(kFieldLength, '\0');
    for (int i = 0; i < kFieldLength; i++) {
        const auto at = static_cast<std::size_t>(i);
        mirrored[at] = static_cast<char>(Mirror(static_cast<unsigned char>(plain[at]), i + 1, kFieldLength));
    }
    return std::string(mirrored.rbegin(), mirrored.rend());
}

// A map file's 46-byte header: "EMF", a 4-byte RID, the name field, then encoded ones (a 1 x 1 map, nothing on it).
std::string MapFile(const std::string& name)
{
    std::string header = "EMF";
    header += std::string(4, '\x01');
    header += ObfuscatedField(name);
    header += std::string(46 - header.size(), '\x01');
    header += std::string(16, '\x01');
    return header;
}

// The game's read of the field (both trees' LoadMap): bytes 8-31 deobfuscated, the kept part, then the cut at the
// first 0xFF.
AnsiString ReadName(const std::string& file)
{
    const AnsiString data(file.c_str(), static_cast<unsigned int>(file.size()));
    const AnsiString header = MainForm->net_client->DeobfuscateString(data.SubString(8, kFieldLength));
    AnsiString name = VerityMapNameField(header, kOriginalNameLength);
    for (int j = 1; j <= name.Length(); j++) {
        if (static_cast<unsigned char>(name[j]) == kFiller) {
            name = name.SubString(1, j - 1);
            break;
        }
    }
    return name;
}

template <class T> T* Zeroed()
{
    void* raw = ::operator new(sizeof(T));
    std::memset(raw, 0, sizeof(T));
    return static_cast<T*>(raw);
}

// The form, its Client (DeobfuscateString reads no member) and a MapController, as the game's heap left them; the
// fix set for the case.
struct NameScope {
    explicit NameScope(bool fix)
    {
        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        MainForm = new (raw) TMainForm(nullptr);
        MainForm->net_client = Zeroed<Client>();
        auto* map = Zeroed<MapController>();
        new (&map->map_data) AnsiString();
        MainForm->map = map;
        VeritySetFixForTest(VerityFix::MapNameFull, fix);
    }
    ~NameScope()
    {
        VeritySetFixForTest(VerityFix::MapNameFull, false);
        (std::remove)("maps/09999.emf");
    }

    // The file as the game finds it: ./maps/09999.emf.
    static void Write(const std::string& file)
    {
        std::filesystem::create_directories("maps");
        std::ofstream("maps/09999.emf", std::ios::binary) << file;
    }
};

std::string Text(const AnsiString& text)
{
    return std::string(text.c_str(), static_cast<std::size_t>(text.Length()));
}

const std::string kTwentyFour = "Aeven Castle Throne Room";
const std::string kPassword = "fliegtui";

} // namespace

TEST_CASE("A045 mapNameFull: the test's map file round-trips: the game's DeobfuscateString gives back all 24 bytes")
{
    NameScope scope(true);
    const std::string file = MapFile(kTwentyFour);
    REQUIRE(file.size() == 62u);
    const AnsiString data(file.c_str(), static_cast<unsigned int>(file.size()));
    CHECK(Text(MainForm->net_client->DeobfuscateString(data.SubString(8, kFieldLength))) == kTwentyFour);
}

TEST_CASE("A045 mapNameFull: off, a 24-character name is cut to the tree's original length, as in the original")
{
    NameScope scope(false);
    CHECK(Text(ReadName(MapFile(kTwentyFour))) == kTwentyFour.substr(0, kOriginalNameLength));
}

TEST_CASE("A045 mapNameFull: on, a 24-character name is read whole")
{
    NameScope scope(true);
    CHECK(Text(ReadName(MapFile(kTwentyFour))) == kTwentyFour);
    CHECK(Text(ReadName(MapFile("ABCDEFGHIJKLMNOPQRSTUVW"))) == "ABCDEFGHIJKLMNOPQRSTUVW");
}

TEST_CASE("A045 mapNameFull: off and on, a shorter name stops at the first 0xFF, and the original's password after it "
          "stays hidden")
{
    for (const bool fix : {false, true}) {
        NameScope scope(fix);
        CHECK(Text(ReadName(MapFile("Sewers"))) == "Sewers");
        // Map 18 of the original's data: "Sewers", 0xFF filler to byte 16, then the 8-byte password.
        CHECK(Text(ReadName(MapFile(std::string("Sewers") + std::string(10, static_cast<char>(kFiller)) +
                                    kPassword))) == "Sewers");
        CHECK(Text(ReadName(MapFile(""))).empty());
    }
}

TEST_CASE("A045 mapNameFull: a 16-character name run straight into a password shows the password with the fix on")
{
    const std::string name = std::string("Sixteen Char Map") + kPassword;
    {
        NameScope scope(false);
        CHECK(Text(ReadName(MapFile(name))) == name.substr(0, kOriginalNameLength));
    }
    NameScope scope(true);
    CHECK(Text(ReadName(MapFile(name))) == name);
}

#if !defined(VERITY_GAME_0329K)
TEST_CASE("A045 mapNameFull: 0.0.28's MapController::ReadMapName (the memo's Location) reads the map file off and on")
{
    {
        NameScope scope(false);
        NameScope::Write(MapFile(kTwentyFour));
        CHECK(Text(MainForm->map->ReadMapName(9999)) == kTwentyFour.substr(0, 16));
    }
    NameScope scope(true);
    NameScope::Write(MapFile(kTwentyFour));
    CHECK(Text(MainForm->map->ReadMapName(9999)) == kTwentyFour);
}
#endif
