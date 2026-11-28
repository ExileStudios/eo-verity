#include "db/Database.h"

#include <utility>

namespace verity::db {

namespace {
Config& config()
{
    static Config c;
    return c;
}
} // namespace

void SetConfig(Config c)
{
    config() = std::move(c);
}

const Config& GetConfig()
{
    return config();
}

std::unique_ptr<Connection> MakeConnection(const Config& c)
{
    if (c.backend == "sqlite") {
        return MakeSqliteConnection(c.sqlitePath);
    }
#if defined(VERITY_WITH_MYSQL)
    if (c.backend == "mysql") {
        return MakeMysqlConnection(c);
    }
#endif
    throw Error("unknown database backend '" + c.backend + "'");
}

} // namespace verity::db
