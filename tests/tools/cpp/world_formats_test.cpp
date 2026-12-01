// verity-worldtool's file formats (server/src/tools/world): the original's numbers as the converters use them, the
// client pubs and their parts, the server pubs as the loaders read them, and the part-name rule. The whole import on
// the fixture worlds is worldtool_program_tests', on the built program.
#include "tools/world/Files.h"
#include "tools/world/Pubs.h"
#include "tools/world/ServerPubs.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
namespace w = verity::tools::world;

namespace {

std::string bytes(std::initializer_list<int> values)
{
    std::string out;
    for (const int value : values) {
        out += static_cast<char>(value);
    }
    return out;
}

using Fields = std::map<std::size_t, std::pair<std::int64_t, int>>; // offset -> (value, width)

// world_fixture.h Record(): the name (and shout), then the fixed bytes, every field 0 except `fields`.
std::string record(const w::PubKind& kind, const std::string& name, const Fields& fields = {},
                   const std::string& shout = "")
{
    std::string fixed;
    for (std::size_t i = 0; i < kind.fixed; ++i) {
        fixed += w::EncodeField(0, 1);
    }
    for (const auto& [offset, field] : fields) {
        fixed.replace(offset, static_cast<std::size_t>(field.second), w::EncodeField(field.first, field.second));
    }
    std::string out = w::EncodeField(static_cast<std::int64_t>(name.size()), 1);
    if (kind.twoNames) {
        out += w::EncodeField(static_cast<std::int64_t>(shout.size()), 1);
    }
    return out + name + shout + fixed;
}

std::string header(const w::PubKind& kind, std::int64_t count)
{
    std::string out = kind.Magic();
    out += w::EncodeField(7, 2);
    out += w::EncodeField(9, 2);
    out += w::EncodeField(count, 2);
    out += w::EncodeField(1, 1);
    return out;
}

// world_fixture.h WritePub(): one file, or parts of `perFile` records, each with the same header.
void writePub(const fs::path& folder, const std::string& fileName, const w::PubKind& kind,
              const std::vector<std::string>& records, std::size_t perFile = 0)
{
    fs::create_directories(folder);
    const std::string head = header(kind, static_cast<std::int64_t>(records.size()));
    const std::size_t per = perFile == 0 ? std::max<std::size_t>(records.size(), 1) : perFile;
    const std::size_t at = fileName.find("001");
    int number = 1;
    for (std::size_t start = 0; start < std::max<std::size_t>(records.size(), 1); start += per, ++number) {
        std::string name = fileName;
        if (number > 1) {
            std::string digits = std::to_string(number);
            digits.insert(0, 3 - digits.size(), '0');
            name = fileName.substr(0, at) + digits + fileName.substr(at + 3);
        }
        std::string data = head;
        for (std::size_t i = start; i < std::min(start + per, records.size()); ++i) {
            data += records[i];
        }
        w::WriteBytes(folder / name, data);
    }
}

std::string generic(const fs::path& path)
{
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

class TempFolder : public ::testing::Test {
protected:
    void SetUp() override
    {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        root_ = fs::temp_directory_path() /
                (std::string("verity-world-formats-") + info->test_suite_name() + "-" + info->name());
        fs::remove_all(root_);
        fs::create_directories(root_);
    }
    void TearDown() override
    {
        std::error_code error;
        fs::remove_all(root_, error);
    }
    fs::path root_;
};

const w::PubKind& eifKind()
{
    return w::PubKindNamed("eif");
}
const w::PubKind& ecfKind()
{
    return w::PubKindNamed("ecf");
}

} // namespace

// NumberTest

TEST(WorldNumber, RoundTripAndLimits)
{
    for (int width = 1; width <= 4; ++width) {
        for (const std::int64_t value :
             {std::int64_t{0}, std::int64_t{1}, std::int64_t{252}, std::int64_t{253}, w::FieldMax(width)}) {
            if (value <= w::FieldMax(width)) {
                EXPECT_EQ(w::DecodeField(w::EncodeField(value, width)), value);
            }
        }
    }
    EXPECT_EQ(w::EncodeField(0, 2), bytes({1, 254}));
    EXPECT_EQ(w::EncodeField(253, 2), bytes({1, 2}));
    EXPECT_EQ(w::FieldMax(1), 252);
    EXPECT_EQ(w::FieldMax(2), 64008);
    EXPECT_EQ(w::FieldMax(3), 16194276);
    EXPECT_THROW(w::EncodeField(253, 1), std::out_of_range);
    EXPECT_THROW(w::EncodeField(-1, 2), std::out_of_range);
}

TEST(WorldNumber, DecodeStopsAt254And0)
{
    EXPECT_EQ(w::DecodeField(bytes({5, 254, 9})), 4);
    EXPECT_EQ(w::DecodeField(bytes({5, 0, 9})), 4);
    EXPECT_EQ(w::DecodeField(""), 0);
}

// PubTest

using WorldPub = TempFolder;

TEST_F(WorldPub, Classes250APart)
{
    const auto folder = root_ / "classes";
    std::vector<std::string> records;
    records.reserve(600);
    for (int i = 0; i < 600; ++i) {
        records.push_back(record(ecfKind(), "C" + std::to_string(i)));
    }
    writePub(folder, "dat001.ecf", ecfKind(), records);
    const w::Pub pub = w::ReadSourcePub(ecfKind(), folder / "dat001.ecf");
    EXPECT_EQ(w::SplitPub(pub).size(), 3U);
    const auto out = root_ / "classes-out";
    fs::create_directories(out);
    const auto written = w::WritePubParts(pub, out);
    ASSERT_EQ(written.size(), 3U);
    EXPECT_EQ(written[2].first, "dat003.ecf");
    EXPECT_TRUE(w::CheckPubParts(out).empty());
}

TEST_F(WorldPub, CheckPartsIsTheServersRule)
{
    const auto folder = root_ / "pub03";
    writePub(folder, "dat001.eif", eifKind(), std::vector<std::string>(1000, record(eifKind(), "x")));
    auto problems = w::CheckPubParts(folder);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].find("1000 records, and the 0.0.28 client reads 900"), std::string::npos);
    writePub(folder, "dat001.eif", eifKind(), std::vector<std::string>(800, record(eifKind(), "x")), 400);
    problems = w::CheckPubParts(folder);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].find("400 records"), std::string::npos); // a part before the last must be full
    std::string first = w::ReadBytes(folder / "dat001.eif");
    first.replace(7, 2, w::EncodeField(900, 2)); // a count past what the parts hold
    w::WriteBytes(folder / "dat001.eif", first);
    fs::remove(folder / "dat002.eif");
    problems = w::CheckPubParts(folder);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0], generic(folder / "dat001.eif") + ": the header counts 900 records, the parts hold 400");
}

