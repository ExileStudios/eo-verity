#include <vcl.h>
#pragma hdrstop

#include "Ctrl_shop.h"
#include "Tmainform.h"
#include "Ctrl_guild.h"
#include "Ctrl_game.h"
#include "Ctrl_inn.h"
#include "Ctrl_interface.h"
#include "Ctrl_law.h"
#include "Ctrl_memo.h"
#include "Ctrl_status.h"
#include "Ctrl_inventory.h"
#include "Ctrl_learn.h"
#include "Ctrl_locker.h"
#include "Ctrl_tooltip.h"
#include "Ctrl_crafter.h"

#pragma package(smart_init)

ShopController::ShopController()
{
    window_x = 49;
    window_y = 13;
    unused_flag = true;
    unused_value = 0;
    scroll_up_hovered = false;
    scroll_down_hovered = false;
    scroll_changed = false;
    npc_session_id = -1;
    top_row = 0;
    scroll_thumb_offset = 0;
    hovered_row = -1;
    is_visible = false;
    close_hovered = false;
    back_hovered = false;
    scroll_up_held = false;
    scroll_down_held = false;
    is_dragging = false;
    tooltip = new Tooltip(76, 50, 2);
    tooltip->SetFlipEdge(630, 63);
}

ShopController::~ShopController()
{
}

// Shows the shop for the npc on its menu page with empty lists, closing the other npc windows.
void ShopController::Open(String npc, int session_id)
{
    MainForm->animation->locker->is_visible = false;
    MainForm->animation->guild->is_visible = false;
    MainForm->animation->law->is_visible = false;
    MainForm->animation->learn->is_visible = false;
    MainForm->animation->memo->is_visible = false;
    MainForm->animation->inn->is_visible = false;
    MainForm->gfx->CreateShopGraphics();
    MainForm->gfx->LoadShopGraphics();
    npc_name = npc;
    npc_session_id = session_id;
    top_row = 0;
    scroll_thumb_offset = 0;
    page = ShopPage_Menu;
    shown_items.clear();
    buy_items.clear();
    sell_items.clear();
    craft_items.clear();
    is_visible = true;
    unused_cleared_flag = false;
    MainForm->redraw_needed = true;
}

// Hides the window and frees its graphics.
DEFINE_CLOSE(ShopController)

// Adds a recipe with up to four ingredients and their amounts, once per item.
void ShopController::AddCraftItem(int item_id, int first_ingredient_id, int first_ingredient_amount,
    int second_ingredient_id, int second_ingredient_amount, int third_ingredient_id, int third_ingredient_amount,
    int fourth_ingredient_id, int fourth_ingredient_amount)
{
    char known = false;
    for (vector<CraftItem>::iterator it = craft_items.begin(); it != craft_items.end(); it++)
    {
        if (item_id == it->item_id)
        {
            known = true;
            break;
        }
    }
    if (!known)
    {
        CraftItem handle(item_id);
        handle.ingredient_ids[0] = first_ingredient_id;
        handle.ingredient_amounts[0] = first_ingredient_amount;
        handle.ingredient_ids[1] = second_ingredient_id;
        handle.ingredient_amounts[1] = second_ingredient_amount;
        handle.ingredient_ids[2] = third_ingredient_id;
        handle.ingredient_amounts[2] = third_ingredient_amount;
        handle.ingredient_ids[3] = fourth_ingredient_id;
        handle.ingredient_amounts[3] = fourth_ingredient_amount;
        craft_items.insert(craft_items.end(), handle);
    }
}

