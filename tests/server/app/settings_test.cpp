// docs/server/CONFIG.md: config/verity.ini, its environment overrides, and the start-up checks with their messages.
#include "app/Settings.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>

namespace {

class SettingsFile : public ::testing::Test {
protected:
    void SetUp() override
    {
        path_ = std::filesystem::temp_directory_path() /
                ("verity_settings_" +
                 std::to_string(
                     std::hash<std::string>{}(
                         std::string(::testing::UnitTest::GetInstance()->current_test_info()->test_suite_name()) + "." +
                         ::testing::UnitTest::GetInstance()->current_test_info()->name()) %
                     1000000007U) +
                 ".ini");
    }
    void TearDown() override { std::filesystem::remove(path_); }

    verity::app::Settings load(const std::string& text, std::map<std::string, std::string> env = {})
    {
        std::ofstream(path_) << text;
        // NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map moves, allocating their proxy, throw
        auto lookup = [env = std::move(env)](const std::string& name) -> std::optional<std::string> {
            const auto it = env.find(name);
            if (it == env.end()) {
                return std::nullopt;
            }
            return it->second;
        };
        return verity::app::LoadSettings(path_.string(), std::move(lookup));
    }

    // The message LoadSettings throws for `text`.
    std::string error(const std::string& text, std::map<std::string, std::string> env = {})
    {
        try {
            load(text, std::move(env));
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "(no error)";
    }

    std::filesystem::path path_;
};

std::string validationError(const verity::app::Settings& s)
{
    try {
        verity::app::ValidateSettings(s);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "(no error)";
}

} // namespace

TEST_F(SettingsFile, DefaultsWithoutAFile)
{
    const auto s = verity::app::LoadSettings("no-such-file.ini", {});
    EXPECT_FALSE(s.licence);
    EXPECT_DOUBLE_EQ(s.tickMs, 15.625); // 64 Hz, as the original ran (S-TIMER)
    EXPECT_TRUE(s.refusedStepRefresh);  // A-STEPSYNC: on unless the operator asks for the original
    EXPECT_FALSE(s.viewEdgeUpdates);    // A-VIEWEDGE: the original's recipients
    EXPECT_TRUE(s.network.tcpEnabled);
    EXPECT_FALSE(s.network.tcpPort.has_value()); // server.ini's port
    EXPECT_TRUE(s.network.wsEnabled);
    EXPECT_EQ(s.network.wsPort, 8079);
    EXPECT_EQ(s.network.wsPath, "/");
    EXPECT_FALSE(s.network.wssEnabled);
    EXPECT_EQ(s.database.backend, "sqlite");
    EXPECT_TRUE(s.clients.v0028); // A-VERSIONS: 0.0.28 alone, as 1.0.0
    EXPECT_FALSE(s.clients.v0329);
    EXPECT_EQ(s.v03.accountReplyTimeoutS, 10); // S2: the 0.3.29K client's shortest
    EXPECT_EQ(std::tie(s.v03.skins, s.v03.hairStyles, s.v03.nameMaxLength), std::make_tuple(4, 20, 12)); // S3
}

namespace {

// Every setting of `file` equals `defaults`'s.
void expectSameSettings(const verity::app::Settings& file, const verity::app::Settings& defaults)
{
    EXPECT_EQ(file.licence, defaults.licence);
    EXPECT_DOUBLE_EQ(file.tickMs, defaults.tickMs);
    const auto& a = file.network;
    const auto& b = defaults.network;
    EXPECT_EQ(std::tie(a.tcpEnabled, a.tcpBind, a.tcpPort, a.wsEnabled, a.wsBind, a.wsPort, a.wsPath, a.wssEnabled,
                       a.certFile, a.keyFile, a.forbiddenPorts),
              std::tie(b.tcpEnabled, b.tcpBind, b.tcpPort, b.wsEnabled, b.wsBind, b.wsPort, b.wsPath, b.wssEnabled,
                       b.certFile, b.keyFile, b.forbiddenPorts));
    const auto& c = file.database;
    const auto& d = defaults.database;
    EXPECT_EQ(std::tie(c.backend, c.sqlitePath, c.host, c.port, c.database, c.user, c.password),
              std::tie(d.backend, d.sqlitePath, d.host, d.port, d.database, d.user, d.password));
    EXPECT_EQ(file.debugLog, defaults.debugLog);
    EXPECT_EQ(file.activityLog, defaults.activityLog);
    EXPECT_EQ(file.refusedStepRefresh, defaults.refusedStepRefresh);
    EXPECT_EQ(file.viewEdgeUpdates, defaults.viewEdgeUpdates);
    EXPECT_EQ(std::tie(a.tcpProxyProtocol, a.wsProxyProtocol), std::tie(b.tcpProxyProtocol, b.wsProxyProtocol));
    EXPECT_EQ(a.trustedProxies.describe(), b.trustedProxies.describe());
    const auto& e = file.passwords;
    const auto& f = defaults.passwords;
    EXPECT_EQ(std::tie(e.scheme, e.memoryKib, e.iterations, e.parallelism, e.upgradeOnLogin),
              std::tie(f.scheme, f.memoryKib, f.iterations, f.parallelism, f.upgradeOnLogin));
    EXPECT_EQ(std::tie(file.resume.enabled, file.resume.windowSeconds),
              std::tie(defaults.resume.enabled, defaults.resume.windowSeconds));
    EXPECT_EQ(file.clients, defaults.clients);
    EXPECT_EQ(file.ignoreWarpLevels, defaults.ignoreWarpLevels);
    EXPECT_EQ(file.countLevelUpKills, defaults.countLevelUpKills);
    EXPECT_EQ(file.restoreHpOnRespawn, defaults.restoreHpOnRespawn);
    EXPECT_EQ(file.dropStaleTrades, defaults.dropStaleTrades);
    EXPECT_EQ(file.actionTimerCountsDate, defaults.actionTimerCountsDate);
    EXPECT_EQ(file.guildCreateAllMembers, defaults.guildCreateAllMembers);
    EXPECT_TRUE(file.npcTalk == defaults.npcTalk);
    EXPECT_EQ(file.v03, defaults.v03);
    EXPECT_TRUE(file.sln == defaults.sln); // [sln]: off, and every key at its default
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

// A 1.0.0 config has no [security] password_hash: it keeps the original's storage (CONFIG.md, Security).
TEST_F(SettingsFile, AConfigWithoutPasswordHashIsLegacy)
{
    EXPECT_EQ(load("[server]\nlicence = off\n[security]\nmemory_kib = 19456\n").passwords.scheme,
              verity::security::Scheme::Legacy);
    EXPECT_EQ(verity::app::Settings{}.passwords.scheme, verity::security::Scheme::Legacy);
}

// The shipped example sets password_hash = argon2id, so a new install hashes (CONFIG.md, Security).
TEST_F(SettingsFile, TheExampleFileHashesPasswords)
{
    EXPECT_EQ(verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}).passwords.scheme, verity::security::Scheme::Argon2id);
}

// The shipped example lists every key with its default, but password_hash (above): loading it gives the built-in
// defaults with argon2id.
TEST_F(SettingsFile, TheExampleFileIsTheDefaults)
{
    verity::app::Settings defaults;
    defaults.passwords.scheme = verity::security::Scheme::Argon2id;
    expectSameSettings(verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}), defaults);
}

