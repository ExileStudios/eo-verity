#include "verity/tools/Terminal.h"

#include <cstdio>

#if defined(_WIN32)
#include <windows.h>

#include <io.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace verity::tools {

bool StdinIsTerminal()
{
#if defined(_WIN32)
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

StdinEchoOff::StdinEchoOff(bool enabled)
{
    if (!enabled || !StdinIsTerminal()) {
        return;
    }
#if defined(_WIN32)
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (in != INVALID_HANDLE_VALUE && GetConsoleMode(in, &mode) != 0 &&
        SetConsoleMode(in, mode & ~static_cast<DWORD>(ENABLE_ECHO_INPUT)) != 0) {
        saved_ = mode;
        changed_ = true;
    }
#else
    termios t{};
    if (tcgetattr(STDIN_FILENO, &t) == 0) {
        saved_ = static_cast<unsigned long>(t.c_lflag);
        t.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        changed_ = tcsetattr(STDIN_FILENO, TCSAFLUSH, &t) == 0;
    }
#endif
}

StdinEchoOff::~StdinEchoOff()
{
    if (!changed_) {
        return;
    }
#if defined(_WIN32)
    SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), static_cast<DWORD>(saved_));
#else
    termios t{};
    if (tcgetattr(STDIN_FILENO, &t) == 0) {
        t.c_lflag = static_cast<tcflag_t>(saved_);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &t);
    }
#endif
}

} // namespace verity::tools
