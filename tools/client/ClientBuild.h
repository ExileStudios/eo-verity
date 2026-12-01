// verity-clientdev build: configures and builds the client for one platform, every process at the lowest priority.
//
//   build web|native [--config Debug|Release|RelWithDebInfo] [--sanitize] [--target T]... [--play-lan] [--operator]
//         [--client 0.0.28|0.3.29k|both] [--tests-only] [--jobs N] [--keep-going] [--probe [stack|heap|both]]
//         [--opt O3|Os|Oz]
//
// Tool locations (all user-level, outside the repository) come from the environment or these defaults:
//   VERITY_EMSDK   emsdk 7.0.1 checkout          default C:/Tools/emsdk
//   VERITY_LLVM    LLVM 23.1.5 (clang-cl, sanitizers, clang-format, clang-tidy)  default C:/Tools/llvm-23.1.5
// Build trees go to build/client-<platform>-<config>[suffixes] (git-ignored).
//
// --operator is the operator release, the build a private server's site serves (docs/OPERATING.md, "Site
// configuration"): web Release only, its connection guard dials any well-formed host the site's setup.ini names
// (never port 8078), no test hooks; build dir build/client-web-release-operator.
//
// Native builds target 32-bit x86 (i686-pc-windows-msvc), the original's Win32 data model and the same ILP32 model as
// wasm32: the game stores handles and pointers in int (SEMANTICS.md #21). Each native build tree gets a
// runtime_path.txt listing the folders its programs need on PATH.
//
// --sanitize builds with UBSan (every check but `function`, which the MSVC toolset's i386 runtime predates), linked
// with the static i386 UBSan runtime. ASan is not in it: the i386 ASan runtime the MSVC toolset ships (14.37) fails to
// initialise on this Windows (the process ends with STATUS_DLL_INIT_FAILED before main), and LLVM's Windows package
// has the x86_64 runtime only. VERITY_NATIVE_SANITIZE overrides the list ("address;undefined") for a toolset that
// works.
//
// The client's CMake runs this program's dfm2cpp for each game tree's TMainForm.dfm: the configure step passes this
// program's own path as VERITY_CLIENT_TOOL.
#pragma once

#include "verity/tools/Process.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::clientdev::build {

struct Options {
    std::string platform; // web or native
    std::string config = "Debug";
    bool sanitize = false;
    std::vector<std::string> targets;
    bool playLan = false;
    bool operatorBuild = false;
    bool desktop = false; // native Release: the desktop client (VERITY_DESKTOP_CLIENT), the operator guard
    std::string client = "0.0.28";
    bool testsOnly = false;
    int jobs = 0;
    bool keepGoing = false;
    std::string probe; // empty, stack, heap or both
    std::string opt;   // empty, O3, Os or Oz
};

// The options of a command line; throws UsageError. `env` gives VERITY_BUILD_JOBS's default for --jobs.
Options ParseOptions(const std::vector<std::string>& args, const tools::Environment& env);

// The build folder's name under build/: client-<platform>-<config>[-san][-play][-operator][-desktop][-o3|-os|-oz]
// [-probe...][-<client>][-tests].
std::string FolderName(const Options& options);

// The configure command for `repo`, the client's CMake given `tool` as VERITY_CLIENT_TOOL.
std::vector<std::string> ConfigureCommand(const Options& options, const std::filesystem::path& repo,
                                          const tools::Environment& env, const std::filesystem::path& tool);

// The build command.
std::vector<std::string> BuildCommand(const Options& options, const std::filesystem::path& repo);

// Configures and builds, printing each command ("+ ...") and its output through `print`; throws std::runtime_error
// when a step fails.
void Build(const Options& options, const std::filesystem::path& repo,
           const std::function<void(std::string_view)>& print);

// The command; 0 built, 1 a step failed, 2 a usage error.
int Command(const std::vector<std::string>& args, const std::filesystem::path& repo);

} // namespace verity::clientdev::build
