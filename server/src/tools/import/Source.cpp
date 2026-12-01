#include "tools/import/Source.h"

#include "verity/tools/Text.h"
#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>

namespace verity::import {

namespace {

// A source file: one that cannot be read is the source's error (exit 5).
std::string readFile(const std::filesystem::path& path)
{
    try {
        return tools::ReadFile(path);
    } catch (const std::runtime_error& e) {
        throw SourceError(e.what());
    }
}

bool identifierChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

// The first `upper` (a keyword in upper case) in `s` from `from`, matched without case as a whole word: never inside a
// quoted string, a `quoted` name or a -- comment, and with no name character either side, so "values" in a table's
// name is not VALUES.
std::size_t findWord(const std::string& s, const char* upper, std::size_t from = 0)
{
    const std::string w(upper);
    char quote = 0;
    for (std::size_t i = from; i < s.size(); ++i) {
        const char c = s[i];
        if (quote != 0) {
            if (c == '\\' && quote != '`') {
                ++i; // an escaped character, never the closing quote
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') {
            quote = c;
            continue;
        }
        if (c == '-' && s.compare(i, 3, "-- ") == 0) {
            i = std::min(s.find('\n', i), s.size());
            continue;
        }
        if (i + w.size() > s.size()) {
            break;
        }
        if (i > 0 && identifierChar(s[i - 1])) {
            continue;
        }
        bool same = true;
        for (std::size_t k = 0; k < w.size() && same; ++k) {
            same = std::toupper(static_cast<unsigned char>(s[i + k])) == w[k];
        }
        const std::size_t end = i + w.size();
        if (same && (!identifierChar(w.back()) || end >= s.size() || !identifierChar(s[end]))) {
            return i;
        }
    }
    return std::string::npos;
}

} // namespace

bool Table::has(const std::string& column) const
{
    return std::find(columns.begin(), columns.end(), column) != columns.end();
}

std::size_t Table::index(const std::string& column) const
{
    const auto it = std::find(columns.begin(), columns.end(), column);
    if (it == columns.end()) {
        throw std::out_of_range("no column " + column);
    }
    return static_cast<std::size_t>(it - columns.begin());
}

const Table* Source::table(const std::string& name) const
{
    const auto it = tables.find(name);
    return it == tables.end() ? nullptr : &it->second;
}

Source ReadSource(const std::string& from)
{
    if (from.rfind("sqlite:", 0) == 0) {
        return ReadSqliteSource(from.substr(7));
    }
    if (from.rfind("dump:", 0) == 0) {
        return ReadDumpSource(from.substr(5));
    }
    if (from.rfind("csv:", 0) == 0) {
        return ReadCsvSource(from.substr(4));
    }
    throw SourceError("--from must be sqlite:PATH, dump:PATH or csv:DIR");
}

Source ReadSqliteSource(const std::string& path)
{
    if (!std::filesystem::is_regular_file(path)) {
        throw SourceError(path + " is not a file");
    }
    sqlite3* raw = nullptr;
    // Read-only: the import never writes to its source.
    if (sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        const std::string why = raw != nullptr ? sqlite3_errmsg(raw) : "out of memory";
        sqlite3_close(raw);
        throw SourceError("cannot open " + path + " as SQLite: " + why);
    }
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, &sqlite3_close);
    auto prepare = [&](const std::string& sql) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db.get(), sql.c_str(), -1, &st, nullptr) != SQLITE_OK) {
            throw SourceError("cannot read " + path + ": " + sqlite3_errmsg(db.get()));
        }
        return std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>(st, &sqlite3_finalize);
    };
    Source source;
    source.engine = "sqlite";
    source.path = path;
    std::vector<std::string> names;
    {
        auto st = prepare("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' "
                          "ORDER BY name");
        while (sqlite3_step(st.get()) == SQLITE_ROW) {
            names.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 0)));
        }
    }
    for (const auto& name : names) {
        std::string quoted = "\"";
        for (const char c : name) {
            quoted += c == '"' ? std::string("\"\"") : std::string(1, c);
        }
        quoted += '"';
        auto st = prepare("SELECT * FROM " + quoted + " ORDER BY rowid");
        Table table;
        const int n = sqlite3_column_count(st.get());
        for (int i = 0; i < n; ++i) {
            table.columns.push_back(tools::Lower(sqlite3_column_name(st.get(), i)));
        }
        int step = 0;
        while ((step = sqlite3_step(st.get())) == SQLITE_ROW) {
            Row row;
            for (int i = 0; i < n; ++i) {
                if (sqlite3_column_type(st.get(), i) == SQLITE_NULL) {
                    row.emplace_back(std::nullopt);
                } else {
                    const auto* bytes = static_cast<const char*>(sqlite3_column_blob(st.get(), i));
                    const int size = sqlite3_column_bytes(st.get(), i);
                    // A number reads back as its text: column_blob of an INTEGER is its decimal form.
                    row.emplace_back(bytes != nullptr ? std::string(bytes, static_cast<std::size_t>(size))
                                                      : std::string());
                }
            }
            table.rows.push_back(std::move(row));
        }
        if (step != SQLITE_DONE) {
            std::string problem = "cannot read ";
            problem.append(path).append(" table ").append(name).append(": ").append(sqlite3_errmsg(db.get()));
            throw SourceError(problem);
        }
        source.tables[tools::Lower(name)] = std::move(table);
    }
    return source;
}

