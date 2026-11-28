// verity-source-ledger: the ported game units against the archive, by the source ledger (Ledger.h).
//
//   verity-source-ledger <archive GameServer folder>              checks; exit 1 when there is a problem
//   verity-source-ledger <archive GameServer folder> --propose    prints the unlisted hunks as ledger blocks
//
// Run from the repository's root: it reads server/src/game, docs/server/adaptations.ledger and
// docs/server/ADAPTATIONS.md there.
#include "Ledger.h"

#include "verity/tools/Text.h"
#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

constexpr const char* kUsage = "usage: verity-source-ledger <archive GameServer folder> [--propose]";

void Print(const std::string& text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
}

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    std::optional<fs::path> archive;
    bool propose = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--propose") {
            propose = true;
        } else if (arg.rfind("--", 0) == 0 || archive) {
            throw std::runtime_error(kUsage);
        } else {
            archive = fs::path(arg);
        }
    }
    if (!archive) {
        throw std::runtime_error(kUsage);
    }
    const fs::path portDir = fs::path("server") / "src" / "game";
    const fs::path docs = fs::path("docs") / "server";
    if (!fs::is_directory(portDir) || !fs::is_directory(docs)) {
        throw std::runtime_error("no server/src/game or docs/server folder here: run from the repository's root");
    }
    const fs::path ledgerFile = docs / "adaptations.ledger";
    const verity::ledger::Ledger ledger = fs::exists(ledgerFile)
                                              ? verity::ledger::ParseLedger(verity::tools::ReadFile(ledgerFile))
                                              : verity::ledger::Ledger{};
    const auto ids = verity::ledger::AdaptationIds(verity::tools::ReadFile(docs / "ADAPTATIONS.md"));
    const verity::ledger::Result result = verity::ledger::Check(*archive / "src", portDir, ledger, ids);
    if (propose) {
        Print(verity::ledger::Proposal(result));
        return 0;
    }
    Print(verity::ledger::Report(result));
    return result.errors.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain(
        "verity-source-ledger", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
