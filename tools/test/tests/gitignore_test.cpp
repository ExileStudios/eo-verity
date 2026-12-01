// .gitignore: no tracked file matches its rules, and it keeps out what must never be public (databases, secrets,
// logs, game data, release output), without hiding a source folder that shares a name with one of them.
//
// Needs git and a git checkout of this repository; skipped in an exported tree.
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;

const fs::path& Repo()
{
    static const fs::path repo = fs::path(reinterpret_cast<const char8_t*>(VERITY_SOURCE_ROOT));
    return repo;
}

std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

class GitIgnore : public ::testing::Test {
protected:
    void SetUp() override
    {
        git_ = verity::tools::FindProgram("git", verity::tools::CurrentEnvironment());
        if (!git_) {
            GTEST_SKIP() << "needs git";
        }
        const auto top = Git({"rev-parse", "--show-toplevel"});
        const std::string folder = verity::tools::Trim(top.output);
        std::error_code ignored;
        if (top.code != 0 || !fs::equivalent(fs::path(std::u8string(folder.begin(), folder.end())), Repo(), ignored)) {
            GTEST_SKIP() << "needs a git checkout of this repository (an exported tree has no .git)";
        }
    }

    // git -C REPO ARGS: its exit code and its stdout and stderr together.
    verity::tools::ProcessOutput Git(std::vector<std::string> args) const
    {
        if (!git_.has_value()) {
            throw std::logic_error("git was not found");
        }
        args.insert(args.begin(), {Utf8(*git_), "-C", Utf8(Repo())});
        return verity::tools::CaptureProcess(args);
    }

    bool Ignored(const std::string& path) const { return Git({"check-ignore", "-q", "--no-index", path}).code == 0; }

private:
    std::optional<fs::path> git_;
};

TEST_F(GitIgnore, NoTrackedFileIsIgnored)
{
    const auto listed = Git({"ls-files", "-ci", "--exclude-standard"});
    EXPECT_EQ(listed.code, 0) << listed.output;
    EXPECT_EQ(listed.output, "");
}

TEST_F(GitIgnore, WhatMustNeverBePublicIsIgnored)
{
    constexpr std::array<std::string_view, 26> kPaths = {"data/endless_db.sqlite",
                                                         "x.sqlite-wal",
                                                         "x.db",
                                                         "server/config/verity.ini",
                                                         ".env",
                                                         ".env.production",
                                                         "tls/key.pem",
                                                         "site.crt",
                                                         "logs/boot.txt",
                                                         "GameServer/logs/error.txt",
                                                         "server.log",
                                                         "crash.dmp",
                                                         "core.1234",
                                                         "gfx/gfx001.egf",
                                                         "pub/dat001.eif",
                                                         "maps/00001.emf",
                                                         "quests/00001.eqf",
                                                         "anywhere/gm.dls",
                                                         "bank.sf2",
                                                         "rel110-out/SHA256SUMS",
                                                         "dist/a.txt",
                                                         "eo-verity-1.1.0-web.zip",
                                                         "CMakeUserPresets.json",
                                                         ".vscode/settings.json",
                                                         ".claude/settings.local.json",
                                                         "presets.local.json"};
    for (const std::string_view path : kPaths) {
        EXPECT_TRUE(Ignored(std::string(path))) << path << " is not ignored";
    }
}

TEST_F(GitIgnore, SourceFoldersOfTheSameNamesAreNot)
{
    for (const std::string path :
         {"platform/include/verity/gfx/Blit.h", "server/config/verity.example.ini", "compat/core/x.h",
          "client/game/data/x.cpp", "tests/server/pub/x.cpp", "server/src/maps/x.cpp"}) {
        EXPECT_FALSE(Ignored(path)) << path << " is ignored";
    }
}

} // namespace
