#include <compat/Thread.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

namespace {

// Counts wake-ups: suspends itself until resumed, like MySQLthread::Execute.
class Sleeper : public Classes::TThread {
public:
    explicit Sleeper(bool suspended) : TThread(suspended) {}
    std::atomic<int> rounds{0};

protected:
    void Execute() override
    {
        while (!Terminated) {
            ++rounds;
            Suspend();
        }
    }
};

bool waitFor(const std::function<bool()>& done)
{
    constexpr auto kLimit = std::chrono::seconds(5);
    const auto start = std::chrono::steady_clock::now();
    while (!done()) {
        if (std::chrono::steady_clock::now() - start > kLimit) {
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}

} // namespace

TEST(TThread, CreatedSuspendedRunsOnResume)
{
    Sleeper t(true);
    EXPECT_TRUE(t.Suspended);
    EXPECT_EQ(t.rounds.load(), 0);
    t.Resume();
    ASSERT_TRUE(waitFor([&] { return t.rounds.load() == 1 && t.Suspended; }));
    t.Resume();
    ASSERT_TRUE(waitFor([&] { return t.rounds.load() == 2 && t.Suspended; }));
    t.Terminate();
    t.Resume();
    t.WaitFor();
}

TEST(TThread, ResumeWakesASuspendedThreadOnce)
{
    Sleeper t(true);
    t.Resume();
    ASSERT_TRUE(waitFor([&] { return t.Suspended.load(); }));
    t.Resume();
    ASSERT_TRUE(waitFor([&] { return t.rounds.load() == 2 && t.Suspended; }));
    t.Terminate();
    t.Resume();
    t.WaitFor();
    EXPECT_EQ(t.rounds.load(), 2);
}

// S-THREAD: the database thread checks its queue, then suspends; a Resume() in between (a query queued then) must
// not be lost. ResumeThread forgot it in the original, which left queries unanswered (oracle runD); here the next
// Suspend() returns at once.
TEST(TThread, AResumeBeforeTheSuspendIsNotLost)
{
    class Gate : public Classes::TThread {
    public:
        Gate() : TThread(true) {}
        std::atomic<int> rounds{0};
        std::atomic<bool> checked{false};
        std::atomic<bool> resumed{false};

    protected:
        void Execute() override
        {
            while (!Terminated) {
                ++rounds;
                checked = true; // the queue was empty
                while (!resumed) {
                    std::this_thread::yield(); // the other thread queues a job and resumes us now
                }
                resumed = false;
                Suspend();
            }
        }
    };
    Gate t;
    t.Resume();
    ASSERT_TRUE(waitFor([&] { return t.checked.load(); }));
    t.Resume(); // the thread is running: between its check and its Suspend()
    t.resumed = true;
    ASSERT_TRUE(waitFor([&] { return t.rounds.load() == 2; })); // it looked again without another Resume()
    t.Terminate();
    t.resumed = true;
    t.Resume();
    t.WaitFor();
}

TEST(TThread, StartSchedulerRunsANonSuspendedThread)
{
    Classes::TThread::Call pending;
    Classes::TThread::SetStartScheduler([&](Classes::TThread::Call start) { pending = std::move(start); });
    Sleeper t(false);
    EXPECT_EQ(t.rounds.load(), 0);
    ASSERT_TRUE(pending);
    pending();
    ASSERT_TRUE(waitFor([&] { return t.rounds.load() == 1; }));
    Classes::TThread::SetStartScheduler(nullptr);
    t.Terminate();
    t.Resume();
    t.WaitFor();
}

TEST(TCriticalSection, IsReentrant)
{
    Classes::TCriticalSection cs;
    cs.Acquire();
    cs.Acquire();
    cs.Release();
    cs.Release();
    SUCCEED();
}
