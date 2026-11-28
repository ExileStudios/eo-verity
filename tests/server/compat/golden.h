// Values measured on the real C++Builder 5 RTM runtime (tests/server/golden/bcb5_rtl_golden.cpp).
#pragma once

#include <string>

namespace verity::test {

// The value printed for `key`, with its %XX escapes decoded. Fails the current test when the key is missing.
std::string Golden(const std::string& key);

} // namespace verity::test
