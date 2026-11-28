#include <vcl.h>
#pragma hdrstop

#include "Ctrl_interface.h"
#include "Tmainform.h"
#include "Ctrl_chat.h"
#include "Ctrl_gamebars.h"
#include "Ctrl_help.h"
#include "Ctrl_news.h"
#include "Ctrl_playerlist.h"
#include "Ctrl_settings.h"
#include "Ctrl_status.h"
#include "Ctrl_bank.h"
#include "Ctrl_barber.h"
#include "Ctrl_book.h"
#include "Ctrl_dialog.h"
#include "Ctrl_game.h"
#include "Ctrl_guild.h"
#include "Ctrl_inn.h"
#include "Gfx_interface.h"
#include "Ctrl_jukebox.h"
#include "Ctrl_law.h"
#include "Ctrl_memo.h"
#include "Ctrl_menu.h"
#include "Ctrl_paperdoll.h"
#include "Ctrl_report.h"
#include "Ctrl_social.h"
#include <stdlib.h>
#include "Ctrl_chest.h"
#include "Ctrl_group.h"
#include "Ctrl_inventory.h"
#include "Ctrl_learn.h"
#include "Ctrl_msgboard.h"
#include "Ctrl_shop.h"
#include "Ctrl_skills.h"
#include "Ctrl_spells.h"
#include "Ctrl_trade.h"
#include "Gfx_mapblends.h"
#include "Gfx_mapicons.h"
#include "Gfx_mapitems.h"
#include "Gfx_mapmasks.h"
#include "Gfx_mapobjects.h"
#include "Gfx_maptiles.h"
#include "Gfx_maptops.h"
#include "Gfx_mapwalls.h"
#include "Pathfinder.h"
#include "Ctrl_hotkeys.h"
#include "Gfx_mapnpcs.h"
#include "Ctrl_crafter.h"
#include "Ctrl_visualdoc.h"
#include "Ctrl_captcha.h"

#pragma package(smart_init)

// Creates the controller of each panel; the warning for a big gold drop starts armed.
InterfaceController::InterfaceController()
{
    inventory_button_hover = false;
    minimap_button_hover = false;
    spells_button_hover = false;
    skills_button_hover = false;
    chat_button_hover = false;
    status_button_hover = false;
    players_button_hover = false;
    group_button_hover = false;
    third_right_button_hover = false;
    settings_button_hover = false;
    help_button_hover = false;
    friends_button_hover = false;
    ignore_button_hover = false;
    is_invalidated = false;
    corner_button_hover = false;
    unused_flag = false;
    second_unused_flag = false;
    status_message = "";
    status_message_state = 0;
    status_message_timer = 0;
    full_redraw_pending = false;
    button_hover_dirty = false;
    corner_hover_dirty = false;
    screenshot_cooldown = 0;
    player_list_cooldown = 0;
    trade_requester_id = 0;
    status_message_hold = 0;
    player_list_button_ready = true;
    timed_text_visible = false;
    chat = new ChatController();
    status = new StatusController();
    player_list = new PlayerlistController();
    group = new GroupController();
    settings = new SettingsController();
    news = new NewslistController();
    help = new HelpController();
    inventory = new InventoryController();
    spells = new SpellController();
    skills = new SkillController();
    game_bars = new GameBars();
    is_shaking = false;
    shake_offset = 0;
    gold_drop_warning_pending = true;
    welcome_notice_pending = false;
}

