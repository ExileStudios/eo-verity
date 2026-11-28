#include <vcl.h>
#pragma hdrstop

#include "Tmainform.h"
#include "Ctrl_bank.h"
#include "Ctrl_barber.h"
#include "Ctrl_book.h"
#include "Ctrl_credits.h"
#include "Ctrl_dialog.h"
#include "Ctrl_game.h"
#include "Ctrl_guild.h"
#include "Ctrl_inn.h"
#include "Ctrl_interface.h"
#include "Ctrl_into.h"
#include "Ctrl_jukebox.h"
#include "Ctrl_law.h"
#include "Ctrl_memo.h"
#include "Ctrl_menu.h"
#include "Ctrl_musician.h"
#include "Ctrl_paperdoll.h"
#include "Ctrl_priest.h"
#include "Ctrl_quests.h"
#include "Ctrl_report.h"
#include "Ctrl_social.h"
#include "Ctrl_stats.h"
#include "Packetoperations.h"
#include "Ctrl_chest.h"
#include "Ctrl_learn.h"
#include "Ctrl_locker.h"
#include "Ctrl_msgboard.h"
#include "Ctrl_shop.h"
#include "Ctrl_trade.h"
#include "Ctrl_bossbars.h"
#include "Ctrl_popupelement.h"
#include <time.h>
#include "Ctrl_hotkeys.h"
#include "Ctrl_notification.h"
#include "Ctrl_crafter.h"
#include "Ctrl_visualdoc.h"
#include "Ctrl_captcha.h"

#pragma package(smart_init)

// Starts on the intro, or straight on the menu screen with show_intro, and makes every window controller.
AnimationController::AnimationController(char show_intro)
{
    if (!show_intro)
    {
        screen_mode = ScreenMode_Intro;
        sub_state = MenuScreen_Main;
        frame_counter = 0;
    }
    else
    {
        screen_mode = ScreenMode_Menu;
        sub_state = MenuScreen_Main;
        frame_counter = 54;
        Screen->Cursor = crDefault;
        if (MainForm->config->GetFullscreen())
            SetCursorPos(20, 20);
    }
    animating = true;
    account_progress = 0;
    reply_timeout = 0;
    server_reply_timeout = 120000;
    account_confirm_mode = 0;
    chat_delay = 0;
    chat_decay_ticks = 0;
    chat_message_count = 0;
    global_decay_ticks = 0;
    global_message_count = 0;
    chat_decay_check = IntToHex(chat_decay_ticks, 2);
    chat_count_check = IntToHex(chat_message_count, 2);
    object_click_delay = 0;
    tile_use_delay = 0;
    walk_block = 0;
    command_delay = 600;
    command_delay_length = 600;
    emote_delayed = false;
    refresh_delayed = false;
    sit_delayed = false;
    path_delayed = false;
    name_max_length = 12;
    intro = new IntroController();
    menu = new MenuController();
    credits = new CreditsController();
    interface_controller = new InterfaceController();
    game = new GameController();
    paperdoll = new PaperdollController();
    captcha = new CaptchaController();
    visual_doc = new VisualDocController();
    hotkeys = new HotkeysController();
    book = new BookController();
    trade = new TradeController();
    crafter = new CrafterController();
    shop = new ShopController();
    dialog = new DialogController();
    learn = new LearnController();
    priest = new PriestController();
    guild = new GuildController();
    memo = new MemoController();
    quests = new QuestController();
    report = new ReportController();
    law = new LawController();
    inn = new InnController();
    chest = new ChestController();
    bank = new BankController();
    jukebox = new JukeboxController();
    musician = new MusicianController();
    barber = new BarberController();
    locker = new LockerController();
    stat = new StatController();
    social = new SocialController();
    message_board = new MsgBoardController();
    popup = new PopupElement();
    boss_bars = new BossBars(410, 30);
    notification = new Notification(20, 20);
}

