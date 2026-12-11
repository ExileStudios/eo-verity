// The client's action timer counts the date (docs/client/ADAPTATIONS.md A044; the site's
// `fixes.actionTimerCountsDate`, Fixes.h). Both clients. The client-side counterpart of the server's A-ACTIONDATE.
//
// Client::CanAct, which every walk, swing, spell, turn, sit and instrument waits on, counts the time since the last
// action in hundredths of a second of the day, the date ignored, and takes a negative gap as the clock passing
// midnight only when the last action came after 20:50:00 (a tick over 7500000) [code: both trees' Packetcontrols.cpp
// Client::CanAct]. The tick is set only by the Client's constructor (9000000) and by an action, never by a new login.
// A page left open overnight, whose last action came before 20:50 the day before, refused every action the next day
// until the clock passed that time of day: arrow keys and clicks did nothing while chat still went (the author on
// eshost, Dec 8 2026). On: the gap counts the date of the last action, and a gap the client cannot read (a clock set
// back) counts as long enough. Off: the original's.
#pragma once

#include <compat/SysUtils.h>

// Client::CanAct, after the original's own gap: the gap to compare with its 44. Off, or with no action committed
// at `last_tick`, `elapsed` as the original has it. On: (now.Date - the last action's date) days plus now's tick
// minus `last_tick`, at most a day; a negative one (the clock set back) is a day.
int VerityActionElapsed(const Sysutils::TTimeStamp& now, int last_tick, int elapsed);

// Client::CanAct, when it approves an action at `now`; Client::CommitActionTime, when that action is sent and its
// tick becomes the last action's. The date is kept beside the tick, so the tick alone still says which action it
// belongs to.
void VerityActionApproved(const Sysutils::TTimeStamp& now);
void VerityActionCommitted();

// The tests: forgets the last action's date.
void VerityResetActionDateForTest();