// Back to the main menu: closes the connection, stops the music, frees the game graphics, empties the lists and
// puts every window back.
void InterfaceController::Logout()
{
    MainForm->gfx->interface_graphics->minimap_visible = 0;
    MainForm->map->path_finder->CancelPath();
    MainForm->sfx->StopMusic();
    MainForm->sfx->FadeOutAmbientSound();
    MainForm->gfx->CreateMenuGraphics();
    MainForm->gfx->FreeHoverLabel();
    MainForm->gfx->FreeGameGraphics();
    MainForm->gfx->FreeTradeGraphics();
    MainForm->gfx->FreeCrafterGraphics();
    MainForm->gfx->FreeShopGraphics();
    MainForm->gfx->FreeBankGraphics();
    MainForm->gfx->FreeBarberGraphics();
    MainForm->gfx->FreeChestGraphics();
    MainForm->gfx->FreeSocialGraphics();
    MainForm->gfx->LoadMenuGraphics(MainForm->config->GetSkipSoftpad());
    MainForm->gfx->LoadMainMenuScreen(true);
    // The connection closes, and everything of the game is cleared and freed.
    if (MainForm->client->Active)
        ((TAbstractSocket *)MainForm->client)->Close();
    MainForm->animation->menu->is_loading_world = false;
    MainForm->edits->Clear();
    MainForm->players->Clear();
    MainForm->effects->Clear();
    MainForm->map_items->ClearAll();
    MainForm->npcs->Clear();
    MainForm->animation->interface_controller->chat->ResetChat();
    MainForm->animation->interface_controller->group->Clear();
    MainForm->animation->interface_controller->inventory->Clear();
    MainForm->animation->interface_controller->skills->Reset();
    MainForm->animation->interface_controller->spells->Reset();
    MainForm->gfx->objects->ReleaseGraphics();
    MainForm->gfx->masks->ReleaseGraphics();
    MainForm->gfx->walls->ReleaseGraphics();
    MainForm->gfx->tiles->ReleaseGraphics();
    MainForm->gfx->tops->ReleaseGraphics();
    MainForm->gfx->blends->ReleaseGraphics();
    MainForm->gfx->items->ReleaseGraphics();
    MainForm->gfx->items->ReleaseSubItemGraphics();
    MainForm->gfx->npc_cache->ReleaseGraphics();
    MainForm->animation->paperdoll->equipped_head = -1;
    MainForm->animation->paperdoll->equipped_necklace = -1;
    MainForm->animation->paperdoll->equipped_armor = -1;
    MainForm->animation->paperdoll->equipped_weapon = -1;
    MainForm->animation->paperdoll->equipped_shield = -1;
    MainForm->animation->paperdoll->equipped_belt = -1;
    MainForm->animation->paperdoll->equipped_gloves = -1;
    MainForm->animation->paperdoll->equipped_boots = -1;
    MainForm->animation->paperdoll->equipped_ring1 = -1;
    MainForm->animation->paperdoll->equipped_ring2 = -1;
    MainForm->animation->paperdoll->equipped_armlet1 = -1;
    MainForm->animation->paperdoll->equipped_armlet2 = -1;
    MainForm->animation->paperdoll->equipped_bracer1 = -1;
    MainForm->animation->paperdoll->equipped_bracer2 = -1;
    MainForm->animation->paperdoll->equipped_accessory = -1;
    MainForm->animation->interface_controller->status->skip_next_exp_gain = true;
    MainForm->animation->interface_controller->status->total_exp_gained = 0;
    MainForm->animation->interface_controller->status->last_exp_gain = 0;
    MainForm->animation->interface_controller->status->best_exp_gain = 0;
    MainForm->animation->menu->is_message_open = false;
    MainForm->animation->menu->is_form_open = false;
    MainForm->animation->game->message_visible = false;
    MainForm->animation->game->large_box_visible = false;
    MainForm->animation->game->input_box_visible = false;
    MainForm->animation->game->form_visible = false;
    MainForm->animation->game->amount_box_visible = false;
    MainForm->animation->bank->is_visible = false;
    MainForm->animation->jukebox->is_visible = false;
    MainForm->animation->barber->is_visible = false;
    MainForm->animation->crafter->is_visible = false;
    MainForm->animation->shop->is_visible = false;
    MainForm->animation->guild->is_visible = false;
    MainForm->animation->memo->is_visible = false;
    MainForm->animation->report->is_visible = false;
    MainForm->animation->law->is_visible = false;
    MainForm->animation->inn->is_visible = false;
    MainForm->animation->learn->is_visible = false;
    MainForm->animation->trade->is_visible = false;
    MainForm->animation->chest->is_visible = false;
    MainForm->animation->captcha->is_visible = false;
    MainForm->animation->visual_doc->is_visible = false;
    MainForm->animation->hotkeys->is_visible = false;
    MainForm->animation->paperdoll->is_visible = false;
    MainForm->animation->book->is_visible = false;
    MainForm->animation->social->is_open = false;
    MainForm->animation->message_board->is_visible = false;
    MainForm->animation->dialog->is_visible = false;
    MainForm->animation->paperdoll->window_x = 120;
    MainForm->animation->paperdoll->window_y = 16;
    MainForm->animation->book->window_x = 120;
    MainForm->animation->book->window_y = 16;
    MainForm->animation->hotkeys->window_x = 97;
    MainForm->animation->hotkeys->window_y = 135;
    MainForm->animation->menu->message_x = DEFAULT_MESSAGE_BOX_X;
    MainForm->animation->menu->message_y = DEFAULT_MESSAGE_BOX_Y;
    MainForm->animation->menu->form_x = 100;
    MainForm->animation->menu->form_y = 112;
    MainForm->animation->game->message_x = 170;
    MainForm->animation->game->message_y = 100;
    MainForm->animation->game->large_box_x = 170;
    MainForm->animation->game->large_box_y = 68;
    MainForm->animation->game->input_box_x = 175;
    MainForm->animation->game->input_box_y = 95;
    MainForm->animation->game->amount_box_x = 190;
    MainForm->animation->game->amount_box_y = 70;
    MainForm->animation->shop->window_x = 49;
    MainForm->animation->shop->window_y = 13;
    MainForm->animation->chest->window_x = 35;
    MainForm->animation->chest->window_y = 23;
    MainForm->animation->trade->window_x = 49;
    MainForm->animation->trade->window_y = 13;
    MainForm->animation->barber->window_x = 107;
    MainForm->animation->barber->window_y = 53;
    MainForm->animation->social->window_x = 333;
    MainForm->animation->social->window_y = 13;
    MainForm->animation->message_board->window_x = 79;
    MainForm->animation->message_board->window_y = 16;
    MainForm->animation->dialog->window_x = 49;
    MainForm->animation->dialog->window_y = 115;
    MainForm->animation->game->SetGhostWalk(false);
    MainForm->animation->SetScreenMode(ScreenMode_Menu);
    MainForm->animation->SetSubState(MenuScreen_Main);
    MainForm->edits->caret_enabled = true;
    MainForm->animation->social->SaveIgnoreList();
    MainForm->animation->social->SaveFriendList();
}

