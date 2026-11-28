// The player ids the port hands to the units as TCustomWinSocket::SocketHandle (SEMANTICS.md S-SOCKID, A-SOCK).
//
// The original used the Winsock SOCKET value. The units put it on the wire with EncodeNumber(id, 2) (106 sites), and
// two EO bytes hold 0..253*253-1 = 64008: a larger id grows a third byte and breaks the packet layout. 0 and
// negatives are special to the units (SocketHandle < 1 is refused, -1 means "no player"). So ids come from this
// allocator, the same for TCP and WebSocket connections:
// - inside 1..64008;
// - round robin: a released id is reused only after every other free id has been issued since, so a stale id in a
//   late packet does not reach a new player at once (Windows handle values were not reused at once either);
// - acquire() fails when all are in use; the connection is then refused before any event.
#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <vector>

namespace verity::net {

class IdAllocator {
public:
    static constexpr int kFirstId = 1;
    static constexpr int kLastId = 253 * 253 - 1; // 64008, the largest two-byte EO number

    explicit IdAllocator(int first = kFirstId, int last = kLastId)
        : first_(first), last_(last), inUse_(static_cast<std::size_t>(last - first + 1), false), next_(first)
    {
    }

    std::optional<int> acquire()
    {
#if defined(VERITY_TEST_HOOKS)
        // A lockstep replay gives each connection the socket handle the original had (compat/TestHooks.h).
        if (!forced_.empty()) {
            const int id = forced_.front();
            forced_.pop_front();
            if (id >= first_ && id <= last_ && !inUse_[slot(id)]) {
                inUse_[slot(id)] = true;
                ++used_;
                return id;
            }
        }
#endif
        if (used_ == inUse_.size()) {
            return std::nullopt;
        }
        for (;;) {
            const int id = next_;
            next_ = next_ == last_ ? first_ : next_ + 1;
            if (!inUse_[slot(id)]) {
                inUse_[slot(id)] = true;
                ++used_;
                return id;
            }
        }
    }

    void release(int id)
    {
        if (id < first_ || id > last_ || !inUse_[slot(id)]) {
            return;
        }
        inUse_[slot(id)] = false;
        --used_;
    }

    std::size_t inUse() const { return used_; }
    std::size_t capacity() const { return inUse_.size(); }

private:
    std::size_t slot(int id) const { return static_cast<std::size_t>(id - first_); }

    int first_;
    int last_;
    std::vector<bool> inUse_;
    int next_;
    std::size_t used_ = 0;
#if defined(VERITY_TEST_HOOKS)

public:
    // The next acquire() issues this id when it is free (test hooks only).
    void forceNext(int id) { forced_.push_back(id); }

private:
    std::deque<int> forced_;
#endif
};

} // namespace verity::net
