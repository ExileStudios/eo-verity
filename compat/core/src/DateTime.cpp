#include <compat/SysUtils.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>

namespace Sysutils {

namespace {

constexpr int kMSecsPerSec = 1000;
constexpr int kSecsPerMin = 60;
constexpr int kMinsPerHour = 60;
constexpr int kMSecsPerMin = kMSecsPerSec * kSecsPerMin;
constexpr int kMSecsPerHour = kMSecsPerMin * kMinsPerHour;
constexpr int kNoonHour = 12;
constexpr int kDaysPer400Years = 146097;
constexpr int kDaysPer100Years = 36524;
constexpr int kDaysPer4Years = 1461;
constexpr int kDaysPerYear = 365;

LocalClockFn g_clock = nullptr;
std::atomic<double> g_stepMs{0.0};

bool isLeapYear(int year)
{
    return (year % 4 == 0) && (year % 100 != 0 || year % 400 == 0);
}

const std::array<int, 12>& dayTable(bool leap)
{
    static constexpr std::array<int, 12> kNormal{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    static constexpr std::array<int, 12> kLeap{31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return leap ? kLeap : kNormal;
}

void systemLocalClock(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec)
{
    const auto raw = std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
    const std::chrono::system_clock::time_point now{std::chrono::microseconds(
        QuantizeClockMicros(raw.time_since_epoch().count(), g_stepMs.load(std::memory_order_relaxed)))};
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % kMSecsPerSec;
    year = tm.tm_year + 1900;
    month = tm.tm_mon + 1;
    day = tm.tm_mday;
    hour = tm.tm_hour;
    min = tm.tm_min;
    sec = tm.tm_sec;
    msec = static_cast<int>(ms < 0 ? ms + kMSecsPerSec : ms);
}

std::string pad(int v, int width)
{
    std::string s = std::to_string(v);
    while (static_cast<int>(s.size()) < width) {
        s.insert(s.begin(), '0');
    }
    return s;
}

bool startsWithIC(const std::string& s, std::size_t i, const char* word)
{
    for (std::size_t k = 0; word[k] != 0; ++k) {
        if (i + k >= s.size()) {
            return false;
        }
        char a = s[i + k];
        if (a >= 'A' && a <= 'Z') {
            a = static_cast<char>(a - 'A' + 'a');
        }
        if (a != word[k]) {
            return false;
        }
    }
    return true;
}

} // namespace

// The VCL's locale globals, which the ported units read and assign by name: they stay globals, built before main.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
// NOLINTBEGIN(bugprone-throwing-static-initialization,cert-err58-cpp)
AnsiString ShortDateFormat = "M/d/yyyy";    // en-US LOCALE_SSHORTDATE
AnsiString LongTimeFormat = "h:mm:ss AMPM"; // en-US LOCALE_STIMEFORMAT "h:mm:ss tt"
char DateSeparator = '/';
char TimeSeparator = ':';
AnsiString TimeAMString = "AM";
AnsiString TimePMString = "PM";
// NOLINTEND(bugprone-throwing-static-initialization,cert-err58-cpp)
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

int AnsiPos(const AnsiString& substr, const AnsiString& s)
{
    return s.Pos(substr);
}

void SetLocalClock(LocalClockFn clock)
{
    g_clock = clock;
}

void SetClockResolution(double stepMs)
{
    g_stepMs.store(stepMs > 0.0 ? stepMs : 0.0, std::memory_order_relaxed);
}

std::int64_t QuantizeClockMicros(std::int64_t micros, double stepMs)
{
    constexpr double kMicrosPerMs = 1000.0;
    const auto step = static_cast<std::int64_t>(std::llround(stepMs * kMicrosPerMs));
    if (step <= 0) {
        return micros;
    }
    const std::int64_t rest = micros % step;
    return micros - (rest < 0 ? rest + step : rest);
}

TDateTime EncodeDate(int year, int month, int day)
{
    const auto& table = dayTable(isLeapYear(year));
    int d = day;
    for (int i = 0; i < month - 1; ++i) {
        d += table[static_cast<std::size_t>(i)];
    }
    const int y = year - 1;
    const int days = y * kDaysPerYear + y / 4 - y / 100 + y / 400 + d - kDateDelta;
    return TDateTime(static_cast<double>(days));
}

TDateTime EncodeTime(int hour, int min, int sec, int msec)
{
    const int ms = hour * kMSecsPerHour + min * kMSecsPerMin + sec * kMSecsPerSec + msec;
    return TDateTime(static_cast<double>(ms) / kMSecsPerDay);
}

// Now = EncodeDate(...) + EncodeTime(...), from the local clock with milliseconds, as GetLocalTime gives.
TDateTime Now()
{
    int y = 0;
    int mo = 0;
    int d = 0;
    int h = 0;
    int mi = 0;
    int s = 0;
    int ms = 0;
    (g_clock != nullptr ? g_clock : systemLocalClock)(y, mo, d, h, mi, s, ms);
    return TDateTime(EncodeDate(y, mo, d).val + EncodeTime(h, mi, s, ms).val);
}

TDateTime Date()
{
    return TDateTime(std::floor(Now().val));
}
TDateTime Time()
{
    const double n = Now().val;
    return TDateTime(n - std::floor(n));
}

// FLD; FMUL MSecsPerDay; FISTP (round to nearest); then a signed 64/32 division by MSecsPerDay.
TTimeStamp DateTimeToTimeStamp(TDateTime dateTime)
{
    const long double scaled = static_cast<long double>(dateTime.val) * kMSecsPerDay;
    const auto total = static_cast<std::int64_t>(std::llrint(static_cast<double>(scaled)));
    TTimeStamp ts{};
    if (total < 0) {
        const std::int64_t mag = -total;
        ts.Date = -static_cast<int>(mag / kMSecsPerDay) + kDateDelta;
        ts.Time = static_cast<int>(mag % kMSecsPerDay);
    } else {
        ts.Date = static_cast<int>(total / kMSecsPerDay) + kDateDelta;
        ts.Time = static_cast<int>(total % kMSecsPerDay);
    }
    return ts;
}

TDateTime TimeStampToDateTime(const TTimeStamp& timeStamp)
{
    const std::int64_t days = static_cast<std::int64_t>(timeStamp.Date) - kDateDelta;
    std::int64_t ms = days * kMSecsPerDay;
    ms = ms < 0 ? ms - timeStamp.Time : ms + timeStamp.Time;
    return TDateTime(static_cast<double>(ms) / kMSecsPerDay);
}

void DecodeDate(TDateTime date, unsigned short& year, unsigned short& month, unsigned short& day)
{
    const TTimeStamp ts = DateTimeToTimeStamp(date);
    int t = ts.Date;
    if (t <= 0) {
        year = month = day = 0;
        return;
    }
    --t;
    int y = 1;
    while (t >= kDaysPer400Years) {
        t -= kDaysPer400Years;
        y += 400;
    }
    int i = t / kDaysPer100Years;
    int dd = t % kDaysPer100Years;
    if (i == 4) {
        --i;
        dd += kDaysPer100Years;
    }
    y += i * 100;
    i = dd / kDaysPer4Years;
    dd = dd % kDaysPer4Years;
    y += i * 4;
    i = dd / kDaysPerYear;
    dd = dd % kDaysPerYear;
    if (i == 4) {
        --i;
        dd += kDaysPerYear;
    }
    y += i;
    const auto& table = dayTable(isLeapYear(y));
    int m = 1;
    while (dd >= table[static_cast<std::size_t>(m - 1)]) {
        dd -= table[static_cast<std::size_t>(m - 1)];
        ++m;
    }
    year = static_cast<unsigned short>(y);
    month = static_cast<unsigned short>(m);
    day = static_cast<unsigned short>(dd + 1);
}

void DecodeTime(TDateTime time, unsigned short& hour, unsigned short& min, unsigned short& sec, unsigned short& msec)
{
    const TTimeStamp ts = DateTimeToTimeStamp(time);
    int t = ts.Time;
    hour = static_cast<unsigned short>(t / kMSecsPerHour);
    t %= kMSecsPerHour;
    min = static_cast<unsigned short>(t / kMSecsPerMin);
    t %= kMSecsPerMin;
    sec = static_cast<unsigned short>(t / kMSecsPerSec);
    msec = static_cast<unsigned short>(t % kMSecsPerSec);
}

// The FormatDateTime letters the locale formats use: d dd m mm (minutes right after h) yy yyyy h hh n nn s ss
// AMPM am/pm a/p, '/' and ':' as themselves, text in quotes.
AnsiString FormatDateTime(const AnsiString& format, TDateTime dateTime)
{
    unsigned short y = 0;
    unsigned short mo = 0;
    unsigned short d = 0;
    unsigned short h = 0;
    unsigned short mi = 0;
    unsigned short s = 0;
    unsigned short ms = 0;
    DecodeDate(dateTime, y, mo, d);
    DecodeTime(dateTime, h, mi, s, ms);
    const std::string& f = format.str();
    bool twelve = false;
    for (std::size_t k = 0; k < f.size(); ++k) {
        if (startsWithIC(f, k, "ampm") || startsWithIC(f, k, "am/pm") || startsWithIC(f, k, "a/p")) {
            twelve = true;
        }
    }
    std::string out;
    bool lastWasHour = false;
    for (std::size_t i = 0; i < f.size();) {
        const char c = f[i];
        auto run = [&](char ch) {
            std::size_t n = 0;
            while (i + n < f.size() && (f[i + n] == ch || f[i + n] == static_cast<char>(ch - 'a' + 'A'))) {
                ++n;
            }
            return n;
        };
        const char lc = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if (lc == '"' || lc == '\'') {
            const std::size_t end = f.find(c, i + 1);
            out += f.substr(i + 1, (end == std::string::npos ? f.size() : end) - i - 1);
            i = end == std::string::npos ? f.size() : end + 1;
            continue;
        }
        if (startsWithIC(f, i, "ampm")) {
            out += (h < kNoonHour ? TimeAMString : TimePMString).str();
            i += 4;
            continue;
        }
        if (startsWithIC(f, i, "am/pm")) {
            out += h < kNoonHour ? "am" : "pm";
            i += 5;
            continue;
        }
        if (startsWithIC(f, i, "a/p")) {
            out += h < kNoonHour ? "a" : "p";
            i += 3;
            continue;
        }
        std::size_t n = 0;
        switch (lc) {
        case 'd':
            n = run('d');
            out += n >= 2 ? pad(d, 2) : std::to_string(d);
            lastWasHour = false;
            break;
        case 'y':
            n = run('y');
            out += n <= 2 ? pad(y % 100, 2) : pad(y, 4);
            lastWasHour = false;
            break;
        case 'm':
            n = run('m');
            if (lastWasHour) {
                out += n >= 2 ? pad(mi, 2) : std::to_string(mi);
            } else {
                out += n >= 2 ? pad(mo, 2) : std::to_string(mo);
            }
            lastWasHour = false;
            break;
        case 'h': {
            n = run('h');
            int hh = h;
            if (twelve) {
                hh = h % kNoonHour;
                if (hh == 0) {
                    hh = kNoonHour;
                }
            }
            out += n >= 2 ? pad(hh, 2) : std::to_string(hh);
            lastWasHour = true;
            break;
        }
        case 'n':
            n = run('n');
            out += n >= 2 ? pad(mi, 2) : std::to_string(mi);
            lastWasHour = false;
            break;
        case 's':
            n = run('s');
            out += n >= 2 ? pad(s, 2) : std::to_string(s);
            lastWasHour = false;
            break;
        case '/':
            out += DateSeparator;
            n = 1;
            break;
        case ':':
            out += TimeSeparator;
            n = 1;
            break;
        default:
            out += c;
            n = 1;
            break;
        }
        i += n;
    }
    return AnsiString(std::string_view(out));
}

AnsiString DateToStr(TDateTime date)
{
    return FormatDateTime(ShortDateFormat, date);
}

AnsiString TimeToStr(TDateTime time)
{
    return FormatDateTime(LongTimeFormat, time);
}

AnsiString DateTimeToStr(TDateTime dateTime)
{
    AnsiString s = DateToStr(dateTime);
    const double frac = dateTime.val - std::floor(dateTime.val);
    if (frac != 0.0) {
        s += AnsiString(" ") + TimeToStr(dateTime);
    }
    return s;
}

} // namespace Sysutils

namespace System {

AnsiString TDateTime::DateString() const
{
    return Sysutils::DateToStr(*this);
}
AnsiString TDateTime::TimeString() const
{
    return Sysutils::TimeToStr(*this);
}
AnsiString TDateTime::DateTimeString() const
{
    return Sysutils::DateTimeToStr(*this);
}

} // namespace System