InterfaceController::~InterfaceController()
{
}

// Marks the open panel for a redraw.
void InterfaceController::InvalidateActivePanel()
{
    if (MainForm->animation->GetSubState() == GamePanel_Status)
        MainForm->animation->interface_controller->status->MarkDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Chat)
        MainForm->animation->interface_controller->chat->Invalidate();
    if (MainForm->animation->GetSubState() == GamePanel_Playerlist)
        MainForm->animation->interface_controller->player_list->MarkListDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Spells)
        MainForm->animation->interface_controller->spells->MarkDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Skills)
        MainForm->animation->interface_controller->skills->MarkDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Inventory)
        MainForm->animation->interface_controller->inventory->MarkItemsDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Group)
        MainForm->animation->interface_controller->group->MarkListDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Settings)
        MainForm->animation->interface_controller->settings->MarkDirty();
    if (MainForm->animation->GetSubState() == GamePanel_News)
        MainForm->animation->interface_controller->news->MarkTextDirty();
    if (MainForm->animation->GetSubState() == GamePanel_Help)
        MainForm->animation->interface_controller->help->MarkTextDirty();
}

void InterfaceController::RequestFullRedraw(unsigned char countdown)
{
    full_redraw_pending = true;
    full_redraw_countdown = countdown;
}