Source ReadDumpSource(const std::string& path)
{
    const std::string text = readFile(path);
    Source source;
    source.engine = "dump";
    source.path = path;
    // mysqldump writes the connection's character set as /*!40101 SET NAMES x */ (a comment SplitStatements drops),
    // in its header: only a SET NAMES before the first table or row counts, never text inside a row.
    const std::size_t names = findWord(text, "SET NAMES ");
    if (names != std::string::npos && names < std::min(findWord(text, "CREATE "), findWord(text, "INSERT "))) {
        for (std::size_t i = names + 10; i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) != 0);
             ++i) {
            source.dumpCharset += static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
        }
        if (source.dumpCharset == "utf8" || source.dumpCharset == "utf8mb4" || source.dumpCharset == "utf8mb3") {
            source.textEncoding = "utf-8";
        }
    }
    for (const auto& statement : SplitStatements(text)) {
        if (StartsWithWord(statement, "CREATE")) {
            const std::size_t t = findWord(statement, "TABLE");
            if (t == std::string::npos) {
                continue;
            }
            std::string probe = statement.substr(0, statement.find('('));
            probe = probe.substr(t);
            std::string name;
            const std::size_t tick = probe.find('`');
            if (tick != std::string::npos) {
                name = probe.substr(tick + 1, probe.find('`', tick + 1) - tick - 1);
            } else {
                std::istringstream words(probe);
                std::string w;
                while (words >> w) {
                    name = w; // the last word before '(' (after TABLE and IF NOT EXISTS)
                }
            }
            auto& table = source.tables[tools::Lower(name)];
            if (table.columns.empty()) {
                table.columns = CreateColumns(statement);
            }
            continue;
        }
        // mysqldump writes a table's rows as INSERT, or as REPLACE with --replace (the same rows); a statement that
        // changes rows any other way would make the import read rows the source does not hold
        for (const char* changes : {"UPDATE", "DELETE", "TRUNCATE", "LOAD", "CALL", "HANDLER"}) {
            if (StartsWithWord(statement, changes)) {
                throw SourceError(path + ": a " + changes +
                                  " statement: a dump's rows are read from its INSERT and REPLACE statements only, "
                                  "as mysqldump writes them (EOSERV_IMPORT.md 8.2)");
            }
        }
        if (!StartsWithWord(statement, "INSERT") && !StartsWithWord(statement, "REPLACE")) {
            continue; // DROP, LOCK, SET ... are not run and not needed
        }
        const std::string name = tools::Lower(InsertTable(statement));
        auto& table = source.tables[name];
        const auto columns = InsertColumns(statement);
        auto rows = InsertRows(statement);
        if (!columns.empty()) {
            std::vector<std::string> named;
            named.reserve(columns.size());
            for (const auto& c : columns) {
                named.push_back(tools::Lower(c));
            }
            if (table.columns.empty()) {
                table.columns = named;
            }
            // mysqldump --complete-insert names every column; an INSERT naming fewer would leave the others to the
            // source server's defaults, which a dump does not hold
            if (named.size() != table.columns.size()) {
                std::string problem = path;
                problem.append(": an INSERT into ").append(name).append(" names ").append(std::to_string(named.size()));
                problem.append(" of its ").append(std::to_string(table.columns.size()));
                problem.append(" columns: a dump's INSERT gives every column, as mysqldump writes it");
                throw SourceError(problem);
            }
            if (named != table.columns) {
                // An INSERT naming its columns in another order: put each value under the table's column.
                for (auto& row : rows) {
                    if (row.size() != named.size()) {
                        std::string problem = path;
                        problem.append(": an INSERT into ").append(name).append(" has ");
                        problem.append(std::to_string(row.size())).append(" values for ");
                        problem.append(std::to_string(named.size())).append(" columns");
                        throw SourceError(problem);
                    }
                    Row ordered(table.columns.size());
                    for (std::size_t i = 0; i < named.size() && i < row.size(); ++i) {
                        const auto at = std::find(table.columns.begin(), table.columns.end(), named[i]);
                        if (at == table.columns.end()) {
                            std::string problem = path;
                            problem.append(": an INSERT into ").append(name).append(" names an unknown column ");
                            problem.append(named[i]);
                            throw SourceError(problem);
                        }
                        ordered[static_cast<std::size_t>(at - table.columns.begin())] = row[i];
                    }
                    row = std::move(ordered);
                }
            }
        }
        for (auto& row : rows) {
            if (row.size() != table.columns.size()) {
                std::string problem = path;
                problem.append(": an INSERT into ").append(name).append(" has ").append(std::to_string(row.size()));
                problem.append(" values for ").append(std::to_string(table.columns.size())).append(" columns");
                throw SourceError(problem);
            }
            table.rows.push_back(std::move(row));
        }
    }
    return source;
}

