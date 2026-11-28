// verity-flow fuzz: the packet fuzzer for SEMANTICS.md S-AV (b): finds the places where a packet makes the server
// fault.
//
//   verity-flow fuzz --exe <verity-server> --dbtool <verity-dbtool> --root <server folder> --out <dir>
//       [--seed N] [--rounds N] [--admin] [--families LIST] [--minutes M] [--version 0.0.28|0.3.29|both]
//       [--per-action N] [--short]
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
// --version 0.3.29 or both runs a mixed server ([game] clients = 0.0.28, 0.3.29) on a copy of the server folder whose
// item file has the 0.3 item types (v03::RetypedRoot) and whose characters hold them; with both, the connections
// alternate between a 0.0.28 and a 0.3.29K init. It adds, per 0.3 connection:
//   - before the game, on a connection that has only had its init and on one that has logged in, every 0.3 pair that
//     comes before the game (EoClient.h kV03Requests: LOGIN GET, NEW, CONFIRM, UPDATE and ACCOUNT CONFIRM), with the
//     payloads below;
//   - in the game, the 0.3 parsers' own payloads: ITEM DO of each 0.3 item type held, ITEM PUBLIC with a held title
//     certificate and titles of every length and byte, ADMIN GET of each kind with ids at the edges, CAPTCHA RESULT
//     and REQUEST, each also with junk after its fields.
// Families 52 (BOSS) and 249 (CAPTCHA) are fuzzed with the others. After each family the server must still answer a
// new connection's init within 10 s, else the run records a hang.
//
// After every packet the server did not drop the connection for, the connection must still answer: a refresh in the
// game, the recover button before it. One that stays open but no longer answers would take the packets after it
// nowhere, so it is closed and the next packet goes on a new one; the packets that silenced a connection are counted
// at the end ("silenced after"). --short is the gate's run (verity-check, "fuzz"): the families the 0.3 work touches,
// both versions, one pass, every 0.3 payload and 2 of the random ones per family and action; without it (the longer
// run) every family and every payload, with --rounds and --seed for more. --minutes bounds a run (25 by default, 20
// with --short): a run that reaches it fails, so its families are not called fuzzed.
//
// The payloads are drawn from SeededRandom with --seed (1 by default), so a seed gives the same packets on every
// platform. Exit code 0 when no crash, hang or sanitizer report (an asan.* file in --out) was found.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::fuzz {

int FuzzFlow(const std::vector<std::string>& args);

} // namespace verity::flows::fuzz
