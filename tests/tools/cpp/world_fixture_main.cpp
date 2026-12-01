// verity-worldfixture: the world fixtures (world_fixture.h) as folders, for a run of verity-worldtool by hand and for
// the migration sandbox (tests/migration/).
//
//   verity-worldfixture [--repo DIR] OUT [WORLD...]   writes each WORLD into OUT/WORLD; with none, all five
//
// The worlds: base (the stand-in 0.0.28 GameServer folder), eoserv, etheos, reoserv (binary pubs) and reoserv-json
// (its pubs as JSON). The EOSERV and REOSERV worlds copy their quests from a checkout's tests/fixtures/import/quests:
// --repo names that checkout, as the migration sandbox passes its own; without it, the checkout the program was built
// from. A program built in one place and run in another (a Docker build's, run on a CI runner) takes --repo.
#include "world_fixture.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
namespace fx = verity::worldfixture;

namespace {

constexpr std::array<std::string_view, 5> kWorlds = {"base", "eoserv", "etheos", "reoserv", "reoserv-json"};

void Make(const fs::path& out, std::string_view world, const fs::path& quests)
{
    const fs::path folder = out / world;
    if (world == "base") {
        fx::MakeBase(folder);
    } else if (world == "eoserv" || world == "etheos") {
        fx::MakeEoserv(folder, world, quests);
    } else {
        fx::MakeReoserv(folder, world == "reoserv-json", quests);
    }
}

int Usage()
{
    std::cerr << "usage: verity-worldfixture [--repo DIR] OUT [WORLD...]\n"
                 "  writes each WORLD (base, eoserv, etheos, reoserv, reoserv-json; with none, all five) into "
                 "OUT/WORLD\n"
                 "  --repo DIR: the checkout whose tests/fixtures/import/quests the EOSERV and REOSERV worlds copy "
                 "(default: the one this program was built from)\n";
    return 2;
}

} // namespace

int main(int argc, char** argv)
{
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        fs::path quests = fx::QuestFixtures();
        if (!args.empty() && args[0] == "--repo") {
            if (args.size() < 2) {
                return Usage();
            }
            const fs::path repo(args[1]);
            quests = repo / "tests" / "fixtures" / "import" / "quests";
            if (!fs::is_directory(quests / "source")) {
                std::fputs("verity-worldfixture: --repo: no tests/fixtures/import/quests/source in ", stderr);
                std::fputs(args[1].c_str(), stderr);
                std::fputs("\n", stderr);
                return 2;
            }
            args.erase(args.begin(), args.begin() + 2);
        }
        if (args.empty() || args[0].starts_with('-')) {
            return Usage();
        }
        std::vector<std::string_view> worlds(args.begin() + 1, args.end());
        for (const std::string_view world : worlds) {
            if (std::find(kWorlds.begin(), kWorlds.end(), world) == kWorlds.end()) {
                return Usage();
            }
        }
        if (worlds.empty()) {
            worlds.assign(kWorlds.begin(), kWorlds.end());
        }
        for (const std::string_view world : worlds) {
            Make(fs::path(args[0]), world, quests);
        }
    } catch (const std::exception& error) {
        // C stdio, which cannot throw here; std::cerr writes through it (synced with stdio)
        std::fputs("verity-worldfixture: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputs("\n", stderr);
        return 1;
    }
    return 0;
}
