// Timing probe for the client's S-TIMER (docs/client/SEMANTICS.md #13, docs/client/TIMING_PROBE.md).
//
// Built with the toolchain and libraries the original links (C++Builder 5, VCL 5 static, cp32mt), it drives the
// four timing sources the 0.0.28 client uses, the way TMainForm uses them, and records every callback with
// QueryPerformanceCounter:
//   - timeSetEvent(12, 0, proc, 0, TIME_PERIODIC): the multimedia timer (FormCreate; its callback runs on the
//     timer thread);
//   - a VCL TTimer with Interval = 12 (Timer1 in TMainForm.dfm): WM_TIMER through the VCL message loop;
//   - Application->OnIdle that ends with Sleep(1) and Done = false (TMainForm::OnIdle in the game);
//   - the same with Sleep(10) (the intro).
// It shows no window: the only window is the VCL application's hidden one.
//
// Usage: TimingProbe.exe <seconds per phase> <output file> [optout]
//   optout: first opts the process out of Windows 11's timer-resolution throttling of invisible processes
//           (SetProcessInformation, ProcessPowerThrottling, PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION), so
//           its timeBeginPeriod holds as it did on XP.
// Phases, in order: ttimer (TTimer alone), mm (multimedia timer alone), client (multimedia timer, TTimer and the
// OnIdle Sleep(1) loop together, as in the game), intro (multimedia timer and OnIdle Sleep(10)).
// Output: '#' lines (QPC frequency, Windows version, timer resolution, mode), then one line per event:
// <phase> <source> <QPC count>. Sources: mm, ttimer, sleep1_begin/sleep1_end, sleep10_begin/sleep10_end.
#include <vcl.h>
#pragma hdrstop

#include <ExtCtrls.hpp>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>

namespace {

const int kMaxEvents = 400000;

struct Event {
    char phase;
    char source;
    __int64 count;
};

Event events[kMaxEvents];
volatile LONG event_count = 0;
volatile char current_phase = 0;
volatile bool phase_over = false;

const char kPhaseNames[][8] = {"none", "ttimer", "mm", "client", "intro"};
const char kSourceNames[][16] = {"mm", "ttimer", "sleep1_begin", "sleep1_end", "sleep10_begin", "sleep10_end"};
enum { kMm, kTTimer, kSleep1Begin, kSleep1End, kSleep10Begin, kSleep10End };

void Record(char source)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    LONG at = InterlockedIncrement(const_cast<LONG*>(&event_count)) - 1;
    if (at < kMaxEvents) {
        events[at].phase = current_phase;
        events[at].source = source;
        events[at].count = now.QuadPart;
    }
}

void CALLBACK MultimediaTimerProc(UINT, UINT, DWORD, DWORD, DWORD)
{
    Record(kMm);
}

// Ends a phase from its own thread: one WM_NULL wakes the message loop if it is waiting.
struct PhaseClock {
    DWORD ms;
};

DWORD WINAPI PhaseClockThread(void* parameter)
{
    PhaseClock* clock = static_cast<PhaseClock*>(parameter);
    Sleep(clock->ms);
    phase_over = true;
    PostMessage(Application->Handle, WM_NULL, 0, 0);
    return 0;
}

// NtQueryTimerResolution: the clock interrupt period in 100 ns units (coarsest, finest, current).
typedef LONG(WINAPI* NtQueryTimerResolutionFn)(ULONG*, ULONG*, ULONG*);

void TimerResolution(ULONG& coarsest, ULONG& finest, ULONG& current)
{
    coarsest = finest = current = 0;
    NtQueryTimerResolutionFn query =
        (NtQueryTimerResolutionFn)GetProcAddress(GetModuleHandle("ntdll.dll"), "NtQueryTimerResolution");
    if (query)
        query(&coarsest, &finest, &current);
}

// SetProcessInformation(ProcessPowerThrottling) with the timer-resolution flag cleared in StateMask: Windows 11
// then honours the process's timeBeginPeriod even while it has no visible window. Absent before Windows 8.
struct PowerThrottlingState {
    ULONG version;
    ULONG control_mask;
    ULONG state_mask;
};
typedef BOOL(WINAPI* SetProcessInformationFn)(HANDLE, int, void*, DWORD);
const int kProcessPowerThrottling = 4;
const ULONG kIgnoreTimerResolution = 0x4;

bool OptOutOfTimerThrottling()
{
    SetProcessInformationFn set =
        (SetProcessInformationFn)GetProcAddress(GetModuleHandle("kernel32.dll"), "SetProcessInformation");
    if (!set)
        return false;
    PowerThrottlingState state;
    state.version = 1;
    state.control_mask = kIgnoreTimerResolution;
    state.state_mask = 0;
    return set(GetCurrentProcess(), kProcessPowerThrottling, &state, sizeof(state)) != 0;
}

