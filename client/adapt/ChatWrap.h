// The system tab's long lines, wrapped as the chat panel's other tabs wrap theirs (docs/client/ADAPTATIONS.md A042;
// the site's `fixes.systemTabWrap`, Fixes.h). Both clients.
//
// Each game tree's AddLocalMessage, AddGlobalMessage, AddGroupMessage and AddPrivateMessage (Ctrl_chat.cpp) wrap a
// line to 420 pixels of MS Sans Serif 8 before they add it; AddSystemMessage adds the line whole, so a server line
// longer than the panel (the admin's server stats, the original GameServer's text) runs under the scrollbar and off
// the panel. VerityWrapChatText is that wrapper's loop, apart from the tab it fills; VerityAddWrappedSystemMessage
// measures with the tree's own font as its wrappers do and fills the system tab.
#pragma once

#include <compat/AnsiString.h>

#include <functional>

struct ChatController;

// The wrappers' width (`int wrap_width = 420;`) and the lines one message makes at most (`for (int i = 0; i <= 5;
// i++)`: what the loop leaves past the sixth line is not shown, in every tab).
constexpr int kVerityChatWrapWidth = 420;
constexpr int kVerityChatWrapLines = 6;

// The text as the wrappers split it: whole when `width(text)` is under 420; otherwise each line ends at the first space
// at or past 40 pixels before the width, or where the line reaches the width (a hyphen added when it then passes the
// width), with the lines after the first `later_indent` narrower (the sender's width in the other tabs). Returns the
// count of lines written to `lines`, 1 to 6.
int VerityWrapChatText(const System::AnsiString& text, int later_indent,
                       const std::function<int(const System::AnsiString&)>& width,
                       System::AnsiString (&lines)[kVerityChatWrapLines]);

// ChatController::AddSystemMessage with `fixes.systemTabWrap` on (its first statement, A042): returns true when it has
// added the message, and false, with nothing done, while the fix is off (the original's code then runs). On, it does
// what the original does with the line, but for the wrap: the tab drawn again when open, otherwise marked unread
// unless silent, and the whole line written to the chat log once. The text is wrapped as above with no indent (the
// tab has no sender: its lines start where its text starts), measured as the tree's wrappers measure; when the
// surface cannot be measured on, the line is added whole, as the original adds it. The first line keeps the icon,
// the later ones have none (-1, as the other tabs' later lines), and every line has the colour. The oldest lines go
// first, so that the tab holds no more lines than after one of the original's one-line adds (`max_lines` + 1); with
// auto scroll on, or the bar at the bottom, the view follows the newest line, and otherwise it stays on the lines it
// shows (the top line moves up by the lines dropped from the front).
bool VerityAddWrappedSystemMessage(ChatController& chat, int icon, int color, const System::AnsiString& text,
                                   bool silent, int max_lines);
