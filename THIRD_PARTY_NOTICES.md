# Third-party notices

EO Verity's own code is under the MIT license ([LICENSE](LICENSE)). It is built with, and its release packages
contain, the third-party components below. Each keeps its own license, and none of them changes the MIT terms of
EO Verity's code. One is copyleft: the MS Sans Serif faces in the tools package are LGPL-2.1-or-later (below).
"Ships" says whether the component ends up in what an operator downloads (the server programs, the web bundle, the
tools package) or is only used to build or test it.

## In the source tree

| Component | Where | License | Ships |
| --- | --- | --- | --- |
| TinySoundFont 0.9 (`tsf.h`), Bernhard Schelling, based on SFZero by Steve Folta | `platform/third_party/tinysoundfont/` | MIT (text in `LICENSE` there) | yes, compiled into the web client |
| TinyMidiLoader 0.7 (`tml.h`), Bernhard Schelling | same folder | zlib (text at the top of `tml.h`) | yes, compiled into the web client |
| crypt_blowfish 1.3 (`crypt_blowfish.c`, `crypt_blowfish.h`), Solar Designer, from https://www.openwall.com/crypt/ (`crypt_blowfish-1.3.tar.gz`, SHA-256 in `README.md` there), unchanged | `server/src/security/third_party/crypt_blowfish/` | public domain, with a fallback licence permitting redistribution and use with or without modification (text at the top of each file) | yes, compiled into the server and `verity-dbtool` (the check of imported etheos bcrypt passwords) |
| Inter 4.1 (Copyright (c) 2016 The Inter Project Authors, https://github.com/rsms/inter): the outlines of the characters the Play / Host strip sets, in Medium and SemiBold, with Inter's cv05 and cv08 variants and its kerning, taken from the static TTFs of `Inter-4.1.zip` | as paths in `branding/readme-banner.svg` and `branding/play-host-strip.svg`, and as pixels in `branding/social-1280x640.png` | SIL Open Font License 1.1 (text in `branding/LICENSE-Inter.txt`); no Reserved Font Name | no (artwork in the repository and the release notes) |
| Barlow Condensed Medium and Bold (Copyright 2017 The Barlow Project Authors, https://github.com/jpt/barlow), League Gothic (Copyright 2010-2012 Micah Rich, 2010 Caroline Hadilaksono, 2020 Caleb Maclennan), Share Tech Mono (Copyright (c) 2012 Carrois Type Design, Ralph du Carrois), Geist and Geist Mono (Copyright 2024 The Geist Project Authors, https://github.com/vercel/geist-font): the ASCII characters at the Synchro themes' eight type roles, rasterised antialiased by `client/tools/assets/glyphs/make_glyphs.py` | as pixel bitmaps in `client/tools/assets/SkinGlyphs.cpp` | SIL Open Font License 1.1 (texts in `client/tools/assets/glyphs/LICENSE-BarlowCondensed.txt`, `LICENSE-LeagueGothic.md`, `LICENSE-ShareTechMono.txt` and `LICENSE-Geist.txt`); Share Tech Mono has the Reserved Font Name "Share" and League Gothic "League Gothic", neither of which names any font file here; the others have none | yes, compiled into `verity-assets` and drawn into the Synchro theme files |
| The `vcpkg-boost` helper port, adapted from Microsoft's vcpkg | `cmake/vcpkg-overlay/ports/vcpkg-boost/` | MIT (vcpkg's; its `LICENSE.txt` is installed with the port) | no (build only) |
| EOSERV's database schema scripts (`install.sql` and two upgrades), Julian Smythe, from https://github.com/eoserv/eoserv at `7025373`; etheos's (`install.sql` and one upgrade), from https://github.com/ethanmoffat/etheos at `d6b6395`; REOSERV's (`data/migrations/0001-bootstrap.sqlite.sql`, `0001-bootstrap.mysql.sql` and `0003-unique-character-name.sql`, as `reoserv-*.sql`), Richard Leek, from https://github.com/sorokya/reoserv at `f5c6b3b`. Line endings changed to LF, otherwise unchanged | `tests/fixtures/import/db/` | zlib (text in `LICENSE-eoserv.txt` and `LICENSE-etheos.txt` there); REOSERV's MIT (text in `LICENSE-reoserv.txt`) | no (tests only: the import tests build their source databases from them) |

## Downloaded by the build

| Component | Fetched by | License | Ships |
| --- | --- | --- | --- |
| SDL 3.4.2 | `client/cmake/SDL3.cmake` (pinned release, SHA-512 checked) | zlib | yes, compiled into the web client |
| Emscripten runtime: its JavaScript library and glue, musl libc, libc++, libc++abi, compiler-rt | the Emscripten toolchain | Emscripten: MIT or University of Illinois/NCSA (dual); musl: MIT; libc++, libc++abi, compiler-rt: Apache-2.0 WITH LLVM-exception | yes, compiled into `verity_client.js` and `verity_client.wasm` |
| Boost (Asio, Beast, and their Boost dependencies) | vcpkg (`vcpkg.json`, feature `server`) | Boost Software License 1.0 | yes, compiled into the server |
| Boost.MySQL (the MariaDB/MySQL backend; no MariaDB or MySQL client library is linked) | vcpkg, feature `mysql` | Boost Software License 1.0 | yes, compiled into the server |
| SQLite 3 | vcpkg, feature `server` | public domain | yes, compiled into the server and `verity-dbtool` |
| libsodium (Argon2id password hashing) | vcpkg, features `server` and `tools` | ISC | yes, compiled into the server and `verity-dbtool` |
| toml++ 3.4.0 (`tomlplusplus`, Mark Gillard: REOSERV's `config/Config.toml`) | vcpkg, feature `tools` | MIT | yes, compiled into `verity-dbtool` |
| zlib 1.4 (Jean-loup Gailly and Mark Adler) | vcpkg, feature `tools` | zlib | listed for the host tools' asset programs; nothing links it yet |
| Brotli 1.2.1 (Google) | vcpkg, feature `tools` | MIT | listed for the host tools' asset programs; nothing links it yet |
| OpenSSL 3 (`wss://`) | vcpkg, feature `tls` | Apache-2.0 | yes, compiled into the server |
| spdlog, and fmt through it | vcpkg, feature `server` (listed; the server does not link it today) | MIT | no |
| GoogleTest | vcpkg, feature `tests` | BSD-3-Clause | no (tests only) |
| doctest 2.5.3 | `client/cmake/Testing.cmake` | MIT | no (tests only) |
| playwright-core | `tests/e2e/package.json` | Apache-2.0 | no (tests only) |
| The C and C++ runtimes of the server's compiler (the MSVC runtime on Windows, libstdc++ and glibc on Linux) | the toolchain | their vendors' runtime licenses (the MSVC redistributable terms; GPL with the GCC Runtime Library Exception; LGPL for glibc, linked dynamically) | the Windows build links the runtime dynamically (`x64-windows-static-md`): the Visual C++ Redistributable is installed separately, not shipped |

The Linux server links gcc's `libquadmath` dynamically (Boost's charconv, used by Boost.MySQL, needs it): LGPL-2.1 or
later, taken from the system (`libquadmath0` on Debian and Ubuntu), never shipped. The Docker image
(`server/docker/Dockerfile`) is Ubuntu with that package added; the operator builds it, the project ships no image.

## Shipped in the tools packages (`eo-verity-VERSION-tools-windows-x64.zip`, `-tools-linux-x64.tar.gz`)

The tools package runs the asset step without Windows, so it carries the client's two faces ready drawn, in its
`fonts/` folder: 56 `.eofont` files, made by `tools/release/Fonts.cpp` and `client/tools/fontgen` (both in this
repository, MIT) from two freely licensed fonts. No Microsoft font ships. The asset step copies the faces, with the
two license files, into the operator's `assets/verity/fonts/`, from where the operator's site serves them to players.

| Faces | Made from | License | Beside them |
| --- | --- | --- | --- |
| `MS_Sans_Serif-*.eofont` | Wine's MS Sans Serif replacement `sserife.fon` (Copyright (C) 2004 Huw D M Davies, Dmitry Timoshkov, and the Wine project authors), from the Debian binary package `fonts-wine` 9.0~repack-4 | GNU LGPL 2.1 or later | `fonts/LICENSE-Wine-fonts.txt` (the LGPL 2.1 text), `fonts/README.txt` (the sources and the dated change notice) and `fonts/source/` (the corresponding source) |
| `Arial-*.eofont` | Liberation Sans 2.1.5 (Copyright (c) 2012 Red Hat, Inc., with Reserved Font Name Liberation; digitized data Copyright (c) 2010 Google Corporation, with Reserved Font Names Arimo, Tinos and Cousine), from the Debian package `fonts-liberation` 1:2.1.5-3 | SIL Open Font License 1.1 | `fonts/LICENSE-Liberation.txt` (Debian's copyright file: the notices and the full OFL text) and `fonts/README.txt` |

**What the LGPL asks of the MS Sans Serif faces, and how it is met.**

- *The license goes with them.* The LGPL 2.1 text ships beside the faces (`fonts/LICENSE-Wine-fonts.txt`), and
  `fonts/README.txt` names Wine as the source, its copyright and its license.
- *They say how they were changed.* `fonts/README.txt` carries a dated change notice. They are a modified form of
  `sserife.fon`: the face was renamed "VS Sans Serif" inside the font (so that Windows draws it, not an installed MS
  Sans Serif), its 13, 16 and 20 pixel strikes were drawn by Windows' GDI into the client's `.eofont` bitmap format,
  and each file records the face the client asks for, "MS Sans Serif". The faces are licensed under the LGPL 2.1 or
  later as a whole, like the font they come from.
- *The corresponding source goes with them.* `sserife.fon` is built from Wine's `fonts/ms_sans_serif.sfd` (a
  FontForge bitmap font; Wine 9.0 has no `sserife.sfd`), by `fonts/genttf.ff` (FontForge) and `tools/sfnt2fon`. The
  tools package ships that source in `fonts/source/`, so it travels with the faces wherever the package goes (the LGPL
  2.1, section 4): `ms_sans_serif.sfd`, `genttf.ff`, `sfnt2fon.c` and `sfnt2fon-Makefile.in`, Debian's
  `debian-fstype.patch` to the .sfd, Wine's `Wine-LICENSE` and `Wine-AUTHORS`, our conversion (`verity-Fonts.cpp`,
  `verity-FontGen.cpp`: `tools/release/Fonts.cpp` and `client/tools/fontgen/FontGen.cpp` here, MIT) and a
  `README.txt` saying how it builds. They come from Debian's `wine` 9.0~repack-4 source package, which also holds the
  rest of Wine's build (configure, `tools/makedep.c`, `include/`): `wine_9.0~repack.orig.tar.xz` (SHA-256
  `b956a23e00a5083f46c5c5ce0fbb3428460548a55ec1414cc20c6c21c7c8d0a7`) and `wine_9.0~repack-4.debian.tar.xz`
  (SHA-256 `aeca4b78be3e8e6d36799172d45f99fe5f22f76c9527857bfafad0c57c3dd53d`), at
  `https://snapshot.debian.org/package/wine/9.0~repack-4/`; upstream `https://gitlab.winehq.org/wine/wine`.
