#include "app/Console.h"
#include "app/TestHooks.h"

#include <ScktComp.hpp>

#include "MainForm.h"
#include "Mysqlcontrols.h"
#include "Packets.h"
#include "Players.h"

#include <boost/asio/post.hpp>

#include <cctype>
#include <cstdio>
#include <iostream>
#include <string>

#if !defined(_WIN32)
#include <cerrno>

#include <poll.h>
#include <unistd.h>
#endif

namespace verity::app {

namespace {

std::string trimLower(const std::string& s)
{
    std::string out;
    for (const char c : s) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return out;
}

} // namespace

Console::Console(boost::asio::io_context& io, std::function<void()> requestClose, Describe services,
                 std::function<void()> requestRestart)
    : io_(io), requestClose_(std::move(requestClose)), services_(std::move(services)),
      requestRestart_(std::move(requestRestart))
{
}

Console::~Console()
{
    stop();
}

std::string Console::Run(const std::string& line, const std::function<void()>& requestClose, const Describe& services,
                         const std::function<void()>& requestRestart)
{
    const std::string command = trimLower(line);
    if (command.empty()) {
        return "";
    }
#if defined(VERITY_TEST_HOOKS)
    // the test commands take an argument after a space: only the ends are trimmed
    const auto first = line.find_first_not_of(" \t\r\n");
    const auto last = line.find_last_not_of(" \t\r\n");
    if (auto reply = test::Run(line.substr(first, last - first + 1))) {
        return *reply;
    }
#endif
    if (command == "help") {
        return "commands: status, shutdown (quit, exit), restart, help";
    }
    if (command == "status") {
        const std::string serviceLine = services ? "\n" + services() : std::string();
        if (GUI == nullptr || GUI->players == nullptr) {
            return "starting" + serviceLine;
        }
        // The window's panels: connections / players, db buffer, sent, received.
        return std::to_string(GUI->server->Socket->ActiveConnections) + " con / " +
               std::to_string(GUI->players->GetOnlineCount()) + " players (peak " +
               std::to_string(GUI->players->GetPeakOnline()) + "), " +
               std::to_string(GUI->mysql_controls->Db_GetQueuedQueryCount()) + " sql, sent " +
               GUI->server_ctrl->Server_FormatSentTraffic().str() + ", received " +
               GUI->server_ctrl->Server_FormatReceivedTraffic().str() + serviceLine;
    }
    if (command == "shutdown" || command == "quit" || command == "exit") {
        requestClose();
        return "shutting down: players are saved, then the server stops";
    }
    if (command == "restart" && requestRestart) {
        requestRestart();
        return "restarting: players are saved, then the server stops for its service manager to start it again";
    }
    return "unknown command '" + command + "' (help lists them)";
}

void Console::post(std::string line)
{
    boost::asio::post(io_, [this, line = std::move(line)] {
        const std::string reply = Run(line, requestClose_, services_, requestRestart_);
        if (!reply.empty()) {
            std::printf("%s\n", reply.c_str());
            std::fflush(stdout);
        }
    });
}

#if defined(_WIN32)

void Console::start()
{
    reader_ = std::thread([this] {
        std::string line;
        while (std::getline(std::cin, line)) {
            post(line);
        }
    });
}

// The reader may be blocked in getline; the process is ending, so it is left to finish with it.
void Console::stop()
{
    if (reader_.joinable()) {
        reader_.detach();
    }
}

#else

// ADAPTATIONS.md A-CONSOLE: the lines are read with poll() and read() on descriptor 0, not through std::cin. glibc's
// stdin stream keeps its lock while a read blocks, and exit() takes every stream's lock to flush it, so a reader
// left blocked in getline (stdin a terminal or a pipe that stays open) kept the process from ever exiting after a
// shutdown or restart. stop() wakes the reader through its own pipe and joins it.
void Console::start()
{
    if (::pipe(wake_) != 0) {
        wake_[0] = wake_[1] = -1;
    }
    reader_ = std::thread([this] {
        std::string pending;
        char buffer[4096];
        for (;;) {
            pollfd fds[2] = {{STDIN_FILENO, POLLIN, 0}, {wake_[0], POLLIN, 0}};
            const int ready = ::poll(fds, wake_[0] >= 0 ? 2 : 1, -1);
            if (ready < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (wake_[0] >= 0 && fds[1].revents != 0) {
                break;
            }
            if (fds[0].revents == 0) {
                continue;
            }
            const ssize_t n = ::read(STDIN_FILENO, buffer, sizeof buffer);
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                // end of input: a last line without its newline still runs, as getline gave it
                if (!pending.empty()) {
                    post(std::move(pending));
                }
                break;
            }
            pending.append(buffer, static_cast<std::size_t>(n));
            for (std::size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
                post(pending.substr(0, end));
                pending.erase(0, end + 1);
            }
        }
    });
}

void Console::stop()
{
    if (reader_.joinable()) {
        if (wake_[1] >= 0) {
            const char byte = 0;
            [[maybe_unused]] const ssize_t written = ::write(wake_[1], &byte, 1);
            reader_.join();
        } else {
            reader_.detach();
        }
    }
    for (int& fd : wake_) {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
}

#endif

} // namespace verity::app
