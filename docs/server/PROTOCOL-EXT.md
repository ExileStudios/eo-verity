# Protocol extensions

Everything here but the last section travels on the WebSocket listener only. The
TCP listener, and a WebSocket client that never sends a text frame, see exactly the original protocol. The last
section, [The others' TP (0.3.29K, family 200)](#the-others-tp-0329k-family-200), is a game packet that is sent
only when the operator turns it on.

## Framing

- **Binary frames** carry the original EO bytes, unchanged: one frame per original packet send (ADAPTATIONS.md A-WS).
- **Text frames** carry the extension messages. The original protocol never uses them, so the two can never be
  confused.

Each text frame is one message, a single line of ASCII:

    <verb> key=value key=value ...

- The verb and the keys are lower case.
- Values contain only `A-Z a-z 0-9 _ . , : -`, so there is no quoting.
- Fields are separated by single spaces, and their order does not matter.
- A receiver ignores keys it does not know.
- A server that gets an unknown verb or a malformed line answers `error reason=bad_message` and ignores it.

Numbers are decimal. A list is comma separated (`map=5,1234,567,8910`).

## Version: hello

The client opts in with `hello`. It must be its first text frame, sent before or after the first binary frame.

    client:  hello ext=1 client=<client build id>
    server:  hello ext=1 compat=<compatibility id> resume=on window=30

- `ext` is the extension version; this document is version 1.
- `compat` is the server's protocol compatibility id (now `verity-0.0.28-r1`). It changes only when what a resumed
  client may assume changes.
- `resume` is `on` or `off` (`[network] resume`). `window` is `[network] resume_window_s`.

A client that never sends `hello` gets no extension messages at all.

## Seamless reconnect (resume)

The goal: a short server restart, or a dropped connection, does not send a WebSocket player back to the login screen.
The client reconnects and continues in game. A resume happens only when nothing the client has loaded could be stale.
In every other case the client falls back to the original behaviour: the lost-connection box, then a normal login,
whose original file-update flow fetches new pubs and maps.

### The token

When a client that said `hello` (with `resume=on`) enters the game (WELCOME MSG answered), the server sends:

    server:  token value=<43 characters, base64url of 32 random bytes> window=30

The server stores only the token's SHA-256, with the account, the character and an expiry
(`endl_resume_tokens`, docs/server/SCHEMA.md).

- **While the connection is in the game**, the token does not expire.
- **When the connection ends** (a drop, a planned restart, or a crash: at the next start), the token stays valid for
  `window` seconds.
- **It is replaced on every resume.** The new token arrives when the resumed connection enters the game. The old one
  is deleted then, and not before: a resume that fails half way (a full server, say) can be tried again with the same
  token while the window lasts.
- **It is deleted** on:
  - `logout` from the client;
  - a password change on the account;
  - `[network] resume = off` at start-up.

  A ban needs no deletion: the resumed login runs the original ban checks and refuses.

Before closing on purpose (the player quits), the client sends:

    client:  logout

### The resume handshake

On a new WebSocket connection, before any binary frame, the client sends:

    client:  hello ext=1 client=<build id>
    client:  resume token=<token> compat=<compat id it was given>
             item=<rid0>,<rid1>,<records> npc=<rid0>,<rid1>,<records>
             spell=<rid0>,<rid1>,<records> class=<rid0>,<rid1>,<records>
             map=<map id>,<checksum high>,<checksum low>,<file size>

The resume message is one line; it is wrapped here for reading. The values are exactly the ones the original's
WELCOME REQUEST reply gave the client for what it has loaded: the map, then the item, npc, spell and class files, in
that reply's order. These are the same values the original file-update flow compares.

The server answers with one of:

    server:  resume-result ok account=<account name> character=<character id>
    server:  resume-result refused reason=<reason>

| reason | when |
|---|---|
| `disabled` | `[network] resume = off` |
| `invalid` | an unknown token: never issued, already replaced, or deleted |
| `expired` | the window has passed |
| `in_use` | another connection is resuming with this token right now |
| `compat` | `compat` is not the server's compatibility id |
| `content_changed` | any of the four pub triples differs from the server's, or `map` is not the character's saved map with that map's checksum and size |
| `bad_message` | a field is missing or malformed, or this connection has already resumed |
| `unavailable` | the server could not read its token table (a database error, which it logs) |
| `shutting_down` | the server has begun a restart, stop or shutdown; the token is not touched, so resume again on the next process |

After `refused`, the token is unchanged (except `expired`, which deletes it). The connection stays open as a plain
connection: the client closes it and falls back.

### After `ok`: the original login, unchanged

The client then logs in over binary frames exactly as the original client does:

1. INIT;
2. CONNECTION ACCEPT;
3. LOGIN REQUEST with the account name and an **empty password**;
4. WELCOME REQUEST with the character id;
5. WELCOME MSG.

The server runs the original handlers for each of these, with every original check:
- the IP and hardware-id bans;
- the access lock and the login-queue threshold (`Busy`);
- the account's `banned` flag;
- an account already online (`LoggedIn`);
- the player limit (`ServerBusy`).

The only difference is the password. On this connection, for the account the token belongs to, LOGIN REQUEST is
accepted without one (ADAPTATIONS.md A-RESUME). Everything the server sends is what a normal login sends, the welcome
packets included. The client applies the login replies silently and the WELCOME MSG reply as a fresh view of the
world. If any step gets a refusal (`Busy`, `LoggedIn`, `Banned`, ...), the client falls back. On `Busy` it may first
retry the whole resume on a new connection while the window lasts.

The grant is narrow:
- it covers exactly one LOGIN REQUEST on that connection, and that request uses it up whether it succeeds or fails;
- only for the account the token belongs to;
- only within 10 seconds of `resume-result ok`.

An empty password in any other case (no resume, another account, a second LOGIN, a late one) fails exactly as it
does in the original (`WrongUserPassword`).

### Planned restarts

The console `restart` command, SIGTERM and a service stop all run the original's shutdown path, which saves every
player. Its first step closes the listeners, so no connection is accepted while it saves; a WebSocket handshake
already under way is closed with the code below, and a resume on a connection that is still open is refused with
`shutting_down`. The server then closes each WebSocket with:
- close code **4001**, reason `restarting`, when the server is coming back (the client should resume);
- close code **1001**, reason `shutdown`, for the console's `shutdown` (the client shows the lost-connection box).

`restart` exits with code 75. The service manager (systemd `Restart=on-failure`, Docker `restart: unless-stopped`)
starts the server again. A crash loses only what the original would lose since its last save. Its tokens get their
window from the next start.

## The others' TP (0.3.29K, family 200)

Unlike the messages above, this is one more packet of the original protocol, in its own framing and encryption, on
any listener. `[v03] show_others_tp = on` ([CONFIG.md](CONFIG.md#v03); off by default) sends it, as **OTHERS TP**,
to the 0.3.29K connections only; a 0.0.28 connection is never sent it. ADAPTATIONS.md A-V03-TPOTHERS.

- Family **200**, action **AC_LIST** (18).
- Data, in the original's number encoding:

| field | bytes | |
|---|---|---|
| kind | 1 | 1 a drain, 2 a recovery |
| then for each player: id | 2 | the player id, as in the original's packets |
| TP percent | 1 | 0 to 100, as the HP percent (`Player::HpPercent`) |
| amount | 2 | the TP drained or recovered (at most 64008) |

- **A drain** (kind 1): every 10 s on a map with the TP drain, after the original's own EFFECT HIT to each drained
  player, every 0.3.29K connection on the map gets one OTHERS TP listing every player drained in that pass, its own
  entry included, as the original's HP drain list (EFFECT TARGET) does.
- **A recovery** (kind 2): a heal item with TP sends one OTHERS TP with the user's entry and the item's TP to the
  0.3.29K connections in view on the map, not to the user, as the original sends the item's HP (GAMEBAR UPDATE).

The extended 0.3.29K client (client/adapt/OthersTp.cpp, docs/client/ADAPTATIONS.md A035) shows each listed player's
amount as a TP drain or heal, as it shows its own, and their TP bar at the percent. It skips its own id (its own TP
comes from its own packets) and any id not on the screen; another action, an unknown kind, or bytes short of an entry
do nothing.

A stock 0.3.29K client ignores the packet, so a server may send it to any 0.3.29 connection. From its source
(client/game-0.3.29k):
- `Client::ReceiveData` (Packetcontrols.cpp) splits the stream into frames by their length, undoes the encryption,
  reads the action and the family from the frame's first two bytes and calls `PacketProcessor::DispatchPacket`. It
  checks neither against a list. Only the 255,255 init frames take another path (`HandleRawPacket`), and only a
  receive buffer past 400000 bytes closes the connection.
- `DispatchPacket` (Packetproces.cpp) is a chain of separate `if (family == OP_...)` blocks, one per named family
  (1 to 52 and 249, Packetcontrols.h), with no `else` and no default, and every statement in a block is under an
  action check. Family 200 matches no block, so nothing runs: no log line, no reply, no disconnect, nothing drawn.
- Nothing between the socket and the dispatch keeps a count or a sequence of the server's packets (the server's
  packets carry none), so the frames after it are read as before.