TEST_F(WorldPub, SourceInPartsReadsUntilTheCount)
{
    const auto folder = root_ / "parts";
    std::vector<std::string> records;
    records.reserve(12);
    for (int i = 0; i < 12; ++i) {
        records.push_back(record(eifKind(), "Item" + std::to_string(i), {{9, {i, 2}}}));
    }
    writePub(folder, "dat001.eif", eifKind(), records, 5);
    // after the counted records: ignored, as EOSERV ignores them
    w::WriteBytes(folder / "dat003.eif", w::ReadBytes(folder / "dat003.eif") + "trailing bytes");
    const w::Pub pub = w::ReadSourcePub(eifKind(), folder / "dat001.eif");
    ASSERT_EQ(pub.partsRead.size(), 3U);
    EXPECT_EQ(pub.partsRead[2], folder / "dat003.eif");
    ASSERT_EQ(pub.records.size(), 12U);
    EXPECT_EQ(pub.NameOf(11), "Item11");
    EXPECT_EQ(pub.Field(7, w::PubField{9, 2}), 7);
    w::Pub changed = pub;
    changed.SetField(7, w::PubField{9, 2}, 300);
    EXPECT_EQ(changed.Field(7, w::PubField{9, 2}), 300);
    EXPECT_EQ(changed.records[7].size(), pub.records[7].size());
    EXPECT_THROW(changed.SetField(7, w::PubField{9, 2}, 64009), std::out_of_range);
}

