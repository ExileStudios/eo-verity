// verity-assets' code (Assets.h): the operator's addresses, the data copy, the overlay, the fonts, the map index read
// from map files, and the manifest with its bitmap packs, start-up packs and compressed copies. Every input is bytes
// the test writes itself.
#include "Assets.h"
#include "Compress.h"

#include "Fixtures.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Json.h"

#include <gtest/gtest.h>
#include <zlib.h>

#include <chrono>

namespace fs = std::filesystem;

namespace verity::tools::assets {
namespace {

using test::Dib;
using test::Folder;
using test::Library;

// The original's number encoding: base-253 digits plus one, lowest first, padded with 254.
std::string Enc(std::int64_t value, int width)
{
    std::string out;
    do {
        out += static_cast<char>(value % 253 + 1);
        value /= 253;
    } while (value != 0);
    out.resize(static_cast<std::size_t>(width), static_cast<char>(254));
    return out;
}

void Quiet(const std::string&) {}

TEST(SiteServerTest, NamesAndAddressesAreTaken)
{
    EXPECT_EQ(SiteAddress("eo.example.org:443"), (std::pair<std::string, int>{"eo.example.org", 443}));
    EXPECT_EQ(SiteAddress("play-eo.example.co.uk:8079"), (std::pair<std::string, int>{"play-eo.example.co.uk", 8079}));
    EXPECT_EQ(SiteAddress("203.0.113.7:08080"), (std::pair<std::string, int>{"203.0.113.7", 8080}));
}

TEST(SiteServerTest, Port8078IsTakenButNeverAnOfficialServer)
{
    // The client's rule (ConnectionGuard.h): any port, the original's 8078 included, but no official host.
    EXPECT_EQ(SiteAddress("eo.example.org:8078"), (std::pair<std::string, int>{"eo.example.org", 8078}));
    EXPECT_EQ(SiteAddress("endless-online.com.example.org:8078"),
              (std::pair<std::string, int>{"endless-online.com.example.org", 8078}));
    EXPECT_EQ(SiteAddress("notendless-online.com:443"), (std::pair<std::string, int>{"notendless-online.com", 443}));
    for (const char* official :
         {"game2.endless-online.com:8078", "game.endless-online.com:443", "endless-online.com:47001",
          "GAME2.Endless-Online.COM:8078", "eu.game2.endless-online.com:8078"}) {
        EXPECT_THROW(SiteAddress(official), AssetError) << official;
    }
    EXPECT_EQ(LocalAddress("127.0.0.1:8078"), (std::pair<std::string, int>{"127.0.0.1", 8078}));
}

TEST(SiteServerTest, AnythingElseIsRefused)
{
    for (const char* wrong :
         {"eo.example.org", "eo.example.org:0", "eo.example.org:70000", "-eo.example.org:443", "eo..example.org:443",
          "eo.example.org/game:443", "user@eo.org:443", "eo example.org:443", ":443", "eo.example.org:44x",
          "eo.example.org.:443", "eo.example.org:+443", "eo.example.org:99999999999999999999"}) {
        EXPECT_THROW(SiteAddress(wrong), AssetError) << wrong;
    }
}

TEST(PointAtServerTest, OnlyTheHostAndPortLinesChange)
{
    EXPECT_EQ(PointedAt("[Connection]\r\nHost=game.eoserv.net\r\nPort=8078\r\nX=1", "eo.example.org", 443),
              "[Connection]\r\nHost=eo.example.org\r\nPort=443\r\nX=1");
    EXPECT_EQ(PointedAt("Host=a\nPort=1\n", "localhost", 8079), "Host=localhost\nPort=8079\n");
}

TEST(PointAtServerTest, TheLocalServerMustBeLoopbackOnAHighPort)
{
    EXPECT_EQ(LocalAddress("127.0.0.1:8079"), (std::pair<std::string, int>{"127.0.0.1", 8079}));
    EXPECT_EQ(LocalAddress("localhost:50000"), (std::pair<std::string, int>{"localhost", 50000}));
    for (const char* wrong : {"127.0.0.1:80", "10.0.0.1:8079", "127.0.0.1:x", "127.0.0.1"}) {
        EXPECT_THROW(LocalAddress(wrong), AssetError) << wrong;
    }
}

TEST(PubKindTest, ThePartsOfTheFourKinds)
{
    EXPECT_EQ(PubKind("dat001.eif"), "eif");
    EXPECT_EQ(PubKind("DTN002.ENF"), "enf");
    EXPECT_EQ(PubKind("dsl001.esf"), "esf");
    EXPECT_EQ(PubKind("dat003.ecf"), "ecf");
    for (const char* other : {"dtn001.eif", "dat01.eif", "dat001.eif.gz", "dat0x1.eif", "dat001.emf"}) {
        EXPECT_EQ(PubKind(other), std::nullopt) << other;
    }
}

TEST(DecodeNumberTest, TheOriginalEncoding)
{
    EXPECT_EQ(DecodeNumber(Enc(0, 2)), 0);
    EXPECT_EQ(DecodeNumber(Enc(252, 1)), 252);
    EXPECT_EQ(DecodeNumber(Enc(253, 2)), 253);
    EXPECT_EQ(DecodeNumber(Enc(64008, 3)), 64008);
    EXPECT_EQ(DecodeNumber(""), 0);
}

// A map file: the fill tile, no doors or chests, one tile spec row, one warp row, and graphics on two layers.
std::string MapFile(int fill, std::int64_t warpTo)
{
    std::string data = "EMF" + std::string(36, '\x01') + Enc(fill, 2) + std::string(5, '\x01');
    data += Enc(0, 1) + Enc(0, 1) + Enc(0, 1);                         // a skipped block, doors, chests
    data += Enc(1, 1) + Enc(4, 1) + Enc(1, 1) + Enc(2, 1) + Enc(7, 1); // tile specs: row 4, one cell
    data += Enc(1, 1) + Enc(5, 1) + Enc(1, 1) + Enc(3, 1) + Enc(warpTo, 2) + std::string(5, '\x01'); // a warp
    data += Enc(1, 1) + Enc(0, 1) + Enc(2, 1) + Enc(1, 1) + Enc(17, 2) + Enc(2, 1) + Enc(18, 2);     // ground: 17, 18
    data += Enc(1, 1) + Enc(0, 1) + Enc(1, 1) + Enc(1, 1) + Enc(300, 2);                             // objects: 300
    for (int layer = 2; layer < 9; ++layer) {
        data += Enc(0, 1);
    }
    return data;
}

TEST(MapIndexTest, ReadsWarpsAndBitmapsByLibrary)
{
    const std::optional<MapRead> read = ReadMap(MapFile(5, 42));
    if (!read.has_value()) {
        FAIL() << "a whole map file reads";
    }
    EXPECT_EQ(read->warps, (std::vector<std::int64_t>{42}));
    EXPECT_EQ(read->bitmaps, (std::map<int, std::vector<std::int64_t>>{{3, {105, 117, 118}}, {4, {400}}}));
}

TEST(MapIndexTest, NotAMapFileAndATruncatedOne)
{
    EXPECT_EQ(ReadMap("PNG"), std::nullopt);
    const std::optional<MapRead> cut = ReadMap(MapFile(5, 42).substr(0, 60));
    if (!cut.has_value()) {
        FAIL() << "a map file cut after its tile layers still reads";
    }
    EXPECT_EQ(cut->bitmaps.at(3), (std::vector<std::int64_t>{105}));
}

TEST(MapIndexTest, WritesTheIndexOfTheNumberedMapFiles)
{
    Folder folder;
    folder.write("maps/00005.emf", MapFile(5, 6));
    folder.write("maps/00006.EMF", MapFile(0, 0));
    folder.write("maps/notes.emf", MapFile(5, 6));
    folder.write("maps/00007.emf", "not a map");
    AssetStep step(folder.path() / "assets", Quiet);
    step.WriteMapIndex(folder.path() / "maps");
    EXPECT_EQ(folder.read("assets/verity/map-index.json"),
              R"({"5":{"warps":[6],"bitmaps":{"3":[105,117,118],"4":[400]}},)"
              R"("6":{"warps":[],"bitmaps":{"3":[117,118],"4":[400]}}})");
}

TEST(CopyDataTest, CopiesEveryFolderAndSkipsWhatIsCurrent)
{
    Folder folder;
    for (const char* name : {"gfx", "sfx", "mfx", "jbox", "data", "pub", "maps", "help", "screen", "config"}) {
        folder.write(std::string("client/") + name + "/a.bin", name);
    }
    folder.write("client/gfx/deep/b.bin", "b");
    std::vector<std::string> said;
    AssetStep step(folder.path() / "assets", [&](const std::string& line) { said.push_back(line); });
    step.CopyData(folder.path() / "client");
    EXPECT_EQ(folder.read("assets/gfx/deep/b.bin"), "b");
    EXPECT_EQ(fs::last_write_time(folder.path() / "assets/sfx/a.bin"),
              fs::last_write_time(folder.path() / "client/sfx/a.bin"));
    step.CopyData(folder.path() / "client");
    EXPECT_EQ(said[0].substr(0, 22), "data: 11 files copied ");
    EXPECT_EQ(said[1].substr(0, 21), "data: 0 files copied ");
    fs::remove_all(folder.path() / "client/help");
    EXPECT_THROW(step.CopyData(folder.path() / "client"), AssetError);
}

// A client folder's dotfiles (the archive's .gitkeep placeholders) are no game data: none is copied, and the manifest
// lists none, not even one an older verity-assets left in the assets folder. The page fetches every file the manifest
// lists, and a web server that refuses dotfiles answered 403 for config/.gitkeep.
TEST(CopyDataTest, DotfilesAreNeitherCopiedNorListed)
{
    Folder folder;
    for (const char* name : {"gfx", "sfx", "mfx", "jbox", "data", "pub", "maps", "help", "screen", "config"}) {
        folder.write(std::string("client/") + name + "/a.bin", name);
        folder.write(std::string("client/") + name + "/.gitkeep", "");
    }
    folder.write("client/gfx/.svn/entries", "a version control folder");
    folder.write("client/sfx/deep/.hidden", "");
    std::vector<std::string> said;
    AssetStep step(folder.path() / "assets", [&](const std::string& line) { said.push_back(line); });
    step.CopyData(folder.path() / "client");
    EXPECT_EQ(said.at(0).substr(0, 22), "data: 10 files copied ");
    EXPECT_FALSE(folder.has("assets/config/.gitkeep"));
    EXPECT_FALSE(folder.has("assets/gfx/.svn"));
    EXPECT_FALSE(folder.has("assets/sfx/deep/.hidden"));
    EXPECT_EQ(folder.read("assets/config/a.bin"), "config");
    folder.write("assets/config/.gitkeep", ""); // copied by an older verity-assets
    folder.write("list.json", R"({"stages":{"menu":[["data/a.bin",null]]}})");
    step.WriteManifest(folder.path() / "list.json");
    const JsonValue manifest = ParseJson(folder.read("assets/verity/manifest.json"));
    std::vector<std::string> paths;
    for (const JsonValue& file : manifest.find("files")->items) {
        paths.push_back(file.find("path")->text);
    }
    EXPECT_NE(std::find(paths.begin(), paths.end(), "config/a.bin"), paths.end());
    for (const std::string& path : paths) {
        EXPECT_EQ(path.find("/."), std::string::npos) << path;
        EXPECT_FALSE(path.starts_with('.')) << path;
    }
}

TEST(OverlayTest, TheOverlayReplacesItsKindsAndTheMaps)
{
    Folder folder;
    folder.write("assets/pub/dat001.eif", "old items");
    folder.write("assets/pub/dat001.eif.gz", "old copy");
    folder.write("assets/pub/dat002.eif", "a second part the overlay lacks");
    folder.write("assets/pub/dtn001.enf", "npcs the overlay leaves alone");
    folder.write("assets/maps/00001.emf", "old map");
    folder.write("assets/maps/00009.emf", "a map the overlay lacks");
    folder.write("overlay/pub/DAT001.EIF", "new items");
    folder.write("overlay/pub/readme.txt", "not a pub");
    folder.write("overlay/maps/00001.emf", "new map");
    AssetStep step(folder.path() / "assets", Quiet);
    step.ApplyOverlay(folder.path() / "overlay");
    EXPECT_EQ(folder.read("assets/pub/DAT001.EIF"), "new items");
    EXPECT_FALSE(folder.has("assets/pub/dat001.eif.gz"));
    EXPECT_FALSE(folder.has("assets/pub/dat002.eif"));
    EXPECT_EQ(folder.read("assets/pub/dtn001.enf"), "npcs the overlay leaves alone");
    EXPECT_FALSE(folder.has("assets/pub/readme.txt"));
    EXPECT_EQ(folder.read("assets/maps/00001.emf"), "new map");
    EXPECT_FALSE(folder.has("assets/maps/00009.emf"));
    Folder empty;
    empty.write("x/readme.txt", "");
    EXPECT_THROW(step.ApplyOverlay(empty.path() / "x"), AssetError);
}

TEST(FontsTest, FacesAndLicencesReplaceTheFolder)
{
    Folder folder;
    folder.write("fonts/Arial-7.eofont", "EOFN a");
    folder.write("fonts/LICENSE-Liberation.txt", "OFL");
    folder.write("assets/verity/fonts/MS_Sans_Serif-8.eofont", "drawn here");
    folder.write("assets/verity/fonts/Arial-7.eofont.gz", "a copy the manifest step replaces");
    AssetStep step(folder.path() / "assets", Quiet);
    step.CopyFonts(folder.path() / "fonts");
    EXPECT_EQ(folder.read("assets/verity/fonts/Arial-7.eofont"), "EOFN a");
    EXPECT_EQ(folder.read("assets/verity/fonts/LICENSE-Liberation.txt"), "OFL");
    EXPECT_FALSE(folder.has("assets/verity/fonts/MS_Sans_Serif-8.eofont"));
    EXPECT_TRUE(folder.has("assets/verity/fonts/Arial-7.eofont.gz"));
    folder.write("nofaces/readme.txt", "");
    EXPECT_THROW(step.CopyFonts(folder.path() / "nofaces"), AssetError);
}

std::string Inflate(const std::string& data, int windowBits)
{
    z_stream stream{};
    inflateInit2(&stream, windowBits);
    std::string out(std::size_t{1} << 20U, '\0');
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    stream.avail_in = static_cast<uInt>(data.size());
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    inflate(&stream, Z_FINISH);
    out.resize(stream.total_out);
    inflateEnd(&stream);
    return out;
}

TEST(ManifestTest, TheManifestPacksAndCopies)
{
    Folder folder;
    const std::string bitmapA = Dib(40, 40, 1);
    const std::string bitmapB = Dib(8, 8, 2);
    folder.write("assets/gfx/gfx002.egf", Library(test::BitmapTree({{101, bitmapA}, {102, bitmapB}})));
    folder.write("assets/sfx/sfx001.wav", std::string(4000, 'w'));
    folder.write("assets/data/dat001.edf", std::string(2000, 'd'));
    folder.write("assets/config/setup.ini", "Host=x\nPort=1\n");
    folder.write("assets/verity/map-index.json", "{}");
    folder.write("list.json", R"({"stages":{"menu":[["gfx/gfx002.egf",102],["data/dat001.edf",null],)"
                              R"(["gfx/gfx002.egf",999],["data/missing.edf",null]]}})");
    AssetStep step(folder.path() / "assets", Quiet);
    step.WriteManifest(folder.path() / "list.json");

    const JsonValue index = ParseJson(folder.read("assets/verity/egf-index.json"));
    const JsonValue* library = index.find("gfx/gfx002.egf");
    ASSERT_NE(library, nullptr);
    EXPECT_EQ(library->find("pack")->text, "verity/egf/gfx002.pack");
    const auto& flat = library->find("bitmaps")->items;
    ASSERT_EQ(flat.size(), 8U);
    const std::string pack = folder.read("assets/verity/egf/gfx002.pack");
    EXPECT_EQ(
        Inflate(pack.substr(static_cast<std::size_t>(flat[1].number), static_cast<std::size_t>(flat[2].number)), -15),
        bitmapA);
    EXPECT_EQ(flat[3].number, static_cast<std::int64_t>(bitmapA.size()));

    EXPECT_EQ(folder.read("assets/verity/startup/menu.pack"), bitmapB + std::string(2000, 'd'));
    const JsonValue manifest = ParseJson(folder.read("assets/verity/manifest.json"));
    const JsonValue* menu = manifest.find("startup")->find("menu");
    EXPECT_EQ(WriteJson(*menu->find("entries"), {std::nullopt, ",", ":"}),
              R"([["gfx/gfx002.egf",102,0,)" + std::to_string(bitmapB.size()) + R"(],["data/dat001.edf",-1,)" +
                  std::to_string(bitmapB.size()) + ",2000]]");
    std::map<std::string, const JsonValue*> files;
    for (const JsonValue& file : manifest.find("files")->items) {
        files[file.find("path")->text] = &file;
    }
    EXPECT_EQ(files.count("verity/manifest.json"), 0U);
    EXPECT_EQ(files.count("sfx/sfx001.wav.gz"), 0U);
    EXPECT_NE(files.at("sfx/sfx001.wav")->find("lazy"), nullptr);
    EXPECT_EQ(files.at("data/dat001.edf")->find("lazy"), nullptr);
    EXPECT_EQ(files.at("sfx/sfx001.wav")->find("hash")->text, Sha256Hex(std::string(4000, 'w')).substr(0, 16));
    EXPECT_NE(files.at("verity/egf/gfx002.pack")->find("pack"), nullptr);
    EXPECT_NE(files.at("verity/startup/menu.pack")->find("pack"), nullptr);
    EXPECT_NE(files.at("verity/map-index.json")->find("index"), nullptr);
    // the compressed copies: what a browser is sent, and not the packed library or its pack
    EXPECT_EQ(Inflate(folder.read("assets/sfx/sfx001.wav.gz"), 31), std::string(4000, 'w'));
    EXPECT_TRUE(folder.has("assets/sfx/sfx001.wav.br"));
    EXPECT_TRUE(folder.has("assets/verity/startup/menu.pack.br"));
    EXPECT_FALSE(folder.has("assets/gfx/gfx002.egf.gz"));
    EXPECT_FALSE(folder.has("assets/verity/egf/gfx002.pack.gz"));
    EXPECT_FALSE(folder.has("assets/config/setup.ini.gz")); // under 1 KiB
}

// The manifest's id (verity/manifest-id.json), which an open page reads to learn that the site's data changed
// (client/web/verity-update.js): the manifest's digest, not itself in the manifest, the same on a run over the same
// data and different after a change.
TEST(ManifestTest, TheManifestIdNamesTheManifest)
{
    Folder folder;
    folder.write("assets/data/dat001.edf", std::string(2000, 'd'));
    folder.write("assets/config/setup.ini", "Host=x\nPort=1\n");
    AssetStep step(folder.path() / "assets", Quiet);
    step.WriteManifest(folder.path() / "none.json");
    const std::string manifest = folder.read("assets/verity/manifest.json");
    const JsonValue id = ParseJson(folder.read("assets/verity/manifest-id.json"));
    const std::string first = id.find("id")->text;
    EXPECT_EQ(first, Sha256Hex(manifest).substr(0, 16));
    EXPECT_EQ(manifest.find("manifest-id"), std::string::npos);
    EXPECT_FALSE(folder.has("assets/verity/manifest-id.json.gz"));
    step.WriteManifest(folder.path() / "none.json");
    EXPECT_EQ(folder.read("assets/verity/manifest.json"), manifest);
    EXPECT_EQ(ParseJson(folder.read("assets/verity/manifest-id.json")).find("id")->text, first);
    folder.write("assets/config/setup.ini", "Host=y\nPort=1\n");
    step.WriteManifest(folder.path() / "none.json");
    const std::string changed = ParseJson(folder.read("assets/verity/manifest-id.json")).find("id")->text;
    EXPECT_NE(changed, first);
    EXPECT_EQ(changed, Sha256Hex(folder.read("assets/verity/manifest.json")).substr(0, 16));
}

TEST(ManifestTest, ACopyThatSavesTooLittleIsNotWritten)
{
    Folder folder;
    std::string noise;
    std::uint32_t state = 1;
    for (int i = 0; i < 5000; ++i) {
        state = state * 1103515245U + 12345U;
        noise += static_cast<char>(state >> 24U);
    }
    folder.write("assets/data/noise.bin", noise);
    folder.write("assets/data/noise.bin.gz", "a stale copy");
    AssetStep step(folder.path() / "assets", Quiet);
    // the stale copy is newer than the file, but it is not the file's bytes: it goes
    step.WriteManifest(folder.path() / "none.json");
    EXPECT_FALSE(folder.has("assets/data/noise.bin.gz"));
    EXPECT_FALSE(folder.has("assets/data/noise.bin.br"));
    EXPECT_FALSE(folder.has("assets/verity/startup"));
}

// What makes an output current is what it holds, not its date. A source changed under an older date, and an output
// cut short (a crash, a full disk), are made again; a second run over untouched files writes nothing.
std::string Compressible(char seed)
{
    std::string text;
    for (int i = 0; i < 500; ++i) {
        text += std::string("line ") + seed + std::to_string(i % 7) + "\n";
    }
    return text;
}

fs::file_time_type TimeOf(const fs::path& path)
{
    return fs::last_write_time(path);
}

TEST(FreshnessTest, ACopyIsItsSourcesSizeAndTime)
{
    Folder folder;
    for (const char* name : {"gfx", "sfx", "mfx", "jbox", "data", "pub", "maps", "help", "screen", "config"}) {
        folder.write(std::string("client/") + name + "/a.bin", name);
    }
    std::vector<std::string> said;
    AssetStep step(folder.path() / "assets", [&](const std::string& line) { said.push_back(line); });
    step.CopyData(folder.path() / "client");
    const fs::path changed = folder.path() / "client/sfx/a.bin";
    const fs::file_time_type before = TimeOf(changed);
    folder.write("client/sfx/a.bin", "SFX"); // the same size, an older date
    fs::last_write_time(changed, before - std::chrono::hours(1));
    folder.write("assets/gfx/a.bin", "g"); // cut short, and newer than its source
    step.CopyData(folder.path() / "client");
    EXPECT_EQ(folder.read("assets/sfx/a.bin"), "SFX");
    EXPECT_EQ(folder.read("assets/gfx/a.bin"), "gfx");
    step.CopyData(folder.path() / "client");
    ASSERT_EQ(said.size(), 3U);
    EXPECT_EQ(said[1].substr(0, 21), "data: 2 files copied ");
    EXPECT_EQ(said[2].substr(0, 21), "data: 0 files copied ");
}

TEST(FreshnessTest, ACompressedCopyIsItsFilesBytes)
{
    Folder folder;
    const std::string a = Compressible('a');
    const std::string b = Compressible('b');
    folder.write("assets/data/a.edf", a);
    folder.write("assets/data/b.edf", b);
    AssetStep step(folder.path() / "assets", Quiet);
    step.WriteManifest(folder.path() / "none.json");
    const fs::path gz = folder.path() / "assets/data/a.edf.gz";
    const fs::path br = folder.path() / "assets/data/b.edf.br";
    const fs::file_time_type gzTime = TimeOf(gz);
    const fs::file_time_type brTime = TimeOf(br);
    step.WriteManifest(folder.path() / "none.json"); // untouched: nothing is written again
    EXPECT_EQ(TimeOf(gz), gzTime);
    EXPECT_EQ(TimeOf(br), brTime);
    const std::string changed = Compressible('c');
    ASSERT_EQ(changed.size(), a.size());
    folder.write("assets/data/a.edf", changed);
    fs::last_write_time(folder.path() / "assets/data/a.edf", gzTime - std::chrono::hours(1));
    const std::string whole = folder.read("assets/data/b.edf.br");
    folder.write("assets/data/b.edf.br", whole.substr(0, whole.size() / 2));
    fs::last_write_time(br, brTime);
    step.WriteManifest(folder.path() / "none.json");
    EXPECT_EQ(Inflate(folder.read("assets/data/a.edf.gz"), 31), changed);
    EXPECT_EQ(folder.read("assets/data/a.edf.br"), Brotli(changed, 9, 22));
    EXPECT_EQ(folder.read("assets/data/b.edf.br"), whole);
}

TEST(FreshnessTest, APackIsItsLibrarysBitmaps)
{
    Folder folder;
    folder.write("assets/gfx/gfx002.egf", Library(test::BitmapTree({{101, Dib(40, 40, 1)}})));
    AssetStep step(folder.path() / "assets", Quiet);
    step.WriteManifest(folder.path() / "none.json");
    const fs::path pack = folder.path() / "assets/verity/egf/gfx002.pack";
    const fs::file_time_type packTime = TimeOf(pack);
    step.WriteManifest(folder.path() / "none.json");
    EXPECT_EQ(TimeOf(pack), packTime);
    const auto bitmapOf = [&] {
        const JsonValue index = ParseJson(folder.read("assets/verity/egf-index.json"));
        const auto& flat = index.find("gfx/gfx002.egf")->find("bitmaps")->items;
        return Inflate(folder.read("assets/verity/egf/gfx002.pack")
                           .substr(static_cast<std::size_t>(flat[1].number), static_cast<std::size_t>(flat[2].number)),
                       -15);
    };
    // another bitmap, under an older date than the pack's: the pack is made again, as the index is
    const fs::path library = folder.write("assets/gfx/gfx002.egf", Library(test::BitmapTree({{101, Dib(40, 40, 7)}})));
    fs::last_write_time(library, packTime - std::chrono::hours(1));
    step.WriteManifest(folder.path() / "none.json");
    EXPECT_EQ(bitmapOf(), Dib(40, 40, 7));
    const std::string whole = folder.read("assets/verity/egf/gfx002.pack");
    folder.write("assets/verity/egf/gfx002.pack", whole.substr(0, whole.size() / 2));
    step.WriteManifest(folder.path() / "none.json");
    EXPECT_EQ(folder.read("assets/verity/egf/gfx002.pack"), whole);
}

TEST(CompressTest, GzipIsZlibsAtLevel9)
{
    const std::string data(5000, 'a');
    const std::string packed = Gzip(data);
    EXPECT_EQ(packed.substr(0, 9), std::string("\x1f\x8b\x08\x00\x00\x00\x00\x00\x02", 9));
    EXPECT_EQ(Inflate(packed, 31), data);
    EXPECT_EQ(InflateRaw(DeflateRaw(data)), data);
    EXPECT_THROW(InflateRaw("\xff\xff\xff"), AssetError);
}

} // namespace
} // namespace verity::tools::assets
