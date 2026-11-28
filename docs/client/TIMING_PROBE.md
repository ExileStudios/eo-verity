# Timing probe: the client's timers measured with the original toolchain

The client's pacing (SEMANTICS.md #13, S-TIMER) comes from four Windows timing sources. No Windows XP machine is
available, so the rates were settled by measuring the same mechanisms on this machine with a probe built by the
original's toolchain, and by Microsoft's documentation where Windows 11 differs from XP.

## The probe

- Source: [client/tools/timing_probe/TimingProbe.cpp](../../client/tools/timing_probe/TimingProbe.cpp).
- Build: `verity-clientdev timing-probe build` ([tools/client/TimingProbe.cpp](../../tools/client/TimingProbe.cpp)).
  It uses C++Builder 5 Update 1's
  command-line `bcc32` and `ilink32` (C:/Borland/CBuilder5UP1), with the original project's flags, start-up objects
  and libraries from `GameClient/src/Endless.mak`:
  - compile: `-O2 -vi -tWM`, `NO_STRICT`;
  - link: `-Tpe -aa -c -Gn`, `c0w32.obj memmgr.lib sysinit.obj`, then `vcl50.lib cp32mt.lib import32.lib`.
  No IDE and no registry changes.
- Mechanisms, used as `TMainForm` uses them:
  - `timeSetEvent(12, 0, proc, 0, TIME_PERIODIC)`, whose callback runs on winmm's timer thread;
  - a VCL `TTimer` with `Interval = 12` (`Timer1` in TMainForm.dfm), through the VCL message loop
    (`Application->HandleMessage`);
  - `Application->OnIdle` ending in `Sleep(1)` with `Done = false` (the game's `OnIdle`), and `Sleep(10)` (the
    intro).
- Each callback, and the start and end of each Sleep, is stamped with `QueryPerformanceCounter`.
- Phases, 30 s each:
  - `ttimer`: the TTimer alone;
  - `mm`: the multimedia timer alone;
  - `client`: the multimedia timer, the TTimer and the `Sleep(1)` idle loop together, as in the game;
  - `intro`: the multimedia timer with the `Sleep(10)` idle loop.
- The probe shows no window: its only window is the VCL application's hidden one. It ran at Idle priority, on a
  quiet machine (no build or e2e job running).
- It ran twice:
  - as is;
  - with `optout`: before the phases it calls `SetProcessInformation(ProcessPowerThrottling)` to turn off Windows 11's
    timer-resolution throttling of invisible processes (below), so its `timeBeginPeriod` holds as on XP.
- Commands (verity-clientdev is in the `windows-tools` build, `build/windows-tools/tools/client/`):

```
verity-clientdev timing-probe build
TimingProbe.exe 30 out/timing_probe/default.txt
TimingProbe.exe 30 out/timing_probe/optout.txt optout
verity-clientdev timing-probe analyze out/timing_probe/default.txt out/timing_probe/optout.txt --markdown
```

## Results (Windows 11, build 10.0.26200, November 24 2026)

QPC frequency: 10 MHz. Clock interrupt (NtQueryTimerResolution): coarsest 15.625 ms, finest 0.5 ms. The current
interrupt period was 1.0 ms in both runs, before and during the multimedia timer.

As is:

| phase | source | n | mean ms | median ms | p1 ms | p99 ms | per s | model (ms) |
|---|---|---:|---:|---:|---:|---:|---:|---|
| ttimer | ttimer | 1904 | 15.7511 | 15.5023 | 0.5543 | 30.8000 | 63.49 | 15.625 (1 interrupt of 15.625 ms) |
| mm | mm | 2500 | 11.9998 | 12.0259 | 10.9349 | 13.0577 | 83.33 | 12.000 |
| client | mm | 2504 | 12.0872 | 12.0276 | 11.0105 | 13.0658 | 82.73 | 12.000 |
| client | ttimer | 1893 | 15.8409 | 15.5362 | 9.9031 | 30.6394 | 63.13 | 12.695 (13 interrupts of 0.9765625 ms) |
| client | sleep1 | 17527 | 1.6682 | 1.8687 | 1.0205 | 2.4962 |  | 1 to 2 (0.977 to 1.953) |
| intro | mm | 2500 | 12.0001 | 12.0231 | 11.0582 | 12.9024 | 83.33 | 12.000 |
| intro | sleep10 | 2834 | 10.5247 | 10.4691 | 10.0323 | 11.4780 |  | 10 to 11 (10.742 typical: 11 interrupts) |

