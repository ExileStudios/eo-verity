// verity-egfpatch's code (Egf.h): the 0.3 releases' graphics updates written into an .egf library, and the bitmaps
// the page's packs are made of.
#include "Fixtures.h"

#include <gtest/gtest.h>

namespace verity::tools::assets {
namespace {

using test::Bitmaps;
using test::Bmp;
using test::Dib;
using test::Folder;
using test::Library;

class PatchLibraryTest : public ::testing::Test {
protected:
    std::map<std::uint32_t, std::string> old = {{101, Dib(2, 2, 1)}, {102, Dib(3, 1, 2)}, {103, Dib(1, 1, 3)}};
    std::string egf = Library(test::BitmapTree(old));
};

TEST_F(PatchLibraryTest, ReplacesAddsAndKeeps)
{
    const std::string newer = Dib(4, 4, 9);
    const std::string added = Dib(1, 2, 7);
    const auto out = Bitmaps(PatchLibrary(egf, {{102, newer}, {110, added}}));
    EXPECT_EQ(out,
              (std::map<std::uint32_t, std::string>{{101, old[101]}, {102, newer}, {103, old[103]}, {110, added}}));
}

TEST_F(PatchLibraryTest, KeepsLanguagesAndNamedResources)
{
    ResourceTree tree = test::BitmapTree(old);
    ResourceKey name;
    name.named = true;
    name.name = u"DVCLAL";
    tree.push_back({ResourceKey::Id(10), {{name, {{ResourceKey::Id(0), "licence", 1252}}}}});
    const std::string out = PatchLibrary(Library(tree), {{101, Dib(1, 2, 7)}});
    const ResourceTree read = ReadResources(out);
    ASSERT_EQ(read.size(), 2U);
    for (const ResourceType& type : read) {
        if (type.key.id == kRtBitmap) {
            EXPECT_EQ(type.items.front().languages.front().language.id, 1033U);
        } else {
            ASSERT_TRUE(type.items.front().key.named);
            EXPECT_EQ(type.items.front().key.name, u"DVCLAL");
            EXPECT_EQ(type.items.front().languages.front().data, "licence");
            EXPECT_EQ(type.items.front().languages.front().codePage, 1252U);
        }
    }
}

TEST_F(PatchLibraryTest, TheNewSectionIsLastAndTheOldBytesStay)
{
    const std::string out = PatchLibrary(egf, {{110, Dib(1, 1, 5)}});
    EXPECT_EQ(out.substr(0x58 + 0xE0 + 80, 6), ".rsrc2");
    EXPECT_EQ(U16(out, 0x46, "test"), 3);
    // everything after the headers is as it was, the new section past the old end
    EXPECT_EQ(out.substr(0x400, egf.size() - 0x400), egf.substr(0x400));
    EXPECT_EQ(U32(out, 0x58 + 0xE0 + 80 + 20, "test"), egf.size());
    EXPECT_EQ(out.size() % 0x200, 0U);
}

TEST_F(PatchLibraryTest, PatchingTwiceEqualsTheSecondSetOverTheFirst)
{
    const std::map<std::uint32_t, std::string> first = {{101, Dib(2, 1, 4)}, {120, Dib(1, 1, 6)}};
    const std::map<std::uint32_t, std::string> second = {{120, Dib(3, 3, 8)}, {121, Dib(1, 1, 1)}};
    auto expected = old;
    for (const auto& set : {first, second}) {
        for (const auto& [id, dib] : set) {
            expected[id] = dib;
        }
    }
    EXPECT_EQ(Bitmaps(PatchLibrary(PatchLibrary(egf, first), second)), expected);
}

TEST_F(PatchLibraryTest, ALibraryWithNoRoomForAnotherSectionHeaderIsRefused)
{
    std::string tight = egf;
    PutU32(tight, 0x58 + 60, 0x58 + 0xE0 + 80); // the headers end right after the two section headers
    EXPECT_THROW(PatchLibrary(tight, {{110, Dib(1, 1, 5)}}), AssetError);
}

TEST(EgfTest, NotAPeFile)
{
    std::string ne =
        "MZ" + std::string(0x3A, '\0') + test::Le(0x40, 4) + std::string("NE\0\0", 4) + std::string(300, '\0');
    EXPECT_THROW(PatchLibrary(ne, {}), AssetError);
    EXPECT_THROW(BitmapResources("MZ"), AssetError);
}

TEST(EgfTest, NamesComeFirstSortedIgnoringCaseThenTheIds)
{
    ResourceTree tree;
    for (const std::u16string& name : {std::u16string(u"zeta"), std::u16string(u"Alpha"), std::u16string(u"beta")}) {
        ResourceKey key;
        key.named = true;
        key.name = name;
        tree.push_back({key, {{ResourceKey::Id(1), {{ResourceKey::Id(0), "x", 0}}}}});
    }
    tree.push_back({ResourceKey::Id(9), {{ResourceKey::Id(1), {{ResourceKey::Id(0), "y", 0}}}}});
    tree.push_back({ResourceKey::Id(3), {{ResourceKey::Id(1), {{ResourceKey::Id(0), "z", 0}}}}});
    const ResourceTree read = ReadResources(Library(tree));
    std::vector<std::u16string> names;
    std::vector<std::uint32_t> ids;
    for (const ResourceType& type : read) {
        if (type.key.named) {
            names.push_back(type.key.name);
        } else {
            ids.push_back(type.key.id);
        }
    }
    EXPECT_EQ(names, (std::vector<std::u16string>{u"Alpha", u"beta", u"zeta"}));
    EXPECT_EQ(ids, (std::vector<std::uint32_t>{3, 9}));
    EXPECT_TRUE(read[0].key.named && read[3].key.id == 3);
}

TEST(UpdateFolderTest, ReadsLllIiiiiBitmapsAsDibs)
{
    Folder folder;
    const std::string a = Dib(2, 2, 1);
    const std::string b = Dib(1, 3, 2);
    folder.write("002-00170.bmp", Bmp(a));
    folder.write("025-00101.BMP", Bmp(b));
    folder.write("readme.txt", "not a bitmap");
    folder.write("2-170.bmp", Bmp(a));
    const auto found = UpdatesIn(folder.path());
    EXPECT_EQ(found, (std::map<int, std::map<std::uint32_t, std::string>>{{2, {{170, a}}}, {25, {{101, b}}}}));
}

TEST(UpdateFolderTest, ABmpWithItsPixelsAfterAGap)
{
    const std::string image = Dib(2, 2, 3);
    const std::string gapped = "BM" + test::Le(0, 4) + test::Le(0, 4) + test::Le(14 + 40 + 6, 4) + image.substr(0, 40) +
                               std::string(6, '\x55') + image.substr(40);
    EXPECT_EQ(DibFromBmp(gapped), image);
}

TEST(UpdateFolderTest, NotABmp)
{
    EXPECT_THROW(DibFromBmp("GIF89a" + std::string(60, '\0')), AssetError);
}

TEST(UpdateFolderTest, APaletteAndBitfieldMasksStayInTheDib)
{
    // 8 bits a pixel, no colour count: a full 256-entry palette
    std::string header = Dib(4, 1, 0).substr(0, 40);
    PutU16(header, 14, 8);
    const std::string palette(1024, '\x11');
    const std::string pixels(4, '\x22');
    EXPECT_EQ(DibFromBmp("BM" + test::Le(0, 8) + test::Le(14 + 40 + 1024, 4) + header + palette + pixels),
              header + palette + pixels);
    // 16 bits with BI_BITFIELDS: three masks after the header
    std::string masked = Dib(2, 1, 0).substr(0, 40);
    PutU16(masked, 14, 16);
    PutU32(masked, 16, 3);
    const std::string masks = test::Le(0xF800, 4) + test::Le(0x7E0, 4) + test::Le(0x1F, 4);
    EXPECT_EQ(DibFromBmp("BM" + test::Le(0, 8) + test::Le(14 + 40 + 12, 4) + masked + masks + pixels),
              masked + masks + pixels);
}

TEST(UpdateFolderTest, PixelsSaidToStartInsideTheHeaderAreRefused)
{
    std::string header = Dib(4, 1, 0).substr(0, 40);
    PutU16(header, 14, 8);
    EXPECT_THROW(DibFromBmp("BM" + test::Le(0, 8) + test::Le(14 + 40 + 512, 4) + header + std::string(1024, '\0')),
                 AssetError);
}

TEST(UpdateFolderTest, TheUpdateWritesIntoTheLibrariesItNames)
{
    Folder folder;
    folder.write("gfx/gfx002.egf", Library(test::BitmapTree({{101, Dib(1, 1, 1)}})));
    folder.write("update/002-00170.bmp", Bmp(Dib(2, 2, 9)));
    EXPECT_EQ(PatchLibraries(folder.path() / "gfx", UpdatesIn(folder.path() / "update")), 1U);
    EXPECT_EQ(Bitmaps(folder.read("gfx/gfx002.egf")).at(170), Dib(2, 2, 9));
    folder.write("update/008-00101.bmp", Bmp(Dib(1, 1, 2)));
    EXPECT_THROW(PatchLibraries(folder.path() / "gfx", UpdatesIn(folder.path() / "update")), AssetError);
}

} // namespace
} // namespace verity::tools::assets
