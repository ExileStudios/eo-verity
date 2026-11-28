// The client sweep's fixes (docs/client/ADAPTATIONS.md A015 to A020, A-STDIO for the chat log), on the game units
// themselves. Each case feeds the input that used to read or write outside an object; the units are built with the
// legacy prelude, as in the game.
#include <vcl.h>

#include "Classvalues.h"
#include "Ctrl_chat.h"
#include "Filelogger.h"
#include "Itemvalues.h"
#include "Sys_effects.h"
#include "Sys_item.h"
#include "Sys_npcs.h"

#include <doctest/doctest.h>

#include <cstring>
#include <new>

namespace {

// Builds T over bytes that are all `fill`, so a member the constructor leaves unset shows as non-zero.
template <typename T, typename... Args>
T* ConstructOverPattern(unsigned char* storage, unsigned char fill, Args... args)
{
    std::memset(storage, fill, sizeof(T));
    return new (storage) T(args...);
}

} // namespace

TEST_CASE("A015: the news and help wrappers have a slot for each of the 13 lines they make")
{
    // Ctrl_news.cpp and Ctrl_help.cpp: for (int i = 0; i <= 12; i++) writes wrapped_pieces[i].
    CHECK(MAX_WRAP_PIECES >= 13);
}

TEST_CASE("A016: a map item starts in range, whatever its storage held")
{
    alignas(MapItem) unsigned char storage[sizeof(MapItem)];
    MapItem* plain = ConstructOverPattern<MapItem>(storage, 0xA5);
    CHECK(plain->out_of_range == 0);
    plain->~MapItem();
    MapItem* placed = ConstructOverPattern<MapItem>(storage, 0xA5, 7, 1, 10, 12, 3);
    CHECK(placed->out_of_range == 0);
    CHECK(placed->item_id == 1);
    placed->~MapItem();
}

TEST_CASE("A018: a map effect with no table entry is not added")
{
    // Effects::AddEffect read MagicMapper's 240-entry tables (through MainForm, which this test has not made).
    Effects effects;
    effects.AddEffect(3, 4, -1);
    effects.AddEffect(3, 4, -2);
    effects.AddEffect(3, 4, 240);
    CHECK(effects.GetCount() == 0);
}

TEST_CASE("A019: an npc whose graphic has no table entry is not added")
{
    Npcs npcs(false);
    npcs.AddNpc(1, 500, -1, "unknown", 10, 10, 0);
    npcs.AddNpc(2, 501, 0, "graphic zero", 10, 11, 0);
    npcs.AddNpc(3, 502, MAX_NPC_GRAPHICS + 1, "past the tables", 10, 12, 0);
    CHECK(npcs.GetCount() == 0);
}

TEST_CASE("A020: an item id the item file lacks reads as a blank record")
{
    ItemValues items;
    REQUIRE(items.Count() == 0);
    ItemValue missing = items.GetItem(5);
    CHECK(missing.name.IsEmpty());
    CHECK(missing.special == 0);
    CHECK(items.GetItem(0).name.IsEmpty());
}

TEST_CASE("A020: a class id past the class file ends the parent walk")
{
    ClassValues classes;
    REQUIRE(classes.Count() == 0);
    CHECK_FALSE(classes.IsDescendantOf(3, 1));
    CHECK(classes.IsDescendantOf(3, 0));
}

TEST_CASE("A-STDIO: the chat log drops its lines when its file cannot be opened")
{
    // As on BCB5: fopen fails, the log still counts as open, and each line goes to WriteLine's catch.
    FFileLog log(true, "./no-such-folder/for-the-chat-log/chat.log");
    CHECK(log.file == nullptr);
    log.WriteLine(0, "a line with nowhere to go");
    log.WriteLine(3, "and another");
    log.Close();
    CHECK_FALSE(log.is_open);
}