std::vector<Row> CsvRecords(const std::string& text, const std::string& where)
{
    std::vector<Row> records;
    Row record;
    std::size_t line = 1;
    std::size_t i = 0;
    auto endOfRecord = [&](std::size_t at) {
        return at >= text.size() || text[at] == '\n' ||
               (text[at] == '\r' && at + 1 < text.size() && text[at + 1] == '\n');
    };
    auto skipLineEnd = [&] {
        i += text[i] == '\r' ? std::size_t{2} : std::size_t{1};
        ++line;
    };
    while (i < text.size()) {
        if (record.empty() && endOfRecord(i)) {
            skipLineEnd(); // a blank line holds no record
            continue;
        }
        if (text[i] == '"') {
            std::string field;
            ++i;
            for (;;) {
                if (i >= text.size()) {
                    throw SourceError(where + ": a quoted field from line " + std::to_string(line) + " is not closed");
                }
                if (text[i] == '"') {
                    if (i + 1 < text.size() && text[i + 1] == '"') {
                        field += '"';
                        i += 2;
                        continue;
                    }
                    ++i;
                    break;
                }
                if (text[i] == '\n') {
                    ++line;
                }
                field += text[i++];
            }
            record.emplace_back(std::move(field));
            if (i < text.size() && text[i] != ',' && !endOfRecord(i)) {
                throw SourceError(where + " line " + std::to_string(line) + ": a character after a closing quote");
            }
        } else {
            std::string field;
            while (i < text.size() && text[i] != ',' && !endOfRecord(i)) {
                if (text[i] == '"') {
                    throw SourceError(where + " line " + std::to_string(line) +
                                      ": a quote inside a field that is "
                                      "not quoted");
                }
                field += text[i++];
            }
            record.emplace_back(field.empty() ? Value() : Value(std::move(field)));
        }
        if (i < text.size() && text[i] == ',') {
            ++i;
            if (i >= text.size()) {
                record.emplace_back(std::nullopt); // the text ends on an empty last field
            }
            continue;
        }
        records.push_back(std::move(record));
        record.clear();
        if (i < text.size()) {
            skipLineEnd();
        }
    }
    if (!record.empty()) {
        records.push_back(std::move(record));
    }
    return records;
}

