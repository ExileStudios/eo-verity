// Lockstep replay hooks (compat/TestHooks.h; verity-flow replay). Built only with -DVERITY_TEST_HOOKS=ON.
//
// With VERITY_TEST_LOCKSTEP=1 in the environment, the server runs as the replay drives it:
// - the game timer fires only on `test.tick N`, and `test.set_tick N` sets the original's tick counter;
// - randomize() takes the seeds of VERITY_TEST_SEEDS (a comma list, queued before the form's constructor seeds),
//   then those of `test.seed S`, in order (the clock's seeds the trace recorded);
// - with VERITY_TEST_CLOCK (the trace's local start, "YYYY-MM-DD HH:MM:SS.mmm"), Now() reads that time plus the ms
//   of `test.clock MS` (VERITY_TEST_CLOCK_MS while the form loads), so what the game derives from the clock happens
//   at the trace's ticks;
// - the next connections get the socket handles given by `test.id N`;
// - each database result (the worker's Synchronize'd OnResult) waits until `test.db_release`;
// - `test.state` reports the tick, connections accepted, bytes the game has handled, clients, held results and
//   unused seeds, so the replay knows when the server has caught up, and the random() draws since the last seed.
// Every reply is one line on stdout starting "ok" or "error".
#pragma once

#if defined(VERITY_TEST_HOOKS)

#include <compat/Thread.h>

#include <boost/asio/io_context.hpp>

#include <atomic>
#include <optional>
#include <string>

namespace Scktcomp {
class TServerSocket;
}

namespace verity::app {

class TimerService;

namespace test {

// VERITY_TEST_LOCKSTEP=1.
bool LockstepRequested();

// Before the form is created: the manual game timer and the seed queue.
void Install(TimerService& timers, boost::asio::io_context& io);

// The Synchronize handler of a lockstep run: the call waits for test.db_release.
Classes::TThread::SyncHandler HoldingSynchronize(const std::atomic<bool>& stopping);

// After the form is created.
void AttachServer(Scktcomp::TServerSocket* server);

// A test.* command (on the loop thread); nullopt for any other line.
std::optional<std::string> Run(const std::string& command);

} // namespace test
} // namespace verity::app

#endif