// The 0.0.28 preset's fragment is 1.0.0's defaults but for password_hash = argon2id, and added to the example config,
// which sets the same, changes nothing.
TEST_F(SettingsFile, The0028PresetFragmentChangesNothing)
{
    const std::string fragment = readText(std::filesystem::path(VERITY_PRESETS_DIR) / "0.0.28/verity.ini.fragment");
    ASSERT_FALSE(fragment.empty());
    const std::string example = readText(VERITY_EXAMPLE_INI);
    verity::app::Settings hashed;
    hashed.passwords.scheme = verity::security::Scheme::Argon2id;
    expectSameSettings(load(fragment), hashed);
    expectSameSettings(load(example + "\n" + fragment), verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}));
}

// The 0.3.29K preset's fragment reads, and serves the 0.3.29K client alone.
TEST_F(SettingsFile, The0329kPresetFragmentServesThe03Client)
{
    const auto s = load(readText(std::filesystem::path(VERITY_PRESETS_DIR) / "0.3.29k/verity.ini.fragment"));
    EXPECT_FALSE(s.clients.v0028);
    EXPECT_TRUE(s.clients.v0329);
    EXPECT_EQ(s.v03.accountReplyTimeoutS, 10);
    EXPECT_EQ(s.passwords.scheme, verity::security::Scheme::Argon2id);
}

// The 0.3.29K extended preset's fragment is the 0.3.29K preset's settings, every key the same, but for
// show_others_tp = on (A-V03-TPOTHERS), activity_log = on (A-ACTIVITY), view_edge_updates = on (A-VIEWEDGE),
// count_levelup_kills = on (A-LEVELUPKILL), drop_stale_trades = on (A-TRADESTALE), action_timer_counts_date = on
// (A-ACTIONDATE) and guild_create_all_members = on (A-GUILDCREATE).
TEST_F(SettingsFile, The0329kExtendedPresetFragmentAddsItsKeys)
{
    const std::filesystem::path presets(VERITY_PRESETS_DIR);
    const std::string fragment = readText(presets / "0.3.29k-extended/verity.ini.fragment");
    ASSERT_FALSE(fragment.empty());
    auto expected = load(readText(presets / "0.3.29k/verity.ini.fragment"));
    EXPECT_FALSE(expected.v03.showOthersTp);
    EXPECT_FALSE(expected.activityLog);
    EXPECT_FALSE(expected.viewEdgeUpdates);
    EXPECT_FALSE(expected.countLevelUpKills);
    EXPECT_FALSE(expected.dropStaleTrades);
    EXPECT_FALSE(expected.actionTimerCountsDate);
    EXPECT_FALSE(expected.guildCreateAllMembers);
    expected.v03.showOthersTp = true;
    expected.activityLog = true;
    expected.viewEdgeUpdates = true;
    expected.countLevelUpKills = true;
    expected.dropStaleTrades = true;
    expected.actionTimerCountsDate = true;
    expected.guildCreateAllMembers = true;
    expectSameSettings(load(fragment), expected);
}