namespace {

} // namespace

Source ReadCsvSource(const std::string& folder)
{
    namespace fs = std::filesystem;
    if (!fs::is_directory(folder)) {
        throw SourceError(folder + " is not a folder");
    }
    Source source;
    source.engine = "csv";
    source.path = folder;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(folder)) {
        if (entry.is_regular_file() && tools::Lower(tools::PathToUtf8(entry.path().extension())) == ".csv") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        throw SourceError(folder + " holds no .csv file");
    }
    std::string encoding;
    for (const auto& file : files) {
        const std::string name = tools::Lower(tools::PathToUtf8(file.stem()));
        const std::string where = tools::PathToUtf8(file.filename());
        if (source.tables.count(name) != 0) {
            std::string problem = folder;
            problem.append(" holds two files of the table ").append(name);
            throw SourceError(problem);
        }
        std::string text = readFile(file);
        // "" for a file of ASCII only without the mark: it reads the same either way
        std::string fileEncoding;
        if (text.rfind("\xEF\xBB\xBF", 0) == 0) {
            text.erase(0, 3);
            fileEncoding = "utf-8";
        } else if (tools::ReadsAsUtf8(text)) {
            throw SourceError(where +
                              " reads as UTF-8 but has no byte order mark, so its text cannot be told apart "
                              "from Windows-1252: export it again with the mark (Export-Csv -Encoding utf8BOM)");
        } else if (std::any_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) > 0x7F; })) {
            fileEncoding = "cp1252";
        }
        if (!encoding.empty() && !fileEncoding.empty() && fileEncoding != encoding) {
            std::string problem = where;
            problem.append(" is ").append(fileEncoding).append(" and another file of the folder is ").append(encoding);
            problem.append(": export every table the same way");
            throw SourceError(problem);
        }
        if (!fileEncoding.empty()) {
            encoding = fileEncoding;
        }
        auto records = CsvRecords(text, where);
        if (!records.empty() && records.front().size() == 1) {
            const auto& head = records.front()[0];
            if (head && head->rfind("#TYPE ", 0) == 0) {
                records.erase(records.begin()); // Windows PowerShell's Export-Csv names the .NET type first
            }
        }
        Table table;
        if (records.empty()) {
            // Export-Csv writes nothing at all for a table with no rows: an empty table whose columns are not known
            source.tables[name] = std::move(table);
            continue;
        }
        for (const auto& column : records.front()) {
            table.columns.push_back(tools::Lower(tools::Trim(column.value_or(""))));
        }
        for (std::size_t r = 1; r < records.size(); ++r) {
            if (records[r].size() != table.columns.size()) {
                throw SourceError(where + ": record " + std::to_string(r) + " has " +
                                  std::to_string(records[r].size()) + " fields for " +
                                  std::to_string(table.columns.size()) + " columns");
            }
            table.rows.push_back(std::move(records[r]));
        }
        source.tables[name] = std::move(table);
    }
    source.textEncoding = encoding.empty() ? "cp1252" : encoding;
    return source;
}

