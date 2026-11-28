// verity-flow fuzz: the packet fuzzer for SEMANTICS.md S-AV (b): finds the places where a packet makes the server
// fault.
//
//   verity-flow fuzz --exe <verity-server> --dbtool <verity-dbtool> --root <server folder> --out <dir>
//       [--seed N] [--rounds N] [--admin] [--families LIST] [--minutes M]
//
// Meant for a sanitizer build (linux-clang-asan, server/docker/fuzz.sh): a fault aborts the server with a report in
// <out>/asan.*; the fuzzer records the packets that led to it in <out>/crashes.jsonl, restarts the server and goes on
// with the next family/action.
//
// Every connection reaches its state the way a client does: init, accounts made through the protocol, a character
// made and entered (OP_PLAY), so only states the original could reach are fuzzed. Each connection is a WebSocket from
// a fresh forwarded address and hardware id ([network] trusted_proxies = 127.0.0.1), so the original's bans and
// address guards, which the fuzzing trips on purpose, do not stop the run. --admin raises the characters' privilege
// first, to reach the admin commands. Listeners on 127.0.0.1 only, proved-free high ports (Net.h FreePort).
//
// --rounds passes over every family and action (1 by default); --families LIST fuzzes only those (a comma list); no
// family starts after --minutes (25 by default), and a run that reaches it exits 1. The payloads are drawn from
// SeededRandom with --seed (1 by default), so a seed gives the same packets on every platform. Exit code 0 otherwise.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::fuzz {

int FuzzFlow(const std::vector<std::string>& args);

} // namespace verity::flows::fuzz