// A-VERSIONS: [game] clients.
TEST_F(SettingsFile, GameClients)
{
    EXPECT_EQ(load("[game]\nclients = 0.0.28\n").clients, (verity::versions::ClientSet{true, false}));
    EXPECT_EQ(load("[game]\nclients = 0.3.29\n").clients, (verity::versions::ClientSet{false, true}));
    EXPECT_EQ(load("[GAME]\nclients = 0.3.29 ,0.0.28\n").clients, (verity::versions::ClientSet{true, true}));
    EXPECT_EQ(load("", {{"VERITY_GAME_CLIENTS", "0.0.28, 0.3.29"}}).clients, (verity::versions::ClientSet{true, true}));
    EXPECT_EQ(error("[game]\nclients = 0.3.29k\n"),
              path_.string() + ":2: clients must be 0.0.28, 0.3.29 or both (0.0.28, 0.3.29), got '0.3.29k'");
    EXPECT_EQ(error("[game]\nclients =\n"),
              path_.string() + ":2: clients must be 0.0.28, 0.3.29 or both (0.0.28, 0.3.29), got ''");
}

// S2: [v03] account_reply_timeout_s, in the 0.3.29K client's range.
TEST_F(SettingsFile, V03AccountReplyTimeout)
{
    EXPECT_EQ(load("[v03]\naccount_reply_timeout_s = 600\n").v03.accountReplyTimeoutS, 600);
    EXPECT_EQ(load("[V03]\naccount_reply_timeout_s = 10\n").v03.accountReplyTimeoutS, 10);
    EXPECT_EQ(load("", {{"VERITY_V03_ACCOUNT_REPLY_TIMEOUT_S", "30"}}).v03.accountReplyTimeoutS, 30);
    EXPECT_EQ(error("[v03]\naccount_reply_timeout_s = 9\n"),
              path_.string() +
                  ":2: account_reply_timeout_s must be from 10 to 600 (the 0.3.29K client's range), got '9'");
    EXPECT_EQ(error("[v03]\naccount_reply_timeout_s = 601\n"),
              path_.string() +
                  ":2: account_reply_timeout_s must be from 10 to 600 (the 0.3.29K client's range), got '601'");
}

// S3: [v03] skins, hair_styles and name_max_length, LOGIN CONFIG's create limits, each in the client's range.
TEST_F(SettingsFile, V03CreateLimits)
{
    const auto s = load("[v03]\nskins = 12\nhair_styles = 252\nname_max_length = 14\n");
    EXPECT_EQ(std::tie(s.v03.skins, s.v03.hairStyles, s.v03.nameMaxLength), std::make_tuple(12, 252, 14));
    const auto low =
        load("", {{"VERITY_V03_SKINS", "1"}, {"VERITY_V03_HAIR_STYLES", "1"}, {"VERITY_V03_NAME_MAX_LENGTH", "12"}});
    EXPECT_EQ(std::tie(low.v03.skins, low.v03.hairStyles, low.v03.nameMaxLength), std::make_tuple(1, 1, 12));
    EXPECT_EQ(error("[v03]\nskins = 0\n"),
              path_.string() + ":2: skins must be from 1 to 12 (the 0.3.29K client's skin slots), got '0'");
    EXPECT_EQ(error("[v03]\nskins = 13\n"),
              path_.string() + ":2: skins must be from 1 to 12 (the 0.3.29K client's skin slots), got '13'");
    EXPECT_EQ(error("[v03]\nhair_styles = 253\n"),
              path_.string() + ":2: hair_styles must be from 1 to 252 (one byte), got '253'");
    EXPECT_EQ(error("[v03]\nname_max_length = 11\n"),
              path_.string() + ":2: name_max_length must be from 12 to 14 (the 0.3.29K client's range), got '11'");
    EXPECT_EQ(error("[v03]\nname_max_length = 15\n"),
              path_.string() + ":2: name_max_length must be from 12 to 14 (the 0.3.29K client's range), got '15'");
    EXPECT_EQ(error("[v03]\nskins = four\n"), path_.string() + ":2: skins must be a whole number, got 'four'");
}

// A-V03-BARBER: [v03] barber_price_per_level, a 2-byte number; 20 by default, the official price.
TEST_F(SettingsFile, V03BarberPricePerLevel)
{
    EXPECT_EQ(verity::app::Settings{}.v03.barberPricePerLevel, 20);
    EXPECT_EQ(load("[v03]\nbarber_price_per_level = 0\n").v03.barberPricePerLevel, 0);
    EXPECT_EQ(load("", {{"VERITY_V03_BARBER_PRICE_PER_LEVEL", "64008"}}).v03.barberPricePerLevel, 64008);
    EXPECT_EQ(error("[v03]\nbarber_price_per_level = 64009\n"),
              path_.string() + ":2: barber_price_per_level must be from 0 to 64008 (two bytes), got '64009'");
}

// A-V03-CAPTCHA: [v03] captcha_kills (0, the default, is off) and captcha_reward_exp (at least 1).
TEST_F(SettingsFile, V03Captcha)
{
    EXPECT_EQ(std::make_tuple(verity::app::Settings{}.v03.captchaKills, verity::app::Settings{}.v03.captchaRewardExp),
              std::make_tuple(0, 100));
    const auto s = load("[v03]\ncaptcha_kills = 50\ncaptcha_reward_exp = 16194276\n");
    EXPECT_EQ(std::make_tuple(s.v03.captchaKills, s.v03.captchaRewardExp), std::make_tuple(50, 16194276));
    EXPECT_EQ(error("[v03]\ncaptcha_reward_exp = 0\n"),
              path_.string() + ":2: captcha_reward_exp must be from 1 to 16194276 (three bytes), got '0'");
    EXPECT_EQ(error("[v03]\ncaptcha_kills = 1000001\n"),
              path_.string() + ":2: captcha_kills must be from 0 to 1000000 (0 is off), got '1000001'");
}

