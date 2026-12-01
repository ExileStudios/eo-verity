// verity-soundfont's code (SoundFont.h): the notes the game's MIDI files play, the bank cut to them, and the
// download's tries.
#include "SoundFont.h"

#include "Fixtures.h"

#include "verity/tools/Fingerprint.h"

#include <gtest/gtest.h>

#include <chrono>

namespace verity::tools::assets {
namespace {

namespace fs = std::filesystem;
using test::Le;

std::string Be(std::uint32_t value, int bytes)
{
    std::string out;
    for (int i = bytes - 1; i >= 0; --i) {
        out += static_cast<char>((value >> (8U * static_cast<unsigned>(i))) & 0xFFU);
    }
    return out;
}

std::string Smf(const std::vector<std::string>& tracks)
{
    std::string out = "MThd" + Be(6, 4) + Be(1, 2) + Be(static_cast<std::uint32_t>(tracks.size()), 2) + Be(96, 2);
    for (const std::string& track : tracks) {
        out += "MTrk" + Be(static_cast<std::uint32_t>(track.size()), 4) + track;
    }
    return out;
}

TEST(MidiTest, NotesByBankProgramAndDrumChannel)
{
    // program 5 on channel 0, a bank select (MSB 1) and two notes, one running; a drum note; a note-on of velocity 0
    const std::string track = std::string("\x00\xC0\x05", 3) + std::string("\x00\xB0\x00\x01", 4) +
                              std::string("\x00\x90\x3C\x40", 4) + std::string("\x10\x3E\x50", 3) +
                              std::string("\x00\xFF\x01\x02hi", 6) + std::string("\x00\x99\x24\x7F", 4) +
                              std::string("\x00\x90\x40\x00", 4) + std::string("\x00\xFF\x2F\x00", 4);
    Played played;
    AddPlayed(Smf({track}), played);
    EXPECT_EQ(played, (Played{{{1, 5, false}, {{60, 64}, {62, 80}}}, {{0, 0, true}, {{36, 127}}}}));
}

TEST(MidiTest, AnRmidHoldsItsSmfInItsDataChunk)
{
    const std::string smf = Smf({std::string("\x00\xFF\x2F\x00", 4)});
    const std::string rmid = "RIFF" + Le(4 + 8 + 3 + 1 + 8 + smf.size(), 4) + "RMID" + "LIST" + Le(3, 4) + "abc" +
                             std::string(1, '\0') + "data" + Le(smf.size(), 4) + smf;
    EXPECT_EQ(StandardMidi(rmid), smf);
    EXPECT_EQ(StandardMidi(smf), smf);
    EXPECT_THROW(StandardMidi("OggS"), AssetError);
}

// A small SoundFont 2 bank: preset 0:0 (two zones: keys 0-59 to instrument 0, keys 60-127 to instrument 1) and
// preset 128:0, the drums (instrument 2); each instrument one zone over all keys and one sample of its own.
std::string Chunk(const std::string& id, const std::string& body)
{
    return id + Le(body.size(), 4) + body + ((body.size() & 1U) != 0 ? std::string(1, '\0') : "");
}

std::string Name(const std::string& name)
{
    std::string out = name;
    out.resize(20, '\0');
    return out;
}

std::string Bank()
{
    const auto gen = [](int oper, int amount) {
        return Le(static_cast<std::uint32_t>(oper), 2) + Le(static_cast<std::uint32_t>(amount), 2);
    };
    const auto range = [](unsigned lo, unsigned hi) { return static_cast<int>(lo | hi << 8U); };
    const std::string phdr = Name("Piano") + Le(0, 2) + Le(0, 2) + Le(0, 2) + std::string(12, '\0') + Name("Drums") +
                             Le(0, 2) + Le(128, 2) + Le(2, 2) + std::string(12, '\0') + Name("EOP") + Le(0, 4) +
                             Le(3, 2) + std::string(12, '\0');
    const std::string pbag = Le(0, 2) + Le(0, 2) + Le(2, 2) + Le(0, 2) + Le(4, 2) + Le(0, 2) + Le(5, 2) + Le(0, 2);
    const std::string pgen =
        gen(43, range(0, 59)) + gen(41, 0) + gen(43, range(60, 127)) + gen(41, 1) + gen(41, 2) + gen(0, 0);
    const std::string inst =
        Name("Low") + Le(0, 2) + Name("High") + Le(1, 2) + Name("Kit") + Le(2, 2) + Name("EOI") + Le(3, 2);
    const std::string ibag = Le(0, 2) + Le(0, 2) + Le(1, 2) + Le(0, 2) + Le(2, 2) + Le(0, 2) + Le(3, 2) + Le(0, 2);
    const std::string igen = gen(53, 0) + gen(53, 1) + gen(53, 2) + gen(0, 0);
    std::string shdr;
    std::string smpl;
    for (int s = 0; s < 3; ++s) {
        const std::uint32_t start = static_cast<std::uint32_t>(smpl.size() / 2);
        smpl += std::string(20, static_cast<char>('a' + s)) + std::string(92, '\0');
        shdr += Name("S" + std::to_string(s)) + Le(start, 4) + Le(start + 10, 4) + Le(start + 2, 4) + Le(start + 8, 4) +
                Le(22050, 4) + Le(60, 1) + Le(0, 1) + Le(0, 2) + Le(1, 2);
    }
    shdr += Name("EOS") + std::string(26, '\0');
    const std::string mod(10, '\0');
    const std::string pdta = "pdta" + Chunk("phdr", phdr) + Chunk("pbag", pbag) + Chunk("pmod", mod) +
                             Chunk("pgen", pgen) + Chunk("inst", inst) + Chunk("ibag", ibag) + Chunk("imod", mod) +
                             Chunk("igen", igen) + Chunk("shdr", shdr);
    const std::string body = "sfbk" +
                             Chunk("LIST", "INFO" + Chunk("ifil", Le(2, 2) + Le(1, 2)) + Chunk("INAM", "Test")) +
                             Chunk("LIST", "sdta" + Chunk("smpl", smpl)) + Chunk("LIST", pdta);
    return "RIFF" + Le(body.size(), 4) + body;
}

TEST(CutTest, KeepsWhatTheNotesReachAndNothingElse)
{
    std::size_t presets = 0;
    const std::string cut = CutBank(Bank(), Played{{{0, 0, false}, {{70, 100}}}}, &presets);
    EXPECT_EQ(presets, 1U);
    // only the high zone's instrument and sample stay, renumbered
    EXPECT_NE(cut.find("High"), std::string::npos);
    EXPECT_EQ(cut.find("Low"), std::string::npos);
    EXPECT_EQ(cut.find("Drums"), std::string::npos);
    EXPECT_NE(cut.find(std::string(20, 'b')), std::string::npos);
    EXPECT_EQ(cut.find(std::string(20, 'a')), std::string::npos);
    EXPECT_NE(cut.find("INAM"), std::string::npos);
    // a cut of the cut for the same notes is the same bank
    EXPECT_EQ(CutBank(cut, Played{{{0, 0, false}, {{70, 100}}}}), cut);
    EXPECT_EQ(cut.substr(0, 4), "RIFF");
    EXPECT_EQ(U32(cut, 4, "test") + 8, cut.size());
}

TEST(CutTest, DrumsFallBackAsTinySoundFontDoes)
{
    std::size_t presets = 0;
    // bank 5 on the drum channel: 128|5 is not there, so 128:0 plays it
    const std::string cut = CutBank(Bank(), Played{{{5, 0, true}, {{36, 90}}}}, &presets);
    EXPECT_EQ(presets, 1U);
    EXPECT_NE(cut.find("Kit"), std::string::npos);
    EXPECT_EQ(cut.find("Piano"), std::string::npos);
}

TEST(CutTest, NotABank)
{
    EXPECT_THROW(CutBank("RIFF\0\0\0\0WAVE", {}), AssetError);
}

BankStep StepWith(std::vector<std::optional<std::string>> answers, std::vector<std::string>& said,
                  std::vector<int>& waits)
{
    BankStep step;
    auto queue = std::make_shared<std::vector<std::optional<std::string>>>(std::move(answers));
    step.download = [queue](const std::string&, std::string& error) {
        std::optional<std::string> answer = queue->front();
        queue->erase(queue->begin());
        if (!answer) {
            error = "no route";
        }
        return answer;
    };
    step.wait = [&waits](int seconds) { waits.push_back(seconds); };
    step.say = [&said](const std::string& line) { said.push_back(line); };
    return step;
}

TEST(DownloadTest, AFailedTryIsTriedAgain)
{
    std::vector<std::string> said;
    std::vector<int> waits;
    const BankStep step = StepWith({std::nullopt, std::string("bank")}, said, waits);
    EXPECT_EQ(Fetch(step, "https://example.org/x", Sha256Hex("bank"), ""), "bank");
    EXPECT_EQ(waits, std::vector<int>{5});
    EXPECT_EQ(said.size(), 1U);
}

TEST(DownloadTest, FourFailuresStopWithTheWayOut)
{
    std::vector<std::string> said;
    std::vector<int> waits;
    const BankStep step = StepWith({std::nullopt, std::nullopt, std::nullopt, std::nullopt}, said, waits);
    try {
        Fetch(step, "https://example.org/x", Sha256Hex("bank"), "Download it yourself.");
        FAIL();
    } catch (const AssetError& e) {
        EXPECT_NE(std::string(e.what()).find("after 4 tries. Download it yourself."), std::string::npos) << e.what();
    }
    EXPECT_EQ(waits, (std::vector<int>{5, 15, 45}));
}

TEST(DownloadTest, AWrongDownloadIsRefused)
{
    std::vector<std::string> said;
    std::vector<int> waits;
    const BankStep step = StepWith({std::string("other")}, said, waits);
    EXPECT_THROW(Fetch(step, "https://example.org/x", Sha256Hex("bank"), ""), AssetError);
}

// A bank newer than every MIDI file is still not known to be theirs: with no record of what it was made from, it is
// made again (here the download fails, which shows it was tried).
TEST(MakeBankTest, ABankNewerThanTheMusicIsNotEnough)
{
    test::Folder folder;
    const fs::path midi = folder.write("assets/mfx/mfx001.mid", Smf({}));
    const fs::path bank = folder.write("assets/verity/music/GeneralUser-GS.sf2", "bank");
    folder.write("assets/verity/music/LICENSE-GeneralUser-GS.txt", "licence");
    fs::last_write_time(midi, fs::last_write_time(bank) - std::chrono::hours(1));
    std::vector<std::string> said;
    std::vector<int> waits;
    BankStep step = StepWith({std::nullopt, std::nullopt, std::nullopt, std::nullopt}, said, waits);
    step.assets = folder.path() / "assets";
    step.out = folder.path() / "assets/verity/music";
    EXPECT_THROW(MakeBank(step), AssetError);
    EXPECT_EQ(waits.size(), 3U);
}

// The bank is kept while its record matches: the same music (each file's size and SHA-256), the same pins, and the
// bank and licence as they were written. A changed file under an older date, or a bank cut short, makes it again.
TEST(MakeBankTest, AFreshBankIsKeptAndAWrongLocalOneRefused)
{
    test::Folder folder;
    const fs::path midi = folder.write("assets/mfx/mfx001.mid", Smf({}));
    const fs::path bank = folder.write("assets/verity/music/GeneralUser-GS.sf2", "bank");
    folder.write("assets/verity/music/LICENSE-GeneralUser-GS.txt", "licence");
    std::vector<std::string> said;
    std::vector<int> waits;
    BankStep step = StepWith({}, said, waits);
    step.assets = folder.path() / "assets";
    step.out = folder.path() / "assets/verity/music";
    RecordBank(step);
    MakeBank(step);
    ASSERT_EQ(said.size(), 1U);
    EXPECT_NE(said[0].find("is up to date"), std::string::npos);
    const fs::file_time_type when = fs::last_write_time(midi);
    folder.write("assets/mfx/mfx001.mid", Smf({"x"}));
    fs::last_write_time(midi, when - std::chrono::hours(1));
    EXPECT_FALSE(BankIsCurrent(step));
    RecordBank(step);
    EXPECT_TRUE(BankIsCurrent(step));
    folder.write("assets/verity/music/GeneralUser-GS.sf2", "ban");
    fs::last_write_time(bank, when + std::chrono::hours(1));
    EXPECT_FALSE(BankIsCurrent(step));
    step.local = folder.write("not-the-bank.sf2", "x");
    EXPECT_THROW(MakeBank(step), AssetError);
    test::Folder none;
    step.assets = none.path();
    EXPECT_THROW(MakeBank(step), AssetError);
}

TEST(PinsTest, TheProgramsPinsAreThePinsFile)
{
    EXPECT_EQ(PinnedBank().name, "GeneralUser-GS.sf2");
    EXPECT_EQ(PinnedBank().sha256, "9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe");
    EXPECT_EQ(PinnedLicence().name, "LICENSE-GeneralUser-GS.txt");
    EXPECT_NE(PinnedLicence().url.find(VERITY_MUSIC_COMMIT), std::string::npos);
}

} // namespace
} // namespace verity::tools::assets
