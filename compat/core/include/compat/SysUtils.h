// The subset of the Delphi 5 / C++Builder 5 SysUtils unit the original code uses: exceptions, number and case
// conversion, the file handle functions, and the date and time types.
//
// Each function follows SYSUTILS.PAS / SYSTEM.PAS of BCB5 RTM; differences are listed in docs/server/SEMANTICS.md.
#pragma once

#include <compat/AnsiString.h>

#include <cstdint>
#include <exception>

namespace Sysutils {

using System::AnsiString;

// VCL exceptions. Thrown by value and caught by reference, as C++Builder code does.
class Exception : public std::exception {
public:
    explicit Exception(const AnsiString& msg) : Message(msg) {}
    const char* what() const noexcept override { return Message.c_str(); }
    AnsiString Message; // NOLINT(misc-non-private-member-variables-in-classes): VCL field
};

class ERangeError : public Exception {
public:
    using Exception::Exception;
};

class EConvertError : public Exception {
public:
    using Exception::Exception;
};

class EAccessViolation : public Exception {
public:
    using Exception::Exception;
};

// Message texts of the BCB5 resource strings that the ported code can show.
inline constexpr const char* kSRangeError = "Range check error";
inline constexpr const char* kSInvalidInteger = "'%s' is not a valid integer value";

// --- numbers ---------------------------------------------------------------------------------------------------
AnsiString IntToStr(int value);
AnsiString IntToStr(long long value);
// The VCL has only the int and __int64 overloads; BCB5 resolves an unsigned 32-bit argument (`(DWORD)x`) to the
// int one, so (DWORD)-1 prints "-1" (measured on BCB5 RTM: tests/server/golden). SEMANTICS.md S-FMT.
AnsiString IntToStr(unsigned int value);
AnsiString IntToStr(unsigned long value);
// A long is 32 bits in BCB5, which resolves it to the int overload (the 0.3 clients pass long counters).
AnsiString IntToStr(long value);
AnsiString IntToHex(int value, int digits);
AnsiString IntToHex(long long value, int digits);

// Delphi Val(): leading blanks, sign, '$'/'x'/'0x' hex, no trailing characters. Returns 0 in `code` on success,
// else the 1-based position of the error.
int ValLong(const AnsiString& s, int& code);
int StrToInt(const AnsiString& s); // throws EConvertError
int StrToIntDef(const AnsiString& s, int defaultValue);

// --- case and trimming -------------------------------------------------------------------------------------------
AnsiString LowerCase(const AnsiString& s);     // ASCII only
AnsiString UpperCase(const AnsiString& s);     // ASCII only
AnsiString AnsiLowerCase(const AnsiString& s); // Windows-1252 letters as well
AnsiString AnsiUpperCase(const AnsiString& s);
int AnsiCompareStr(const AnsiString& a, const AnsiString& b);
int AnsiCompareText(const AnsiString& a, const AnsiString& b);
AnsiString Trim(const AnsiString& s);
AnsiString TrimLeft(const AnsiString& s);
AnsiString TrimRight(const AnsiString& s);
int LastDelimiter(const AnsiString& delimiters, const AnsiString& s);
bool IsDelimiter(const AnsiString& delimiters, const AnsiString& s, int index);
AnsiString FloatToStr(double value);

// --- file handles (FileOpen and friends) ---------------------------------------------------------------------------
inline constexpr unsigned int fmOpenRead = 0x0000;
inline constexpr unsigned int fmOpenWrite = 0x0001;
inline constexpr unsigned int fmOpenReadWrite = 0x0002;
inline constexpr unsigned int fmShareDenyNone = 0x0040;

// Returns -1 when the file cannot be opened, like INVALID_HANDLE_VALUE.
int FileOpen(const AnsiString& fileName, unsigned int mode);
int FileCreate(const AnsiString& fileName);
// Origin 0 = begin, 1 = current, 2 = end. Returns the new position, or -1.
int FileSeek(int handle, int offset, int origin);
int FileRead(int handle, void* buffer, unsigned int count);
int FileWrite(int handle, const void* buffer, unsigned int count);
void FileClose(int handle);
bool FileExists(const AnsiString& fileName);

// --- date and time ---------------------------------------------------------------------------------------------------
inline constexpr int kMSecsPerDay = 86400000;
inline constexpr int kDateDelta = 693594; // days from 0001-01-01 to 1899-12-30

struct TTimeStamp {
    int Time; // milliseconds since midnight
    int Date; // days since 0001-01-01, plus one
};

} // namespace Sysutils

namespace System {

// Days since 1899-12-30 in the integer part, the time of day in the fraction.
class TDateTime {
public:
    TDateTime() = default;
    TDateTime(double value) : val(value) {} // NOLINT(google-explicit-constructor): VCL implicit conversion
    operator double() const { return val; } // NOLINT(google-explicit-constructor)
    AnsiString DateString() const;
    AnsiString TimeString() const;
    AnsiString DateTimeString() const;
    double val = 0.0; // NOLINT(misc-non-private-member-variables-in-classes): VCL field name
};

} // namespace System

namespace Sysutils {

using System::TDateTime;

TDateTime Now();
TDateTime Date();
TDateTime Time();
TDateTime EncodeDate(int year, int month, int day);
TDateTime EncodeTime(int hour, int min, int sec, int msec);
void DecodeDate(TDateTime date, unsigned short& year, unsigned short& month, unsigned short& day);
void DecodeTime(TDateTime time, unsigned short& hour, unsigned short& min, unsigned short& sec, unsigned short& msec);
TTimeStamp DateTimeToTimeStamp(TDateTime dateTime);
TDateTime TimeStampToDateTime(const TTimeStamp& timeStamp);
AnsiString DateToStr(TDateTime date);
AnsiString TimeToStr(TDateTime time);
AnsiString DateTimeToStr(TDateTime dateTime);
AnsiString FormatDateTime(const AnsiString& format, TDateTime dateTime);

// The SysUtils locale globals DateToStr and TimeToStr use; code may assign them, as the original does. Defaults
// are the en-US Windows formats the original logs show ("10/1/2026 5:38:24 PM"). In a format, '/' prints
// DateSeparator and ':' prints TimeSeparator. Main-thread use only, as in the VCL.
extern AnsiString ShortDateFormat; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): VCL global
extern AnsiString LongTimeFormat;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
extern char DateSeparator;         // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
extern char TimeSeparator;         // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
extern AnsiString TimeAMString;    // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
extern AnsiString TimePMString;    // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

int AnsiPos(const AnsiString& substr, const AnsiString& s);

// The clock behind Now(). Tests install a fixed or stepped clock; nullptr restores the system clock.
using LocalClockFn = void (*)(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec);
void SetLocalClock(LocalClockFn clock);

// The system clock's step (S-NOW): GetLocalTime advanced only at the system tick on the original's host, so Now()
// read whole steps of it. 0 (the default) reads the clock as it is; a step in ms (15.625) rounds every reading down
// to a multiple of it. An installed clock (SetLocalClock) is read as it is.
void SetClockResolution(double stepMs);
// A reading in microseconds since the epoch, rounded down to the step (0: unchanged).
std::int64_t QuantizeClockMicros(std::int64_t micros, double stepMs);

} // namespace Sysutils