TEST_F(WorldPub, UnreadableSources)
{
    const auto folder = root_ / "bad";
    fs::create_directories(folder);
    w::WriteBytes(folder / "dat001.eif", "EIFshort");
    try {
        w::ReadSourcePub(eifKind(), folder / "dat001.eif");
        FAIL() << "read";
    } catch (const w::PubError& error) {
        EXPECT_EQ(std::string(error.what()), w::Shown(folder / "dat001.eif") + ": not an EIF file (no EIF header)");
    }
    writePub(folder, "dat001.eif", eifKind(), {record(eifKind(), "x"), record(eifKind(), "y")});
    const std::string data = w::ReadBytes(folder / "dat001.eif");
    w::WriteBytes(folder / "dat001.eif", data.substr(0, data.size() - 20));
    try {
        w::ReadSourcePub(eifKind(), folder / "dat001.eif");
        FAIL() << "read";
    } catch (const w::PubError& error) {
        EXPECT_NE(std::string(error.what()).find(": record 2 runs past the end of the file"), std::string::npos);
    }
    EXPECT_THROW(w::ReadSourcePub(eifKind(), folder / "missing001.eif"), w::FileError);
    EXPECT_THROW(w::ReadSourcePub(eifKind(), folder), w::FileError); // a folder
}

TEST_F(WorldPub, PartFilesAnyCaseAndOnlyParts)
{
    for (const char* name : {"dat001.eif", "DAT002.EIF", "dat01.eif", "dat001.eifx", "databc.eif", "dtn001.enf"}) {
        w::WriteBytes(root_ / name, "x");
    }
    const auto files = w::PubPartFiles(eifKind(), root_);
    ASSERT_EQ(files.size(), 2U);
    EXPECT_EQ(files[0].filename(), "DAT002.EIF"); // by name: upper case first
    EXPECT_EQ(files[1].filename(), "dat001.eif");
    w::RemovePubParts(eifKind(), root_);
    EXPECT_TRUE(w::PubPartFiles(eifKind(), root_).empty());
    EXPECT_EQ(w::PubPartFiles(w::PubKindNamed("enf"), root_).size(), 1U);
    EXPECT_TRUE(w::PubPartFiles(eifKind(), root_ / "none").empty());
}

TEST(WorldPubName, ThreeAsciiDigitsAndTheKindsLetters)
{
    EXPECT_TRUE(w::IsPubPart(eifKind(), "dat001.eif"));
    EXPECT_TRUE(w::IsPubPart(eifKind(), "DaT999.EiF"));
    EXPECT_TRUE(w::IsPubPart(ecfKind(), "dat000.ecf"));
    EXPECT_FALSE(w::IsPubPart(eifKind(), "dat001.ecf"));
    EXPECT_FALSE(w::IsPubPart(eifKind(), "dat0001.eif"));
    EXPECT_FALSE(w::IsPubPart(eifKind(), "dat12a.eif"));
    EXPECT_FALSE(w::IsPubPart(eifKind(), ""));
    // Only the digits the original's names hold (its "%03d"): a superscript two or Arabic-Indic digits are not one.
    EXPECT_FALSE(w::IsPubPart(eifKind(), "dat00\xC2\xB2.eif"));
    EXPECT_FALSE(w::IsPubPart(eifKind(), "dat\xD9\xA1\xD9\xA2\xD9\xA3.eif"));
    EXPECT_FALSE(w::IsPubPart(eifKind(), "dat001.e\xC4\xB0"
                                         "f"));
}

// ServerPubTest

