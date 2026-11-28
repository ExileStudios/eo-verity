// fprintf and fclose as the BCB5 RTL ran them on a null stream. The ported units never check what fopen returns
// (`fp = fopen(".\\logs\\chat01.log", "a"); fprintf(fp, ...); fclose(fp);`), so a log that cannot be opened (a
// missing or read-only folder, a file another program holds) hands them a null FILE*.
//
// BCB5 (RTL source, SOURCE/IO/FPRINTF.C, STREAMS.C, FCLOSE.C): fprintf locks the stream first, and
// `_lock_stream(NULL)` indexes the stream lock table by `NULL - _streams`, an access violation that the VCL turned
// into EAccessViolation for the unit's catch or Application->HandleException; fclose checks
// `fp == NULL` and returns EOF. The C runtimes of today do neither: the MSVC CRT ends the process through its invalid
// parameter handler, glibc faults. The legacy prelude routes the units' calls here (ADAPTATIONS.md A-STDIO).
#pragma once

#include <cstdio>

namespace compat {

// fprintf; a null stream raises Sysutils::EAccessViolation, as BCB5's fault did.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
int LegacyFprintf(std::FILE* stream, const char* format, ...);

// fclose; a null stream returns EOF, as BCB5's did.
int LegacyFclose(std::FILE* stream);

} // namespace compat
