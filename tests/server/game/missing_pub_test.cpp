// ADAPTATIONS.md A-NUL, a missing pub file: the loaders do `h = FileOpen(path); size = FileSeek(h, 0, 2);
// X = new char[size + 1]; FileRead(h, X, size);` with no check of h, so a missing file gives size -1 and a zero-length
// block. The port's added terminator must then stay inside the block (it wrote X[-1], one byte before the heap
// block: the debug CRT reports the corruption, AddressSanitizer stops on it). BCB5 wrote nothing there: the string
// read the block's leftover byte and SetLength(-1) emptied it, so the loader saw an empty file, raised ERangeError on
// `data[1]` and its catch closed the handle. The tests run where there is no pub folder, as a server folder without
// these files would.
#include <gtest/gtest.h>

#include "Innvalues.h"
#include "Learnvalues.h"
#include "Shopvalues.h"

TEST(MissingPubFile, AnInnFileThatIsMissingLoadsNoInnsAndCorruptsNothing)
{
    InnValues inns;
    EXPECT_EQ(inns.record_list.size(), 0u);
}

TEST(MissingPubFile, ASkillMasterFileThatIsMissingLoadsNoMastersAndCorruptsNothing)
{
    LearnValues masters;
    EXPECT_EQ(masters.record_list.size(), 0u);
}

TEST(MissingPubFile, AShopFileThatIsMissingLoadsNoShopsAndCorruptsNothing)
{
    ShopValues shops;
    EXPECT_EQ(shops.record_list.size(), 0u);
}