void InterfaceController::Invalidate()
{
    is_invalidated = true;
}

void InterfaceController::OnMouseMove(int mouse_x, int mouse_y)
{
    UpdateButtonHover(mouse_x, mouse_y);
    UpdateCornerHover(mouse_x, mouse_y);
}

// Lights the corner button while the mouse is on it and puts its tip on the status line.
void InterfaceController::UpdateCornerHover(int mouse_x, int mouse_y)
{
    bool result = false;
    if (mouse_x >= 594 && mouse_x <= 623)
    {
        if (mouse_y > 332 && mouse_y < 350)
        {
            if (!corner_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_ExitGameAndGo));
                corner_button_hover = true;
                result = true;
            }
        }
        else if (corner_button_hover)
        {
            corner_button_hover = false;
            result = true;
        }
    }
    else if (corner_button_hover)
    {
        corner_button_hover = false;
        result = true;
    }
    if (result)
        corner_hover_dirty = true;
}

// Lights the panel button under the mouse and puts its tip on the status line.
void InterfaceController::UpdateButtonHover(int mouse_x, int mouse_y)
{
    bool result = false;
    // The left column of panel buttons, then the right one; each shows its name in the status line.
    if (mouse_x >= 62 && mouse_x <= 98)
    {
        if (mouse_y >= 330 && mouse_y <= 348)
        {
            if (!inventory_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_LookAtMap));
                inventory_button_hover = true;
                result = true;
            }
        }
        else if (inventory_button_hover)
        {
            inventory_button_hover = false;
            result = true;
        }
        if (mouse_y >= 350 && mouse_y <= 368)
        {
            if (!minimap_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_SeeInventory));
                minimap_button_hover = true;
                result = true;
            }
        }
        else if (minimap_button_hover)
        {
            minimap_button_hover = false;
            result = true;
        }
        if (mouse_y >= 370 && mouse_y <= 388)
        {
            if (!spells_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_ActiveSkills));
                spells_button_hover = true;
                result = true;
            }
        }
        else if (spells_button_hover)
        {
            spells_button_hover = false;
            result = true;
        }
        if (mouse_y >= 390 && mouse_y <= 408)
        {
            if (!skills_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_PassiveSkills));
                skills_button_hover = true;
                result = true;
            }
        }
        else if (skills_button_hover)
        {
            skills_button_hover = false;
            result = true;
        }
        if (mouse_y >= 410 && mouse_y <= 428)
        {
            if (!chat_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_TalkWithOtherPeople));
                chat_button_hover = true;
                result = true;
            }
        }
        else if (chat_button_hover)
        {
            chat_button_hover = false;
            result = true;
        }
        if (mouse_y >= 430 && mouse_y <= 448)
        {
            if (!status_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_CharacterStatus));
                status_button_hover = true;
                result = true;
            }
        }
        else if (status_button_hover)
        {
            status_button_hover = false;
            result = true;
        }
    }
    else if (inventory_button_hover || minimap_button_hover || spells_button_hover || skills_button_hover ||
        chat_button_hover || status_button_hover)
    {
        inventory_button_hover = false;
        result = true;
        minimap_button_hover = false;
        spells_button_hover = false;
        skills_button_hover = false;
        chat_button_hover = false;
        status_button_hover = false;
    }
    if (mouse_x >= 590 && mouse_x <= 633)
    {
        if (mouse_y >= 350 && mouse_y <= 368)
        {
            if (!players_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_ClickHereToShow));
                players_button_hover = true;
                result = true;
            }
        }
        else if (players_button_hover)
        {
            players_button_hover = false;
            result = true;
        }
        if (mouse_y >= 370 && mouse_y <= 388)
        {
            if (!group_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_KeyboardMacroAndHotkeys));
                group_button_hover = true;
                result = true;
            }
        }
        else if (group_button_hover)
        {
            group_button_hover = false;
            result = true;
        }
        if (mouse_y >= 390 && mouse_y <= 408)
        {
            if (!third_right_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_WhoIsOnline));
                third_right_button_hover = true;
                result = true;
            }
        }
        else if (third_right_button_hover)
        {
            third_right_button_hover = false;
            result = true;
        }
        if (mouse_y >= 410 && mouse_y <= 428)
        {
            if (!settings_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_GroupWithOtherPeople));
                settings_button_hover = true;
                result = true;
            }
        }
        else if (settings_button_hover)
        {
            settings_button_hover = false;
            result = true;
        }
        if (mouse_y >= 430 && mouse_y <= 448)
        {
            if (!help_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_GameSettingsAndOptions));
                help_button_hover = true;
                result = true;
            }
        }
        else if (help_button_hover)
        {
            help_button_hover = false;
            result = true;
        }
        if (mouse_y >= 310 && mouse_y <= 330 && mouse_x >= 598 && mouse_x <= 615)
        {
            if (!friends_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_FriendList));
                friends_button_hover = true;
                result = true;
            }
        }
        else if (friends_button_hover)
        {
            friends_button_hover = false;
            result = true;
        }
        if (mouse_y >= 310 && mouse_y <= 330 && mouse_x >= 616 && mouse_x <= 633)
        {
            if (!ignore_button_hover)
            {
                ShowStatusMessage(StatusCategory_Button, MainForm->strings->GetText(GameText_IgnoreList));
                ignore_button_hover = true;
                result = true;
            }
        }
        else if (ignore_button_hover)
        {
            ignore_button_hover = false;
            result = true;
        }
    }
    else if (players_button_hover || group_button_hover || third_right_button_hover || settings_button_hover ||
        help_button_hover || friends_button_hover || ignore_button_hover)
    {
        players_button_hover = false;
        group_button_hover = false;
        third_right_button_hover = false;
        settings_button_hover = false;
        help_button_hover = false;
        friends_button_hover = false;
        ignore_button_hover = false;
        result = true;
    }
    if (result)
        button_hover_dirty = true;
}