// [v03] boss_bars, item_lookup, hotswap: on by default (0.3's behaviour); off is a private server's choice.
TEST_F(SettingsFile, V03Switches)
{
    const auto defaults = verity::app::Settings{}.v03;
    EXPECT_EQ(std::make_tuple(defaults.bossBars, defaults.itemLookup, defaults.hotswap),
              std::make_tuple(true, true, true));
    const auto s = load("[v03]\nboss_bars = off\nitem_lookup = no\nhotswap = 0\n");
    EXPECT_EQ(std::make_tuple(s.v03.bossBars, s.v03.itemLookup, s.v03.hotswap), std::make_tuple(false, false, false));
    EXPECT_FALSE(load("", {{"VERITY_V03_HOTSWAP", "off"}}).v03.hotswap);
    EXPECT_EQ(error("[v03]\nboss_bars = maybe\n"), path_.string() + ":2: expected on or off, got 'maybe'");
}

// [v03] show_others_tp (A-V03-TPOTHERS): off by default, the original's packets; on is the operator's choice.
TEST_F(SettingsFile, V03ShowOthersTp)
{
    EXPECT_FALSE(verity::app::Settings{}.v03.showOthersTp);
    EXPECT_TRUE(load("[v03]\nshow_others_tp = on\n").v03.showOthersTp);
    EXPECT_FALSE(load("[v03]\nshow_others_tp = off\n").v03.showOthersTp);
    EXPECT_TRUE(load("", {{"VERITY_V03_SHOW_OTHERS_TP", "on"}}).v03.showOthersTp);
    EXPECT_EQ(error("[v03]\nshow_others_tp = yes please\n"),
              path_.string() + ":2: expected on or off, got 'yes please'");
}

// [game] ignore_warp_levels (A-WARPLEVELS): off by default, every warp keeps the level the original asks for.
TEST_F(SettingsFile, IgnoreWarpLevels)
{
    EXPECT_FALSE(verity::app::Settings{}.ignoreWarpLevels);
    EXPECT_FALSE(load("[game]\nclients = 0.3.29\n").ignoreWarpLevels);
    EXPECT_TRUE(load("[game]\nignore_warp_levels = on\n").ignoreWarpLevels);
    EXPECT_FALSE(load("[game]\nignore_warp_levels = off\n").ignoreWarpLevels);
    EXPECT_TRUE(load("", {{"VERITY_GAME_IGNORE_WARP_LEVELS", "on"}}).ignoreWarpLevels);
    EXPECT_EQ(error("[game]\nignore_warp_levels = sometimes\n"),
              path_.string() + ":2: expected on or off, got 'sometimes'");
}

// [game] count_levelup_kills (A-LEVELUPKILL): off by default, the kill that levels its killer up never counts toward
// a quest, as in the original; on in the extended preset.
TEST_F(SettingsFile, CountLevelUpKills)
{
    EXPECT_FALSE(verity::app::Settings{}.countLevelUpKills);
    EXPECT_FALSE(load("[game]\nclients = 0.3.29\n").countLevelUpKills);
    EXPECT_TRUE(load("[game]\ncount_levelup_kills = on\n").countLevelUpKills);
    EXPECT_FALSE(load("[game]\ncount_levelup_kills = off\n").countLevelUpKills);
    EXPECT_TRUE(load("[game]\ncount_levelup_kills = 1\n").countLevelUpKills);
    EXPECT_FALSE(load("[game]\ncount_levelup_kills = 0\n").countLevelUpKills);
    EXPECT_TRUE(load("", {{"VERITY_GAME_COUNT_LEVELUP_KILLS", "on"}}).countLevelUpKills);
    EXPECT_EQ(error("[game]\ncount_levelup_kills = some\n"), path_.string() + ":2: expected on or off, got 'some'");
}

// [game] restore_hp_on_respawn (A-RESPAWNHP): off by default, in the example file and in every preset: a player who
// dies respawns with 0 hp, as in the original.
TEST_F(SettingsFile, RestoreHpOnRespawn)
{
    EXPECT_FALSE(verity::app::Settings{}.restoreHpOnRespawn);
    EXPECT_FALSE(load("[game]\nclients = 0.3.29\n").restoreHpOnRespawn);
    EXPECT_TRUE(load("[game]\nrestore_hp_on_respawn = on\n").restoreHpOnRespawn);
    EXPECT_FALSE(load("[game]\nrestore_hp_on_respawn = off\n").restoreHpOnRespawn);
    EXPECT_TRUE(load("[game]\nrestore_hp_on_respawn = 1\n").restoreHpOnRespawn);
    EXPECT_TRUE(load("", {{"VERITY_GAME_RESTORE_HP_ON_RESPAWN", "on"}}).restoreHpOnRespawn);
    EXPECT_EQ(error("[game]\nrestore_hp_on_respawn = some\n"), path_.string() + ":2: expected on or off, got 'some'");
    // The example file and the three presets' fragments leave it off: expectSameSettings compares it in their tests.
}