// Frees the intro, the menu, the credits and every window controller.
AnimationController::~AnimationController()
{
    delete intro;
    delete menu;
    delete credits;
    delete interface_controller;
    delete game;
    delete paperdoll;
    delete book;
    delete trade;
    delete bank;
    delete jukebox;
    delete barber;
    delete crafter;
    delete shop;
    delete dialog;
    delete guild;
    delete priest;
    delete musician;
    delete law;
    delete memo;
    delete report;
    delete chest;
    delete locker;
    delete stat;
    delete social;
    delete message_board;
    delete popup;
    delete boss_bars;
    delete notification;
}

void AnimationController::SetScreenMode(int new_screen_mode)
{
    screen_mode = new_screen_mode;
    SetFrameCounter(0);
}

void AnimationController::SetSubState(int new_sub_state)
{
    sub_state = new_sub_state;
}

void AnimationController::SetFrameCounter(int frame)
{
    frame_counter = frame;
}

int AnimationController::GetSubState()
{
    return sub_state;
}

int AnimationController::GetScreenMode()
{
    return screen_mode;
}

bool AnimationController::IsAnimating()
{
    return animating;
}

void AnimationController::StartObjectClickDelay()
{
    object_click_delay = 4;
}

bool AnimationController::IsObjectClickDelayed()
{
    bool delayed = false;
    if (object_click_delay > 0)
        delayed = true;
    return delayed;
}

// Blocks commands for the seconds, at 15 ticks a second.
void AnimationController::SetCommandDelay(int seconds)
{
    command_delay = 15 * seconds;
    command_delay_length = 15 * seconds;
}

void AnimationController::RestartCommandDelay()
{
    command_delay = command_delay_length;
}

bool AnimationController::IsCommandDelayed()
{
    bool delayed = false;
    if (command_delay > 0)
        delayed = true;
    return delayed;
}

void AnimationController::StartTileUseDelay()
{
    tile_use_delay = 14;
}

bool AnimationController::IsTileUseDelayed()
{
    bool delayed = false;
    if (tile_use_delay > 0)
        delayed = true;
    return delayed;
}

// Blocks walking for 14 ticks.
void AnimationController::BlockWalking()
{
    walk_block = 14;
}

bool AnimationController::IsWalkingBlocked()
{
    bool blocked = false;
    if (walk_block > 0)
        blocked = true;
    return blocked;
}

// Counts the action and chat delays down, lets the local and global chat counts decay, and scrolls the credits.
void AnimationController::UpdateTimers()
{
    CreditsController *credits_controller;
    int line_delay;
    if (object_click_delay > 0)
        object_click_delay--;
    if (command_delay > 0)
        command_delay--;
    if (tile_use_delay > 0)
        tile_use_delay--;
    if (walk_block > 0)
        walk_block--;
    if (chat_delay > 0)
        chat_delay--;
    // One chat message is forgiven each time the decay countdown runs out.
    if (chat_decay_ticks > 0)
    {
        chat_decay_ticks--;
        chat_decay_check = IntToHex(chat_decay_ticks, 2);
    }
    else
    {
        if (chat_message_count > 0)
        {
            chat_message_count--;
            chat_count_check = IntToHex(chat_message_count, 2);
        }
        chat_decay_ticks = 25;
        chat_decay_check = IntToHex(chat_decay_ticks, 2);
    }
    if (global_decay_ticks > 0)
        global_decay_ticks--;
    else
    {
        if (global_message_count > 0)
            global_message_count--;
        global_decay_ticks = 550;
    }
    // The credits: a new line each time its delay passes, each line one pixel higher a step.
    // A head line follows soonest and a title line waits longest.
    if (screen_mode == ScreenMode_Menu)
    {
        if (credits->is_running)
        {
            if (credits->is_running)
            {
                credits->tick_counter++;
                credits_controller = credits;
                if (credits_controller->credit_styles->Count > credits_controller->next_line_index)
                {
                    line_delay = 10;
                    if (credits->credit_styles->Strings[credits->next_line_index] == "h")
                        line_delay = 1;
                    if (credits->credit_styles->Strings[credits->next_line_index] == "t")
                        line_delay = 22;
                    if (line_delay <= credits->tick_counter)
                    {
                        credits->tick_counter = 0;
                        credits->shown_lines->Add(credits->credit_texts->Strings[credits->next_line_index]);
                        credits->shown_styles->Add(credits->credit_styles->Strings[credits->next_line_index]);
                        credits->shown_y->Add(IntToStr(credits->start_y));
                        credits->next_line_index++;
                    }
                }
                else if (credits->start_y - credits->top_y + 10 <= 3 * credits->tick_counter)
                {
                    MainForm->gfx->LoadMainMenuScreen(true);
                    credits->is_running = false;
                }
            }
            for (int i = 0; i < credits->shown_lines->Count; i++)
                credits->shown_y->Strings[i] = StrToInt(credits->shown_y->Strings[i]) - 3;
            if (credits->shown_lines->Count >= 1)
            {
                if (StrToInt(credits->shown_y->Strings[0]) <= credits->top_y)
                {
                    credits->shown_lines->Delete(0);
                    credits->shown_styles->Delete(0);
                    credits->shown_y->Delete(0);
                }
            }
        }
    }
}

