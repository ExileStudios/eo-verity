// SEMANTICS.md #4: the client's number encoders (Client::EncodeNumber in Packetcontrols.cpp and
// PacketProcessor::EncodeNumber in Packetproces.cpp) take each quotient as `double q = remaining / 253.0;
// quotient = q;`. Unlike the server's `value * EO_NUMBER_BASE_INVERSE` (a long double literal, A-LDBL) this is a
// division, so it does not depend on the x87's 80-bit width: for an integer r < 2^32 that 253 does not divide,
// r / 253 lies at least 1/253 below the next integer, far more than any rounding to 64 or 53 significant bits can
// move it, so truncation gives r / 253 on the x87 (extended, then double) and in IEEE double alike.
//
// The test checks the cases where a wrong rounding would show, every multiple of 253 and the value just below it,
// across the whole unsigned range, with the expression exactly as the units write it.
#include <doctest/doctest.h>

#include <cstdint>

namespace {

unsigned Quotient(unsigned remaining)
{
    const double quotient_real = remaining / 253.0;
    return static_cast<unsigned>(quotient_real);
}

} // namespace

TEST_CASE("The encoders' double quotient equals integer division by 253 for every unsigned value")
{
    std::uint64_t wrong = 0;
    constexpr std::uint64_t kLimit = 0x100000000ULL;
    for (std::uint64_t multiple = 0; multiple < kLimit; multiple += 253) {
        const auto at = static_cast<unsigned>(multiple);
        if (Quotient(at) != at / 253)
            ++wrong;
        if (at != 0 && Quotient(at - 1) != (at - 1) / 253)
            ++wrong;
    }
    CHECK(Quotient(0xFFFFFFFFU) == 0xFFFFFFFFU / 253);
    CHECK(Quotient(253) == 1);
    CHECK(Quotient(64009) == 253);
    CHECK(wrong == 0);
}