// Adds an item to the buy list or the sell list; an item listed again adds to its amount.
void ShopController::AddTradeItem(int list_type, int item_id, int item_id_copy, int price, int amount)
{
    char sell_found;
    vector<ShopItem>::iterator walk;
    if (list_type == ShopList_Buy)
    {
        char buy_found = false;
        vector<ShopItem>::iterator it;
        for (it = buy_items.begin(); it != buy_items.end(); it++)
        {
            if (item_id == it->item_id)
            {
                buy_found = true;
                it->max_amount += amount;
                break;
            }
        }
        if (!buy_found)
        {
            ShopItem handle(item_id);
            handle.price = price;
            handle.max_amount = amount;
            buy_items.insert(buy_items.end(), handle);
        }
    }
    else
    {
        sell_found = false;
        for (walk = sell_items.begin(); walk != sell_items.end(); walk++)
        {
            if (item_id == walk->item_id)
            {
                sell_found = true;
                walk->max_amount += amount;
                break;
            }
        }
        if (!sell_found)
        {
            ShopItem sell_item(item_id);
            sell_item.price = price;
            sell_item.max_amount = amount;
            sell_items.insert(sell_items.end(), sell_item);
        }
    }
}

// Repeats a held scroll arrow.
DEFINE_TICK(ShopController)

int ShopController::GetScrollThumbOffset()
{
    return scroll_thumb_offset;
}

int ShopController::GetTopRow()
{
    return top_row;
}

void ShopController::ResetScroll()
{
    top_row = 0;
    scroll_thumb_offset = 0;
}

// The number of sell-list items the inventory holds.
int ShopController::CountSellableItems()
{
    int count = 0;
    vector<ShopItem>::iterator it;
    for (it = sell_items.begin(); it != sell_items.end(); it++)
    {
        if (MainForm->animation->interface_controller->inventory->GetItemAmount(it->item_id) > 0)
            count++;
    }
    return count;
}

