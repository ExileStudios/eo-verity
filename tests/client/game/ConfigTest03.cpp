// The 0.3.29K client's own setup.ini parser (Config::LoadSettings, client/game-0.3.29k/Configuration.cpp) reading
// presets/0.3.29k/setup.ini, the 0.0.28 preset and the forms the parser accepts. Built for the 0.3.29K tree only
// (client_game_tests_0329k).
#include <vcl.h>

#include "Configuration.h"
#include "WindowScale.h"

#include <doctest/doctest.h>

#include <cstdio>
// The legacy prelude's remove(path) macro (compat/core/vcl/legacy_prelude.h) would rewrite libc++'s
// std::filesystem::remove declarations on wasm, so the header comes in without it.
#pragma push_macro("remove")
#undef remove
#include <filesystem>
#pragma pop_macro("remove")
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

namespace {

std::string ReadText(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The settings file the client reads, ./config/setup.ini, holding `text` while it lives; gone afterwards.
class SetupIni {
public:
    explicit SetupIni(const std::string& text)
    {
        std::filesystem::create_directories("config");
        std::ofstream("config/setup.ini", std::ios::binary) << text;
    }
    ~SetupIni() { (std::remove)("config/setup.ini"); }
    SetupIni(const SetupIni&) = delete;
    SetupIni& operator=(const SetupIni&) = delete;
};

// The KEY=VALUE lines of a settings file: the lines the parser does not skip (empty, # or [ first).
int KeyLines(const std::string& text)
{
    std::istringstream lines(text);
    int count = 0;
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty() && line[0] != '#' && line[0] != '[')
            ++count;
    }
    return count;
}

// Every value a Config gives the game, but the connection's.
void CheckSameSettings(Config& a, Config& b)
{
    CHECK(a.GetDDrawHardware() == b.GetDDrawHardware());
    CHECK(a.GetFullscreen() == b.GetFullscreen());
    CHECK(a.GetLighting() == b.GetLighting());
    CHECK(a.GetSkipIntro() == b.GetSkipIntro());
    CHECK(a.GetSkipSoftpad() == b.GetSkipSoftpad());
    CHECK(a.GetUsePageFlip() == b.GetUsePageFlip());
    CHECK(a.GetUseBitBltDraw() == b.GetUseBitBltDraw());
    CHECK(a.GetMusicVolume() == b.GetMusicVolume());
    CHECK(a.GetSoundVolume() == b.GetSoundVolume());
    CHECK(a.GetSoundBuffers() == b.GetSoundBuffers());
    CHECK(a.GetStayOnTop() == b.GetStayOnTop());
    CHECK(a.GetForceClientSize() == b.GetForceClientSize());
    CHECK(a.GetSizeable() == b.GetSizeable());
    CHECK(a.GetScale() == b.GetScale());
    CHECK(a.GetWindowPosition().x == b.GetWindowPosition().x);
    CHECK(a.GetAutoOpenInventory() == b.GetAutoOpenInventory());
    CHECK(a.GetExtendedTooltip() == b.GetExtendedTooltip());
    CHECK(a.GetElementalIcons() == b.GetElementalIcons());
    CHECK(a.GetHotkeyNotifications() == b.GetHotkeyNotifications());
    CHECK(a.GetStatusWidget() == b.GetStatusWidget());
    CHECK(a.GetAutoDropDamageBar() == b.GetAutoDropDamageBar());
    CHECK(a.GetAutoDropRecoverBar() == b.GetAutoDropRecoverBar());
    CHECK(a.GetAutoDropExpBar() == b.GetAutoDropExpBar());
    CHECK(a.GetMinimapMode() == b.GetMinimapMode());
    CHECK(a.GetRadarPosition() == b.GetRadarPosition());
    CHECK(a.GetMinimapIcons() == b.GetMinimapIcons());
    CHECK(a.GetMinimapGrid() == b.GetMinimapGrid());
    CHECK(a.GetRadarCoords() == b.GetRadarCoords());
    CHECK(a.GetPreloadCharacterGfx() == b.GetPreloadCharacterGfx());
    CHECK(a.GetPreloadMapGfx() == b.GetPreloadMapGfx());
    CHECK(a.GetPreloadTileGfx() == b.GetPreloadTileGfx());
    CHECK(a.GetLanguage() == b.GetLanguage());
    CHECK(a.GetKeyboardLayout() == b.GetKeyboardLayout());
    CHECK(a.GetWasdKeys() == b.GetWasdKeys());
    CHECK(a.GetAlwaysGhost() == b.GetAlwaysGhost());
    CHECK(a.GetBuildVersion() == b.GetBuildVersion());
    CHECK(a.GetAutoAccountName() == b.GetAutoAccountName());
    CHECK(a.GetForceBuffer() == b.GetForceBuffer());
    CHECK(a.GetFilterEnabled() == b.GetFilterEnabled());
    CHECK(a.GetStrictFilter() == b.GetStrictFilter());
    CHECK(a.GetLogChat() == b.GetLogChat());
    CHECK(a.GetAcceptPrivateMessages() == b.GetAcceptPrivateMessages());
    CHECK(a.GetAcceptRequests() == b.GetAcceptRequests());
    CHECK(a.GetIdleDisconnect() == b.GetIdleDisconnect());
    CHECK(a.GetShowBalloons() == b.GetShowBalloons());
    CHECK(a.GetShowBalloonName() == b.GetShowBalloonName());
    CHECK(a.GetShowShadows() == b.GetShowShadows());
    CHECK(a.GetChatLogPath() == b.GetChatLogPath());
    CHECK(a.GetDefaultColor() == b.GetDefaultColor());
    CHECK(a.GetNpcColor() == b.GetNpcColor());
    CHECK(a.GetGroupColor() == b.GetGroupColor());
    CHECK(a.GetDebug() == b.GetDebug());
    CHECK(a.GetShowGridCursor() == b.GetShowGridCursor());
}

