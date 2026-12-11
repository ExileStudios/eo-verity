EO Verity preset: the 0.3.29K client, extended

What is different from presets/0.3.29k: the client's fixes (our 0.3.29L and 0.3.29M builds, the spell icon a
player suggested, the system tab's wrap a player asked for, the quest dialog closed by a warp, and the client's action timer that
counts the date) are on in
verity-site.json, the server sends the other players' TP (show_others_tp = on), the server prints a console line
for each connection and session event (activity_log = on), a player or an npc that leaves the view is not left
drawn at its edge until F12 (view_edge_updates = on), the kill that levels a player up counts toward a quest's kill
step, which the original never counted (count_levelup_kills = on), a trade agree, add or remove that arrives
after the trade is over closes the trade window instead of the connection (drop_stale_trades = on), a player
idle since the day before can walk at once (action_timer_counts_date = on), and a new guild takes in every player
who agreed to it (guild_create_all_members = on).

The settings for a server and site that serve the 0.3.29K client with these changes. The full steps, including the
0.3.29K assets, are in the repository's README.md, section "Choosing a game version"; the fixes are in
docs/OPERATING.md, section "Site configuration".

What is here, and where each file goes:

  verity.ini.fragment   Server package. Add its lines to the server's config/verity.ini in place of any
                        [game] clients line and [v03] section there. It sets [game] clients = 0.3.29,
                        count_levelup_kills = on, drop_stale_trades = on, action_timer_counts_date = on and
                        guild_create_all_members = on,
                        [security] password_hash = argon2id, the [v03] keys, and [server] activity_log = on and
                        view_edge_updates = on (verity.ini has a [server] section already: set the keys there).
                        Keep the database and network settings that verity.ini already has.
  verity-site.json      Web package. client.version = 0.3.29k, and every fix in "fixes" set to true. Copy it
                        over site-0.3.29k/verity-site.json in the web package.
  setup.ini             Web package. The same as presets/0.3.29k's: copy it over
                        <site>/assets-0.3.29k/config/setup.ini, then set its Host= and Port= to your server.

The fixes in verity-site.json, each its own setting (true or false):

  npcBalloonQueue       an npc that speaks while its balloon shows no longer ends in a fault (0.3.29L)
  spellPopupGuard       a discover spell at an npc missing from the npc file shows no popup instead of a
                        fault (0.3.29L)
  discoverSpellTarget   discover spells take a target and show the npc's weakness (0.3.29L)
  fkeySpellFallback     F1 to F8 with an empty hotkey cast the spell in that column of the spell panel, Shift
                        with F1 to F8 the second row (0.3.29M)
  spellIconUntilCast    the armed-spell icon on the map stays until the spell is cast or dropped
  systemTabWrap         the chat's system tab wraps a line too long for the panel, as the other tabs do
  warpClosesQuestDialog a quest dialog open when a warp is accepted closes, so a later click on it no longer
                        drops the connection
  actionTimerCountsDate the client's action timer counts the date, so a page left open overnight can walk
                        the next day
  mapNameFull           a map's name of 17 to 24 characters shows whole, not cut to 23

The client shows its version as 0.3.29V and still reports 0.3.29 to the server.

How to apply it: as presets/0.3.29k's README.txt says, with this folder's files.
