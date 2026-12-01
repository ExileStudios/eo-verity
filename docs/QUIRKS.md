# Original quirks kept

The 0.0.28 server and client had bugs that players could run into. EO Verity keeps them as they were: the port
changes behaviour only where [docs/server/ADAPTATIONS.md](server/ADAPTATIONS.md) and
[docs/client/ADAPTATIONS.md](client/ADAPTATIONS.md) say so, and a fix would be a separate, opt-in change for the
author to approve. Each quirk below is listed with the code that has it and where it is shown or tested.

## Server

| quirk | where | reference |
|---|---|---|
| Creating a guild adds only the first player who accepted the invite; the others stay without a guild | `Packets.cpp`, the guild handler (`AC_NEW`: only the player whose `guild_inviter_id` is the creator's own id goes on) | FEATURES.md row 38 (creation needs 10 guildless players on the map, beyond the two-player harness) |
| The chat log keeps a message's bytes as the client sent them. A whisper's line (`[PRV]`) ends with the whole request, not the message: the target's name, the packet's 0xFF break byte, then the text. In the original, a newline byte in any logged message (a whisper, party, guild, global or admin message) also started a line of its own, so a client that built its own packet could add a line that looked like the server's to `logs/chatNN.log`; EO Verity closes that as a security fix (each control character is logged as `\xNN`) and keeps the rest, the 0xFF among it | `Packets.cpp`, the `OP_CHAT` handlers (`"[PRV] [" ... "] " + data`, and `+ data` in `[GRP]`, `[GUI]`, `[GLB]`, `[ADM]` and `[GLB2]`); `mySQLdb::NormalizePlayerText` deletes no control characters; `Server_AppendChatLog` writes the line with `fprintf`. All three read as the archived original's `Packets.cpp` does (the whisper's log line at its line 1196) | the newline: server ADAPTATIONS A-LOGTEXT; world_tests `WorldLogText.AChatMessageWithANewlineIsOneLineOfTheChatLog` (the whisper's line, its 0xFF kept) |
| A ban on one address covers its whole /24 | `Banned.cpp` (`AddBan`, `IsBanned`) | no test of its own yet |
| The bank deposit's limit is a balance over 100000000000, which the 32-bit balance can never hold, so the check never refuses a deposit, even one that takes the balance past 2^31 | `Packets.cpp`, the bank deposit (`OP_BANK AC_ADD`) | server ADAPTATIONS A-WARN-1 (the comparison kept as written) |
| A login with the account name in another case works: the account lookup compares names without case (MySQL's case-insensitive collation) | `Packets.cpp`, the login (`WHERE account = '...'`); `MYSQL_CI` on SQLite | [docs/server/SCHEMA.md](server/SCHEMA.md) (the `MYSQL_CI` collation) |
| A query that repeats one of the same player and kind still queued, or run within about 25 ms, is dropped | `Mysqltask.cpp`, `mySQLbuffer::EnqueueTask` | [docs/server/SEMANTICS.md](server/SEMANTICS.md) S-DBDEDUPE |
| The item file's last record reads as type 0 (static), whatever type it was given: that item can't be equipped, and no other use that goes by an item's type works for it. Kept because the port is faithful to the original | `Itemvalues.cpp`, `ItemValues::GetType` (it answers only while `GetCount() > item_id`) | world_tests `WorldQuirks.TheItemFilesLastRecordReadsAsTypeZero`; the other world tests end their item lists with a filler record (`v03_items_test.cpp`, `v03_player_test.cpp`, `v03_shop_test.cpp`) |
| A quest rule whose `goto` names no state (the shipped quest 17 has one, `goto Reset`) jumps to the first state. Nothing sets its target index, so the index keeps the value its allocation gave it. In EO Verity every allocation starts zeroed, so the index reads 0: firing the rule begins the first state again, as any `goto` does (its counters start over and its actions run) | `Questengine.cpp`, `LoadQuest` (`new QuestRule(rule_type)`; the goto pass sets `goto_state_index` only on a name match); `Queststate.cpp` (`QuestRule`'s constructor sets only `rule` and `args`); `src/app/ZeroedHeap.cpp` (the global `operator new` uses `calloc`); `Packets.cpp`, `Player_EvaluateQuestRules` and `Player_ApplyQuestActions` | [docs/server/SEMANTICS.md](server/SEMANTICS.md) S-UNINIT (members); game_tests `ZeroedHeap.*`. `verity-worldtool verify` reports such a rule in any quest the import wrote; the import never writes one |

## Client

| quirk | where | reference |
|---|---|---|
| After a skill is learned, typing stays off until a message box closes: the Forget box opened next takes no letters | `Packetproces.cpp`, the skill master's `AC_GET` reply sets `caret_enabled = false`; only closing a box sets it back | `tests/e2e/flows/learn.steps` (the Forget box is opened, cancelled and opened again before the name is typed); FEATURES.md row 46 |
| Removing a guild member who is not in the guild (or has left it) says "NAME is a leader of the guild!": the client shows the leader's text (dialog text 95) for the server's not-a-member reply (20), and dialog text 94 for its leader reply (21) | `Packetproces.cpp`, the guild `AC_RESULT` branches for replies 20 and 21; the server's `Packets.cpp`, the guild kick (`AC_REMOVE`) | `tests/e2e/flows/guild-a.steps` (b has left; screenshot `removed`); FEATURES.md row 38 |
