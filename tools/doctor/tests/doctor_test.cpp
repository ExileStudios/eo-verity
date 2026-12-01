// verity-doctor: what it reports and its exit code, on a made-up machine (machine.h: nothing real is probed).
#include "Doctor.h"

#include "machine.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace verity::doctor;
using test::FullMachine;
using test::Key;
using test::kWindows;
using test::Machine;
using Args = std::vector<std::string>;

bool Has(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

TEST(Doctor, EverythingPresentPasses)
{
    const Report r = Diagnose({}, FullMachine());
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_TRUE(Has(r.text, "every required tool is present"));
    EXPECT_FALSE(Has(r.text, "MISS"));
}

TEST(Doctor, AMissingToolFailsAndSaysHowToGetIt)
{
    const Report r = Diagnose({}, FullMachine({"ninja"}));
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS Ninja: ninja not on PATH")) << r.text;
    EXPECT_TRUE(Has(r.text, "how: "));
}

TEST(Doctor, APathWithoutClangClSaysTheLlvmVersionAndThePathLine)
{
    if (!kWindows) {
        GTEST_SKIP() << "the server presets use clang-cl on Windows";
    }
    const Report r = Diagnose({"--for", "server"}, FullMachine({"clang-cl"}));
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS clang-cl (server presets): clang-cl not on PATH"));
    EXPECT_TRUE(Has(r.text, "LLVM 23.1.5 (VERITY_LLVM, default C:/Tools/llvm-23.1.5)"));
    EXPECT_TRUE(Has(r.text, "PowerShell: $env:PATH = \"/tools/llvm/bin;$env:PATH\""));
    EXPECT_TRUE(Has(r.text, "Git Bash: export PATH=\"/tools/llvm/bin:$PATH\""));
    EXPECT_TRUE(Has(r.text, "CMakePresets.json"));
    const std::vector<Result> missing = MissingFor(FullMachine({"clang-cl"}), {"server"});
    ASSERT_EQ(missing.size(), 1U);
    EXPECT_EQ(missing[0].name, "clang-cl (server presets)");
    EXPECT_TRUE(MissingFor(FullMachine({"clang-cl"}), {"client-web"}).empty());
}

TEST(Doctor, TheBashLineTurnsADrivePathIntoGitBashs)
{
    EXPECT_TRUE(Has(ClangClHint("C:/Tools/llvm-23.1.5"), "export PATH=\"/c/Tools/llvm-23.1.5/bin:$PATH\""));
}

TEST(Doctor, ACacheNamesACompilerThatResolvesOrNot)
{
    Machine m = FullMachine();
    m.files[Key(test::Joined({"/b/ok", "CMakeCache.txt"}))] = "CMAKE_C_COMPILER:FILEPATH=/tools/chrome\n";
    m.files[Key(test::Joined({"/b/bare", "CMakeCache.txt"}))] = "CMAKE_CXX_COMPILER:STRING=clang-cl\n";
    m.files[Key(test::Joined({"/b/gone", "CMakeCache.txt"}))] =
        "CMAKE_C_COMPILER:FILEPATH=/gone/cc\r\nCMAKE_C_FLAGS:STRING=\nCMAKE_CXX_COMPILER:FILEPATH=\n";
    // a bare name beside the configure's compiler record: what `cmake --preset` leaves in a configured folder
    m.files[Key(test::Joined({"/b/preset", "CMakeCache.txt"}))] =
        "CMAKE_CACHE_MAJOR_VERSION:INTERNAL=3\nCMAKE_CACHE_MINOR_VERSION:INTERNAL=30\n"
        "CMAKE_CACHE_PATCH_VERSION:INTERNAL=0\nCMAKE_CXX_COMPILER:UNINITIALIZED=clang-cl\n";
    m.files[Key(test::Joined({"/b/preset", "CMakeFiles", "3.30.0", "CMakeCXXCompiler.cmake"}))] = "";
    const std::vector<StaleCache> found = StaleCaches(m, {"/b/ok", "/b/bare", "/b/gone", "/b/none", "/b/preset"});
    ASSERT_EQ(found.size(), 2U);
    EXPECT_EQ(found[0].folder, "/b/bare");
    EXPECT_EQ(found[0].entry, "CMAKE_CXX_COMPILER = clang-cl");
    EXPECT_EQ(found[0].why.substr(0, found[0].why.find(':')), "a bare name");
    EXPECT_EQ(found[1].folder, "/b/gone");
    EXPECT_EQ(found[1].why, "that file is gone");
}

TEST(Doctor, AnOldVersionFails)
{
    Machine m = FullMachine();
    m.programs["cmake"] = "cmake version 3.20.1";
    const Report r = Diagnose({}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "3.20.1"));
    EXPECT_TRUE(Has(r.text, "needs at least 3.28"));
}

