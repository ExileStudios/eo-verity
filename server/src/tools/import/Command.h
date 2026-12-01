// The import commands of verity-dbtool (docs/server/EOSERV_IMPORT.md 8 and 9): import-eoserv, set-password and
// ban-account (setup is in tools/Setup.h). Each returns its exit code (8.6) and never prompts.
#pragma once

#include "db/Database.h"

#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace verity::import {

// Makes a connection (not yet opened) to a database; the tests give a fake one.
using Connector = std::function<std::unique_ptr<db::Connection>(const db::Config&)>;
// Reads an environment variable: nullopt when it is not set.
using EnvironmentReader = std::function<std::optional<std::string>(const std::string&)>;

// Everything the commands need from the outside, so the tests can give their own.
struct Context {
    std::string version;      // VERITY_VERSION
    std::string sqliteSchema; // server/sql/schema.sqlite.sql
    std::ostream* out = nullptr;
    std::ostream* err = nullptr;
    std::istream* in = nullptr; // set-password's stdin
    std::string mysqlSchema;    // server/sql/schema.mysql.sql, for setup --mysql
    Connector connect;          // empty: db::MakeConnection
    EnvironmentReader env;      // empty: the process environment

    std::unique_ptr<db::Connection> connection(const db::Config& config) const;
    std::optional<std::string> environment(const std::string& name) const;
};

// True when the arguments ask for help (--help or -h): a request, not a usage error, so the command prints its usage on
// stdout and exits 0, as verity-server and verity-worldtool do
bool AsksForHelp(const std::vector<std::string>& args);

// verity-dbtool import-eoserv ... (args without the command name)
int ImportEoserv(const std::vector<std::string>& args, const Context& context);

// verity-dbtool verify-import ... (EOSERV_IMPORT.md 10.3): the source read again and mapped as import-eoserv maps it,
// then compared with the target row by row and field by field, a carried password by checking that the target's value
// takes the source's. The report lists the issues the import named; exit 0 when the target holds exactly that, 1 when
// it differs (each difference printed), and the import's codes for a source or target it cannot use.
int VerifyImport(const std::vector<std::string>& args, const Context& context);

// verity-dbtool set-password (<db.sqlite> | --config FILE) <account>: the account's password_hash from a password
// read from stdin (its first line) or from the file VERITY_SET_PASSWORD_FILE names; never from an argument. The
// password takes the original's rule (lower case, 21 characters dropped), as every argon2id password does. Its
// carried password, if any, goes.
int SetPassword(const std::vector<std::string>& args, const Context& context);

// ban-account and unban-account: endl_accounts.banned = 1 or 0, the original's permanent account ban (the login
// refuses banned > 0). Refused while the target shows a running server (a character online).
int BanAccount(const std::vector<std::string>& args, const Context& context, bool ban);

// A secret from the environment: NAME itself, else the file NAME_FILE names (one trailing newline is not part of
// it). nullopt when neither is set; throws std::runtime_error when the file cannot be read.
std::optional<std::string> Secret(const Context& context, const std::string& name);

} // namespace verity::import