- *The rest stays MIT.* The faces are separate data files that the page loads at run time; the client links no part
  of them and is not derived from them, so the LGPL covers the faces only (its section 2: a work merely aggregated
  with the font on a medium does not come under it). An operator who changes the faces must keep them under the LGPL
  and keep their source available in the same way.

**What the OFL asks of the Arial faces, and how it is met.** They are a Modified Version of Liberation Sans in the
OFL's sense (converted to another format, each face set in Arial's cell at its size). The OFL allows that, bundled
with any software, on four conditions: the copyright notices and the license go with them (in
`fonts/LICENSE-Liberation.txt`); they are not sold by themselves; they stay under the OFL (they are not MIT); and a
Modified Version does not use a Reserved Font Name. The Reserved Font Names are Liberation, Arimo, Tinos and Cousine;
the faces are recorded as "Arial", the face the client asks for, and the files are named after it, so none is used.
`fonts/README.txt` names Liberation Sans only to say where they come from, which the OFL allows.

"Arial" and "MS Sans Serif" are trademarks of their owners (Monotype; Microsoft). They are used only as the face names
the 0.0.28 client looks up when it draws text (functional names, which the game's code asks for and the faces must
answer to), never as branding: nothing is offered or advertised under them, and the faces shipped contain nothing of
either font.

