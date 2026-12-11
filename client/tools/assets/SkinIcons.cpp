// Synchro's pixel art (SkinArt.h, ArtRows): the small pictures of the game's sprite sheets, each drawn by hand in
// the theme's palette, keeping the meaning the game gives it (a heart is a heart, a skull a skull, a red figure a
// red figure). Each is outlined in near-black when drawn, so it reads on any ground.
#include "SkinArt.h"

#include <map>

namespace verity::tools::assets::synchro {

namespace {

using Rows = std::vector<std::string>;

const std::map<std::string, Rows>& Arts()
{
    static const std::map<std::string, Rows> arts = {
        // ----- chat icons (gfx002 132), 11 x 11 inside their 13 x 13 cells
        {"chatTalk",
         {".wwwwwwwww.", "wwwwwwwwwww", "wwwwwwwwwww", "wwSwwSwwSww", "wwwwwwwwwww", "wwwwwwwwwww", ".wwwwwwwww.",
          "..www......", "..ww.......", "..w........", "..........."}},
        {"chatNote",
         {".wwwwwww...", ".wsssssww..", ".wwwwwwwww.", ".wsssssssw.", ".wwwwwwwww.", ".wsssssssw.", ".wwwwwwwww.",
          ".wsssssw.w.", ".wwwwwwwww.", "...........", "..........."}},
        {"chatError",
         {".wwwwwww...", ".wsssssww..", ".wrwwwwrww.", ".wwrwwrwww.", ".wwwrrwwww.", ".wwwrrwwww.", ".wwrwwrwww.",
          ".wrwwwwrww.", ".wwwwwwwww.", "...........", "..........."}},
        {"chatNoteBack",
         {"..wwwwwww..", "..wsssssw..", "..wwwwwww..", "..wsssssw..", "..wwwwwww..", "...o.......", "..oo.......",
          ".ooooooo...", "..oo.......", "...o.......", "..........."}},
        {"chatGlobe",
         {"...ccccc...", "..cBcccBc..", ".cBBcBcBBc.", "ccccccccccc", "cBBBcBcBBBc", "cBBBcBcBBBc", "ccccccccccc",
          ".cBBcBcBBc.", "..cBcccBc..", "...ccccc...", "..........."}},
        {"chatStar",
         {".....y.....", ".....y.....", "....yyy....", "yyyyyyyyyyy", ".yyyyyyyyy.", "..yyyyyyy..", "..yyyoyyy..",
          ".yyyo.oyyy.", ".yyo...oyy.", ".yo.....oy.", "..........."}},
        {"chatAlert",
         {".....o.....", "....ooo....", "....oRo....", "...ooRoo...", "...ooRoo...", "..oooRooo..", "..oooRooo..",
          ".ooooooooo.", ".ooooRoooo.", "ooooooooooo", "..........."}},
        {"chatFace",
         {"..nnnnnnn..", ".nnnnnnnnn.", ".nnaaaaann.", ".naaaaaaan.", ".naRaaaRan.", ".naaaaaaan.", ".naaaRaaan.",
          "..naaaaan..", "...aaaaa...", "..ooooooo..", ".ooooooooo."}},
        {"chatHeart",
         {"...........", ".rrr...rrr.", "rmmrr.rrrrr", "rmrrrrrrrrr", "rrrrrrrrrrr", ".rrrrrrrrr.", "..rrrrrrr..",
          "...rrrrr...", "....rrr....", ".....r.....", "..........."}},
        {"chatPlayer",
         {"....aaa....", "...aaaaa...", "...aaaaa...", "....aaa....", "...........", "..aaaaaaa..", ".aaaaaaaaa.",
          ".aaaaaaaaa.", ".aa.aaa.aa.", "....a.a....", "....a.a...."}},
        {"chatParty",
         {".aaa...ooo.", "aaaaa.ooooo", "aaaaa.ooooo", ".aaa...ooo.", "...........", "aaaaaaooooo", "aaaaaaooooo",
          "aaaaaaooooo", "a.aa.oo.o.o", "..aa..o.o..", "..a.a.o.o.."}},
        {"chatPartyDark",
         {".sss...SSS.", "sssss.SSSSS", "sssss.SSSSS", ".sss...SSS.", "...........", "ssssssSSSSS", "ssssssSSSSS",
          "ssssssSSSSS", "s.ss.SS.S.S", "..ss..S.S..", "..s.s.S.S.."}},
        {"chatGm",
         {".y...a...y.", "yy..aaa..yy", "yyy.aaa.yyy", "yyyy.a.yyyy", ".yyyaaayyy.", "..yaaaaay..", "...aaaaa...",
          "...aaaaa...", "...a...a...", "...a...a...", "..........."}},
        {"chatGmRed",
         {".r...a...r.", "rr..aaa..rr", "rrr.aaa.rrr", "rrrr.a.rrrr", ".rrraaarrr.", "..raaaaar..", "...aaaaa...",
          "...aaaaa...", "...a...a...", "...a...a...", "..........."}},
        {"chatHgm",
         {"y..y.y.y..y", "yy.yyyyy.yy", "yyy.aaa.yyy", "yyyyaaayyyy", "yyyy.a.yyyy", ".yyyaaayyy.", "..yaaaaay..",
          "...aaaaa...", "...aaaaa...", "...a...a...", "...a...a..."}},
        {"chatHgmRed",
         {"r..r.r.r..r", "rr.rrrrr.rr", "rrr.aaa.rrr", "rrrraaarrrr", "rrrr.a.rrrr", ".rrraaarrr.", "..raaaaar..",
          "...aaaaa...", "...aaaaa...", "...a...a...", "...a...a..."}},
        {"chatDown",
         {"....aaa....", "....aaa....", "....aaa....", "....aaa....", "aaaaaaaaaaa", ".aaaaaaaaa.", "..aaaaaaa..",
          "...aaaaa...", "....aaa....", ".....a.....", "..........."}},
        {"chatUp",
         {".....a.....", "....aaa....", "...aaaaa...", "..aaaaaaa..", ".aaaaaaaaa.", "aaaaaaaaaaa", "....aaa....",
          "....aaa....", "....aaa....", "....aaa....", "..........."}},
        {"chatDots",
         {"...........", "...........", "...........", "...........", "ww.ww.ww.ww", "ww.ww.ww.ww", "...........",
          "...........", "...........", "...........", "..........."}},
        {"chatGuild",
         {"...yyyyy...", "..yoooooy..", ".yoyyyyyoy.", "yoyyRRRyyoy", "yoyRyyyyyoy", "yoyRyRRRyoy", "yoyRyyyRyoy",
          "yoyyRRRyyoy", ".yoyyyyyoy.", "..yoooooy..", "...yyyyy..."}},
        {"chatSkull",
         {"..WWWWWWW..", ".WWWWWWWWW.", "WWWWWWWWWWW", "WWkkWWWkkWW", "WWkkWWWkkWW", "WWWWWkWWWWW", ".WWWWWWWWW.",
          "..WWWWWWW..", "..WkWkWkW..", "..WWWWWWW..", "..........."}},
        {"chatWtf",
         {"yyyyyyyyyyy", "y.yyyyyyy.y", "y.yyyyyyy.y", ".yyyyyyyyy.", "..yyyyyyy..", "...yyyyy...", ".....y.....",
          ".....y.....", "....ooo....", "..ooooooo..", "..........."}},
        {"chatInfo",
         {".wwwwwwwww.", "wwwwwbwwwww", "wwwwwwwwwww", "wwwwbbwwwww", "wwwwwbwwwww", "wwwwwbwwwww", "wwwwbbbwwww",
          ".wwwwwwwww.", ".......www.", "........ww.", ".........w."}},
        {"chatQuest",
         {".nnnnnnnn..", "naaaaaaaan.", ".naaaaaaan.", ".naSSSSan..", ".naaaaaaan.", ".naSSSaan..", ".naaaaarr..",
          ".naaaarrrr.", "naaaaaarr..", ".nnnnnnnn..", "..........."}},

        // ----- bars (gfx002 158): the bar caps, pips and keys
        {"capHeart",
         {".mmm...mmm..", "mwwmm.mmmmm.", "mwmmmmmmmmm.", "mmmmmmmmmmm.", ".mmmmmmmmm..", "..mmmmmmm...",
          "...mmmmm....", "....mmm.....", ".....m......"}},
        {"capVial",
         {".......ss.", "......sWs.", ".....sWs..", "....bbs...", "...bbbb...", "..bbcbb...", ".bbcbb....",
          ".bbbb.....", "..bb......"}},
        {"capPill",
         {"......WW..", ".....WWWW.", "....WWWWW.", "...WWWWr..", "..WWWWrr..", ".WWWrrrr..", ".Wrrrrr...",
          "..rrrr....", "...rr....."}},
        {"capLevel",
         {"....r....", "...rrr...", "..ryyyr..", ".ryyyyyr.", "rrryyyrrr", "..ryyyr..", "..ryyyr..", "..ryyyr..",
          "..rrrrr.."}},
        {"pipHeart", {"mm.mm", "mmmmm", ".mmm.", "..m.."}},
        {"pipHeartDim", {"dd.dd", "ddddd", ".ddd.", "..d.."}},
        {"pipStar", {"..y..", "yyyyy", ".yyy.", ".y.y."}},
        {"pipStarDim", {"..S..", "SSSSS", ".SSS.", ".S.S."}},
        {"keyNext", {"y....", "yy...", "yyy..", "yyyy.", "yyy..", "yy...", "y...."}},
        {"sepTall", {"l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l", "l"}},
        {"sepShort", {"l", "l", "l", "l", "l", "l", "l", "l", "l"}},

        // ----- buffs (gfx002 170): 12 x 16 in their 15-pixel cells, and 6 x 8 small ones
        {"buffNone",
         {"............", "s..........s", ".s........s.", "..s......s..", "...s....s...", "....s..s....",
          ".....ss.....", ".....ss.....", "....s..s....", "...s....s...", "..s......s..", ".s........s.",
          "s..........s", "............", "............", "............"}},
        {"buffWind",
         {"............", "...WWWWWW...", "..W.....W...", ".......W....", "..WWWWWW....", "............",
          ".WWWWWWWWW..", "..........W.", ".........W..", "...WWWWWW...", "............", "..WWWWW.....",
          ".W.....W....", "......W.....", "............", "............"}},
        {"buffPoison",
         {"............", "..pppppppp..", ".pp.......p.", ".p..pppp....", ".p.p....p...", ".p..pp..p...",
          "..p...p.p...", "...ppp..p...", ".......p....", "..ppppp.....", ".p..........", ".p........p.",
          "..pppppppp..", "............", "............", "............"}},
        {"buffGold",
         {"............", "........ww..", ".......wy...", "....yyyyy...", "...yyyyyyy..", "..yywyyyyyo.",
          "..ywyyyyyyo.", "..yyyyyyyoo.", "..yyyyyyyoo.", "..yyyyyyooo.", "...yyyyooo..", "....ooooo...",
          "............", "............", "............", "............"}},
        {"buffSpeed",
         {"............", "............", "ccccccc.....", "........cc..", ".cccccccccc.", "............",
          "cccccccccccc", "............", ".cccccccccc.", "........cc..", "ccccccc.....", "............",
          "............", "............", "............", "............"}},
        {"buffWater",
         {"............", ".....c......", ".....c......", "....ccc.....", "....ccc.....", "...ccccc....",
          "..cccccWc...", "..ccccccWc..", ".cccccccWc..", ".ccccccccc..", ".ccccccccc..", "..ccccccc...",
          "...ccccc....", "............", "............", "............"}},
        {"buffFire",
         {"............", ".....o......", "....oo......", "....oo..o...", "...ooo.oo...", "..oooooooo..",
          "..ooyooooo..", ".oooyyoyooo.", ".ooyyyyyyoo.", ".ooyywwyyoo.", ".ooyywwyyoo.", "..ooywwyoo..",
          "...oooooo...", "............", "............", "............"}},
        {"buffShield",
         {"............", ".W...WW...W.", ".W...WW...W.", ".W...WW...W.", ".W...WW...W.", ".W...WW...W.",
          ".W...WW...W.", ".W...WW...W.", ".W...WW...W.", ".W...WW...W.", ".W...WW...W.", ".W...WW...W.",
          ".W...WW...W.", "............", "............", "............"}},
        {"buffNoneSmall", {"s....s", ".s..s.", "..ss..", "..ss..", ".s..s.", "s....s", "......", "......"}},
        {"buffWindSmall", {".WWWW.", "....W.", "WWWW..", "......", "WWWWW.", ".....W", ".WWW..", "......"}},
        {"buffPoisonSmall", {".pppp.", "p.....", "p.pp..", "p...p.", ".ppp..", ".....p", ".pppp.", "......"}},
        {"buffGoldSmall", {"....w.", ".yyy..", "yywyo.", "ywyyo.", "yyyoo.", ".ooo..", "......", "......"}},
        {"buffSpeedSmall", {"cccc..", "....c.", "cccccc", "....c.", "cccc..", "......", "......", "......"}},
        {"buffWaterSmall", {"..c...", "..c...", ".ccc..", "ccccW.", "ccccc.", ".ccc..", "......", "......"}},
        {"buffFireSmall", {"..o...", ".oo.o.", "ooyoo.", "oyyyo.", "oywyo.", ".ooo..", "......", "......"}},
        {"buffShieldSmall", {"W.WW.W", "W.WW.W", "W.WW.W", "W.WW.W", "W.WW.W", "W.WW.W", "......", "......"}},

        // ----- the minimap's things (gfx002 145); X is the thing's own colour, given when drawn
        {"mmChest", {"..nnnnnn.", ".naaaaaan", "nnnnnnnnn", "naaayaaan", "naaaaaaan", "naaaaaaan", "nnnnnnnnn"}},
        {"mmDoor",
         {"..sssss.", ".ssSSSss", "ss....ss", "ss....ss", "ss....ss", "ss....ss", "ss....ss", "ss....ss", "ss....ss",
          "ss....ss", "ss....ss"}},
        {"mmChairLeft", {".....s", ".....s", ".....s", ".....s", "ssssss", "ssssss", "s....s", "s....s"}},
        {"mmChairRight", {"s.....", "s.....", "s.....", "s.....", "ssssss", "ssssss", "s....s", "s....s"}},
        {"mmArmor",
         {".ss..ss.", "ssssssss", "sSssssSs", ".ssssss.", ".sSssSs.", ".ssssss.", ".ssssss.", ".ss..ss.", "........"}},
        {"mmNote", {"...yy..", "...yyy.", "...y.yy", "...y...", "...y...", ".yyy...", "yyyy...", ".yy...."}},
        {"mmSword", {"....W", "...W.", "..W..", "aW...", ".a...", "a.a.."}},
        {"mmBoard", {"nnnnnnnn", "naaaaaan", "naSSSSan", "naaaaaan", "nnnnnnnn", "...nn...", "...nn..."}},
        {"mmSign", {"nnnnn", "naaan", "nnnnn", "..n..", "..n.."}},
        {"mmFigure",
         {"..XX.", ".XXXX", ".XXXX", "..XX.", ".XXXX", "XXXXX", "XXXXX", ".XXX.", ".X.X.", ".X.X.", ".X.X.", "XX.XX"}},
        {"mmFigureRing",
         {"..yy...", ".yXXy..", "y.XX.y.", "yXXXXy.", "XXXXXX.", "yXXXXy.", "y.XX.y.", "y.XX.y.", ".yXXy..", ".y..y..",
          "..yy..."}},
        {"mmFigureWings",
         {"W..XX..W", "WW.XX.WW", "WWXXXXWW", ".WXXXXW.", "..XXXX..", "..XXXX..", "..XXXX..", "...XX...", "...XX...",
          "..X..X.."}},
        {"mmChestTiny", {"nnnn", "nyan", "nnnn"}},
        {"mmDoorTiny", {".ss.", "s..s", "s..s", "s..s"}},
        {"mmChairTiny", {"...s", "...s", "ssss", "s..s"}},
        {"mmArmorTiny", {"s..s", "ssss", ".ss.", ".ss."}},
        {"mmFigureTiny", {".X.", "XXX", "XXX", "X.X"}},
        {"mmNoteTiny", {"..y.", "..yy", "..y.", "yyy.", "yy.."}},
        {"mmSwordTiny", {"...W", "..W.", "aW..", ".a.."}},
        {"mmBoardTiny", {"nnnn", "nSSn", "nnnn", ".n.."}},
        {"mmSignTiny", {"nnn", "nan", ".n."}},

        // ----- emotes (gfx002 138)
        {"heart13",
         {".rrrr...rrrr.", "rmmrrr.rrrrrr", "rmmrrrrrrrrrr", "rmrrrrrrrrrrr", "rrrrrrrrrrrrr", ".rrrrrrrrrrr.",
          "..rrrrrrrrr..", "...rrrrrrr...", "....rrrrr....", ".....rrr.....", "......r......"}},
        {"heart9",
         {".rr...rr.", "rmrr.rrrr", "rmrrrrrrr", "rrrrrrrrr", ".rrrrrrr.", "..rrrrr..", "...rrr...", "....r...."}},
        {"heart7", {".rr.rr.", "rmrrrrr", "rrrrrrr", ".rrrrr.", "..rrr..", "...r..."}},
        {"heart5", {"rr.rr", "rmrrr", ".rrr.", "..r.."}},
        {"note",
         {"....gg..", "....ggg.", "....g.gg", "....g..g", "....g...", "....g...", ".gggg...", "ggggg...", "gggg....",
          ".gg....."}},
        {"person", {".aaa.", "aaaaa", ".aaa.", ".....", "aaaaa", "aaaaa", "a.a.a", ".a.a.", ".a.a."}},
        {"personOrange", {".ooo.", "ooooo", ".ooo.", ".....", "ooooo", "ooooo", "o.o.o", ".o.o.", ".o.o."}},
        {"arrowRight", {"......y..", "......yy.", "yyyyyyyyy", "......yy.", "......y.."}},
        {"arrowLeft", {"..y......", ".yy......", "yyyyyyyyy", ".yy......", "..y......"}},
    };
    return arts;
}

} // namespace

const std::vector<std::string>& ArtRows(const std::string& name)
{
    static const std::vector<std::string> kNone;
    const auto found = Arts().find(name);
    return found == Arts().end() ? kNone : found->second;
}

std::vector<std::string> ArtNames()
{
    std::vector<std::string> names;
    for (const auto& [name, rows] : Arts()) {
        names.push_back(name);
    }
    return names;
}

bool ArtColour(char letter, Colour& colour)
{
    static const std::map<char, Colour> palette = {
        {'k', Colour{6, 4, 5}},       {'d', Colour{74, 7, 0}},      {'R', Colour{150, 20, 16}},
        {'r', Colour{227, 28, 24}},   {'o', Colour{214, 92, 20}},   {'a', Colour{240, 135, 36}},
        {'y', Colour{248, 200, 60}},  {'w', Colour{244, 232, 220}}, {'W', Colour{250, 250, 248}},
        {'s', Colour{170, 162, 156}}, {'S', Colour{84, 78, 76}},    {'g', Colour{94, 227, 155}},
        {'G', Colour{30, 120, 76}},   {'c', Colour{64, 224, 224}},  {'b', Colour{76, 150, 255}},
        {'B', Colour{30, 60, 150}},   {'p', Colour{176, 88, 255}},  {'m', Colour{255, 110, 190}},
        {'n', Colour{132, 70, 24}},   {'l', Colour{123, 70, 20}},
    };
    const auto found = palette.find(letter);
    if (found == palette.end()) {
        return false;
    }
    colour = found->second;
    return true;
}

} // namespace verity::tools::assets::synchro