With `optout`:

| phase | source | n | mean ms | median ms | p1 ms | p99 ms | per s | model (ms) |
|---|---|---:|---:|---:|---:|---:|---:|---|
| ttimer | ttimer | 1912 | 15.6808 | 15.5174 | 0.6713 | 30.5232 | 63.77 | 15.625 (1 interrupt of 15.625 ms) |
| mm | mm | 2500 | 12.0001 | 12.0299 | 11.0438 | 12.8838 | 83.33 | 12.000 |
| client | mm | 2504 | 12.0856 | 12.0248 | 11.1562 | 12.8675 | 82.74 | 12.000 |
| client | ttimer | 1905 | 15.7474 | 15.4379 | 9.6557 | 30.4996 | 63.50 | 12.695 (13 interrupts of 0.9765625 ms) |
| client | sleep1 | 21334 | 1.3722 | 1.1302 | 1.0215 | 2.4938 |  | 1 to 2 (0.977 to 1.953) |
| intro | mm | 2500 | 12.0000 | 12.0267 | 11.0321 | 13.0215 | 83.33 | 12.000 |
| intro | sleep10 | 2839 | 10.5158 | 10.4756 | 10.0264 | 11.4966 |  | 10 to 11 (10.742 typical: 11 interrupts) |

`client mm` shows 2504 events, against 2500 in the other multimedia phases: the extra events come from the short
multimedia timer the probe starts just before that phase, only to read the interrupt period with it running.

## What the probe confirms

- **Multimedia timer: exactly 12 ms.** The mean was 12.000 ms in every phase, at 83.33 per second. Each event
  sits within a millisecond of its 12 ms slot, and late events do not shift the schedule. winmm's timer thread does
  this the same way on every Windows version since XP, so the model's figure (owed ticks every 12 ms of a steady
  clock) stands as measured. Walking and animation follow this timer.
- **Sleep(n) ends on the clock-interrupt grid.** With the process holding 1 ms resolution (`optout`), `Sleep(1)`
  lasted 1.02 to 2.49 ms (median 1.13), and `Sleep(10)` 10.03 to 11.50 ms (mean 10.52). Both are the "first
  interrupt at or after now + n" rule at a 1 ms interrupt. This interrupt is 1.0 ms here, against 0.9765625 ms on
  XP's 1024 Hz clock. In the default run, Windows did not hold the process's 1 ms request (see below), and the
  `Sleep(1)` median moved to 1.87 ms.
- **WM_TIMER without the multimedia timer: one interrupt of 15.625 ms.** The TTimer alone gave 63.5 per second, a
  mean of 15.7 ms. This is the model's 64 Hz figure for a process holding no resolution request.

## Where Windows 11 differs from XP, and why the XP figure still follows