// Sets how long to wait for a server reply, 10 to 600 seconds.
void AnimationController::SetServerReplyTimeout(short seconds)
{
    if (seconds < 10)
        seconds = 10;
    if (seconds > 600)
        seconds = 600;
    server_reply_timeout = 1000 * seconds;
}

void AnimationController::SetAccountConfirmMode(char confirm)
{
    account_confirm_mode = confirm;
}

char AnimationController::IsAccountConfirmMode()
{
    return account_confirm_mode;
}

int AnimationController::GetReplyTimeout()
{
    return server_reply_timeout;
}

int AnimationController::GetAccountProgress()
{
    return reply_progress;
}

void AnimationController::StartChatDelay()
{
    chat_delay = 5;
}

// Counts a chat message toward the flood limit, at most 6.
void AnimationController::RecordChatMessage()
{
    chat_message_count++;
    if (chat_message_count >= 7)
        chat_message_count = MAX_RECENT_CHAT_MESSAGES;
    chat_count_check = IntToHex(chat_message_count, 2);
}

// Counts a global message; the third before a decay jumps the count, so the wait is longer than one decay.
void AnimationController::RecordGlobalMessage()
{
    global_message_count++;
    if (global_message_count >= 3)
        global_message_count = 4;
}

bool AnimationController::CanSendChat()
{
    bool allowed = false;
    if (chat_delay <= 0)
        allowed = true;
    return allowed;
}

// Whether chat may be sent now; when not, the status bar says so.
bool AnimationController::IsChatAllowed()
{
    bool allowed = false;
    if (chat_message_count < MAX_RECENT_CHAT_MESSAGES)
        allowed = true;
    else
        MainForm->animation->interface_controller->ShowStatusMessage(StatusCategory_Warning,
            MainForm->strings->GetText(GameText_WaitMinuteBeforeTalking));
    return allowed;
}

// Whether a global message may be sent now; when not, the status bar says so.
bool AnimationController::IsGlobalMessageAllowed()
{
    bool allowed = false;
    if (global_message_count < MAX_RECENT_GLOBAL_MESSAGES)
        allowed = true;
    else
        MainForm->animation->interface_controller->ShowStatusMessage(StatusCategory_Warning,
            MainForm->strings->GetText(GameText_WaitMinuteBeforeUsing));
    return allowed;
}