TEST(WorldServerPub, EachFileReadsBackAsWritten)
{
    const std::vector<w::Shop> shops = {
        w::Shop{1, "", 0, 0, 0, {}, {}},
        w::Shop{2, "Potions", 1, 2, 3, {w::Trade{2, 100, 50, 4}}, {w::Craft{4, {{{2, 5}, {3, 1}, {0, 0}, {0, 0}}}}}}};
    EXPECT_EQ(w::ReadShops(w::WriteShops(shops)), shops);
    const std::vector<w::Master> masters = {
        w::Master{1, "M", 0, 0, 0, {w::Skill{3, 5, 2, 2000, {7, 0, 0, 0}, {0, 12, 4, 0, 0, 0}}}}};
    EXPECT_EQ(w::ReadMasters(w::WriteMasters(masters)), masters);
    std::vector<w::Inn> inns(2);
    inns[0] = w::Inn{0, "Home", {1, 2, 3}, {1, 2, 3}, 10, {4, 5, 6}, {}, {}};
    inns[1] = w::Inn{2, "Aeven", {2, 5, 6}, {2, 7, 7}, 0, {}, {"Q1", "", "Q3"}, {"A1", "", "A3"}};
    EXPECT_EQ(w::ReadInns(w::WriteInns(inns)), inns);
    const w::DropTable drops = {{3, {w::Drop{1, 1, 10, 63000}}}, {9, {w::Drop{2, 1, 1, 10}, w::Drop{4, 2, 3, 5}}}};
    EXPECT_EQ(w::ReadDrops(w::WriteDrops(drops)), drops);
    const std::vector<w::Talk> talk = {w::Talk{8, 90, {"Beh", "Behhh"}}};
    EXPECT_EQ(w::ReadTalk(w::WriteTalk(talk)), talk);
}

TEST(WorldServerPub, TheLoadersOwnEndRule)
{
    // The loaders stop when 9 bytes or fewer are left (Shopvalues.cpp: while (data.Length() > 9)), so a last shop
    // with no name and no trades is not loaded; the import never ends a file with one.
    const std::vector<w::Shop> shops = {w::Shop{1, "First", 0, 0, 0, {w::Trade{1, 1, 1, 1}}, {}},
                                        w::Shop{2, "", 0, 0, 0, {}, {}}};
    const auto read = w::ReadShops(w::WriteShops(shops));
    if (!read.has_value()) {
        FAIL() << "the shops read back";
    }
    EXPECT_EQ(read->size(), 1U);
    EXPECT_FALSE(w::ReadShops("EIDxxxx").has_value());
}

TEST(WorldServerPub, DropsByNpcIdEmptyBodiesAndTheFirstFieldThatDoesNotFit)
{
    const w::DropTable drops = {{9, {w::Drop{2, 1, 1, 10}}}, {3, {w::Drop{1, 1, 10, 63000}}}};
    const auto back = w::ReadDrops(w::WriteDrops(drops));
    if (!back.has_value()) {
        FAIL() << "the drops read back";
    }
    ASSERT_EQ(back->size(), 2U);
    EXPECT_EQ((*back)[0].npc, 3);
    // An empty body: the original loads one record of zeros, eolib none.
    const auto talk = w::ReadTalk("ETF");
    const auto talkEolib = w::ReadTalk("ETF", true);
    const auto noDrops = w::ReadDrops("EDF");
    if (!talk.has_value() || !talkEolib.has_value() || !noDrops.has_value()) {
        FAIL() << "an empty body reads";
    }
    EXPECT_EQ(talk->size(), 1U);
    EXPECT_TRUE(talkEolib->empty());
    EXPECT_TRUE(noDrops->empty()); // a count of 0 adds no NPC
    // The fields are encoded in order: the error names the first that does not fit.
    try {
        w::WriteShops({w::Shop{1, "", 0, 0, 0, {}, {w::Craft{0, {{{70000, 254}, {0, 0}, {0, 0}, {0, 0}}}}}}});
        FAIL() << "written";
    } catch (const std::out_of_range& error) {
        EXPECT_STREQ(error.what(), "70000 does not fit 2 byte(s)");
    }
}
