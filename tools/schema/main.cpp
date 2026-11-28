// verity-gen-schema: server/sql/schema.sqlite.sql and server/sql/schema.mysql.sql from the author's MySQL install
// script (Schema.h, docs/server/SCHEMA.md).
//
//   verity-gen-schema <db_install.sql>      run from the repository's root; writes both files
#include "Schema.h"

#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"
#include "verity/tools/ToolMain.h"

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

int Run(int argc, char** argv)
{
    namespace fs = std::filesystem;
    if (argc < 2) {
        throw std::runtime_error("usage: verity-gen-schema <db_install.sql> (run from the repository's root)");
    }
    const auto tables = verity::schema::Parse(verity::tools::ReadTextFile(argv[1]));
    const std::string sqlite = verity::tools::Latin1ToUtf8(verity::schema::SqliteSchema(tables));
    const std::string mysql = verity::tools::Latin1ToUtf8(verity::schema::MysqlSchema(tables));
    if (!fs::is_directory("server")) {
        throw std::runtime_error("no server folder here: run from the repository's root");
    }
    const fs::path sqlitePath = fs::path("server") / "sql" / "schema.sqlite.sql";
    const fs::path mysqlPath = fs::path("server") / "sql" / "schema.mysql.sql";
    fs::create_directories(sqlitePath.parent_path());
    verity::tools::WriteFile(sqlitePath, sqlite);
    verity::tools::WriteFile(mysqlPath, mysql);
    std::printf("%s, %s: %zu tables\n", sqlitePath.string().c_str(), mysqlPath.string().c_str(), tables.size());
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return verity::tools::ToolMain("verity-gen-schema", [&] { return Run(argc, argv); }, verity::tools::ExitLine::None);
}
