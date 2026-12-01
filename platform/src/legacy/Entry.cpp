// The program's entry: sets up the host, makes the asset folder the working directory (the original ran beside its
// data), and calls the game's WinMain.
//
// Natively: verity_client [asset folder], with VERITY_EXIT_AFTER_MS, VERITY_SCREENSHOT, VERITY_STEPS and VERITY_SHOTS
// for unattended runs (the window is SDL's offscreen one, but in the desktop client). The desktop client's default
// folder is data-0.0.28 (data-0.3.29k for the 0.3.29K program) beside the program, and a missing one is reported in a
// box. On the web the page has put the assets in the virtual file system's /game.
#include <vcl.h>

#include "../host/SdlHost.h"

#include <verity/text/FontLibrary.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
#endif

#if defined(VERITY_TEST_HOOKS)
#include <compat/TestHooks.h>

#include <cstdint>
#include <optional>
#endif

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <stdexcept>
#include <string>

namespace {

#if defined(__EMSCRIPTEN__)
constexpr const char* kDefaultAssetFolder = "/game";
#else
constexpr const char* kDefaultAssetFolder = "assets";
#endif
// The faces the asset step took from GDI (SEMANTICS.md #18), inside the asset folder.
constexpr const char* kFontFolder = "verity/fonts";

#if !defined(__EMSCRIPTEN__)
// What `--version` prints; the release checks each program it packs carries it (tools/release, CheckClientVersion).
constexpr const char kVersionText[] = "EO Verity client " VERITY_CLIENT_VERSION;
#endif

#if defined(__EMSCRIPTEN__)
// An allocation the heap cannot satisfy: where it came from (the wasm stack, named when the build keeps the names),
// printed once before operator new throws std::bad_alloc, so the crash report says which code asked.
// clang-format off
EM_JS(void, PrintAllocationStack, (), {
    console.error('verity: allocation failed at\n' + new Error().stack);
});
// clang-format on

void OnAllocationFailure()
{
    PrintAllocationStack();
    std::set_new_handler(nullptr); // operator new now throws std::bad_alloc
}
#endif

std::string Environment(const char* name)
{
    const char* value = std::getenv(name); // NOLINT(concurrency-mt-unsafe): read once at start-up
    return value ? value : "";
}

#if defined(VERITY_TEST_HOOKS)
#if defined(__EMSCRIPTEN__)
// The page's ?seed=N, or -1.
// clang-format off
EM_JS(double, PageRandomSeed, (), {
    const seed = new URLSearchParams(location.search).get('seed');
    return seed !== null && /^[0-9]+$/.test(seed) ? Number(seed) : -1;
});
// clang-format on
#endif

// Test builds only: a fixed seed for every randomize() (VERITY_RANDOM_SEED natively, ?seed=N on the page), so two runs
// of a flow draw the same numbers and can be compared frame by frame (tests/e2e/probe-compare.mjs).
void UseFixedRandomSeed()
{
#if defined(__EMSCRIPTEN__)
    const double page_seed = PageRandomSeed();
    if (page_seed < 0)
        return;
    const auto seed = static_cast<std::uint32_t>(page_seed);
#else
    const std::string value = Environment("VERITY_RANDOM_SEED");
    if (value.empty())
        return;
    const auto seed = static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
#endif
    compat::test::SetSeedSource([seed]() -> std::optional<std::uint32_t> { return seed; });
    std::fprintf(stderr, "verity: test build: every randomize() seeds %u\n", static_cast<unsigned>(seed));
}
#endif

} // namespace

int main(int argc, char** argv)
{
#if defined(__EMSCRIPTEN__)
    std::set_new_handler(OnAllocationFailure);
#endif
#if defined(VERITY_TEST_HOOKS)
    UseFixedRandomSeed();
#endif
#if !defined(__EMSCRIPTEN__)
    if (argc == 2 && std::string(argv[1]) == "--version") {
        std::printf("%s\n", kVersionText);
        return 0;
    }
#endif
    verity::host::SdlHost::Options options;
    const std::string exit_after = Environment("VERITY_EXIT_AFTER_MS");
    if (!exit_after.empty())
        options.exit_after_ms = std::strtoull(exit_after.c_str(), nullptr, 10);
    options.screenshot_path = Environment("VERITY_SCREENSHOT");
    if (!options.screenshot_path.empty())
        options.screenshot_path = std::filesystem::absolute(options.screenshot_path).string();
#if !defined(__EMSCRIPTEN__)
    // VERITY_STEPS: the one file it names, read before the data folder becomes the working directory; nothing else is
    // read for it, and nothing at all without it.
    const std::string steps = Environment("VERITY_STEPS");
    if (!steps.empty()) {
        std::ifstream file(steps, std::ios::binary);
        if (!file) {
            std::fprintf(stderr, "verity: cannot read VERITY_STEPS %s\n", steps.c_str());
            return 1;
        }
        try {
            options.steps = verity::host::ParseSteps(
                std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()));
        } catch (const std::runtime_error& e) {
            std::fprintf(stderr, "verity: %s\n", e.what());
            return 1;
        }
    }
    options.shots_folder = Environment("VERITY_SHOTS");
    if (!options.shots_folder.empty())
        options.shots_folder = std::filesystem::absolute(options.shots_folder).string();
#endif

    std::string assets = argc > 1 ? argv[1] : Environment("VERITY_ASSETS");
#if defined(VERITY_DESKTOP_CLIENT)
    if (assets.empty())
        assets = verity::host::SdlHost::DefaultDataFolder(argc > 0 ? argv[0] : "");
#endif
    if (assets.empty())
        assets = kDefaultAssetFolder;
    std::error_code error;
    std::filesystem::current_path(assets, error);
    if (error) {
        std::fprintf(stderr, "verity: cannot open the asset folder %s: %s\n", assets.c_str(), error.message().c_str());
#if defined(VERITY_DESKTOP_CLIENT)
        verity::host::SdlHost::ShowStartupError(
            "Endless Online", "The game data folder was not found:\n\n" + assets +
                                  "\n\nQUICKSTART.md, beside the program, says how to make it from your own copy of "
                                  "the game.");
#endif
        return 1;
    }
#if defined(VERITY_DESKTOP_CLIENT)
    // The program file the original sat beside its data (Application->ExeName is .\Endless.exe), as the page writes
    // it (verity-loader.js, placeFiles): 0.3.29K's start-up check (FileController::VerifyFiles) looks for it first and
    // stops with its file protection error when it is not there. An empty file: only its name is checked. The data
    // folder is the one verity-assets made, never the game's own folder, which holds the real program.
    if (!std::filesystem::exists("Endless.exe", error))
        std::ofstream("Endless.exe", std::ios::binary);
#endif

    if (verity::text::FontLibrary::Instance().LoadFolder(kFontFolder) == 0)
        std::fprintf(stderr, "verity: no fonts in %s/%s; text will not be drawn\n", assets.c_str(), kFontFolder);

    verity::host::SdlHost host(options);
    if (!host.ok()) {
        std::fprintf(stderr, "verity: %s\n", host.error().c_str());
        return 1;
    }
    verity::host::SetCurrent(&host);
    char command_line[] = "";
    const int result = WinMain(nullptr, nullptr, command_line, SW_SHOWNORMAL);
    std::fprintf(stderr, "verity: exit %d after %llu frames\n", result,
                 static_cast<unsigned long long>(host.frames_presented()));
    verity::host::SetCurrent(nullptr);
    return result;
}
