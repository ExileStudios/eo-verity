// Borland/RogueWave <vector.h> as BCB5 had it for the 0.3 units: the standard vector, with T * as its iterator.
//
// BCB5's vector<T>::iterator was a plain T *, and the 0.3.29K units lean on it: `Player *i = players.begin()`, a
// function that returns `items.begin()` as an `InventoryItem *`, and so on, in about 40 places. This vector is the
// standard one with that iterator, so the units compile as written. The 0.0.28 tree keeps compat's <vector.h>
// (std::vector itself): this folder is only on the 0.3 target's include path.
//
// It is a std::vector underneath, so code outside the game takes it as `std::vector<T>&`. Only the members the
// 0.3 units use take or return an iterator here; the rest are std::vector's own.
#pragma once
#include <iterator>
#include <memory>
#include <vector>

template <class T, class Allocator = std::allocator<T>> class vector : public std::vector<T, Allocator> {
    using Base = std::vector<T, Allocator>;

public:
    using iterator = T*;
    using const_iterator = const T*;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    using Base::Base;

    iterator begin() noexcept { return Base::data(); }
    const_iterator begin() const noexcept { return Base::data(); }
    iterator end() noexcept { return Base::data() + Base::size(); }
    const_iterator end() const noexcept { return Base::data() + Base::size(); }
    reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }

    iterator insert(const_iterator position, const T& value)
    {
        const auto index = position - begin();
        Base::insert(Base::begin() + index, value);
        return begin() + index;
    }

    iterator erase(const_iterator position)
    {
        const auto index = position - begin();
        Base::erase(Base::begin() + index);
        return begin() + index;
    }

    iterator erase(const_iterator first, const_iterator last)
    {
        const auto index = first - begin();
        Base::erase(Base::begin() + index, Base::begin() + (last - begin()));
        return begin() + index;
    }
};
