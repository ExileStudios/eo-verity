// The child of child_test.cpp: each line read from stdin is written back as "out: LINE" on stdout and "err: LINE" on
// stderr; "exit N" ends it with code N, "hang" stops reading (it then waits until it is killed), "spin MS" works until
// it has used MS milliseconds of CPU time, "busy MS" works for MS milliseconds by the clock and "sleep MS" waits MS
// milliseconds without using any CPU (each then echoes its line), and the end of its stdin ends it with code 7, after
// "bye" on stderr with no line end.
//
// "spin" counts its own CPU time, not the clock: on a busy machine a low-priority child gets only part of a core, and a
// spin by the clock would then use less CPU than it was asked for (child_test measures that CPU time). "busy" ends by
// the clock however little CPU it got: a start-up that works for a set time (the flows' server_test).
#include <chrono>
#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX // MinGW's libstdc++ defines it
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <time.h>
#endif

namespace {

// This process's CPU time (user and kernel), in milliseconds.
long long CpuMilliseconds()
{
#ifdef _WIN32
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user) == 0) {
        return 0;
    }
    const auto ticks = [](const FILETIME& t) {
        return static_cast<long long>((static_cast<unsigned long long>(t.dwHighDateTime) << 32U) | t.dwLowDateTime);
    };
    return (ticks(kernel) + ticks(user)) / 10000; // 100 ns ticks
#else
    timespec now{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
    return static_cast<long long>(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
#endif
}

// main's body, apart so that main can report what escapes it.
int Echo()
{
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.rfind("exit ", 0) == 0) {
            return std::stoi(line.substr(5));
        }
        if (line == "hang") {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
        if (line.rfind("spin ", 0) == 0) {
            const long long end = CpuMilliseconds() + std::stoi(line.substr(5));
            volatile unsigned long long work = 0;
            while (CpuMilliseconds() < end) {
                work = work + 1;
            }
        }
        if (line.rfind("busy ", 0) == 0) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::stoi(line.substr(5)));
            volatile unsigned long long work = 0;
            while (std::chrono::steady_clock::now() < end) {
                work = work + 1;
            }
        }
        if (line.rfind("sleep ", 0) == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(std::stoi(line.substr(6))));
        }
        std::cout << "out: " << line << "\n" << std::flush;
        std::cerr << "err: " << line << "\n" << std::flush; // CRLF on Windows, where stderr is in text mode
    }
    std::cerr << "bye" << std::flush;
    return 7;
}

} // namespace

int main()
{
    try {
        return Echo();
    } catch (const std::exception& error) {                     // a malformed command ("exit x")
        std::fprintf(stderr, "child_echo: %s\n", error.what()); // stdio: a stream's flush could throw here
        return 2;
    }
}