// [game] drop_stale_trades (A-TRADESTALE): off by default and in the example file: a trade packet after its trade is
// over closes the connection, as in the original. On in presets/0.3.29k-extended (eshost's) alone.
TEST_F(SettingsFile, DropStaleTrades)
{
    EXPECT_FALSE(verity::app::Settings{}.dropStaleTrades);
    EXPECT_FALSE(load("[game]\nclients = 0.3.29\n").dropStaleTrades);
    EXPECT_TRUE(load("[game]\ndrop_stale_trades = on\n").dropStaleTrades);
    EXPECT_FALSE(load("[game]\ndrop_stale_trades = off\n").dropStaleTrades);
    EXPECT_TRUE(load("[game]\ndrop_stale_trades = 1\n").dropStaleTrades);
    EXPECT_TRUE(load("", {{"VERITY_GAME_DROP_STALE_TRADES", "on"}}).dropStaleTrades);
    EXPECT_EQ(error("[game]\ndrop_stale_trades = some\n"), path_.string() + ":2: expected on or off, got 'some'");
}

// drop_stale_trades in the shipped files: on in presets/0.3.29k-extended, the preset eshost runs (the author's
// decision, Dec 6 2026); off in the example file and the 0.0.28 and 0.3.29k presets, the original's behaviour.
TEST_F(SettingsFile, DropStaleTradesOnInTheExtendedPresetAlone)
{
    const std::filesystem::path presets(VERITY_PRESETS_DIR);
    EXPECT_FALSE(verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}).dropStaleTrades);
    EXPECT_FALSE(load(readText(presets / "0.0.28/verity.ini.fragment")).dropStaleTrades);
    EXPECT_FALSE(load(readText(presets / "0.3.29k/verity.ini.fragment")).dropStaleTrades);
    EXPECT_TRUE(load(readText(presets / "0.3.29k-extended/verity.ini.fragment")).dropStaleTrades);
}

// [game] action_timer_counts_date (A-ACTIONDATE): off by default and in the example file: the gap since a player's
// last action is the times of day alone, as in the original. On in presets/0.3.29k-extended (eshost's) alone.
TEST_F(SettingsFile, ActionTimerCountsDate)
{
    EXPECT_FALSE(verity::app::Settings{}.actionTimerCountsDate);
    EXPECT_FALSE(load("[game]\nclients = 0.3.29\n").actionTimerCountsDate);
    EXPECT_TRUE(load("[game]\naction_timer_counts_date = on\n").actionTimerCountsDate);
    EXPECT_FALSE(load("[game]\naction_timer_counts_date = off\n").actionTimerCountsDate);
    EXPECT_TRUE(load("", {{"VERITY_GAME_ACTION_TIMER_COUNTS_DATE", "on"}}).actionTimerCountsDate);
    EXPECT_EQ(error("[game]\naction_timer_counts_date = some\n"),
              path_.string() + ":2: expected on or off, got 'some'");
    const std::filesystem::path presets(VERITY_PRESETS_DIR);
    EXPECT_FALSE(verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}).actionTimerCountsDate);
    EXPECT_FALSE(load(readText(presets / "0.0.28/verity.ini.fragment")).actionTimerCountsDate);
    EXPECT_FALSE(load(readText(presets / "0.3.29k/verity.ini.fragment")).actionTimerCountsDate);
    EXPECT_TRUE(load(readText(presets / "0.3.29k-extended/verity.ini.fragment")).actionTimerCountsDate);
}

// [game] guild_create_all_members (A-GUILDCREATE): off by default and in the example file: a new guild takes in one
// of the players who agreed, as in the original. On in presets/0.3.29k-extended (eshost's) alone.
TEST_F(SettingsFile, GuildCreateAllMembers)
{
    EXPECT_FALSE(verity::app::Settings{}.guildCreateAllMembers);
    EXPECT_FALSE(load("[game]\nclients = 0.3.29\n").guildCreateAllMembers);
    EXPECT_TRUE(load("[game]\nguild_create_all_members = on\n").guildCreateAllMembers);
    EXPECT_FALSE(load("[game]\nguild_create_all_members = off\n").guildCreateAllMembers);
    EXPECT_TRUE(load("", {{"VERITY_GAME_GUILD_CREATE_ALL_MEMBERS", "on"}}).guildCreateAllMembers);
    EXPECT_EQ(error("[game]\nguild_create_all_members = some\n"),
              path_.string() + ":2: expected on or off, got 'some'");
    const std::filesystem::path presets(VERITY_PRESETS_DIR);
    EXPECT_FALSE(verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}).guildCreateAllMembers);
    EXPECT_FALSE(load(readText(presets / "0.0.28/verity.ini.fragment")).guildCreateAllMembers);
    EXPECT_FALSE(load(readText(presets / "0.3.29k/verity.ini.fragment")).guildCreateAllMembers);
    EXPECT_TRUE(load(readText(presets / "0.3.29k-extended/verity.ini.fragment")).guildCreateAllMembers);
}

