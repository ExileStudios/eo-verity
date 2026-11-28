// verity-inventory: the inventory of the original 0.0.28 GameServer source, from the archive (Inventory.h).
//
//   verity-inventory <archive GameServer folder> [section]   prints the section as Markdown, or every section ("all",
//                                                            the default): units, borland, handlers, commands,
//                                                            callbacks, sql, columns, config, files, quirks
//   verity-inventory --docs <archive GameServer folder>      run from the repository's root: regenerates
//                                                            docs/server/INVENTORY.md (INVENTORY.head.md and the
//                                                            generated sections) and docs/server/FEATURES.md (the
//                                                            feature ledger, with features_status.tsv's statuses)
#include "Inventory.h"

#include "verity/tools/Text.h"
#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Print(const std::string& text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
}

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    using verity::inventory::Source;
    if (argc >= 2 && std::string(argv[1]) == "--docs") {
        if (argc < 3) {
            throw std::runtime_error("usage: verity-inventory --docs <archive GameServer folder>");
        }
        const fs::path docs = fs::path("docs") / "server";
        if (!fs::is_directory(docs)) {
            throw std::runtime_error("no docs/server folder here: run from the repository's root");
        }
        Print(verity::inventory::WriteDocs(Source(argv[2]), docs) + "\n");
        return 0;
    }
    if (argc < 2) {
        throw std::runtime_error("usage: verity-inventory <archive GameServer folder> [section] | --docs <folder>");
    }
    const Source source(argv[1]);
    const std::string section = argc > 2 ? argv[2] : "all";
    const std::vector<std::string> names = section == "all" ? Source::SectionNames() : std::vector{section};
    for (const std::string& name : names) {
        Print("### " + name + "\n\n");
        std::string text;
        for (const std::string& row : source.section(name)) {
            text += row + "\n";
        }
        Print(verity::tools::Latin1ToUtf8(text.empty() ? std::string("\n") : text) + "\n");
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-inventory", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
