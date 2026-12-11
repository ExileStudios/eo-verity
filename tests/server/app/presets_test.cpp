// The server presets' fragments. presets/0.3.29k is the authentic 0.3.29K server and stays byte for byte as 1.1.0
// shipped it: none of the later opt-in [v03] keys (show_others_tp) is in it, so each keeps its default, the original's
// behaviour. presets/0.3.29k-extended is that preset with its opt-in keys on: the base fragment, unchanged, then
// show_others_tp at the end of its [v03] section, a [server] section with activity_log and view_edge_updates, and a
// second [game] section with count_levelup_kills, drop_stale_trades, action_timer_counts_date and
// guild_create_all_members (the base's [game] is not its last), each key with its comment.
// (SettingsFile.The0329kExtendedPresetFragmentAddsItsKeys loads both and checks every other setting is the same.)
#include "verity/tools/Fingerprint.h"
#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace {

const std::filesystem::path& PresetsDir()
{
    static const std::filesystem::path dir = VERITY_PRESETS_DIR;
    return dir;
}

// presets/0.3.29k/verity.ini.fragment as in 1.1.0 (98ed262), line endings as LF.
constexpr const char* kBase0329kSha256 = "e710c9af54d4d8e7bbcb0c77bef3458ec8fc0641928ee5edd2b026bd6008b007";

// The fragment of preset `name`, CRLF as LF.
std::string Fragment(const std::string& name)
{
    std::string text = verity::tools::ReadFile(PresetsDir() / name / "verity.ini.fragment");
    for (std::size_t at = text.find("\r\n"); at != std::string::npos; at = text.find("\r\n", at)) {
        text.erase(at, 1);
    }
    return text;
}

std::vector<std::string> LinesOf(const std::string& text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        start = end == std::string::npos ? text.size() : end + 1;
    }
    return lines;
}

TEST(Presets, The0329kFragmentIs110s)
{
    EXPECT_EQ(verity::tools::Sha256Hex(Fragment("0.3.29k")), kBase0329kSha256);
}

TEST(Presets, The0329kFragmentSetsNoLaterOptInKey)
{
    EXPECT_EQ(Fragment("0.3.29k").find("show_others_tp"), std::string::npos);
}

TEST(Presets, TheExtendedFragmentIsTheBaseThenItsKeysOn)
{
    const std::string base = Fragment("0.3.29k");
    const std::string extended = Fragment("0.3.29k-extended");
    std::string trimmed = base;
    while (!trimmed.empty() && trimmed.back() == '\n') {
        trimmed.pop_back();
    }
    ASSERT_TRUE(trimmed.size() >= 12 && trimmed.compare(trimmed.size() - 12, 12, "hotswap = on") == 0)
        << "[v03] is no longer the base's last section";
    ASSERT_EQ(extended.rfind(base, 0), 0U);
    const std::vector<std::string> added = LinesOf(extended.substr(base.size()));
    std::vector<std::string> keys;
    for (const std::string& line : added) {
        if (!line.empty() && line[0] != ';') {
            keys.push_back(line);
        }
    }
    EXPECT_EQ(keys, (std::vector<std::string>{"show_others_tp = on", "[server]", "activity_log = on",
                                              "view_edge_updates = on", "[game]", "count_levelup_kills = on",
                                              "drop_stale_trades = on", "action_timer_counts_date = on",
                                              "guild_create_all_members = on"}));
    for (const std::string key :
         {"show_others_tp = on", "activity_log = on", "view_edge_updates = on", "count_levelup_kills = on",
          "drop_stale_trades = on", "action_timer_counts_date = on", "guild_create_all_members = on"}) {
        const auto at = std::find(added.begin(), added.end(), key);
        ASSERT_NE(at, added.end());
        ASSERT_NE(at, added.begin());
        EXPECT_EQ((at - 1)->rfind("; ", 0), 0U) << key << " has no comment line";
    }
}

} // namespace