// Closes the topmost open box or window, one per call: the message, input and amount boxes before the panels,
// and the player menu last.
void AnimationController::CloseTopWindow()
{
    // Only the top one closes: the boxes first, then the windows, then the player menu.
    if (game->message_visible)
    {
        game->message_visible = false;
        MainForm->edits->caret_enabled = true;
        MainForm->redraw_needed = true;
        return;
    }
    if (game->large_box_visible)
    {
        game->large_box_visible = false;
        MainForm->edits->caret_enabled = true;
        MainForm->redraw_needed = true;
        return;
    }
    if (game->input_box_visible)
    {
        game->CloseInputBox();
        return;
    }
    if (game->form_visible)
    {
        game->CloseInputForm();
        return;
    }
    if (social->is_open)
    {
        social->CloseWindow();
        return;
    }
    if (message_board->is_visible)
    {
        message_board->Close();
        return;
    }
    if (game->amount_box_visible)
    {
        game->amount_box_visible = false;
        MainForm->edits->RemoveEdit(EditId_Amount);
        MainForm->edits->FocusEdit(EditId_Chat);
        MainForm->edits->caret_enabled = true;
        MainForm->redraw_needed = true;
        return;
    }
    if (visual_doc->is_visible)
    {
        visual_doc->Close();
        return;
    }
    if (hotkeys->is_visible)
    {
        hotkeys->Close();
        return;
    }
    if (paperdoll->is_visible)
    {
        paperdoll->Close();
        return;
    }
    if (book->is_visible)
    {
        book->Close();
        return;
    }
    if (bank->is_visible)
    {
        bank->Close();
        return;
    }
    if (musician->is_visible)
    {
        musician->Close();
        return;
    }
    if (jukebox->is_visible)
    {
        jukebox->Close();
        return;
    }
    if (learn->is_visible)
    {
        learn->Close();
        return;
    }
    if (crafter->is_visible)
    {
        crafter->Close();
        return;
    }
    if (shop->is_visible)
    {
        shop->Close();
        return;
    }
    if (locker->is_visible)
    {
        locker->Close();
        return;
    }
    if (law->is_visible)
    {
        law->Close();
        return;
    }
    if (inn->is_visible)
    {
        inn->Close();
        return;
    }
    if (guild->is_visible)
    {
        guild->Close();
        return;
    }
    if (report->is_visible)
    {
        report->Close();
        return;
    }
    if (dialog->is_visible)
    {
        dialog->Close();
        return;
    }
    if (memo->is_visible)
    {
        memo->Close();
        return;
    }
    if (chest->is_visible)
    {
        chest->Close();
        return;
    }
    if (barber->is_visible)
    {
        barber->Close();
        return;
    }
    if (stat->is_visible)
    {
        stat->Close();
        return;
    }
    if (quests->is_visible)
    {
        quests->Close();
        return;
    }
    if (game->player_menu_visible)
        game->ClosePlayerMenu();
}

void AnimationController::StartAccountProgress()
{
    reply_wait_start = clock();
    account_progress = 1;
}

void AnimationController::StopAccountProgress()
{
    menu->activation_step = 0;
    menu->recover_step = 0;
    account_progress = 0;
}

void AnimationController::StartReplyTimeout()
{
    reply_timeout = 1;
}

void AnimationController::StopReplyTimeout()
{
    reply_timeout = 0;
}

void AnimationController::StartEmoteDelay(int ticks)
{
    emote_delayed = true;
    emote_delay = ticks;
}

bool AnimationController::IsEmoteDelayed()
{
    return emote_delayed;
}

void AnimationController::StartRefreshDelay(int ticks)
{
    refresh_delayed = true;
    refresh_delay = ticks;
}

bool AnimationController::IsSitDelayed()
{
    return sit_delayed;
}

void AnimationController::StartSitDelay(int ticks)
{
    sit_delayed = true;
    sit_delay = ticks;
}

bool AnimationController::IsPathDelayed()
{
    return path_delayed;
}

void AnimationController::StartPathDelay(int ticks)
{
    path_delayed = true;
    path_delay = ticks;
}

bool AnimationController::IsRefreshDelayed()
{
    return refresh_delayed;
}

