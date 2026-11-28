// Seamless reconnect, the game side (Reconnect.h).
//
// When the connection is lost in game and the server gave a resume token, the game shows its own message box (the
// original lost-connection box's title, a "reconnecting" text and no button) and a Resumer (Resume.h) tries new
// connections. When one is accepted, the client does what the original does after its lost-connection box, then what
// the player would do, on the original code paths, while the page keeps the last game frame (with the box) on screen:
//
// 1. InterfaceController::Logout (the box's OK): back to the main menu, the world cleared;
// 2. Play Game: the socket connects (taking over the resumed connection) and the init reply opens the login form;
// 3. the login with the account the server named and an empty password (the server's resume grant);
// 4. the character the server named, as a click on its slot;
// 5. the original welcome replies load the world as on any login.
//
// The player's chat (every tab's lines, the open tab, the private tabs) and the open panel live through it: Logout
// and the welcome replies work on a stand-in chat, and the kept one comes back with the game screen, so nothing shows
// a fresh login. The box goes when the game screen is back (Logout closes it). Anything else falls back to the
// original: a refused or timed-out resume shows the original lost-connection box in game, and a refusal while logging
// in again shows that reply's original message on the menu.
#include <vcl.h>
#pragma hdrstop

#include "Reconnect.h"

#include "Animationprotector.h"
#include "Ctrl_chat.h"
#include "Ctrl_game.h"
#include "Ctrl_interface.h"
#include "Ctrl_inventory.h"
#include "Ctrl_menu.h"
#include "Ctrl_skills.h"
#include "Ctrl_spells.h"
#include "Gfxprotection.h"
#include "Packetcontrols.h"
#include "Packetoperations.h"
#include "Register.h"
#include "Stringunit.h"
#include "Sys_edits.h"
#include "Sys_mouse.h"
#include "Sys_players.h"
#include "Tmainform.h"

#include <verity/host/Host.h>
#include <verity/net/Resume.h>
#include <verity/net/Transport.h>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