const std::string kPresets = VERITY_PRESETS_DIR;

} // namespace

TEST_CASE("0.3.29K setup.ini: the preset reads every key, each at the client's own default")
{
    (std::remove)("config/setup.ini");
    Config defaults; // no file: Config::Config's values
    CHECK_FALSE(defaults.settings_loaded);
    CHECK(defaults.GetPort() == 8078);

    const std::string text = ReadText(kPresets + "/0.3.29k/setup.ini");
    REQUIRE_FALSE(text.empty());
    const SetupIni ini(text);
    Config preset;
    CHECK(preset.settings_loaded);
    // Every KEY=VALUE line is one the parser knows and reads.
    CHECK(preset.settings_read == KeyLines(text));
    CHECK(preset.GetHost() == AnsiString("eo.example.org"));
    CHECK(preset.GetPort() == 443);
    CheckSameSettings(preset, defaults);
    // The theme gets its ".ini" once a file was read (LoadSettings' end), the empty name too, as in K.
    CHECK(defaults.GetThemeFile() == AnsiString(""));
    CHECK(preset.GetThemeFile() == AnsiString(".ini"));
}

TEST_CASE("0.3.29K setup.ini: a 0.0.28 settings file reads, its keys meaning the same")
{
    const std::string text = ReadText(kPresets + "/0.0.28/setup.ini");
    REQUIRE_FALSE(text.empty());
    const SetupIni ini(text);
    Config config;
    CHECK(config.settings_loaded);
    CHECK(config.settings_read > 0);
    CHECK(config.GetHost().Length() > 0);
    CHECK(config.GetPort() > 0);
}

TEST_CASE("0.3.29K setup.ini: keys in any case and spacing, switches, volumes, limits and unreadable values")
{
    // CRLF lines, the last without an end; a value the parser cannot read keeps the default.
    const SetupIni ini("[CONNECTION]\r\nhost = play.example.net\r\n Po rt=8080\r\n# Music=0\r\nmusic=off\r\n"
                       "SOUND=250\r\nLighting=x\r\nFullscreen=1\r\nSizeable=0\r\nScale=9\r\nSoundBuffers=0\r\n"
                       "Language=7\r\nPosition=12,34\r\nDefaultColor=default\r\nNpcColor=3\r\nThemeFile=dark");
    Config config;
    CHECK(config.settings_loaded);
    CHECK(config.GetHost() == AnsiString("play.example.net"));
    CHECK(config.GetPort() == 8080);
    CHECK(config.GetMusicVolume() == 0);   // off
    CHECK(config.GetSoundVolume() == 100); // at most 100
    CHECK(config.GetLighting() == 2);      // unreadable: the default
    CHECK(config.GetFullscreen() == 1);
    CHECK(config.GetSizeable() == 0);
#if defined(__EMSCRIPTEN__)
    CHECK(config.GetScale() == 1); // the browser: always 1 (A041)
#else
    CHECK(config.GetScale() == 4); // 1 to 4
#endif
    // SoundBuffers is read as a volume, as in K: 0 is a switch (off, 0), then kept to 2 to 6; 1 would be "on", 100,
    // and so 6.
    CHECK(config.GetSoundBuffers() == 2);
    CHECK(config.GetLanguage() == 0); // out of range: back to 0
    CHECK(config.GetWindowPosition().x == 12);
    CHECK(config.GetWindowPosition().y == 34);
    CHECK(config.GetDefaultColor() == 0);
    CHECK(config.GetNpcColor() == 3);
    CHECK(config.GetThemeFile() == AnsiString("dark.ini"));
}

TEST_CASE("A041: a saved Scale is the window's on the desktop; the browser keeps 1 and offers no Size")
{
    const SetupIni ini("[WINDOWED MODE]\r\nScale=2\r\n");
    Config config;
    CHECK(config.settings_loaded);
#if defined(__EMSCRIPTEN__)
    // The page sizes and zooms the 640 x 480 frame: a player's 2x from before is drawn at 1, and TMainForm's
    // constructor leaves the Size submenu out of the window menu (VerityWindowScale(4) > 1 is false).
    CHECK(config.GetScale() == 1);
    CHECK(VerityWindowScale(4) == 1);
#else
    CHECK(config.GetScale() == 2);
    CHECK(VerityWindowScale(4) == 4);
#endif
    for (int scale = 1; scale <= 4; ++scale) {
        CAPTURE(scale);
#if defined(__EMSCRIPTEN__)
        CHECK(VerityWindowScale(scale) == 1);
#else
        CHECK(VerityWindowScale(scale) == scale);
#endif
    }
}