// One step of the short delays, the loading spinner, the world reply wait, the account creation wait, the
// character select cooldown and the intro.
void AnimationController::UpdateIntroAndDelays()
{
    double waited;
    if (emote_delayed)
    {
        emote_delay--;
        if (emote_delay <= 0)
            emote_delayed = false;
    }
    if (refresh_delayed)
    {
        refresh_delay--;
        if (refresh_delay <= 0)
            refresh_delayed = false;
    }
    if (sit_delayed)
    {
        sit_delay--;
        if (sit_delay <= 0)
            sit_delayed = false;
    }
    if (path_delayed)
    {
        path_delay--;
        if (path_delay <= 0)
            path_delayed = false;
    }
    if (animating)
        frame_counter++;
    if (MainForm->animation->menu->is_loading_world)
    {
        MainForm->animation->menu->loading_frame++;
        if (MainForm->animation->menu->loading_frame >= 8)
            MainForm->animation->menu->loading_frame = 0;
    }
    // While the world loads, the game is entered on the twelfth pass.
    if (reply_timeout >= 1 && menu->is_loading_world)
    {
        reply_timeout++;
        if (reply_timeout == 12)
        {
            menu->SetEnteringGame(true);
            menu->StartRequestDelay();
            reply_timeout = 0;
        }
        if (reply_timeout == 150)
        {
            MainForm->gfx->FreeGameGraphics();
            MainForm->edits->caret_enabled = false;
            MainForm->animation->menu->ShowMessageBox(MessageBoxKind_Plain,
                MainForm->strings->GetDialogText(DialogText_ServerBusy, false),
                MainForm->strings->GetDialogText(DialogText_ServerBusy, true));
            menu->is_loading_world = false;
            reply_timeout = 0;
        }
    }
    // The account is sent once the message box has stayed up long enough.
    // Closing the box first cancels it.
    if (account_progress >= 1)
    {
        if (!menu->is_message_open)
        {
            MainForm->edits->caret_enabled = true;
            MainForm->animation->menu->create_account_enabled = true;
            account_progress = 0;
        }
        else
        {
            waited = clock() - reply_wait_start;
            reply_progress = waited / GetReplyTimeout() * 256.0;
            if (GetReplyTimeout() <= waited)
            {
                reply_progress = 256;
                if (!account_confirm_mode)
                {
                    MainForm->net_client->sender->SendAccountCreateWithoutCode(account_name, account_password,
                        account_detail_a, account_detail_b, account_email);
                    account_name = "";
                    account_password = "";
                    account_detail_a = "";
                    account_detail_b = "";
                    account_email = "";
                    menu->is_message_open = false;
                }
                else
                    MainForm->net_client->sender->RequestSignupCode(account_name, account_email);
                account_progress = 0;
            }
        }
    }
    if (screen_mode == ScreenMode_Menu && sub_state == MenuScreen_CharacterSelect)
    {
        if (menu->character_select_cooldown > 0)
            menu->character_select_cooldown--;
    }
    // The intro: the logo and its sound, then the menu music and the menu screen.
    if (screen_mode == ScreenMode_Intro)
    {
        if (frame_counter == 1 || frame_counter == 2)
            intro->clear_screen_pending = true;
        if (frame_counter == 3)
        {
            MainForm->sfx->PlaySfx(SfxSound_Intro);
            intro->logo_redraw_pending = true;
            intro->logo_sound_played = true;
        }
        if (frame_counter >= 13 && frame_counter <= 15)
        {
            intro->logo_redraw_pending = false;
            intro->logo_sound_played = false;
            intro->is_animating = false;
            intro->clear_screen_pending = true;
        }
        if (frame_counter == 19)
        {
            MainForm->sfx->QueueMusic(Music_TitleTheme);
            Screen->Cursor = crDefault;
            if (MainForm->config->GetFullscreen() && Application->Active)
                SetCursorPos(20, 20);
            screen_mode = ScreenMode_Menu;
            sub_state = MenuScreen_Main;
            menu->intro_finished = true;
            MainForm->gfx->FreeIntroGraphics();
        }
    }
}
