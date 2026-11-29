// The 0.3.29K client's opt-in fixes and the others' TP (client/adapt/Fixes.h, OthersTp.h; docs/client/ADAPTATIONS.md,
// A030-A035), on K's own units, built with the legacy prelude as in the game (client_game_tests_0329k). Each fix is
// run off (the original's path, its fault where the original had one) and on.
#include <vcl.h>

#include "Animationprotector.h"
#include "Ctrl_hotkeys.h"
#include "Ctrl_interface.h"
#include "Ctrl_notification.h"
#include "Ctrl_popupelement.h"
#include "Ctrl_spells.h"
#include "Ctrl_status.h"
#include "Fixes.h"
#include "Npcvalue.h"
#include "OthersTp.h"
#include "Packetcontrols.h"
#include "Packetoperations.h"
#include "Skillvalue.h"
#include "Skillvalues.h"
#include "Sys_npc.h"
#include "Sys_npcs.h"
#include "Sys_player.h"
#include "Sys_players.h"
#include "Tmainform.h"

#include <ScktComp.hpp>
#include <verity/host/Host.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace {

// Zero-filled storage for an object the code under test only reads fields of, as the game's heap left them: never
// constructed, never freed (the game's objects live for the whole run too). A string member the code writes is made
// with Construct first: zero bytes are no string (MSVC's keeps its capacity in them).
template <class T> T* Zeroed()
{
    void* raw = ::operator new(sizeof(T));
    std::memset(raw, 0, sizeof(T));
    return static_cast<T*>(raw);
}

void Construct(AnsiString& member)
{
    new (&member) AnsiString();
}

// The interface texts (dat006.edf), as many empty lines as the game's ids reach.
TStringList* EmptyTexts()
{
    auto* texts = new TStringList();
    for (int i = 0; i < 1000; i++)
        texts->Add("");
    return texts;
}

// The spell used throughout: id 1, aimed at an npc or a player (target type 0), cast time 2 (8 passes).
constexpr int kSpellId = 1;
constexpr int kOwnId = 7;
constexpr int kOtherId = 12;

// The platform's host, which the stand-ins read the clock from (K's clock(), the cast's time stamps).
class StillHost final : public verity::host::Host {
public:
    std::uint64_t NowMs() override { return 1000; }
    void Sleep(std::uint32_t) override {}
    std::vector<verity::host::Event> PollEvents() override { return {}; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return ""; }
    void ShowMessage(const std::string&, const std::string&) override {}
};

// The main form with what the spell panel, the hotkeys, the balloons, the popup and the TP packet reach: real
// controllers where their constructors make nothing more, zero-filled storage for the rest. Every fix is set off.
struct GameScope {
    StillHost host;
    TMainForm* form = nullptr;
    SpellController* spells = nullptr;
    HotkeysController* hotkeys = nullptr;