// [game] npc_talk_scale, npc_talk_map_gap_ms, npc_talk_same_npc_gap_ms, npc_talk_rate_override (A-NPCTALK): the
// original's rolls by default, in the example file and in every preset; each key read, its range and its messages.
TEST_F(SettingsFile, NpcTalk)
{
    EXPECT_TRUE(verity::app::Settings{}.npcTalk.Original());
    const auto s = load("[game]\nnpc_talk_scale = 25\nnpc_talk_map_gap_ms = 30000\nnpc_talk_same_npc_gap_ms = "
                        "120000\nnpc_talk_rate_override = 1:2, 145 : 20\n");
    EXPECT_EQ(s.npcTalk.scalePercent, 25);
    EXPECT_EQ(s.npcTalk.mapGapMs, 30000);
    EXPECT_EQ(s.npcTalk.sameNpcGapMs, 120000);
    EXPECT_EQ(s.npcTalk.rateOverrides, (std::map<int, int>{{1, 2}, {145, 20}}));
    EXPECT_FALSE(s.npcTalk.Original());
    EXPECT_TRUE(load("[game]\nnpc_talk_scale = 100\nnpc_talk_map_gap_ms = 0\nnpc_talk_same_npc_gap_ms = 0\n"
                     "npc_talk_rate_override =\n")
                    .npcTalk.Original());
    EXPECT_EQ(load("", {{"VERITY_GAME_NPC_TALK_SCALE", "0"}}).npcTalk.scalePercent, 0);
    EXPECT_EQ(error("[game]\nnpc_talk_scale = 1001\n"),
              path_.string() +
                  ":2: npc_talk_scale must be from 0 to 1000 (percent of each npc's talk rate), got '1001'");
    EXPECT_EQ(error("[game]\nnpc_talk_map_gap_ms = -5\n"),
              path_.string() + ":2: npc_talk_map_gap_ms must be a whole number, got '-5'");
    EXPECT_EQ(error("[game]\nnpc_talk_same_npc_gap_ms = 3600001\n"),
              path_.string() + ":2: npc_talk_same_npc_gap_ms must be from 0 to 3600000 (milliseconds), got '3600001'");
    EXPECT_EQ(error("[game]\nnpc_talk_rate_override = 1:101\n"),
              path_.string() + ":2: npc_talk_rate_override: '1:101': the rate must be a percent, 0 to 100");
    const std::filesystem::path presets(VERITY_PRESETS_DIR);
    EXPECT_TRUE(verity::app::LoadSettings(VERITY_EXAMPLE_INI, {}).npcTalk.Original());
    EXPECT_TRUE(load(readText(presets / "0.0.28/verity.ini.fragment")).npcTalk.Original());
    EXPECT_TRUE(load(readText(presets / "0.3.29k/verity.ini.fragment")).npcTalk.Original());
    EXPECT_TRUE(load(readText(presets / "0.3.29k-extended/verity.ini.fragment")).npcTalk.Original());
}

// [server] activity_log (A-ACTIVITY): off by default, so a drop-in's console stays as it was.
TEST_F(SettingsFile, ActivityLog)
{
    EXPECT_FALSE(verity::app::Settings{}.activityLog);
    EXPECT_TRUE(load("[server]\nactivity_log = on\n").activityLog);
    EXPECT_FALSE(load("[server]\nactivity_log = off\n").activityLog);
    EXPECT_TRUE(load("", {{"VERITY_SERVER_ACTIVITY_LOG", "on"}}).activityLog);
    EXPECT_EQ(error("[server]\nactivity_log = loud\n"), path_.string() + ":2: expected on or off, got 'loud'");
}

// [server] view_edge_updates (A-VIEWEDGE): off by default, the original's recipients; on in the extended preset.
TEST_F(SettingsFile, ViewEdgeUpdates)
{
    EXPECT_FALSE(verity::app::Settings{}.viewEdgeUpdates);
    EXPECT_TRUE(load("[server]\nview_edge_updates = on\n").viewEdgeUpdates);
    EXPECT_FALSE(load("[server]\nview_edge_updates = off\n").viewEdgeUpdates);
    EXPECT_TRUE(load("", {{"VERITY_SERVER_VIEW_EDGE_UPDATES", "on"}}).viewEdgeUpdates);
    EXPECT_EQ(error("[server]\nview_edge_updates = maybe\n"), path_.string() + ":2: expected on or off, got 'maybe'");
}

TEST_F(SettingsFile, EverySectionAndKey)
{
    const auto s = load("; comment\n"
                        "[server]\nlicence = on\ntick_ms = 10\nrefused_step_refresh = off\n"
                        "[network]\ntcp_enabled = off\ntcp_bind = 127.0.0.1\ntcp_port = 8100\n"
                        "ws_enabled = yes\nws_bind = ::\nws_port = 8101\nws_path = /eo\n"
                        "wss_enabled = on\ncert_file = c.pem\nkey_file = k.pem\nforbid_ports = 8078, 3306\n"
                        "[database]\nbackend = MariaDB\nsqlite_path = x.sqlite\nmysql_host = db\nmysql_port = 3307\n"
                        "mysql_database = eo\nmysql_user = eo\nmysql_password = hunter2\n");
    EXPECT_TRUE(s.licence);
    EXPECT_DOUBLE_EQ(s.tickMs, 10.0);
    EXPECT_FALSE(s.refusedStepRefresh);
    EXPECT_FALSE(s.network.tcpEnabled);
    EXPECT_EQ(s.network.tcpBind, "127.0.0.1");
    EXPECT_EQ(s.network.tcpPort, 8100);
    EXPECT_TRUE(s.network.wsEnabled);
    EXPECT_EQ(s.network.wsBind, "::");
    EXPECT_EQ(s.network.wsPort, 8101);
    EXPECT_EQ(s.network.wsPath, "/eo");
    EXPECT_TRUE(s.network.wssEnabled);
    EXPECT_EQ(s.network.certFile, "c.pem");
    EXPECT_EQ(s.network.keyFile, "k.pem");
    EXPECT_EQ(s.network.forbiddenPorts, (std::set<int>{3306, 8078}));
    EXPECT_EQ(s.database.backend, "mysql");
    EXPECT_EQ(s.database.sqlitePath, "x.sqlite");
    EXPECT_EQ(s.database.host, "db");
    EXPECT_EQ(s.database.port, 3307);
    EXPECT_EQ(s.database.database, "eo");
    EXPECT_EQ(s.database.user, "eo");
    EXPECT_EQ(s.database.password, "hunter2");
}