bool InterfaceController::TakeInvalidated()
{
    bool was_invalidated = false;
    if (is_invalidated)
    {
        is_invalidated = false;
        was_invalidated = true;
    }
    return was_invalidated;
}

// True for the next four calls after RequestFullRedraw.
bool InterfaceController::IsFullRedrawPending()
{
    bool is_pending = false;
    if (full_redraw_pending)
    {
        is_pending = true;
        if (full_redraw_countdown > 0)
            full_redraw_countdown--;
        else
            full_redraw_pending = false;
    }
    return is_pending;
}

void InterfaceController::ClearFullRedraw()
{
    full_redraw_pending = false;
    full_redraw_countdown = 0;
}

bool InterfaceController::TakeButtonHoverDirty()
{
    bool was_dirty = false;
    if (button_hover_dirty)
    {
        button_hover_dirty = false;
        was_dirty = true;
    }
    return was_dirty;
}

bool InterfaceController::TakeCornerHoverDirty()
{
    bool was_dirty = false;
    if (corner_hover_dirty)
    {
        corner_hover_dirty = false;
        was_dirty = true;
    }
    return was_dirty;
}

void InterfaceController::HoldStatusMessages()
{
    status_message_hold = 2;
}

// Shows the text on the status line for 10 ticks, after its category's name in brackets; nothing while a message is
// held.
void InterfaceController::ShowStatusMessage(int category, String text)
{
    if (status_message_hold > 0)
        return;
    status_message = text;
    String open_bracket = "[ ";
    String close_bracket = " ] ";
    // The category puts its name in brackets before the text.
    if (category == StatusCategory_Button)
        status_message = open_bracket + MainForm->strings->GetText(GameText_Button) + close_bracket + status_message;
    if (category == StatusCategory_Action)
        status_message = open_bracket + MainForm->strings->GetText(GameText_Action) + close_bracket + status_message;
    if (category == StatusCategory_Warning)
        status_message = open_bracket + MainForm->strings->GetText(GameText_Warning) + close_bracket + status_message;
    if (category == StatusCategory_Information)
        status_message =
            open_bracket + MainForm->strings->GetText(GameText_Information) + close_bracket + status_message;
    if (category == StatusCategory_Item)
        status_message = open_bracket + MainForm->strings->GetText(GameText_Item) + close_bracket + status_message;
    if (category == StatusCategory_Spell)
        status_message = open_bracket + MainForm->strings->GetText(GameText_Spell) + close_bracket + status_message;
    if (category == StatusCategory_Skill)
        status_message = open_bracket + MainForm->strings->GetText(GameText_Skill) + close_bracket + status_message;
    if (category == StatusCategory_Hotkey)
        status_message = open_bracket + "Hotkey" + close_bracket + status_message;
    if (category == StatusCategory_Locker)
        status_message = open_bracket + "Locker" + close_bracket + status_message;
    if (category == StatusCategory_Npc)
        status_message = "[ Npc ] " + status_message;
    status_message_state = 1;
    status_message_timer = 10;
}

