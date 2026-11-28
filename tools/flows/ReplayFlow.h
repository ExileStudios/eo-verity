// verity-flow replay: the lockstep replay of a whole oracle run, the original 0.0.28 server's trace played against a
// hooks build of ours, compared byte for byte on the wire.
//
//   verity-flow replay --exe <hooks verity-server> --dbtool <verity-dbtool> --root <server folder> --trace <run.jsonl>
//       [--cache DIR] [--status-tsv FILE] [--boot-ms MS] [--stamp-at begin|next]
//       [--keep-going] [--until-tick N] [--sql-log]
//
// The server must be a -DVERITY_TEST_HOOKS=ON build (the *-hooks presets); it runs with VERITY_TEST_LOCKSTEP=1, so its
// game timer, clock seeds, socket handles and database results are the replay's to give (server/src/app/TestHooks.h).
// The trace is the oracle capture's full-run JSONL from the original's start (tick 0): optional header lines without
// "ev", then records in true order:
//
//   {"ev": "start", "tick": 0, "rng_boot"}     the process started (srand(1) of the RTL's startup)
//   {"ev": "seed", "tick", "srand"}            randomize() took this clock value (the form's constructor, then pings)
//   {"ev": "connect", "sock", "tick"}          a client connected; its socket handle
//   {"ev": "in", "sock", "tick", "hex"}        bytes the client sent, as on the wire
//   {"ev": "out", "sock", "tick", "hex"}       bytes the server sent, as on the wire
//   {"ev": "dbresult", "tick"}                 a database result ran (OnResult on the main thread)
//   {"ev": "disconnect", "sock", "tick"}       the connection ended
//   {"ev": "tick", "tick", "ms"}               a timer firing starts (its time: Now() reads it, VERITY_TEST_CLOCK)
//   {"ev": "timer", "tick"}                    timer statistics (ignored)
//
// A record at tick T happened after firing T and before firing T + 1, so before it the replay fires the game timer
// until the counter reads T. Every seed is queued before the server starts (VERITY_TEST_SEEDS: the first randomize()
// is in the form's constructor): randomize() takes them in order, and each seed record checks that exactly that many
// have been taken by its tick, so a different number of randomize() calls shows as a mismatch. Each connection gets
// the original's socket handle and sends the captured bytes; with the same seeds and the same number of random()
// calls our multiples, sequence starts and session ids are the original's, so those bytes stay valid. Every byte the
// server sends must equal the trace, in order, per socket. Without dbresult records a held result is released when an
// expected packet does not come.
//
// The first mismatch stops the run: "MISMATCH at trace line N (...)" with the expected and received bytes, the
// server's state and its last log lines; a whole match ends with a "MATCH: ..." line. Exit 0 on a match, 1 otherwise.
// Listeners on 127.0.0.1 only, on proved-free high ports (never 8078), the server at below-normal priority
// (Server.h); a new SQLite database in <root>/data.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::replay {

int ReplayFlow(const std::vector<std::string>& args);

} // namespace verity::flows::replay