TEST_F(SettingsFile, EnvironmentOverridesTheFile)
{
    const auto s = load("[network]\nws_port = 8101\n[database]\nmysql_password = fromfile\n",
                        {{"VERITY_NETWORK_WS_PORT", "9000"},
                         {"VERITY_NETWORK_TCP_ENABLED", "off"},
                         {"VERITY_DATABASE_BACKEND", "mysql"},
                         {"VERITY_DB_PASSWORD", "fromenv"}});
    EXPECT_EQ(s.network.wsPort, 9000);
    EXPECT_FALSE(s.network.tcpEnabled);
    EXPECT_EQ(s.database.backend, "mysql");
    EXPECT_EQ(s.database.password, "fromenv");
}

TEST_F(SettingsFile, PasswordFromASecretFile)
{
    const auto secret = std::filesystem::path(path_.string() + ".secret");
    std::ofstream(secret, std::ios::binary) << "s3cret\n";
    const auto s = load("", {{"VERITY_DB_PASSWORD_FILE", secret.string()}});
    EXPECT_EQ(s.database.password, "s3cret");
    std::filesystem::remove(secret);
    EXPECT_EQ(error("", {{"VERITY_DB_PASSWORD_FILE", secret.string()}}),
              "VERITY_DB_PASSWORD_FILE: cannot read '" + secret.string() + "'");
}

TEST_F(SettingsFile, MalformedFilesNameTheLine)
{
    EXPECT_EQ(error("[network]\nws_port = 70000\n"), path_.string() + ":2: not a port number (0-65535): '70000'");
    EXPECT_EQ(error("[network]\nws_prot = 1\n"),
              path_.string() + ":2: unknown key 'ws_prot' in [network] (docs/server/CONFIG.md)");
    EXPECT_EQ(error("[netwrok]\n"),
              path_.string() + ":1: unknown section [netwrok] (server, network, database, security, game, v03, sln)");
    EXPECT_EQ(error("ws_port = 1\n"), path_.string() + ":1: key before the first [section]");
    EXPECT_EQ(error("[server]\nlicence = maybe\n"), path_.string() + ":2: expected on or off, got 'maybe'");
    EXPECT_EQ(error("[network]\nws_path = eo\n"),
              path_.string() + ":2: ws_path must start with / and have no query or spaces, got 'eo'");
    EXPECT_EQ(error("[network]\ntcp_bind = localhost\n"),
              path_.string() + ":2: not an IP address: 'localhost' (0.0.0.0 = every interface)");
    EXPECT_EQ(error("[database]\nbackend = oracle\n"),
              path_.string() + ":2: backend must be sqlite or mysql (MariaDB/MySQL), got 'oracle'");
    EXPECT_EQ(error("", {{"VERITY_NETWORK_WS_PORT", "x"}}), "VERITY_NETWORK_WS_PORT: not a port number (0-65535): 'x'");
}

TEST(SettingsValidation, BadCombinationsFailWithTheirReason)
{
    verity::app::Settings s;
    s.database.sqlitePath = "no-such.sqlite";
    EXPECT_EQ(validationError(s), "[database] sqlite_path 'no-such.sqlite' does not exist (create it with: "
                                  "verity-dbtool init no-such.sqlite)");

    s.network.tcpEnabled = false;
    s.network.wsEnabled = false;
    EXPECT_EQ(validationError(s), "[network] tcp_enabled and ws_enabled are both off: nothing to listen on");

    s.network.tcpEnabled = true;
    s.network.wsEnabled = true;
    s.network.tcpPort = 8079;
    EXPECT_EQ(validationError(s), "[network] tcp_port and ws_port are both 8079 on overlapping addresses");
    s.network.tcpBind = "127.0.0.1";
    s.network.wsBind = "127.0.0.2";
    EXPECT_NE(validationError(s), "[network] tcp_port and ws_port are both 8079 on overlapping addresses");

    s.network.tcpPort = 8078;
    s.network.forbiddenPorts = {8078};
    EXPECT_EQ(validationError(s), "[network] tcp_port 8078 is in forbid_ports");
    s.network.tcpPort.reset();
    s.network.wsPort = 8078;
    EXPECT_EQ(validationError(s), "[network] ws_port 8078 is in forbid_ports");
    s.network.wsPort = 8079;

    s.network.wssEnabled = true;
    s.network.wsEnabled = false;
    EXPECT_EQ(validationError(s), "[network] wss_enabled = on needs ws_enabled = on");
    s.network.wsEnabled = true;
    if (verity::net::TlsAvailable()) {
        EXPECT_EQ(validationError(s), "[network] wss_enabled = on needs cert_file");
        s.network.certFile = "no-such-cert.pem";
        EXPECT_EQ(validationError(s), "[network] cert_file 'no-such-cert.pem' does not exist");
    } else {
        EXPECT_EQ(validationError(s), "[network] wss_enabled = on, but this build has no TLS (VERITY_WITH_TLS)");
    }
}