std::vector<std::string> SplitStatements(const std::string& text)
{
    std::vector<std::string> out;
    std::string current;
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\'' || c == '"' || c == '`') {
            const char quote = c;
            current += c;
            ++i;
            while (i < text.size()) {
                const char d = text[i];
                current += d;
                ++i;
                if (d == '\\' && quote != '`' && i < text.size()) {
                    current += text[i];
                    ++i;
                    continue;
                }
                if (d == quote) {
                    if (i < text.size() && text[i] == quote) {
                        current += text[i];
                        ++i;
                        continue;
                    }
                    break;
                }
            }
            continue;
        }
        if ((c == '-' && i + 1 < text.size() && text[i + 1] == '-') || c == '#') {
            while (i < text.size() && text[i] != '\n') {
                ++i;
            }
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            const std::size_t end = text.find("*/", i + 2);
            i = end == std::string::npos ? text.size() : end + 2;
            continue;
        }
        if (c == ';') {
            out.push_back(current);
            current.clear();
            ++i;
            continue;
        }
        current += c;
        ++i;
    }
    out.push_back(current);
    std::vector<std::string> nonEmpty;
    for (auto& s : out) {
        if (s.find_first_not_of(" \t\r\n") != std::string::npos) {
            nonEmpty.push_back(s);
        }
    }
    return nonEmpty;
}

bool StartsWithWord(const std::string& s, const char* word)
{
    const std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) {
        return false;
    }
    std::size_t n = 0;
    while (word[n] != '\0') {
        if (a + n >= s.size() || std::toupper(static_cast<unsigned char>(s[a + n])) != word[n]) {
            return false;
        }
        ++n;
    }
    return a + n >= s.size() || !identifierChar(s[a + n]); // a whole word: INSERT, never INSERTED
}

std::string InsertTable(const std::string& s)
{
    std::size_t i = findWord(s, "INTO");
    if (i == std::string::npos) {
        return "";
    }
    i = s.find_first_not_of(" \t\r\n", i + 4);
    if (i == std::string::npos) {
        return "";
    }
    std::string name;
    if (s[i] == '`') {
        const std::size_t end = s.find('`', i + 1);
        name = s.substr(i + 1, end - i - 1);
    } else {
        while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) != 0 || s[i] == '_' || s[i] == '.')) {
            name += s[i++];
        }
    }
    const std::size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(dot + 1);
}

std::vector<std::string> InsertColumns(const std::string& s)
{
    const std::size_t values = findWord(s, "VALUES");
    const std::size_t open = s.find('(');
    if (values == std::string::npos || open == std::string::npos || open > values) {
        return {};
    }
    std::vector<std::string> columns;
    std::string name;
    for (std::size_t i = open + 1; i < values && s[i] != ')'; ++i) {
        if (s[i] == ',') {
            columns.push_back(name);
            name.clear();
        } else if (s[i] != '`' && std::isspace(static_cast<unsigned char>(s[i])) == 0) {
            name += s[i];
        }
    }
    if (!name.empty()) {
        columns.push_back(name);
    }
    return columns;
}

