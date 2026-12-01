#include "verity/tools/ReportEnvelope.h"

#include "verity/tools/Json.h"

#include <sstream>

namespace verity::tools {

std::string ReportEnvelope::result() const
{
    switch (exitCode) {
    case kExitDone:
        return countOf(Severity::Loss) > 0 ? "accepted" : "ok";
    case kExitLoss:
        return "loss";
    case kExitTargetNotReady:
        return "not-ready";
    case kExitSourceUnknown:
        return countOf(Severity::Error) > 0 ? "error" : "unknown-source";
    case kExitUsage:
        return "usage";
    case kExitResume:
        return "resume";
    default:
        return countOf(Severity::Error) > 0 ? "error" : "failed";
    }
}

std::string ReportEnvelope::json(const std::string& members) const
{
    std::ostringstream o;
    o << "{\n";
    o << "  \"tool\": " << JsonString(tool) << ",\n";
    o << "  \"version\": " << JsonString(version) << ",\n";
    o << "  \"mode\": " << JsonString(mode) << ",\n";
    o << members;
    o << "  \"issues\": [";
    bool first = true;
    for (const auto& issue : issues) {
        o << (first ? "\n" : ",\n") << "    { \"code\": " << JsonString(issue.code)
          << ", \"severity\": " << JsonString(SeverityName(SeverityOf(issue.code)));
        if (!issue.file.empty()) {
            o << ", \"file\": " << JsonString(issue.file);
        }
        o << ", \"table\": " << JsonString(issue.table) << ", \"key\": " << JsonString(issue.key)
          << ", \"field\": " << JsonString(issue.field) << ", \"detail\": " << JsonString(issue.detail)
          << ", \"lost\": [";
        for (std::size_t i = 0; i < issue.lost.size(); ++i) {
            o << (i > 0 ? ", " : "") << "[" << issue.lost[i].first << ", " << issue.lost[i].second << "]";
        }
        o << "]";
        if (issue.accepted) {
            o << ", \"accepted\": true";
        }
        if (issue.acceptedEntry.has_value()) {
            o << ", \"accepted_entry\": " << issue.acceptedEntry.value_or(0);
        }
        o << " }";
        first = false;
    }
    o << (first ? "],\n" : "\n  ],\n");
    o << "  \"summary\": { \"error\": " << countOf(Severity::Error) << ", \"loss\": " << countOf(Severity::Loss)
      << ", \"warning\": " << countOf(Severity::Warning) << ", \"info\": " << countOf(Severity::Info) << " },\n";
    if (!acceptedBy.empty()) {
        o << "  \"accepted_by\": " << JsonString(acceptedBy) << ",\n";
    }
    if (!uncovered.empty()) {
        o << "  \"uncovered\": [";
        for (std::size_t i = 0; i < uncovered.size(); ++i) {
            const Issue& u = uncovered[i];
            o << (i > 0 ? ",\n" : "\n") << "    { \"code\": " << JsonString(u.code);
            if (!u.file.empty()) {
                o << ", \"file\": " << JsonString(u.file);
            }
            o << ", \"table\": " << JsonString(u.table) << ", \"key\": " << JsonString(u.key)
              << ", \"field\": " << JsonString(u.field) << " }";
        }
        o << "\n  ],\n";
    }
    o << "  \"note\": " << JsonString(note) << ",\n";
    o << "  \"result\": " << JsonString(result()) << ",\n";
    o << "  \"exit_code\": " << exitCode << "\n";
    o << "}\n";
    return o.str();
}

std::string CountsJson(const std::map<std::string, Count>& counts)
{
    std::ostringstream o;
    o << "  \"counts\": {";
    bool first = true;
    for (const auto& [table, c] : counts) {
        o << (first ? "\n" : ",\n") << "    " << JsonString(table) << ": { \"read\": " << c.read
          << ", \"written\": " << c.written << ", \"skipped\": " << c.skipped << " }";
        first = false;
    }
    o << (first ? "},\n" : "\n  },\n");
    return o.str();
}

} // namespace verity::tools
