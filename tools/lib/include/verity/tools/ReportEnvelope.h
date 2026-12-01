// What every import report has (docs/server/EOSERV_IMPORT.md 8.5 and 8.6, docs/server/import-report.schema.json):
// the tool, its version and mode, the issues, what accepted the losses, a note, the result and the exit code. A tool's
// report adds its own members (the source, the target, the counts ...) between the mode and the issues.
#pragma once

#include "verity/tools/Issues.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools {

// The exit codes of 8.6.
enum ExitCode : int {
    kExitDone = 0,
    kExitRuntime = 1,
    kExitUsage = 2,
    kExitLoss = 3,
    kExitTargetNotReady = 4,
    kExitSourceUnknown = 5,
    kExitResume = 6,
};

// One table's or file kind's rows: read from the source, written to the target, skipped.
struct Count {
    std::size_t read = 0;
    std::size_t written = 0;
    std::size_t skipped = 0;
};

struct ReportEnvelope {
    std::string tool;
    std::string version;
    std::string mode; // "check", "dry-run", "import" or "verify"
    std::vector<Issue> issues;
    std::string acceptedBy;       // --accept-loss-file: the file whose list covered every loss
    std::vector<Issue> uncovered; // --accept-loss-file: the losses its list did not cover
    std::string note;             // one line for the operator: why the run stopped, or what it did
    int exitCode = kExitDone;

    void add(Issue issue) { issues.push_back(std::move(issue)); }
    std::size_t countOf(Severity severity) const { return CountOf(issues, severity); }
    // "ok", "accepted" (exit 0 with losses, every one accepted), "loss", "error", "not-ready", "unknown-source",
    // "usage", "resume" or "failed", from exitCode.
    std::string result() const;
    // The report as one JSON object with a newline: tool, version, mode, then `members` (the tool's own, each a line
    // `  "name": value,` with its newline), then issues, summary, accepted_by and uncovered when there are any, note,
    // result and exit_code. An issue's or uncovered entry's file is written only when it has one.
    std::string json(const std::string& members) const;
};

// `  "counts": {...},` with its newline: one line per table, in key order; `{}` with none.
std::string CountsJson(const std::map<std::string, Count>& counts);

} // namespace verity::tools
