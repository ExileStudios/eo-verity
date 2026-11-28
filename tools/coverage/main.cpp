// verity-replay-coverage: the FEATURES.md rows that matched lockstep replays drive (ReplayCoverage.h). Run from the
// repository's root, naming only runs the oracle replay has just matched:
//
//   verity-replay-coverage [--oracle DIR] [--report] RUN [RUN ...]
//
// Without --report it writes docs/server/features_status.tsv and prints how many rows have a status; exit 2 for a
// command line it does not take.
#include "ReplayCoverage.h"

#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Print(const std::string& text, std::FILE* to)
{
    std::fwrite(text.data(), 1, text.size(), to);
}

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    const fs::path repo = fs::current_path();
    verity::coverage::Options options;
    try {
        options = verity::coverage::ParseOptions(std::vector<std::string>(argv + 1, argv + argc), repo);
    } catch (const std::invalid_argument& e) {
        Print(verity::coverage::Usage(), stderr);
        throw verity::tools::ExitError(e.what(), 2);
    }
    if (options.help) {
        Print(verity::coverage::Usage(), stdout);
        return 0;
    }
    if (!fs::is_regular_file(repo / "docs" / "server" / "FEATURES.md") ||
        !fs::is_directory(repo / "server" / "src" / "game")) {
        throw std::runtime_error("no docs/server/FEATURES.md and server/src/game here: run from the repository's root");
    }
    Print(verity::coverage::Cover(options, repo), stdout);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain(
        "verity-replay-coverage", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
