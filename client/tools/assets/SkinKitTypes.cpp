// Synchro's kit painters (SkinKit.h): each of the game's interface bitmaps drawn whole in the console kit's anatomy,
// its rectangles measured from the original (its keys, wells and windows where the original's are, so every click
// area and every place the game draws into still lines up). Types A to N after the advisor's mapping of the game's
// bitmaps to the kit's components.
#include "SkinKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools::assets::synchro::kit {

namespace {

// The painter's view of the bitmap being drawn.
struct Job {
    Canvas& k;
    const Picture& original;
    Variant variant;
};

using Painter = void (*)(Job&);

// ----- shared pieces

// The original's colour at a point (for the game's own swatches, which keep their colour in every variant).
Colour OriginalAt(const Job& j, int x, int y)
{
    if (x < 0 || y < 0 || x >= j.original.width || y >= j.original.height) {
        return j.k.c.bg;
    }
    return j.original.pixels[j.original.At(x, y)];
}

// The body of a panel: Original ground, Modern card.
void Body(Canvas& k)
{
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
}

// .eu-dialog: Original a 2 px accent frame with the glow inward (a dialog floats over the map); Modern a card with
// a 1 px edge.
void DialogShell(Canvas& k)
{
    Body(k);
    if (k.O()) {
        k.Frame(0, 0, k.W() - 1, k.H() - 1, k.c.acc, 2);
        k.Glow(1, 1, k.W() - 2, k.H() - 2, k.c.acc, k.c.bg, true);
    } else {
        k.Frame(0, 0, k.W() - 1, k.H() - 1, k.c.line);
    }
}

// .eu-panel: Original 1 px frame; Modern a frameless card.
void PanelShell(Canvas& k)
{
    Body(k);
    if (k.O()) {
        k.Frame(0, 0, k.W() - 1, k.H() - 1, k.c.line2);
    }
}

// A head row in a rectangle the game may write its caption into: Original the strip with a rule under it, Modern
// a rule only. `title` (ours) after the marker; `meta` Micro at the right.
void HeadBox(Canvas& k, int x0, int y0, int x1, int y1, const std::string& title, const std::string& meta = "")
{
    const int h = y1 - y0 + 1;
    if (!title.empty()) {
        k.Head(x0, y0, x1, h, title, meta);
        return;
    }
    if (k.O()) {
        k.Fill(x0, y0, x1, y1, k.c.surf);
        k.HLine(x0, x1, y1, k.c.line2);
    } else {
        k.HLine(x0, x1, y1, k.c.line);
    }
    if (!meta.empty()) {
        k.Text(x1 - (k.O() ? 6 : 8), y0 + (h - k.Cap(TypeRole::kMicro)) / 2, meta, TypeRole::kMicro,
               k.O() ? k.c.muted : k.c.dim, Align::kRight);
    }
}

// A list or text well the game writes into: Original a framed well; Modern the list on the card (a plate inset).
void ListWell(Canvas& k, int x0, int y0, int x1, int y1)
{
    if (k.O()) {
        k.Well(x0, y0, x1, y1);
    } else {
        k.Fill(x0, y0, x1, y1, k.c.bg);
    }
}

// A scroll column the game draws its thumb over: 16 wide, `h` high.
void Scroll(Canvas& k, int x, int y, int h)
{
    k.Scrollbar(x, y, x + 15, y + h - 1);
}

// The rule above a dialog's keys.
void ActionsRule(Canvas& k, int y)
{
    if (k.O()) {
        k.HLine(12, k.W() - 13, y, k.c.line);
    } else {
        k.HLine(1, k.W() - 2, y, k.c.line);
    }
}

// A labelled field: the caption above (Original accent capitals, Modern gold-mid), the well under it.
void Field(Canvas& k, int x0, int y0, int x1, int y1, const std::string& caption)
{
    if (!caption.empty()) {
        k.Text(x0, y0 - 3 - k.Cap(TypeRole::kLabel), caption, TypeRole::kLabel, k.O() ? k.c.acc : k.c.accmid);
    }
    k.Well(x0, y0, x1, y1, !k.O());
}

// A small key with an icon (the HUD's toggles and list keys): Original a framed key in the accent, lit filled;
// Modern a card-2 key, lit in the accent. `danger` draws its icon in the alarm red.
void IconKey(Canvas& k, int x0, int y0, int x1, int y1, const std::string& icon, bool lit, bool danger = false)
{
    if (k.O()) {
        k.Fill(x0, y0, x1, y1, lit ? k.c.acc : k.c.bg);
        k.Frame(x0, y0, x1, y1, lit ? k.c.acc : k.c.line2);
    } else {
        k.Fill(x0, y0, x1, y1, lit ? k.c.acc : k.c.card2);
    }
    const Colour ink = lit ? k.c.accink : (danger ? k.c.alert : (k.O() ? k.c.acc : k.c.ink));
    k.Icon(x0, y0, x1, y1, icon, ink);
}

// The settings row's switch (19 x 15): the game blits it from g2 127 over each row's right end, plain or lit under
// the pointer; a click steps the row's value, so it is drawn as a key with a down chevron.
void SettingSwitch(Canvas& k, int x0, int y0, bool lit)
{
    IconKey(k, x0, y0, x0 + 18, y0 + 14, "chevron", lit);
}

// A flat one-colour icon in a field's left edge.
void FieldIcon(Canvas& k, int x0, int y0, int y1, const std::string& icon)
{
    k.Icon(x0, y0, x0 + 15, y1, icon, k.O() ? k.c.acc : k.c.muted);
}

// ----- A. the game screen's frame and its pieces

void Hud(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    static const std::array<const char*, 6> kLeft = {"home", "crate", "spells", "stats", "chat", "skills"};
    static const std::array<const char*, 5> kRight = {"online", "map", "group", "friends", "settings"};
    k.Fill(0, 0, k.W() - 1, k.H() - 1, c.bg);
    if (k.O()) {
        k.Frame(8, 7, 629, 308, c.line2); // the map window's edge
        k.Fill(8, 309, 631, 472, c.bg);
        k.Frame(8, 309, 631, 472, c.line2);
        // the chat row: a head strip with its field
        k.Fill(9, 310, 630, 326, c.surf);
        k.HLine(9, 630, 327, c.line2);
        k.Marker(14, 315, TypeRole::kLabel);
        k.Text(21, 315, "COMM", TypeRole::kLabel, c.acc);
        k.Well(58, 312, 586, 324);
        // the left column: hazard caps, a readout tile, level cells
        k.VLine(56, 328, 451, c.line2);
        k.Hazard(12, 331, 52, 340);
        k.Text(13, 346, "UNIT", TypeRole::kLabel, c.acc);
        k.Text(13, 357, "01", TypeRole::kValue, c.ink);
        k.Text(13, 381, "EO-0329V", TypeRole::kMicro, c.muted);
        k.HLine(12, 52, 390, c.line);
        for (int r = 0; r < 8; ++r) {
            k.Fill(13, 394 + r * 5, 51, 396 + r * 5, r >= 3 ? c.mint : Blend(c.mint, c.bg, 0.12));
        }
        k.Hazard(12, 439, 52, 448);
        // the key rails
        k.Frame(61, 329, 99, 450, c.acc);
        for (int i = 1; i < 6; ++i) {
            k.HLine(62, 98, 329 + i * 20, c.line);
        }
        k.Frame(589, 349, 627, 450, c.acc);
        for (int i = 1; i < 5; ++i) {
            k.HLine(590, 626, 349 + i * 20, c.line);
        }
        // the status row
        k.HLine(9, 630, 452, c.line2);
        k.Fill(9, 453, 630, 471, c.surf);
        k.Fill(12, 456, 55, 468, c.acc);
        k.Text(34, 459, "STATUS", TypeRole::kLabel, c.accink, Align::kCentre);
        k.VLine(540, 453, 471, c.line2);
        k.HLine(8, 631, 475, c.line);
    } else {
        k.Fill(8, 309, 631, 472, c.card);
        k.Marker(14, 315, TypeRole::kLabel);
        k.Text(21, 315, "COMM", TypeRole::kLabel, c.muted);
        k.HLine(58, 586, 324, c.line2);
        k.HLine(8, 631, 327, c.line);
        k.Hazard(12, 331, 52, 337);
        k.Text(13, 346, "UNIT", TypeRole::kLabel, c.muted);
        k.Text(13, 357, "01", TypeRole::kValue, c.ink);
        k.Text(13, 381, "EO-0329V", TypeRole::kMicro, c.dim);
        k.HLine(12, 52, 390, c.line);
        for (int r = 0; r < 8; ++r) {
            if (r >= 3) {
                k.Fill(13, 394 + r * 5, 51, 396 + r * 5, Blend(c.acc, c.card, 0.45));
                k.HLine(13, 51, 394 + r * 5, c.acc);
            } else {
                k.HLine(13, 51, 396 + r * 5, c.card2);
            }
        }
        k.Hazard(12, 441, 52, 447);
        k.VLine(56, 328, 451, c.line);
        k.Fill(61, 329, 99, 450, c.card2);
        k.Fill(589, 349, 627, 450, c.card2);
        k.HLine(8, 631, 452, c.line);
        k.Fill(12, 457, 13, 467, c.acc);
        k.Text(19, 459, "STATUS", TypeRole::kLabel, c.muted);
        k.VLine(540, 456, 468, c.line);
    }
    const Colour icon = k.O() ? c.acc : c.muted;
    for (int i = 0; i < 6; ++i) {
        k.Icon(62, 330 + i * 20, 98, 349 + i * 20, kLeft[static_cast<std::size_t>(i)], icon);
    }
    for (int i = 0; i < 5; ++i) {
        k.Icon(590, 350 + i * 20, 626, 369 + i * 20, kRight[static_cast<std::size_t>(i)], icon);
    }
    // the friends and ignore keys as the game blits them (g2 127, 17 x 16 at 592 and 609, 311), so the frame under
    // them is the same art; the exit key (g2 139) brings its own
    IconKey(k, 592, 311, 608, 326, "friend", false);
    IconKey(k, 609, 311, 625, 326, "ignore", false, true);
}

// The chat input bar (g2 130) and its end (g2 120): the chat row's field drawn alone.
void ChatBar(Job& j)
{
    Canvas& k = j.k;
    if (k.O()) {
        k.Fill(0, 0, k.W() - 1, k.H() - 1, k.c.surf);
        k.Well(0, 2, k.W() - 1, k.H() - 3);
    } else {
        k.Fill(0, 0, k.W() - 1, k.H() - 1, k.c.card);
        k.HLine(0, k.W() - 1, k.H() - 4, k.c.line2);
    }
}

// A shaped piece (the corner g2 121, the back tabs g2 139 and g1 124): a plain fill with a 1 px edge following the
// original's outline, and a chevron.
void ShapedEdge(Job& j, bool chevrons, int rowsPerState)
{
    Canvas& k = j.k;
    const Picture& o = j.original;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
    for (int y = 0; y < o.height; ++y) {
        for (int x = 0; x < o.width; ++x) {
            if (!o.Drawn(x, y)) {
                continue;
            }
            const bool edge = !o.Drawn(x - 1, y) || !o.Drawn(x + 1, y) || !o.Drawn(x, y - 1) || !o.Drawn(x, y + 1);
            const bool outside = x == 0 || y == 0 || x == o.width - 1 || y == o.height - 1;
            if (edge && !outside) {
                k.Put(x, y, k.O() ? k.c.line2 : k.c.line2);
            }
        }
    }
    if (!chevrons) {
        return;
    }
    for (int s = 0; s * rowsPerState < k.H(); ++s) {
        const int y0 = s * rowsPerState;
        const Colour ink = s == 1 ? k.c.ink : (k.O() ? k.c.acc : k.c.muted);
        const int cx = 10;
        const int cy = y0 + rowsPerState / 2 - 2;
        for (int i = 0; i < 4; ++i) {
            k.Put(cx + i, cy - i, ink);
            k.Put(cx + i, cy + i, ink);
        }
        k.HLine(cx, cx + 9, cy, ink);
    }
}

void Corner(Job& j)
{
    ShapedEdge(j, false, 0);
}

// A corner key (g2 139, the HUD's exit key; g1 124, the menus' back key): the game blits it colour keyed and takes
// clicks only in a small rectangle of it, so it is that rectangle alone, a key with a back arrow, plain then lit, one
// state every `rowsPerState` rows; the rest is transparent (the original's quarter-round outline, traced, ran out of
// the sprite and read as a clipped arc over the panel beside it).
void CornerKey(Job& j, int rowsPerState, int x0, int y0, int x1, int y1)
{
    Canvas& k = j.k;
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    for (int s = 0; s * rowsPerState < k.H(); ++s) {
        const int top = s * rowsPerState;
        IconKey(k, x0, top + y0, x1, top + y1, "back", s == 1);
    }
}

void BackArrow(Job& j)
{
    // hit 594..623 x 333..349 at 590, 328 (Sys_mouse.cpp)
    CornerKey(j, 22, 4, 5, 33, 21);
}

void BackTab(Job& j)
{
    // hit x 594..624, y 11..30 at 589, 0 (Sys_mouse.cpp)
    CornerKey(j, 53, 5, 11, 35, 30);
}

// ----- C. small dialogs

void AmountDialog(Job& j) // g2 154
{
    Canvas& k = j.k;
    DialogShell(k);
    if (k.O()) {
        k.Head(4, 4, k.W() - 5, 18, "AMOUNT", "QTY // 01");
    } else {
        k.Head(1, 1, k.W() - 2, 20, "AMOUNT", "QTY 01");
    }
    Field(k, 36, 73, 228, 91, "AMOUNT");
    ActionsRule(k, 98);
    k.Button(42, 104, 130, 130, "OK", State::kNormal, Kind::kPrimary);
    k.Button(135, 104, 223, 130, "CANCEL");
}

void MessageBox(Job& j) // g1 118
{
    Canvas& k = j.k;
    DialogShell(k);
    const int inset = k.O() ? 4 : 1;
    k.Hazard(inset, inset, k.W() - 1 - inset, inset + 5, true);
    // the head holds the game's title, written at (60, 26) (Gfx_menu.cpp), with the note icon on its row
    HeadBox(k, inset, inset + 6 + (k.O() ? 0 : 1), k.W() - 1 - inset, 44, "", "MSG // 01");
    k.Icon(inset + 4, 24, inset + 20, 39, "note", k.O() ? k.c.acc : k.c.muted);
    ActionsRule(k, 108);
    k.Button(182, 114, 270, 140, "OK", State::kNormal, Kind::kPrimary);
}

void Notice(Job& j) // g1 123: a caption box and a body
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 10, 9, 279, 30, "", "MSG");
}

