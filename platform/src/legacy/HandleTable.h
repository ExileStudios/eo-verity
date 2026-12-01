// The objects behind the Win32 handles the game keeps in an int. Not seen by the game units.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace verity::legacy {

// The objects of one kind of handle. A handle is a small number naming an object here, never the object's address:
// the game keeps some handles in an `int` or `unsigned int` (`(int)library`, `(unsigned int)scale_menu`, the
// clipboard's `(unsigned int)GetAsHandle(CF_TEXT)`, the group list's `int dc`; SEMANTICS.md #21), which holds an
// address only on a 32-bit target and a small number on every target. Numbers start at 1 (0 is the null handle the
// game tests for) and a freed number is reused, the last freed first, as Windows reused a freed object's address.
// Each kind has its own table; the game never passes a handle of one kind where another is wanted.
template <class T> class HandleTable {
public:
    // Keeps `object` and returns its number.
    std::uintptr_t Add(std::unique_ptr<T> object)
    {
        std::size_t slot = slots_.size();
        if (free_.empty()) {
            slots_.push_back(std::move(object));
        } else {
            slot = free_.back();
            free_.pop_back();
            slots_[slot] = std::move(object);
        }
        return slot + 1;
    }

    // Frees the object `handle` names; false when it names none (null, never issued, or freed already).
    bool Remove(std::uintptr_t handle)
    {
        if (!Find(handle))
            return false;
        slots_[handle - 1].reset();
        free_.push_back(handle - 1);
        return true;
    }

    // The object `handle` names, or null.
    T* Find(std::uintptr_t handle) const
    {
        if (handle == 0 || handle > slots_.size())
            return nullptr;
        return slots_[handle - 1].get();
    }

private:
    std::vector<std::unique_ptr<T>> slots_; // slot i is handle i + 1
    std::vector<std::size_t> free_;         // freed slots
};

// A handle number as the Win32 handle type the game declares (`void *` under NO_STRICT, verity_legacy_win32.h), and
// back. Only the number travels: nothing dereferences the pointer.
template <class Handle> Handle ToHandle(std::uintptr_t number)
{
    return reinterpret_cast<Handle>(number); // NOLINT(performance-no-int-to-ptr): a handle number, never an address
}

inline std::uintptr_t HandleNumber(const void* handle)
{
    return reinterpret_cast<std::uintptr_t>(handle);
}

} // namespace verity::legacy
