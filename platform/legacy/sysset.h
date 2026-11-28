// <sysset.h> of C++Builder 5: Set<T, minEl, maxEl>, the C++ face of a Pascal `set of` type (TFontStyles,
// TShiftState, TMsgDlgButtons, TBorderIcons).
//
// Kept from the original: operator<< and operator>> add or remove an element in place and return *this, and an
// element outside [minEl, maxEl] is ignored. A VCL property such as TForm::BorderIcons hands out a copy, so
// `BorderIcons >> biMaximize` changes only that copy (SEMANTICS.md #19).
#pragma once

#include <bitset>
#include <cstddef>

template <class T, unsigned char minEl, unsigned char maxEl> class Set {
public:
    Set() = default;

    Set& operator<<(const T el)
    {
        if (InRange(el))
            bits_.set(Index(el));
        return *this;
    }

    Set& operator>>(const T el)
    {
        if (InRange(el))
            bits_.reset(Index(el));
        return *this;
    }

    bool Contains(const T el) const { return InRange(el) && bits_.test(Index(el)); }

    Set& Clear()
    {
        bits_.reset();
        return *this;
    }

    bool Empty() const { return bits_.none(); }

    Set operator+(const Set& rhs) const
    {
        Set result(*this);
        result.bits_ |= rhs.bits_;
        return result;
    }

    Set operator-(const Set& rhs) const
    {
        Set result(*this);
        result.bits_ &= ~rhs.bits_;
        return result;
    }

    Set operator*(const Set& rhs) const
    {
        Set result(*this);
        result.bits_ &= rhs.bits_;
        return result;
    }

    bool operator==(const Set& rhs) const { return bits_ == rhs.bits_; }
    bool operator!=(const Set& rhs) const { return bits_ != rhs.bits_; }

private:
    static constexpr std::size_t kSize = static_cast<std::size_t>(maxEl) - minEl + 1;

    static bool InRange(const T el)
    {
        const int value = static_cast<int>(el);
        return value >= minEl && value <= maxEl;
    }
    static std::size_t Index(const T el) { return static_cast<std::size_t>(static_cast<int>(el) - minEl); }

    std::bitset<kSize> bits_;
};