void PinDialog(Job& j) // g2 177
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, k.O() ? 4 : 1, k.O() ? 4 : 1, k.W() - (k.O() ? 5 : 2), 24, "", "MSG");
    // the scrambled line's bed: the original's is a rounded hole, blitted opaque so black; ours is a well
    k.Well(13, 70, 210, 111, false);
    k.Well(115, 116, 206, 134, !k.O());
}

void ResetStrip(Job& j) // g1 104: two captions on the screen, a panel under them
{
    Canvas& k = j.k;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
    if (k.O()) {
        k.Frame(0, 28, k.W() - 1, k.H() - 1, k.c.line2);
    }
    k.Clear(0, 0, k.W() - 1, 27);
    k.TextSolid(6, 3, "PASSWORD RESET", TypeRole::kLabel, k.O() ? k.c.acc : k.c.ink, true);
    k.TextSolid(6, 16, k.O() ? "TYPE PIN" : "Type pin", TypeRole::kMicro, k.O() ? k.c.muted : k.c.muted, true);
    // the step cursor (234..239 x 4..11), which the game puts before the step being done
    for (int i = 0; i < 4; ++i) {
        k.VLine(235 + i, 4 + i, 11 - i, k.c.acc);
    }
}

void Warning(Job& j) // g1 1, g2 1
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    DialogShell(k);
    const int in = k.O() ? 2 : 1;
    k.Hazard(in, in, k.W() - 1 - in, in + 5, true);
    k.Text(k.W() / 2, 12, "* WARNING *", TypeRole::kLabel, c.alert, Align::kCentre);
    k.Text(k.W() / 2, 23, "ENDLESS RESOURCE FILE", TypeRole::kMicro, c.ink, Align::kCentre);
    k.Well(6, 35, 230, 74, false);
    if (!k.O()) {
        k.Fill(6, 35, 230, 74, c.bg);
    }
    k.Text(12, 43, "IF YOU STEAL ANY OR ALL PARTS OF THIS", TypeRole::kMicro, c.alert);
    k.Text(12, 57, "FILE YOU ARE COMMITING A CRIMINAL ACT.", TypeRole::kMicro, c.alert);
    k.Well(6, 77, 230, 124, false);
    if (!k.O()) {
        k.Fill(6, 77, 230, 124, c.bg);
    }
    k.Text(k.W() / 2, 90, "WWW.ENDLESS-ONLINE.COM", TypeRole::kMicro, c.ink, Align::kCentre);
    k.Text(k.W() / 2, 106, "EO VERITY // SYNCHRO", TypeRole::kMicro, k.O() ? c.muted : c.dim, Align::kCentre);
}

// ----- D. large dialogs

void ShopList(Job& j) // g2 152, 164: a caption box, a list with its scroll bar
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 10, 9, 272, 36, "", "LOG // 01");
    ListWell(k, 10, 39, 272, 247);
    Scroll(k, 252, 44, 199);
    ActionsRule(k, 252);
}

// g2 161 (the performance window, 250 high: no scroll bar in the game) and 167 (the quest dialog, whose head's right
// end takes the quest-list key, so neither head carries a label of its own)
void ShortList(Job& j)
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 10, 9, 272, 36, "", "");
    const bool performance = k.H() == 250;
    const int bottom = performance ? 207 : 147;
    ListWell(k, 10, 39, 272, bottom);
    if (!performance) {
        Scroll(k, 252, 44, bottom - 48);
    }
    // the quest dialog's Cancel and Next start 3 rows above their frames, opaque, and would cut a rule at bottom + 5
    // into three pieces (seen in the game); the list well's own bottom edge closes the list there
    if (performance) {
        ActionsRule(k, bottom + 5);
    }
}

void Trade(Job& j) // g2 150: two panes, each with its own head row
{
    Canvas& k = j.k;
    DialogShell(k);
    for (const int x : {10, 276}) {
        HeadBox(k, x, 9, x + 262, 36, "", "");
        // the game writes each side's status (accepted or not) from x + 187 on, so the cell carries no label of its own
        k.VLine(x + 175, 10, 35, k.c.line);
        ListWell(k, x, 39, x + 262, 247);
        Scroll(k, x + 242, 44, 199);
    }
    ActionsRule(k, 249);
    k.Button(357, 253, 445, 279, "OK", State::kNormal, Kind::kPrimary);
    k.Button(450, 253, 538, 279, "CANCEL");
}

void BigBody(Job& j) // g2 151: one body well and a key
{
    Canvas& k = j.k;
    DialogShell(k);
    ListWell(k, 13, 13, 256, 221);
    ActionsRule(k, 224);
    k.Button(93, 228, 181, 254, "OK", State::kNormal, Kind::kPrimary);
}

void Balance(Job& j) // g2 153
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 10, 14, 256, 41, "BALANCE", "");
    k.Well(124, 16, 254, 39, false);
    ListWell(k, 13, 44, 256, 176);
    ActionsRule(k, 185);
    k.Button(93, 192, 181, 218, "OK", State::kNormal, Kind::kPrimary);
}

void Caption(Job& j) // g2 160: a caption well, a body, a key
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 13, 13, 256, 43, "", "MSG");
    ListWell(k, 13, 48, 256, 143);
    ActionsRule(k, 152);
    k.Button(93, 159, 181, 185, "OK", State::kNormal, Kind::kPrimary);
}

void Board(Job& j) // g2 159: the board's list, and the post form under it
{
    Canvas& k = j.k;
    DialogShell(k);
    if (k.O()) {
        k.Frame(0, 290, k.W() - 1, k.H() - 1, k.c.acc, 2);
        k.Glow(1, 291, k.W() - 2, k.H() - 2, k.c.acc, k.c.bg, true);
        k.Frame(0, 0, k.W() - 1, 289, k.c.acc, 2);
    } else {
        k.HLine(0, k.W() - 1, 289, k.c.line);
        k.HLine(0, k.W() - 1, 290, k.c.line);
    }
    HeadBox(k, 10, 9, 469, 36, "", "LOG // 01");
    ListWell(k, 10, 39, 469, 247);
    Scroll(k, 449, 44, 199);
    k.Text(20, 309, k.O() ? "POSTER NAME" : "Poster name", TypeRole::kLabel, k.O() ? k.c.acc : k.c.accmid);
    k.Text(20, 339, k.O() ? "POST SUBJECT" : "Post subject", TypeRole::kLabel, k.O() ? k.c.acc : k.c.accmid);
    k.Well(140, 299, 469, 326, !k.O());
    k.Well(140, 329, 469, 356, !k.O());
    ListWell(k, 10, 359, 469, 537);
    Scroll(k, 449, 364, 169);
}

void Barber(Job& j) // g2 156: the style well, the preview well, the colour swatches, the price field, the sprite strip
{
    Canvas& k = j.k;
    DialogShell(k);
    ListWell(k, 12, 19, 297, 116);
    ListWell(k, 304, 19, 411, 143);
    // the swatches' bed, and the swatches: the game's colours, flat, in every variant
    k.Fill(37, 118, 274, 144, k.O() ? k.c.bg : k.c.card2);
    if (k.O()) {
        k.Frame(37, 118, 274, 144, k.c.line);
    }
    for (int s = 0; s < 10; ++s) {
        const int x = 49 + s * 22;
        k.Fill(x, 122, x + 14, 136, OriginalAt(j, x + 7, 129));
    }
    Field(k, 37, 150, 201, 177, "");
    // the sprite strip the game blends in (Gfx_game.cpp): the page columns' hover glow (alpha 12, so a light block),
    // the page arrows (alpha 60, 120 hovered), and the reset-style key plain and hovered (alpha 180)
    const Colour light = k.Mono() ? Colour{231, 231, 231} : k.c.acc;
    k.Clear(426, 0, k.W() - 1, 140);
    k.Fill(426, 0, 440, 90, light);
    for (int i = 0; i < 3; ++i) {
        k.VLine(428 + i, 98 - i, 98 + i, k.Mono() ? Colour{231, 231, 231} : k.c.ink);
        k.VLine(434 - i, 98 - i, 98 + i, k.Mono() ? Colour{231, 231, 231} : k.c.ink);
    }
    IconKey(k, 426, 103, 435, 118, "comb", false);
    IconKey(k, 426, 120, 435, 135, "comb", true);
}

void PlainDialog(Job& j) // g1 125 and the plain shells
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, k.O() ? 4 : 1, k.O() ? 4 : 1, k.W() - (k.O() ? 5 : 2), 28, "", "MSG");
}

void News(Job& j) // g1 140
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 10, 12, 349, 50, "READ THIS FIRST", "LOG // 01");
    ListWell(k, 19, 61, 340, 189);
    Scroll(k, 320, 66, 119);
}

// A field's caption on its own (the game draws the field): Original accent capitals, Modern gold-mid sentence case.
void FieldCaption(Canvas& k, int x, int y, const char* original, const char* modern)
{
    k.Text(x, y, k.O() ? original : modern, TypeRole::kLabel, k.O() ? k.c.acc : k.c.accmid);
}

void LoginFields(Job& j) // g1 102: the two captions; the game draws the fields
{
    Canvas& k = j.k;
    DialogShell(k);
    FieldCaption(k, 44, 31, "ACCOUNT NAME", "Account name");
    FieldCaption(k, 44, 61, "PASSWORD", "Password");
}

void LoginAccount(Job& j) // g1 200: a head row and the account caption
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 22, 16, 298, 52, k.O() ? "LOGIN ACCOUNT" : "Login account", "01 // 02");
    FieldCaption(k, 32, 73, "ACCOUNT NAME", "Account name");
}

