#include "golden.h"

#include <compat/SysUtils.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

using verity::test::Golden;

namespace {

constexpr int kYear = 2026;
constexpr int kMonth = 11;
constexpr int kDay = 24;
constexpr int kHour = 13;
constexpr int kMinute = 5;
constexpr int kSecond = 7;
constexpr int kMsec = 89;

System::TDateTime sample()
{
    return System::TDateTime(Sysutils::EncodeDate(kYear, kMonth, kDay).val +
                             Sysutils::EncodeTime(kHour, kMinute, kSecond, kMsec).val);
}

// Restores the VCL locale globals a test changes.
class DateFormats : public ::testing::Test {
protected:
    void TearDown() override
    {
        Sysutils::ShortDateFormat = "M/d/yyyy";
        Sysutils::DateSeparator = '/';
    }
};

void fixedClock(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec)
{
    year = kYear;
    month = kMonth;
    day = kDay;
    hour = kHour;
    min = kMinute;
    sec = kSecond;
    msec = kMsec;
}

} // namespace

TEST(DateTime, EncodeMatchesBcb5)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", sample().val);
    EXPECT_EQ(std::string(buf), Golden("datetime_value"));
}

TEST(DateTime, TimeStampMatchesBcb5)
{
    Sysutils::TTimeStamp ts = Sysutils::DateTimeToTimeStamp(sample());
    EXPECT_EQ(std::to_string(ts.Time), Golden("ts_time"));
    EXPECT_EQ(std::to_string(ts.Date), Golden("ts_date"));
    ts = Sysutils::DateTimeToTimeStamp(Sysutils::EncodeDate(kYear, 1, 1));
    EXPECT_EQ(std::to_string(ts.Time), Golden("ts_midnight_time"));
    EXPECT_EQ(std::to_string(ts.Date), Golden("ts_midnight_date"));
    constexpr int kOldYear = 1850;
    constexpr int kOldMonth = 6;
    constexpr int kOldDay = 15;
    constexpr int kOldHour = 6;
    ts = Sysutils::DateTimeToTimeStamp(System::TDateTime(Sysutils::EncodeDate(kOldYear, kOldMonth, kOldDay).val +
                                                         Sysutils::EncodeTime(kOldHour, 0, 0, 0).val));
    EXPECT_EQ(std::to_string(ts.Time), Golden("ts_old_time"));
    EXPECT_EQ(std::to_string(ts.Date), Golden("ts_old_date"));
}

TEST_F(DateFormats, DefaultFormatsMatchBcb5)
{
    EXPECT_EQ(Sysutils::DateToStr(sample()).str(), Golden("datetostr_default"));
    EXPECT_EQ(Sysutils::TimeToStr(sample()).str(), Golden("timetostr_default"));
    EXPECT_EQ(Sysutils::TimeToStr(Sysutils::EncodeTime(0, 4, 5, 0)).str(), Golden("timetostr_am"));
    EXPECT_EQ(Sysutils::TimeToStr(Sysutils::EncodeTime(12, 0, 0, 0)).str(), Golden("timetostr_noon"));
    EXPECT_EQ(sample().DateString().str(), Golden("datestring_default"));
}

TEST_F(DateFormats, ServerDateFormatMatchesBcb5)
{
    // Packets::Packets sets DateSeparator = 47 and ShortDateFormat = "yyyy/mm/dd".
    constexpr char kSlash = 47;
    Sysutils::DateSeparator = kSlash;
    Sysutils::ShortDateFormat = "yyyy/mm/dd";
    EXPECT_EQ(Sysutils::DateToStr(sample()).str(), Golden("datetostr_server"));
    EXPECT_EQ(sample().DateString().str(), Golden("datestring_server"));
    EXPECT_EQ(Sysutils::FormatDateTime("d-m-yy h:nn:ss hh mm", sample()).str(), Golden("formatdatetime_mix"));
}

TEST(DateTime, DecodeRoundTrips)
{
    unsigned short y = 0;
    unsigned short m = 0;
    unsigned short d = 0;
    Sysutils::DecodeDate(sample(), y, m, d);
    EXPECT_EQ(y, kYear);
    EXPECT_EQ(m, kMonth);
    EXPECT_EQ(d, kDay);
    unsigned short h = 0;
    unsigned short mi = 0;
    unsigned short s = 0;
    unsigned short ms = 0;
    Sysutils::DecodeTime(sample(), h, mi, s, ms);
    EXPECT_EQ(h, kHour);
    EXPECT_EQ(mi, kMinute);
    EXPECT_EQ(s, kSecond);
    EXPECT_EQ(ms, kMsec);
}

TEST(DateTime, NowUsesTheInstalledClock)
{
    Sysutils::SetLocalClock(fixedClock);
    EXPECT_EQ(Sysutils::Now().val, sample().val);
    Sysutils::SetLocalClock(nullptr);
    EXPECT_GT(Sysutils::Now().val, sample().val - 365.0 * 100);
}

// S-NOW: on the original's host GetLocalTime advanced only at the system tick (15.625 ms), so Now() read whole steps.
TEST(DateTime, QuantizeRoundsDownToWholeSteps)
{
    constexpr double kStepMs = 15.625;
    EXPECT_EQ(Sysutils::QuantizeClockMicros(0, kStepMs), 0);
    EXPECT_EQ(Sysutils::QuantizeClockMicros(15624, kStepMs), 0);
    EXPECT_EQ(Sysutils::QuantizeClockMicros(15625, kStepMs), 15625);
    EXPECT_EQ(Sysutils::QuantizeClockMicros(1000000, kStepMs), 1000000); // 64 steps a second
    EXPECT_EQ(Sysutils::QuantizeClockMicros(1015624, kStepMs), 1000000);
    EXPECT_EQ(Sysutils::QuantizeClockMicros(-1, kStepMs), -15625);
    EXPECT_EQ(Sysutils::QuantizeClockMicros(123456789, 0.0), 123456789); // 0: as read
}

TEST(DateTime, NowReadsWholeStepsOfTheSystemClock)
{
    constexpr double kStepMs = 15.625;
    constexpr double kMsPerDay = 86400000.0;
    Sysutils::SetClockResolution(kStepMs);
    const double first = Sysutils::Now().val;
    double last = first;
    int changes = 0;
    // over about 100 ms: every new reading is at least one whole step after the last
    for (int i = 0; i < 200000 && changes < 6; ++i) {
        const double now = Sysutils::Now().val;
        if (now != last) {
            EXPECT_GE((now - last) * kMsPerDay, kStepMs - 1.0); // whole ms in a TDateTime: 15 or 16
            last = now;
            ++changes;
        }
    }
    Sysutils::SetClockResolution(0.0);
    EXPECT_GE(last, first);
}
