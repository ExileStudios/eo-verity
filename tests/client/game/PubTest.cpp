// The pub files' reader, on the game units themselves (both trees: client_game_tests and client_game_tests_0329k): the
// npc file (pub/dtn001.enf) as the server sends it, saved with NpcValues::SaveFilePart and read back with ReadHeader
// and Load, from bytes this test writes. 0.3.29K's readers take their folder from TMainForm's pub_path, written with
// '/' (ADAPTATIONS A028): the part must land in pub/ and be read from there.
#include <vcl.h>

#include "Npcvalues.h"

#include <doctest/doctest.h>

#include <cstdint>
// The legacy prelude's remove(path) macro would rewrite libc++'s std::filesystem::remove declarations on wasm.
#pragma push_macro("remove")
#undef remove
#include <filesystem>
#pragma pop_macro("remove")
#include <string>
#include <string_view>

namespace {

// A number as the pub files hold it: base-253 digits plus one, lowest first, padded with 254 to `width`.
std::string Enc(unsigned value, std::size_t width)
{
    std::string out;
    do {
        out += static_cast<char>(value % 253 + 1);
        value /= 253;
    } while (value != 0);
    while (out.size() < width)
        out += static_cast<char>(254);
    return out;
}

struct Npc {
    std::string name;
    unsigned graphic, race, boss, child, type, behavior, hp, tp, min_damage, max_damage, accuracy, evade, armor,
        return_damage, element, element_damage, weakness, weakness_damage, level, experience;
};

// One record: the name's length and the name, then 39 bytes of numbers.
std::string Record(const Npc& npc)
{
    return Enc(static_cast<unsigned>(npc.name.size()), 1) + npc.name + Enc(npc.graphic, 2) + Enc(npc.race, 1) +
           Enc(npc.boss, 2) + Enc(npc.child, 2) + Enc(npc.type, 2) + Enc(npc.behavior, 2) + Enc(npc.hp, 3) +
           Enc(npc.tp, 2) + Enc(npc.min_damage, 2) + Enc(npc.max_damage, 2) + Enc(npc.accuracy, 2) + Enc(npc.evade, 2) +
           Enc(npc.armor, 2) + Enc(npc.return_damage, 1) + Enc(npc.element, 2) + Enc(npc.element_damage, 2) +
           Enc(npc.weakness, 2) + Enc(npc.weakness_damage, 2) + Enc(npc.level, 1) + Enc(npc.experience, 3);
}

const Npc kSnake{"Snake", 7, 2, 0, 0, 2, 0, 1500, 0, 3, 9, 20, 11, 4, 0, 1, 2, 3, 4, 5, 70000};
const Npc kCaptain{"Guard Captain", 260, 1, 1, 0, 6, 3, 64009, 10, 40, 80, 120, 90, 60, 1, 0, 0, 0, 0, 12, 253};

// The file: "ENF", the checksum's two halves, the record count, a version byte, the records.
std::string NpcFile()
{
    return "ENF" + Enc(1234, 2) + Enc(5678, 2) + Enc(2, 2) + Enc(1, 1) + Record(kSnake) + Record(kCaptain);
}

struct PubFolder {
    PubFolder() { std::filesystem::create_directories("pub"); }
    ~PubFolder()
    {
        std::error_code ignored;
        (std::filesystem::remove)("pub/dtn001.enf", ignored);
        (std::filesystem::remove)("pub", ignored); // only when empty
    }
    PubFolder(const PubFolder&) = delete;
    PubFolder& operator=(const PubFolder&) = delete;
};

#if defined(VERITY_GAME_0329K)
// TMainForm.cpp's pub_path, which every 0.3.29K pub reader gets (A028).
const char* const kPubPath = "./pub/";
#endif

} // namespace

TEST_CASE("Pub files: the npc file as the server sends it is saved in pub/ and read back record by record")
{
    const PubFolder folder;
    const std::string file = NpcFile();
#if defined(VERITY_GAME_0329K)
    NpcValues npcs(kPubPath, false);
#else
    NpcValues npcs;
#endif
    npcs.SaveFilePart(1, AnsiString(std::string_view(file)));
    // Saved under pub/, never beside it with the separators in its name.
    REQUIRE(std::filesystem::exists("pub/dtn001.enf"));
    CHECK(std::filesystem::file_size("pub/dtn001.enf") == file.size());

    npcs.ReadHeader();
    CHECK(npcs.checksum_high == 1234);
    CHECK(npcs.checksum_low == 5678);
    CHECK(npcs.record_count == 2);

    npcs.Load();
    REQUIRE(npcs.Count() == 2);
#if defined(VERITY_GAME_0329K)
    const NpcValue& snake = *npcs.GetNpc(0);
    const NpcValue& captain = *npcs.GetNpc(1);
#else
    const NpcValue& snake = npcs.records[0];
    const NpcValue& captain = npcs.records[1];
    CHECK(npcs.GetName(2) == AnsiString("Guard Captain"));
    CHECK(npcs.GetGraphic(1) == 7);
    CHECK(npcs.GetGraphic(3) == -1);
    CHECK(npcs.GetType(2).npc_type == 6);
    CHECK(npcs.GetType(2).behavior_id == 3);
#endif
    CHECK(snake.name == AnsiString("Snake"));
    CHECK(snake.graphic == 7);
    CHECK(snake.race == 2);
    CHECK(snake.npc_type == 2);
    CHECK(snake.hp == 1500);
    CHECK(snake.min_damage == 3);
    CHECK(snake.max_damage == 9);
    CHECK(snake.accuracy == 20);
    CHECK(snake.evade == 11);
    CHECK(snake.armor == 4);
    CHECK(snake.element == 1);
    CHECK(snake.element_weakness_damage == 4);
    CHECK(snake.level == 5);
    CHECK(snake.experience == 70000);
    CHECK(captain.name == AnsiString("Guard Captain"));
    CHECK(captain.graphic == 260);
    CHECK(captain.boss == 1);
    CHECK(captain.behavior_id == 3);
    CHECK(captain.hp == 64009);
    CHECK(captain.tp == 10);
    CHECK(captain.return_damage == 1);
    CHECK(captain.level == 12);
    CHECK(captain.experience == 253);
}

TEST_CASE("Pub files: a file without its ENF mark gives no records")
{
    const PubFolder folder;
    std::string file = NpcFile();
    file[2] = 'X';
#if defined(VERITY_GAME_0329K)
    NpcValues npcs(kPubPath, false);
#else
    NpcValues npcs;
#endif
    npcs.SaveFilePart(1, AnsiString(std::string_view(file)));
    npcs.Load();
    CHECK(npcs.Count() == 0);
}
