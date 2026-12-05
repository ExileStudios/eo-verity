// The system tab's long lines, wrapped as the other tabs wrap theirs (ChatWrap.h, A042). Both trees.
#include <vcl.h>
#pragma hdrstop

#include "ChatWrap.h"

#include "Ctrl_chat.h"
#include "Fixes.h"
#include "Tmainform.h"

namespace {

// The tab's index in the chat's scroll arrays (scroll_offsets, scrollbar_positions) and the bar's bottom, as
// AddSystemMessage has them.
constexpr int kSystemTab = 5;
constexpr int kBarBottom = 50;
// The lines the panel shows.
constexpr int kShownLines = 7;
// The chat log's channel for the system tab (FFileLog::WriteLine: 3, "S").
constexpr int kSystemLogChannel = 3;

// The text wrapped as the tree's wrappers measure it: on the offscreen surface in MS Sans Serif 8. False, with `lines`
// untouched, when the surface gives no device context or the measuring fails; the line is then added whole.
bool WrapAsTheTreeMeasures(const System::AnsiString& text, System::AnsiString (&lines)[kVerityChatWrapLines],
                           int& count)
{
    System::AnsiString wrapped[kVerityChatWrapLines];
    int wrapped_count = 0;
    bool measured = false;
#if defined(VERITY_GAME_0329K)
    // AddLocalMessage (game-0.3.29k/Ctrl_chat.cpp): the fonts object, face 1 at size 8, widths taken as shorts.
    if (MainForm->fonts->BeginOffscreenIf(200)) {
        try {
            MainForm->fonts->face = 1;
            MainForm->fonts->size = 8;
            wrapped_count = VerityWrapChatText(
                text, 0, [](const System::AnsiString& run) { return (int)(short)MainForm->fonts->TextWidth(run); },
                wrapped);
            measured = true;
        } catch (Exception&) {
        }
        MainForm->fonts->End();
    }
#else
    // AddLocalMessage (game/Ctrl_chat.cpp): the form's draw canvas on the offscreen surface's device context.
    HDC dc;
    if (MainForm->OffscreenSurface->GetDC(&dc)) {
        try {
            MainForm->draw_canvas->Handle = dc;
            MainForm->draw_canvas->Brush->Style = bsClear;
            MainForm->draw_canvas->Font->Color = clBlack;
            MainForm->draw_canvas->Font->Name = "MS Sans Serif";
            MainForm->draw_canvas->Font->Size = 8;
            wrapped_count = VerityWrapChatText(
                text, 0, [](const System::AnsiString& run) { return MainForm->draw_canvas->TextWidth(run); }, wrapped);
            MainForm->draw_canvas->Handle = 0;
            measured = true;
        } catch (Exception&) {
        }
        MainForm->OffscreenSurface->ReleaseDC(dc);
    }
#endif
    if (!measured)
        return false;
    for (int i = 0; i < wrapped_count; i++)
        lines[i] = wrapped[i];
    count = wrapped_count;
    return true;
}

} // namespace

int VerityWrapChatText(const System::AnsiString& text, int later_indent,
                       const std::function<int(const System::AnsiString&)>& width,
                       System::AnsiString (&lines)[kVerityChatWrapLines])
{
    const int wrap_width = kVerityChatWrapWidth;
    if (width(text) < wrap_width) {
        lines[0] = text;
        return 1;
    }
    // The wrappers' loop, as AddLocalMessage has it in both trees; the width of the run is taken once per character.
    int line_count = 0;
    int next_start = 1;
    for (int i = 0; i < kVerityChatWrapLines; i++) {
        if (text.Length() < next_start)
            continue;
        line_count++;
        const int line_start = next_start;
        bool searching = true;
        for (int j = next_start; j <= text.Length() && searching; j++) {
            const int indent = i > 0 ? later_indent : 0;
            const int run = width(text.SubString(line_start, j - line_start));
            if ((text[j] == ' ' && run >= wrap_width - 40 - indent) || run >= wrap_width - indent ||
                j == text.Length()) {
                lines[i] = text.SubString(line_start, j - line_start + 1);
                if (run > wrap_width && j != text.Length())
                    lines[i] = lines[i] + "-";
                next_start = j + 1;
                searching = false;
            }
        }
    }
    return line_count;
}

bool VerityAddWrappedSystemMessage(ChatController& chat, int icon, int color, const System::AnsiString& text,
                                   bool silent, int max_lines)
{
    if (!VerityFixOn(VerityFix::SystemTabWrap))
        return false;
    System::AnsiString lines[kVerityChatWrapLines];
    int count = 1;
    if (!WrapAsTheTreeMeasures(text, lines, count))
        lines[0] = text;
    // The original keeps 100 before it adds its one line, so 101 after; with several lines the oldest go first.
    int dropped = 0;
    while (chat.system_lines->Count > 0 && chat.system_lines->Count + count > max_lines + 1) {
        chat.system_lines->Delete(0);
        chat.system_colors->Delete(0);
        chat.system_icons->Delete(0);
        dropped++;
    }
    for (int i = 0; i < count; i++) {
        chat.system_lines->Add(lines[i]);
        chat.system_colors->Add(IntToStr(color));
        chat.system_icons->Add(IntToStr(i == 0 ? icon : (int)ChatIcon_None));
    }
    if (chat.auto_scroll || chat.scrollbar_positions[kSystemTab] == kBarBottom) {
        if (chat.system_lines->Count > kShownLines)
            chat.scroll_offsets[kSystemTab] = chat.system_lines->Count - kShownLines;
        else
            chat.scroll_offsets[kSystemTab] = 0;
        chat.scrollbar_positions[kSystemTab] = kBarBottom;
    } else if (chat.scroll_offsets[kSystemTab] > 0 && dropped > 0) {
        // The lines in view moved up by the lines dropped from the front; the view goes with them.
        chat.scroll_offsets[kSystemTab] -= dropped;
        if (chat.scroll_offsets[kSystemTab] < 0)
            chat.scroll_offsets[kSystemTab] = 0;
        if (!chat.scroll_offsets[kSystemTab])
            chat.scrollbar_positions[kSystemTab] = 0;
    }
    // The rest of AddSystemMessage, as the original's: the tab drawn again when open, otherwise marked unread unless
    // silent; the chat log gets the whole line once.
    if (chat.active_tab == kSystemTab + 1) {
        chat.text_dirty = true;
    } else if (!chat.tab_has_unread[kSystemTab] && !silent) {
        chat.tab_has_unread[kSystemTab] = true;
        chat.text_dirty = true;
    }
    MainForm->chat_log->WriteLine(kSystemLogChannel, text);
    return true;
}
