#include <vcl.h>
#pragma hdrstop

#include "Ctrl_news.h"
#include "Tmainform.h"
#include "Ctrl_chat.h"

#pragma package(smart_init)

NewslistController::NewslistController()
{
    lines = new TStringList();
    line_markers = new TStringList();
    scroll_up_hovered = false;
    scroll_down_hovered = false;
    scroll_dirty = false;
    text_dirty = false;
    top_line = 0;
    scroll_thumb_offset = 0;
    scroll_up_held = false;
    scroll_down_held = false;
    scroll_hint_active = false;
}

NewslistController::~NewslistController()
{
    lines->Clear();
    line_markers->Clear();
}

int NewslistController::GetLineCount()
{
    return lines->Count;
}

// Empties the news and resets the scroll bar.
void NewslistController::Clear()
{
    scroll_up_held = false;
    scroll_down_held = false;
    scroll_hint_active = false;
    scroll_up_hovered = false;
    scroll_down_hovered = false;
    top_line = 0;
    scroll_thumb_offset = 0;
    lines->Clear();
    line_markers->Clear();
}

int NewslistController::GetTopLine()
{
    return top_line;
}

int NewslistController::GetScrollThumbOffset()
{
    return scroll_thumb_offset;
}

// A click on the scroll thumb grabs it; one on an arrow scrolls a line and keeps scrolling while held.
void NewslistController::MouseDown(int x, int y)
{
    if (x >= 569 && x <= 585)
    {
        if (y >= scroll_thumb_offset + 366 && y <= scroll_thumb_offset + 381)
        {
            thumb_grabbed = true;
            scroll_hint_active = false;
            scroll_hint_frame = 0;
            thumb_grab_offset = y - scroll_thumb_offset;
            DragScrollThumb(y);
        }
        if (y >= 350 && y <= 365)
        {
            scroll_up_held = true;
            scroll_hint_active = false;
            scroll_hint_frame = 0;
            scroll_repeat_delay = 4;
            ScrollUp();
        }
        if (y >= 432 && y <= 447)
        {
            scroll_down_held = true;
            scroll_hint_active = false;
            scroll_hint_frame = 0;
            scroll_repeat_delay = 4;
            ScrollDown();
        }
    }
}

// Adds one news item wrapped to the panel's width, with a blank line before each item after the first.
void NewslistController::AddNewsItem(String text)
{
    int j;
    int piece_start;
    if (text.Length() > 1)
    {
        if (lines->Count > 0)
        {
            lines->Add("");
            line_markers->Add("0");
        }
        int max_width = 420;
        int piece_count = 0;
        int next_start = 1;
        int continuation_indent = 0;
        String wrapped_pieces[10];
        if (MainForm->fonts->BeginOffscreenIf(200))
        {
            try
            {
                MainForm->fonts->face = 1;
                MainForm->fonts->size = 8;
                if ((short)MainForm->fonts->TextWidth(text) >= max_width)
                {
                    for (int i = 0; i <= 12; i++)
                    {
                        if (text.Length() >= next_start)
                        {
                            piece_count++;
                            piece_start = next_start;
                            char searching = true;
                            for (j = next_start; j <= text.Length() && searching; j++)
                            {
                                int piece_indent = 0;
                                if (i > 0)
                                    piece_indent = continuation_indent;
                                if ((text[j] == ' ' &&
                                    (short)MainForm->fonts->TextWidth(text.SubString(piece_start, j - piece_start)) >=
                                        max_width - 40 - piece_indent) ||
                                    (short)MainForm->fonts->TextWidth(text.SubString(piece_start, j - piece_start)) >=
                                        max_width - piece_indent || j == text.Length())
                                {
                                    if ((short)MainForm->fonts->TextWidth(text.SubString(piece_start,
                                        j - piece_start)) <= max_width || j == text.Length())
                                    {
                                        wrapped_pieces[i] = text.SubString(piece_start, j - piece_start + 1);
                                        next_start = j + 1;
                                        searching = false;
                                    }
                                    else
                                    {
                                        wrapped_pieces[i] = text.SubString(piece_start, j - piece_start + 1) + "-";
                                        next_start = j + 1;
                                        searching = false;
                                    }
                                }
                            }
                        }
                    }
                }
                else
                {
                    piece_count = 1;
                    wrapped_pieces[0] = text;
                }
                for (int piece_index = 0; piece_index < piece_count; piece_index++)
                {
                    lines->Add(wrapped_pieces[piece_index]);
                    if (!piece_index)
                        // The first line of an item is drawn with a bullet
                        line_markers->Add("1");
                    else
                        line_markers->Add("0");
                }
            }
            catch (Exception &)
            {
            }
            MainForm->fonts->End();
        }
        text_dirty = true;
    }
}

