// verity-assets: the command line in Cli.h.
#include "Cli.h"

#include "verity/tools/ToolMain.h"

int main(int argc, char** argv)
{
    const std::vector<std::string> args = verity::tools::assets::Utf8Arguments(argc, argv);
    return verity::tools::ToolMain(
        "verity-assets", [&] { return verity::tools::assets::AssetsTool(args, VERITY_VERSION); },
        verity::tools::ExitLine::Stdout);
}
