// verity-egfpatch: the command line in Cli.h.
#include "Cli.h"

#include "verity/tools/ToolMain.h"

int main(int argc, char** argv)
{
    const std::vector<std::string> args = verity::tools::assets::Utf8Arguments(argc, argv);
    return verity::tools::ToolMain(
        "verity-egfpatch", [&] { return verity::tools::assets::EgfpatchTool(args, VERITY_VERSION); },
        verity::tools::ExitLine::Stdout);
}
