// verity-worldtool: moves an EOSERV, etheos or REOSERV world into a new 0.0.28 GameServer folder, and checks a server
// folder as the original reads it (Cli.h; docs/server/EOSERV_IMPORT.md 8.3).
#include "tools/world/Cli.h"

#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <shellapi.h>
#endif

namespace {

// The arguments after the program's name, as UTF-8: on Windows from the wide command line, so a path in any script
// reaches the tool as it was typed.
std::vector<std::string> utf8Arguments(int argc, char** argv)
{
#ifdef _WIN32
    (void)argc;
    (void)argv;
    std::vector<std::string> out;
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide == nullptr) {
        return out;
    }
    for (int i = 1; i < count; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(size > 0 ? size - 1 : 0), '\0');
        if (size > 1) {
            WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, text.data(), size, nullptr, nullptr);
        }
        out.push_back(std::move(text));
    }
    LocalFree(static_cast<HLOCAL>(wide));
    return out;
#else
    return std::vector<std::string>(argv + 1, argv + argc);
#endif
}

} // namespace

int main(int argc, char** argv)
{
    try {
        const std::vector<std::string> args = utf8Arguments(argc, argv);
        const int code = verity::tools::world::WorldTool(args, VERITY_VERSION, std::cout, std::cerr);
        std::cout.flush();
        return code;
    } catch (const std::exception& error) {
        // C stdio, which cannot throw here; std::cout and std::cerr write through it (synced with stdio)
        std::fflush(stdout);
        std::fputs("verity-worldtool: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputs("\nexit 1\n", stderr);
        return 1;
    }
}
