#include <compat/AnsiString.h>
#include <compat/SysUtils.h>

#include <algorithm>
#include <cstring>

namespace System {

// LStrFromPChar: a null pointer gives the empty string; the text ends at the first NUL.
AnsiString::AnsiString(const char* src) : data_(src != nullptr ? src : "") {}

// Copies len bytes (the sign bit ignored), NULs included.
AnsiString::AnsiString(const char* src, unsigned int len)
{
    const unsigned int n = len & 0x7FFFFFFFU;
    if (n > 0 && src != nullptr) {
        data_.assign(src, n);
    }
}

// sprintf("%c"): always one character, even NUL.
AnsiString::AnsiString(char src) : data_(1, src) {}
AnsiString::AnsiString(short src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(unsigned short src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(int src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(unsigned int src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(long src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(unsigned long src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(long long src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(unsigned long long src) : data_(std::to_string(src)) {}
AnsiString::AnsiString(double src) : AnsiString(Sysutils::FloatToStr(src)) {}

AnsiString& AnsiString::operator+=(const AnsiString& rhs)
{
    data_ += rhs.data_;
    return *this;
}

AnsiString AnsiString::operator+(const AnsiString& rhs) const
{
    AnsiString tmp(*this);
    tmp.data_ += rhs.data_;
    return tmp;
}

AnsiString operator+(const char* lhs, const AnsiString& rhs)
{
    AnsiString tmp(lhs);
    tmp += rhs;
    return tmp;
}

int AnsiString::AnsiCompare(const AnsiString& rhs) const
{
    return Sysutils::AnsiCompareStr(*this, rhs);
}
int AnsiString::AnsiCompareIC(const AnsiString& rhs) const
{
    return Sysutils::AnsiCompareText(*this, rhs);
}

void AnsiString::ThrowIfOutOfRange(int idx) const
{
    if (idx < 1 || idx > Length()) {
        throw Sysutils::ERangeError(Sysutils::kSRangeError);
    }
}

char AnsiString::operator[](int idx) const
{
    ThrowIfOutOfRange(idx);
    return data_[static_cast<std::size_t>(idx - 1)];
}

char& AnsiString::operator[](int idx)
{
    ThrowIfOutOfRange(idx);
    return data_[static_cast<std::size_t>(idx - 1)];
}

char* AnsiString::c_str() const
{
    return data_.data();
}
void* AnsiString::data() const
{
    return data_.empty() ? nullptr : data_.data();
}

// _LStrInsert: index clamped to 1..Length()+1; an empty source does nothing.
AnsiString& AnsiString::Insert(const AnsiString& str, int index)
{
    if (str.data_.empty()) {
        return *this;
    }
    int at = index - 1;
    at = std::max(at, 0);
    at = std::min(at, Length());
    data_.insert(static_cast<std::size_t>(at), str.data_);
    return *this;
}

// _LStrDelete: nothing when index is outside 1..Length() or count <= 0; count clipped to the end.
AnsiString& AnsiString::Delete(int index, int count)
{
    const int at = index - 1;
    if (data_.empty() || at < 0 || at >= Length() || count <= 0) {
        return *this;
    }
    const int n = std::min(count, Length() - at);
    data_.erase(static_cast<std::size_t>(at), static_cast<std::size_t>(n));
    return *this;
}

// _LStrSetLength: keeps the head; grown bytes are zero here (the VCL left them uninitialised, SEMANTICS.md
// S-UNINIT); a length of 0 or less empties the string.
AnsiString& AnsiString::SetLength(int newLength)
{
    if (newLength <= 0) {
        data_.clear();
    } else {
        data_.resize(static_cast<std::size_t>(newLength), '\0');
    }
    return *this;
}

// _LStrPos: 1-based position of the first match, 0 when absent or when either string is empty.
int AnsiString::Pos(const AnsiString& subStr) const
{
    if (subStr.data_.empty() || data_.empty()) {
        return 0;
    }
    const auto found = data_.find(subStr.data_);
    return found == std::string::npos ? 0 : static_cast<int>(found) + 1;
}

// _LStrCopy: empty for a bad index or a negative count; count clipped to the end.
AnsiString AnsiString::SubString(int index, int count) const
{
    if (index < 1 || index > Length() || count < 0) {
        return {};
    }
    const int n = std::min(Length() - index + 1, count);
    return AnsiString(std::string_view(data_).substr(static_cast<std::size_t>(index - 1), static_cast<std::size_t>(n)));
}

AnsiString AnsiString::LowerCase() const
{
    return Sysutils::AnsiLowerCase(*this);
}
AnsiString AnsiString::UpperCase() const
{
    return Sysutils::AnsiUpperCase(*this);
}
AnsiString AnsiString::Trim() const
{
    return Sysutils::Trim(*this);
}
AnsiString AnsiString::TrimLeft() const
{
    return Sysutils::TrimLeft(*this);
}
AnsiString AnsiString::TrimRight() const
{
    return Sysutils::TrimRight(*this);
}
int AnsiString::ToInt() const
{
    return Sysutils::StrToInt(*this);
}
int AnsiString::ToIntDef(int defaultValue) const
{
    return Sysutils::StrToIntDef(*this, defaultValue);
}
int AnsiString::LastDelimiter(const AnsiString& delimiters) const
{
    return Sysutils::LastDelimiter(delimiters, *this);
}
bool AnsiString::IsDelimiter(const AnsiString& delimiters, int index) const
{
    return Sysutils::IsDelimiter(delimiters, *this, index);
}

AnsiString AnsiString::StringOfChar(char ch, int count)
{
    AnsiString tmp;
    if (count > 0) {
        tmp.data_.assign(static_cast<std::size_t>(count), ch);
    }
    return tmp;
}

AnsiString AnsiString::IntToHex(int value, int digits)
{
    return Sysutils::IntToHex(value, digits);
}

} // namespace System
