// verity-check: the gate every commit passes (Check.h). Run from the repository's root:
//
//   verity-check [--archive DIR] [--presets a,b,...] [--sanitizers] [--tidy] [--quick]
//                [--root SERVER_FOLDER [--oracle DIR] [--replays run,...] [--no-fuzz]]
//
// Exit 0 when every step passed ("check: OK", with the steps it skipped named), 1 when one failed, 2 for a command
// line it does not take.
#include "Check.h"

#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    const fs::path repo = fs::current_path();
    if (!fs::exists(repo / "CMakePresets.json") || !fs::is_directory(repo / "server" / "src")) {
        throw std::runtime_error("no CMakePresets.json and server/src here: run from the repository's root");
    }
    const verity::tools::Environment env = verity::tools::CurrentEnvironment();
    verity::check::Options options;
    try {
        options = verity::check::ParseOptions(std::vector<std::string>(argv + 1, argv + argc), env, repo);
    } catch (const std::invalid_argument& e) {
        std::fputs(verity::check::Usage().c_str(), stderr);
        throw verity::tools::ExitError(e.what(), 2);
    }
    if (options.help) {
        std::fputs(verity::check::Usage().c_str(), stdout);
        return 0;
    }
    return verity::check::RunGate(options, repo, env);
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-check", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
