// Exhaustive: for every uint32, compat::X87MultiplyToDouble equals the real x87 product stored to a double, and the
// truncated quotient equals value / 253. Built with i686 MinGW gcc (80-bit long double on the x87).
// Not part of the CMake build. Build and run by hand: g++ (i686 MinGW) -std=c++17 -O2 -Icompat/core/include
//     tests/server/compat/x87_proof.cpp -o x87_proof.exe; expected output: 0 mismatches on all three lines.
#include <compat/X87.h>

#include <cfloat>
#include <cstdio>
#include <cstring>

static_assert(LDBL_MANT_DIG == 64, "needs an x87 80-bit long double");

int main()
{
    unsigned short cw = 0;
    __asm__ volatile("fnstcw %0" : "=m"(cw));
    std::printf("x87 control word %04X (precision bits %u; 3 = 64-bit, as BCB5's 1332)\n", cw, (cw >> 8) & 3U);
    // The literal's bits as this compiler rounds it.
    const long double lit = 0.00395256916996047430813L;
    unsigned char raw[16] = {};
    std::memcpy(raw, &lit, 10);
    unsigned long long sig = 0;
    std::memcpy(&sig, raw, 8);
    std::printf("literal significand %llX (expected 81848DA8FAF0D277)\n", sig);

    unsigned long long productMismatch = 0, quotientMismatch = 0, emulatedQuotientMismatch = 0;
    unsigned long long firstProduct = 0, firstQuotient = 0;
    for (unsigned long long v = 0; v <= 0xFFFFFFFFULL; ++v) {
        const unsigned value = static_cast<unsigned>(v);
        volatile double hw = value * lit; // FMUL at extended precision, FSTP qword
        const double em = compat::X87MultiplyToDouble(value, compat::kEoNumberBaseInverse);
        const double hwd = hw;
        if (std::memcmp(&hwd, &em, sizeof em) != 0) {
            if (productMismatch++ == 0)
                firstProduct = v;
        }
        const unsigned q = static_cast<unsigned>(hwd);
        if (q != value / 253U) {
            if (quotientMismatch++ == 0)
                firstQuotient = v;
        }
        if (static_cast<unsigned>(em) != value / 253U)
            ++emulatedQuotientMismatch;
    }
    std::printf("product mismatches (emulation vs x87): %llu first %llu\n", productMismatch, firstProduct);
    std::printf("quotient mismatches (x87 vs value/253): %llu first %llu\n", quotientMismatch, firstQuotient);
    std::printf("quotient mismatches (emulation vs value/253): %llu\n", emulatedQuotientMismatch);
    return productMismatch == 0 ? 0 : 1;
}
