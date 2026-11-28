// verity-flow packets: the packet tests, scripted client packets against a live server, checked against the expected
// server packets.
//
//   verity-flow packets --exe <verity-server> --dbtool <verity-dbtool> --root <server folder> [--oracle DIR]
//       [TEST.json ...]
//
// Each test is a data file in tests/server/packets/ (all of them when none is named; the folder is read from the
// current directory, the repository's root):
//
//     {
//       "name": "...", "what": "...",
//       "provenance": "derived",                       # or {"trace": "<file>.jsonl", "session": "<name or number>"}
//       "steps": [
//         {"connect": "a"},                            # a WebSocket from a fresh forwarded address and hardware id;
//                                                      # "version": [0, 0, 27], "init_reply": template (default
//                                                      # ff ff 02 ..), "address": a forwarded address of its own
//         {"account": ["fuzzaa", "secret1"], "on": "a"},  # made through the protocol (account::Create's steps)
//         {"send": "a", "packet": [2, 1, "'name'"]},   # family, action, data template
//         {"expect": "a", "packet": [2, 3, "<id:2> 'OK'"]},
//         {"expect": "a", "packet": [2, 3, "04 fe 'GO'"], "again": true},  # the send before it is a request: sent
//                                                      # again until it is answered (Session::Request); "again":
//                                                      # ["05 fe"] also asks again on a reply that starts so
//         {"silence": "a", "seconds": 1},              # nothing arrives
//         {"closed": "a"},                             # the server closes the connection
//         {"sleep": 0.3}                               # a fixed wait: for what no reply shows (none of the tests)
//       ]
//     }
//
// A request the original answers only when it is ready (a create inside its cooldown, a query the database queue
// drops) gets no reply at all, so a fixed wait before it would hold on an idle server and fail on a starved one. Its
// expect carries "again" instead: the request is sent, and sent again while it gets no reply, as a player presses the
// button again, for at most "timeout" seconds (default 60).
//
// Data templates are space-separated tokens: hex bytes (`01 ff`), `'text'`, `${var:N}` (a captured value as an N-byte
// EO number), `..` (in an expectation: any remaining bytes), `??` (any one byte) and `<var:N>` (in an expectation: N
// bytes captured as an EO number, for later sends). `**` is `..` for a derived test; with a trace it means "the rest
// exactly as traced". An expectation's "mask": [[offset, length], ...] (a negative offset counts from the end) blanks
// bytes that differ by design in both the packet and the trace: a socket's player id, an NPC's random position.
//
// provenance "derived": the expectations were read from the original code, not yet trace-confirmed. A trace
// provenance names a capture of the original 0.0.28 server (the oracle captures' oracle-out/ JSONL, one session per
// file: --oracle, by default oracle-out beside the repository). The runner then takes each expectation's bytes from
// that trace instead: the k-th expected packet of a family/action on a connection is checked against the k-th server
// packet of that family/action in the session, through the same `??`, `..` and `<var>` masks. Switching a test to
// trace-confirmed is an edit of its provenance field only.
//
// Listeners on 127.0.0.1 only, on proved-free high ports, the server at below-normal priority (Server.h); a new
// SQLite database per test. One line per test (PASS, FAIL or SKIP); exit 0 when none failed.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::packets {

int PacketTests(const std::vector<std::string>& args);

} // namespace verity::flows::packets
