// verity-replay-coverage: marks in docs/server/features_status.tsv the FEATURES.md rows that a matched lockstep replay
// drives.
//
// Name only runs that the oracle replay has just matched: every byte of the server's answers then equals the
// original's, so each packet handler a client packet of the run reached, and each `#`/`$` chat command it sent, is
// trace-confirmed. Database callback rows (D:) count when the run has a dbresult of that query type; L:Startup,
// L:Init and L:Disconnect when the run loads its maps, receives an init and closes a connection; T:Npc_Tick when the
// run's tick records carry the RNG state (every firing's draws, the NPC acts included, are then checked); T:Game_Tick
// when it has a seed record (srand runs only in Connection_Ping, which Game_Tick calls); T:Logins_Tick when a client
// connects from an address other than 127.0.0.1 (the address guard and its countdown); T:Players_Tick when a walk or
// attack comes within 300 ms of the socket's last one (it is queued, and Players::Tick runs it); L:Shutdown when the
// server sends Server_Shutdown's SYSTEM/CLOSE "r" (the replay then also checks the exit and the flushed cache). The
// session rows (SessionRows) count when the run's folder has that session's trace, L:ChatLog when it has the chat
// logs, and T:Status_Tick when it has the server.ini it ran with and the endl_server table at its end.
//
// The status written is `replay:<run>` (the first run named that reaches the row); rows already marked keep theirs.
// The report writes nothing: it prints, per run, the rows it reaches that no earlier run named reaches, then the rest.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace verity::coverage {

// An enum's names by value, from a header's `NAME = 123` lines whose names start with `prefix` (a value named twice
// keeps its last name).
using EnumNames = std::map<int, std::string>;
EnumNames ReadEnum(const std::string& header, const std::string& prefix);

// The keys of FEATURES.md's rows, in order: each line `| X:key |` whose X is H, C, D, T or L.
std::vector<std::string> FeatureRows(const std::string& features);

// features_status.tsv: key, a tab, its status; lines starting with '#' are comments. A line with no tab is an error.
using Statuses = std::map<std::string, std::string>;
Statuses ReadStatuses(const std::string& tsv);
std::string WriteStatuses(const Statuses& statuses);

// The names the trace's numbers are looked up by: the packet families (OP_, Playercommand.h), the actions (AC_,
// Packets.h) and the database query types (DbQueryType_, Mysqltask.h).
struct Names {
    EnumNames families;
    EnumNames actions;
    EnumNames queries;
};
Names ReadNames(const std::filesystem::path& repo);

// One client packet after the init: its family, its action, its data after the sequence byte, its socket, and the
// trace's time for it.
struct ClientPacket {
    int family = 0;
    int action = 0;
    std::string data;
    std::int64_t socket = 0;
    double ms = 0;
};
// The client packets of a full_trace.jsonl, per socket and in order, decoded with the multiple the init reply gave
// that connection (a connect starts a new one: sockets are reused).
std::vector<ClientPacket> ClientPackets(const std::string& trace);

// The rows among `rows` that the run whose full_trace.jsonl is `trace` reaches.
std::set<std::string> Reached(const std::filesystem::path& trace, const std::vector<std::string>& rows,
                              const Names& names);

// The timed systems whose packets only a session built for them shows (oracle-out README, "Coverage runs E, F, G"):
// a run's folder with an `s<digit>..._<session>.jsonl` reaches that session's rows.
const std::map<std::string, std::vector<std::string>>& SessionRows();

struct Options {
    std::filesystem::path oracle; // the oracle-out folder: its runs/<run>/full_trace.jsonl
    bool report = false;
    bool help = false;
    std::vector<std::string> runs;
};
// Throws std::invalid_argument for a command line it does not take (no run named among them).
Options ParseOptions(const std::vector<std::string>& args, const std::filesystem::path& repo);
std::string Usage();

// Marks (or, with report, reports) the runs' rows against the repository at `repo`; returns what it prints.
std::string Cover(const Options& options, const std::filesystem::path& repo);

} // namespace verity::coverage