// A click in the window. On the menu: open the buy, sell or craft list. On the buy list: checks weight, room and
// gold, then asks to confirm one item or opens the amount box. On the sell list: the same without the checks.
// On the craft list: opens the crafting window with the item's ingredients.
// Otherwise the scroll bar and moving the window.
void ShopController::MouseDown(int x, int y, int button)
{
    int carried_amount;
    vector<CraftItem>::iterator i;
    char handled = false;
    if ((!button || button == 1) && window_y + 43 < y && window_y + 243 > y && window_x + 17 < x && window_x + 252 > x)
    {
        is_dragging = false;
        int row = top_row + (y - window_y - 50) / NPC_LIST_ROW_HEIGHT;
        if (page == ShopPage_Menu)
        {
            if (!row)
            {
                handled = true;
                if (buy_items.size() <= 0)
                    MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                        MainForm->strings->GetDialogText(DialogText_StoreEmptyThere, false),
                        MainForm->strings->GetDialogText(DialogText_StoreEmptyThere, true));
                else
                {
                    shown_items.clear();
                    for (vector<ShopItem>::iterator j = buy_items.begin(); j != buy_items.end(); j++)
                        shown_items.insert(shown_items.end(), *j);
                    page = ShopPage_Buy;
                }
            }
            if (row == 1)
            {
                handled = true;
                if (sell_items.size() <= 0)
                    MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                        MainForm->strings->GetDialogText(DialogText_RefusedBuying, false),
                        MainForm->strings->GetDialogText(DialogText_RefusedBuying, true));
                else
                {
                    shown_items.clear();
                    for (vector<ShopItem>::iterator k = sell_items.begin(); k != sell_items.end(); k++)
                    {
                        carried_amount =
                            MainForm->animation->interface_controller->inventory->GetItemAmount(k->item_id);
                        // Only items the inventory holds are offered for sale, with the amount carried
                        if (carried_amount > 0)
                        {
                            k->max_amount = carried_amount;
                            shown_items.insert(shown_items.end(), *k);
                        }
                    }
                    if (!shown_items.size())
                        MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                            MainForm->strings->GetDialogText(DialogText_RefusedBuying, false),
                            MainForm->strings->GetDialogText(DialogText_RefusedBuying, true));
                    else
                        page = ShopPage_Sell;
                }
            }
            if (row == 2)
            {
                handled = true;
                if (craft_items.size() > 0)
                {
                    shown_items.clear();
                    for (vector<CraftItem>::iterator m = craft_items.begin(); m != craft_items.end(); m++)
                    {
                        int ingredient_count = 0;
                        for (int ingredient = 0; ingredient < MAX_CRAFT_INGREDIENTS; ingredient++)
                        {
                            if (m->ingredient_ids[ingredient] > 0 && m->ingredient_amounts[ingredient] > 0)
                                ingredient_count++;
                        }
                        ShopItem handle(m->item_id);
                        handle.price = ingredient_count;
                        shown_items.insert(shown_items.end(), handle);
                    }
                    page = ShopPage_Craft;
                }
            }
        }
        else
        {
            if (page == ShopPage_Buy && row >= 0)
            {
                if ((int)shown_items.size() > row)
                {
                    handled = true;
                    int buy_item_id = MainForm->animation->shop->shown_items[row].item_id;
                    int buy_amount = MainForm->animation->shop->shown_items[row].max_amount;
                    selected_price = MainForm->animation->shop->shown_items[row].price;
                    selected_item_id = buy_item_id;
                    selected_amount = 1;
                    if (MainForm->animation->interface_controller->status->weight <
                        MainForm->animation->interface_controller->status->max_weight)
                    {
                        if (MainForm->animation->interface_controller->inventory->TestAddItem(buy_item_id))
                        {
                            if (MainForm->animation->interface_controller->status->gold >= selected_price)
                            {
                                if (buy_amount == 1)
                                {
                                    String buy_confirm_text = MainForm->strings->GetText(GameText_Buy);
                                    buy_confirm_text = buy_confirm_text + " 1 ";
                                    buy_confirm_text =
                                        buy_confirm_text + MainForm->item_values->GetName(selected_item_id);
                                    buy_confirm_text = buy_confirm_text + " ";
                                    buy_confirm_text = buy_confirm_text + MainForm->strings->GetText(GameText_For);
                                    buy_confirm_text = buy_confirm_text + " ";
                                    buy_confirm_text = buy_confirm_text + IntToStr(selected_price);
                                    buy_confirm_text = buy_confirm_text + " ";
                                    buy_confirm_text = buy_confirm_text +
                                        LowerCase(MainForm->item_values->GetName(ItemId_Gold));
                                    buy_confirm_text = buy_confirm_text + " ?";
                                    MainForm->animation->game->ShowMessageBox(DialogButtons_OkCancel,
                                        ConfirmAction_BuyItem, MainForm->strings->GetText(GameText_BuyItemS),
                                        buy_confirm_text);
                                    MainForm->edits->caret_enabled = false;
                                }
                                if (buy_amount > 1)
                                {
                                    MainForm->animation->game->OpenAmountBox(AmountBoxKind_ShopBuy, buy_amount,
                                        buy_item_id, 0);
                                    MainForm->animation->interface_controller->inventory->input_enabled = true;
                                }
                            }
                            else
                            {
                                String no_gold_text =
                                    MainForm->strings->GetDialogText(DialogText_WarningEnough, true) + " " +
                                        LowerCase(MainForm->item_values->GetName(ItemId_Gold));
                                MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                                    MainForm->strings->GetDialogText(DialogText_WarningEnough, false), no_gold_text);
                                MainForm->edits->caret_enabled = false;
                            }
                        }
                        else
                        {
                            MainForm->animation->interface_controller->ShowStatusMessage(StatusCategory_Warning,
                                MainForm->strings->GetText(GameText_YouHaveNotEnough));
                            MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                                MainForm->strings->GetText(GameText_Warning),
                                MainForm->strings->GetText(GameText_YouHaveNotEnough));
                            MainForm->edits->caret_enabled = false;
                        }
                    }
                    else
                    {
                        MainForm->animation->interface_controller->ShowStatusMessage(StatusCategory_Warning,
                            MainForm->strings->GetText(GameText_YouCannotCarryEnough));
                        MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                            MainForm->strings->GetText(GameText_Warning),
                            MainForm->strings->GetText(GameText_YouCannotCarryEnough));
                        MainForm->edits->caret_enabled = false;
                    }
                }
            }
            if (page == ShopPage_Sell && row >= 0)
            {
                if ((int)shown_items.size() > row)
                {
                    handled = true;
                    int sell_item_id = MainForm->animation->shop->shown_items[row].item_id;
                    int sell_amount = MainForm->animation->shop->shown_items[row].max_amount;
                    selected_price = MainForm->animation->shop->shown_items[row].price;
                    selected_item_id = sell_item_id;
                    selected_amount = 1;
                    if (sell_amount == 1)
                    {
                        String sell_confirm_text = MainForm->strings->GetText(GameText_Sell);
                        sell_confirm_text = sell_confirm_text + " 1 ";
                        sell_confirm_text = sell_confirm_text + MainForm->item_values->GetName(selected_item_id);
                        sell_confirm_text = sell_confirm_text + " ";
                        sell_confirm_text = sell_confirm_text + MainForm->strings->GetText(GameText_For);
                        sell_confirm_text = sell_confirm_text + " ";
                        sell_confirm_text = sell_confirm_text + IntToStr(selected_price);
                        sell_confirm_text = sell_confirm_text + " ";
                        sell_confirm_text = sell_confirm_text + LowerCase(MainForm->item_values->GetName(ItemId_Gold));
                        sell_confirm_text = sell_confirm_text + " ?";
                        MainForm->animation->game->ShowMessageBox(DialogButtons_OkCancel, ConfirmAction_SellItem,
                            MainForm->strings->GetText(GameText_SellItemsS), sell_confirm_text);
                        MainForm->edits->caret_enabled = false;
                    }
                    if (sell_amount > 1)
                    {
                        MainForm->animation->game->OpenAmountBox(AmountBoxKind_ShopSell, sell_amount, sell_item_id, 0);
                        MainForm->animation->interface_controller->inventory->input_enabled = true;
                    }
                }
            }
            if (page == ShopPage_Craft && row >= 0 && (int)shown_items.size() > row)
            {
                handled = true;
                tooltip->Hide();
                int craft_item_id = MainForm->animation->shop->shown_items[row].item_id;
                int craft_max_amount;
                craft_max_amount = MainForm->animation->shop->shown_items[row].max_amount;
                String craft_item_name = MainForm->item_values->GetName(craft_item_id);
                MainForm->gfx->CreateCrafterGraphics();
                MainForm->gfx->LoadCrafterGraphics();
                MainForm->animation->crafter->Open(craft_item_name, craft_item_id, npc_session_id);
                i = craft_items.begin();
                while (i != craft_items.end())
                {
                    if (craft_item_id == i->item_id)
                    {
                        for (int craft_ingredient = 0; craft_ingredient < MAX_CRAFT_INGREDIENTS; craft_ingredient++)
                        {
                            if (i->ingredient_ids[craft_ingredient] > 0 && i->ingredient_amounts[craft_ingredient] > 0)
                            {
                                int ingredient_id = i->ingredient_ids[craft_ingredient];
                                int ingredient_amount = i->ingredient_amounts[craft_ingredient];
                                String ingredient_name =
                                    MainForm->item_values->GetName(i->ingredient_ids[craft_ingredient]);
                                MainForm->animation->crafter->AddIngredient(ingredient_name, ingredient_id,
                                    ingredient_amount);
                            }
                        }
                        break;
                    }
                    i++;
                }
                MainForm->animation->crafter->Layout();
            }
            if (page == ShopPage_Unknown4 && row >= 0 && (int)shown_items.size() > row)
                handled = true;
        }
    }
    // Elsewhere the scroll bar takes the click.
    if (!handled)
    {
        if (window_x + 252 <= x && window_x + 267 >= x && window_y + scroll_thumb_offset + 58 <= y &&
            window_y + scroll_thumb_offset + 73 >= y)
        {
            thumb_grabbed = true;
            thumb_grab_offset = y - scroll_thumb_offset - window_y;
            DragScrollThumb(y);
        }
        if (window_x + 252 <= x && window_x + 267 >= x && window_y + 44 <= y && window_y + 59 >= y)
        {
            scroll_up_held = true;
            scroll_repeat_delay = 4;
            ScrollUp();
        }
        if (window_x + 252 <= x && window_x + 267 >= x && window_y + 228 <= y && window_y + 243 >= y)
        {
            scroll_down_held = true;
            scroll_repeat_delay = 4;
            ScrollDown();
        }
        if (window_x <= x && window_x + 284 >= x && y >= window_y && window_y + 290 >= y && !thumb_grabbed)
        {
            is_dragging = true;
            drag_offset_x = x - window_x;
            drag_offset_y = y - window_y;
        }
    }
}

