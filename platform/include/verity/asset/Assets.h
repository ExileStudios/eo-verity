// Asset files the platform reads for the game: graphics libraries (LoadLibrary), sounds, music and fonts.
//
// Natively they are plain files. In the browser the page downloads only the small files the game reads with the C
// library before main starts; the large ones ("lazy" in assets/verity/manifest.json) exist in the virtual file system
// as empty placeholders (so the start-up file check's access() finds them) and their bytes come from here: the
// page's asset cache, or the network the first time, while the game's call waits (JSPI suspends the wasm stack, the
// game code is unchanged). docs/client/ARCHITECTURE.md, asset loading.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace verity::asset {

// The whole file at `path` (a path compat::ResolvePath already resolved). False when it does not exist or cannot be
// read; `bytes` then holds nothing.
bool ReadFile(const std::string& path, std::vector<std::uint8_t>& bytes);

// Starts getting the whole file at `path` without waiting for it (in the browser: the page's asset store, from its
// cache or the network); TakeFetched hands its bytes over once they are here. For what the game never waited for:
// the music synthesizer's bank. Natively the file is read when it is taken.
void StartFetch(const std::string& path);
enum class Fetched { kHere, kComing, kFailed };
Fetched TakeFetched(const std::string& path, std::vector<std::uint8_t>& bytes);

// True when the bitmaps of the graphics library at `path` can be read one at a time (ReadBitmap) without the whole
// file: in the browser, a library in the page's bitmap index (assets/verity/egf-index.json). Natively always false.
bool IsBitmapLibrary(const std::string& path);

// One RT_BITMAP resource of such a library, as FindResource + LoadResource return it (a packed DIB). False when the
// library has no such bitmap or it could not be fetched; `bytes` then holds nothing.
bool ReadBitmap(const std::string& path, std::uint16_t id, std::vector<std::uint8_t>& bytes);

// Starts getting every listed bitmap of such a library here (the page's memory and its cache), so the ReadBitmap
// calls that follow need no network; ids the library does not have are skipped. WaitForBitmaps waits until all the
// bitmaps asked for are here or could not be fetched (ReadBitmap then asks again). Natively there is nothing to do.
void PrefetchBitmaps(const std::string& path, const std::vector<std::uint16_t>& ids);
void WaitForBitmaps();

// Starts getting, at low priority and only while nothing else is asked for, the bitmaps the listed maps draw (the
// page's map index, built from the server's map files): the maps a player can warp to next. Natively nothing.
void PrefetchMaps(const std::vector<int>& map_ids);

} // namespace verity::asset
