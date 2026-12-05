<p align="center"><img src="branding/readme-banner.svg" alt="EO Verity. Play: in your browser on any device, or download for Windows, macOS or Linux. Host a server: Windows, macOS, Linux, Docker, LXC." width="100%"></p>

# EO Verity

**Endless Online's original server and client, rebuilt faithfully and playable in the browser.**

EO Verity is the original Endless Online server and client (version 0.0.28), rebuilt on modern compilers and
playable in the browser, with a later client, 0.3.29K, beside it. The game's own code is the original's. What is
new is the platform under it: standard C++, CMake and WebAssembly in place of C++Builder 5, DirectX and Win32. Each
change the game code needed is recorded with its reason and the test that proves it.

## Highlights

- **Play in the browser.** The client runs as WebAssembly in current Chrome, Edge, Firefox and Safari, with nothing
  to install.
- **Or play on the desktop.** Clients for Windows, Linux and macOS, each with both game versions.
- **Run the server anywhere.** Windows, macOS, Linux, [Docker](docs/server/DOCKER.md) or an
  [LXC container](docs/server/LXC.md) (Proxmox VE, Incus), with SQLite or MariaDB/MySQL.
- **Two game versions.** 0.0.28 and 0.3.29K are each supported, chosen by a server setting, with drop-in
  presets: base 0.0.28, base 0.3.29K and extended 0.3.29K.
- **Phones and tablets.** Touch controls, plus buttons that open the phone's keyboard and hold Shift.
- **Faithful by proof.** Every change to the original game code is listed in the ADAPTATIONS files with its test.
- **Ready for AI-assisted development.** [AGENTS.md](AGENTS.md) gives coding agents the project's rules, pitfalls
  and what a finished change looks like, and one command checks a change.

## Get started

| You want to | Start here |
| --- | --- |
| **Run a server** for yourself or for players | Download the packages from [Releases](../../releases): a server package (Windows, macOS or Linux), the web package (the page you host for players) and the tools package (it prepares your game data for that page). Each has a `QUICKSTART.md`; the full guide is [docs/OPERATING.md](docs/OPERATING.md). |
| **Develop** on the code | Build `verity-doctor` and `verity-test`, then run them (below). |
| **Play** on a server someone runs | [PLAYING.md](PLAYING.md) |

To develop, check your setup, then run the tests:

```
cmake --preset bootstrap                 # verity-doctor and verity-test: needs only CMake and a C++ compiler
cmake --build --preset bootstrap
build/bootstrap/bin/verity-doctor       # what the tests need: present, missing or the wrong version, and how to get it
build/bootstrap/bin/verity-test         # builds once, runs the server's and client's tests, ends with a summary
```