void Password(Job& j) // g1 121: four fields with their icons, two keys
{
    Canvas& k = j.k;
    DialogShell(k);
    static const std::array<int, 4> kY = {34, 72, 123, 161};
    static const std::array<const char*, 4> kIcon = {"user", "key", "key", "cycle"};
    for (std::size_t i = 0; i < kY.size(); ++i) {
        const int y = kY[i];
        // the caption's bed: the game writes the caption into it
        k.Fill(28, y + 3, 164, y + 25, k.O() ? k.c.surf : k.c.card2);
        if (k.O()) {
            k.VLine(28, y + 3, y + 25, k.c.line);
        }
        k.Well(167, y, 431, y + 28, !k.O());
        FieldIcon(k, 169, y, y + 28, kIcon[i]);
    }
    ActionsRule(k, 207);
    k.Button(219, 216, 307, 242, "OK", State::kNormal, Kind::kPrimary);
    k.Button(312, 216, 400, 242, "CANCEL");
}

// ----- E. the panels in the console's panel area (485 x 119)

void PanelTitle(Canvas& k, const std::string& title, const std::string& meta)
{
    PanelShell(k);
    if (k.O()) {
        k.Head(1, 1, k.W() - 2, 16, title, meta);
    } else {
        k.Head(0, 0, k.W() - 1, 17, title, meta);
    }
}

void ChatPanel(Job& j) // g2 128
{
    Canvas& k = j.k;
    PanelShell(k);
    // the scroll column where the game blits its arrows and takes their clicks (569, 332 and 569, 414 on the screen:
    // Gfx_interface.cpp, Ctrl_chat.cpp): x 467, y 2 to 99; the tab strip (g2 135) covers the rows under it
    Scroll(k, 467, 2, 98);
}

template <int kKind> void TitledPanel(Job& j)
{
    Canvas& k = j.k;
    static const std::array<const char*, 2> kTitles = {"ENDLESS NEWS", "HELP MENU"};
    PanelTitle(k, kTitles[kKind], "LOG // 01");
    Scroll(k, 467, 20, 97);
}

// A list with column heads (g2 136 online, g2 142 party).
void Columns(Canvas& k, const std::vector<std::pair<int, std::string>>& columns, const std::string& meta)
{
    PanelShell(k);
    const int cap = k.Cap(TypeRole::kLabel);
    if (k.O()) {
        k.Fill(1, 1, k.W() - 2, 16, k.c.surf);
        k.HLine(1, k.W() - 2, 17, k.c.line2);
    } else {
        k.HLine(0, k.W() - 1, 17, k.c.line);
    }
    for (const auto& [x, name] : columns) {
        if (k.O()) {
            k.VLine(x - 1, 1, 16, k.c.line);
        }
        k.Text(x + 5, 1 + (16 - cap) / 2, name, TypeRole::kLabel, k.O() ? k.c.acc : k.c.accmid);
    }
    k.Text(k.W() - 22, 6, meta, TypeRole::kMicro, k.O() ? k.c.muted : k.c.dim, Align::kRight);
    Scroll(k, 467, 18, 100);
}

// The online and party lists: the game writes the player or member count at the head's right end (x 580), so the
// heads carry no label of their own there.
void Online(Job& j)
{
    Columns(j.k, {{18, "NAME"}, {155, "TITLE"}, {297, "GUILD"}, {353, "CLASS"}}, "");
}

void Party(Job& j)
{
    Columns(j.k, {{18, "MEMBER"}, {155, "LEVEL"}, {221, "HEALTH"}}, "");
}

// g2 133: four small list heads side by side, 220 apart, each with its body well
void SmallLists(Job& j)
{
    Canvas& k = j.k;
    Body(k);
    for (int p = 0; p < 4; ++p) {
        const int x = 220 * p;
        if (k.O()) {
            k.Frame(x + 4, 4, x + 215, 122, k.c.line2);
            k.Head(x + 5, 5, x + 214, 16, "", "");
        } else {
            k.HLine(x + 4, x + 215, 21, k.c.line);
        }
        ListWell(k, x + 10, 53, x + 208, 116);
        k.Text(x + 10, 30 + 6, p < 9 ? "0" + std::to_string(p + 1) : std::to_string(p + 1), TypeRole::kMicro,
               k.O() ? k.c.acc : k.c.accmid);
    }
}

// g2 134: the character's statistics, a key and value table
void Stats(Job& j)
{
    Canvas& k = j.k;
    PanelShell(k);
    struct Cell {
        int x, w;
    };
    static const std::array<Cell, 4> kColumns = {{{8, 119}, {129, 106}, {236, 109}, {346, 129}}};
    static const std::array<std::array<const char*, 6>, 4> kKeys = {
        {{"STR", "INT", "WIS", "AGI", "CON", "CHA"},
         {"HP", "TP", "DMG", "HIT", "DEF", "EVA"},
         {"NAME", "GUILD", "WEIGHT", "ST.PTS", "SK.PTS", "ELEM"},
         {"", "", "GOLD", "EXP", "TNL", ""}}};
    for (int r = 0; r < 6; ++r) {
        const int y = 6 + 18 * r;
        for (std::size_t col = 0; col < kColumns.size(); ++col) {
            const Cell& cell = kColumns[col];
            int w = cell.w;
            if (col == 2 && r == 0) {
                w = 189;
            } else if (col == 2 && r == 1) {
                w = 239;
            } else if (col == 3 && r < 2) {
                continue;
            }
            const std::string key = kKeys[col][static_cast<std::size_t>(r)];
            if (k.O()) {
                k.Fill(cell.x, y, cell.x + 40, y + 16, k.c.surf);
                k.VLine(cell.x + 41, y, y + 16, k.c.line);
            }
            if (!key.empty()) {
                k.Text(cell.x + 4, y + (17 - k.Cap(TypeRole::kLabel)) / 2, key, TypeRole::kLabel,
                       k.O() ? k.c.acc : k.c.muted);
            }
            k.HLine(cell.x, cell.x + w - 1, y + 17, k.c.line);
        }
    }
    // the level: a small key and value in the top right
    if (k.O()) {
        k.Fill(428, 6, 468, 22, k.c.surf);
    }
    k.Text(432, 6 + (17 - k.Cap(TypeRole::kLabel)) / 2, "LVL", TypeRole::kLabel, k.O() ? k.c.acc : k.c.muted);
}

// g2 147: the game's settings, two columns of key and value rows
void Settings(Job& j)
{
    Canvas& k = j.k;
    PanelShell(k);
    if (k.O()) {
        k.Head(1, 1, k.W() - 2, 16, "GAME SETTINGS", "");
    } else {
        k.Head(0, 0, k.W() - 1, 17, "GAME SETTINGS", "");
    }
    static const std::array<const char*, 5> kLeftO = {"SOUND EFFECTS", "MUSIC", "KEYBOARD LAYOUT", "LANGUAGE",
                                                      "HEAR WHISPERS"};
    static const std::array<const char*, 5> kRightO = {"SHOW BALLOONS", "SHOW SHADOWS", "CURSE FILTER",
                                                       "LOG CHAT TO FILE", "INTERACTION"};
    static const std::array<const char*, 5> kLeftM = {"Sound effects", "Music", "Keyboard layout", "Language",
                                                      "Hear whispers"};
    static const std::array<const char*, 5> kRightM = {"Show balloons", "Show shadows", "Curse filter",
                                                       "Log chat to file", "Interaction"};
    for (int r = 0; r < 5; ++r) {
        const int y = 24 + 18 * r;
        for (int side = 0; side < 2; ++side) {
            const int x = side == 0 ? 8 : 248;
            const auto i = static_cast<std::size_t>(r);
            const char* key = k.O() ? (side == 0 ? kLeftO[i] : kRightO[i]) : (side == 0 ? kLeftM[i] : kRightM[i]);
            k.Text(x + 4, y + (17 - k.Cap(k.O() ? TypeRole::kLabel : TypeRole::kBody)) / 2, key,
                   k.O() ? TypeRole::kLabel : TypeRole::kBody, k.O() ? k.c.acc : k.c.muted);
            // the value's well, clear of the row's switch: the game blits its marker (g2 127, 19 x 15) at x + 207,
            // y + 1 (Gfx_interface.cpp, DrawSettingMarkers) and takes clicks there (Ctrl_settings.cpp), so the well
            // ends three pixels before it and the switch keeps a bed of its own
            k.Well(x + 99, y + 1, x + 203, y + 16, !k.O());
            SettingSwitch(k, x + 207, y + 1, false);
        }
    }
}

// ----- F. cell grids

void Inventory(Job& j) // g2 144
{
    Canvas& k = j.k;
    PanelShell(k);
    k.Grid(12, 8, 17, 4, 26, 26);
    if (k.O()) {
        k.Fill(457, 60, 478, 84, k.c.bg);
        k.Frame(457, 60, 478, 84, k.c.acc);
        k.Fill(457, 87, 478, 111, k.c.bg);
        k.Frame(457, 87, 478, 111, k.c.alert);
    } else {
        k.Fill(457, 60, 478, 84, k.c.card2);
        k.Fill(457, 87, 478, 111, k.Mono() ? Colour{66, 66, 66} : Blend(k.c.alert, k.c.card, 0.20));
    }
    k.Icon(457, 60, 478, 84, "drop", k.O() ? k.c.acc : k.c.ink);
    k.Icon(457, 87, 478, 111, "close", k.c.alert);
}

void Locker(Job& j) // g2 162: the spell panel: the picked spell's well, its level and skill points, sixteen slots
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    PanelShell(k);
    ListWell(k, 5, 5, 92, 74);
    // the readout rows the game writes the level and the points into
    for (int r = 0; r < 2; ++r) {
        const int y = 79 + 18 * r;
        k.Fill(5, y, 92, y + 15, k.O() ? c.surf : c.card2);
        if (k.O()) {
            k.Frame(5, y, 92, y + 15, c.line);
        }
        k.Text(9, y + (16 - k.Cap(TypeRole::kMicro)) / 2, r == 0 ? "LVL" : "SKP", TypeRole::kMicro,
               k.O() ? c.acc : c.accmid);
    }
    // the slots: two rows of eight, each with the bed of its level bar
    k.Grid(99, 7, 8, 2, 45, 52);
    for (int r = 0; r < 2; ++r) {
        for (int i = 0; i < 8; ++i) {
            const int x = 102 + 45 * i;
            const int y = 47 + 52 * r;
            k.Fill(x, y, x + 39, y + 9, k.O() ? c.surf : c.card2);
            if (k.O()) {
                k.Frame(x, y, x + 39, y + 9, c.line);
            }
        }
    }
    Scroll(k, 467, 2, 115);
}

void Hotkeys(Job& j) // g2 172
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    DialogShell(k);
    if (k.O()) {
        k.HLine(4, k.W() - 5, 122, c.line2);
        k.Fill(4, 123, k.W() - 5, k.H() - 5, c.surf);
    } else {
        k.HLine(1, k.W() - 2, 122, c.line);
    }
    // two grids of four by two, the game's slots (51 by 46 from x 18 and x 232, y 25)
    for (const int gx : {18, 232}) {
        k.Grid(gx, 23, 4, 2, 51, 46);
    }
    const int ty = 123 + (k.H() - 5 - 123 - k.Cap(TypeRole::kLabel)) / 2;
    k.Marker(12, ty, TypeRole::kLabel);
    k.Text(18, ty, "HOTKEYS", TypeRole::kLabel, k.O() ? c.acc : c.ink);
    k.Text(k.W() - 12, ty + 1, "ROW 2 // SHIFT", TypeRole::kMicro, k.O() ? c.muted : c.dim, Align::kRight);
    k.Button(183, 133, 271, 159, "OK", State::kNormal, Kind::kPrimary);
}

// The note keys (g2 165 the panel, g2 166 the sheet) and the on-screen keyboards (g1 201, 202).
void KeyCap(Canvas& k, int x0, int y0, int x1, int y1, const std::string& label, bool sharp, bool hover)
{
    const Colours& c = k.c;
    if (k.O()) {
        k.Fill(x0, y0, x1, y1, hover ? c.acc : (sharp ? c.surf : c.bg));
        k.Frame(x0, y0, x1, y1, hover ? c.acc : c.line);
        k.TextMid(x0, y0, x1, y1, label, TypeRole::kMicro, hover ? c.accink : c.ink);
    } else {
        k.Fill(x0, y0, x1, y1, hover ? c.acc : c.card2);
        k.TextMid(x0, y0, x1, y1, label, TypeRole::kMicro, hover ? c.accink : c.ink);
    }
}

const std::array<const char*, 12> kNotes = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