1. **timeBeginPeriod is per process from Windows 10 2004.** Microsoft's
   [timeBeginPeriod](https://learn.microsoft.com/en-us/windows/win32/api/timeapi/nf-timeapi-timebeginperiod) page
   says:

   > "Prior to Windows 10, version 2004, this function affects a global Windows setting. For all processes Windows
   > uses the lowest value (that is, highest resolution) requested by any process. Starting with Windows 10, version
   > 2004, this function no longer affects global timer resolution. For processes which call this function, Windows
   > uses the lowest value (that is, highest resolution) requested by any process. For processes which have not
   > called this function, Windows does not guarantee a higher resolution than the default system resolution."

   On XP, `timeSetEvent` (which holds `timeBeginPeriod(1)` while the event exists) raised the one global clock
   interrupt for everything, the client's own WM_TIMER and Sleep included. Microsoft's 2010 paper
   [Timers, Timer Resolution, and Development of Efficient Code](https://download.microsoft.com/download/3/0/2/3027D574-C433-412A-A8B6-5E0A75D5B237/Timer-Resolution.docx)
   describes that XP-era mechanism:

   > "every 15.6 ms the operating system receives a clock interrupt from the system timer hardware. When the clock
   > interrupt fires, Windows updates the timer tick count and checks whether a scheduled timer object has expired."

   > "This not only increases the timer resolution for the application to 1 ms, but also affects the global system
   > timer resolution, because Windows uses at least the highest resolution (that is, the lowest interval) that any
   > application requests."

2. **WM_TIMER on Windows 11 stays at 64 Hz even while the process holds 1 ms.** In the `client` phase the TTimer ran
   at 63.5 per second, mean 15.7 ms, in both runs. That held while the same process's multimedia timer ran exactly
   and its `Sleep(1)` ended on the 1 ms grid.
   - Microsoft's [SetTimer](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-settimer) page
     documents only the 10 ms minimum (`USER_TIMER_MINIMUM`), and does not describe WM_TIMER's resolution.
   - [SetCoalescableTimer](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setcoalescabletimer)
     says that with `TIMERV_DEFAULT_COALESCING` "the system default timer coalescing is used and SetCoalescableTimer
     behaves the same as SetTimer".
   - The measurement fits the documented per-process change: USER timers are expired by the windowing system, not
     by the process that asked for 1 ms, so the request no longer reaches them. This is our reading of the
     measurement; Microsoft does not state it.
   - On XP the one global interrupt ran at 1024 Hz while the client's multimedia timer existed (point 1). A WM_TIMER
     was checked on that interrupt, so `Timer1` fired on the first interrupt at or after its 12 ms: 13 interrupts,
     12.6953125 ms.

   **Decision: the model keeps the XP figure, 12.6953125 ms.** This machine cannot measure it. The figure follows
   from the global mechanism Microsoft documents for pre-2004 Windows, applied to the 1024 Hz interrupt XP's clock
   gave at a 1 ms request. If that HAL's interrupt was 1.0 ms instead, the figure would be 12.0 to 13.0 ms.
   `Timer1` streams graphics, starts music and drops distant objects. It drives no animation, walking or input
   (those run on the multimedia timer), so the remaining uncertainty does not reach what players saw move.

3. **Windows 11 ignores the resolution request of an invisible process.** The
   [timeBeginPeriod](https://learn.microsoft.com/en-us/windows/win32/api/timeapi/nf-timeapi-timebeginperiod) page
   says:

   > "Starting with Windows 11, if a window-owning process becomes fully occluded, minimized, or otherwise invisible
   > or inaudible to the end user, Windows does not guarantee a higher resolution than the default system
   > resolution."

   [SetProcessInformation](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setprocessinformation)
   says that after `PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION` is explicitly disabled, "the system remembers
   and honors any previous timer resolution request by the process".

   The probe has no visible window, so its default run is that case. Its `Sleep(1)` median was 1.87 ms, against
   1.13 ms once opted out. XP had no such throttling: the game's visible window held 1 ms for as long as it ran.
   The `optout` run is therefore the XP-like one. The multimedia timer itself kept exactly 12 ms in both runs.

## Effect on the port

- No change to the S-TIMER decisions. The multimedia timer (12 ms exactly) and the Sleep rule (the first interrupt at
  or after now + n) are confirmed by measurement.
- The TTimer's 12.6953125 ms is kept on the documented XP mechanism. On Windows 11 the same code gets about 15.7 ms,
  and the port deliberately does not follow that, as SEMANTICS.md #13 records.
- The browser and native builds run all four from one steady clock, so neither picks up the host's timer
  differences above.
