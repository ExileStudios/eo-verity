#include "verity/tools/OwnerOnlyFile.h"
#include "verity/tools/Text.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;

// The check is real: a file made the ordinary way takes its folder's access rules (on Windows the temporary folder's
// inherited entries, SYSTEM and Administrators among them; on POSIX the umask's group and other bits) and is not
// owner-only; one WriteOwnerOnlyFile made is, also when it replaces an ordinary one.
TEST(OwnerOnlyFile, OnlyAFileItWroteIsOwnerOnly)
{
    const verity::tools::test::Folder dir;
    const fs::path plain = dir.write("plain.txt", "x\n");
#if !defined(_WIN32)
    fs::permissions(plain, fs::perms::group_read | fs::perms::others_read, fs::perm_options::add);
#endif
    EXPECT_FALSE(verity::tools::IsOwnerOnlyFile(plain.string()));
    verity::tools::WriteOwnerOnlyFile(plain.string(), "secret\n", false);
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(plain.string()));
    std::ifstream in(plain);
    std::string line;
    std::getline(in, line);
    EXPECT_EQ(line, "secret");
    in.close();
    EXPECT_THROW(verity::tools::WriteOwnerOnlyFile(plain.string(), "other\n", true), std::runtime_error);
    EXPECT_FALSE(verity::tools::IsOwnerOnlyFile((dir.path() / "missing").string()));
}

// A path the system's code page cannot spell (Cyrillic and CJK under Windows-1252) is written, checked and made as
// any other. A replacement is whole: the file is made beside the old one, then put in its place, so a second name
// for the old file keeps the old bytes.
TEST(OwnerOnlyFile, APathOutsideTheCodePage)
{
    const verity::tools::test::Folder dir;
    const fs::path folder = dir.path() / fs::path(u8"Сервер 中");
    fs::create_directories(folder);
    const fs::path file = folder / "secret.txt";
    verity::tools::WriteOwnerOnlyFile(file, "one\n", true);
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(file));
    fs::create_hard_link(file, folder / "old.txt");
    verity::tools::WriteOwnerOnlyFile(file, "two\n", false);
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(file));
    std::ifstream now(file, std::ios::binary);
    std::ifstream old(folder / "old.txt", std::ios::binary);
    std::string a;
    std::string b;
    std::getline(now, a);
    std::getline(old, b);
    EXPECT_EQ(a, "two");
    EXPECT_EQ(b, "one");
    EXPECT_THROW(verity::tools::WriteOwnerOnlyFile(file, "three\n", true), std::runtime_error);
    verity::tools::CreateOwnerOnlyFile(folder / "empty.db");
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(folder / "empty.db"));
    std::size_t names = 0;
    for ([[maybe_unused]] const auto& entry : fs::directory_iterator(folder)) {
        ++names;
    }
    EXPECT_EQ(names, 3U); // no temporary file stays
}

// An empty owner-only file for a program to fill (SQLite, VACUUM INTO, a stream): what it writes keeps the rules.
TEST(OwnerOnlyFile, AnEmptyOneKeepsItsRulesAsItIsFilled)
{
    const verity::tools::test::Folder dir;
    const fs::path file = dir.path() / "backup.sql";
    verity::tools::CreateOwnerOnlyFile(file.string());
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(file.string()));
    EXPECT_EQ(verity::tools::ReadFile(file), "");
    // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
    std::ofstream(file, std::ios::binary | std::ios::trunc) << "INSERT ...\n";
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(file.string()));
    EXPECT_THROW(verity::tools::CreateOwnerOnlyFile(file.string()), std::runtime_error);
    EXPECT_FALSE(verity::tools::ReadFile(file).empty()); // a file that is there is left as it is
}

} // namespace
