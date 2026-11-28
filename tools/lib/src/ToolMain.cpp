#include "verity/tools/ToolMain.h"

#include <exception>
#include <iostream>

namespace verity::tools {

int ToolMain(const char* tool, const std::function<int()>& run, ExitLine line, std::FILE* out, std::FILE* err)
{
    int code = 1;
    try {
        code = run();
    } catch (const ExitError& e) {
        std::fprintf(err, "%s: %s\n", tool, e.what());
        code = e.code();
    } catch (const std::exception& e) {
        std::fprintf(err, "%s: %s\n", tool, e.what());
        code = 1;
    }
    if (line != ExitLine::None) {
        // after everything else the command wrote, on either stream
        std::cout.flush();
        std::cerr.flush();
        std::fflush(out);
        std::fflush(err);
        std::FILE* stream = line == ExitLine::Stdout ? out : err;
        std::fprintf(stream, "exit %d\n", code);
        std::fflush(stream);
    }
    return code;
}

} // namespace verity::tools
