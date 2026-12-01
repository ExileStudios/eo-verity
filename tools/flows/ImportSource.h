// Source databases for the EOSERV and etheos import tests (docs/server/EOSERV_IMPORT.md 10.1), with synthetic rows:
// no real player data and no game data.
//
//   verity-flow import-source --out DIR [--schema NAME ...]
//
// Each source is made from the public schema scripts in tests/fixtures/import/db/ (EOSERV's and etheos's install.sql
// and upgrades, zlib licence: THIRD_PARTY_NOTICES.md). The rows hold the edge cases the import must handle
// (EOSERV_IMPORT.md 1.2 to 1.6): a carried password with characters the original drops, a long bank list, a gold stack
// past the original's limit, a level past 250, a guild founder, an orphan character, a fourth character, each kind of
// ban. Every value comes from kSeed (SeededRandom), so two runs, on any compiler, write the same bytes.
//
// For DIR it writes, per schema, NAME.sdb (SQLite, as EOSERV's sqlite driver keeps it) and NAME.sql (a mysqldump of
// it, `SET NAMES utf8mb4`), and salt.txt. The flows use Build, Dump and CsvFolder directly.
#pragma once

#include "Sqlite.h"

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace verity::flows::importsource {

inline constexpr std::uint64_t kSeed = 1300;
inline constexpr std::string_view kSalt = "pepper";
inline constexpr std::array<std::string_view, 4> kSchemas = {"eoserv-0.7.0", "eoserv-0.5.3", "eoserv-0.5.2",
                                                             "etheos-0.7.1"};

// What EOSERV stores for a password (World::LoginCheck: sha256(PasswordSalt + username + password), in hex).
std::string EoservValue(std::string_view username, std::string_view password, std::string_view salt = kSalt);

// The schema scripts' folder in the repository.
std::filesystem::path FixturesFolder(const std::filesystem::path& repo);

// A new SQLite source at `path` (replaced if it is there). Throws FlowError for an unknown schema.
void Build(const std::filesystem::path& repo, const std::filesystem::path& path,
           std::string_view schema = "eoserv-0.7.0");
// A mysqldump-style script of the same source at `path`: utf8mb4, the CREATE TABLE statements, one INSERT per table.
void Dump(const std::filesystem::path& repo, const std::filesystem::path& path,
          std::string_view schema = "eoserv-0.7.0");
// The same source as a folder of TABLE.csv files, as SQL Server's tools export etheos's tables (UTF-8 with the byte
// order mark, CRLF, a header row, RFC 4180 quoting as Export-Csv -UseQuotes AsNeeded; a table with no rows is a file
// holding the byte order mark alone).
void CsvFolder(const std::filesystem::path& repo, const std::filesystem::path& folder,
               std::string_view schema = "etheos-0.7.1");

// A value as a MySQL literal: NULL, a number as it is, text quoted with its backslashes, quotes and line ends escaped.
std::string Literal(const Cell& cell);

int ImportSourceCommand(const std::vector<std::string>& args);

} // namespace verity::flows::importsource
