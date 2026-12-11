// The clients' opt-in fixes (docs/client/ADAPTATIONS.md, "The 0.3.29K tree"): what our 0.3.29L and 0.3.29M builds
// fixed, and changes players asked for, each its own setting; all are 0.3.29K's but systemTabWrap,
// warpClosesQuestDialog, actionTimerCountsDate and mapNameFull, which both clients have. The site turns them on in
// verity-site.json's "fixes" section (verity-site.js; the page hands them over as Module.verityFixes before the game
// starts). Every fix is off unless the site turns it on: off runs the original's path, and where that path was a fault
// in the original, off raises the fault the original's runtime raised (Sysutils::EAccessViolation) at the same point,
// with the game's state as the original left it there.
#pragma once

#include <compat/AnsiString.h>

enum class VerityFix {
    // npcBalloonQueue: an npc's balloon queue moves the five lines behind the shown one up, not six (A030).
    NpcBalloonQueue,
    // spellPopupGuard: a discover spell aimed at an npc missing from the npc file shows no popup (A031).
    SpellPopupGuard,
    // discoverSpellTarget: a discover spell takes a target like any other (A032).
    DiscoverSpellTarget,
    // fkeySpellFallback: F1 to F8 with an empty hotkey use the spell in that column of the spell panel (A033).
    FkeySpellFallback,
    // spellIconUntilCast: the map's armed-spell icon stays until the spell is sent or dropped (A034).
    SpellIconUntilCast,
    // systemTabWrap: the chat's system tab wraps a long line as the other tabs do (A042, ChatWrap.h). Both clients.
    SystemTabWrap,
    // warpClosesQuestDialog: a quest dialog open when a warp is accepted closes (A043, QuestWarp.h). Both clients.
    WarpClosesQuestDialog,
    // actionTimerCountsDate: the action timer counts the date, so a page left open overnight can act (A044,
    // ActionDate.h). Both clients.
    ActionTimerCountsDate,
    // mapNameFull: a map's name is read from all 24 bytes of its file's name field, not the first 16 (0.0.28) or 23
    // (0.3.29K) (A045, MapName.h). Both clients.
    MapNameFull,
};

// Whether the fix is on: the test override if one is set, else the page's setting, else off.
bool VerityFixOn(VerityFix fix);

// The tests: sets the fix on or off for the rest of the run, over the page's setting.
void VeritySetFixForTest(VerityFix fix, bool on);

// The fault the original's runtime raised where off reproduces one: an EAccessViolation with this text.
[[noreturn]] void VerityOriginalFault(const char* what);

// npcBalloonQueue off (Npc::ShowNextBalloon, A030): the original's sixth move of an npc's six-line balloon queue,
// lines[5] = lines[6] and styles[5] = styles[6], without reading past either array. In the original's memory
// lines[6] was styles[0] (a 4-byte AnsiString pointer) and styles[6] the count, so the move assigned styles[0] as a
// string: 0 is the empty string, and any other value (the npc colour, 4 by default, or whatever the slot held) was
// no string's address, and the assignment's read of its reference count faulted. `count` is the count before the
// shown line is taken off. The fault leaves the queue as the original's left it: five lines and styles moved, line
// and style 5 as they were, the count not yet lowered.
void VerityOriginalSixthBalloonMove(System::AnsiString (&lines)[6], int (&styles)[6], int count);

struct NpcValue;
// 0.3.29K's discover spell at an npc (Mouser::HandleMouseDown, A031): shows the npc's weakness popup and returns
// true. With no record (an npc id the npc file lacks) it returns false and shows none when spellPopupGuard is on;
// off, it raises the original's fault: the original read the record's fields through the null pointer, an access
// violation that left the click there (no chant, no cast, the spell still waiting for its target).
bool VerityShowWeaknessPopup(NpcValue* npc);
