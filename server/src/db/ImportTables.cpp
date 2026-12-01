#include "db/ImportTables.h"

#include "db/PasswordStore.h"
#include "resume/Resume.h"

namespace verity::db {

namespace {

bool hasTable(Connection& c, const char* table)
{
    try {
        c.query(std::string("SELECT 1 FROM ") + table + " LIMIT 1");
        return true;
    } catch (const Error&) {
        return false;
    }
}

std::string text(const std::optional<std::string>& v)
{
    return v.value_or("");
}

} // namespace

void CreateImportTables(Connection& c)
{
    if (!HasImportPasswordsTable(c)) {
        c.exec("CREATE TABLE endl_import_passwords (ident_account INT NOT NULL PRIMARY KEY, scheme VARCHAR(16) NOT "
               "NULL, salt VARCHAR(255) NOT NULL DEFAULT '', stored VARCHAR(255) NOT NULL)");
    }
    if (!HasImportRunsTable(c)) {
        c.exec("CREATE TABLE endl_import_runs (run_id INTEGER PRIMARY KEY, source VARCHAR(16), fingerprint CHAR(64), "
               "phase VARCHAR(16), last_ident INT, started BIGINT, finished BIGINT, merge_accounts INT, "
               "merge_characters INT, merge_guilds INT, merge_banlist INT)");
    }
}

bool HasImportPasswordsTable(Connection& c)
{
    return hasTable(c, kImportPasswordsTable);
}

bool HasImportRunsTable(Connection& c)
{
    return hasTable(c, kImportRunsTable);
}

void ClearResumeTokens(Connection& c, std::optional<long long> ident)
{
    if (!hasTable(c, resume::kTokensTable)) {
        return;
    }
    c.exec(std::string("DELETE FROM ") + resume::kTokensTable +
           (ident ? " WHERE ident_account = " + std::to_string(*ident) : std::string()));
}

std::vector<ImportedPasswordRow> TakeImportedPasswords(Connection& c)
{
    std::vector<ImportedPasswordRow> rows;
    if (!HasImportPasswordsTable(c) || !HasPasswordHashColumn(c)) {
        return rows;
    }
    c.exec("DELETE FROM endl_import_passwords WHERE ident_account IN (SELECT ident FROM endl_accounts WHERE "
           "password_hash IS NOT NULL AND password_hash <> '')");
    const auto r = c.query("SELECT p.ident_account, a.account, p.scheme, p.salt, p.stored FROM endl_import_passwords "
                           "p JOIN endl_accounts a ON a.ident = p.ident_account ORDER BY p.ident_account");
    for (const auto& row : r->rows) {
        ImportedPasswordRow p;
        p.ident = std::stoll(text(row[0]));
        p.account = text(row[1]);
        p.scheme = text(row[2]);
        p.salt = text(row[3]);
        p.stored = text(row[4]);
        rows.push_back(std::move(p));
    }
    return rows;
}

std::vector<ImportRun> ImportRuns(Connection& c)
{
    std::vector<ImportRun> runs;
    if (!HasImportRunsTable(c)) {
        return runs;
    }
    const auto r = c.query("SELECT run_id, source, fingerprint, phase, last_ident, merge_accounts, merge_characters, "
                           "merge_guilds, merge_banlist FROM endl_import_runs ORDER BY run_id");
    for (const auto& row : r->rows) {
        const std::string last = text(row[4]);
        ImportRun run{std::stoll(text(row[0])),
                      text(row[1]),
                      text(row[2]),
                      text(row[3]),
                      last.empty() ? 0 : std::stoll(last),
                      std::nullopt};
        const auto& merge = row[5];
        if (merge) {
            run.merge = MergeBase{std::stoll(*merge), std::stoll(text(row[6])), std::stoll(text(row[7])),
                                  std::stoll(text(row[8]))};
        }
        runs.push_back(std::move(run));
    }
    return runs;
}

long long BeginImportRun(Connection& c, const std::string& source, const std::string& fingerprintHex,
                         const std::string& phase, long long started)
{
    const auto r = c.query("SELECT MAX(run_id) FROM endl_import_runs");
    const std::string max = r->rows.empty() ? std::string() : text(r->rows[0][0]);
    const long long runId = (max.empty() ? 0 : std::stoll(max)) + 1;
    c.exec("INSERT INTO endl_import_runs (run_id, source, fingerprint, phase, last_ident, started, finished) VALUES (" +
           std::to_string(runId) + "," + MysqlLiteral(source, FieldKind::Text) + "," +
           MysqlLiteral(fingerprintHex, FieldKind::Text) + "," + MysqlLiteral(phase, FieldKind::Text) + ",0," +
           std::to_string(started) + ",NULL)");
    return runId;
}

void AdvanceImportRun(Connection& c, long long runId, const std::string& phase, long long lastIdent)
{
    c.exec("UPDATE endl_import_runs SET phase = " + MysqlLiteral(phase, FieldKind::Text) +
           ", last_ident = " + std::to_string(lastIdent) + " WHERE run_id = " + std::to_string(runId));
}

void FinishImportRun(Connection& c, long long runId, long long finished)
{
    c.exec("UPDATE endl_import_runs SET phase = 'done', last_ident = 0, finished = " + std::to_string(finished) +
           " WHERE run_id = " + std::to_string(runId));
}

void RecordMergeBase(Connection& c, long long runId, const MergeBase& base)
{
    c.exec("UPDATE endl_import_runs SET merge_accounts = " + std::to_string(base.accounts) + ", merge_characters = " +
           std::to_string(base.characters) + ", merge_guilds = " + std::to_string(base.guilds) +
           ", merge_banlist = " + std::to_string(base.banlist) + " WHERE run_id = " + std::to_string(runId));
}

long long RecordImportRun(Connection& c, const std::string& source, const std::string& fingerprintHex,
                          long long started, long long finished)
{
    const long long runId = BeginImportRun(c, source, fingerprintHex, "done", started);
    FinishImportRun(c, runId, finished);
    return runId;
}

} // namespace verity::db
