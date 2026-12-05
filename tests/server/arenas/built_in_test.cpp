// A-ARENAS: the built-in set the tools compare with (src/arenas/BuiltIn.h), against the tests' own list of
// MainForm.cpp FormCreate's lines (built_in_arenas.h), and when a file runs as that set.
#include "arenas/BuiltIn.h"
#include "built_in_arenas.h"

#include <gtest/gtest.h>

#include <utility>

namespace verity::arenas {
namespace {

TEST(ArenaBuiltIn, IsTheOriginalsFormCreateLines)
{
    EXPECT_EQ(BuiltIn(), test::BuiltInArenas());
    EXPECT_TRUE(RunsAsBuiltIn(test::BuiltInArenas()));
}

TEST(ArenaBuiltIn, AFileRunsAsItOnlyWhenTheServerAddsTheSameArenas)
{
    ArenaFile file = test::BuiltInArenas();
    file.rid1 = 77; // the server reads no rid or version
    file.version = 3;
    file.arenas[0].spawnTime = 0; // Seconds(0) is 60
    file.arenas[1].active = 2;    // any value but 0 is on
    EXPECT_TRUE(RunsAsBuiltIn(file));

    const auto differs = [](void (*change)(ArenaFile&)) {
        ArenaFile changed = test::BuiltInArenas();
        change(changed);
        return !RunsAsBuiltIn(changed);
    };
    EXPECT_TRUE(differs([](ArenaFile& f) { f.arenas[2].spawnTime = 59; }));
    EXPECT_TRUE(differs([](ArenaFile& f) { f.arenas[3].minPlayers = 3; }));
    EXPECT_TRUE(differs([](ArenaFile& f) { f.arenas[4].active = 0; }));
    EXPECT_TRUE(differs([](ArenaFile& f) { f.arenas[0].spawns.pop_back(); }));
    EXPECT_TRUE(differs([](ArenaFile& f) { std::swap(f.arenas[0].spawns[0], f.arenas[0].spawns[1]); }));
    EXPECT_TRUE(differs([](ArenaFile& f) { std::swap(f.arenas[1], f.arenas[2]); })); // the order of the draws
    EXPECT_TRUE(differs([](ArenaFile& f) { f.arenas.pop_back(); }));
    EXPECT_TRUE(differs([](ArenaFile& f) { f.arenas.push_back(Arena{1, 0, 0, 4, {}}); }));
    EXPECT_FALSE(RunsAsBuiltIn(ArenaFile{}));
}

} // namespace
} // namespace verity::arenas
