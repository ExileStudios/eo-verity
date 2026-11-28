// The host tools' main: a command's exit code, an error as one line, and the "exit N" every command ends with, so
// what it did needs no `echo $?` (docs/MIGRATING_FROM_EOSERV.md).
#pragma once

#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>

namespace verity::tools {

// A failure with its own exit code (8.6): a missing source is 5, a missing target 4.
class ExitError : public std::runtime_error {
public:
    ExitError(const std::string& what, int code) : std::runtime_error(what), code_(code) {}
    int code() const { return code_; }

private:
    int code_;
};

// Where "exit N" goes: nowhere (--version, whose output a script reads), stdout, or stderr when stdout carries a
// JSON report.
enum class ExitLine { None, Stdout, Stderr };

// Runs `run` and returns its exit code. An ExitError writes "<tool>: <what>" to `err` and gives its code; any other
// std::exception the same line and 1. Then, after flushing everything the command wrote on either stream, "exit N" on
// the stream `line` names.
int ToolMain(const char* tool, const std::function<int()>& run, ExitLine line, std::FILE* out = stdout,
             std::FILE* err = stderr);

} // namespace verity::tools