void NoteKeys(Job& j) // g2 165
{
    Canvas& k = j.k;
    DialogShell(k);
    ListWell(k, 13, 12, 256, 76);
    for (int n = 0; n < 36; ++n) {
        const int x = 16 + 20 * (n % 12);
        const int y = 15 + 20 * (n / 12);
        const std::string note = kNotes[static_cast<std::size_t>(n % 12)];
        const std::string label = note.size() == 1 ? note + std::to_string(n / 12 + 1) : note;
        KeyCap(k, x, y, x + 18, y + 18, label, note.size() > 1, false);
    }
}

void NoteSheet(Job& j) // g2 166
{
    Canvas& k = j.k;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
    for (int n = 0; n < 36; ++n) {
        const int x = 20 * (n % 12);
        const int y = 20 * (n / 12);
        const std::string note = kNotes[static_cast<std::size_t>(n % 12)];
        const std::string label = note.size() == 1 ? note + std::to_string(n / 12 + 1) : note;
        KeyCap(k, x + 1, y + 1, x + 19, y + 19, label, note.size() > 1, true);
    }
}

void Keyboard(Canvas& k, int x0, int y0, bool hover)
{
    static const std::array<const char*, 6> kRows = {"ABCDEF", "GHIJKL", "MNOPQR", "STUVWX", "YZ0123", "456789"};
    for (int r = 0; r < 6; ++r) {
        for (int col = 0; col < 6; ++col) {
            const int x = x0 + col * 22;
            const int y = y0 + r * 20;
            KeyCap(k, x, y, x + 20, y + 18, std::string(1, kRows[static_cast<std::size_t>(r)][col]), false, hover);
        }
    }
}

void ArrowKeys(Canvas& k, int x0, int y0, bool hover)
{
    const Colour ink = hover ? k.c.accink : (k.O() ? k.c.acc : k.c.muted);
    struct KeyAt {
        int x, y;
        const char* icon;
    };
    static const std::array<KeyAt, 4> kKeys = {{{23, 0, "up"}, {0, 20, "left"}, {23, 20, "down"}, {46, 20, "right"}}};
    for (const KeyAt& key : kKeys) {
        const int x = x0 + key.x;
        const int y = y0 + key.y;
        KeyCap(k, x, y, x + 19, y + 16, "", false, hover);
        k.Icon(x, y, x + 19, y + 16, key.icon, ink);
    }
}

void LoginKeys(Job& j) // g1 201: a head row, the letter keys in their well, two fields, the arrow and edit keys
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 22, 16, 298, 52, k.O() ? "LOGIN PASSWORD" : "Login password", "02 // 02");
    ListWell(k, 22, 60, 164, 190);
    Keyboard(k, 28, 66, false);
    Field(k, 175, 72, 297, 96, k.O() ? "ACCOUNT" : "Account");
    Field(k, 175, 116, 297, 140, k.O() ? "PASSWORD" : "Password");
    KeyCap(k, 283, 99, 296, 113, "", false, false);
    k.Icon(283, 99, 296, 113, "cycle", k.O() ? k.c.acc : k.c.muted);
    ArrowKeys(k, 177, 152, false);
    KeyCap(k, 250, 152, 295, 168, "SPACE", false, false);
    KeyCap(k, 250, 172, 295, 188, "ENTER", false, false);
}

void KeysSheet(Job& j) // g1 202: the keys of g1 201 lit, and the arrow keys' hint
{
    Canvas& k = j.k;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
    Keyboard(k, 0, 0, true);
    ArrowKeys(k, 133, 2, true);
    KeyCap(k, 133, 43, 178, 59, "SPACE", false, true);
    KeyCap(k, 133, 63, 178, 79, "ENTER", false, true);
    KeyCap(k, 134, 82, 143, 95, "", false, true);
    k.Icon(134, 82, 143, 95, "cycle", k.c.accink);
    k.Fill(182, 41, 251, 99, k.O() ? k.c.bg : k.c.card2);
    if (k.O()) {
        k.Frame(182, 41, 251, 99, k.c.line2);
    }
    ArrowKeys(k, 184, 52, false);
}

// ----- G. the paperdoll and the character's book

void DetailColumn(Canvas& k, int top)
{
    const Colours& c = k.c;
    const Colour caption = k.O() ? c.acc : c.accmid;
    const int cap = k.Cap(TypeRole::kLabel);
    // The rows where the game writes (DrawPaperdollText, DrawInfoLine: right-aligned to x 379, tops at y 37, 83, 105,
    // 127, 172, 194, 216): the original's wells, 22 high on a 22 pitch, so each line sits in the middle of its well
    // (name 33-55; class, title, partner 78-144; home, guild, rank 167-233), never on a divider.
    k.Text(223, top + 33 - 4 - cap, k.O() ? "NAME" : "Name", TypeRole::kLabel, caption);
    k.Well(223, top + 33, 390, top + 55, !k.O());
    FieldIcon(k, 225, top + 33, top + 55, "user");
    k.Text(223, top + 78 - 4 - cap, k.O() ? "CLASS  TITLE  PARTNER" : "Class, title, partner", TypeRole::kLabel,
           caption);
    k.Text(223, top + 167 - 4 - cap, k.O() ? "HOME  GUILD  RANK" : "Home, guild, rank", TypeRole::kLabel, caption);
    static const std::array<const char*, 3> kFirst = {"C", "T", "P"};
    static const std::array<const char*, 3> kSecond = {"H", "G", "R"};
    const int micro = k.Cap(TypeRole::kMicro);
    for (int r = 0; r < 3; ++r) {
        const auto i = static_cast<std::size_t>(r);
        for (const int y0 : {top + 78, top + 167}) {
            const int y = y0 + 22 * r;
            k.Well(223, y, 390, y + 22, !k.O());
            k.Text(227, y + (23 - micro) / 2, y0 == top + 78 ? kFirst[i] : kSecond[i], TypeRole::kMicro,
                   k.O() ? c.muted : c.dim);
        }
    }
    // the actions' rule under the column only: left of it are the equipment slots (149) or the quest list (169)
    k.HLine(219, k.W() - (k.O() ? 13 : 2), top + 249, c.line);
    // the bed of the status icon the game blits at (241, 262) (Gfx_game.cpp, DrawPaperdollWindow)
    k.Well(235, top + 256, 259, top + 280);
    k.Button(277, top + 254, 365, top + 280, "OK", State::kNormal, Kind::kPrimary);
}

void Paperdoll(Job& j) // g2 149: two layouts, one above the other
{
    Canvas& k = j.k;
    for (const int top : {0, 290}) {
        if (k.O()) {
            k.Fill(0, top, k.W() - 1, top + 289, k.c.bg);
            k.Frame(0, top, k.W() - 1, top + 289, k.c.acc, 2);
            k.Glow(1, top + 1, k.W() - 2, top + 288, k.c.acc, k.c.bg, true);
        } else {
            k.Fill(0, top, k.W() - 1, top + 289, k.c.card);
            k.Frame(0, top, k.W() - 1, top + 289, k.c.line);
        }
        // the equipment slots, where the original's are; slots that touch share a line
        struct Slot {
            int x0, y0, x1, y1;
        };
        static const std::array<Slot, 15> kSlots = {{{83, 16, 144, 75},
                                                     {51, 47, 79, 75},
                                                     {148, 47, 209, 75},
                                                     {18, 78, 79, 181},
                                                     {83, 78, 144, 181},
                                                     {148, 78, 209, 181},
                                                     {18, 184, 79, 243},
                                                     {83, 184, 144, 212},
                                                     {148, 184, 176, 212},
                                                     {181, 184, 209, 212},
                                                     {83, 215, 144, 274},
                                                     {148, 215, 176, 243},
                                                     {181, 215, 209, 243},
                                                     {51, 246, 79, 274},
                                                     {148, 246, 176, 274}}};
        for (const Slot& s : kSlots) {
            if (k.O()) {
                k.Fill(s.x0, top + s.y0, s.x1, top + s.y1, k.c.bg);
                k.Frame(s.x0, top + s.y0, s.x1, top + s.y1, k.c.line2);
            } else {
                k.Fill(s.x0, top + s.y0, s.x1, top + s.y1, k.c.bg);
            }
        }
        if (k.O()) {
            k.Fill(181, top + 246, 209, top + 274, k.c.bg);
            k.Frame(181, top + 246, 209, top + 274, k.c.line2);
        } else {
            k.Fill(181, top + 246, 209, top + 274, k.c.bg);
        }
        DetailColumn(k, top);
    }
}

void Book(Job& j) // g2 169: the quest book with its tabs, and the detail column
{
    Canvas& k = j.k;
    DialogShell(k);
    ListWell(k, 18, 19, 209, 273);
    static const std::array<const char*, 3> kTabs = {"QUESTS", "HISTORY", "PROGRESS"};
    for (int t = 0; t < 3; ++t) {
        const int x0 = 20 + 50 * t;
        const bool selected = t == 0;
        if (k.O()) {
            k.Fill(x0, 5, x0 + 42, 17, selected ? k.c.acc : k.c.surf);
        } else if (selected) {
            k.Fill(x0, 5, x0 + 42, 17, k.c.card2);
            k.Frame(x0, 5, x0 + 42, 17, Colour{74, 74, 74});
        }
        k.TextMid(x0, 5, x0 + 42, 17, kTabs[static_cast<std::size_t>(t)], TypeRole::kMicro,
                  selected ? (k.O() ? k.c.accink : k.c.ink) : k.c.muted);
    }
    Scroll(k, 190, 35, 235);
    DetailColumn(k, 0);
}

// ----- I. keys

// A sheet of keys in rows: each row a label, the first column normal, the second hover.
void KeySheet(Canvas& k, int w, int h, const std::vector<std::string>& labels, int columns, TypeRole role, bool indexes)
{
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    for (std::size_t r = 0; r < labels.size(); ++r) {
        for (int col = 0; col < columns; ++col) {
            const int x0 = col * w;
            const int y0 = static_cast<int>(r) * h;
            const std::string& label = labels[r];
            const bool danger = label == "DELETE" || label == "EXIT GAME";
            const State state = col == 0 ? State::kNormal : State::kHover;
            k.Fill(x0, y0, x0 + w - 1, y0 + h - 1, k.O() ? k.c.bg : k.c.card);
            if (k.O()) {
                k.Button(x0, y0, x0 + w - 2, y0 + h - 2, label, state, danger ? Kind::kDanger : Kind::kSecondary, role);
            } else {
                k.Button(x0 + 1, y0 + 1, x0 + w - 2, y0 + h - 2, label, state,
                         danger ? Kind::kDanger : Kind::kSecondary, role);
            }
            if (indexes && col == 0) {
                const std::string index = (r < 9 ? "0" : "") + std::to_string(r + 1);
                k.Text(x0 + 10, y0 + (h - k.Cap(TypeRole::kMicro)) / 2, index, TypeRole::kMicro,
                       danger ? k.c.alert : (k.O() ? k.c.muted : k.c.dim));
            }
        }
    }
}

void MainMenu(Job& j) // g1 113
{
    KeySheet(j.k, 180, 40, {"CREATE ACCOUNT", "PLAY GAME", "VIEW CREDITS", "EXIT GAME"}, 2, TypeRole::kHeading, true);
}

void SmallKeys(Job& j) // g1 115
{
    KeySheet(j.k, 91, 29, {"CONNECT", "CANCEL", "LOGIN", "DELETE", "OK", "BACK", "ADD", "NEXT", "HISTORY", "PROGRESS"},
             2, TypeRole::kButton, false);
}

void BigKeys(Job& j) // g1 114
{
    KeySheet(j.k, 120, 40, {"CREATE", "CANCEL", "CONNECT", "PASSWORD", "RECOVER"}, 2, TypeRole::kHeading, false);
}

template <int kIndex> void MenuKey(Job& j) // g1 105 to 110: one menu key each
{
    static const std::array<const char*, 6> kLabels = {"VIEW CREDITS", "EXIT GAME",    "CREATE ACCOUNT",
                                                       "PLAY GAME",    "VIEW CREDITS", "EXIT GAME"};
    KeySheet(j.k, 180, 40, {kLabels[kIndex]}, 1, TypeRole::kHeading, false);
}

