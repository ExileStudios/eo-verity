// verity-clientdev: the client's developer program, one command per job.
//
//   verity-clientdev build web|native [options]       configure and build the client (ClientBuild.h)
//   verity-clientdev check [options]                  the client's gate (ClientGate.h)
//   verity-clientdev eval-order [--only STAGES]       the evaluation-order audit (EvalOrder.h)
//   verity-clientdev dfm2cpp <form.dfm> <form header> <output.cpp>  the form's creation code (Dfm.h)
//
// build, check and eval-order run from the repository's root. Every child process runs at the lowest CPU priority. A
// usage error is exit 2.
#include "Arguments.h"
#include "ClientBuild.h"
#include "ClientGate.h"
#include "Dfm.h"
#include "EvalOrder.h"

#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr const char* kUsage =
    "usage: verity-clientdev <command> [arguments]\n"
    "  build web|native [--config Debug|Release|RelWithDebInfo] [--sanitize] [--target T]... [--play-lan]\n"
    "        [--operator] [--desktop] [--client 0.0.28|0.3.29k|both] [--tests-only] [--jobs N] [--keep-going]\n"
    "        [--probe [stack|heap|both]] [--opt O3|Os|Oz]\n"
    "  check [--release-1.0.0 FOLDER] [--only a,b] [--skip a,b]\n"
    "  eval-order [--only clang,gcc,query]\n"
    "  dfm2cpp FORM.dfm FORM_HEADER OUTPUT.cpp\n";

// The repository's root: the current folder, which must hold the client's sources.
fs::path Repository()
{
    const fs::path repo = fs::current_path();
    if (!fs::is_regular_file(repo / "client" / "CMakeLists.txt")) {
        throw std::runtime_error("no client/CMakeLists.txt here: run from the repository's root");
    }
    return repo;
}

int Run(int argc, char** argv)
{
    const std::vector<std::string> all(argv + 1, argv + argc);
    if (all.empty() || all[0] == "--help" || all[0] == "-h") {
        std::fputs(kUsage, all.empty() ? stderr : stdout);
        return all.empty() ? 2 : 0;
    }
    const std::string& command = all[0];
    const std::vector<std::string> args(all.begin() + 1, all.end());
    using namespace verity::clientdev;
    try {
        if (command == "build") {
            return build::Command(args, Repository());
        }
        if (command == "check") {
            return gate::Command(args, Repository());
        }
        if (command == "eval-order") {
            return evalorder::Command(args, Repository());
        }
        if (command == "dfm2cpp") {
            return dfm::Command(args);
        }
        throw UsageError("unknown command " + command);
    } catch (const UsageError& error) {
        std::fflush(stdout);
        std::fprintf(stderr, "%sverity-clientdev %s: %s\n", kUsage, command.c_str(), error.what());
        return 2;
    }
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-clientdev", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
