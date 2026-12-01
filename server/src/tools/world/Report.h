// verity-worldtool's report (docs/server/EOSERV_IMPORT.md 8.5) and exit codes (8.6). The envelope is the database
// import's (docs/server/import-report.schema.json), with `counts` per file kind and `quests` per class. Every issue
// code is one of the design's (verity_toollib's SeverityOf refuses any other). The report never holds a password, a
// hash, a salt or an e-mail address. It is written with an indent of 2 and UTF-8 as it is
// (verity_toollib's WriteJson).
#pragma once

#include "verity/tools/Issues.h"
#include "verity/tools/Json.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools::world {

inline constexpr int kExitOk = 0;
inline constexpr int kExitRuntime = 1;
inline constexpr int kExitArguments = 2;
inline constexpr int kExitLoss = 3;
inline constexpr int kExitTarget = 4;
inline constexpr int kExitSource = 5;

// The value of one field of an issue: text (UTF-8), a whole number, any JSON value, or none (the field is left out).
class IssueValue {
public:
    IssueValue() = default;
    IssueValue(const char* text) : value_(JsonValue::String(text)) {}
    IssueValue(std::string text) : value_(JsonValue::String(std::move(text))) {}
    IssueValue(int number) : value_(JsonValue::Integer(number)) {}
    IssueValue(std::int64_t number) : value_(JsonValue::Integer(number)) {}
    IssueValue(std::size_t number) : value_(JsonValue::Integer(static_cast<std::int64_t>(number))) {}
    IssueValue(JsonValue value) : value_(std::move(value)) {}

    bool IsNone() const { return value_.kind == JsonValue::Kind::Null; }
    const JsonValue& Value() const { return value_; }

private:
    JsonValue value_;
};

// One field of an issue, in the order the issue shows them.
using IssueField = std::pair<const char*, IssueValue>;

// A JSON array of UTF-8 texts.
JsonValue TextList(const std::vector<std::string>& items);

// The report's layout: two spaces a level, UTF-8 as it is (json.dumps(indent=2, ensure_ascii=False)).
JsonWriting ReportLayout();

// The losses a run goes ahead with (8.5, "Accepting losses"): every one (--accept-loss), none, or those the
// operator's --accept-loss-file lists (verity_toollib's ReadAcceptedLosses, the file verity-dbtool reads too).
struct Acceptance {
    bool all = false;
    std::optional<std::string> file;   // the --accept-loss-file as given (UTF-8), for accepted_by
    std::vector<AcceptedLoss> entries; // its entries, in order

    static Acceptance Every() { return Acceptance{true, std::nullopt, {}}; }
    static Acceptance Nothing() { return Acceptance{}; }
    static Acceptance Listed(std::string file, std::vector<AcceptedLoss> entries)
    {
        return Acceptance{false, std::move(file), std::move(entries)};
    }

    // The index of the first entry that covers the loss `issue` (a report issue), or nullopt. An issue's file,
    // table, key or field that it does not name is "" (AcceptedLoss::covers).
    std::optional<std::size_t> entryFor(const JsonValue& issue) const;
};

class Report {
public:
    Report(std::string tool, std::string version, std::string mode);

    // An issue: its code and severity, then `fields` in order (one of none left out), then `detail`. Text is UTF-8.
    void Add(const std::string& code, const std::string& detail, std::initializer_list<IssueField> fields = {});
    void Count(const std::string& kind, std::int64_t read = 0, std::int64_t written = 0, std::int64_t skipped = 0);
    void Quest(const std::string& cls, std::int64_t add = 1); // exact, approximate, untranslatable, skipped

    const std::vector<JsonValue>& Issues() const { return issues_; }
    std::int64_t Errors() const;
    // The losses `accept` leaves out.
    std::vector<const JsonValue*> Uncovered(const Acceptance& accept) const;
    // The exit code: 5 or 1 for an error, 3 for a loss `accept` leaves out, else 0.
    int ExitCode(const Acceptance& accept) const;
    // ok: no loss; accepted: losses, every one accepted; loss: a loss not accepted; error.
    std::string Result(const Acceptance& accept) const;

    // The report as JSON: each accepted loss marked "accepted" (and with a file "accepted_entry", its first covering
    // entry from 0); with a file, "accepted_by" and, when it leaves a loss out, "uncovered".
    JsonValue Envelope(const Acceptance& accept, int exitCode) const;
    // The summary for a person: the source and target, the counts, the issues by severity and code, the notes, what
    // is still to accept, and last "exit N". No line break at the end.
    std::string Human(const Acceptance& accept, int exitCode) const;

    const std::string& Tool() const { return tool_; }
    const std::string& Version() const { return version_; }
    const std::string& Mode() const { return mode_; }

    JsonValue source = JsonValue::Object(); // kind, schema, engine, path, fingerprint
    JsonValue target = JsonValue::Object(); // path
    std::vector<std::string> notes;         // extra lines for the human summary

private:
    struct Counted {
        std::string kind;
        std::int64_t read = 0;
        std::int64_t written = 0;
        std::int64_t skipped = 0;
    };

    std::string tool_;
    std::string version_;
    std::string mode_;
    std::vector<Counted> counts_; // in the order first counted
    std::vector<std::pair<std::string, std::int64_t>> quests_;
    std::vector<JsonValue> issues_;
};

} // namespace verity::tools::world