namespace {

namespace resume = verity::net::resume;

std::uint64_t ClockMs()
{
    return verity::host::Current().NowMs();
}

// How long the version check may take once the server has said ok (its grant lasts 10 s), and how long logging in
// again may take before the client gives up and shows the original message.
constexpr std::uint64_t kVersionWaitMs = 4000;
constexpr std::uint64_t kLoginAgainMs = 30000;
// The loading screen's wait counter one step before the original asks for the game data: 0.0.28 does at 50; 0.3.29K
// enters the game at 12 and, past it, says the server is busy at 150 (Animationprotector.cpp), so its skip stops at 11.
#if defined(VERITY_GAME_0329K)
constexpr int kLoadingStepsLeft = 11;
#else
constexpr int kLoadingStepsLeft = 49;
#endif
// The close code of a server that is shutting down for good (PROTOCOL-EXT.md, "Planned restarts").
constexpr int kCloseShutdown = 1001;
// The game's message box with no button (Gfx_game.cpp, DrawMessageBoxButtons: ADAPTATIONS A012), and its text under
// the original lost-connection box's title.
constexpr int kNoButtons = -1;
const char* const kReconnectingText = "Reconnecting to the game server, please wait a moment.";

enum class Phase { kIdle, kTrying, kLoggingIn, kFallingBack };

struct Reconnect {
    Phase phase = Phase::kIdle;
    std::unique_ptr<resume::Resumer> resumer;
    std::uint64_t ready_at = 0;
    std::uint64_t deadline = 0;
    std::string account;
    int character = 0;
    bool login_sent = false;
    bool select_sent = false;
    resume::Loaded loaded; // what the client had loaded when the connection was lost
    std::uint64_t window_ends = 0;
    std::uint64_t lost_at = 0;           // when the connection was lost (for the log's times)
    ChatController* kept_chat = nullptr; // the player's chat while a stand-in logs in again
    int kept_panel = GamePanel_Chat;     // the panel that was open
};

Reconnect& State()
{
    static Reconnect state;
    return state;
}

void Log(const std::string& text)
{
    std::printf("verity: reconnect: %s\n", text.c_str());
}

// The time since the connection was lost, for the log: " (at N ms)".
std::string Since(std::uint64_t lost_at)
{
    return " (at " + std::to_string(ClockMs() - lost_at) + " ms)";
}

// What the client has loaded, as the files on disk say: the values the WELCOME REQUEST reply is compared with.
resume::Loaded DescribeLoaded()
{
    resume::Loaded loaded;
    MainForm->item_values->ReadHeader();
    loaded.item = {MainForm->item_values->checksum_high, MainForm->item_values->checksum_low,
                   MainForm->item_values->record_count};
    MainForm->npc_values->ReadHeader();
    loaded.npc = {MainForm->npc_values->checksum_high, MainForm->npc_values->checksum_low,
                  MainForm->npc_values->record_count};
    MainForm->skill_values->ReadHeader();
    loaded.spell = {MainForm->skill_values->checksum_high, MainForm->skill_values->checksum_low,
                    MainForm->skill_values->record_count};
    MainForm->class_values->ReadHeader();
    loaded.klass = {MainForm->class_values->checksum_high, MainForm->class_values->checksum_low,
                    MainForm->class_values->record_count};
    const int map_id = static_cast<int>(MainForm->map->map_id);
    MainForm->map->ReadMapChecksum(map_id);
    loaded.map_id = map_id;
    loaded.map_checksum_high = MainForm->map->checksum_high;
    loaded.map_checksum_low = MainForm->map->checksum_low;
    loaded.map_file_size = MainForm->map->file_size;
    return loaded;
}

// The game's own box while the tries run, as the original shows its lost-connection box (HandleDisconnect).
void ShowReconnectingBox()
{
    MainForm->animation->game->ShowMessageBox(kNoButtons, ConfirmAction_None,
                                              MainForm->strings->GetDialogText(DialogText_LostConnectionExit, false),
                                              kReconnectingText);
    MainForm->edits->caret_enabled = false;
}

// Before Logout: the player's chat is kept aside and a stand-in takes its place for the login again.
void KeepUi(Reconnect& state)
{
    InterfaceController* ui = MainForm->animation->interface_controller;
    if (state.kept_chat)
        return;
    state.kept_chat = ui->chat;
    state.kept_panel = MainForm->animation->GetSubState();
    ui->chat = new ChatController();
}

// Back in game: the kept chat and panel return (the original's panel buttons, Sys_mouse.cpp), with the global chat
// asked for again when its tab was open. Not resumed: the stand-in stays, as the original's Logout left the chat.
void RestoreUi(Reconnect& state, bool resumed)
{
    if (!state.kept_chat)
        return;
    InterfaceController* ui = MainForm->animation->interface_controller;
    ChatController* kept = state.kept_chat;
    state.kept_chat = nullptr;
    if (!resumed) {
        delete kept;
        return;
    }
    delete ui->chat;
    ui->chat = kept;
    const bool global_open = kept->global_chat_open;
    kept->global_chat_open = false;
    kept->text_dirty = true;
    kept->scrollbar_dirty = true;
    AnimationController* animation = MainForm->animation;
    switch (state.kept_panel) {
    case GamePanel_Inventory:
        MainForm->gfx->LoadInventoryPanel();
        animation->SetSubState(GamePanel_Inventory);
        ui->inventory->MarkItemsDirty();
        ui->inventory->MarkHoverDirty();
        break;
    case GamePanel_Spells:
        MainForm->gfx->LoadSpellPanel();
        animation->SetSubState(GamePanel_Spells);
        ui->spells->MarkDirty();
        ui->spells->MarkSelectionDirty();
        break;
    case GamePanel_Skills:
        MainForm->gfx->LoadSkillPanel();
        animation->SetSubState(GamePanel_Skills);
        ui->skills->MarkDirty();
        ui->skills->MarkSelectionDirty();
        break;
    case GamePanel_News:
        // The welcome reply opened it again when there is news; else the chat.
        if (animation->GetSubState() == GamePanel_News)
            break;
        MainForm->gfx->LoadChatPanel();
        animation->SetSubState(GamePanel_Chat);
        break;
    default:
        MainForm->gfx->LoadChatPanel();
        animation->SetSubState(GamePanel_Chat);
        if (global_open)
            kept->SubscribeGlobalChat();
        break;
    }
    ui->Invalidate();
}

// The reconnect is over: the page shows the game's frames again.
void Finish(const std::string& outcome, bool resumed = false)
{
    Reconnect& state = State();
    RestoreUi(state, resumed);
    state.phase = Phase::kIdle;
    state.resumer.reset();
    resume::Session::Instance().SetReconnecting(false);
    resume::Session::Instance().SetHoldFrame(false);
    Log(outcome);
}

// No resume: the original lost-connection path, as if the connection had just been lost.
void FallBack(const std::string& reason)
{
    Reconnect& state = State();
    resume::Session::Instance().Forget();
    Finish("fell back (" + reason + ")");
    state.phase = Phase::kFallingBack;
    MainForm->net_client->HandleDisconnect();
    state.phase = Phase::kIdle;
}

// The server accepted the token on a new connection: back to the menu as the box's OK does, then Play Game.
void StartLoginAgain(Reconnect& state)
{
    Log("accepted after " + std::to_string(state.resumer->Attempts()) + " attempts, logging in again" +
        Since(state.lost_at));
    resume::Session::Instance().Offer(state.resumer->TakeConnection());
    state.account = state.resumer->Account();
    state.character = state.resumer->Character();
    state.resumer.reset();
    state.phase = Phase::kLoggingIn;
    state.login_sent = false;
    state.select_sent = false;
    state.deadline = ClockMs() + kLoginAgainMs;
    // The menu the client logs in through is not shown: the game frame with the box stays until the game is back.
    resume::Session::Instance().SetHoldFrame(true);
    // The end of HandleDisconnect, which the resume skipped.
    MainForm->net_client->is_initialized = false;
    MainForm->net_client->version_rejected = false;
    MainForm->net_client->is_banned = false;
    MainForm->animation->menu->connect_for_create_account = 0;
    MainForm->animation->menu->connect_for_login = false;
    if (MainForm->animation->GetScreenMode() == ScreenMode_Game) {
        KeepUi(state);
        MainForm->animation->interface_controller->Logout();
    }
    // Play Game with no session yet: connect, and the init reply opens the login form.
    MainForm->animation->menu->login_enabled = true;
    MainForm->client->Active = true;
    MainForm->animation->menu->connect_for_login = true;
    MainForm->animation->menu->connect_for_create_account = 0;
}

// A click on the slot of the character the server named (Sys_mouse.cpp, the character select's log-in buttons).
bool SelectCharacter(int character_id)
{
    for (int slot : {PlayerId_SlotFirst, PlayerId_SlotSecond, PlayerId_SlotThird}) {
        if (MainForm->players->GetDrawGroup(slot) || MainForm->players->GetCharacterId(slot) != character_id)
            continue;
        MainForm->registry->SetCharacterName(MainForm->players->GetName(slot));
        MainForm->animation->menu->is_form_open = false;
        MainForm->animation->menu->character_select_cooldown = CHARACTER_SELECT_COOLDOWN_TICKS;
        MainForm->animation->menu->SetMapNeeded(false);
        MainForm->animation->menu->SetItemFileNeeded(false);
        MainForm->animation->menu->SetClassFileNeeded(false);
        MainForm->animation->menu->SetReservedFileNeeded(false);
        MainForm->animation->menu->SetEnteringGame(false);
        MainForm->net_client->sender->SelectCharacter(character_id);
        return true;
    }
    return false;
}

void LogInAgain(Reconnect& state)
{
    AnimationController* animation = MainForm->animation;
    // A refusal on the way (the account is online, banned, the server is full ...) shows its original message on
    // the menu; a lost connection shows the original's menu message (HandleDisconnect, not resumed while this runs).
    if (animation->menu->is_message_open || !MainForm->client->Active || MainForm->net_client->is_banned ||
        MainForm->net_client->login_retry_pending) {
        resume::Session::Instance().Forget();
        Finish("logging in again was refused");
        return;
    }
    if (ClockMs() > state.deadline) {
        resume::Session::Instance().Forget();
        Finish("logging in again timed out");
        MainForm->client->Close();
        return;
    }
    if (!state.login_sent && MainForm->net_client->is_initialized) {
        MainForm->animation->menu->login_enabled = false;
        MainForm->net_client->sender->SendLogin(String(state.account.c_str()), "");
        state.login_sent = true;
        return;
    }
    if (state.login_sent && !state.select_sent && animation->GetScreenMode() == ScreenMode_Menu &&
        animation->GetSubState() == MenuScreen_CharacterSelect) {
        if (!SelectCharacter(state.character)) {
            resume::Session::Instance().Forget();
            Finish("the character is not on the account");
            MainForm->client->Close();
            return;
        }
        state.select_sent = true;
        Log("character selected" + Since(state.lost_at));
        return;
    }
    // The original's loading screen waits 50 of its 240 ms steps (about 12 s, with its tips) after the first welcome
    // reply before it asks for the game data (AnimationController::UpdateIntroAndDelays). Nobody sees this login: the
    // resume goes on at the next step.
    if (state.select_sent && animation->menu->is_loading_world && animation->reply_timeout >= 1 &&
        animation->reply_timeout < kLoadingStepsLeft) {
        animation->reply_timeout = kLoadingStepsLeft;
        Log("world reply in, the loading screen's wait skipped" + Since(state.lost_at));
    }
    if (state.select_sent && animation->GetScreenMode() == ScreenMode_Game)
        Finish("resumed" + Since(state.lost_at), true);
}

// Once per pass of the application loop (Session::RunPass).
void Tick()
{
    Reconnect& state = State();
    if (state.phase == Phase::kLoggingIn) {
        LogInAgain(state);
        return;
    }
    if (state.phase != Phase::kTrying)
        return;
    const std::uint64_t now = ClockMs();
    switch (state.resumer->Poll(now)) {
    case resume::Resumer::State::kTrying:
        return;
    case resume::Resumer::State::kFailed:
        FallBack(state.resumer->Reason());
        return;
    case resume::Resumer::State::kReady:
        break;
    }
    // A new client build is on the server: it may read the data differently, so the player starts it fresh.
    const resume::VersionCheck version = resume::GetVersionCheck();
    if (version == resume::VersionCheck::kChanged) {
        FallBack("a new client build");
        return;
    }
    if (version == resume::VersionCheck::kPending) {
        if (state.ready_at == 0)
            state.ready_at = now;
        if (now - state.ready_at < kVersionWaitMs)
            return;
    }
    StartLoginAgain(state);
}

} // namespace

