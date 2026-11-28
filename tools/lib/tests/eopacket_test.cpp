#include "verity/tools/EoPacket.h"

#include <gtest/gtest.h>

#include <string>

namespace {

using namespace verity::tools;

std::string Bytes(std::initializer_list<int> values)
{
    std::string out;
    for (const int v : values) {
        out.push_back(static_cast<char>(v));
    }
    return out;
}

TEST(EoPacket, TheFlipLeaves128Alone)
{
    EXPECT_EQ(FlipEoBytes(Bytes({0, 1, 127, 128, 129, 255})), Bytes({128, 129, 255, 128, 1, 127}));
}

// The vectors are the server's EO_Encode_Interleave and EO_Decode_Deinterleave (the multiple 6 runs reversed).
TEST(EoPacket, InterleaveAndDeinterleaveAreTheOriginals)
{
    const std::string plain = Bytes({1, 6, 12, 7, 18, 24, 5, 0, 128, 200, 6});
    const std::string woven = Bytes({1, 6, 12, 200, 6, 128, 7, 0, 24, 5, 18});
    EXPECT_EQ(InterleaveEo(6, plain), woven);
    EXPECT_EQ(DeinterleaveEo(6, woven), plain);
    EXPECT_EQ(DeinterleaveEo(3, Bytes({10, 20, 30, 40, 50})), Bytes({10, 30, 50, 40, 20}));
    EXPECT_EQ(DeinterleaveEo(5, ""), "");
}

TEST(EoPacket, AMultipleOfZeroGivesNothing)
{
    EXPECT_EQ(DeinterleaveEo(0, "abc"), "");
    EXPECT_EQ(InterleaveEo(0, "abc"), "");
}

} // namespace
