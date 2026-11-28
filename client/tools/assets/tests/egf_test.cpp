// The graphics libraries' code (Egf.h): the bitmaps the page's packs are made of, and the resource tree.
#include "Fixtures.h"

#include <gtest/gtest.h>

namespace verity::tools::assets {
namespace {

using test::Library;

TEST(EgfTest, NotAPeFile)
{
    std::string ne =
        "MZ" + std::string(0x3A, '\0') + test::Le(0x40, 4) + std::string("NE\0\0", 4) + std::string(300, '\0');
    EXPECT_THROW(BitmapResources(ne), AssetError);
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

} // namespace
} // namespace verity::tools::assets
