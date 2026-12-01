// verity-release: the release packages (Release.h), the free fonts they carry (Fonts.h) and the fonts' comparison
// with the original's (FontCompare.h). Run from the repository's root:
//
//   verity-release [--out DIR] [--no-build] [--no-linux] [--verify PACKAGE [PACKAGE ...]]
//   verity-release lxc [--out DIR] [--no-build]
//   verity-release fonts OUT [--fontgen EXE | --faces DIR]
//   verity-release font-compare ORIGINAL OTHER [--png FILE] [--json FILE]
//
// lxc makes the LXC template and its Incus metadata alone (default out/release-lxc/packages, with their SHA256SUMS),
// from the Linux programs: built in Docker first, or with --no-build those already in out/release-linux-bin. A whole
// release of 1.3.0 or later makes them too, beside the Linux packages.
// --no-build packs what is already built (build/windows-clang-release/server, build/client-web-release-operator,
// build/client-web-release-operator-0.3.29k, out/release-linux-bin, build/client-native-release/verity_fontgen.exe);
// the fonts are drawn again. --no-linux makes no Linux package (no Docker on this machine). --verify checks packages
// already made, with the checks packing makes, and builds nothing. Every child process runs at Idle priority with no
// console window; the builds need what the gates need (VCPKG_ROOT, the LLVM toolchain on PATH, Visual Studio, emsdk
// and, for Linux, Docker). Exit 1 when the release or a check fails, 2 for a command line it does not take.
#include "FontCompare.h"
#include "Fonts.h"
#include "Release.h"

#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Print(const std::string& text, std::FILE* to)
{
    std::fwrite(text.data(), 1, text.size(), to);
    std::fflush(to);
}

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    namespace release = verity::release;
    const fs::path repo = fs::current_path();
    if (!fs::is_regular_file(repo / "VERSION") || !fs::is_directory(repo / "tools" / "release")) {
        throw std::runtime_error("no VERSION and tools/release here: run from the repository's root");
    }
    std::vector<std::string> arguments(argv + 1, argv + argc);
    try {
        if (!arguments.empty() && arguments[0] == "fonts") {
            return release::fonts::FontsCommand({arguments.begin() + 1, arguments.end()}, repo);
        }
        if (!arguments.empty() && arguments[0] == "font-compare") {
            return release::fontcompare::CompareCommand({arguments.begin() + 1, arguments.end()});
        }
        const release::Options options = release::ParseOptions(arguments);
        if (options.help) {
            Print(release::Usage(), stdout);
            return 0;
        }
        return release::Release(options, release::Layout(repo),
                                [](const std::string& line) { Print(line + "\n", stdout); });
    } catch (const std::invalid_argument& e) {
        Print(release::Usage(), stderr);
        throw verity::tools::ExitError(e.what(), 2);
    } catch (const release::ReleaseError& e) {
        throw verity::tools::ExitError(std::string("FAILED: ") + e.what(), 1);
    }
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-release", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
