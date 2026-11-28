// S-UNINIT (members): the original's objects come from the BCB5 RTL heap, whose fresh pages are zero, and the game
// never stores the values its constructors leave unset as anything else they could be read as (a Player's
// warp_effect is only ever 0, 1 or 2; Packets::ping_history fills one slot per ping). So in this program every
// allocation starts zeroed: the value an unset member had on the original's heap. The oracle trace proves the
// case that shows on the wire: a player's first warp draws no new session id (warp_effect >= 0), oracle run C.
#include <cstdlib>
#include <cstring>
#include <new>

namespace {

void* zeroed(std::size_t size)
{
    if (size == 0) {
        size = 1;
    }
    for (;;) {
#ifdef VERITY_HEAP_PROBE_FILL
        // the uninitialised-memory probe (cmake/VeritySanitizers.cmake VERITY_UNINIT_PROBE=heap): a non-zero fill
        if (void* p = std::malloc(size)) {
            return std::memset(p, VERITY_HEAP_PROBE_FILL, size);
        }
#else
        if (void* p = std::calloc(1, size)) {
            return p;
        }
#endif
        if (std::new_handler handler = std::get_new_handler()) {
            handler();
        } else {
            throw std::bad_alloc();
        }
    }
}

} // namespace

void* operator new(std::size_t size)
{
    return zeroed(size);
}

void* operator new[](std::size_t size)
{
    return zeroed(size);
}

void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    try {
        return zeroed(size);
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    try {
        return zeroed(size);
    } catch (...) {
        return nullptr;
    }
}

void operator delete(void* p) noexcept
{
    std::free(p);
}

void operator delete[](void* p) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::size_t /*size*/) noexcept
{
    std::free(p);
}

void operator delete[](void* p, std::size_t /*size*/) noexcept
{
    std::free(p);
}

void operator delete(void* p, const std::nothrow_t& /*tag*/) noexcept
{
    std::free(p);
}

void operator delete[](void* p, const std::nothrow_t& /*tag*/) noexcept
{
    std::free(p);
}
