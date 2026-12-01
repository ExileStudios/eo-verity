#include "verity/tools/Fingerprint.h"

#include <gtest/gtest.h>

#include <optional>
#include <stdexcept>
#include <string>

namespace {

using verity::tools::Fingerprint;
using verity::tools::Sha256;
using verity::tools::Sha256Hex;

TEST(Sha256, KnownDigests)
{
    EXPECT_EQ(Sha256Hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(Sha256Hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    // FIPS 180-4's two-block message (its padding takes a block of its own) and its million 'a's
    EXPECT_EQ(Sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    EXPECT_EQ(Sha256Hex(std::string(1000000, 'a')), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(Sha256, EveryLengthAroundABlockHashesAsOnePiece)
{
    for (std::size_t size = 50; size < 140; ++size) {
        const std::string text(size, 'x');
        Sha256 sha;
        for (const char c : text) {
            sha.update(std::string_view(&c, 1));
        }
        EXPECT_EQ(sha.hex(), Sha256Hex(text)) << size;
    }
    EXPECT_EQ(Sha256Hex(std::string(55, 'a')), "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    EXPECT_EQ(Sha256Hex(std::string(64, 'a')), "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

TEST(Sha256, PiecesHashAsTheWhole)
{
    Sha256 sha;
    sha.update("a");
    sha.update("");
    sha.update(std::string("b\0c", 3));
    EXPECT_EQ(sha.hex(), Sha256Hex(std::string("ab\0c", 4)));
    EXPECT_THROW(sha.update("more"), std::logic_error);
}

TEST(Fingerprint, EachPieceCarriesItsLength)
{
    Fingerprint f;
    f.table("accounts");
    f.column("username");
    f.column("password");
    f.row();
    f.value(std::string("alice"));
    f.value(std::nullopt);
    EXPECT_EQ(f.finish("kind=eoserv;"),
              "sha256:" + Sha256Hex("T8:accountsC8:usernameC8:passwordRV5:aliceNOkind=eoserv;"));
}

} // namespace
