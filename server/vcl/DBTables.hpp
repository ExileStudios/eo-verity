// <DBTables.hpp>: TSession, TDatabase, TQuery and TField over the port's database layer (ADAPTATIONS.md A-BDE).
//
// The SQL text the original builds is passed through unchanged; verity::db runs it on SQLite (default) or
// MariaDB/MySQL. A TQuery holds the whole result of its last select, and the cursor moves over it as BDE's did.
// Field reads follow the BDE field classes: AsString of a NULL is "", AsInteger of an integer NULL is 0,
// AsInteger of a text field is StrToInt of its text (EConvertError for text that is not a number), a text value
// ends at its first NUL, and a DATE reads through ShortDateFormat.
#pragma once

#include <vcl.h>

#include <compat/Property.h>

#include <memory>
#include <string>
#include <vector>

namespace verity::db {
class Connection;
struct ResultSet;
} // namespace verity::db

namespace Dbtables {

class EDatabaseError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

class EDBEngineError : public EDatabaseError {
public:
    using EDatabaseError::EDatabaseError;
};

class TQuery;

enum TFieldKind { fkInteger, fkFloat, fkDate, fkString };

class TField : public TObject {
public:
    TField(TQuery* query, int index, AnsiString name, TFieldKind kind);

    AnsiString GetAsString() const;
    int GetAsInteger() const;
    void SetAsString(AnsiString) {}
    void SetAsInteger(int) {}
    bool IsNull() const;

    compat::Property<TField, AnsiString, &TField::GetAsString, &TField::SetAsString> AsString;
    compat::Property<TField, int, &TField::GetAsInteger, &TField::SetAsInteger> AsInteger;
    AnsiString FieldName; // NOLINT(misc-non-private-member-variables-in-classes)

private:
    TQuery* query_;
    int index_;
    TFieldKind kind_;
};

class TFields : public TObject {
public:
    explicit TFields(TQuery* query) : Fields(this), query_(query) {}
    TField* FieldByName(const AnsiString& name) const;
    TField* Get(int index) const;
    int GetCount() const;

    class FieldsProperty {
    public:
        explicit FieldsProperty(TFields* owner) : owner_(owner) {}
        TField* operator[](int index) const { return owner_->Get(index); }

    private:
        TFields* owner_;
    };
    FieldsProperty Fields; // NOLINT(misc-non-private-member-variables-in-classes)

    void reset(const verity::db::ResultSet* result);

private:
    TQuery* query_;
    std::vector<std::unique_ptr<TField>> fields_;
};

class TSession : public TComponent {
public:
    explicit TSession(TComponent* owner = nullptr) : TComponent(owner) {}
    AnsiString SessionName;    // NOLINT(misc-non-private-member-variables-in-classes)
    bool SQLHourGlass = false; // NOLINT(misc-non-private-member-variables-in-classes)
};

class TDatabase : public TComponent {
public:
    explicit TDatabase(TComponent* owner = nullptr);
    ~TDatabase() override;

    bool GetConnected() const;
    void SetConnected(bool value);
    compat::Property<TDatabase, bool, &TDatabase::GetConnected, &TDatabase::SetConnected> Connected;

    AnsiString AliasName;    // NOLINT(misc-non-private-member-variables-in-classes)
    AnsiString DatabaseName; // NOLINT(misc-non-private-member-variables-in-classes)
    AnsiString SessionName;  // NOLINT(misc-non-private-member-variables-in-classes)
    bool LoginPrompt = true; // NOLINT(misc-non-private-member-variables-in-classes)
    TStringList* Params;     // NOLINT(misc-non-private-member-variables-in-classes)

    verity::db::Connection* connection() const { return connection_.get(); }
    static TDatabase* FindByName(const AnsiString& databaseName);

private:
    std::unique_ptr<TStringList> params_;
    std::unique_ptr<verity::db::Connection> connection_;
};

class TQuery : public TComponent {
public:
    explicit TQuery(TComponent* owner = nullptr);
    ~TQuery() override;

    bool GetActive() const { return active_; }
    void SetActive(bool value);
    compat::Property<TQuery, bool, &TQuery::GetActive, &TQuery::SetActive> Active;

    void ExecSQL();
    void Open() { SetActive(true); }
    void Close() { SetActive(false); }
    void First();
    void Next();
    TField* FieldByName(const AnsiString& name) const { return Fields->FieldByName(name); }

    // Kept current by the cursor moves (plain fields, as reading them has no side effect).
    bool Eof = true;         // NOLINT(misc-non-private-member-variables-in-classes)
    int RecordCount = 0;     // NOLINT(misc-non-private-member-variables-in-classes)
    AnsiString DatabaseName; // NOLINT(misc-non-private-member-variables-in-classes)
    AnsiString SessionName;  // NOLINT(misc-non-private-member-variables-in-classes)
    TStringList* SQL;        // NOLINT(misc-non-private-member-variables-in-classes)
    TFields* Fields;         // NOLINT(misc-non-private-member-variables-in-classes)

    // For TField.
    const verity::db::ResultSet* result() const { return result_.get(); }
    int row() const { return row_; }

private:
    verity::db::Connection& database() const;
    std::string sqlText() const;
    void updateCursor();

    bool active_ = false;
    std::unique_ptr<TStringList> sql_;
    std::unique_ptr<TFields> fields_;
    std::unique_ptr<verity::db::ResultSet> result_;
    int row_ = 0;
};

} // namespace Dbtables

namespace Db {
using Dbtables::EDatabaseError;
using Dbtables::TField;
} // namespace Db

using namespace Dbtables; // NOLINT(google-global-names-in-headers): the VCL did the same
