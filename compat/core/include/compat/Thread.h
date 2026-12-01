// TThread and TCriticalSection with the VCL's observable rules.
//
// - A thread created with CreateSuspended = false starts after its constructors have run. The VCL resumed it in
//   AfterConstruction; here the start is handed to a scheduler the application installs (the server posts it to
//   its event loop), or done at once when none is installed.
// - Suspend/Resume keep a Win32-style suspend count: Resume on a running thread does nothing, so a wake-up that
//   arrives between a thread's last check and its own Suspend() is lost, exactly as in the original
//   (SEMANTICS.md S-THREAD).
// - Synchronize runs a call on the main thread and waits for it, through a handler the application installs; with
//   none installed, or when called on the main thread, it runs the call directly.
#pragma once

#include <compat/Classes.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace Classes {

// One byte, as the VCL's (a Delphi enumeration of fewer than 256 values).
enum TThreadPriority : std::uint8_t { tpIdle, tpLowest, tpLower, tpNormal, tpHigher, tpHighest, tpTimeCritical };

class TThread : public TObject {
public:
    using Call = std::function<void()>;
    using StartScheduler = std::function<void(Call start)>;
    using SyncHandler = std::function<void(const Call& call)>;

    explicit TThread(bool createSuspended);
    TThread(const TThread&) = delete;
    TThread(TThread&&) = delete;
    TThread& operator=(const TThread&) = delete;
    TThread& operator=(TThread&&) = delete;
    ~TThread() override;

    void Resume();
    void Suspend();
    void Terminate() { Terminated = true; }
    void WaitFor();

    static void SetStartScheduler(StartScheduler scheduler);
    static void SetSynchronizeHandler(SyncHandler handler);
    // Runs first in every new thread (the server installs its structured-exception translator there).
    static void SetThreadStartHook(Call hook);

    // VCL properties, as plain fields.
    TThreadPriority Priority = tpNormal; // NOLINT(misc-non-private-member-variables-in-classes)
    bool FreeOnTerminate = false;        // NOLINT(misc-non-private-member-variables-in-classes)
    // TThread.FatalException: what escaped Execute; the thread then ended (the VCL's ThreadProc caught it).
    std::exception_ptr FatalException;  // NOLINT(misc-non-private-member-variables-in-classes)
    std::atomic<bool> Suspended{false}; // NOLINT(misc-non-private-member-variables-in-classes)

protected:
    virtual void Execute() = 0;
    void Synchronize(const Call& call);
    std::atomic<bool> Terminated{false}; // NOLINT(misc-non-private-member-variables-in-classes)

private:
    void Start();
    void Run();

    std::mutex mutex_;
    std::condition_variable wake_;
    int suspendCount_ = 0;
    // S-THREAD: a Resume() that found the thread running; its next Suspend() returns at once (no lost wake-up)
    bool wakePending_ = false;
    bool started_ = false;
    bool finished_ = false;
    std::thread thread_;
};

class TCriticalSection : public TObject {
public:
    void Acquire() { mutex_.lock(); }
    void Release() { mutex_.unlock(); }
    void Enter() { Acquire(); }
    void Leave() { Release(); }

private:
    std::recursive_mutex mutex_; // Win32 critical sections are re-entrant
};

} // namespace Classes

namespace Syncobjs {
using Classes::TCriticalSection;
} // namespace Syncobjs