## Downloaded by the asset step (in no package; the tools package holds its license text)

| Component | Fetched by | License | Notes |
| --- | --- | --- | --- |
| GeneralUser GS 2.0.3 SoundFont, S. Christian Collins | `verity-soundfont` (the commit and SHA-256 pinned in `client/tools/soundfont-pins.json`, checked) | GeneralUser GS License v2.0: use, modification and redistribution allowed, commercial use included; no attribution required | the step cuts it down to the presets the game plays and writes it, with its license text (`LICENSE-GeneralUser-GS.txt`), into the operator's `assets/`, which the operator then serves to players; the tools package carries that license text too, so the step needs no download for it. Its author asks that websites not link directly to his download files; the step downloads from his GitHub repository at a pinned commit |

## Made by the operator from their own copies (not distributed by this project)

- **The game's data**: the 0.0.28 client's `gfx/`, `sfx/`, `mfx/`, `jbox/`, `data/`, `pub/`, `maps/`, `help/` and
  `config/`, and the GameServer's `config/`, `maps/`, `pub/` and `quests/`. Neither the repository nor any release
  package contains them, and the MIT license does not cover them.
- **The fonts, when the asset step runs from this repository**: `client/tools/fontgen` draws the client's fonts
  with GDI on the operator's own Windows machine and writes them as bitmap `.eofont` files into `assets/`. The
  fonts drawn are then Windows' MS Sans Serif and Arial, Microsoft-licensed, whose own licenses apply to the
  operator's copies. The tools package uses the free faces above instead.