// Steps the blinking hint and repeats a held arrow after a short delay.
void NewslistController::Tick()
{
    if (scroll_hint_active)
    {
        scroll_hint_frame++;
        if (scroll_hint_frame > 3)
            scroll_hint_frame = -1;
        scroll_dirty = true;
    }
    if (scroll_repeat_delay > 0)
        scroll_repeat_delay--;
    else
    {
        if (scroll_up_held)
            ScrollUp();
        if (scroll_down_held)
            ScrollDown();
    }
}

// Scrolls the news up one line and moves the scroll thumb to match.
void NewslistController::ScrollUp()
{
    if (lines->Count > NEWS_VISIBLE_LINES && top_line > 0)
    {
        top_line--;
        double scroll_fraction = (double)top_line / (lines->Count - 7);
        double thumb_pos = PANEL_THUMB_TRAVEL * scroll_fraction;
        scroll_thumb_offset = thumb_pos;
        scroll_dirty = true;
        text_dirty = true;
    }
}

// Scrolls the news down one line and moves the scroll thumb to match.
void NewslistController::ScrollDown()
{
    if (lines->Count - 7 > top_line)
    {
        top_line++;
        double scroll_fraction = (double)top_line / (lines->Count - 7);
        double thumb_pos = PANEL_THUMB_TRAVEL * scroll_fraction;
        scroll_thumb_offset = thumb_pos;
        scroll_dirty = true;
        text_dirty = true;
    }
}

// Follows a grabbed scroll thumb, kept on its track, and picks the top line from its position.
void NewslistController::DragScrollThumb(int y)
{
    int new_top_line;
    if (thumb_grabbed)
    {
        int thumb_offset = y - thumb_grab_offset;
        if (thumb_offset < 0)
            thumb_offset = 0;
        if (thumb_offset > 50)
            thumb_offset = 50;
        if (lines->Count > NEWS_VISIBLE_LINES)
        {
            double thumb_fraction = thumb_offset / PANEL_THUMB_TRAVEL;
            double scaled_line = (lines->Count - 7.0) * thumb_fraction;
            new_top_line = scaled_line;
            if (new_top_line != top_line)
                top_line = new_top_line;
        }
        scroll_thumb_offset = thumb_offset;
        scroll_dirty = true;
        text_dirty = true;
    }
}

// Lets go of the thumb and the held arrows.
void NewslistController::MouseUp()
{
    scroll_up_held = false;
    scroll_down_held = false;
    thumb_grabbed = false;
}

void NewslistController::MouseMove(int x, int y)
{
    UpdateScrollHover(x, y);
}

// Drags a grabbed thumb and tracks the hovered arrows; moving off an arrow stops its scrolling.
void NewslistController::UpdateScrollHover(int x, int y)
{
    bool changed = false;
    if (y >= 365 && y <= 432)
        DragScrollThumb(y);
    if (x >= 569 && x <= 585)
    {
        if (y >= 350 && y <= 365)
        {
            if (!scroll_up_hovered)
            {
                scroll_up_hovered = true;
                changed = true;
            }
        }
        else if (scroll_up_hovered)
        {
            scroll_up_hovered = false;
            scroll_up_held = false;
            changed = true;
        }
        if (y >= 432 && y <= 447)
        {
            if (!scroll_down_hovered)
            {
                scroll_down_hovered = true;
                changed = true;
            }
        }
        else if (scroll_down_hovered)
        {
            scroll_down_hovered = false;
            scroll_down_held = false;
            changed = true;
        }
    }
    else if (scroll_up_hovered || scroll_down_hovered)
    {
        scroll_up_hovered = false;
        scroll_down_hovered = false;
        scroll_up_held = false;
        scroll_down_held = false;
        changed = true;
    }
    if (changed)
        scroll_dirty = true;
}

// Tells whether the scroll bar needs drawing again, and clears the flag.
DEFINE_TEST_AND_CLEAR_SCROLL_DIRTY(NewslistController)

// Tells whether the news text needs drawing again, and clears the flag.
bool NewslistController::TestAndClearTextDirty()
{
    bool was_dirty = false;
    if (text_dirty)
    {
        text_dirty = false;
        was_dirty = true;
    }
    return was_dirty;
}

void NewslistController::MarkTextDirty()
{
    text_dirty = true;
}

// Starts blinking the down arrow when the news is longer than the panel.
void NewslistController::StartScrollHint()
{
    if (lines->Count > NEWS_VISIBLE_LINES)
    {
        scroll_hint_active = true;
        scroll_hint_frame = 0;
    }
    else
        scroll_hint_active = false;
}

// Whether the blinking hint is lit in this frame.
bool NewslistController::IsScrollHintVisible()
{
    bool visible = false;
    if (scroll_hint_frame > 1)
        visible = true;
    return visible;
}
