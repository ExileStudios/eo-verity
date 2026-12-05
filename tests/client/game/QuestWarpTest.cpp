// A043 warpClosesQuestDialog (client/adapt/QuestWarp.h), on each tree's own units (client_game_tests and
// client_game_tests_0329k), built with the legacy prelude as in the game. The server's warp accept ends the session
// token a quest dialog's answer must carry, and a stale answer closes the connection (BACKLOG 1.3.1 item 14: a player
// reading a dialog beside a warp is moved by the idle warp after 12 seconds, then clicks a link). The warp here is the
// server's MAP REQUEST for a warp on the map, as the idle warp beside the Limbo Sailor (map 34) sends, taken by the
// game's own MapController::AcceptPendingWarp; the socket is not active, so the accept goes nowhere.
#include <vcl.h>

#include "Animationprotector.h"
#include "Ctrl_dialog.h"
#include "Fixes.h"
#include "Gfxprotection.h"
#include "Mapprotection.h"
#include "Packetcontrols.h"
#include "Tmainform.h"

#include <doctest/doctest.h>

#include <cstring>
#include <new>
#include <string>

namespace {

constexpr int kLimboMap = 34;
constexpr int kWarpSession = 4321;
constexpr int kNextDialogSession = 777;

// Zero-filled storage for what the code under test only reads, as the game's heap left it (FixesTest03.cpp).
template <class T> T* Zeroed()
{
    void* raw = ::operator new(sizeof(T));
    std::memset(raw, 0, sizeof(T));
    return static_cast<T*>(raw);
}

struct WarpScope {
    TMainForm* form = nullptr;
    DialogController* dialog = nullptr;

    explicit WarpScope(bool fix)
    {
        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        form = new (raw) TMainForm(nullptr);
        MainForm = form;
        form->client = new TClientSocket(nullptr); // not active: a sent packet goes nowhere
        form->net_client = Zeroed<Client>();
        form->gfx = Zeroed<GfxController>(); // no dialog graphics made: Close frees none
        auto* map = Zeroed<MapController>();
        new (&map->map_data) AnsiString();
        form->map = map;
        auto* animation = Zeroed<AnimationController>();
        dialog = new DialogController();
        animation->dialog = dialog;
        form->animation = animation;
        VeritySetFixForTest(VerityFix::WarpClosesQuestDialog, fix);
    }

    // A quest dialog as PacketProcessor's OP_QUEST AC_DIALOG leaves it: shown, and its session id the client's.
    void OpenDialog(int session)
    {
        dialog->is_visible = true;
        form->net_client->SetSessionId(session);
    }

    // The server's MAP REQUEST for a warp on the map (type 1, the map, the session), taken at once.
    void WarpRequestedAndAccepted()
    {
        Client& client = *form->net_client;
        form->map->map_data =
            client.EncodeNumber(1, 1) + client.EncodeNumber(kLimboMap, 2) + client.EncodeNumber(kWarpSession, 2);
        form->map->AcceptPendingWarp();
    }
};

} // namespace

TEST_CASE("A043 warpClosesQuestDialog: off, a quest dialog open at a warp's accept stays open, as in the original")
{
    WarpScope scope(false);
    scope.OpenDialog(55);
    scope.WarpRequestedAndAccepted();
    CHECK(scope.form->map->warp_pending);
    CHECK(scope.form->map->warp_session_id == kWarpSession);
    CHECK(scope.dialog->is_visible); // its link would carry the token the accept ended
}

TEST_CASE("A043 warpClosesQuestDialog: on, the warp's accept closes the quest dialog open then")
{
    WarpScope scope(true);
    scope.OpenDialog(55);
    scope.WarpRequestedAndAccepted();
    CHECK(scope.form->map->warp_pending);
    CHECK(scope.form->map->warp_session_id == kWarpSession);
    CHECK_FALSE(scope.dialog->is_visible); // no link left to send a stale Quest Confirm
}

TEST_CASE("A043 warpClosesQuestDialog: on, a dialog the server sends after the accept stays open and answers")
{
    // A quest link whose action warps: the link's dialog is open when the warp is accepted and closes; the quest's
    // next dialog comes after the accept, with the new token, and must stay.
    WarpScope scope(true);
    scope.OpenDialog(55);
    scope.WarpRequestedAndAccepted();
    REQUIRE_FALSE(scope.dialog->is_visible);
    scope.OpenDialog(kNextDialogSession);
    // The accept's timeout (MapController::Animate, WarpTimeoutAction_AcceptWarp) takes the warp again: nothing is
    // left to accept, so nothing is sent and the new dialog stays.
    scope.form->map->AcceptPendingWarp();
    CHECK(scope.dialog->is_visible);
    CHECK(scope.form->net_client->session_id == kNextDialogSession); // its links answer with the new token
}

TEST_CASE("A043 warpClosesQuestDialog: on, a warp with no dialog open closes nothing and still accepts")
{
    WarpScope scope(true);
    scope.WarpRequestedAndAccepted();
    CHECK(scope.form->map->warp_pending);
    CHECK_FALSE(scope.dialog->is_visible);
}