// Moves a dragged window, kept on screen; tracks the hovered row, names a hovered item with the class it needs and
// its weight in the status bar, shows its tip, and tracks the close and back buttons.
void ShopController::MouseMove(int x, int y)
{
    int item_id;
    int row;
    UpdateScrollHover(x, y);
    // A dragged window stays inside the game view.
    if (is_dragging)
    {
        window_x = x - drag_offset_x;
        window_y = y - drag_offset_y;
        if (window_x <= 10)
            window_x = 10;
        if (window_y <= 8)
            window_y = 8;
        if (window_x >= 346)
            window_x = 346;
        if (window_y >= 19)
            window_y = 19;
        MainForm->redraw_needed = true;
    }
    if (y > window_y + 43 && y < window_y + 243 && x > window_x + 17 && x < window_x + 252 && !is_dragging)
    {
        int last_row = 1;
        if (page == ShopPage_Menu)
        {
            row = (y - window_y - 50) / NPC_LIST_ROW_HEIGHT;
            if (craft_items.size() > 0)
                last_row = 2;
            if (row > last_row)
                row = -1;
        }
        else
        {
            row = (y - window_y - 50) / NPC_LIST_ROW_HEIGHT;
            if ((int)shown_items.size() <= row || row > 4)
                row = -1;
        }
        if (row != hovered_row)
        {
            if (row != -1 && (page == ShopPage_Buy || page == ShopPage_Sell || page == ShopPage_Craft))
            {
                int index = GetTopRow() + row;
                String tooltip_text =
                    MainForm->net_client->Capitalize(MainForm->item_values->GetName(shown_items[index].item_id));
                int required_class = MainForm->item_values->GetClassRequirement(shown_items[index].item_id);
                int item_weight = MainForm->item_values->GetWeight(shown_items[index].item_id);
                if (page == ShopPage_Buy)
                {
                    tooltip_text = tooltip_text + ", ";
                    tooltip_text =
                        tooltip_text + IntToStr((unsigned int)shown_items[index].price) + " " +
                            MainForm->item_values->GetName(ItemId_Gold);
                }
                if (required_class > 0)
                {
                    ClassValue *class_record = MainForm->class_values->GetRecord(required_class);
                    tooltip_text = tooltip_text + ", " + class_record->name;
                }
                if (item_weight > 0)
                {
                    tooltip_text = tooltip_text + ", " + IntToStr(item_weight) + " weight";
                    if (page == ShopPage_Buy)
                        tooltip_text =
                            tooltip_text + ", " + MainForm->animation->interface_controller->status->GetWeightText();
                }
                MainForm->animation->interface_controller->ShowStatusMessage(StatusCategory_Information, tooltip_text);
            }
            hovered_row = row;
            MainForm->redraw_needed = true;
        }
        // On pages 1 and 3 the icon under the mouse shows its item's tip.
        if (x < window_x + 76 && hovered_row >= 0 && (page == ShopPage_Buy || page == ShopPage_Craft))
        {
            item_id = MainForm->animation->shop->shown_items[hovered_row + GetTopRow()].item_id;
            tooltip->ShowItemCount(item_id, 1);
            tooltip->SetAnchorX(window_x);
            tooltip->SetAnchorY(37 * row + window_y);
            MainForm->redraw_needed = true;
        }
        else if (tooltip->Hide())
            MainForm->redraw_needed = true;
    }
    else if (hovered_row >= 0)
    {
        hovered_row = -1;
        MainForm->redraw_needed = true;
    }
    if (page == ShopPage_Menu)
    {
        if (x >= window_x + 92 && x <= window_x + 182 && y >= window_y + 253 && y <= window_y + 279)
        {
            if (!close_hovered)
            {
                close_hovered = true;
                MainForm->redraw_needed = true;
            }
        }
        else if (close_hovered)
        {
            close_hovered = false;
            MainForm->redraw_needed = true;
        }
    }
    else
    {
        if (x >= window_x + 144 && x <= window_x + 234 && y >= window_y + 253 && y <= window_y + 279)
        {
            if (!close_hovered)
            {
                close_hovered = true;
                MainForm->redraw_needed = true;
            }
        }
        else if (close_hovered)
        {
            close_hovered = false;
            MainForm->redraw_needed = true;
        }
        if (x >= window_x + 48 && x <= window_x + 138 && y >= window_y + 253 && y <= window_y + 279)
        {
            if (!back_hovered)
            {
                back_hovered = true;
                MainForm->redraw_needed = true;
            }
        }
        else if (back_hovered)
        {
            back_hovered = false;
            MainForm->redraw_needed = true;
        }
    }
}

