// The process's standard input as a terminal: whether it is one, and its echo turned off while a secret is typed.
#pragma once

namespace verity::tools {

// True when standard input is a terminal (a console on Windows), not a pipe or a file.
bool StdinIsTerminal();

// While it lives, what is typed at the terminal on standard input is not shown; its destructor puts the echo back.
// With `enabled` false, or when standard input is no terminal, it does nothing.
class StdinEchoOff {
public:
    explicit StdinEchoOff(bool enabled);
    ~StdinEchoOff();
    StdinEchoOff(const StdinEchoOff&) = delete;
    StdinEchoOff& operator=(const StdinEchoOff&) = delete;
    StdinEchoOff(StdinEchoOff&&) = delete;
    StdinEchoOff& operator=(StdinEchoOff&&) = delete;

private:
    bool changed_ = false;
    unsigned long saved_ = 0; // the console mode (Windows) or the termios c_lflag (POSIX) to put back
};

} // namespace verity::tools