std::vector<Row> InsertRows(const std::string& s, EmptyValues empty)
{
    std::vector<Row> rows;
    std::size_t i = findWord(s, "VALUES");
    if (i == std::string::npos) {
        return rows;
    }
    i += 6;
    auto skip = [&] {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])) != 0) {
            ++i;
        }
    };
    auto at = [&](std::size_t k) { return k < s.size() ? s[k] : '\0'; };
    for (;;) {
        skip();
        if (at(i) != '(') {
            break;
        }
        ++i;
        Row row;
        for (;;) {
            skip();
            if (at(i) == '\'' || at(i) == '"') {
                const char quote = s[i++];
                std::string v;
                bool closed = false;
                while (i < s.size()) {
                    const char d = s[i];
                    if (d == '\\' && i + 1 < s.size()) {
                        const char e = s[i + 1];
                        v += e == '0'   ? '\0'
                             : e == 'n' ? '\n'
                             : e == 'r' ? '\r'
                             : e == 't' ? '\t'
                             : e == 'Z' ? '\x1A'
                             : e == 'b' ? '\b'
                                        : e;
                        i += 2;
                        continue;
                    }
                    if (d == quote) {
                        if (at(i + 1) == quote) {
                            v += quote;
                            i += 2;
                            continue;
                        }
                        ++i;
                        closed = true;
                        break;
                    }
                    v += d;
                    ++i;
                }
                if (!closed) {
                    throw SourceError("a string in VALUES is not closed");
                }
                row.emplace_back(v);
            } else if (s.compare(i, 4, "NULL") == 0) {
                row.emplace_back(std::nullopt);
                i += 4;
            } else if (s.compare(i, 2, "0x") == 0) {
                i += 2;
                std::string v;
                while (i + 1 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i])) != 0 &&
                       std::isxdigit(static_cast<unsigned char>(s[i + 1])) != 0) {
                    v += static_cast<char>(std::stoi(s.substr(i, 2), nullptr, 16));
                    i += 2;
                }
                row.emplace_back(v);
            } else {
                std::string v;
                while (i < s.size() && s[i] != ',' && s[i] != ')') {
                    v += s[i++];
                }
                v = tools::Trim(v);
                if (v.empty() && empty == EmptyValues::Refused) {
                    throw SourceError("an empty value in VALUES");
                }
                if (!v.empty() && v[0] == '_') {
                    // _binary '...': a dump made without --hex-blob, whose binary bytes went through the connection's
                    // character set
                    throw SourceError("a value with a character set introducer (" + v.substr(0, v.find(' ')) +
                                      "): make the dump with --hex-blob, which writes binary values as 0x literals "
                                      "(EOSERV_IMPORT.md 8.2)");
                }
                row.emplace_back(v);
            }
            skip();
            if (at(i) == ',') {
                ++i;
                continue;
            }
            if (at(i) == ')') {
                ++i;
                break;
            }
            throw SourceError("unreadable VALUES near: " + s.substr(i, 40));
        }
        rows.push_back(std::move(row));
        skip();
        if (at(i) == ',') {
            ++i;
            continue;
        }
        break;
    }
    return rows;
}

std::vector<std::string> CreateColumns(const std::string& s)
{
    const std::size_t open = s.find('(');
    if (open == std::string::npos) {
        return {};
    }
    std::vector<std::string> parts;
    std::string part;
    int depth = 0;
    char quote = 0;
    for (std::size_t i = open + 1; i < s.size(); ++i) {
        const char c = s[i];
        if (quote != 0) {
            part += c;
            if (c == '\\' && quote != '`' && i + 1 < s.size()) {
                part += s[++i]; // an escaped character (COMMENT 'it\'s'), never the closing quote
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') {
            quote = c;
            part += c;
            continue;
        }
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            if (depth == 0) {
                parts.push_back(part);
                break;
            }
            --depth;
        } else if (c == ',' && depth == 0) {
            parts.push_back(part);
            part.clear();
            continue;
        }
        part += c;
    }
    static const std::set<std::string> notColumns = {"PRIMARY", "KEY",      "UNIQUE",  "INDEX", "CONSTRAINT",
                                                     "FOREIGN", "FULLTEXT", "SPATIAL", "CHECK"};
    std::vector<std::string> columns;
    for (const auto& p : parts) {
        const std::string t = tools::Trim(p);
        if (t.empty()) {
            continue;
        }
        std::string name;
        if (t[0] == '`' || t[0] == '"') {
            name = t.substr(1, t.find(t[0], 1) - 1);
        } else {
            std::size_t k = 0;
            while (k < t.size() && (std::isalnum(static_cast<unsigned char>(t[k])) != 0 || t[k] == '_')) {
                name += t[k++];
            }
            if (notColumns.count(tools::Upper(name)) != 0) {
                continue;
            }
        }
        columns.push_back(tools::Lower(name));
    }
    return columns;
}

} // namespace verity::import