// Lights the scroll arrow under the mouse and drags a grabbed thumb.
DEFINE_SHOP_UPDATE_SCROLL_HOVER(ShopController)

// Follows a grabbed scroll thumb, kept on its track, and picks the top row from its position.
void ShopController::DragScrollThumb(int y)
{
    int new_top_row;
    if (thumb_grabbed)
    {
        int thumb_offset = y - thumb_grab_offset - window_y;
        if (thumb_offset < 0)
            thumb_offset = 0;
        if (thumb_offset > 152)
            thumb_offset = 152;
        if (shown_items.size() > SHOP_VISIBLE_ROWS)
        {
            double thumb_fraction = thumb_offset / NPC_THUMB_TRAVEL;
            double scaled_row = (shown_items.size() - 5.0) * thumb_fraction;
            new_top_row = scaled_row;
            if (new_top_row != top_row)
                top_row = new_top_row;
        }
        scroll_thumb_offset = thumb_offset;
        scroll_changed = true;
        MainForm->redraw_needed = true;
    }
}

// Scrolls the list up one row and moves the scroll thumb to match.
void ShopController::ScrollUp()
{
    if ((int)shown_items.size() > SHOP_VISIBLE_ROWS && top_row > 0)
    {
        top_row--;
        double scroll_fraction = (double)top_row / (shown_items.size() - 5);
        double thumb_pos = NPC_THUMB_TRAVEL * scroll_fraction;
        scroll_thumb_offset = thumb_pos;
        scroll_changed = true;
        MainForm->redraw_needed = true;
    }
}

// Scrolls the list down one row and moves the scroll thumb to match.
void ShopController::ScrollDown()
{
    if ((int)shown_items.size() - 5 > top_row)
    {
        top_row++;
        double scroll_fraction = (double)top_row / (shown_items.size() - 5);
        double thumb_pos = NPC_THUMB_TRAVEL * scroll_fraction;
        scroll_thumb_offset = thumb_pos;
        scroll_changed = true;
        MainForm->redraw_needed = true;
    }
}

// Ends moving the window, the held scroll arrows and the grabbed thumb.
void ShopController::MouseUp()
{
    is_dragging = false;
    scroll_up_held = false;
    scroll_down_held = false;
    thumb_grabbed = false;
}
