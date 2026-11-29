// The application loop's hooks for the game side (client/adapt): what runs after the game's drawing, and the
// multimedia timer's clock (platform/src/legacy/Forms.cpp, Runtime.cpp).
#pragma once

#include <cstdint>
#include <functional>

namespace verity::legacy {

// Run by the application loop just before and just after each OnIdle (the game's drawing and its Present), in the
// order they were added; either may be empty.
void AddIdleHooks(std::function<void()> before, std::function<void()> after);
void RunBeforeIdleHook();
void RunAfterIdleHook();

// Run by the application loop once a pass, after the input and the sockets' messages, in the order they were added:
// messages from outside the game, delivered as the message loop delivered Windows' own (0.3.29K: the page's window
// menu, platform/src/legacy-0.3/Legacy03.cpp).
void AddMessageHook(std::function<void()> hook);
void RunMessageHooks();

// Run by the application loop right after it delivered a mouse button's press or release to the main form (its
// OnMouseDown or OnMouseUp), in the order they were added (client/web_hooks/ClickRedraw.cpp: the game draws what
// the click changed).
void AddMouseButtonHook(std::function<void()> hook);
void RunMouseButtonHooks();

// Whether the game has a text box focused for typing, as the client's glue last saw it (client/web_hooks): while it
// has, the application loop holds its ticks back behind a held text key whose release may still be on its way
// (TypingHold.h). False until set; native builds never set it.
void SetTextEntry(bool active);
bool TextEntry();

// The multimedia timer ticks run since start, and the program clock time (ms) the latest one was due at.
std::uint64_t MultimediaTicks();
double LastMultimediaTickMs();

} // namespace verity::legacy
