// A VCL __property stand-in: a member object that reads through a getter and writes through a setter of its owner,
// so `socket->Active = true` and `if (query->Active)` keep their original spelling and side effects.
#pragma once

namespace compat {

template <class Owner, class T, T (Owner::*Get)() const, void (Owner::*Set)(T)> class Property {
public:
    explicit Property(Owner* owner) : owner_(owner) {}
    Property(const Property&) = delete;
    Property(Property&&) = delete;
    Property& operator=(Property&&) = delete;
    ~Property() = default;

    operator T() const { return (owner_->*Get)(); } // NOLINT(google-explicit-constructor)

    Property& operator=(T value)
    {
        (owner_->*Set)(value);
        return *this;
    }

    // `a->X = b->X` reads b's getter and calls a's setter, as the VCL did: a self-assignment runs both too, with the
    // setter's side effects, so it is not skipped.
    Property& operator=(const Property& other) // NOLINT(bugprone-unhandled-self-assignment): the VCL's semantics
    {
        (owner_->*Set)(static_cast<T>(other));
        return *this;
    }

    T get() const { return (owner_->*Get)(); }

    friend bool operator==(const Property& p, const T& v) { return p.get() == v; }
    friend bool operator!=(const Property& p, const T& v) { return p.get() != v; }

private:
    Owner* owner_;
};

} // namespace compat