// RtlGetVersion: the true Windows version (GetVersionEx answers what the manifest allows).
struct OsVersion {
    ULONG size;
    ULONG major;
    ULONG minor;
    ULONG build;
    ULONG platform;
    WCHAR service_pack[128];
};
typedef LONG(WINAPI* RtlGetVersionFn)(OsVersion*);

class Probe : public TObject {
public:
    TTimer* timer;
    int idle_sleep_ms; // 0: OnIdle does nothing and lets the loop wait (Done stays true)

    __fastcall Probe() : timer(0), idle_sleep_ms(0) {}

    void __fastcall TimerFired(TObject*) { Record(kTTimer); }

    void __fastcall Idle(TObject*, bool& done)
    {
        if (idle_sleep_ms == 1) {
            Record(kSleep1Begin);
            Sleep(1);
            Record(kSleep1End);
            done = false;
        } else if (idle_sleep_ms == 10) {
            Record(kSleep10Begin);
            Sleep(10);
            Record(kSleep10End);
            done = false;
        }
    }
};

void RunPhase(Probe* probe, char phase, DWORD ms, bool multimedia, bool ttimer, int idle_sleep_ms)
{
    current_phase = phase;
    phase_over = false;
    probe->idle_sleep_ms = idle_sleep_ms;
    MMRESULT timer_id = 0;
    if (multimedia)
        timer_id = timeSetEvent(12, 0, MultimediaTimerProc, 0, TIME_PERIODIC);
    probe->timer->Enabled = ttimer;
    PhaseClock clock;
    clock.ms = ms;
    DWORD thread_id;
    HANDLE thread = CreateThread(0, 0, PhaseClockThread, &clock, 0, &thread_id);
    while (!phase_over && !Application->Terminated)
        Application->HandleMessage();
    probe->timer->Enabled = false;
    probe->idle_sleep_ms = 0;
    if (timer_id)
        timeKillEvent(timer_id);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    current_phase = 0;
    Sleep(200); // a callback already queued lands in phase "none"
}

} // namespace

WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    try {
        Application->Initialize();
        if (ParamCount() < 2)
            return 2;
        DWORD seconds = (DWORD)StrToInt(ParamStr(1));
        AnsiString output = ParamStr(2);
        bool optout = ParamCount() >= 3 && ParamStr(3) == "optout";
        bool opted_out = optout ? OptOutOfTimerThrottling() : false;

        ULONG coarse_before, fine_before, current_before;
        TimerResolution(coarse_before, fine_before, current_before);

        Probe* probe = new Probe;
        probe->timer = new TTimer(Application);
        probe->timer->Enabled = false;
        probe->timer->Interval = 12;
        probe->timer->OnTimer = probe->TimerFired;
        Application->OnIdle = probe->Idle;

        RunPhase(probe, 1, seconds * 1000, false, true, 0);
        RunPhase(probe, 2, seconds * 1000, true, false, 0);
        ULONG coarse_client, fine_client, current_client;
        current_phase = 3;
        MMRESULT resolution_probe = timeSetEvent(12, 0, MultimediaTimerProc, 0, TIME_PERIODIC);
        Sleep(50);
        TimerResolution(coarse_client, fine_client, current_client);
        timeKillEvent(resolution_probe);
        current_phase = 0;
        Sleep(200);
        RunPhase(probe, 3, seconds * 1000, true, true, 1);
        RunPhase(probe, 4, seconds * 1000, true, false, 10);

        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        OsVersion version;
        ZeroMemory(&version, sizeof(version));
        version.size = sizeof(version);
        RtlGetVersionFn get_version = (RtlGetVersionFn)GetProcAddress(GetModuleHandle("ntdll.dll"), "RtlGetVersion");
        if (get_version)
            get_version(&version);

        FILE* file = fopen(output.c_str(), "w");
        if (!file)
            return 3;
        fprintf(file, "# qpc_frequency %I64d\n", frequency.QuadPart);
        fprintf(file, "# windows %lu.%lu.%lu\n", version.major, version.minor, version.build);
        fprintf(file, "# optout_requested %d\n# optout_applied %d\n", optout ? 1 : 0, opted_out ? 1 : 0);
        fprintf(file, "# resolution_100ns_idle coarsest %lu finest %lu current %lu\n", coarse_before, fine_before,
                current_before);
        fprintf(file, "# resolution_100ns_with_mm coarsest %lu finest %lu current %lu\n", coarse_client, fine_client,
                current_client);
        fprintf(file, "# seconds_per_phase %lu\n", seconds);
        LONG total = event_count < kMaxEvents ? event_count : kMaxEvents;
        fprintf(file, "# events %ld dropped %ld\n", total, event_count - total);
        for (LONG i = 0; i < total; i++)
            fprintf(file, "%s %s %I64d\n", kPhaseNames[(int)events[i].phase], kSourceNames[(int)events[i].source],
                    events[i].count);
        fclose(file);
    } catch (Exception& exception) {
        return 1;
    }
    return 0;
}
