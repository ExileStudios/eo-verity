// verity-branding: EO Verity's branding files (branding/brand.md). The PNGs are rendered from what it writes by
// headless Chrome (branding/tools/render_all.sh).
//
//   verity-branding [--root DIR] svg
//       writes every SVG of the identity (Artwork.h) and prints "ok"
//   verity-branding [--root DIR] release-header [VERSION|--template]
//       writes release/release-header-VERSION.svg, or release/release-header-template.svg (--template, the
//       default), and prints "ok"; VERSION may use 0-9 . - and the letters of RELEASE
//   verity-branding [--root DIR] frame --chrome terminal|browser|none [--tool NAME] [--title TEXT] [--url HOST]
//                   [--cols N] [--rows N] [--prompt TEXT] INPUT
//       writes work/_frame.html, INPUT in the window a desktop shows it in (Frame.h): a terminal's transcript (a
//       text file), or a browser's or a phone's screenshot (a PNG), and prints the page's size as "W H" for the
//       renderer (tools/shot.sh; at scale 2 for @2x)
//   verity-branding ico OUT.ico PNG...
//       packs the PNGs into OUT.ico, each byte for byte
//   verity-branding faces FONTS [OUT]
//       checks Inter's static TTFs in FONTS (Inter-Medium.ttf, Inter-SemiBold.ttf: Face.h, kInterFonts) by SHA-256
//       and writes OUT (default tools/branding/InterOutlines.cpp) with the glyphs of the strip's words, then "ok"
//
// DIR is the branding folder the files are written in, default `branding` in the current folder (run from the
// repository's root); paths given on the command line are the current folder's. Every error exits 1.
#include "Artwork.h"
#include "Face.h"
#include "Frame.h"
#include "Png.h"
#include "Sfnt.h"

#include "verity/tools/Sha256.h"
#include "verity/tools/Text.h"
#include "verity/tools/ToolMain.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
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

namespace fs = std::filesystem;
using namespace verity::branding;

// The arguments after the program's name, as UTF-8: on Windows from the wide command line, so a path or a caption
// outside the ANSI code page reaches the tool as it was typed.
std::vector<std::string> Utf8Arguments(int argc, char** argv)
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

// The path an argument names (UTF-8).
fs::path PathOf(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

constexpr const char* kUsage =
    "usage: verity-branding [--root DIR] svg | release-header [VERSION|--template] | "
    "frame --chrome terminal|browser|none [options] INPUT | ico OUT.ico PNG... | faces FONTS [OUT]";
constexpr const char* kFrameUsage =
    "usage: verity-branding [--root DIR] frame --chrome terminal|browser|none [--tool server|dbtool|worldtool|assets|"
    "client] [--title TEXT] [--url HOST] [--cols N] [--rows N] [--prompt TEXT] INPUT";

void Print(const std::string& text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
}

void Write(const fs::path& root, const GeneratedFile& file)
{
    const fs::path path = root / fs::path(file.path);
    fs::create_directories(path.parent_path());
    verity::tools::WriteFile(path, file.text);
}

// The file:/// URL of `path` as Chrome reads it: absolute, '/'-separated, UTF-8.
std::string FileUrl(const fs::path& path)
{
    const std::u8string text = fs::absolute(path).lexically_normal().u8string();
    std::string url(text.begin(), text.end());
    std::replace(url.begin(), url.end(), '\\', '/');
    return "file:///" + url;
}

// A whole number of at least `least` for `flag`
int Count(const std::string& flag, const std::string& value, int least)
{
    std::size_t used = 0;
    int n = 0;
    try {
        n = std::stoi(value, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used != value.size() || value.empty() || n < least || n > 1000) {
        throw std::runtime_error(flag + " takes a whole number from " + std::to_string(least) + " to 1000, got '" +
                                 value + "'");
    }
    return n;
}

// The frame's page for the command line after "frame"
FramePage Frame(const std::vector<std::string>& args)
{
    FrameOptions options;
    std::string chrome;
    std::string input;
    bool terminalOnly = false; // --cols, --rows or --prompt given
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) {
            if (!input.empty()) {
                throw std::runtime_error(kFrameUsage);
            }
            input = a;
            continue;
        }
        if (i + 1 == args.size()) {
            throw std::runtime_error(a + " needs a value\n" + kFrameUsage);
        }
        const std::string& v = args[++i];
        if (a == "--chrome") {
            chrome = v;
        } else if (a == "--tool") {
            ToolProgram(v); // one of the family
            options.tool = v;
        } else if (a == "--title") {
            options.title = verity::tools::AsUtf8(v);
        } else if (a == "--url") {
            options.url = verity::tools::AsUtf8(v);
        } else if (a == "--cols") {
            options.cols = Count(a, v, 1);
            terminalOnly = true;
        } else if (a == "--rows") {
            options.rows = Count(a, v, 0);
            terminalOnly = true;
        } else if (a == "--prompt") {
            options.prompt = verity::tools::AsUtf8(v);
            terminalOnly = true;
        } else {
            throw std::runtime_error("unknown option " + a + "\n" + kFrameUsage);
        }
    }
    if (input.empty() || chrome.empty()) {
        throw std::runtime_error(kFrameUsage);
    }
    if (chrome == "terminal") {
        options.chrome = Chrome::Terminal;
        return MakeTerminalFrame(options, verity::tools::AsUtf8(verity::tools::ReadFile(PathOf(input))));
    }
    if (chrome != "browser" && chrome != "none") {
        throw std::runtime_error("--chrome must be terminal, browser or none, got '" + chrome + "'");
    }
    if (terminalOnly) {
        throw std::runtime_error("--cols, --rows and --prompt are the terminal's");
    }
    options.chrome = chrome == "browser" ? Chrome::Browser : Chrome::None;
    PngSize size;
    try {
        size = ReadPngSize(verity::tools::ReadFile(PathOf(input)));
    } catch (const std::runtime_error& e) {
        throw std::runtime_error(input + ": " + e.what());
    }
    return MakeImageFrame(options, size, FileUrl(PathOf(input)));
}

