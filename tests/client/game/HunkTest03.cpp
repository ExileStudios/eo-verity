// The 0.3.29K tree's own hunks that leave a value in an object (docs/client/ADAPTATIONS.md, "The 0.3.29K tree"), on
// K's units, built with the legacy prelude as in the game (client_game_tests_0329k).
#include <vcl.h>

#include "Ctrl_game.h"
#include "Sys_players.h"

#include <doctest/doctest.h>

#include <cstring>
#include <new>

TEST_CASE("A029: the player menu names no player until one is opened, whatever its storage held")
{
    // Alt+P asks for the paperdoll of player_menu_target_id (Sys_keyboard.cpp); before a menu was opened it sent
    // the heap's bytes. Now it is the value ClosePlayerMenu gives it (PlayerId_None).
    alignas(GameController) unsigned char storage[sizeof(GameController)];
    std::memset(storage, 0xA5, sizeof storage);
    GameController* game = new (storage) GameController();
    CHECK(game->player_menu_target_id == PlayerId_None);
    CHECK_FALSE(game->player_menu_visible);
    game->~GameController();
}