    GameScope()
    {
        verity::host::SetCurrent(&host);
        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        form = new (raw) TMainForm(nullptr);
        MainForm = form;
        form->strings = new StringContainer(0);
        form->strings->ui_texts = EmptyTexts();
        form->strings->ui_texts_loaded = true;
        form->files = new FileController();
        // Fonts on, drawing on surfaces that were never created: every Begin fails, so no text is measured or
        // drawn (the platform's canvas with no device context is not one the game draws on).
        form->fonts = new Fonts(true);
        form->OffscreenSurface = new TDx_DrawSurface(nullptr);
        form->config = Zeroed<Config>();
        form->sfx = Zeroed<SfxController>();
        form->map = Zeroed<MapController>();
        form->players = new Players(0);
        form->npcs = new Npcs(0);
        form->skill_values = new SkillValues("./pub/", false);
        form->client = new TClientSocket(nullptr); // not active: a sent packet goes nowhere
        auto* client = Zeroed<Client>();
        client->sender = new PacketOperator();
        client->player_id = kOwnId;
        form->net_client = client;
        auto* animation = Zeroed<AnimationController>();
        animation->notification = Zeroed<Notification>();
        animation->popup = new PopupElement();
        auto* interface = Zeroed<InterfaceController>();
        Construct(interface->status_message);
        Construct(interface->timed_text);
        interface->status = Zeroed<StatusController>();
        spells = new SpellController();
        interface->spells = spells;
        animation->interface_controller = interface;
        hotkeys = new HotkeysController();
        animation->hotkeys = hotkeys;
        form->animation = animation;

        auto* spell = new SkillValue(kSpellId);
        spell->name = "Discover";
        spell->shout = "see";
        spell->cast_time = 2;
        spell->type = 0;
        spell->target_type = 0;
        spell->target_restriction = 0;
        spell->tp_cost = 0;
        spell->sp_cost = 0;
        spell->icon = 5;
        spell->category = 0;
        form->skill_values->records.push_back(spell);

        for (VerityFix fix : {VerityFix::NpcBalloonQueue, VerityFix::SpellPopupGuard, VerityFix::DiscoverSpellTarget,
                              VerityFix::FkeySpellFallback, VerityFix::SpellIconUntilCast})
            VeritySetFixForTest(fix, false);
    }
    ~GameScope()
    {
        MainForm = nullptr;
        verity::host::SetCurrent(nullptr);
    }
    GameScope(const GameScope&) = delete;
    GameScope& operator=(const GameScope&) = delete;

    SkillValue& Spell() { return *form->skill_values->records.front(); }

    // The spell on the panel's grid at the column and row (0-based), as the panel keeps a learned spell.
    void Learn(int col, int row)
    {
        SpellItem item(kSpellId);
        item.grid_x = col;
        item.grid_y = row;
        item.level = 1;
        spells->spells.push_back(item);
    }
};

void SetAll(bool on)
{
    for (VerityFix fix : {VerityFix::NpcBalloonQueue, VerityFix::SpellPopupGuard, VerityFix::DiscoverSpellTarget,
                          VerityFix::FkeySpellFallback, VerityFix::SpellIconUntilCast})
        VeritySetFixForTest(fix, on);
}

// An npc on the map with its balloon shown and `queued` lines waiting, each in the npc colour 4.
Npc* TalkingNpc(int queued)
{
    auto* npc = new Npc(0);
    npc->name = "Wise man";
    npc->balloon_timer = 1;
    npc->balloon_shown = true;
    for (int i = 0; i < 6; i++) {
        npc->queued_balloon_lines[i] = "";
        npc->queued_balloon_styles[i] = 0;
    }
    for (int i = 0; i < queued; i++) {
        npc->queued_balloon_lines[i] = AnsiString("line ") + AnsiString(i + 1);
        npc->queued_balloon_styles[i] = 4;
    }
    npc->queued_balloon_count = queued;
    return npc;
}

std::string Encoded(Client& client, int value, int size)
{
    return client.EncodeNumber(value, size).c_str();
}

} // namespace

TEST_CASE("A030 npcBalloonQueue: on, the six-line queue moves five lines up and never reads past its end")
{
    // The original moved six (i < 6), reading queued_balloon_lines[6]: past the array, which UBSan's bounds check
    // stops on; in the original's memory it was the style array read as a string, a fault (Fixes.h).
    GameScope scope;
    VeritySetFixForTest(VerityFix::NpcBalloonQueue, true);
    Npc* npc = TalkingNpc(6);
    npc->ShowNextBalloon();
    REQUIRE(npc->queued_balloon_count == 5);
    for (int i = 0; i < 5; i++) {
        CAPTURE(i);
        CHECK(npc->queued_balloon_lines[i] == AnsiString("line ") + AnsiString(i + 2));
        CHECK(npc->queued_balloon_styles[i] == 4);
    }
    CHECK(npc->balloon_shown);
    CHECK(npc->balloon != nullptr);
}

