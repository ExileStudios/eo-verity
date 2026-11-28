// The 0.0.28 client's own setup.ini parser (Config::LoadSettings, client/game/Configuration.cpp) reading
// presets/0.0.28/setup.ini and the forms the parser accepts: each line upper-cased with its spaces taken out, a switch
// read from its O, N and F letters alone. The 0.3.29K parser has its own test (ConfigTest03.cpp). Built for the
// 0.0.28 tree (client_game_tests).
#include <vcl.h>

#include "Configuration.h"

#include <doctest/doctest.h>

#include <cstdio>
// The legacy prelude's remove(path) macro would rewrite libc++'s std::filesystem::remove declarations on wasm.
#pragma push_macro("remove")
#undef remove
#include <filesystem>
#pragma pop_macro("remove")
#include <fstream>
#include <iterator>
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

const std::string kPresets = VERITY_PRESETS_DIR;

} // namespace

TEST_CASE("0.0.28 setup.ini: the preset gives the site's server and the original's switches")
{
    const std::string text = ReadText(kPresets + "/0.0.28/setup.ini");
    REQUIRE_FALSE(text.empty());
    const SetupIni ini(text);
    Config config;
    // Every line is upper-cased before it is read, the host's value too (a host name's case does not matter).
    CHECK(config.GetHost() == AnsiString("EO.EXAMPLE.ORG"));
    CHECK(config.GetPort() == 443);
    CHECK_FALSE(config.GetFullscreen());
    CHECK_FALSE(config.GetSizeable());
    CHECK_FALSE(config.GetStayOnTop());
    CHECK(config.GetUsePageFlip());
    CHECK(config.GetUseBitBltDraw() == 0);
    CHECK(config.GetPreloadCharacterGfx());
    CHECK(config.GetPreloadMapGfx());
    CHECK(config.GetPreloadTileGfx());
    CHECK(config.GetMusicEnabled() == 0);
    CHECK(config.GetSoundEnabled() == 1);
    CHECK(config.GetMusicAvailable() == 0);
    CHECK(config.GetShowBalloons() == 1);
    CHECK(config.GetShowShadows() == 1);
    CHECK(config.GetFilterEnabled() == 0);
    CHECK(config.GetStrictFilter() == 0);
    CHECK(config.GetLogChat() == 0);
    CHECK(config.GetChatLogPath() == AnsiString("CHATLOG.TXT"));
    CHECK(config.GetAcceptPrivateMessages() == 1);
    CHECK(config.GetAcceptRequests() == 1);
    CHECK(config.GetLanguage() == 0);
    CHECK(config.GetKeyboardLayout() == 0);
    CHECK(config.GetSkipIntro());
    CHECK(config.GetSkipSoftpad());
}

TEST_CASE("0.0.28 setup.ini: keys in any case and spacing, CRLF, and only O, N and F of a switch")
{
    // CRLF lines, the last without an end. "Music=no" keeps N and O: "NO" is not OFF, so the music stays on, as in the
    // original. A language or keyboard out of 0 to 3 is 0.
    const SetupIni ini("[CONNECTION]\r\nhost = play.example.net\r\n P o r t=8080\r\nmusic=no\r\nSOUND = o f f\r\n"
                       "Fullscreen=Off!\r\nLanguage=7\r\nKeyboard=2\r\nfilterall=ON\r\nLogChat=on\r\n"
                       "LogFile=logs/chat.txt\r\nHearWhisper=off\r\nSkipIntro=on");
    Config config;
    CHECK(config.GetHost() == AnsiString("PLAY.EXAMPLE.NET"));
    CHECK(config.GetPort() == 8080);
    CHECK(config.GetMusicEnabled() == 1);
    CHECK(config.GetSoundEnabled() == 0);
    CHECK(config.GetSoundAvailable() == 0);
    CHECK_FALSE(config.GetFullscreen());
    CHECK(config.GetLanguage() == 0);
    CHECK(config.GetKeyboardLayout() == 2);
    CHECK(config.GetStrictFilter() == 1);
    CHECK(config.GetLogChat() == 1);
    CHECK(config.GetChatLogPath() == AnsiString("LOGS/CHAT.TXT"));
    CHECK(config.GetAcceptPrivateMessages() == 0);
    CHECK(config.GetSkipIntro()); // the last line, with no line end
}

TEST_CASE("0.0.28 setup.ini: no Port line is the original's 8078, and every switch keeps its default")
{
    const SetupIni ini("[CONNECTION]\nHost=127.0.0.1\n");
    Config config;
    CHECK(config.GetHost() == AnsiString("127.0.0.1"));
    CHECK(config.GetPort() == 8078);
    CHECK(config.GetFullscreen());
    CHECK(config.GetSizeable());
    CHECK_FALSE(config.GetSkipIntro());
    CHECK(config.GetMusicEnabled() == 1);
    CHECK(config.GetChatLogPath() == AnsiString("chatlog.txt"));
}
