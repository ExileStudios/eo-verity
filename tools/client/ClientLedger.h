// verity-clientdev ledger: the client's game trees may differ from the archived clients only in recorded hunks.
//
// Every file of a game tree (client/game for 0.0.28, client/game-0.3.29k for 0.3.29K; --tree picks one) is a copy of
// that client's archived GameClient/src file of the same name. Each copy is compared with its original line by line
// (zero lines of context, so every changed run of lines is its own hunk: verity/tools/Diff.h), and each hunk must be
// recorded in the tree's adaptations.json:
//
//     {"hunks": [{"id": "A001", "file": "Endless.cpp", "removed_sha256": "...", "added_sha256": "...", "count": 1}]}
//
// where the digests are over the hunk's removed and added lines joined with "\n", and count is how many times that
// exact hunk occurs in the file (1 when absent). Each id must also be a row of docs/client/ADAPTATIONS.md
// ("| A001 | ..."). The check fails on an unrecorded hunk, a recorded hunk that no longer exists (stale), an id with no
// ADAPTATIONS.md row, and a game file with no archive original.
//
// File names are git's (`git ls-files client/<tree>`), compared case-sensitively, so a ledger entry spelled
// differently from the committed file fails here as it does on a case-sensitive file system, even on Windows, where the
// checkout's own spelling on disk may differ from git's. The archive original is found by name ignoring case (it comes
// from Windows, where case never mattered). The units are Latin-1, read as bytes, CRLF as LF.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::clientdev::ledger {

struct Hunk {
    std::string file;
    std::size_t oldStart; // 1-based, in the original
    std::vector<std::string> removed;
    std::vector<std::string> added;

    std::string removedSha256() const;
    std::string addedSha256() const;
};

// SHA-256 of the lines joined with "\n", in hex.
std::string Digest(const std::vector<std::string>& lines);

// The game units' names as git has them (exact case), with the units on disk that git does not have yet; the folder's
// own listing outside a git checkout. Only .cpp, .h and .dfm, sorted.
std::vector<std::string> GameFiles(const std::filesystem::path& repo, const std::string& tree);

// Every hunk of the tree against the archive, and the units with no archive original.
std::pair<std::vector<Hunk>, std::vector<std::string>> CollectHunks(const std::filesystem::path& archive,
                                                                    const std::filesystem::path& repo,
                                                                    const std::string& tree = "client/game");

// Each problem as its report text; none when the tree is as its ledger says.
std::vector<std::string> Check(const std::filesystem::path& archive, const std::filesystem::path& repo,
                               const std::string& tree = "client/game");

// Records the unrecorded hunks of the files `spec` names (A###=File.cpp[,File.cpp...]) under its id, recounts that
// id's entries and writes the ledger sorted. 0, or 2 for a spec it cannot read.
int Record(const std::filesystem::path& archive, const std::filesystem::path& repo, const std::string& spec,
           const std::string& tree, const std::function<void(std::string_view)>& print);

// The command: ledger --archive <GameClient/src> [--repo .] [--tree game|game-0.3.29k] [--print-hunks]
// [--record A###=FILES]. 0 clean, 1 a problem, 2 a usage error.
int Command(const std::vector<std::string>& args);

} // namespace verity::clientdev::ledger