int Run(int argc, char** argv)
{
    std::vector<std::string> args = Utf8Arguments(argc, argv);
    std::string rootName = "branding";
    if (args.size() >= 2 && args[0] == "--root") {
        rootName = args[1];
        args.erase(args.begin(), args.begin() + 2);
    }
    const fs::path root = PathOf(rootName);
    if (args.empty()) {
        throw std::runtime_error(kUsage);
    }
    const std::string command = args[0];
    args.erase(args.begin());
    if (command == "ico") {
        if (args.size() < 2) {
            throw std::runtime_error("usage: verity-branding ico OUT.ico PNG...");
        }
        std::vector<IcoImage> images;
        for (auto it = args.begin() + 1; it != args.end(); ++it) {
            images.push_back({*it, verity::tools::ReadFile(PathOf(*it))});
        }
        verity::tools::WriteFile(PathOf(args[0]), PackIco(images));
        return 0;
    }
    if (command == "faces") {
        if (args.empty() || args.size() > 2) {
            throw std::runtime_error("usage: verity-branding faces FONTS [OUT]");
        }
        std::vector<Sfnt> fonts;
        fonts.reserve(kInterFonts.size());
        for (const PinnedFont& pin : kInterFonts) {
            std::string bytes = verity::tools::ReadFile(PathOf(args[0]) / PathOf(std::string(pin.file)));
            const std::string sha256 = verity::tools::Sha256Hex(bytes);
            if (sha256 != pin.sha256) {
                throw std::runtime_error(std::string(pin.file) + " is not Inter 4.1's (SHA-256 " + sha256 + ")");
            }
            fonts.emplace_back(std::move(bytes));
        }
        std::vector<LoadedFont> loaded;
        loaded.reserve(fonts.size());
        for (std::size_t i = 0; i < fonts.size(); ++i) {
            loaded.push_back({kInterFonts[i], &fonts[i]});
        }
        // the strip's words, and I, l and 1 (the test that they stay distinct)
        std::u32string characters = U"Il1";
        for (const std::string_view text : StripTexts()) {
            characters += Utf32(text);
        }
        verity::tools::WriteFile(PathOf(args.size() == 2 ? args[1] : "tools/branding/InterOutlines.cpp"),
                                 FaceSource(loaded, characters));
        Print("ok\n");
        return 0;
    }
    if (!fs::is_directory(root)) {
        throw std::runtime_error("no branding folder at " + rootName +
                                 ": run from the repository's root, or give it with --root");
    }
    if (command == "svg") {
        if (!args.empty()) {
            throw std::runtime_error("usage: verity-branding [--root DIR] svg");
        }
        for (const GeneratedFile& file : Artwork()) {
            Write(root, file);
        }
        Print("ok\n");
        return 0;
    }
    if (command == "release-header") {
        if (args.size() > 1) {
            throw std::runtime_error("usage: verity-branding [--root DIR] release-header [VERSION|--template]");
        }
        const std::string version = args.empty() ? "--template" : args[0];
        Write(root, version == "--template" ? ReleaseHeaderTemplate() : ReleaseHeader(version));
        Print("ok\n");
        return 0;
    }
    if (command == "frame") {
        const FramePage page = Frame(args);
        fs::create_directories(root / "work");
        verity::tools::WriteFile(root / "work" / "_frame.html", page.html);
        Print(std::to_string(page.width) + " " + std::to_string(page.height) + "\n");
        return 0;
    }
    throw std::runtime_error(kUsage);
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-branding", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
