// The console that replaces the VCL window (ADAPTATIONS.md A-CONSOLE). Lines typed on stdin run as commands on the
// event loop thread, so they see the server exactly as the window's code did.
//
//   status     connections, players online and peak, traffic (what the window's four panels showed), then the
//              listeners and the database backend in use
//   shutdown   what closing the window did: everyone is told, saved, and the server quits (also: quit, exit)
//   restart    the same, for a planned restart: WebSocket clients are told to resume (close code 4001) and
//              the process exits with 75 for its service manager to start it again (ADAPTATIONS.md A-RESUME)
//   help
#pragma once

#include <boost/asio/io_context.hpp>

#include <functional>
#include <string>
#include <thread>

namespace verity::app {

class Console {
public:
    using Describe = std::function<std::string()>;

    // `services` describes the listeners and the database for status (never the password).
    Console(boost::asio::io_context& io, std::function<void()> requestClose, Describe services,
            std::function<void()> requestRestart = {});
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Console(Console&&) = delete;
    Console& operator=(Console&&) = delete;
    ~Console();

    void start();
    void stop();

    // Runs one command line (on the loop thread); returns the reply.
    static std::string Run(const std::string& line, const std::function<void()>& requestClose,
                           const Describe& services = {}, const std::function<void()>& requestRestart = {});

private:
    void post(std::string line); // runs a typed line on the loop thread and prints its reply

    boost::asio::io_context& io_;
    std::function<void()> requestClose_;
    Describe services_;
    std::function<void()> requestRestart_;
    std::thread reader_;
#if !defined(_WIN32)
    int wake_[2] = {-1, -1}; // the pipe stop() writes to, to end the reader
#endif
};

} // namespace verity::app