// Once: 1 when a status text was set, 2 when it ran out; else 0.
int InterfaceController::TakeStatusChange()
{
    int state = 0;
    if (status_message_state == 1)
        state = 1;
    if (status_message_state == STATUS_MESSAGE_EXPIRED)
        state = 2;
    status_message_state = 0;
    return state;
}

String InterfaceController::GetStatusMessage()
{
    return status_message;
}

bool InterfaceController::IsScreenshotCooldown()
{
    bool is_cooling_down = true;
    if (screenshot_cooldown <= 0)
        is_cooling_down = false;
    return is_cooling_down;
}

void InterfaceController::StartScreenshotCooldown()
{
    screenshot_cooldown = 2;
}

// The player list button waits 5 ticks before it can be used again.
void InterfaceController::StartPlayerListCooldown()
{
    player_list_button_ready = false;
    player_list_cooldown = 5;
}

// Counts down the player list and screenshot waits and the status text.
void InterfaceController::OnTimer()
{
    if (player_list_cooldown >= 1)
    {
        player_list_cooldown--;
        if (!player_list_cooldown)
            player_list_button_ready = true;
    }
    if (screenshot_cooldown >= 1)
        screenshot_cooldown--;
    if (status_message_timer >= 1)
    {
        status_message_timer--;
        if (status_message_timer <= 0)
            status_message_state = STATUS_MESSAGE_EXPIRED;
    }
    if (status_message_hold > 0)
        status_message_hold--;
}

// Runs the timed text and the screen shake, which moves the screen a random amount each frame.
void InterfaceController::UpdateScreenEffects()
{
    if (timed_text_visible)
    {
        if (timed_text_duration > 0)
            timed_text_duration--;
        else
        {
            timed_text_visible = false;
            MainForm->redraw_needed = true;
        }
    }
    if (is_shaking)
    {
        shake_duration--;
        shake_offset = random(shake_amplitude);
        if (random(2) >= 1)
            shake_offset = 0 - shake_offset;
        if (shake_duration <= 0)
        {
            shake_offset = 0;
            is_shaking = false;
        }
        MainForm->redraw_needed = true;
    }
}

void InterfaceController::ShowTimedText(String text, int duration)
{
    timed_text_visible = true;
    timed_text_duration = duration;
    timed_text = text;
    MainForm->redraw_needed = true;
}

// Shakes for 10 + 3 x strength frames, by up to 10 + 4 x strength each way.
void InterfaceController::StartScreenShake(int strength)
{
    shake_duration = 3 * strength + 10;
    shake_amplitude = 4 * strength + 10;
    shake_offset = 0;
    is_shaking = true;
}

void InterfaceController::SetTradeRequesterId(int player_id)
{
    trade_requester_id = player_id;
}

int InterfaceController::GetTradeRequesterId()
{
    return trade_requester_id;
}