void RemoveKeys(Job& j) // g2 143: remove, three states of 10 rows
{
    Canvas& k = j.k;
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    for (int s = 0; s < 3; ++s) {
        const int y = 10 * s;
        const Colour ink = s == 0 ? k.c.alert : (s == 1 ? (k.O() ? k.c.muted : k.c.dim) : k.c.ink);
        // ten rows a state leave no room for the type's small capitals to stay apart: the 5 x 7 pixel letters do
        const std::string word = "REMOVE";
        for (std::size_t n = 0; n < word.size(); ++n) {
            const std::vector<std::string>& glyph = Glyph5x7(word[n]);
            for (std::size_t r = 0; r < glyph.size(); ++r) {
                for (std::size_t q = 0; q < glyph[r].size(); ++q) {
                    if (glyph[r][q] == '#') {
                        k.Put(14 + 6 * static_cast<int>(n) + static_cast<int>(q), y + 2 + static_cast<int>(r), ink);
                    }
                }
            }
        }
        k.Line(3, y + 2, 9, y + 8, k.c.alert);
        k.Line(3, y + 8, 9, y + 2, k.c.alert);
    }
}

void HelpKeys(Job& j) // g2 122: the help key, normal and hover
{
    Canvas& k = j.k;
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    k.Fill(0, 1, 30, 16, k.O() ? k.c.bg : k.c.card2);
    if (k.O()) {
        k.Frame(0, 1, 30, 16, k.c.acc);
    }
    k.TextMid(0, 1, 30, 16, "?", TypeRole::kLabel, k.O() ? k.c.acc : k.c.ink);
    k.Fill(0, 17, 29, 31, k.c.acc);
    k.TextMid(0, 17, 29, 31, "?", TypeRole::kLabel, k.c.accink);
}

void PanelKeys(Job& j) // g2 123: 1, 2, drop and close, normal and hover
{
    Canvas& k = j.k;
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    static const std::array<int, 4> kY = {4, 31, 58, 85};
    for (int r = 0; r < 4; ++r) {
        for (int col = 0; col < 2; ++col) {
            const int x0 = col * 23;
            const int y0 = kY[static_cast<std::size_t>(r)];
            const bool hover = col == 1;
            const bool danger = r == 3;
            const Colour edge = danger ? k.c.alert : k.c.acc;
            if (k.O()) {
                k.Fill(x0, y0, x0 + 18, y0 + 17, hover ? edge : k.c.bg);
                k.Frame(x0, y0, x0 + 18, y0 + 17, edge);
            } else {
                k.Fill(x0, y0, x0 + 18, y0 + 17,
                       hover ? (danger ? k.c.alert : k.c.acc) : (danger ? k.c.alertfill : k.c.card2));
            }
            const Colour ink = hover ? (k.O() ? k.c.accink : k.c.accink) : (danger ? k.c.alert : k.c.ink);
            if (r < 2) {
                k.TextMid(x0, y0, x0 + 18, y0 + 17, r == 0 ? "1" : "2", TypeRole::kLabel, ink);
            } else {
                k.Icon(x0, y0, x0 + 18, y0 + 17, r == 2 ? "drop" : "close", ink);
            }
        }
    }
}

void ForgotLink(Job& j) // g1 103: a link, normal and hover
{
    Canvas& k = j.k;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
    const std::string text = k.O() ? "FORGOT PASSWORD?" : "Forgot password?";
    const TypeRole role = k.O() ? TypeRole::kLabel : TypeRole::kBody;
    const int cap = k.Cap(role);
    k.Text(k.W() - 4, (15 - cap) / 2, text, role, k.O() ? k.c.acc : k.c.acc, Align::kRight);
    const int w = k.Text(k.W() - 4, 15 + (15 - cap) / 2, text, role, k.O() ? k.c.ink : k.c.ink, Align::kRight);
    if (!k.O()) {
        k.HLine(k.W() - 4 - w, k.W() - 4, 15 + (15 - cap) / 2 + cap + 1, k.c.ink);
    }
}

// ----- J. tabs and panel keys

void HudKey(Canvas& k, int x0, int y0, const char* icon, bool hover)
{
    const Colours& c = k.c;
    if (k.O()) {
        k.Fill(x0, y0, x0 + 35, y0 + 18, hover ? c.acc : c.bg);
        k.Icon(x0, y0, x0 + 35, y0 + 18, icon, hover ? c.accink : c.acc);
    } else {
        k.Fill(x0, y0, x0 + 35, y0 + 18, c.card2);
        if (hover) {
            k.Fill(x0 + 1, y0 + 1, x0 + 34, y0 + 17, Colour{49, 49, 49});
            k.Frame(x0 + 1, y0 + 1, x0 + 34, y0 + 17, Colour{74, 74, 74});
        }
        k.Icon(x0, y0, x0 + 35, y0 + 18, icon, hover ? c.ink : c.muted);
    }
}

template <int kIcon, bool kHover> void TabKey(Job& j) // g2 102 to 119
{
    static const std::array<const char*, 9> kIcons = {"crate", "spells",  "stats",    "skills", "chat",
                                                      "group", "friends", "settings", "help"};
    j.k.Fill(0, 0, j.k.W() - 1, j.k.H() - 1, j.k.O() ? j.k.c.bg : j.k.c.card2);
    HudKey(j.k, 0, 0, kIcons[kIcon], kHover);
}

void PanelTabs(Job& j) // g2 125: eleven keys, normal and hover
{
    Canvas& k = j.k;
    static const std::array<const char*, 11> kIcons = {"home",   "crate", "spells", "stats",   "chat",    "skills",
                                                       "online", "map",   "group",  "friends", "settings"};
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card2);
    for (int r = 0; r < 11; ++r) {
        HudKey(k, 0, r * 19, kIcons[static_cast<std::size_t>(r)], false);
        HudKey(k, 36, r * 19, kIcons[static_cast<std::size_t>(r)], true);
    }
}

void ChatTabs(Job& j) // g2 131: the chat channels' tabs
{
    Canvas& k = j.k;
    static const std::array<const char*, 8> kTabs = {"PUBLIC", "PRIVATE", "GLOBAL", "GROUP",
                                                     "ADMIN",  "MUTED",   "GUILD",  "COMMAND"};
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.surf : k.c.card);
    if (k.O()) {
        k.HLine(0, k.W() - 1, 20, k.c.line2);
    } else {
        k.HLine(0, k.W() - 1, 20, k.c.line);
    }
    for (int t = 0; t < 8; ++t) {
        const int y = 23 + 21 * t;
        const bool active = t == 0;
        k.Text(k.W() - 4, y + (19 - k.Cap(TypeRole::kLabel)) / 2, kTabs[static_cast<std::size_t>(t)], TypeRole::kLabel,
               active ? (k.O() ? k.c.acc : k.c.ink) : k.c.muted, Align::kRight);
        if (active) {
            k.Fill(8, y + 17, k.W() - 4, y + (k.O() ? 18 : 17), k.O() ? k.c.acc : k.c.acc);
        }
        k.HLine(0, k.W() - 1, y + 20, k.c.line);
    }
}

// ----- O. game art on transparency

// g2 138 emotes, g2 140 level-up and spell wings: the game's own pixel art kept, each pixel recoloured by its
// brightness to the variant's ramp (Original dark amber to accent to ink, Modern dim gold to gold to white, Mono grey).
void Ramp(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    for (int y = 0; y < k.H(); ++y) {
        for (int x = 0; x < k.W(); ++x) {
            if (!j.original.Drawn(x, y)) {
                k.Clear(x, y, x, y);
                continue;
            }
            const Colour o = OriginalAt(j, x, y);
            const double l = (0.299 * o.r + 0.587 * o.g + 0.114 * o.b) / 255.0;
            Colour out;
            if (k.Mono()) {
                const auto v = static_cast<std::uint8_t>(std::clamp(l * 255.0, 16.0, 247.0));
                out = Colour{v, v, v};
            } else {
                const Colour dark = k.O() ? c.line : c.accdim;
                out = l < 0.55 ? Blend(c.acc, dark, l / 0.55) : Blend(c.ink, c.acc, (l - 0.55) / 0.45);
            }
            k.Put(x, y, out);
        }
    }
}

// g2 168: the list rows' marks, eight 15 px tiles (plain, talk, goods, drop, junk, done, plain, plain), and the
// signal bars under them (game art, kept).
void ListIcons(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    for (int y = 0; y < k.H(); ++y) {
        for (int x = 0; x < k.W(); ++x) {
            if (y >= 15 && j.original.Drawn(x, y)) {
                k.Put(x, y, OriginalAt(j, x, y));
            } else {
                k.Clear(x, y, x, y);
            }
        }
    }
    static const std::array<const char*, 8> kIcons = {"", "chat", "crate", "drop", "tagx", "", "", ""};
    const Colour glyph = k.O() ? c.acc : c.accmid;
    for (int i = 0; i < 8; ++i) {
        const int x = 15 * i;
        k.Fill(x, 0, x + 14, 14, k.O() ? c.bg : c.card2);
        if (k.O()) {
            k.Frame(x, 0, x + 14, 14, c.line2);
        }
        const std::string icon = kIcons[static_cast<std::size_t>(i)];
        if (!icon.empty()) {
            k.Icon(x + 1, 1, x + 13, 13, icon, glyph);
        } else if (i == 5) {
            k.Line(x + 4, 7, x + 6, 9, glyph);
            k.Line(x + 6, 9, x + 10, 5, glyph);
        } else {
            k.Fill(x + 6, 6, x + 8, 8, glyph);
        }
    }
}

// g2 173: the edit boxes' sheet: the box ground the game clips to a box's width and writes into (0..300), the caret
// (302..303), the strength meter's housing (313..361) and its fills by level (370..409, six rows of two, weak to
// strong).
void EditSheet(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? c.bg : c.card);
    if (k.O()) {
        k.Frame(0, 0, 300, 19, c.line2);
    } else {
        k.Fill(0, 0, 300, 19, c.bg);
        k.HLine(0, 300, 19, c.line2);
    }
    k.Fill(302, 2, 303, 11, k.O() ? c.acc : c.ink);
    k.Fill(313, 0, 361, 18, k.O() ? c.bg : c.card2);
    k.Frame(313, 0, 361, 18, k.O() ? c.line2 : c.line);
    k.HLine(321, 360, 1, c.line);
    const Colour weak = k.Mono() ? c.muted : c.alert;
    const Colour strong = k.Mono() ? c.ink : (k.O() ? c.mint : c.acc);
    for (int row = 0; row < 6; ++row) {
        k.Fill(370, 2 * row, 409, 2 * row + 1, Blend(strong, weak, row / 5.0));
    }
}

// g2 171: the boss bar's sheet: its back (y 0..4), the health fills the game clips by percent (y 7, 10, 13 and 16,
// two rows each: plenty, low, critical, unknown), and the rank marks at the right (game art, kept).
void BossBar(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    for (int y = 0; y < k.H(); ++y) {
        for (int x = 0; x < k.W(); ++x) {
            if (x >= 206 && j.original.Drawn(x, y)) {
                k.Put(x, y, OriginalAt(j, x, y));
            } else {
                k.Clear(x, y, x, y);
            }
        }
    }
    k.Fill(0, 0, 205, 4, k.O() ? c.bg : c.card);
    k.Frame(0, 0, 205, 4, k.O() ? c.line2 : c.line);
    const std::array<Colour, 4> tones = {k.Mono() ? c.ink : c.mint, k.Mono() ? c.muted : c.acc,
                                         k.Mono() ? c.ink : c.alert, c.muted};
    for (std::size_t row = 0; row < tones.size(); ++row) {
        const int y = 7 + 3 * static_cast<int>(row);
        k.Fill(0, y, 199, y + 1, tones[row]);
    }
}

