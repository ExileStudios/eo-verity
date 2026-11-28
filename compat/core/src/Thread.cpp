#include <compat/Thread.h>

#include <utility>
#if defined(VERITY_TEST_HOOKS)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#endif

namespace Classes {

namespace {

#if defined(VERITY_TEST_HOOKS)
// VERITY_TEST_THREADLOG: a line on stderr at each suspend, resume and synchronize (diagnosing a replay)
void threadLog(const char* what, const void* thread, int count)
{
    static const bool on = std::getenv("VERITY_TEST_THREADLOG") != nullptr;
    if (!on) {
        return;
    }
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    std::fprintf(stderr, "TEST HOOKS: thread %p %s count %d at %lld (on %zu)\n", thread, what, count,
                 static_cast<long long>(ms), std::hash<std::thread::id>{}(std::this_thread::get_id()) % 100000);
}
#define VERITY_THREAD_LOG(what, count) threadLog(what, this, count)
#else
#define VERITY_THREAD_LOG(what, count)
#endif

struct Hooks {
    std::mutex mutex;
    TThread::StartScheduler scheduler;
    TThread::SyncHandler sync;
    TThread::Call threadStart;
    std::thread::id mainThread;
};

Hooks& hooks()
{
    static Hooks h;
    return h;
}

} // namespace

void TThread::SetStartScheduler(StartScheduler scheduler)
{
    auto& h = hooks();
    const std::lock_guard<std::mutex> lock(h.mutex);
    h.scheduler = std::move(scheduler);
}

void TThread::SetThreadStartHook(Call hook)
{
    auto& h = hooks();
    const std::lock_guard<std::mutex> lock(h.mutex);
    h.threadStart = std::move(hook);
}

void TThread::SetSynchronizeHandler(SyncHandler handler)
{
    auto& h = hooks();
    const std::lock_guard<std::mutex> lock(h.mutex);
    h.sync = std::move(handler);
    h.mainThread = std::this_thread::get_id();
}

TThread::TThread(bool createSuspended)
{
    if (createSuspended) {
        suspendCount_ = 1;
        Suspended = true;
        return;
    }
    StartScheduler scheduler;
    {
        auto& h = hooks();
        const std::lock_guard<std::mutex> lock(h.mutex);
        scheduler = h.scheduler;
    }
    if (scheduler) {
        scheduler([this] { Start(); });
    }
    // With no scheduler the thread starts on the first Resume() or WaitFor().
}

TThread::~TThread()
{
    if (thread_.joinable()) {
        if (thread_.get_id() == std::this_thread::get_id()) {
            thread_.detach();
        } else {
            Terminate();
            Resume();
            thread_.detach();
        }
    }
}

void TThread::Start()
{
    const std::lock_guard<std::mutex> lock(mutex_);
    if (started_) {
        return;
    }
    started_ = true;
    thread_ = std::thread([this] { Run(); });
}

void TThread::Run()
{
    Call startHook;
    {
        auto& h = hooks();
        const std::lock_guard<std::mutex> lock(h.mutex);
        startHook = h.threadStart;
    }
    if (startHook) {
        startHook();
    }
    {
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait(lock, [this] { return suspendCount_ == 0; });
    }
    try {
        Execute();
    } catch (...) {
        FatalException = std::current_exception(); // ThreadProc: the thread ends, the exception is kept
    }
    bool freeSelf = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        finished_ = true;
        freeSelf = FreeOnTerminate;
    }
    wake_.notify_all();
    if (freeSelf) {
        thread_.detach();
        delete this;
    }
}

// Only the thread itself suspends (the one use in the original); it sleeps until the count is back to 0.
// S-THREAD: a Resume() that came while it was still running (the database thread's queue check and its Suspend()
// are not one step) is not lost: this Suspend() returns at once, and the thread looks at its queue again.
void TThread::Suspend()
{
    std::unique_lock<std::mutex> lock(mutex_);
    if (wakePending_) {
        wakePending_ = false;
        VERITY_THREAD_LOG("suspend skipped (a resume was pending)", suspendCount_);
        return;
    }
    ++suspendCount_;
    Suspended = true;
    VERITY_THREAD_LOG("suspends", suspendCount_);
    wake_.wait(lock, [this] { return suspendCount_ == 0; });
    VERITY_THREAD_LOG("wakes", suspendCount_);
}

// ResumeThread: lowers the count when it is above 0; the thread runs again at 0. On a running thread ResumeThread
// did nothing, which lost the wake-up when the thread was about to suspend itself; here it is kept (S-THREAD).
void TThread::Resume()
{
    bool startNow = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (suspendCount_ > 0) {
            --suspendCount_;
            if (suspendCount_ == 0) {
                Suspended = false;
            }
        } else if (started_ && !finished_) {
            wakePending_ = true;
        }
        startNow = !started_ && suspendCount_ == 0;
        VERITY_THREAD_LOG(wakePending_ ? "resumed while running" : "resumed", suspendCount_);
    }
    wake_.notify_all();
    if (startNow) {
        Start();
    }
}

void TThread::WaitFor()
{
    bool startNow = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        startNow = !started_ && suspendCount_ == 0;
    }
    if (startNow) {
        Start();
    }
    std::unique_lock<std::mutex> lock(mutex_);
    wake_.wait(lock, [this] { return finished_; });
}

void TThread::Synchronize(const Call& call)
{
    SyncHandler sync;
    std::thread::id mainThread;
    {
        auto& h = hooks();
        const std::lock_guard<std::mutex> lock(h.mutex);
        sync = h.sync;
        mainThread = h.mainThread;
    }
    if (!sync || std::this_thread::get_id() == mainThread) {
        call();
        return;
    }
    VERITY_THREAD_LOG("synchronize begins", 0);
    sync(call);
    VERITY_THREAD_LOG("synchronize ends", 0);
}

} // namespace Classes
