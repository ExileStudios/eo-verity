// verity-worldtool import's run (docs/server/EOSERV_IMPORT.md 8.3 to 8.6): the arguments checked, the source
// converted, and, when nothing stops it, the new folder written and checked (verify), or rolled back. A dry run writes
// and checks a scratch copy beside --to, whatever its losses, and removes it. And verify's checks of a server folder.
#pragma once

#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace verity::tools::world {

struct ImportArgs {
    std::string source;               // eoserv, etheos or reoserv
    std::filesystem::path from;       // --from
    std::filesystem::path base;       // --base
    std::filesystem::path to;         // --to, as given
    std::string quests = "translate"; // --quests
    bool writeConfig = false;
    bool writePort = false;
    bool check = false;
    bool dryRun = false;
    bool reportJson = false; // --report json
    std::optional<std::filesystem::path> reportFile;
    std::optional<std::filesystem::path> workDir;
    bool acceptLoss = false;
    std::optional<std::filesystem::path> acceptLossFile; // the operator's list of the losses to go ahead with
    std::string version;                                 // the tool's version, for the report and the fingerprint
};

// Runs the import; the report (JSON) and the summary go to `out` or `err` as the run asks, messages to `err`.
// Returns the exit code. A run that stops before its report ends `err` with "exit N" itself.
int RunImport(const ImportArgs& args, std::ostream& out, std::ostream& err);

struct VerifyArgs {
    std::filesystem::path server;              // --server
    std::optional<std::filesystem::path> site; // --site
};

// verity-worldtool verify: each problem of the server folder (VerifyFolder) and, with --site, of the site's assets
// against it ("site: ..."), one a line on `out`, then "verify: N problem(s) in SERVER". Exit 0 for none, 1 for any
// (or a file it cannot read), 2 for a folder that is not one (its message on `err`). "exit N" ends `out` in every case.
int RunVerify(const VerifyArgs& args, std::ostream& out, std::ostream& err);

// The problems the original would have with a server folder: the client pubs' parts (a mixed server's start-up
// check), each server pub read as its loader reads it (which must give back the file's own bytes), each map's magic,
// and the site overlay in it. Throws FileError for a file it cannot read.
std::vector<std::string> VerifyFolder(const std::filesystem::path& folder);

// Where the site's pub/ and maps/ differ from the server's client pubs and maps (EOSERV_IMPORT.md 4.3): every server
// file must be on the site with the same bytes, and the site must have no part or map the server lacks.
std::vector<std::string> CompareSite(const std::filesystem::path& server, const std::filesystem::path& site);

} // namespace verity::tools::world