// g2 129: the scroll bar's parts, 16 x 15 each, top to bottom: thumbs (0, 5, 7, 12, 17), the slider's knob (6), and
// from 1, 8, 13 and 18 the down key and the up key, each normal then pressed.
void ScrollParts(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    const Colour ground = k.O() ? c.bg : c.card;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, ground);
    const Colour thumb = k.O() ? c.ink : c.acc;
    for (int f = 0; f * 15 < k.H(); ++f) {
        const int y = 15 * f;
        const bool isThumb = f == 0 || f == 5 || f == 7 || f == 12 || f == 17;
        if (isThumb) {
            if (k.O()) {
                k.Fill(3, y, 12, y + 14, thumb);
                k.Frame(3, y, 12, y + 14, c.acc);
            } else {
                k.Fill(6, y, 9, y + 14, thumb);
            }
            continue;
        }
        if (f == 6) {
            if (k.O()) {
                k.Fill(0, y + 3, 15, y + 11, thumb);
                k.Frame(0, y + 3, 15, y + 11, c.acc);
            } else {
                k.Fill(0, y + 6, 15, y + 9, thumb);
            }
            continue;
        }
        // 0 down, 1 down pressed, 2 up, 3 up pressed, within the key group the frame is in
        const int part = (f >= 18 ? f - 18 : f >= 13 ? f - 13 : f >= 8 ? f - 8 : f - 1);
        const bool down = part < 2;
        const bool pressed = part % 2 == 1;
        if (k.O()) {
            k.Fill(0, y, 15, y + 14, pressed ? c.acc : c.bg);
            k.Frame(0, y, 15, y + 14, pressed ? c.acc : c.line2);
        }
        const Colour chevron = k.O() ? (pressed ? c.accink : c.ink) : (pressed ? c.ink : c.muted);
        k.Icon(0, y, 15, y + 14, down ? "down" : "up", chevron);
    }
}

// g2 145: the minimap's tiles and marks: each of the game's pixels flat in the tone its hue stands for (players blue,
// npcs and goods the accent, nature mint, hostile red; whites ink, greys muted), dark pixels the 1 px #080808 outline.
// Mono: whites white, the rest in greys by tone.
void MinimapMarks(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    for (int y = 0; y < k.H(); ++y) {
        for (int x = 0; x < k.W(); ++x) {
            if (!j.original.Drawn(x, y)) {
                k.Clear(x, y, x, y);
                continue;
            }
            const Colour o = OriginalAt(j, x, y);
            const int hi = std::max({o.r, o.g, o.b});
            const int lo = std::min({o.r, o.g, o.b});
            Colour out;
            if (hi < 72) {
                out = c.bg;
            } else if (hi - lo < 48) {
                out = hi > 190 ? c.ink : c.muted;
            } else if (o.r >= o.g && o.r >= o.b) {
                // reds, oranges, pinks
                out = o.g > o.b && o.g > o.r / 2 ? c.acc : (o.b > o.r / 2 ? Blend(c.alert, c.ink, 0.55) : c.alert);
            } else if (o.g >= o.b) {
                out = o.r > o.g * 3 / 4 ? c.acc : c.mint;
            } else {
                out = o.r > o.b * 2 / 3 ? Blend(c.alert, c.blue, 0.5) : c.bluelit;
            }
            if (k.Mono()) {
                const int v = (out.r * 299 + out.g * 587 + out.b * 114) / 1000;
                out = v > 200 ? c.ink
                              : Colour{static_cast<std::uint8_t>(std::max(v, 66)),
                                       static_cast<std::uint8_t>(std::max(v, 66)),
                                       static_cast<std::uint8_t>(std::max(v, 66))};
                if (hi < 72) {
                    out = c.bg;
                }
            }
            k.Put(x, y, out);
        }
    }
}

// One tab of the chat strip (g2 135), x0..x1 by 16..30: Original a soft box, lit with a 2 px accent underline;
// Modern on the card, lit with a 1 px accent underline. Its icon at the left.
void StripTab(Canvas& k, int x0, int x1, bool active, const char* icon)
{
    const Colours& c = k.c;
    if (k.O()) {
        k.Fill(x0, 16, x1, 30, active ? c.bg : c.surf);
        k.Frame(x0, 16, x1, 30, active ? c.line2 : c.line);
        if (active) {
            k.Fill(x0 + 1, 29, x1 - 1, 30, c.acc);
        }
    } else {
        k.Fill(x0, 16, x1, 30, active ? c.card2 : c.card);
        if (active) {
            k.HLine(x0, x1, 30, c.acc);
        }
    }
    k.Icon(x0 + 2, 18, x0 + 13, 28, icon, active ? (k.O() ? c.acc : c.ink) : c.muted);
}

void ChatTabStrip(Job& j) // g2 135: the strip under the chat panel, and its tabs (normal and lit)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    k.Fill(0, 0, 440, 14, k.O() ? c.bg : c.card);
    k.HLine(0, 440, 0, k.O() ? c.line2 : c.line);
    StripTab(k, 0, 131, false, "close");
    StripTab(k, 132, 263, true, "close");
    StripTab(k, 264, 306, false, "chat");
    StripTab(k, 307, 349, true, "chat");
    StripTab(k, 350, 392, false, "chat");
    StripTab(k, 393, 435, true, "chat");
    StripTab(k, 440, 457, false, "down");
    StripTab(k, 459, 476, false, "close");
}

// ----- K. the title screens and the character art

void Title(Job& j, int backdrop)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    // the seven backdrops differ in where the lit cluster sits; never on the rows the character select leaves open
    // between its slot frames (y 159 and 283, x 334 on), where a lit cell would show as a stray dash
    static const std::array<std::pair<int, int>, 7> kLit = {
        {{470, 225}, {380, 112}, {540, 345}, {420, 222}, {560, 348}, {330, 228}, {480, 112}}};
    const auto [lx, ly] = kLit[static_cast<std::size_t>(backdrop % 7)];
    k.Fill(0, 0, k.W() - 1, k.H() - 1, c.bg);
    if (k.O()) {
        k.Hazard(0, 0, 639, 9);
        k.Hazard(0, 470, 639, 479);
        k.Fill(236, 72, 618, 420, c.bg);
        k.Frame(236, 72, 618, 420, c.acc);
        k.Hazard(237, 73, 617, 82);
        k.HexField(237, 83, 617, 419, true, lx, ly);
        k.HLine(237, 617, 83, c.acc);
        for (int y = 92; y < 412; y += 8) {
            const bool major = (y / 8) % 5 == 0;
            k.HLine(240, major ? 247 : 243, y, Blend(c.wire[0], c.bg, 0.9));
            k.HLine(major ? 607 : 611, 614, y, Blend(c.wire[2], c.bg, 0.9));
        }
        const int tag = std::max(300, 253 + Canvas::TextWidth("HOLDING", TypeRole::kLabel, k.variant) + 4);
        k.Fill(248, 96, tag, 122, c.bg);
        k.Frame(248, 96, tag, 122, c.acc);
        k.Text(253, 100, "FIELD 01", TypeRole::kMicro, c.acc);
        k.Text(253, 109, "HOLDING", TypeRole::kLabel, c.acc);
        const int online = 24 + Canvas::TextWidth("ENDLESS", TypeRole::kDisplay, k.variant) + 10;
        k.Text(24, 26, "ENDLESS", TypeRole::kDisplay, c.ink);
        k.Text(online, 26, "ONLINE", TypeRole::kDisplay, c.acc);
        k.HLine(24, 212, 66, c.acc);
        k.Text(24, 72, "CLIENT 0.3.29V // CONSOLE READY", TypeRole::kMicro, c.muted);
        k.Fill(24, 96, 212, 134, c.bg);
        k.Frame(24, 96, 212, 134, c.line2);
        k.VLine(118, 97, 133, c.line);
        k.Text(30, 101, "CLIENT", TypeRole::kLabel, c.acc);
        k.Text(30, 111, "0.3.29V", TypeRole::kValue, c.ink);
        k.Text(124, 101, "MODE", TypeRole::kLabel, c.acc);
        k.Text(124, 111, "READY", TypeRole::kValue, c.mint);
        return;
    }
    k.Hazard(0, 0, 639, 6);
    k.Hazard(0, 472, 639, 478);
    k.Fill(236, 72, 618, 420, c.card);
    k.Head(236, 72, 618, 20, "FIELD MONITOR", "CH 01");
    k.Hazard(237, 93, 617, 99);
    k.HexField(237, 101, 617, 419, true, lx, ly + 8);
    const int tag = std::max(300, 254 + Canvas::TextWidth("Holding", TypeRole::kLabel, k.variant) + 5);
    k.Fill(248, 112, tag, 138, Blend(c.card2, c.card, 0.92));
    k.Frame(248, 112, tag, 138, c.line2);
    k.Text(254, 117, "FIELD 01", TypeRole::kMicro, c.accmid);
    k.Text(254, 126, "Holding", TypeRole::kLabel, c.ink);
    k.Text(24, 34, "Endless", TypeRole::kDisplay, c.ink);
    k.Text(24, 64, "Online", TypeRole::kDisplay, k.Mono() ? c.muted : c.acc);
    k.Text(24, 99, "Client 0.3.29V", TypeRole::kMicro, c.dim);
    k.Fill(24, 112, 212, 148, c.card);
    k.VLine(118, 118, 142, c.line);
    k.Text(34, 118, "CLIENT", TypeRole::kLabel, c.muted);
    k.Text(34, 129, "0.3.29V", TypeRole::kValue, c.ink);
    k.Text(128, 118, "MODE", TypeRole::kLabel, c.muted);
    k.Text(128, 129, "READY", TypeRole::kValue, c.acc);
    k.Fill(16, 270, 214, 458, c.card);
}

// g1 101: the game's crescent mark, flat in one colour on the ground, its disc a quiet step above the ground.
void Emblem(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    const Colour mark = k.Mono() ? c.acc : c.alert;
    const Colour disc = k.O() ? c.surf : c.card;
    for (int y = 0; y < k.H(); ++y) {
        for (int x = 0; x < k.W(); ++x) {
            const Colour o = OriginalAt(j, x, y);
            const bool gold = o.r > o.b + 60;
            const bool edge = o.r < 100 && o.g < 100 && o.b < 100;
            const bool grey = !gold && !edge && o.r < 250;
            k.Put(x, y, gold || edge ? mark : (grey ? disc : c.bg));
        }
    }
}

template <int kBackdrop> void TitleScreen(Job& j)
{
    Title(j, kBackdrop);
}

// A channel as the 16-bit screen holds it (the canvas's own rounding, so the colours chosen here are the ones shown).
std::uint8_t Step5(double v)
{
    const int level = static_cast<int>(std::lround(std::clamp(v, 0.0, 255.0) / 255.0 * 31.0));
    return static_cast<std::uint8_t>((level << 3) | (level >> 2));
}

// The character art (g1 141-144 on the title, login and password screens; g1 161-168 beside the account forms and
// the character select): the original reshaded, every line and shade kept. Each pixel's luminance, stretched over
// the picture's own range, is mapped through the variant's ramp: Original the ground through the border's brown and
// the accent to a pale amber, a faint accent edge round the figure; Modern the ground through the gold's middle step
// and the gold to the ink; Mono the ground to the ink. Its mask is the original's exactly (the black key, holes and
// all); a colour within one 16-bit step of grey is made grey, so no dark tone leans red.
void Reshade(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    const Picture& o = j.original;
    struct Stop {
        double at;
        Colour colour;
    };
    std::vector<Stop> ramp;
    if (k.O()) {
        ramp = {{0.0, c.bg}, {0.42, c.line2}, {0.80, c.acc}, {1.0, Blend(c.ink, c.acc, 0.6)}};
    } else if (k.Mono()) {
        ramp = {{0.0, c.bg}, {1.0, c.ink}};
    } else {
        ramp = {{0.0, c.bg}, {0.45, c.accmid}, {0.80, c.acc}, {1.0, c.ink}};
    }
    const auto lumaAt = [&o](std::size_t at) {
        const Colour p = o.pixels[at];
        return 0.299 * p.r + 0.587 * p.g + 0.114 * p.b;
    };
    std::vector<double> lumas;
    for (std::size_t at = 0; at < o.pixels.size(); ++at) {
        if (o.opaque[at] != 0) {
            lumas.push_back(lumaAt(at));
        }
    }
    double lo = 0.0;
    double hi = 255.0;
    if (!lumas.empty()) {
        std::sort(lumas.begin(), lumas.end());
        lo = lumas[lumas.size() * 5 / 1000];
        hi = lumas[lumas.size() * 995 / 1000];
    }
    const double span = std::max(1.0, hi - lo);
    const auto mapped = [&ramp](double t) {
        for (std::size_t i = 1; i < ramp.size(); ++i) {
            if (t <= ramp[i].at || i + 1 == ramp.size()) {
                const double f = std::clamp((t - ramp[i - 1].at) / (ramp[i].at - ramp[i - 1].at), 0.0, 1.0);
                return Blend(ramp[i].colour, ramp[i - 1].colour, f);
            }
        }
        return ramp.back().colour;
    };
    for (int y = 0; y < o.height; ++y) {
        for (int x = 0; x < o.width; ++x) {
            if (!o.Drawn(x, y)) {
                k.Clear(x, y, x, y);
                continue;
            }
            Colour tone = mapped(std::clamp((lumaAt(o.At(x, y)) - lo) / span, 0.0, 1.0));
            const bool edge = !o.Drawn(x - 1, y) || !o.Drawn(x + 1, y) || !o.Drawn(x, y - 1) || !o.Drawn(x, y + 1);
            if (edge && k.O()) {
                tone = Blend(c.acc, tone, 0.45);
            }
            std::array<std::uint8_t, 3> q = {Step5(tone.r), Step5(tone.g), Step5(tone.b)};
            if (*std::max_element(q.begin(), q.end()) - *std::min_element(q.begin(), q.end()) <= 8) {
                std::array<std::uint8_t, 3> sorted = q;
                std::sort(sorted.begin(), sorted.end());
                q = {sorted[1], sorted[1], sorted[1]};
            }
            k.Put(x, y, Colour{q[0], q[1], q[2]});
        }
    }
}

