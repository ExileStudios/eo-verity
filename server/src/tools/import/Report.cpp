#include "tools/import/Report.h"

#include "verity/tools/Json.h"

#include <algorithm>
#include <sstream>

namespace verity::import {

using tools::JsonString;

std::string Report::json() const
{
    std::ostringstream o;
    o << "  \"source\": { \"kind\": " << JsonString(sourceKind) << ", \"schema\": " << JsonString(sourceSchema)
      << ", \"engine\": " << JsonString(sourceEngine) << ", \"fingerprint\": " << JsonString(fingerprint) << " },\n";
    o << "  \"target\": { \"backend\": " << JsonString(targetBackend) << ", \"path\": " << JsonString(targetPath)
      << ", \"backup\": " << JsonString(targetBackup) << ", \"password_hash\": " << JsonString(targetPasswordHash)
      << ", \"password_hash_column\": " << JsonString(targetPasswordColumn) << " },\n";
    o << tools::CountsJson(counts);
    o << "  \"passwords\": {";
    bool first = true;
    for (const auto& [scheme, n] : passwords) {
        o << (first ? " " : ", ") << JsonString(scheme) << ": " << n;
        first = false;
    }
    o << (first ? "},\n" : " },\n");
    return ReportEnvelope::json(o.str());
}

std::string Report::summary() const
{
    std::ostringstream o;
    o << "source   " << sourceKind << (sourceSchema.empty() ? "" : " " + sourceSchema) << " (" << sourceEngine << ")";
    for (const char* table : {"accounts", "characters", "guilds", "bans"}) {
        const auto it = counts.find(table);
        if (it != counts.end()) {
            o << ", " << it->second.read << " " << table;
        }
    }
    o << "\n";
    if (!targetPath.empty()) {
        // the column, as verity-dbtool setup names it; then the server's setting, which only --config shows
        o << "target   " << targetPath << " (password_hash column " << targetPasswordColumn << ", [security] "
          << "password_hash " << targetPasswordHash << (targetPasswordHash == "unknown" ? " without --config" : "")
          << ")\n";
    }
    // what was (or would be) written, once the conversion has counted it: a refusal before it has nothing to say
    const bool counted = std::any_of(counts.begin(), counts.end(), [](const auto& c) {
        return c.first == "accounts" || c.first == "characters" || c.first == "guilds" || c.first == "bans";
    });
    if (mode != "check" && counted) {
        o << (mode == "import" ? "wrote   " : mode == "verify" ? "the import wrote" : "would write");
        for (const char* table : {"accounts", "characters", "guilds", "bans"}) {
            const auto it = counts.find(table);
            if (it != counts.end()) {
                o << " " << table << " " << it->second.written;
            }
        }
        o << "\n";
    }
    if (!passwords.empty()) {
        o << "passwords";
        for (const auto& [scheme, n] : passwords) {
            o << " " << scheme << " " << n;
        }
        o << "\n";
    }
    for (const Severity s : {Severity::Error, Severity::Loss, Severity::Warning, Severity::Info}) {
        std::map<std::string, std::size_t> byCode;
        for (const auto& issue : issues) {
            if (SeverityOf(issue.code) == s) {
                ++byCode[issue.code];
            }
        }
        if (byCode.empty()) {
            continue;
        }
        o << SeverityName(s);
        for (const auto& [code, n] : byCode) {
            o << " " << code << " " << n;
        }
        o << "\n";
    }
    for (const Issue& u : uncovered) {
        o << "not accepted " << u.code << " " << u.table << " " << u.key << (u.field.empty() ? "" : " " + u.field)
          << "\n";
    }
    if (!acceptedBy.empty()) {
        o << "accepted by " << acceptedBy << "\n";
    }
    if (!targetBackup.empty()) {
        o << "backup   " << targetBackup << "\n";
    }
    if (!note.empty()) {
        o << note << "\n";
    }
    // verity-dbtool's main ends the output with "exit N", as it does for every command
    return o.str();
}

} // namespace verity::import
