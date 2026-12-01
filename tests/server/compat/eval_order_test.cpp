// SEMANTICS.md S-EVAL: the expressions of the game units whose evaluation order or arithmetic the compilers flag, each
// with what BCB5 (bcc32 5.5 RTM and 5.5.1 UP1) emitted for it and proof that the C++20 build computes the same.
//
// A constant evaluation must reject undefined behaviour ([expr.const]), so a static_assert over the exact expression
// proves, on every compiler that builds this file, that it is defined and what it yields.
#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <type_traits>

namespace {

struct Attacker {
    int x;
    int y;
};

// Packets.cpp (the attack and the PK hit): `int target_x = target_x = attacker->x;` and, later in the same function,
// `target_x = target_x = attacker->x;`. gcc's -Wsequence-point flags both. bcc32 emits two stores of attacker->x into
// the variable (mov [ebp-4],edx twice), so under BCB5 both forms leave attacker->x.
//
// - The assignment form is defined since C++17 (the inner assignment's side effect is sequenced before its value is
//   used): its text is kept, and targetAssign below is a constant expression on every compiler.
// - The initialiser form assigns to target_x before its lifetime begins ([basic.life]), which is undefined: clang
//   refuses it in a constant evaluation ("not an integral constant expression"). A-EVAL-1 writes it as
//   `int target_x = attacker->x;`, the value both of bcc32's stores wrote. targetInit is that hunk's text.
// The warnings these expressions draw are the point of the test; they are silenced for the copies only.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsequence-point"
#pragma GCC diagnostic ignored "-Wtype-limits"
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsequenced"
#pragma clang diagnostic ignored "-Wuninitialized"
#pragma clang diagnostic ignored "-Wtautological-constant-out-of-range-compare"
#endif

constexpr int targetInit(const Attacker& attacker)
{
    int target_x = attacker.x; // A-EVAL-1
    return target_x;
}

constexpr int targetAssign(const Attacker& attacker)
{
    int target_y = 0;
    target_y = target_y = attacker.y; // NOLINT: the unit's text, kept as written
    return target_y;
}

static_assert(targetInit(Attacker{7, 9}) == 7);
static_assert(targetInit(Attacker{-3, 0}) == -3);
static_assert(targetAssign(Attacker{7, 9}) == 9);
static_assert(targetAssign(Attacker{0, INT_MIN}) == INT_MIN);

// Packets.cpp (the bank deposit): `if (player->money_bank > 100000000000)` with `int money_bank`. The literal does
// not fit 32 bits; bcc32 makes it __int64 and compares the sign-extended int with it as 64-bit integers (cdq; cmp
// edx,23; cmp eax,1215752192 - 23 * 2^32 + 1215752192 = 100000000000), not through the x87. No int exceeds it, so the
// test is always false. Standard C++ gives the literal a 64-bit type (long or long long) and converts the int to it:
// the same integer comparison, always false.
// NOLINTNEXTLINE(bugprone-sizeof-expression): the size of the literal's own type is what is checked
static_assert(sizeof(100000000000) == 8 && std::is_integral_v<decltype(100000000000)> &&
              std::is_signed_v<decltype(100000000000)>);

constexpr bool overBankLimit(int money_bank)
{
    return money_bank > 100000000000; // the unit's text
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#elif defined(__clang__)
#pragma clang diagnostic pop
#endif

static_assert(!overBankLimit(INT_MAX));
static_assert(!overBankLimit(INT_MIN));
static_assert(!overBankLimit(0));
static_assert(!overBankLimit(1215752193)); // above the low word of the literal: the high word decides

} // namespace

TEST(EvalOrder, ChainedAssignmentStoresTheOneValue)
{
    volatile int x = 41; // run time too, not only constant evaluation
    const Attacker a{x, x + 1};
    EXPECT_EQ(targetInit(a), 41);
    EXPECT_EQ(targetAssign(a), 42);
}

TEST(EvalOrder, BankLimitIsNeverExceededByAnInt)
{
    for (std::int64_t v = INT_MIN; v <= INT_MAX; v += 65521) {
        ASSERT_FALSE(overBankLimit(static_cast<int>(v))) << v;
    }
    EXPECT_FALSE(overBankLimit(INT_MAX));
}
