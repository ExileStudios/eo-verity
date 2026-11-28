// verity-branding: EO Verity's branding files (branding/brand.md). The PNGs are rendered from what it writes by
// headless Chrome (branding/tools/render_all.sh).
//
//   verity-branding [--root DIR] svg
//       writes every SVG of the identity (Artwork.h) and prints "ok"
//   verity-branding [--root DIR] release-header [VERSION|--template]
//       writes release/release-header-VERSION.svg, or release/release-header-template.svg (--template, the
//       default), and prints "ok"; VERSION may use 0-9 . - and the letters of RELEASE
//   verity-branding [--root DIR] frame SHOT.png OUT.png [CAPTION]
//       writes work/_frame.html, the frame around the screenshot (Png.h), and prints its size as "W H" for the
//       renderer; OUT.png is the renderer's, not read here
//   verity-branding ico OUT.ico PNG...
//       packs the PNGs into OUT.ico, each byte for byte
//
// DIR is the branding folder the files are written in, default `branding` in the current folder (run from the
// repository's root); paths given on the command line are the current folder's. Every error exits 1.
#include "Artwork.h"
#include "Png.h"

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
    LocalFree(wide);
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

constexpr const char* kUsage = "usage: verity-branding [--root DIR] svg | release-header [VERSION|--template] | "
                               "frame SHOT.png OUT.png [CAPTION] | ico OUT.ico PNG...";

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
        verity::tools::WriteFile(PathOf(args[0]), PackIco(std::move(images)));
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
        if (args.empty() || args.size() > 3) {
            throw std::runtime_error("usage: verity-branding [--root DIR] frame SHOT.png OUT.png [CAPTION]");
        }
        const fs::path shot = PathOf(args[0]);
        const std::string caption = args.size() > 2 ? verity::tools::AsUtf8(args[2]) : "";
        PngSize size;
        try {
            size = ReadPngSize(verity::tools::ReadFile(shot));
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(args[0] + ": " + e.what());
        }
        const FramePage page = MakeFrame(size, FileUrl(shot), caption);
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
