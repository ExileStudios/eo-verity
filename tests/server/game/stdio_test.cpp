// ADAPTATIONS.md A-STDIO: the units write their logs with `fp = fopen(...); fprintf(fp, ...); fclose(fp);` and never
// check fp (MainForm.cpp boot.log and error.log, Packets.cpp error.log and the chat logs). When the file cannot be
// opened, BCB5's fprintf faulted in its stream lock (EAccessViolation, which the unit's catch or HandleException
// took, and the server ran on) and its fclose returned EOF; the MSVC CRT ends the process instead and glibc faults.
// These tests are compiled as the units are (the legacy prelude, VERITY_LEGACY_STDIO), so they call what the units do.
#include <gtest/gtest.h>

#include <cstdio>

TEST(LegacyStdio, ALogInAMissingFolderRaisesAnAccessViolationAsBcb5Did)
{
    FILE* fp = fopen("verity_stdio_test_no_such_folder/chat01.log", "a");
    if (fp != nullptr) {
        fclose(fp);
        FAIL() << "the folder should not exist";
    }
    EXPECT_THROW(fprintf(fp, "%s", "a chat line\n"), Sysutils::EAccessViolation);
    EXPECT_EQ(fclose(fp), EOF);
}

TEST(LegacyStdio, AnOpenStreamIsWrittenAndClosedAsBefore)
{
    const char* path = "verity_stdio_test_written.log";
    remove(path);
    FILE* fp = fopen(path, "a");
    if (fp == nullptr) {
        FAIL() << "cannot create " << path;
    }
    EXPECT_EQ(fprintf(fp, "%s", "line"), 4); // no newline: text mode writes the same bytes everywhere
    EXPECT_EQ(fclose(fp), 0);
    fp = fopen(path, "rb");
    if (fp == nullptr) {
        FAIL() << "cannot open " << path;
    }
    char text[16] = {};
    EXPECT_EQ(std::fread(text, 1, sizeof text, fp), 4u);
    EXPECT_STREQ(text, "line");
    EXPECT_EQ(fclose(fp), 0);
    EXPECT_EQ(remove(path), 0);
}
