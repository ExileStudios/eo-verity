#include <compat/Classes.h>
#include <compat/Paths.h>

#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>

namespace Classes {

namespace {

AnsiString indexError(int index)
{
    return AnsiString(std::string_view("List index out of bounds (" + std::to_string(index) + ")"));
}

} // namespace

// --- TList ---------------------------------------------------------------------------------------------------------

int TList::Add(void* item)
{
    items_.push_back(item);
    return static_cast<int>(items_.size()) - 1;
}

void TList::Insert(int index, void* item)
{
    if (index < 0 || index > GetCount()) {
        throw EListError(indexError(index));
    }
    items_.insert(items_.begin() + index, item);
}

void TList::Delete(int index)
{
    if (index < 0 || index >= GetCount()) {
        throw EListError(indexError(index));
    }
    items_.erase(items_.begin() + index);
}

int TList::IndexOf(void* item) const
{
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (items_[i] == item) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int TList::Remove(void* item)
{
    const int i = IndexOf(item);
    if (i >= 0) {
        Delete(i);
    }
    return i;
}

void TList::Clear()
{
    items_.clear();
}

void*& TList::Get(int index)
{
    if (index < 0 || index >= GetCount()) {
        throw EListError(indexError(index));
    }
    return items_[static_cast<std::size_t>(index)];
}

void* TList::First() const
{
    return items_.empty() ? nullptr : items_.front();
}
void* TList::Last() const
{
    return items_.empty() ? nullptr : items_.back();
}

// --- TStringList ---------------------------------------------------------------------------------------------------

int TStringList::Add(const AnsiString& s)
{
    lines_.push_back(s);
    return static_cast<int>(lines_.size()) - 1;
}

void TStringList::Insert(int index, const AnsiString& s)
{
    if (index < 0 || index > GetCount()) {
        throw EStringListError(indexError(index));
    }
    lines_.insert(lines_.begin() + index, s);
}

void TStringList::Delete(int index)
{
    if (index < 0 || index >= GetCount()) {
        throw EStringListError(indexError(index));
    }
    lines_.erase(lines_.begin() + index);
}

void TStringList::Clear()
{
    lines_.clear();
}

int TStringList::IndexOf(const AnsiString& s) const
{
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (Sysutils::AnsiCompareText(lines_[i], s) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TStringList::Exchange(int index1, int index2)
{
    if (index1 < 0 || index1 >= GetCount()) {
        throw EStringListError(indexError(index1));
    }
    if (index2 < 0 || index2 >= GetCount()) {
        throw EStringListError(indexError(index2));
    }
    std::swap(lines_[static_cast<std::size_t>(index1)], lines_[static_cast<std::size_t>(index2)]);
}

// TStringList.QuickSort, step for step, so equal keys end up where Delphi put them.
void TStringList::Sort()
{
    if (lines_.size() < 2) {
        return;
    }
    auto cmp = [this](int a, int b) {
        return Sysutils::AnsiCompareText(lines_[static_cast<std::size_t>(a)], lines_[static_cast<std::size_t>(b)]);
    };
    auto swapItems = [this](int a, int b) {
        std::swap(lines_[static_cast<std::size_t>(a)], lines_[static_cast<std::size_t>(b)]);
    };
    std::function<void(int, int)> quickSort = [&](int left, int right) {
        int i = 0;
        do {
            i = left;
            int j = right;
            int p = static_cast<int>(static_cast<unsigned>(left + right) >> 1U);
            do {
                while (cmp(i, p) < 0) {
                    ++i;
                }
                while (cmp(j, p) > 0) {
                    --j;
                }
                if (i <= j) {
                    swapItems(i, j);
                    if (p == i) {
                        p = j;
                    } else if (p == j) {
                        p = i;
                    }
                    ++i;
                    --j;
                }
            } while (i <= j);
            if (left < j) {
                quickSort(left, j);
            }
            left = i;
        } while (i < right);
    };
    quickSort(0, GetCount() - 1);
}

AnsiString& TStringList::Get(int index)
{
    if (index < 0 || index >= GetCount()) {
        throw EStringListError(indexError(index));
    }
    return lines_[static_cast<std::size_t>(index)];
}

// TStrings.GetTextStr: every line followed by CR LF.
AnsiString TStringList::GetText() const
{
    std::string out;
    for (const auto& line : lines_) {
        out += line.str();
        out += "\r\n";
    }
    return AnsiString(std::string_view(out));
}

// TStrings.SetTextStr: a line ends at CR, LF or CR LF; the text ends at the first NUL (it is walked as a PChar).
void TStringList::SetText(const AnsiString& text)
{
    lines_.clear();
    const std::string& s = text.str();
    std::size_t i = 0;
    const std::size_t end = s.find('\0') == std::string::npos ? s.size() : s.find('\0');
    while (i < end) {
        std::size_t j = i;
        while (j < end && s[j] != '\r' && s[j] != '\n') {
            ++j;
        }
        lines_.emplace_back(std::string_view(s).substr(i, j - i));
        if (j < end && s[j] == '\r') {
            ++j;
        }
        if (j < end && s[j] == '\n') {
            ++j;
        }
        i = j;
    }
}

void TStringList::LoadFromFile(const AnsiString& fileName)
{
    std::ifstream in(compat::ResolvePath(fileName.str()), std::ios::binary);
    if (!in) {
        throw EFOpenError(AnsiString("Cannot open file ") + fileName);
    }
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    SetText(AnsiString(std::string_view(content)));
}

void TStringList::SaveToFile(const AnsiString& fileName)
{
    std::FILE* f = compat::PathFopen(fileName.c_str(), "wb");
    if (f == nullptr) {
        throw EFCreateError(AnsiString("Cannot create file ") + fileName);
    }
    const AnsiString text = GetText();
    std::fwrite(text.c_str(), 1, static_cast<std::size_t>(text.Length()), f);
    std::fclose(f);
}

} // namespace Classes
