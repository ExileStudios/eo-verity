// AnsiString: the C++Builder 5 VCL string, rebuilt on std::string.
//
// Semantics follow BCB5 dstring.h / DSTRING.CPP and the Delphi 5 System unit (_LStrInsert, _LStrDelete, _LStrPos,
// _LStrCopy, _LStrSetLength): 1-based indexing with a range check that throws ERangeError, index clamping in
// Insert/Delete/SubString, byte-wise unsigned comparison. Copy-on-write is replaced by value semantics; see
// docs/server/SEMANTICS.md (S-ANSI) for why that is not observable.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace System {

class AnsiString {
public:
    AnsiString() = default;
    AnsiString(const char* src); // NOLINT(google-explicit-constructor): VCL implicit conversion
    AnsiString(const char* src, unsigned int len);
    AnsiString(char src);               // NOLINT(google-explicit-constructor)
    AnsiString(short src);              // NOLINT(google-explicit-constructor)
    AnsiString(unsigned short src);     // NOLINT(google-explicit-constructor)
    AnsiString(int src);                // NOLINT(google-explicit-constructor)
    AnsiString(unsigned int src);       // NOLINT(google-explicit-constructor)
    AnsiString(long src);               // NOLINT(google-explicit-constructor)
    AnsiString(unsigned long src);      // NOLINT(google-explicit-constructor)
    AnsiString(long long src);          // NOLINT(google-explicit-constructor)
    AnsiString(unsigned long long src); // NOLINT(google-explicit-constructor)
    AnsiString(double src);             // NOLINT(google-explicit-constructor)
    explicit AnsiString(std::string_view src) : data_(src) {}

    AnsiString& operator+=(const AnsiString& rhs);
    AnsiString operator+(const AnsiString& rhs) const;

    // Hidden friends with both sides converting, so "abc" == s, s == "abc" and a Property<AnsiString> == "abc" all
    // resolve the way BCB5 resolved them. Byte-wise, unsigned (char_traits<char> compares as unsigned char).
    friend bool operator==(const AnsiString& lhs, const AnsiString& rhs) { return lhs.data_ == rhs.data_; }
    friend bool operator!=(const AnsiString& lhs, const AnsiString& rhs) { return lhs.data_ != rhs.data_; }
    friend bool operator<(const AnsiString& lhs, const AnsiString& rhs) { return lhs.data_.compare(rhs.data_) < 0; }
    friend bool operator>(const AnsiString& lhs, const AnsiString& rhs) { return lhs.data_.compare(rhs.data_) > 0; }
    friend bool operator<=(const AnsiString& lhs, const AnsiString& rhs) { return !(lhs > rhs); }
    friend bool operator>=(const AnsiString& lhs, const AnsiString& rhs) { return !(lhs < rhs); }
    int AnsiCompare(const AnsiString& rhs) const;
    int AnsiCompareIC(const AnsiString& rhs) const;

    // 1-based; throws Sysutils::ERangeError outside 1..Length().
    char operator[](int idx) const;
    char& operator[](int idx);

    // Never null: an empty string gives "". Writable like the VCL's (non-const char*).
    char* c_str() const;
    void* data() const;
    int Length() const { return static_cast<int>(data_.size()); }
    bool IsEmpty() const { return data_.empty(); }

    AnsiString& Insert(const AnsiString& str, int index);
    AnsiString& Delete(int index, int count);
    AnsiString& SetLength(int newLength);
    int Pos(const AnsiString& subStr) const;
    AnsiString SubString(int index, int count) const;
    AnsiString LowerCase() const; // AnsiLowerCase: Windows-1252 letters too
    AnsiString UpperCase() const; // AnsiUpperCase
    AnsiString Trim() const;
    AnsiString TrimLeft() const;
    AnsiString TrimRight() const;
    int ToInt() const;
    int ToIntDef(int defaultValue) const;
    int LastDelimiter(const AnsiString& delimiters) const;
    bool IsDelimiter(const AnsiString& delimiters, int index) const;
    AnsiString& Unique() { return *this; }

    static AnsiString StringOfChar(char ch, int count);
    static AnsiString IntToHex(int value, int digits);

    // New-code helpers (not in the VCL).
    const std::string& str() const { return data_; }
    std::string_view view() const { return data_; }

private:
    void ThrowIfOutOfRange(int idx) const;
    mutable std::string data_;
};

AnsiString operator+(const char* lhs, const AnsiString& rhs);

using String = AnsiString;

} // namespace System