namespace {

// Starts (or starts again) the tries with what was loaded when the game's connection was lost, while its window lasts.
void StartTrying(Reconnect& state, resume::Session& session)
{
    const std::uint64_t now = ClockMs();
    resume::Grant grant = session.GetGrant();
    grant.window_s = static_cast<int>((state.window_ends - now + 999) / 1000);
    const AnsiString host = MainForm->client->Address.Length() > 0 ? MainForm->client->Address : MainForm->client->Host;
    state.resumer =
        std::make_unique<resume::Resumer>([] { return verity::net::Transport::Create(); }, host.c_str(),
                                          MainForm->client->GetPort(), resume::PageBuildId(), grant, state.loaded, now);
    state.phase = Phase::kTrying;
    state.ready_at = 0;
}

// The resumed connection was lost while logging in again, with no refusal: the token is only replaced once the game
// is entered, so the tries start again from the menu (the server that took the resume may have been going away).
bool TryAgainAfterLoss(Reconnect& state, resume::Session& session)
{
    Client* client = MainForm->net_client;
    MenuController* menu = MainForm->animation->menu;
    if (menu->is_message_open || client->is_banned || client->account_reply_disconnect || client->login_retry_pending ||
        client->init_rejected || client->version_rejected || !session.HasToken() ||
        session.CloseCode() == kCloseShutdown || ClockMs() + 1000 >= state.window_ends)
        return false;
    // The original's menu path for a lost connection, without its message (HandleDisconnect, menu branch).
    menu->SetEnteringGame(false);
    if (menu->is_loading_world) {
        MainForm->gfx->FreeGameGraphics();
        MainForm->animation->StopReplyTimeout();
        menu->is_loading_world = false;
    }
    MainForm->edits->Clear();
    MainForm->gfx->LoadMainMenuScreen(false);
    MainForm->animation->SetSubState(MenuScreen_Main);
    client->is_initialized = false;
    menu->connect_for_login = false;
    menu->connect_for_create_account = 0;
    StartTrying(state, session);
    Log("the resumed connection was lost while logging in again (close " + std::to_string(session.CloseCode()) +
        "), trying again");
    return true;
}

} // namespace

bool VerityReconnectInstead()
{
    Reconnect& state = State();
    resume::Session& session = resume::Session::Instance();
    if (state.phase == Phase::kLoggingIn)
        return TryAgainAfterLoss(state, session);
    if (state.phase != Phase::kIdle || !session.HasToken() || MainForm->net_client->version_rejected ||
        MainForm->animation->GetScreenMode() != ScreenMode_Game || session.CloseCode() == kCloseShutdown)
        return false;
    state.loaded = DescribeLoaded();
    state.lost_at = ClockMs();
    state.window_ends = ClockMs() + static_cast<std::uint64_t>(session.GetGrant().window_s) * 1000;
    StartTrying(state, session);
    state.ready_at = 0;
    resume::StartVersionCheck();
    session.SetPassHook(Tick);
    session.SetReconnecting(true);
    ShowReconnectingBox();
    Log("connection lost (close " + std::to_string(session.CloseCode()) + "), trying to resume");
    return true;
}