TEST(Doctor, TheEmscriptenVersionMustBeExact)
{
    Machine m = FullMachine();
    m.files[Key(test::Joined({"/tools/emsdk", "upstream", "emscripten", "emscripten-version.txt"}))] = "\"7.0.2\"";
    const Report r = Diagnose({"--for", "client-web"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "needs 7.0.1"));
}

TEST(Doctor, APartNotChosenDoesNotCount)
{
    Machine m = FullMachine();
    m.environment["VCPKG_ROOT"] = "";
    const Report r = Diagnose({"--for", "e2e"}, m);
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_FALSE(Has(r.text, "VCPKG_ROOT"));
}

TEST(Doctor, TheDefaultIsWhatTheSuiteNeeds)
{
    Machine m = FullMachine({"docker"});
    m.environment["VERITY_BROWSER"] = "";
    m.files.erase(Key(test::Joined({m.repoPath, "tests", "e2e", "node_modules", "playwright-core"})));
    Report r = Diagnose({}, m);
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_FALSE(Has(r.text, "Chrome or Edge"));
    EXPECT_FALSE(Has(r.text, "tests/e2e packages"));
    r = Diagnose({"--for", "all"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS tests/e2e packages"));
}

TEST(Doctor, DockerIsOptional)
{
    const Report r = Diagnose({"--for", "release"}, FullMachine({"docker"}));
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_TRUE(Has(r.text, "opt  Docker"));
}

TEST(Doctor, OutsideInputsAreListedAndNeverFailTheRun)
{
    const Report r = Diagnose({"--for", "e2e"}, FullMachine());
    EXPECT_EQ(r.code, 0);
    for (const Input& input : Inputs()) {
        EXPECT_TRUE(Has(r.text, std::string(input.name) + ": not set"));
        EXPECT_TRUE(Has(r.text, input.without));
    }
}

TEST(Doctor, AnInputSetToAMissingFolderIsReported)
{
    Machine m = FullMachine();
    m.environment["VERITY_GAME_DATA"] = "/nowhere";
    const Report r = Diagnose({"--for", "e2e"}, m);
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(Has(r.text, "VERITY_GAME_DATA: set but missing: /nowhere"));
}

TEST(Doctor, ItOnlyAsksProgramsForTheirVersion)
{
    const Machine m = FullMachine();
    (void)Diagnose({}, m);
    EXPECT_FALSE(m.ran.empty());
    for (const auto& command : m.ran) {
        EXPECT_EQ(Args(command.begin() + 1, command.end()), Args{"--version"}) << command[0];
    }
}

TEST(Doctor, ALongCheckoutPathFailsTheNativeBuild)
{
    if (!kWindows) {
        GTEST_SKIP() << "the native client builds on Windows only";
    }
    Machine m = FullMachine();
    m.repoPath = "C:/" + std::string(120, 'x');
    Report r = Diagnose({"--for", "client-native"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS checkout path length: 123 characters (at most 80)"));
    r = Diagnose({"--for", "client-native"}, FullMachine());
    EXPECT_EQ(r.code, 0) << r.text;
}

TEST(Doctor, TheOneTimeNetworkUseIsSaid)
{
    EXPECT_TRUE(Has(Diagnose({"--for", "e2e"}, FullMachine()).text, "the first build fetches pinned"));
}

// The os-release files of the distributions the hints name (trimmed to the fields read), and two it does not know.
constexpr const char* kUbuntu = "PRETTY_NAME=\"Ubuntu 24.04.3 LTS\"\nNAME=\"Ubuntu\"\nID=ubuntu\nID_LIKE=debian\n";
constexpr const char* kDebian = "PRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\nID=debian\n";
constexpr const char* kPop = "NAME=\"Pop!_OS\"\nID=pop\nID_LIKE=\"ubuntu debian\"\n";
constexpr const char* kFedora = "NAME=\"Fedora Linux\"\nID=fedora\nPRETTY_NAME=\"Fedora Linux 41 (Container Image)\"\n";
constexpr const char* kRocky = "PRETTY_NAME='Rocky Linux 9.5'\nID=\"rocky\"\nID_LIKE=\"rhel centos fedora\"\n";
constexpr const char* kArch = "NAME=\"Arch Linux\"\nPRETTY_NAME=\"Arch Linux\"\nID=arch\n";
constexpr const char* kManjaro = "# a comment\r\nNAME=\"Manjaro Linux\"\r\nID=manjaro\r\nID_LIKE=arch\r\n";
constexpr const char* kAlpine = "NAME=\"Alpine Linux\"\nID=alpine\nPRETTY_NAME=\"Alpine Linux v3.20\"\n";
constexpr const char* kVoid = "NAME=\"Void\"\nID=\"void\"\n";

TEST(Doctor, TheDistributionComesFromOsRelease)
{
    const std::vector<std::pair<const char*, Packages>> cases{
        {kUbuntu, Packages::Apt}, {kDebian, Packages::Apt},  {kPop, Packages::Apt},        {kFedora, Packages::Dnf},
        {kRocky, Packages::Dnf},  {kArch, Packages::Pacman}, {kManjaro, Packages::Pacman}, {kAlpine, Packages::Other},
        {kVoid, Packages::Other}, {"", Packages::Other},
    };
    for (const auto& [text, packages] : cases) {
        const Host host = LinuxHost(text);
        EXPECT_EQ(host.system, System::Linux) << text;
        EXPECT_EQ(host.packages, packages) << text;
    }
    EXPECT_EQ(LinuxHost(kUbuntu).name, "Ubuntu 24.04.3 LTS");
    EXPECT_EQ(LinuxHost(kRocky).name, "Rocky Linux 9.5");
    EXPECT_EQ(LinuxHost(kManjaro).name, "Manjaro Linux");
    EXPECT_EQ(LinuxHost(kPop).name, "Pop!_OS");
    EXPECT_EQ(LinuxHost("").name, "Linux");
}

TEST(Doctor, EachPackageManagerGetsItsOwnCommand)
{
    const Host apt = LinuxHost(kUbuntu);
    const Host dnf = LinuxHost(kFedora);
    const Host pacman = LinuxHost(kArch);
    const Host other = LinuxHost(kAlpine);
    const Host mac{System::MacOS, Packages::Brew, "macOS"};
    const Host windows{System::Windows, Packages::Winget, "Windows"};

    EXPECT_TRUE(Has(InstallHint(Need::CMake, apt), "sudo apt-get update && sudo apt-get install -y cmake"));
    EXPECT_TRUE(Has(InstallHint(Need::CMake, apt), "3.28 or newer"));
    EXPECT_EQ(InstallHint(Need::Ninja, dnf), "sudo dnf install -y ninja-build");
    EXPECT_EQ(InstallHint(Need::Ninja, pacman), "sudo pacman -S --needed --noconfirm ninja");
    EXPECT_EQ(InstallHint(Need::Ninja, mac), "brew install ninja");
    EXPECT_EQ(InstallHint(Need::Ninja, windows), "winget install Ninja-build.Ninja");
    EXPECT_EQ(InstallHint(Need::Ninja, other), "your package manager's ninja-build");

    EXPECT_TRUE(Has(InstallHint(Need::Gcc, apt), "sudo apt-get install -y g++ (g++ 13 or newer)"));
    EXPECT_TRUE(Has(InstallHint(Need::Gcc, dnf), "sudo dnf install -y gcc-c++"));
    EXPECT_TRUE(Has(InstallHint(Need::Gcc, pacman), "--noconfirm gcc "));
    EXPECT_TRUE(Has(InstallHint(Need::Clang, apt), "install -y clang (clang 18 or newer)"));
    EXPECT_TRUE(Has(InstallHint(Need::Clang, mac), "xcode-select --install"));
    EXPECT_TRUE(Has(InstallHint(Need::Clang, mac), "AppleClang 16 or newer"));

    EXPECT_TRUE(Has(InstallHint(Need::VcpkgTools, apt),
                    "pkg-config git curl zip unzip tar make autoconf autoconf-archive automake libtool perl"));
    EXPECT_TRUE(Has(InstallHint(Need::VcpkgTools, dnf), "pkgconf-pkg-config git"));
    EXPECT_TRUE(Has(InstallHint(Need::VcpkgTools, pacman), "pkgconf git"));
    EXPECT_EQ(InstallHint(Need::VcpkgTools, mac)
                  .rfind("brew install pkg-config autoconf autoconf-archive automake libtool", 0),
              0U);
    for (const Host& host : {apt, dnf, mac}) {
        EXPECT_TRUE(Has(InstallHint(Need::Vcpkg, host),
                        "~/vcpkg/bootstrap-vcpkg.sh -disableMetrics && export VCPKG_ROOT=~/vcpkg"));
        EXPECT_TRUE(Has(InstallHint(Need::Emsdk, host),
                        "~/emsdk/emsdk install 7.0.1 && ~/emsdk/emsdk activate 7.0.1 && export VERITY_EMSDK=~/emsdk"));
    }
    EXPECT_TRUE(Has(InstallHint(Need::Emsdk, apt), "sudo apt-get install -y git python3 xz-utils && git clone"));
    EXPECT_TRUE(Has(InstallHint(Need::Emsdk, windows), "python emsdk.py install 7.0.1"));
    EXPECT_TRUE(Has(InstallHint(Need::Vcpkg, windows), "C:/vcpkg/bootstrap-vcpkg.bat"));

    EXPECT_TRUE(Has(InstallHint(Need::Node, apt), "https://deb.nodesource.com/setup_22.x"));
    EXPECT_TRUE(PackagesFor(Need::Node, apt).empty()); // not in the combined line: the distribution's is too old
    EXPECT_TRUE(Has(InstallHint(Need::Node, dnf), "sudo dnf install -y nodejs (Node.js 22 or newer)"));
    EXPECT_TRUE(Has(InstallHint(Need::Node, pacman), "nodejs npm"));
    EXPECT_TRUE(Has(InstallHint(Need::Node, mac), "brew install node"));
    EXPECT_TRUE(Has(InstallHint(Need::Node, other), "nodejs.org"));

    EXPECT_TRUE(Has(InstallHint(Need::Quadmath, apt), "install -y libquadmath0"));
    EXPECT_TRUE(Has(InstallHint(Need::Quadmath, dnf), "install -y libquadmath-devel"));
    EXPECT_TRUE(Has(InstallHint(Need::Quadmath, pacman), "gcc-libs"));
    EXPECT_TRUE(Has(InstallHint(Need::Docker, apt), "install -y docker.io; without it: verity-release --no-linux"));
    EXPECT_TRUE(Has(InstallHint(Need::Docker, dnf), "install -y moby-engine"));
    EXPECT_TRUE(Has(InstallHint(Need::Docker, mac), "brew install --cask docker"));
    EXPECT_TRUE(Has(InstallHint(Need::Docker, other), "docs.docker.com/engine/install"));

    // every need has a command on every Linux host
    for (const Host& host : {apt, dnf, pacman, other}) {
        for (const Need need : {Need::CMake, Need::Ninja, Need::Gcc, Need::Clang, Need::VcpkgTools, Need::Vcpkg,
                                Need::Node, Need::Emsdk, Need::Quadmath, Need::Docker}) {
            const std::string hint = InstallHint(need, host);
            EXPECT_FALSE(hint.empty() || hint[0] == ' ') << host.name << " " << static_cast<int>(need);
        }
    }
}

TEST(Doctor, OnLinuxTheHintsAreTheDistributionsAndOneLineInstallsThemAll)
{
    if (HostOf(FullMachine()).system != System::Linux) {
        GTEST_SKIP() << "the os-release file is read on Linux";
    }
    Machine m = FullMachine({"ninja", "g++", "autoconf", "node"});
    m.files["/etc/os-release"] = kFedora;
    Report r = Diagnose({"--for", "server,client-web"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "System: Fedora Linux 41 (Container Image), packages by dnf\n")) << r.text;
    EXPECT_TRUE(Has(r.text, "how: sudo dnf install -y ninja-build\n")) << r.text;
    EXPECT_TRUE(Has(r.text, "how: sudo dnf install -y gcc-c++ (g++ 13 or newer)\n")) << r.text;
    EXPECT_TRUE(Has(r.text, "MISS vcpkg's build tools: autoconf not on PATH")) << r.text;
    EXPECT_TRUE(Has(r.text, "\n  sudo dnf install -y ninja-build pkgconf-pkg-config git curl")) << r.text;
    EXPECT_TRUE(Has(r.text, " perl gcc-c++ nodejs\n")) << r.text;

    m.files["/etc/os-release"] = kUbuntu;
    r = Diagnose({"--for", "server,client-web"}, m);
    EXPECT_TRUE(Has(r.text, "packages by apt")) << r.text;
    // NodeSource's nodejs, not Ubuntu's: never in the combined line
    EXPECT_TRUE(Has(r.text, "deb.nodesource.com")) << r.text;
    EXPECT_FALSE(Has(r.text, " nodejs\n")) << r.text;

    m.files.erase("/etc/os-release");
    EXPECT_TRUE(Has(Diagnose({"--for", "server"}, m).text, "System: Linux, packages by an unknown package manager"));

    // emsdk's default folder is Windows': without VERITY_EMSDK the doctor says the variable is what is missing
    m.environment.erase("VERITY_EMSDK");
    EXPECT_TRUE(Has(Diagnose({"--for", "client-web"}, m).text,
                    "MISS Emscripten (VERITY_EMSDK): VERITY_EMSDK is not set (its default, C:/Tools/emsdk, is a "
                    "Windows folder)"));
}

TEST(Doctor, OnMacTheHintsAreHomebrewsAndTheCommandLineTools)
{
    if (HostOf(FullMachine()).system != System::MacOS) {
        GTEST_SKIP() << "the macOS checks run on macOS";
    }
    const Report r = Diagnose({"--for", "server"}, FullMachine({"clang++", "cmake", "glibtoolize"}));
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "System: macOS, packages by Homebrew")) << r.text;
    EXPECT_TRUE(Has(r.text, "how: xcode-select --install")) << r.text;
    EXPECT_TRUE(Has(r.text, "how: brew install cmake\n")) << r.text;
    EXPECT_TRUE(Has(r.text, "MISS vcpkg's build tools: glibtoolize not on PATH")) << r.text;
    EXPECT_TRUE(Has(r.text, "\n  brew install cmake pkg-config autoconf autoconf-archive automake libtool\n"))
        << r.text;
}

TEST(Doctor, VersionsAndTheCommandLine)
{
    EXPECT_EQ(VersionOf("v24.1.0"), (std::vector<int>{24, 1, 0}));
    EXPECT_EQ(VersionOf("cmake version 3.30"), (std::vector<int>{3, 30, 0}));
    EXPECT_EQ(VersionOf("x12y3.4.5.6"), (std::vector<int>{3, 4, 5}));
    EXPECT_EQ(VersionOf("1. 2"), std::nullopt);
    EXPECT_EQ(Diagnose({"--help"}, FullMachine()).text, Usage());
    EXPECT_THROW((void)Diagnose({"--for", "nope"}, FullMachine()), std::invalid_argument);
    EXPECT_THROW((void)Diagnose({"--bogus"}, FullMachine()), std::invalid_argument);
    EXPECT_THROW((void)Diagnose({"--for"}, FullMachine()), std::invalid_argument);
    EXPECT_EQ(Diagnose({"--for=e2e"}, FullMachine()).text.substr(0, 27), "EO Verity doctor, for: e2e\n");
}

} // namespace
