#include <verity/asset/Assets.h>

#include <fstream>
#include <iterator>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>

// The bodies are JavaScript.
// clang-format off

// The page's asset store (client/web/verity-loader.js, Module.verityAssets): the length of the file's bytes, held for
// verity_asset_take; -1 when the path is not one it fetches on first use (then the file system has the real file); -2
// when it could not get the file.
// NOLINTNEXTLINE: emscripten's macro
EM_ASYNC_JS(double, verity_asset_fetch, (const char* path), {
    const assets = Module['verityAssets'];
    if (!assets)
        return -1;
    const bytes = await assets.read(UTF8ToString(path));
    if (bytes === null)
        return -1;
    if (bytes === undefined)
        return -2;
    Module['verityAssetBytes'] = bytes;
    return bytes.length;
});

// One bitmap of a graphics library in the page's bitmap index: its length (held for verity_asset_take), -1 when the
// library has no such bitmap, -2 when it could not be fetched.
// NOLINTNEXTLINE: emscripten's macro
EM_ASYNC_JS(double, verity_asset_fetch_bitmap, (const char* path, int id), {
    const assets = Module['verityAssets'];
    const bytes = assets ? await assets.bitmap(UTF8ToString(path), id) : undefined;
    if (bytes === null)
        return -1;
    if (bytes === undefined)
        return -2;
    Module['verityAssetBytes'] = bytes;
    return bytes.length;
});

// Starts getting the listed bitmaps of a library here before the game asks for them (verity-loader.js, prefetch),
// and waits for all that were started.
// NOLINTNEXTLINE: emscripten's macro
EM_JS(void, verity_asset_prefetch_bitmaps, (const char* path, const std::uint16_t* ids, int count), {
    const assets = Module['verityAssets'];
    if (assets && count > 0)
        assets.prefetch(UTF8ToString(path), Array.from(HEAPU16.subarray(ids >> 1, (ids >> 1) + count)));
});
// NOLINTNEXTLINE: emscripten's macro
EM_ASYNC_JS(void, verity_asset_wait_for_bitmaps, (), {
    const assets = Module['verityAssets'];
    if (assets)
        await assets.prefetched();
});

// Starts getting the bitmaps of the listed maps at low priority (verity-loader.js, neighbours).
// NOLINTNEXTLINE: emscripten's macro
EM_JS(void, verity_asset_prefetch_maps, (const int* ids, int count), {
    const assets = Module['verityAssets'];
    if (assets && count > 0)
        assets.neighbours(Array.from(HEAP32.subarray(ids >> 2, (ids >> 2) + count)).map(String));
});

// Whether the page's bitmap index has the library.
// NOLINTNEXTLINE: emscripten's macro
EM_JS(int, verity_asset_is_bitmap_library, (const char* path), {
    const assets = Module['verityAssets'];
    return assets && assets.isBitmapLibrary(UTF8ToString(path)) ? 1 : 0;
});

// Starts getting a lazy file in the background (verity-loader.js, background).
// NOLINTNEXTLINE: emscripten's macro
EM_JS(void, verity_asset_start_fetch, (const char* path), {
    const assets = Module['verityAssets'];
    if (assets)
        assets.background(UTF8ToString(path));
});

// Where a background fetch is: its length when here (held for verity_asset_take), -1 still coming, -2 failed, -3
// not a file the page fetches (the file system has it).
// NOLINTNEXTLINE: emscripten's macro
EM_JS(double, verity_asset_fetched, (const char* path), {
    const assets = Module['verityAssets'];
    const result = assets ? assets.fetched(UTF8ToString(path)) : null;
    if (result === null)
        return -3;
    if (result === undefined)
        return -1;
    if (result === false)
        return -2;
    Module['verityAssetBytes'] = result;
    return result.length;
});

// Copies the bytes verity_asset_fetch held into the game's memory and lets go of them.
// NOLINTNEXTLINE: emscripten's macro
EM_JS(void, verity_asset_take, (std::uint8_t * out), {
    HEAPU8.set(Module['verityAssetBytes'], out);
    Module['verityAssetBytes'] = null;
});
// clang-format on
#endif

namespace verity::asset {

bool ReadFile(const std::string& path, std::vector<std::uint8_t>& bytes)
{
    bytes.clear();
#if defined(__EMSCRIPTEN__)
    const double length = verity_asset_fetch(path.c_str());
    if (length >= 0) {
        bytes.resize(static_cast<std::size_t>(length));
        verity_asset_take(bytes.data());
        return true;
    }
    if (length < -1)
        return false;
#endif
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

void StartFetch([[maybe_unused]] const std::string& path)
{
#if defined(__EMSCRIPTEN__)
    verity_asset_start_fetch(path.c_str());
#endif
}

Fetched TakeFetched(const std::string& path, std::vector<std::uint8_t>& bytes)
{
    bytes.clear();
#if defined(__EMSCRIPTEN__)
    const double length = verity_asset_fetched(path.c_str());
    if (length == -1)
        return Fetched::kComing;
    if (length == -2)
        return Fetched::kFailed;
    if (length >= 0) {
        bytes.resize(static_cast<std::size_t>(length));
        verity_asset_take(bytes.data());
        return Fetched::kHere;
    }
#endif
    return ReadFile(path, bytes) ? Fetched::kHere : Fetched::kFailed;
}

bool IsBitmapLibrary([[maybe_unused]] const std::string& path)
{
#if defined(__EMSCRIPTEN__)
    return verity_asset_is_bitmap_library(path.c_str()) != 0;
#else
    return false;
#endif
}

bool ReadBitmap([[maybe_unused]] const std::string& path, [[maybe_unused]] std::uint16_t id,
                std::vector<std::uint8_t>& bytes)
{
    bytes.clear();
#if defined(__EMSCRIPTEN__)
    const double length = verity_asset_fetch_bitmap(path.c_str(), id);
    if (length < 0)
        return false;
    bytes.resize(static_cast<std::size_t>(length));
    verity_asset_take(bytes.data());
    return true;
#else
    return false;
#endif
}

void PrefetchBitmaps([[maybe_unused]] const std::string& path, [[maybe_unused]] const std::vector<std::uint16_t>& ids)
{
#if defined(__EMSCRIPTEN__)
    verity_asset_prefetch_bitmaps(path.c_str(), ids.data(), static_cast<int>(ids.size()));
#endif
}

void WaitForBitmaps()
{
#if defined(__EMSCRIPTEN__)
    verity_asset_wait_for_bitmaps();
#endif
}

void PrefetchMaps([[maybe_unused]] const std::vector<int>& map_ids)
{
#if defined(__EMSCRIPTEN__)
    verity_asset_prefetch_maps(map_ids.data(), static_cast<int>(map_ids.size()));
#endif
}

} // namespace verity::asset
