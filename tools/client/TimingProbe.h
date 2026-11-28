// verity-clientdev timing-probe: the timing probe of docs/client/TIMING_PROBE.md.
//
//   timing-probe build [--bcb C:/Borland/CBuilder5UP1] [--out out/timing_probe]
//       builds client/tools/timing_probe/TimingProbe.cpp into TimingProbe.exe with C++Builder 5's command-line
//       compiler and linker, by the flags, start-up objects and libraries of the original client's project
//       (GameClient/src/Endless.mak): -O2 -vi -tWM, NO_STRICT, static VCL 5 (vcl50.lib), cp32mt.lib, import32.lib,
//       linked with c0w32.obj memmgr.lib sysinit.obj and -Tpe -aa -c -Gn (the makefile's -v, debug information, is
//       left out; -j is its library path, given here with -L). Nothing is installed or registered.
//   timing-probe analyze <probe output>... [--markdown]
//       summarises TimingProbe.exe's output files against the client's S-TIMER model (docs/client/SEMANTICS.md #13):
//       for each phase and source the count, the mean and median interval (ms), the 1st and 99th percentiles and the
//       events per second; for the sleeps, how long each Sleep(n) lasted. The model's figures are printed beside them.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::clientdev::timing {

// The summary of one probe output file's text, as `analyze` prints it for `path`.
std::string Summary(const std::string& path, const std::string& text, bool markdown);

// The exactly rounded sum of `values` (Shewchuk's algorithm).
double ExactSum(const std::vector<double>& values);

int Command(const std::vector<std::string>& args, const std::filesystem::path& repo);

} // namespace verity::clientdev::timing