// ----- L. menus

void PlayerMenu(Job& j) // g2 141: the player menu, normal and hover columns
{
    Canvas& k = j.k;
    static const std::array<const char*, 8> kMenuO = {"PAPERDOLL", "BOOK",    "JOIN",   "INVITE",
                                                      "TRADE",     "WHISPER", "FRIEND", "IGNORE"};
    static const std::array<const char*, 8> kMenuM = {"Paperdoll", "Book",    "Join",   "Invite",
                                                      "Trade",     "Whisper", "Friend", "Ignore"};
    static const std::array<int, 8> kRows = {11, 25, 40, 54, 69, 84, 99, 113};
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    for (int col = 0; col < 2; ++col) {
        const int x0 = 4 + 96 * col;
        const int x1 = x0 + 87;
        const bool hover = col == 1;
        if (k.O()) {
            k.Fill(x0, 4, x1, 132, k.c.bg);
            k.Frame(x0, 4, x1, 132, k.c.acc);
            k.Frame(x0 + 1, 5, x1 - 1, 131, Blend(k.c.acc, k.c.bg, 0.25));
        } else {
            k.Fill(x0, 4, x1, 132, k.c.card);
            k.Frame(x0, 4, x1, 132, k.c.line);
        }
        for (std::size_t r = 0; r < kRows.size(); ++r) {
            const int y = kRows[r];
            const bool danger = r == 7;
            if (hover) {
                const Colour fill = k.O() ? (danger ? k.c.alert : k.c.acc)
                                          : (k.Mono() ? Colour{49, 49, 49} : Blend(k.c.acc, k.c.card, 0.10));
                k.Fill(x0 + 2, y - 1, x1 - 2, y + 11, fill);
            }
            const Colour ink = hover ? (k.O() ? k.c.accink : (k.Mono() ? k.c.ink : k.c.acc))
                                     : (danger ? (k.Mono() ? k.c.muted : k.c.alert) : k.c.ink);
            k.Text(x0 + 8, y + (11 - k.Cap(k.O() ? TypeRole::kLabel : TypeRole::kBody)) / 2,
                   k.O() ? kMenuO[r] : kMenuM[r], k.O() ? TypeRole::kLabel : TypeRole::kBody, ink);
        }
    }
}

// ----- B. bars

// g2 126 (the status line's ground, blitted at 99,452 before the game writes a status message at 99,455) and g2 120
// (the clock's, at 543,452): the HUD's status row as it is there, its rule on the top row only, so no line crosses
// where the game writes.
void StatusGround(Job& j)
{
    Canvas& k = j.k;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.surf : k.c.card);
    k.HLine(0, k.W() - 1, 0, k.O() ? k.c.line2 : k.c.line);
}

void LoadingBar(Job& j) // g1 119
{
    Canvas& k = j.k;
    k.Fill(0, 0, k.W() - 1, k.H() - 1, k.O() ? k.c.bg : k.c.card);
    k.Progress(0, 2, k.W() - 1, 1.0, k.c.acc);
}

// ----- more dialogs, measured one by one

void CreateCharacter(Job& j) // g1 120
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    DialogShell(k);
    // the form's group, then its pieces
    if (k.O()) {
        k.Frame(14, 13, 319, 206, c.line);
    } else {
        k.Fill(14, 13, 319, 206, c.card2);
    }
    k.Well(28, 25, 65, 62, false);
    Field(k, 81, 34, 259, 62, k.O() ? "NAME" : "Name");
    FieldIcon(k, 83, 34, 62, "user");
    k.Text(28, 70, k.O() ? "SKIN" : "Skin", TypeRole::kLabel, k.O() ? c.acc : c.accmid);
    k.Well(28, 81, 309, 109, false);
    k.Text(28, 112, k.O() ? "HAIR" : "Hair", TypeRole::kLabel, k.O() ? c.acc : c.accmid);
    k.Well(28, 123, 309, 160, false);
    // the hair colours: the game's own, flat, in every variant
    if (k.O()) {
        k.Frame(49, 162, 284, 187, c.line);
    }
    for (int s = 0; s < 10; ++s) {
        const int x = 59 + 22 * s;
        k.Fill(x, 166, x + 15, 182, OriginalAt(j, x + 8, 174));
    }
    // the preview
    k.Text(391, 45, k.O() ? "PREVIEW" : "Preview", TypeRole::kLabel, k.O() ? c.acc : c.muted, Align::kCentre);
    k.Well(334, 64, 447, 201, false); // starts below the no-hair key (429..439 x 46..61)
    ActionsRule(k, 211);
    k.Button(80, 217, 168, 243, "OK", State::kNormal, Kind::kPrimary);
    k.Button(173, 217, 261, 243, "CANCEL");
}

// g1 122: the create-character form's sprites and the character slots' badges, each at the rectangle the game reads
// (Gfx_menu.cpp): the two gender pictures, the hair page arrows plain and lit, the picked-swatch marker, the lock of an
// unsupported skin, the no-hair key plain and lit, and the admin badges (blitted opaque).
void CreateSprites(Job& j)
{
    Canvas& k = j.k;
    const Colours& c = k.c;
    const Colour ink = k.O() ? c.acc : c.ink;
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    for (int g = 0; g < 2; ++g) {
        const int x0 = 32 * g;
        k.Fill(x0, 0, x0 + 31, 31, k.O() ? c.bg : c.card2);
        if (k.O()) {
            k.Frame(x0, 0, x0 + 31, 31, c.line2);
        }
        k.Icon(x0, 0, x0 + 31, 31, g == 0 ? "female" : "male", ink);
    }
    // the hair page arrows (7 x 11): left plain, left lit, right plain, right lit
    for (int a = 0; a < 4; ++a) {
        const int x0 = 65 + 8 * a;
        const bool lit = a % 2 == 1;
        const Colour arrow = lit ? (k.O() ? c.ink : c.acc) : (k.O() ? c.acc : c.muted);
        for (int i = 0; i < 5; ++i) {
            const int x = a < 2 ? x0 + 1 + i : x0 + 5 - i;
            k.VLine(x, 5 - i, 5 + i, arrow);
        }
    }
    k.Fill(66, 13, 69, 16, c.acc);                           // the picked swatch's marker
    k.Icon(72, 23, 75, 30, "lock", k.O() ? c.acc : c.muted); // the lock
    IconKey(k, 76, 14, 86, 29, "bald", false);               // no hair, plain
    IconKey(k, 87, 14, 97, 29, "bald", true);                // and lit
    k.TextSolid(4, 40, "R122 KEEP BCKW. COMP", TypeRole::kMicro, k.O() ? c.muted : c.dim, false);
    for (int b = 0; b < 2; ++b) {
        const int x0 = b == 0 ? 233 : 252;
        IconKey(k, x0, 39, x0 + 16, 54, b == 0 ? "badgeHigh" : "badgeLow", false);
    }
}

void CharacterSlot(Job& j) // g1 111
{
    Canvas& k = j.k;
    PanelShell(k);
    k.Well(12, 5, 118, 117, false);
    k.Text(128, 9, "CHARACTER", TypeRole::kLabel, k.O() ? k.c.acc : k.c.muted);
    k.Text(261, 9, "SLOT", TypeRole::kMicro, k.O() ? k.c.muted : k.c.dim, Align::kRight);
    k.Well(128, 22, 261, 51, !k.O());
}

void FormLabels(Job& j) // g1 112: the account form's captions on the screen, and its @ keys
{
    Canvas& k = j.k;
    static const std::array<const char*, 6> kO = {"ACCOUNT NAME",        "PASSWORD", "TYPE PASSWORD AGAIN", "REAL NAME",
                                                  "COUNTRY OR LOCATION", "EMAIL"};
    static const std::array<const char*, 6> kM = {"Account name",        "Password", "Type password again", "Real name",
                                                  "Country or location", "Email"};
    static const std::array<int, 6> kY = {0, 14, 29, 45, 60, 76};
    k.Clear(0, 0, k.W() - 1, k.H() - 1);
    for (std::size_t i = 0; i < kY.size(); ++i) {
        const TypeRole role = k.O() ? TypeRole::kLabel : TypeRole::kBody;
        k.TextSolid(2, kY[i] + (14 - k.Cap(role)) / 2, k.O() ? kO[i] : kM[i], role, k.O() ? k.c.acc : k.c.ink, false);
    }
    for (const int x : {4, 21}) {
        k.Fill(x, 93, x + 14, 107, k.O() ? k.c.bg : k.c.card2);
        if (k.O()) {
            k.Frame(x, 93, x + 14, 107, k.c.acc);
        }
        k.TextMid(x, 93, x + 14, 107, "@", TypeRole::kLabel, k.O() ? k.c.acc : k.c.ink);
    }
}

void SkillMaster(Job& j) // g2 157: the main pane with its row slots and scroll bar, three panes under it
{
    Canvas& k = j.k;
    DialogShell(k);
    HeadBox(k, 10, 10, 318, 31, "", ""); // the scroll strip is blitted over the head's right end
    if (k.O()) {
        k.Frame(10, 10, 318, 230, k.c.line2);
        k.Frame(328, 10, 374, 230, k.c.line2);
    } else {
        k.Fill(328, 10, 374, 230, k.c.bg);
    }
    for (int r = 0; r <= 5; ++r) {
        const int y = 69 + 23 * r;
        k.HLine(120, 297, y, k.c.line);
    }
    Scroll(k, 339, 71, 107);
    for (const int y : {242, 300, 360}) {
        ListWell(k, 10, y, 318, y + 48);
    }
}

void JukeDialog(Job& j) // g2 174: a dialog, and sprites at its right
{
    Canvas& k = j.k;
    const Picture parts = DrawBySpec(2, 174, j.original, j.variant);
    k.Paste(parts, 0, 0, k.W() - 1, k.H() - 1);
    k.Fill(0, 0, 287, 289, k.O() ? k.c.bg : k.c.card);
    if (k.O()) {
        k.Frame(0, 0, 287, 289, k.c.acc, 2);
        k.Glow(1, 1, 286, 288, k.c.acc, k.c.bg, true);
    } else {
        k.Frame(0, 0, 287, 289, k.c.line);
    }
    HeadBox(k, 10, 10, 280, 30, "", "CH 01");
    ListWell(k, 10, 33, 280, 230);
}

void DarkPanel(Job& j) // g2 176: a dark pane, and sprites at its right
{
    Canvas& k = j.k;
    const Picture parts = DrawBySpec(2, 176, j.original, j.variant);
    k.Paste(parts, 0, 0, k.W() - 1, k.H() - 1);
    // the window is 406 wide (Gfx_game.cpp visual_doc_rect); x 406..419 holds the four page arrows the game blinks in
    // (alpha 30 to 150), and 40 rows lower their dimmed copies
    k.Fill(0, 0, 405, 289, k.O() ? k.c.bg : k.c.card);
    if (k.O()) {
        k.Frame(0, 0, 405, 289, k.c.acc, 2);
        k.Glow(1, 1, 404, 288, k.c.acc, k.c.bg, true);
    } else {
        k.Frame(0, 0, 405, 289, k.c.line);
    }
    ListWell(k, 12, 12, 392, 253);
    k.Clear(406, 0, k.W() - 1, 79);
    for (int d = 0; d < 2; ++d) {
        const int dy = 40 * d;
        const Colour arrow = d == 0 ? (k.Mono() ? Colour{231, 231, 231} : k.c.acc) : k.c.muted;
        for (int i = 0; i < 6; ++i) {
            k.HLine(412 - i, 412 + i, dy + 3 + i, arrow);      // up
            k.HLine(412 - i, 412 + i, dy + 20 - i, arrow);     // down
            k.VLine(406 + i, dy + 31 - i, dy + 32 + i, arrow); // left
            k.VLine(418 - i, dy + 31 - i, dy + 32 + i, arrow); // right
        }
    }
}

