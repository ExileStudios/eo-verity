// For the page (client/web/verity-game-settings.js), in every browser build: after each pass, the settings a player
// changes in game, as the setup.ini lines that would set them (Config::LoadSettings' keys, both trees' spellings), one
// `Key=value` a line. On a change the window gets a
//   verity-game-settings event, detail { lines: string }
// and Module.verityGameSettings holds the same text. The page keeps what the player changed in the browser's storage
// and adds those lines to the site's setup.ini before the game starts again, so the game reads them back with its own
// parser (docs/client/SETUP_INI.md, "What the browser keeps"). The settings are the settings panel's ten switches
// (Ctrl_settings.cpp, both trees) and, in 0.3.29K, the window menu's Widget, Minimap and Game items (TMainForm.cpp
// WMSysCommand 174-194; Size is not offered in the browser, A041). It reads the game's Config with its own getters
// and changes nothing.
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__)

#include "Configuration.h"
#include "Tmainform.h"

#include <verity/legacy/Loop.h>

#include <emscripten/em_js.h>

#include <string>
#include <vector>

// clang-format off
EM_JS(void, ShowGameSettings, (const char* lines), {
    const text = UTF8ToString(lines);
    Module.verityGameSettings = text;
    window.dispatchEvent(new CustomEvent('verity-game-settings', { detail: { lines: text } }));
});
// clang-format on

namespace {

struct Setting {
    const char* key;
    bool on_off; // written on/off; otherwise the number
    int value;
};

// The settings as the game holds them now, in the order the page writes them.
std::vector<Setting> CurrentSettings(Config& config)
{
#if defined(VERITY_GAME_0329K)
    // 0.3.29K reads Sound and Music as a volume (ReadVolume: 0 to 100; the panel steps 100, 0, 50).
    return {
        {"Sound", false, config.GetSoundVolume()},
        {"Music", false, config.GetMusicVolume()},
        {"Keyboard", false, config.GetKeyboardLayout()},
        {"Language", false, config.GetLanguage()},
        {"HearWhisper", true, config.GetAcceptPrivateMessages() ? 1 : 0},
        {"ShowBaloons", true, config.GetShowBalloons() ? 1 : 0},
        {"ShowShadows", true, config.GetShowShadows() ? 1 : 0},
        {"Filter", true, config.GetFilterEnabled() ? 1 : 0},
        {"FilterAll", true, config.GetStrictFilter() ? 1 : 0},
        {"LogChat", true, config.GetLogChat() ? 1 : 0},
        {"Interaction", true, config.GetAcceptRequests() ? 1 : 0},
        {"StatusWidget", false, config.GetStatusWidget()},
        {"MinimapMode", false, config.GetMinimapMode()},
        {"MinimapIcons", true, config.GetMinimapIcons() ? 1 : 0},
        {"MinimapGrid", true, config.GetMinimapGrid() ? 1 : 0},
        {"AutoDropGamebarsDamage", true, config.GetAutoDropDamageBar() ? 1 : 0},
        {"AutoDropGamebarsRecover", true, config.GetAutoDropRecoverBar() ? 1 : 0},
        {"AutoDropGamebarsExp", true, config.GetAutoDropExpBar() ? 1 : 0},
        {"ElementalIcons", true, config.GetElementalIcons() ? 1 : 0},
        {"ExtendedTooltip", true, config.GetExtendedTooltip() ? 1 : 0},
        {"ShowBaloonName", true, config.GetShowBalloonName() ? 1 : 0},
        {"ShowGridCursor", true, config.GetShowGridCursor() ? 1 : 0},
        {"WasdKeys", true, config.GetWasdKeys() ? 1 : 0},
        {"AlwaysGhost", true, config.GetAlwaysGhost() ? 1 : 0},
    };
#else
    return {
        {"Sound", true, config.GetSoundEnabled() ? 1 : 0},
        {"Music", true, config.GetMusicEnabled() ? 1 : 0},
        {"Keyboard", false, config.GetKeyboardLayout()},
        {"Language", false, config.GetLanguage()},
        {"HearWhisper", true, config.GetAcceptPrivateMessages() ? 1 : 0},
        {"ShowBaloons", true, config.GetShowBalloons() ? 1 : 0},
        {"ShowShadows", true, config.GetShowShadows() ? 1 : 0},
        {"Filter", true, config.GetFilterEnabled() ? 1 : 0},
        {"FilterAll", true, config.GetStrictFilter() ? 1 : 0},
        {"LogChat", true, config.GetLogChat() ? 1 : 0},
        {"Interaction", true, config.GetAcceptRequests() ? 1 : 0},
    };
#endif
}

std::vector<int> last_values;

void PublishSettings()
{
    // The form's members are there once FormCreate has made the controllers (the Config comes first).
    if (!MainForm || !MainForm->config || !MainForm->animation)
        return;
    const std::vector<Setting> settings = CurrentSettings(*MainForm->config);
    std::vector<int> values;
    values.reserve(settings.size());
    for (const Setting& setting : settings)
        values.push_back(setting.value);
    if (values == last_values)
        return;
    last_values = values;
    std::string lines;
    for (const Setting& setting : settings) {
        lines += setting.key;
        lines += '=';
        lines += setting.on_off ? (setting.value ? "on" : "off") : std::to_string(setting.value);
        lines += '\n';
    }
    ShowGameSettings(lines.c_str());
}

const bool kInstalled = [] {
    verity::legacy::AddIdleHooks(nullptr, PublishSettings);
    return true;
}();

} // namespace

#endif
