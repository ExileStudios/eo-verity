// The program's heap, as the game units met it (SEMANTICS.md #25): every block `new` returns starts zero-filled.
//
// Several classes leave members to whatever the heap held (Edits::caret_blink_on, read before it is ever set). The
// controllers that have them are made once in FormCreate, at start-up, where the original's allocator handed out
// fresh pages from the system, which Windows zero-fills; so the original read zeros, and reading the same zeros keeps
// its behaviour. It also keeps the program's defined behaviour: an uninitialised `bool` that is not 0 or 1 is
// undefined in C++, which UBSan reports (a `bool` of 2 in Edits).
//
// Linked into the client executable directly (the entry object library), so it replaces the library's operator new
// for every unit in the program.
//
// The uninitialised-memory probe (VERITY_UNINIT_PROBE=heap, client/cmake/Toolchain.cmake; never a build for players)
// fills each block with VERITY_HEAP_PROBE_FILL instead, so a read of a member no one set shows up in a flow. To find
// which object a difference comes from, the fill can be limited to blocks of MIN..MAX bytes (the page's
// ?heapfill=MIN-MAX, natively VERITY_HEAP_PROBE_SIZES=MIN-MAX); the others stay zero. The page's ?heapfill=late (or
// late:MIN-MAX) fills only blocks made once a test has called the page's verityArmHeapProbe(): after start-up, where
// the original's blocks came from its free lists, not from the fresh zeroed pages of its start-up.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#if defined(VERITY_HEAP_PROBE_FILL) && defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
#endif

namespace {

#ifdef VERITY_HEAP_PROBE_FILL
#if defined(__EMSCRIPTEN__)
// The page's ?heapfill=[late:]MIN-MAX into the two numbers at `sizes`; false when it names no window.
// clang-format off
EM_JS(int, PageHeapFillSizes, (double* sizes), {
    const match = /^(late:)?([0-9]+)-([0-9]+)$/.exec(String(new URLSearchParams(location.search).get('heapfill')));
    if (!match) return 0;
    HEAPF64[sizes >> 3] = Number(match[2]);
    HEAPF64[(sizes >> 3) + 1] = Number(match[3]);
    return 1;
});
// ?heapfill=late or late:MIN-MAX.
EM_JS(int, PageHeapFillLate, (), {
    return /^late(:|$)/.test(String(new URLSearchParams(location.search).get('heapfill'))) ? 1 : 0;
});
// Gives the page verityArmHeapProbe(), which sets the flag at `armed` (read on every allocation without a call out).
EM_JS(void, PageRegisterHeapArm, (volatile int* armed), {
    globalThis.verityArmHeapProbe = () => { HEAP32[armed >> 2] = 1; };
});
// clang-format on

volatile int g_heap_armed = 0;
#endif

// Whether a block of `bytes` gets the probe's fill: every block, unless a size window was given.
bool ProbeFills(std::size_t bytes)
{
    static std::size_t min_bytes = 0;
    static std::size_t max_bytes = static_cast<std::size_t>(-1);
    static bool read = false;
#if defined(__EMSCRIPTEN__)
    static bool late = false;
#endif
    if (!read) {
        read = true;
#if defined(__EMSCRIPTEN__)
        late = PageHeapFillLate() != 0;
        if (late)
            PageRegisterHeapArm(&g_heap_armed);
        double sizes[2];
        if (PageHeapFillSizes(sizes)) {
            min_bytes = static_cast<std::size_t>(sizes[0]);
            max_bytes = static_cast<std::size_t>(sizes[1]);
        }
#else
        if (const char* window = std::getenv("VERITY_HEAP_PROBE_SIZES")) { // NOLINT(concurrency-mt-unsafe)
            unsigned long long low = 0;
            unsigned long long high = 0;
            if (std::sscanf(window, "%llu-%llu", &low, &high) == 2) {
                min_bytes = static_cast<std::size_t>(low);
                max_bytes = static_cast<std::size_t>(high);
            }
        }
#endif
    }
#if defined(__EMSCRIPTEN__)
    if (late && g_heap_armed == 0)
        return false;
#endif
    return bytes >= min_bytes && bytes <= max_bytes;
}
#endif

// One block, or null; calloc does not take 0, and a zero-size new still returns a unique pointer.
void* NewBlock(std::size_t size)
{
    const std::size_t bytes = size == 0 ? 1 : size;
#ifdef VERITY_HEAP_PROBE_FILL
    if (ProbeFills(bytes)) {
        void* block = std::malloc(bytes);
        return block ? std::memset(block, VERITY_HEAP_PROBE_FILL, bytes) : nullptr;
    }
#endif
    return std::calloc(bytes, 1);
}

void* ZeroedBlock(std::size_t size)
{
    // operator new's own rule on failure: the new-handler, then another try, until there is none (Entry.cpp's prints
    // where the failing allocation came from).
    void* block = NewBlock(size);
    while (!block) {
        const std::new_handler handler = std::get_new_handler();
        if (!handler) {
            std::fprintf(stderr, "verity: allocation of %zu bytes failed\n", size);
            throw std::bad_alloc();
        }
        handler();
        block = NewBlock(size);
    }
    return block;
}

} // namespace

void* operator new(std::size_t size)
{
    return ZeroedBlock(size);
}

void* operator new[](std::size_t size)
{
    return ZeroedBlock(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return NewBlock(size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return NewBlock(size);
}

void operator delete(void* block) noexcept
{
    std::free(block);
}

void operator delete[](void* block) noexcept
{
    std::free(block);
}

void operator delete(void* block, std::size_t) noexcept
{
    std::free(block);
}

void operator delete[](void* block, std::size_t) noexcept
{
    std::free(block);
}

void operator delete(void* block, const std::nothrow_t&) noexcept
{
    std::free(block);
}

void operator delete[](void* block, const std::nothrow_t&) noexcept
{
    std::free(block);
}
