// verity-clientdev eval-order: the evaluation-order audit of client/game (docs/client/SEMANTICS.md #27; the
// server's method, S-EVAL).
//
// BCB5 evaluates call arguments right to left and binary operands left to right, and predates C++17's sequencing of
// `=`, `<<`, `[]` and member calls. The native build (clang-cl, MS ABI) evaluates arguments right to left, the wasm
// build left to right. An expression whose result depends on that order is found three ways:
//
//   clang   clang-cl -fsyntax-only -Wunsequenced over every unit, under C++20 and under C++14 rules
//   gcc     g++ -fsyntax-only -Wsequence-point -Winit-self, under C++20 and with -fstrong-eval-order=none
//   query   clang-query: a call, operator or overloaded operator with two operands that each hold an order-dependent
//           effect (random/rand, ++/--, an assignment, a call to a non-const member that is not a pure getter)
//
// Each stage first runs on a probe with known cases and fails if it does not report them. A finding not in the
// reviewed list (reviewed, order-independent sites) fails the audit.
//
// It needs the native build (build/client-native-debug, for its compile commands); gcc from VERITY_GXX (default
// C:/SysGCC/mingw32/bin/g++.exe; that stage is skipped with a note when it is missing). One compiler at a time, at the
// lowest priority.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::clientdev::evalorder {

// The clang-query script the query stage runs.
std::string QueryText(int maxArguments = 8);

// The command: eval-order [--only clang,gcc,query], run from the repository's root. 1 when a finding is not reviewed.
int Command(const std::vector<std::string>& args, const std::filesystem::path& repo);

} // namespace verity::clientdev::evalorder