TEST_CASE("A030 npcBalloonQueue: off, the original's sixth move faults on a style that is no string, as K did")
{
    GameScope scope;
    Npc* npc = TalkingNpc(3);
    // The moved first style is the npc colour (4): the original's string assignment read through it and faulted.
    CHECK_THROWS_AS(npc->ShowNextBalloon(), Sysutils::EAccessViolation);
    // Where the fault left it: five lines and styles moved, the count not lowered.
    CHECK(npc->queued_balloon_count == 3);
    CHECK(npc->queued_balloon_lines[0] == "line 2");
    CHECK(npc->queued_balloon_lines[1] == "line 3");

    // One line queued over empty slots: the moved first style is 0, the empty string, and no fault.
    Npc* quiet = TalkingNpc(1);
    quiet->ShowNextBalloon();
    CHECK(quiet->queued_balloon_count == 0);
    CHECK(quiet->queued_balloon_lines[5] == "");
    CHECK(quiet->queued_balloon_styles[5] == 1); // the count the original read past the styles
}

TEST_CASE("A031 spellPopupGuard: an npc missing from the npc file shows no popup on, faults off")
{
    GameScope scope;
    PopupElement* popup = scope.form->animation->popup;
    CHECK_THROWS_AS(VerityShowWeaknessPopup(nullptr), Sysutils::EAccessViolation);
    CHECK_FALSE(popup->is_visible);
    VeritySetFixForTest(VerityFix::SpellPopupGuard, true);
    CHECK_FALSE(VerityShowWeaknessPopup(nullptr));
    CHECK_FALSE(popup->is_visible);

    // A known npc shows its weakness either way.
    NpcValue known(1);
    known.name = "Rat";
    known.element_weakness = 3;
    CHECK(VerityShowWeaknessPopup(&known));
    CHECK(popup->is_visible);
    CHECK(popup->weakness == 3);
    CHECK(popup->text == "Rat");
}

TEST_CASE("A032 discoverSpellTarget: off, a discover spell stops before taking a target; on, it waits for one")
{
    GameScope scope;
    scope.Learn(0, 0);
    scope.Spell().type = 3;
    CHECK(scope.spells->UseSpell(kSpellId, 3) == 1);
    CHECK_FALSE(scope.spells->awaiting_target);
    CHECK(scope.spells->selected_spell_id != kSpellId);

    VeritySetFixForTest(VerityFix::DiscoverSpellTarget, true);
    scope.spells->use_cooldown = 0;
    CHECK(scope.spells->UseSpell(kSpellId, 3) == 1);
    CHECK(scope.spells->awaiting_target);
    CHECK(scope.spells->selected_spell_id == kSpellId);
    CHECK(scope.spells->selected_spell_type == 3);
}

TEST_CASE("A033 fkeySpellFallback: an empty hotkey does nothing off; on, it uses the spell in that column and row")
{
    GameScope scope;
    scope.Learn(2, 1); // the third column, the second row
    REQUIRE(scope.hotkeys->slots[2 + 8].id < 0);
    scope.hotkeys->UseHotkey(2, 1);
    CHECK_FALSE(scope.spells->awaiting_target);

    VeritySetFixForTest(VerityFix::FkeySpellFallback, true);
    scope.hotkeys->UseHotkey(2, 0); // the first row of that column is empty: nothing selected
    CHECK_FALSE(scope.spells->awaiting_target);
    CHECK(scope.spells->selected_spell_id == -1);
    scope.hotkeys->UseHotkey(2, 1);
    CHECK(scope.spells->awaiting_target);
    CHECK(scope.spells->selected_spell_id == kSpellId);
}

