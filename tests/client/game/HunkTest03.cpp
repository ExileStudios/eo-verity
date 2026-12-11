// The 0.3.29K tree's own hunks that leave a value in an object (docs/client/ADAPTATIONS.md, "The 0.3.29K tree"), on
// K's units, built with the legacy prelude as in the game (client_game_tests_0329k).
#include <vcl.h>

#include "Ctrl_game.h"
#include "Ctrl_report.h"
#include "Register.h"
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

TEST_CASE("A048: the help window's three link lines are one array, each slot empty at the start")
{
    // The original declared one slot and two named ints after it, and wrote slots 1 and 2 through the array; the
    // three ints keep their places, so the links land where they did.
    static_assert(sizeof(ReportController::link_line_indices) == REPORT_MAX_LINKS * sizeof(int));
    ReportController report;
    for (int slot = 0; slot < REPORT_MAX_LINKS; slot++)
        CHECK(report.link_line_indices[slot] == -1);
    delete report.lines;
    delete report.line_values;
    delete report.unused_lines;
}

TEST_CASE("A049: the account name the registry is given is kept nowhere, as in the original")
{
    WinRegister registry;
    registry.SetAccountName("Vult");
    CHECK(registry.account_name == "");
}
