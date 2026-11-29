// verity-test: the developer suite, both halves with one summary (Suite.h). Run from the repository's root:
//
//   verity-test [--only client|server] [--fresh] [-- options for the half chosen with --only]
//
// Exit 0 when every half passed, 1 when one failed, was missing or could not start, 2 for a command line it does not
// take.
#include "Suite.h"

#include "verity/tools/Process.h"
#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

void Print(std::string_view text, std::FILE* to = stdout)
{
    std::fwrite(text.data(), 1, text.size(), to);
    std::fflush(to);
}

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    const fs::path repo = fs::current_path();
    if (!fs::exists(repo / "CMakePresets.json")) {
        throw std::runtime_error("no CMakePresets.json here: run from the repository's root");
    }
    const std::vector<verity::suite::Half> halves = verity::suite::Halves();
    verity::suite::Options options;
    try {
        options = verity::suite::ParseOptions(std::vector<std::string>(argv + 1, argv + argc), halves);
    } catch (const std::invalid_argument& e) {
        Print(verity::suite::Usage(), stderr);
        throw verity::tools::ExitError(e.what(), 2);
    }
    if (options.help) {
        Print(verity::suite::Usage());
        return 0;
    }
    const std::u8string repoText = repo.u8string();
    const verity::doctor::SystemProbe probe(std::string(repoText.begin(), repoText.end()));
    return verity::suite::RunSuite(options, halves, probe, repo, repo / "build",
                                   [](std::string_view text) { Print(text); });
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-test", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