TEST_CASE("A034 spellIconUntilCast: the icon goes at the chant off; on, it stays until the cast is sent or dropped")
{
    GameScope scope;
    scope.Learn(0, 0);
    SpellController& spells = *scope.spells;
    // Armed, then the target click (Sys_mouse.cpp): the chant and the cast begin, then the selection is cleared.
    auto arm_and_target = [&](int kind, int target) {
        spells.use_cooldown = 0;
        REQUIRE(spells.UseSpell(kSpellId, 3) == 1);
        REQUIRE(spells.IsTargetIconShown());
        spells.BeginCast(kSpellId, kind, target, false);
        spells.ClearSelection();
    };

    arm_and_target(CastTarget_Npc, 4);
    CHECK_FALSE(spells.IsTargetIconShown()); // off: the original's, gone while the cast still counts down
    CHECK(spells.IsCasting());
    spells.CancelCast();

    SetAll(true);
    // The npc target left before the cast was sent: the tick drops the cast, and the icon with it.
    arm_and_target(CastTarget_Npc, 4);
    CHECK(spells.IsTargetIconShown());
    spells.Tick();
    CHECK_FALSE(spells.IsCasting());
    CHECK_FALSE(spells.IsTargetIconShown());

    // A player target still there: the icon stays through the countdown and goes when the cast is sent.
    scope.form->players->players.push_back(Player(1, 1, "other", 0, 0, 1, 0, false));
    scope.form->players->players.back().player_id = kOtherId;
    arm_and_target(CastTarget_Player, kOtherId);
    int passes = 0;
    while (spells.IsCasting() && passes < 20) {
        CHECK(spells.IsTargetIconShown());
        spells.Tick();
        passes++;
    }
    CHECK(passes == 8);
    CHECK_FALSE(spells.IsTargetIconShown());

    // A cast stopped by a walk, a warp or sitting (CancelCast) takes the icon too.
    arm_and_target(CastTarget_Player, kOtherId);
    CHECK(spells.IsTargetIconShown());
    spells.CancelCast();
    CHECK_FALSE(spells.IsTargetIconShown());

    // A self cast never showed the icon and still does not.
    spells.BeginCast(kSpellId, CastTarget_None, -1, false);
    CHECK_FALSE(spells.IsTargetIconShown());
}

TEST_CASE("A035: the others' TP shows each player's drain or recovery and bar, never the own player's")
{
    GameScope scope;
    Players& players = *scope.form->players;
    for (int id : {kOwnId, kOtherId}) {
        players.players.push_back(Player(1, 1, "p", 0, 0, 1, 0, false));
        players.players.back().player_id = id;
    }
    Client& client = *scope.form->net_client;
    auto entry = [&](int id, int percent, int amount) {
        return Encoded(client, id, 2) + Encoded(client, percent, 1) + Encoded(client, amount, 2);
    };
    // A drain: the own entry, an unknown id, the other player, then two bytes short of an entry.
    const std::string drain = Encoded(client, 1, 1) + entry(kOwnId, 40, 9) + entry(99, 50, 5) +
                              entry(kOtherId, 25, 17) + Encoded(client, 3, 2);
    VerityShowOthersTp(AC_LIST, AnsiString(std::string_view(drain)));
    const Player& own = players.players[0];
    const Player& other = players.players[1];
    CHECK_FALSE(own.damage_start); // the own player's TP comes from its own packets
    CHECK(other.damage_start);
    CHECK(other.damage_amount == 17);
    CHECK(other.damage_heal == 2);

    const std::string recovery = Encoded(client, 2, 1) + entry(kOtherId, 80, 30);
    VerityShowOthersTp(AC_LIST, AnsiString(std::string_view(recovery)));
    CHECK(other.damage_amount == 30);
    CHECK(other.damage_heal == 3);

    // Another action or an unknown kind shows nothing.
    players.players[1].damage_amount = 0;
    VerityShowOthersTp(AC_REQUEST, AnsiString(std::string_view(recovery)));
    VerityShowOthersTp(AC_LIST, AnsiString(std::string_view(Encoded(client, 3, 1) + entry(kOtherId, 1, 1))));
    CHECK(other.damage_amount == 0);
}