Run them from the repository's root. The bootstrap build needs only CMake and a C++ compiler (on Windows, Visual Studio
finds its own). `verity-test` needs no game data, no browser
and no special prompt (it loads Visual Studio's environment itself). It runs the server's `ctest` suite too, all but the
tests that open a socket or start a process. The first build downloads pinned, hash-checked dependencies; after that it
needs no network. On a fresh clone the first run takes about 11 minutes, later runs about 2. Before it configures
anything, `verity-test` checks the tools as `verity-doctor` does and stops with the fix if one is missing (such as
`clang-cl` not on `PATH`); if an earlier build folder's cache names a compiler that is no longer there, it says so, and
`verity-test --fresh` configures that folder from the start. The browser and release tests are separate;
[AGENTS.md](AGENTS.md) says when to run them.

## Supported versions

| Version | Server setting `[game] clients` | Preset (settings files) | Game data you supply |
| --- | --- | --- | --- |
| 0.0.28 (the default) | `0.0.28` | [presets/0.0.28](presets/0.0.28) | your 0.0.28 client's data and the original server's data folder (its `config/`, `maps/`, `pub/`, `quests/`) |
| 0.3.29K | `0.3.29` | [presets/0.3.29k](presets/0.3.29k) | the same two, plus your 0.3.29K client's folder |
| 0.3.29K, extended | `0.3.29` | [presets/0.3.29k-extended](presets/0.3.29k-extended): the client's opt-in fixes, the other players' TP and no ghosts at the view's edge | the same as 0.3.29K |

The server setting writes 0.3.29K as `0.3.29`, and folder names write it as `0.3.29k`.
[docs/OPERATING.md](docs/OPERATING.md#choosing-a-game-version) has the steps for each.

## Repository layout

```
server/     the original GameServer, ported to CMake and standard C++; it serves both clients
client/     the GameClient (0.0.28 and 0.3.29K) for WebAssembly and native, the web page, the asset tools
platform/   replacements for what the original was written against: VCL, DirectX, Win32, Winsock
compat/     replacements for the Borland runtime, shared by server and client
presets/    drop-in settings files for each game version
tests/      server, client, browser end-to-end and release tests
tools/      the developer tools (verity-doctor, verity-test, verity-check, ...) and the release packaging
docs/       configuration, operating guide, adaptations and quirks (ARCHITECTURE.md is at the top level)
```

## Building from source

The server. On Windows it builds with clang-cl and Visual Studio's libraries, from an "x64 Native Tools" prompt; on
Linux, use `linux-gcc-release` in place of `windows-clang-release` in all three commands:

```
cmake --preset windows-clang-release
cmake --build --preset windows-clang-release
ctest --preset windows-clang-release
```

The browser client (built with Emscripten), then its data from your own 0.0.28 client. `verity_fontgen` is the tool
`verity-assets` runs to draw the game's fonts; `verity-assets` (built with the server) copies your data beside the
page and points the page at the server's own WebSocket listener (port 8079 by default):

```
build/bootstrap/bin/verity-clientdev build web --config Release
build/bootstrap/bin/verity-clientdev build native --target verity_fontgen
build/windows-clang-release/client/tools/assets/verity-assets --from <your 0.0.28 client folder> --server 127.0.0.1:8079
```

`127.0.0.1` serves this machine only; for players, the page points at your server's public address
([docs/OPERATING.md](docs/OPERATING.md#run-a-private-server-for-players)). Requirements and details, the 0.3.29K
client's build included, are in [docs/server/BUILD.md](docs/server/BUILD.md) and [client/README.md](client/README.md).
To run and serve what you built, see [docs/OPERATING.md](docs/OPERATING.md#run).

## Documentation

| Document | What it covers |
| --- | --- |
| [ARCHITECTURE.md](ARCHITECTURE.md) | how the server, client and platform fit together |
| [AGENTS.md](AGENTS.md) | rules, pitfalls and checks, for contributors and coding agents |
| [PLAYING.md](PLAYING.md) | how to play, on a computer or a phone |
| [docs/OPERATING.md](docs/OPERATING.md) | running a server and a site: setup, TLS, game versions, releases |
| [docs/server/CONFIG.md](docs/server/CONFIG.md) | every server setting |
| [docs/server/BUILD.md](docs/server/BUILD.md), [docs/server/DOCKER.md](docs/server/DOCKER.md) | building the server, and running it in Docker |
| [docs/server/LXC.md](docs/server/LXC.md) | the LXC template, on Proxmox VE or Incus |
| [client/README.md](client/README.md) | building the client, its data and its checks |
| [docs/server/ADAPTATIONS.md](docs/server/ADAPTATIONS.md) | each change to the original server code, with its reason and test |
| [docs/client/ADAPTATIONS.md](docs/client/ADAPTATIONS.md) | each change to the original client code, with its reason and test |
| [docs/QUIRKS.md](docs/QUIRKS.md) | the original's odd behaviour, kept on purpose |
| [CHANGELOG.md](CHANGELOG.md) | what changed in each version, for operators |

## Contributing

Read [AGENTS.md](AGENTS.md) first. In short:

- **Faithfulness first.** The original's behaviour is the spec, even where it looks like a bug.
- **Tests red, then green.** A change starts with a test that fails without it, and `verity-test` must
  pass.
- **A changelog entry.** A change operators notice gets a line under `## Unreleased` in [CHANGELOG.md](CHANGELOG.md).

### Working with AI agents

AGENTS.md is the entry point. Codex reads it directly, and [CLAUDE.md](CLAUDE.md) points Claude Code to it. Everything
an agent needs is in the repository, and no instruction in it points outside. `verity-doctor` and `verity-test`
give an agent a loop that checks its own work. In a trial, a fresh agent given only a clean clone went from setup to
green tests, then made a tested change, unaided.

## Game data is not included

You supply your own copy of the game's client and server data. No copyrighted game files are in this repository or
in the release packages.

## License

EO Verity's code is under the MIT license: [LICENSE](LICENSE). The third-party
components it is built with, their licenses, and which of them ship are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

The font faces in the release's tools package keep their own licenses: the LGPL 2.1 or later (MS Sans Serif, from
Wine's `ms_sans_serif.sfd`) and the SIL Open Font License 1.1 (Arial, from Liberation Sans). Their texts and the Wine
face's corresponding source ship with them, and they do not change the MIT terms of the code. "Arial" and "MS Sans
Serif" are used only as the face names the original game looks up, not as branding.

The license covers this repository's code, the original game code in it included. The game's data files (`gfx/`,
`sfx/`, `mfx/`, `jbox/`, `maps/`, `pub/` and the rest of the 0.0.28 client's and server's data) and the original
client's released program are not covered by it, and this project does not distribute them: an operator uses their
own copies.
