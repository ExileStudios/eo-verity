// verity-doctor: what building and testing EO Verity needs, present or missing, and how to get it (Doctor.h). Run
// from the repository's root:
//
//   verity-doctor [--for part,part]
//
// Exit 0 when every required tool of the chosen parts is present, 1 when one is missing or too old, 2 for a command
// line it does not take.
#include "Doctor.h"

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
    if (!fs::exists(repo / "CMakePresets.json")) {
        throw std::runtime_error("no CMakePresets.json here: run from the repository's root");
    }
    const std::u8string utf8 = repo.u8string();
    const verity::doctor::SystemProbe probe(std::string(utf8.begin(), utf8.end()));
    verity::doctor::Report report;
    try {
        report = verity::doctor::Diagnose(std::vector<std::string>(argv + 1, argv + argc), probe);
    } catch (const std::invalid_argument& e) {
        Print(verity::doctor::Usage(), stderr);
        throw verity::tools::ExitError(e.what(), 2);
    }
    Print(report.text, stdout);
    return report.code;
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-doctor", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
