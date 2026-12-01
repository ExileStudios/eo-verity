#include <DBTables.hpp>

#include "db/Database.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace Dbtables {

namespace {

std::mutex& registryMutex()
{
    static std::mutex m;
    return m;
}

std::vector<TDatabase*>& databases()
{
    static std::vector<TDatabase*> list;
    return list;
}

TFieldKind fieldKind(verity::db::FieldKind kind)
{
    switch (kind) {
    case verity::db::FieldKind::Integer:
        return fkInteger;
    case verity::db::FieldKind::Float:
        return fkFloat;
    case verity::db::FieldKind::Date:
        return fkDate;
    case verity::db::FieldKind::Text:
        break;
    }
    return fkString;
}

// atoi's value: the leading number, 0 when there is none (glibc's and the UCRT's atoi are strtol cast to int).
int leadingInt(const std::string& text)
{
    return static_cast<int>(std::strtol(text.c_str(), nullptr, 10));
}

} // namespace

// ---- TField: the BDE field classes' conversions (Delphi 5 DB.pas).

TField::TField(TQuery* query, int index, AnsiString name, TFieldKind kind)
    : AsString(this), AsInteger(this), FieldName(std::move(name)), query_(query), index_(index), kind_(kind)
{
}

bool TField::IsNull() const
{
    const auto* result = query_->result();
    if (result == nullptr || query_->row() >= static_cast<int>(result->rows.size())) {
        return true;
    }
    return !result->rows[static_cast<std::size_t>(query_->row())][static_cast<std::size_t>(index_)].has_value();
}

// The raw text of the current row's value; "" for NULL or when there is no current row.
static std::string rawValue(const TQuery* query, int index)
{
    const auto* result = query->result();
    if (result == nullptr || query->row() >= static_cast<int>(result->rows.size())) {
        return {};
    }
    const auto& v = result->rows[static_cast<std::size_t>(query->row())][static_cast<std::size_t>(index)];
    return v.value_or(std::string());
}

AnsiString TField::GetAsString() const
{
    if (IsNull()) {
        return "";
    }
    const std::string raw = rawValue(query_, index_);
    switch (kind_) {
    case fkInteger:
        return IntToStr(leadingInt(raw)); // Str(L, Result)
    case fkFloat:
        return FloatToStr(std::strtod(raw.c_str(), nullptr));
    case fkDate: {
        // The MySQL ODBC driver's text, 'YYYY-MM-DD', not ShortDateFormat: oracle run E (s40) has the guild info
        // reply carry endl_guilds.signup as 2026-11-24 although the Packets constructor sets "yyyy/mm/dd".
        // MySQL's zero date has no TDateTime (BDE gave NULL).
        const int y = leadingInt(raw.substr(0, 4));
        const int m = leadingInt(raw.substr(5, 2));
        const int d = leadingInt(raw.substr(8, 2));
        if (y == 0 || m == 0 || d == 0) {
            return "";
        }
        return AnsiString(raw.substr(0, 10).c_str());
    }
    case fkString:
        break;
    }
    // TStringField.GetValue copies a C string: the text ends at the first NUL.
    return AnsiString(raw.c_str());
}

int TField::GetAsInteger() const
{
    switch (kind_) {
    case fkInteger:
        return IsNull() ? 0 : leadingInt(rawValue(query_, index_));
    case fkFloat: {
        if (IsNull()) {
            return 0;
        }
        const double v = std::strtod(rawValue(query_, index_).c_str(), nullptr);
        // Round: half away from zero is Delphi's Round on .5 (banker's in later versions; Delphi 5 used x87 FISTP
        // with round-to-nearest-even). Integers from the database have no fraction.
        return static_cast<int>(v < 0 ? v - 0.5 : v + 0.5);
    }
    case fkDate:
    case fkString:
        break;
    }
    return StrToInt(GetAsString()); // TStringField.GetAsInteger: EConvertError on text that is not a number
}

// ---- TFields

TField* TFields::FieldByName(const AnsiString& name) const
{
    for (const auto& f : fields_) {
        if (AnsiCompareText(f->FieldName, name) == 0) {
            return f.get();
        }
    }
    throw EDatabaseError(AnsiString("Field '") + name + "' not found");
}

TField* TFields::Get(int index) const
{
    if (index < 0 || index >= static_cast<int>(fields_.size())) {
        throw EListError("List index out of bounds (" + IntToStr(index) + ")");
    }
    return fields_[static_cast<std::size_t>(index)].get();
}

int TFields::GetCount() const
{
    return static_cast<int>(fields_.size());
}

void TFields::reset(const verity::db::ResultSet* result)
{
    fields_.clear();
    if (result == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < result->names.size(); ++i) {
        fields_.push_back(std::make_unique<TField>(query_, static_cast<int>(i), AnsiString(result->names[i].c_str()),
                                                   fieldKind(result->kinds[i])));
    }
}

