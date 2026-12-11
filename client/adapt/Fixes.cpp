// The clients' opt-in fixes (Fixes.h).
#include <vcl.h>
#pragma hdrstop

#include "Fixes.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
// clang-format off
// The page's setting (verity-loader.js: verity-site.json's "fixes", checked by verity-site.js): true only when the
// site set it to true.
EM_JS(int, VerityPageFix, (const char* name), {
    const fixes = Module.verityFixes;
    return fixes && fixes[UTF8ToString(name)] === true ? 1 : 0;
});
// clang-format on
#else
// A native build has no page: every fix is off unless a test sets it.
int VerityPageFix(const char*)
{
    return 0;
}
#endif

namespace {

constexpr std::size_t kFixCount = static_cast<std::size_t>(VerityFix::MapNameFull) + 1;

// The setting names, as verity-site.json has them.
constexpr std::array<const char*, kFixCount> kNames = {
    "npcBalloonQueue", "spellPopupGuard",       "discoverSpellTarget",   "fkeySpellFallback", "spellIconUntilCast",
    "systemTabWrap",   "warpClosesQuestDialog", "actionTimerCountsDate", "mapNameFull"};

std::array<std::optional<bool>, kFixCount>& Overrides()
{
    static std::array<std::optional<bool>, kFixCount> overrides;
    return overrides;
}

} // namespace

bool VerityFixOn(VerityFix fix)
{
    const auto index = static_cast<std::size_t>(fix);
    if (index >= kFixCount)
        return false;
    if (const std::optional<bool>& set = Overrides()[index])
        return *set;
    return VerityPageFix(kNames[index]) != 0;
}

void VeritySetFixForTest(VerityFix fix, bool on)
{
    const auto index = static_cast<std::size_t>(fix);
    if (index < kFixCount)
        Overrides()[index] = on;
}

void VerityOriginalFault(const char* what)
{
    throw Sysutils::EAccessViolation(System::AnsiString((std::string("Access violation: ") + what).c_str()));
}

void VerityOriginalSixthBalloonMove(System::AnsiString (&lines)[6], int (&styles)[6], int count)
{
    if (styles[0] != 0)
        VerityOriginalFault("an npc's balloon queue read one past its end");
    lines[5] = "";
    styles[5] = count;
}
