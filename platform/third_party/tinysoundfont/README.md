# TinySoundFont

`tsf.h` (TinySoundFont v0.9, MIT) and `tml.h` (TinyMidiLoader v0.7, zlib), unchanged, from
https://github.com/schellingb/TinySoundFont at commit `853a0a171759f1ddba0de1442133a75912bbeffa` (July 19 2026).
The licences are in `LICENSE` (TinySoundFont) and at the top of `tml.h` (TinyMidiLoader). The hashes are of the
files as upstream ships them, with CRLF line endings; the repository stores text with LF (`.gitattributes`), so a
checkout matches them after the line endings are converted back.

| File | SHA-256 |
| --- | --- |
| tsf.h | `70d55963c98f60ebb81518eaa1f25d46888d5180eb5f5289fd6b74ffc177d197` |
| tml.h | `93257db259e0efb2ea2037d7157841bec8cb4a2d7986286e43c8090705326546` |
| LICENSE | `ef10cb839de73fb6d5d32ea7151979e87809a6df70dc7e7ee8457ae1c9e7aa7e` |

Used by `platform/src/audio/SoundFontSynth.cpp` (the music synthesizer), which compiles both implementations.