// The small runtime pieces the game reads from g2 127 (its control sheet: Gfx_interface.cpp and Gfx_game.cpp), each
// at the rectangle the game takes it from, in the state it stands for.
void ControlSheetSprites(Canvas& k)
{
    const Colours& c = k.c;
    // the settings rows' switches, plain and lit (GetSettingMarkerRect)
    SettingSwitch(k, 0, 0, false);
    SettingSwitch(k, 19, 0, true);
    // the inventory's hovered cell and the cell a drop is refused on (GetSlotHighlightRect, 23 x 23, blitted opaque
    // under the item's picture)
    for (int s = 0; s < 2; ++s) {
        const int y0 = 186 + 23 * s;
        const Colour edge = s == 0 ? c.acc : c.alert;
        k.Fill(0, y0, 22, y0 + 22, Blend(edge, c.bg, 0.16));
        k.Frame(0, y0, 22, y0 + 22, edge);
    }
    // the player list's filter key (GetListModeIconRect, 12 x 12, opaque over the list's head)
    static const std::array<const char*, 4> kFilters = {"listAll", "listFriends", "listMarked", "listGuild"};
    for (int f = 0; f < 4; ++f) {
        const int x0 = 12 * (f % 2);
        const int y0 = 233 + 13 * (f / 2);
        k.Fill(x0, y0, x0 + 11, y0 + 11, k.O() ? c.surf : c.card);
        k.Icon(x0, y0, x0 + 11, y0 + 11, kFilters[static_cast<std::size_t>(f)], k.O() ? c.acc : c.ink);
    }
    // the HUD's friends and ignore keys, plain and lit (GetSmallTabButtonRect, 17 x 16 at 592 and 609, 311)
    IconKey(k, 0, 259, 16, 274, "friend", false);
    IconKey(k, 0, 275, 16, 290, "friend", true);
    IconKey(k, 17, 259, 33, 274, "ignore", false, true);
    IconKey(k, 17, 275, 33, 290, "ignore", true, true);
    // the light every list's hovered row is blended with (alpha 12 to 25: AlphaBlt and BlitClippedAlpha skip black,
    // so this must be a light colour), and the spell level bar half-blended from its top rows
    k.Fill(0, 405, 231, 440, k.Mono() ? Colour{231, 231, 231} : c.acc);
    // the spell and skill slots' hover frame and its blink (GetSpellSlotFrameRect, 42 x 36, opaque under the icon)
    for (int s = 0; s < 2; ++s) {
        const int x0 = 49 + 49 * s;
        k.Fill(x0, 442, x0 + 41, 477, c.bg);
        k.Frame(x0, 442, x0 + 41, 477, s == 0 ? c.acc : c.accmid);
        k.Frame(x0 + 1, 443, x0 + 40, 476, Blend(s == 0 ? c.acc : c.accmid, c.bg, 0.35));
    }
    // the quest dialog's key between the quest's progress and the quest history (16 x 15 at the head's right end)
    IconKey(k, 303, 242, 318, 256, "pages", false);
}

void DropDialog(Job& j) // g2 127: the drop dialog and its caption bars; its key sheet and tabs by the operations
{
    Canvas& k = j.k;
    const Picture parts = DrawBySpec(2, 127, j.original, j.variant);
    k.Paste(parts, 0, 0, k.W() - 1, k.H() - 1);
    k.Fill(40, 2, 302, 168, k.O() ? k.c.bg : k.c.card);
    if (k.O()) {
        k.Frame(40, 2, 302, 168, k.c.acc, 2);
        k.Glow(41, 3, 301, 167, k.c.acc, k.c.bg, true);
        k.Head(44, 6, 298, 18, "DROP ITEMS", "QTY // 01");
    } else {
        k.Frame(40, 2, 302, 168, k.c.line);
        k.Head(41, 3, 301, 20, "DROP ITEMS", "QTY 01");
    }
    k.Well(60, 94, 186, 114, !k.O());
    k.Well(191, 94, 280, 114, !k.O());
    k.Button(99, 126, 187, 152, "OK", State::kNormal, Kind::kPrimary);
    k.Button(192, 126, 280, 152, "CANCEL");
    // the caption bars: head rows
    static const std::array<const char*, 5> kBars = {"JUNK ITEMS", "GIVE ITEMS", "TRADE ITEMS", "SHOP TRANSFER",
                                                     "BANK TRANSFER"};
    for (int b = 0; b < 5; ++b) {
        const int y = 173 + 24 * b;
        k.Fill(40, y, 282, y + 18, k.O() ? k.c.bg : k.c.card);
        k.Head(40, y, 282, 19, kBars[static_cast<std::size_t>(b)], "");
    }
    ControlSheetSprites(k);
}

// ----- the table

const std::map<std::pair<int, std::uint32_t>, Painter>& Painters()
{
    static const std::map<std::pair<int, std::uint32_t>, Painter> painters = [] {
        std::map<std::pair<int, std::uint32_t>, Painter> t;
        // A
        t[{2, 101}] = Hud;
        t[{2, 120}] = StatusGround;
        t[{2, 130}] = ChatBar;
        t[{2, 121}] = Corner;
        t[{2, 139}] = BackArrow;
        t[{1, 124}] = BackTab;
        // C
        t[{2, 154}] = AmountDialog;
        t[{1, 118}] = MessageBox;
        t[{1, 123}] = Notice;
        t[{2, 177}] = PinDialog;
        t[{1, 104}] = ResetStrip;
        t[{1, 1}] = Warning;
        t[{2, 1}] = Warning;
        // D
        t[{2, 150}] = Trade;
        t[{2, 151}] = BigBody;
        t[{2, 152}] = ShopList;
        t[{2, 164}] = ShopList;
        t[{2, 153}] = Balance;
        t[{2, 156}] = Barber;
        t[{2, 159}] = Board;
        t[{2, 160}] = Caption;
        t[{2, 161}] = ShortList;
        t[{2, 167}] = ShortList;
        t[{1, 125}] = PlainDialog;
        t[{1, 140}] = News;
        t[{1, 101}] = Emblem;
        t[{1, 102}] = LoginFields;
        t[{1, 200}] = LoginAccount;
        t[{1, 121}] = Password;
        // E
        t[{2, 128}] = ChatPanel;
        t[{2, 148}] = TitledPanel<0>;
        t[{2, 163}] = TitledPanel<1>;
        t[{2, 136}] = Online;
        t[{2, 142}] = Party;
        t[{2, 133}] = SmallLists;
        t[{2, 134}] = Stats;
        t[{2, 147}] = Settings;
        // F
        t[{2, 144}] = Inventory;
        t[{2, 162}] = Locker;
        t[{2, 172}] = Hotkeys;
        t[{2, 165}] = NoteKeys;
        t[{2, 166}] = NoteSheet;
        t[{1, 201}] = LoginKeys;
        t[{1, 202}] = KeysSheet;
        // G
        t[{2, 149}] = Paperdoll;
        t[{2, 169}] = Book;
        // I
        t[{1, 113}] = MainMenu;
        t[{1, 115}] = SmallKeys;
        t[{1, 114}] = BigKeys;
        t[{1, 105}] = MenuKey<0>;
        t[{1, 106}] = MenuKey<1>;
        t[{1, 107}] = MenuKey<2>;
        t[{1, 108}] = MenuKey<3>;
        t[{1, 109}] = MenuKey<4>;
        t[{1, 110}] = MenuKey<5>;
        t[{2, 143}] = RemoveKeys;
        t[{2, 122}] = HelpKeys;
        t[{2, 123}] = PanelKeys;
        t[{1, 103}] = ForgotLink;
        // J
        t[{2, 102}] = TabKey<0, false>;
        t[{2, 103}] = TabKey<1, false>;
        t[{2, 104}] = TabKey<2, false>;
        t[{2, 105}] = TabKey<3, false>;
        t[{2, 106}] = TabKey<4, false>;
        t[{2, 107}] = TabKey<5, false>;
        t[{2, 108}] = TabKey<6, false>;
        t[{2, 109}] = TabKey<7, false>;
        t[{2, 110}] = TabKey<8, false>;
        t[{2, 111}] = TabKey<0, true>;
        t[{2, 112}] = TabKey<1, true>;
        t[{2, 113}] = TabKey<2, true>;
        t[{2, 114}] = TabKey<3, true>;
        t[{2, 115}] = TabKey<4, true>;
        t[{2, 116}] = TabKey<5, true>;
        t[{2, 117}] = TabKey<6, true>;
        t[{2, 118}] = TabKey<7, true>;
        t[{2, 119}] = TabKey<8, true>;
        t[{2, 125}] = PanelTabs;
        t[{2, 131}] = ChatTabs;
        t[{2, 135}] = ChatTabStrip;
        t[{2, 138}] = Ramp;
        t[{2, 140}] = Ramp;
        t[{2, 168}] = ListIcons;
        t[{2, 171}] = BossBar;
        t[{2, 129}] = ScrollParts;
        t[{2, 145}] = MinimapMarks;
        // K
        t[{1, 130}] = TitleScreen<0>;
        t[{1, 131}] = TitleScreen<1>;
        t[{1, 132}] = TitleScreen<2>;
        t[{1, 133}] = TitleScreen<3>;
        t[{1, 134}] = TitleScreen<4>;
        t[{1, 135}] = TitleScreen<5>;
        t[{1, 136}] = TitleScreen<6>;
        for (const std::uint32_t id : {141U, 142U, 143U, 144U, 161U, 162U, 163U, 164U, 165U, 166U, 167U, 168U}) {
            t[{1, id}] = Reshade;
        }
        // L
        t[{2, 141}] = PlayerMenu;
        // B
        t[{2, 126}] = StatusGround;
        t[{1, 119}] = LoadingBar;
        t[{2, 173}] = EditSheet;
        // measured one by one
        t[{1, 120}] = CreateCharacter;
        t[{1, 122}] = CreateSprites;
        t[{1, 111}] = CharacterSlot;
        t[{1, 112}] = FormLabels;
        t[{2, 157}] = SkillMaster;
        t[{2, 174}] = JukeDialog;
        t[{2, 176}] = DarkPanel;
        t[{2, 127}] = DropDialog;
        return t;
    }();
    return painters;
}

// Bitmaps whose own shape is ours (sprites and keys on transparency): the canvas's transparency stands.
bool OwnShape(int library, std::uint32_t id)
{
    static const std::array<std::pair<int, std::uint32_t>, 23> kOwn = {
        {{1, 104}, {1, 112}, {1, 113}, {1, 114}, {1, 115}, {2, 141}, {2, 143}, {2, 122},
         {2, 123}, {1, 105}, {2, 127}, {2, 174}, {2, 176}, {2, 138}, {2, 140}, {2, 168},
         {2, 171}, {2, 145}, {2, 139}, {1, 124}, {1, 122}, {2, 177}, {1, 120}}};
    for (const auto& own : kOwn) {
        if (own.first == library && own.second == id) {
            return true;
        }
    }
    // the menu keys, the title screens, which fill the whole screen, and the character art, whose mask is the
    // original's exactly
    return library == 1 && ((id >= 106 && id <= 110) || (id >= 130 && id <= 136) || (id >= 141 && id <= 144) ||
                            (id >= 161 && id <= 168));
}

} // namespace

bool Paint(int library, std::uint32_t id, const Picture& original, Variant variant, Picture& out)
{
    const auto& painters = Painters();
    const auto found = painters.find({library, id});
    if (found == painters.end()) {
        return false;
    }
    Canvas canvas(original, variant, ColoursOf(variant).bg);
    Job job{canvas, original, variant};
    found->second(job);
    out = canvas.Finish(OwnShape(library, id));
    return true;
}

bool Painted(int library, std::uint32_t id)
{
    return Painters().count({library, id}) != 0;
}

bool PaintedOwnShape(int library, std::uint32_t id)
{
    return OwnShape(library, id);
}

} // namespace verity::tools::assets::synchro::kit