// ---- TDatabase

TDatabase::TDatabase(TComponent* owner)
    : TComponent(owner), Connected(this), Params(nullptr), params_(std::make_unique<TStringList>())
{
    Params = params_.get();
    const std::lock_guard<std::mutex> lock(registryMutex());
    databases().push_back(this);
}

TDatabase::~TDatabase()
{
    const std::lock_guard<std::mutex> lock(registryMutex());
    auto& list = databases();
    list.erase(std::remove(list.begin(), list.end(), this), list.end());
}

bool TDatabase::GetConnected() const
{
    return connection_ != nullptr && connection_->isOpen();
}

// The BDE alias and the login Params are not used: the port connects with the settings of port.ini (A-DBLOGIN).
void TDatabase::SetConnected(bool value)
{
    if (value == GetConnected()) {
        return;
    }
    if (!value) {
        connection_.reset();
        return;
    }
    try {
        auto connection = verity::db::MakeConnection(verity::db::GetConfig());
        connection->open();
        connection_ = std::move(connection);
    } catch (const verity::db::Error& e) {
        throw EDBEngineError(AnsiString("Unable to connect to database: ") + e.what());
    }
}

TDatabase* TDatabase::FindByName(const AnsiString& databaseName)
{
    const std::lock_guard<std::mutex> lock(registryMutex());
    for (auto* db : databases()) {
        if (AnsiCompareText(db->DatabaseName, databaseName) == 0) {
            return db;
        }
    }
    return nullptr;
}

// ---- TQuery

TQuery::TQuery(TComponent* owner)
    : TComponent(owner), Active(this), SQL(nullptr), Fields(nullptr), sql_(std::make_unique<TStringList>()),
      fields_(std::make_unique<TFields>(this))
{
    SQL = sql_.get();
    Fields = fields_.get();
}

TQuery::~TQuery() = default;

verity::db::Connection& TQuery::database() const
{
    TDatabase* db = TDatabase::FindByName(DatabaseName);
    if (db == nullptr || db->connection() == nullptr) {
        throw EDatabaseError(AnsiString("Database '") + DatabaseName + "' is not connected");
    }
    return *db->connection();
}

// TStrings.Text of the SQL lines, joined as BDE received them.
std::string TQuery::sqlText() const
{
    std::string text;
    for (int i = 0; i < SQL->Count; ++i) {
        if (i > 0) {
            text += "\r\n";
        }
        text += SQL->Strings[i].str();
    }
    return text;
}

void TQuery::SetActive(bool value)
{
    if (value == active_) {
        return;
    }
    if (!value) {
        active_ = false;
        result_.reset();
        fields_->reset(nullptr);
        row_ = 0;
        updateCursor();
        return;
    }
    try {
#if defined(VERITY_TEST_HOOKS)
        if (std::getenv("VERITY_TEST_SQLLOG") != nullptr) {
            std::fprintf(stderr, "TEST HOOKS: SQL: %s\n", sqlText().c_str());
        }
#endif
        result_ = database().query(sqlText());
    } catch (const verity::db::Error& e) {
#if defined(VERITY_TEST_HOOKS)
        std::fprintf(stderr, "TEST HOOKS: SQL error: %s in: %s\n", e.what(), sqlText().c_str());
#endif
        throw EDBEngineError(AnsiString("General SQL error.\r\n") + e.what());
    }
    fields_->reset(result_.get());
    row_ = 0;
    active_ = true;
    updateCursor();
}

void TQuery::ExecSQL()
{
    if (active_) {
        SetActive(false);
    }
    try {
#if defined(VERITY_TEST_HOOKS)
        if (std::getenv("VERITY_TEST_SQLLOG") != nullptr) {
            std::fprintf(stderr, "TEST HOOKS: SQL: %s\n", sqlText().c_str());
        }
#endif
        database().exec(sqlText());
    } catch (const verity::db::Error& e) {
#if defined(VERITY_TEST_HOOKS)
        std::fprintf(stderr, "TEST HOOKS: SQL error: %s in: %s\n", e.what(), sqlText().c_str());
#endif
        throw EDBEngineError(AnsiString("General SQL error.\r\n") + e.what());
    }
}

void TQuery::First()
{
    row_ = 0;
    updateCursor();
}

// Next on the last record sets Eof and stays on that record (its fields still read), as a BDE cursor does.
void TQuery::Next()
{
    const int rows = result_ == nullptr ? 0 : static_cast<int>(result_->rows.size());
    if (row_ + 1 < rows) {
        ++row_;
        Eof = false;
    } else {
        Eof = true;
    }
    RecordCount = rows;
}

void TQuery::updateCursor()
{
    const int rows = result_ == nullptr ? 0 : static_cast<int>(result_->rows.size());
    RecordCount = rows;
    Eof = !active_ || row_ >= rows;
}

} // namespace Dbtables
