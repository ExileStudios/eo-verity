// The release's archives: what each writer makes reads back the same, the tar's layout (folders first, pax only for
// a long name, whole records), and the readers' refusals.
#include "Archive.h"

#include <gtest/gtest.h>

#include <lzma.h>

namespace verity::release {
namespace {

const Files kFiles = {{"a.txt", "alpha\n"}, {"sub/b.bin", std::string("\0\1\2", 3)}, {"sub/deeper/c", ""}};

TEST(ReleaseArchive, AZipReadsBackItsFiles)
{
    const std::vector<Entry> entries = ReadZip(WriteZip("stem", kFiles, 1'700'000'000));
    ASSERT_EQ(entries.size(), 3U);
    EXPECT_EQ(entries[0].name, "stem/a.txt");
    EXPECT_EQ(entries[1].name, "stem/sub/b.bin");
    EXPECT_EQ(entries[1].data, kFiles.at("sub/b.bin"));
    EXPECT_EQ(entries[2].data, "");
}

TEST(ReleaseArchive, AZipBefore1980IsStampedAt1980)
{
    EXPECT_EQ(WriteZip("stem", kFiles, 0), WriteZip("stem", kFiles, 315532800));
    EXPECT_NE(WriteZip("stem", kFiles, 315532800), WriteZip("stem", kFiles, 315532802));
}

TEST(ReleaseArchive, AStoredZipEntryIsRead)
{
    // a one-file zip with the entry stored (method 0), as a zip writer stores an entry it does not compress
    std::string zip;
    auto u16 = [&](unsigned v) { zip += static_cast<char>(v & 0xFF), zip += static_cast<char>(v >> 8); };
    auto u32 = [&](std::uint32_t v) { u16(v & 0xFFFF), u16(v >> 16); };
    const std::string name = "s/x";
    const std::string data = "stored";
    u32(0x04034B50), u16(20), u16(0), u16(0), u16(0), u16(0), u32(Crc32(data)), u32(6), u32(6), u16(3), u16(0);
    zip += name + data;
    const auto central = static_cast<std::uint32_t>(zip.size());
    u32(0x02014B50), u16(20), u16(20), u16(0), u16(0), u16(0), u16(0), u32(Crc32(data)), u32(6), u32(6), u16(3);
    u16(0), u16(0), u16(0), u16(0), u32(0), u32(0);
    zip += name;
    const auto size = static_cast<std::uint32_t>(zip.size()) - central;
    u32(0x06054B50), u16(0), u16(0), u16(1), u16(1), u32(size), u32(central), u16(0);
    const std::vector<Entry> entries = ReadZip(zip);
    ASSERT_EQ(entries.size(), 1U);
    EXPECT_EQ(entries[0].data, "stored");
    zip[30 + 3] = 'S'; // the data no longer matches its CRC
    EXPECT_THROW(ReadZip(zip), ArchiveError);
    EXPECT_THROW(ReadZip("not a zip"), ArchiveError);
}

TEST(ReleaseArchive, ATarHasItsFoldersFirstAndWholeRecords)
{
    const std::string tar =
        WriteTar("stem", kFiles, 1'700'000'000, [](const std::string& path) { return path == "a.txt"; });
    EXPECT_EQ(tar.size() % 10240, 0U);
    const std::vector<Entry> entries = ReadTar(tar);
    std::vector<std::string> names;
    for (const Entry& entry : entries) {
        names.push_back(entry.name);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"stem", "stem/sub", "stem/sub/deeper", "stem/a.txt", "stem/sub/b.bin",
                                               "stem/sub/deeper/c"}));
    EXPECT_EQ(entries[0].kind, Entry::Kind::Folder);
    EXPECT_EQ(entries[4].data, kFiles.at("sub/b.bin"));
    EXPECT_EQ(tar.substr(100, 8), std::string("0000755\0", 8));
    EXPECT_EQ(tar.substr(3 * 512 + 100, 8), std::string("0000755\0", 8)); // a.txt, executable here
}

TEST(ReleaseArchive, ALongNameGetsAPaxHeader)
{
    const std::string longName(120, 'n');
    const std::string tar = WriteTar("stem", {{longName, "x"}}, 0, [](const std::string&) { return false; });
    const std::vector<Entry> entries = ReadTar(tar);
    ASSERT_EQ(entries.size(), 2U);
    EXPECT_EQ(entries[1].name, "stem/" + longName);
    EXPECT_EQ(entries[1].data, "x");
    EXPECT_EQ(tar.substr(512, 14), "././@PaxHeader");
    EXPECT_EQ(tar[512 + 156], 'x');
    EXPECT_EQ(tar.substr(1024, 4), "135 "); // the record counts its own length: 4 + "path=" + 125 + "\n"
}

TEST(ReleaseArchive, GzipReadsBackWithNoNameOrTime)
{
    const std::string data(100000, 'z');
    const std::string packed = Gzip(data);
    EXPECT_EQ(packed.substr(0, 10), std::string("\x1F\x8B\x08\x00\x00\x00\x00\x00\x02\xFF", 10));
    EXPECT_EQ(Gunzip(packed), data);
    EXPECT_EQ(Gunzip(packed + Gzip("more")), data + "more");
    EXPECT_THROW(Gunzip(packed.substr(0, packed.size() - 9)), ArchiveError);
    EXPECT_THROW(Gunzip("plain text, not gzip"), ArchiveError);
}

TEST(ReleaseArchive, XzReadsBack)
{
    const std::string data = "the font sources come as .tar.xz";
    std::string packed(lzma_stream_buffer_bound(data.size()), '\0');
    std::size_t size = 0;
    ASSERT_EQ(lzma_easy_buffer_encode(6, LZMA_CHECK_CRC64, nullptr, reinterpret_cast<const std::uint8_t*>(data.data()),
                                      data.size(), reinterpret_cast<std::uint8_t*>(packed.data()), &size,
                                      packed.size()),
              LZMA_OK);
    packed.resize(size);
    EXPECT_EQ(Unxz(packed), data);
    EXPECT_EQ(Unxz(packed + packed), data + data);
    EXPECT_THROW(Unxz("not xz"), ArchiveError);
}

TEST(ReleaseArchive, AnArArchiveReadsByMember)
{
    auto header = [](const std::string& name, std::size_t size) {
        std::string h = name;
        h.resize(16, ' ');
        h += std::string(32, ' ');
        std::string digits = std::to_string(size);
        digits.resize(10, ' ');
        return h + digits + "`\n";
    };
    const std::string ar = "!<arch>\n" + header("debian-binary", 4) + "2.0\n" + header("data.tar.xz/", 3) + "abc" +
                           "\n" + header("last", 1) + "z" + "\n";
    const std::vector<Entry> members = ReadAr(ar);
    ASSERT_EQ(members.size(), 3U);
    EXPECT_EQ(members[1].name, "data.tar.xz/");
    EXPECT_EQ(members[1].data, "abc");
    EXPECT_EQ(members[2].data, "z");
    EXPECT_THROW(ReadAr("not ar"), ArchiveError);
}

TEST(ReleaseArchive, AnArSizeBeyondThirtyTwoBitsIsCutShort)
{
    // 4294967297 is 2^32 + 1: a 32-bit size_t taken straight from the header would read one byte as the member
    std::string h = "data.tar.xz/";
    h.resize(48, ' ');
    const std::string ar = "!<arch>\n" + h + "4294967297" + "`\n" + "z\n";
    EXPECT_THROW(ReadAr(ar), ArchiveError);
}

} // namespace
} // namespace verity::release
