// The import report (docs/server/EOSERV_IMPORT.md 8.5, docs/server/import-report.schema.json): what was read, what
// would be or was written, and every issue by its stable code. It never holds a password, a hash, a salt or an
// e-mail address.
#pragma once

#include "verity/tools/ReportEnvelope.h"

#include <cstddef>
#include <map>
#include <string>

namespace verity::import {

// The issues, the accepted losses, the exit codes and the envelope are the host tools' (tools/lib).
using tools::AcceptedLoss;
using tools::Count;
using tools::ExitCode;
using tools::Issue;
using tools::kExitDone;
using tools::kExitLoss;
using tools::kExitResume;
using tools::kExitRuntime;
using tools::kExitSourceUnknown;
using tools::kExitTargetNotReady;
using tools::kExitUsage;
using tools::ReadAcceptedLosses;
using tools::Severity;
using tools::SeverityName;
using tools::SeverityOf;

struct Report : tools::ReportEnvelope {
    Report() { tool = "verity-dbtool import-eoserv"; }

    std::string sourceKind;
    std::string sourceSchema;
    std::string sourceEngine; // "sqlite" or "dump"
    std::string fingerprint;  // "sha256:<hex>"
    std::string targetBackend = "sqlite";
    std::string targetPath;
    std::string targetBackup;
    std::string targetPasswordHash; // [security] password_hash: "argon2id", "legacy" or "unknown" (no --config)
    std::string targetPasswordColumn =
        "unknown"; // endl_accounts.password_hash: "yes", "missing" or "unknown" (not opened)
    std::map<std::string, Count> counts;
    std::map<std::string, std::size_t> passwords; // scheme -> accounts; "reset_required"

    // The whole report as one JSON object (8.5), with a newline.
    std::string json() const;
    // The few lines an operator reads (8.7).
    std::string summary() const;
};

} // namespace verity::import