TEST(SettingsValidation, TheDatabaseLineNeverShowsThePassword)
{
    verity::db::Config c;
    c.backend = "mysql";
    c.host = "db";
    c.port = 3307;
    c.user = "eo";
    c.password = "hunter2";
    c.database = "endless_db";
    EXPECT_EQ(verity::app::DescribeDatabase(c), "mysql eo@db:3307/endless_db");
    c.backend = "sqlite";
    c.sqlitePath = "data/endless_db.sqlite";
    EXPECT_EQ(verity::app::DescribeDatabase(c), "sqlite data/endless_db.sqlite");
}

// S-PWHASH: [security]. Legacy unless asked; the Argon2id parameters are read, and checked before the server starts.
TEST_F(SettingsFile, SecuritySection)
{
    EXPECT_EQ(load("").passwords.scheme, verity::security::Scheme::Legacy);
    const auto s = load("[security]\npassword_hash = Argon2id\nmemory_kib = 65536\niterations = 3\nparallelism = 1\n"
                        "upgrade_on_login = off\n");
    EXPECT_EQ(s.passwords.scheme, verity::security::Scheme::Argon2id);
    EXPECT_EQ(s.passwords.memoryKib, 65536U);
    EXPECT_EQ(s.passwords.iterations, 3U);
    EXPECT_EQ(s.passwords.parallelism, 1U);
    EXPECT_FALSE(s.passwords.upgradeOnLogin);
    EXPECT_NO_THROW(verity::security::ValidatePolicy(s.passwords));
    EXPECT_EQ(load("", {{"VERITY_SECURITY_PASSWORD_HASH", "argon2id"}}).passwords.scheme,
              verity::security::Scheme::Argon2id);
}

TEST_F(SettingsFile, BadSecurityValuesFailAtStartUp)
{
    EXPECT_EQ(error("[security]\npassword_hash = bcrypt\n"),
              path_.string() + ":2: password_hash must be legacy or argon2id, got 'bcrypt'");
    EXPECT_EQ(error("[security]\nmemory_kib = lots\n"),
              path_.string() + ":2: memory_kib must be a whole number, got 'lots'");
    EXPECT_EQ(error("[security]\niterations = -1\n"),
              path_.string() + ":2: iterations must be a whole number, got '-1'");
    EXPECT_EQ(validationError(load("[security]\nmemory_kib = 1024\n")),
              "[security] memory_kib must be from 8192 to 1048576, got 1024");
    EXPECT_EQ(validationError(load("[security]\niterations = 0\n")),
              "[security] iterations must be from 1 to 32, got 0");
    EXPECT_EQ(validationError(load("[security]\nparallelism = 2\n")),
              "[security] parallelism must be 1 (libsodium's Argon2id uses one lane), got 2");
}

// [network] trusted_proxies and the PROXY protocol; [server] log_level.
TEST_F(SettingsFile, ProxySettings)
{
    const auto s = load("[server]\nlog_level = Debug\n[network]\ntrusted_proxies = 10.0.0.0/8, 127.0.0.1\n"
                        "tcp_proxy_protocol = v2\nws_proxy_protocol = V1\n");
    EXPECT_TRUE(s.debugLog);
    EXPECT_EQ(s.network.trustedProxies.describe(), "10.0.0.0/8, 127.0.0.1/32");
    EXPECT_EQ(s.network.tcpProxyProtocol, verity::net::ProxyProtocol::V2);
    EXPECT_EQ(s.network.wsProxyProtocol, verity::net::ProxyProtocol::V1);
    EXPECT_FALSE(load("").debugLog);
    EXPECT_TRUE(load("").network.trustedProxies.empty());
    EXPECT_EQ(load("", {{"VERITY_NETWORK_TRUSTED_PROXIES", "172.16.0.0/12"}}).network.trustedProxies.describe(),
              "172.16.0.0/12");
}

TEST_F(SettingsFile, BadProxySettingsFailAtStartUp)
{
    EXPECT_EQ(error("[network]\ntrusted_proxies = proxy.local\n"),
              path_.string() + ":2: trusted_proxies: 'proxy.local' is not an IP address or CIDR range (e.g. "
                               "10.0.0.0/8, 192.168.1.10, fd00::/8)");
    EXPECT_EQ(error("[network]\ntcp_proxy_protocol = v3\n"), path_.string() + ":2: expected off, v1 or v2, got 'v3'");
    EXPECT_EQ(error("[server]\nlog_level = trace\n"),
              path_.string() + ":2: log_level must be info or debug, got 'trace'");
    auto s = load("[network]\nws_proxy_protocol = v1\n");
    EXPECT_EQ(validationError(s), "[network] ws_proxy_protocol needs trusted_proxies: only a listed proxy's PROXY "
                                  "header is read");
}
