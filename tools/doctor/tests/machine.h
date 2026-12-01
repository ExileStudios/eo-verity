// A made-up machine for the doctor's and the suite's tests: the given programs on PATH, the given files, the given
// environment. Nothing real is probed, except the files under `realFolder` (the suite's scratch build folder).
#pragma once

#include "Doctor.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace verity::doctor::test {

#ifdef _WIN32
inline constexpr bool kWindows = true;
inline constexpr char kSep = '\\';
#else
inline constexpr bool kWindows = false;
inline constexpr char kSep = '/';
#endif

// A path as the doctor joins it, its separators made one kind, so a file is found however it was named.
inline std::string Key(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
class Machine final : public Probe {
public:
    std::map<std::string, std::string> programs; // name (no .exe) -> what its --version prints
    std::map<std::string, std::string> files;    // Key(path) -> contents
    std::map<std::string, std::string> environment;
    std::string repoPath = "C:/src/eo-verity";
    std::string realFolder; // paths under it are the disk's
    mutable std::vector<std::vector<std::string>> ran;

    std::optional<std::string> env(const std::string& name) const override
    {
        const auto it = environment.find(name);
        return it == environment.end() ? std::nullopt : std::optional<std::string>(it->second);
    }
    std::optional<std::string> which(const std::string& program) const override
    {
        return programs.count(program) != 0 ? std::optional<std::string>("/bin/" + program) : std::nullopt;
    }
    bool exists(const std::string& path) const override
    {
        if (Real(path)) {
            return std::filesystem::exists(path);
        }
        return files.count(Key(path)) != 0;
    }
    std::string read(const std::string& path) const override
    {
        if (Real(path)) {
            std::ifstream in(path, std::ios::binary);
            std::ostringstream text;
            text << in.rdbuf();
            return text.str();
        }
        return files.at(Key(path));
    }
    std::string output(const std::vector<std::string>& command) const override
    {
        ran.push_back(command);
        std::string name = Key(command.at(0));
        name = name.substr(name.rfind('/') + 1);
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0) {
            name.resize(name.size() - 4);
        }
        const auto it = programs.find(name);
        return it == programs.end() ? "" : it->second;
    }
    std::string repo() const override { return repoPath; }

private:
    bool Real(const std::string& path) const { return !realFolder.empty() && Key(path).rfind(Key(realFolder), 0) == 0; }
};

inline std::string Joined(std::initializer_list<std::string> parts)
{
    std::string out;
    for (const std::string& part : parts) {
        out += (out.empty() ? "" : std::string(1, kSep)) + part;
    }
    return out;
}

// Every tool present, at a version the build takes; `without` removes programs.
inline Machine FullMachine(const std::vector<std::string>& without = {})
{
    Machine m;
    m.programs = {{"cmake", "cmake version 3.30.0"},
                  {"ninja", "1.11.1"},
                  {"node", "v24.1.0"},
                  {"clang-cl", "clang version 21.1.0"},
                  {"g++", "g++ (GCC) 13.2.0"},
                  {"docker", "Docker version 29.0.1"},
                  {"clang", "clang version 23.1.5"},
                  {"clang++", "clang version 18.1.3"}};
    // what vcpkg and its ports run (checked on Linux and macOS)
    for (const char* tool : {"git", "curl", "zip", "unzip", "tar", "pkg-config", "make", "autoconf", "automake",
                             "libtoolize", "glibtoolize", "perl"}) {
        m.programs[tool] = "";
    }
    for (const std::string& gone : without) {
        m.programs.erase(gone);
    }
    const std::string llvm = "/tools/llvm";
    const std::string emsdk = "/tools/emsdk";
    m.files = {{Key(Joined({llvm, "bin", kWindows ? "clang.exe" : "clang"})), ""},
               {Key(Joined({emsdk, "upstream", "emscripten", "emscripten-version.txt"})), "\"7.0.1\""},
               {Key(Joined({"/tools/vcpkg", kWindows ? "vcpkg.exe" : "vcpkg"})), ""},
               {Key(Joined({m.repoPath, "tests", "e2e", "node_modules", "playwright-core"})), ""},
               {"/tools/chrome", ""},
               {"/tools/vcvars32.bat", ""}};
    m.environment = {{"VERITY_LLVM", llvm},
                     {"VERITY_EMSDK", emsdk},
                     {"VCPKG_ROOT", "/tools/vcpkg"},
                     {"VERITY_BROWSER", "/tools/chrome"},
                     {"VERITY_VCVARS", "/tools/vcvars32.bat"}};
    return m;
}

// The program the server presets need, which a machine without it lacks.
inline const char* ServerCompiler()
{
#if defined(__APPLE__)
    return "clang++";
#else
    return kWindows ? "clang-cl" : "g++";
#endif
}

} // namespace verity::doctor::test
