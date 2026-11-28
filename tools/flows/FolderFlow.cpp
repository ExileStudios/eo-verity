#include "FolderFlow.h"

#include "Flow.h"
#include "Server.h"

#include <set>

namespace verity::flows::folder {

namespace fs = std::filesystem;

namespace {

// `from` copied to `to`, without anything named data, logs or cache, at any depth.
void CopyWithout(const fs::path& from, const fs::path& to)
{
    CopyFolder(from, to, [](const std::string& name) { return name == "data" || name == "logs" || name == "cache"; });
}

void WithoutFolders(const fs::path& exe, const fs::path& dbtool, const fs::path& given, Checks& check)
{
    const fs::path tmp = TemporaryFolder("verity_folder_");
    Finally(
        [&] {
            const fs::path root = tmp / "root";
            CopyWithout(given, root);
            check(!fs::exists(root / "logs") && !fs::exists(root / "data") && !fs::exists(root / "cache"),
                  "the copy has no data, logs or cache folder");
            const fs::path db = root / "data" / "folder.sqlite";
            const ToolRun tool = RunTool({Utf8(dbtool), "init", Utf8(db)});
            std::string err = tool.err;
            while (!err.empty() && (err.back() == '\n' || err.back() == ' ')) {
                err.pop_back();
            }
            check(tool.code == 0 && fs::is_regular_file(db), "verity-dbtool init makes data/ and the database in it (" +
                                                                 std::to_string(tool.code) + ": " + err + ")");
            std::set<int> taken;
            const int tcp = FreePort(taken);
            const int ws = FreePort(taken);
            Server server(exe, root,
                          {{"VERITY_NETWORK_TCP_BIND", "127.0.0.1"},
                           {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
                           {"VERITY_NETWORK_TCP_PORT", std::to_string(tcp)},
                           {"VERITY_NETWORK_WS_PORT", std::to_string(ws)},
                           {"VERITY_DATABASE_SQLITE_PATH", "data/folder.sqlite"}});
            int code = -1;
            Finally(
                [&] {
                    const bool listening = server.WaitForListening();
                    const auto& log = server.log();
                    std::string last;
                    for (std::size_t i = log.size() > 3 ? log.size() - 3 : 0; i < log.size(); ++i) {
                        last += (last.empty() ? "" : " | ") + log[i];
                    }
                    check(listening, "the server starts and listens (" + last + ")");
                    check(fs::is_regular_file(root / "logs" / "boot.log"),
                          "it made logs/ and wrote logs/boot.log there");
                    check(fs::is_directory(root / "cache"), "it made cache/");
                    Sleep(Seconds(3.0)); // the kill counts are written every second or two
                },
                [&] { code = server.Stop(); });
            check(code == 0, "it stops with code 0 (" + std::to_string(code) + ")");
            std::vector<std::string> errors;
            for (const std::string& line : server.log()) {
                if (line.find("Cannot create file") != std::string::npos && errors.size() < 2) {
                    errors.push_back(line);
                }
            }
            std::string shown;
            for (const std::string& line : errors) {
                shown += (shown.empty() ? "" : " | ") + line;
            }
            check(errors.empty(), "no write to cache/ failed (" + shown + ")");
            check(fs::is_regular_file(root / "cache" / "kills.chk"), "the kill counts were written to cache/kills.chk");
        },
        [&] { Remove(tmp); });
}

} // namespace

int FolderFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow folder --exe EXE --dbtool DBTOOL --root ROOT");
        return 0;
    }
    Checks check;
    WithoutFolders(a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root"), check);
    const std::size_t failed = check.failures().size();
    Checks::Line("folder flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

} // namespace verity::flows::folder
