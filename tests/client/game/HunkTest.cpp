// The game-code hunks that change what a function returns or leaves in an object (docs/client/ADAPTATIONS.md A005,
// A007, A008, A009), on the game units themselves, built with the legacy prelude as in the game.
#include <vcl.h>

#include "Ctrl_interface.h"
#include "Ctrl_news.h"
#include "Filelogger.h"
#include "Sys_npc.h"

#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <string>

TEST_CASE("A005: the chat log writes each line's text")
{
    const char* path = "./hunk-test-chat.log";
    remove(path); // the prelude maps it as the game code sees it
    FFileLog log(true, path);
    REQUIRE(log.file != nullptr);
    log.WriteLine(0, "a line of chat");
    log.Close();
    std::ifstream file(path);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    remove(path);
    CHECK(text.find("a line of chat") != std::string::npos);
}

// The game's panels live for the whole run and leave their lists to the process's end (empty destructors); the tests
// keep theirs the same way, reachable from a global, so the leak check sees what the game has.
NewslistController* news_test_panel = nullptr;
InterfaceController* corner_test_controls = nullptr;

TEST_CASE("A007: the news panel gives its line count")
{
    news_test_panel = new NewslistController;
    NewslistController& news = *news_test_panel;
    CHECK(news.GetLineCount() == 0);
    news.lines->Add("first");
    news.lines->Add("second");
    CHECK(news.GetLineCount() == 2);
}

TEST_CASE("A008: the corner button's hover says whether it changed")
{
    corner_test_controls = new InterfaceController;
    InterfaceController& controls = *corner_test_controls;
    CHECK_FALSE(controls.UpdateCornerHover(10, 10));
    controls.corner_button_hover = true;
    CHECK(controls.UpdateCornerHover(10, 10));
    CHECK_FALSE(controls.corner_button_hover);
    CHECK_FALSE(controls.UpdateCornerHover(10, 10));
}

TEST_CASE("A009: an npc starts with no queued balloon, whatever its storage held")
{
    alignas(Npc) unsigned char storage[sizeof(Npc)];
    std::memset(storage, 0xA5, sizeof storage);
    Npc* npc = new (storage) Npc(3, 17, 5, "Guard", 10, 12, 0);
    CHECK(npc->queued_balloon_count == 0);
    CHECK(npc->npc_id == 17);
    npc->~Npc();
}
