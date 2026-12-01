// The 0.3.29K client's requests the original has no handler for, or handles as 0.0.28 did (ADAPTATIONS.md
// A-V03-PAIRS, A-V03-SWAP, A-V03-ITEMS, A-V03-BOSS; docs/VERSIONS_PLAN.md 2, S1 to S6). The original drops the
// connection on any family and action it does not know, so a 0.3.29K player was disconnected by the login screen's
// recover button, by typing #item or #npc, or by using a title certificate. On a 0.3 connection
// (verity::port::ClientIsV03) these pairs are answered the way the 0.3.29K client reads a server without the feature,
// or taken without a reply where the client expects none [code: 0.3.29K Packetproces.cpp]. A 0.0.28 connection never
// reaches HandlePacket, and nothing here is sent to one. New code, built with the units because it calls them.
#include <vcl.h>

#include <algorithm>
#include <map>

#include "Itemchest.h"
#include "Itemvalue.h"
#include "Itemvalues.h"
#include "MainForm.h"
#include "Map.h"
#include "Mapchest.h"
#include "Mapcontrol.h"
#include "Mysqlcontrols.h"
#include "Npc.h"
#include "Npcdrop.h"
#include "Npcvalue.h"
#include "Npcvalues.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Playerinventory.h"
#include "Players.h"
#include "Playerskill.h"
#include "Quest.h"
#include "Questengine.h"
#include "Queststate.h"
#include "Shopcraft.h"
#include "Shopitem.h"
#include "Shopvalue.h"
#include "Shopvalues.h"

namespace verity::v03 {

namespace {

// The 0.3.29K client's family numbers the 0.0.28 units do not name [code: 0.3.29K Packetcontrols.h PacketFamily].
constexpr unsigned char kFamilyCaptcha = 249;
constexpr unsigned char kFamilyBoss = 52;
// SYN1 (240), BOSS's one action [code: K Packetcontrols.h PacketAction].
constexpr unsigned char kActionSyn1 = 240;
// ERROR (250), CHAT's admin-command error [code: K Packetcontrols.h PacketAction].
constexpr unsigned char kActionError = 250;

// LOGIN replies to the password recovery (0.3.29K Packetproces.cpp, family OP_LOGIN) [code]. Each is a 2-digit
// number. GET 1 opens the recovery form; NEW 4 and above shows "Recover Disabled"; CONFIRM 0 is "Wrong code";
// UPDATE 0 is "Recovery Failed".
constexpr int kRecoverFormOpen = 1;
constexpr int kRecoverDisabled = 4;
constexpr int kRecoverRefused = 0;

// The CONFIG action (220) of ACCOUNT and LOGIN, which the 0.0.28 units do not name [code: K Packetcontrols.h].
constexpr int kActionConfig = 220;

// The original's own create checks (Packets.cpp, OP_CHARACTER AC_NEW: skin 0 to 3, hair style 1 to 20, a name of 4
// to 12 letters), which a 0.0.28 connection keeps.
constexpr int kSkins = 4;
constexpr int kMinHairStyle = 1;
// A 0.3 connection may create a bald character (style 0).
constexpr int kMinHairStyleV03 = 0;
constexpr int kHairStyles = 20;
constexpr int kNameMaxLength = 12;

void sendNumber(Packets* packets, Player* player, int action, int family, int value)
{
    packets->Client_SendEncoded(player, static_cast<unsigned char>(action), static_cast<unsigned char>(family),
                                packets->EO_EncodeNumber(static_cast<unsigned int>(value), 2));
}

// The worn item's bonuses come off, as the original's PAPERDOLL DELETE takes them off (Packets.cpp); the equip that
// follows recalculates the stats.
void takeOffBonuses(Player* player, const ItemValue* item)
{
    if (item->element < ELEMENT_COUNT) {
        player->element_resistances[item->element] -= item->element_damage;
    }
    player->min_damage -= item->min_damage;
    player->max_damage -= item->max_damage;
    player->accuracy -= item->accuracy;
    player->evasion -= item->evade;
    player->armor -= item->armor;
    player->equip_bonus_hp -= item->hp;
    player->equip_bonus_tp -= item->tp;
    player->equip_strength_bonus -= item->strength;
    player->equip_wisdom_bonus -= item->wisdom;
    player->equip_intelligence_bonus -= item->intelligence;
    player->equip_agility_bonus -= item->agility;
    player->equip_constitution_bonus -= item->constitution;
    player->equip_charisma_bonus -= item->charisma;
}

int heldAmount(const Player* player, int item_id)
{
    for (const PlayerInventory& held : player->inventory) {
        if (held.item_id == item_id) {
            return held.amount;
        }
    }
    return 0;
}

} // namespace

int SwapOut(Packets* packets, Player* player, int item_id)
{
    // [v03] hotswap off: the original's equip, which refuses one over a worn item with no reply
    if (!verity::port::ClientIsV03(player->socket) || !verity::port::V03Hotswap()) {
        return 0;
    }
    const int type = GUI->item_values->GetType(item_id);
    const int worn = type == EifItemType_Weapon   ? player->weapon_item_id
                     : type == EifItemType_Shield ? player->shield_item_id
                                                  : 0;
    // Only over a worn item, with the new one in the inventory, so the original's equip then puts it on; a cursed
    // item does not come off, as in the original's PAPERDOLL DELETE.
    if (worn <= 0 || heldAmount(player, item_id) <= 0 || GUI->item_values->GetSpecial(worn) == ItemSpecial_Cursed) {
        return 0;
    }
    if (packets->players->Player_UnequipItem(player, worn, 0) == 0) {
        return 0;
    }
    takeOffBonuses(player, GUI->item_values->GetByIndex(worn - 1));
    return worn;
}

String SwapReturned(Packets* packets, Player* player, int returned_item_id)
{
    if (returned_item_id <= 0) {
        return String();
    }
    return packets->EO_EncodeNumber(static_cast<unsigned int>(returned_item_id), 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(heldAmount(player, returned_item_id)), 3);
}

namespace {

// S5: the item types the 0.3.29K client uses that the 0.0.28 units do not name [code: K Itemvalue.h EifItemType].
constexpr int kItemTransformation = 5;
constexpr int kItemSkillBook = 7;
constexpr int kItemTitleCertificate = 28;
constexpr int kItemHairTool = 29;
// The appearance changes K's PLAYER UPDATE reads [code: K Packetproces.h AppearanceChange].
constexpr int kAppearanceHair = 2;
constexpr int kAppearanceSkin = 4;
// A chosen title: K's input box takes 12 characters [code: K Ctrl_inventory.cpp, OpenInputBox(..., 12)].
constexpr int kTitleMaxLength = 12;

// The types the original's ITEM DO acts on (Packets.cpp: heal, teleport, experience, alcohol, effect, hair dye,
// cure curse). It takes the item away before it looks at the type, so any other type was used up for nothing.
bool originalUses(int type)
{
    return type == EifItemType_Heal || type == EifItemType_Teleport || type == EifItemType_ExpReward ||
           type == EifItemType_Alcohol || type == EifItemType_EffectPotion || type == EifItemType_HairDye ||
           type == EifItemType_CureCurse;
}

// One of the item is used up, as the original's ITEM DO takes it: the inventory, the weight. False when the player
// does not hold it.
bool useUp(Packets* packets, Player* player, int item_id)
{
    if (packets->players->Player_RemoveItem(player, item_id, 1) == 0) {
        return false;
    }
    player->weight_current -= GUI->item_values->GetWeight(item_id);
    if (player->weight_current < 0) {
        player->weight_current = 0;
    }
    return true;
}

// ITEM RESULT's head, as the original's: the type, the item, the amount left and the shown weights [code: K
// Packetproces.cpp OP_ITEM AC_RESULT].
String resultHead(Packets* packets, const Player* player, int type, int item_id)
{
    const auto shown = [](int weight) { return static_cast<unsigned int>(std::min(weight, WEIGHT_DISPLAY_MAX)); };
    return packets->EO_EncodeNumber(static_cast<unsigned int>(type), 1) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(item_id), 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(player->item_change_remaining), 4) +
           packets->EO_EncodeNumber(shown(player->weight_current), 1) +
           packets->EO_EncodeNumber(shown(player->weight_max), 1);
}

// PLAYER UPDATE, an appearance change, as the original sends a hair dye's [code: K ApplyAppearanceChange].
String appearance(Packets* packets, const Player* player, int change)
{
    return packets->EO_EncodeNumber(static_cast<unsigned int>(player->player_id), 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(change), 1) + packets->EO_EncodeNumber(0, 1);
}

// ITEM DO from a 0.3 player in the game: true when dealt with here, false for the original's own types.
bool useItem(Packets* packets, Player* player, const String& data)
{
    if (data.Length() < 2) {
        return false; // the original drops the connection
    }
    const int item_id = static_cast<int>(packets->DecodeNumber(data.SubString(1, 2)));
    const int type = GUI->item_values->GetType(item_id);
    if (originalUses(type)) {
        return false;
    }
    const int spec = GUI->item_values->GetSpecValue(item_id);
    // A use that would change nothing keeps the item, as K does not send it then [code: K Ctrl_inventory.cpp
    // UseItem: "The transformation aborted.", "You already learned this skill.", the hair tool's own style]. A hair
    // tool of spec 0 is a shaver: the player goes bald, as K sends it then too [code: K Ctrl_inventory.cpp UseItem,
    // the surprised emote; notes: "+ shaver tools"].
    const bool known = std::any_of(player->spells.begin(), player->spells.end(),
                                   [spec](const PlayerSkill& spell) { return spell.skill_id == spec; });
    const bool changes = (type == kItemTransformation && player->skin != spec) ||
                         (type == kItemSkillBook && spec > 0 && !known) ||
                         (type == kItemHairTool && player->hair_style != spec);
    // Every other type, and a use that changes nothing, keeps the item and gets no reply: K changes its inventory
    // only on ITEM RESULT [code], so both sides still agree [inferred: the original lost the item, K kept it]
    if (!changes || !useUp(packets, player, item_id)) {
        return true;
    }
    String reply = resultHead(packets, player, type, item_id);
    if (type == kItemTransformation) {
        player->skin = spec;
        reply += packets->EO_EncodeNumber(static_cast<unsigned int>(spec), 1);
        BroadcastNearbySkin(packets, player, AC_UPDATE, OP_PLAYER,
                            appearance(packets, player, kAppearanceSkin) +
                                packets->EO_EncodeNumber(static_cast<unsigned int>(spec), 1)); // A-V03-LOOKS
    }
    if (type == kItemSkillBook) {
        packets->players->Player_AddSpell(player, spec);
        reply += packets->EO_EncodeNumber(static_cast<unsigned int>(spec), 2);
    }
    packets->Client_SendEncoded(player, AC_RESULT, OP_ITEM, reply);
    if (type == kItemHairTool) {
        // K's ITEM RESULT has no hair field, so the player's own client is sent the change as well [code]
        player->hair_style = spec;
        const String change = appearance(packets, player, kAppearanceHair) +
                              packets->EO_EncodeNumber(static_cast<unsigned int>(spec), 1) +
                              packets->EO_EncodeNumber(static_cast<unsigned int>(player->hair_color), 1);
        BroadcastNearbyHair(packets, player, AC_UPDATE, OP_PLAYER, change); // A-V03-LOOKS
        packets->Client_SendEncoded(player, AC_UPDATE, OP_PLAYER, change);
    }
    return true;
}

// A title K's input box can give: at most 12 characters, each a space or '!' to '~' (EditCharFilter_Printable, spaces
// allowed) [code: K Sys_edits.cpp TypeChar, Ctrl_inventory.cpp]. The save query escapes it (A-SQLTEXT), so a quote
// is stored as typed. Two limits of the server's own: no ';', the field separator of the top players' cache, which
// reads the field after the title as a number and would throw at the next start [code: Filecache.cpp
// LoadPlayerCache]; and no empty title, which K's box also sends: it is refused and the certificate kept [inferred].
bool boxTitle(const String& title)
{
    if (title.Length() < 1 || title.Length() > kTitleMaxLength) {
        return false;
    }
    for (int i = 1; i <= title.Length(); i++) {
        const unsigned char c = static_cast<unsigned char>(title[i]);
        if (c < ' ' || c > '~' || c == ';') {
            return false;
        }
    }
    return true;
}

// ITEM PUBLIC from a 0.3 player in the game: a title certificate's chosen title (the item, a break, the title)
// [code: K Packetoperations.cpp SendChooseTitle]. The title is set and the certificate used up; ITEM RESULT 28
// tells K, which plays its sound and "You obtained a new title!". Anything else is taken without a reply.
void chooseTitle(Packets* packets, Player* player, const String& data)
{
    if (data.Length() < 4 || static_cast<unsigned char>(data[3]) != 0xFF) {
        return;
    }
    const int item_id = static_cast<int>(packets->DecodeNumber(data.SubString(1, 2)));
    const String title = data.SubString(4, data.Length() - 3);
    if (GUI->item_values->GetType(item_id) != kItemTitleCertificate || !boxTitle(title) ||
        !useUp(packets, player, item_id)) {
        return;
    }
    player->title = title;
    packets->Client_SendEncoded(player, AC_RESULT, OP_ITEM,
                                resultHead(packets, player, kItemTitleCertificate, item_id));
}

} // namespace

String EnteredTitle(Packets* packets, Player* player, const String& saved)
{
    // The original cuts every title to letters and spaces on entry, which kept its unescaped save query safe; the save
    // escapes it now (A-SQLTEXT), so a 0.3 title stays as K's box gave it (A-V03-ITEMS) [inferred]. ';' still goes:
    // the top players' cache splits its lines on it (boxTitle).
    if (!verity::port::ClientIsV03(player->socket)) {
        return packets->mysql_controls->Mysql_SanitizeString(saved, 0); // uppercase: no
    }
    String title = saved;
    for (int i = title.Length(); i >= 1; i--) {
        if (title[i] == ';') {
            title.Delete(i, 1);
        }
    }
    return title;
}

void BossHit(Packets* packets, int map_id, const Npc* npc, int damage)
{
    // S6: K's bar shows a boss's name, the health left and the hit; on a kill it empties, blinks and goes after 5 s
    // [code: K Packetproces.cpp OP_BOSS AC_SYN1, Ctrl_bossbars.cpp ShowHealth, Ctrl_bossbar.cpp Update]. The layout:
    // the npc's index on the map, its ENF id (K reads GetNpc(id - 1)), the damage, the health percent and 1 on a kill.
    if (npc->boss == 0 || !verity::port::V03BossBars()) {
        return;
    }
    const bool killed = npc->hp < 1;
    const int percent = std::clamp(static_cast<int>(npc->hp_percent), 0, 100);
    const String bar = packets->EO_EncodeNumber(npc->index, 2) + packets->EO_EncodeNumber(npc->id, 2) +
                       packets->EO_EncodeNumber(static_cast<unsigned int>(std::max(damage, 0)), 3) +
                       packets->EO_EncodeNumber(static_cast<unsigned int>(percent), 1) +
                       packets->EO_EncodeNumber(killed ? 1 : 0, 1);
    // map-wide, to the 0.3 players only: a 0.0.28 client has no BOSS family [notes: "intended for broadcast when a
    // boss is hit"; code: 0.0.28 client]
    for (Player* viewer : packets->players->players) {
        if (viewer->map_id == map_id && viewer->logged_in && verity::port::ClientIsV03(viewer->socket)) {
            packets->Client_SendEncoded(viewer, kActionSyn1, kFamilyBoss, bar);
        }
    }
}

namespace {

// A-V03-TPOTHERS: OTHERS TP, a family of EO Verity's own that the stock 0.3.29K client dispatches to no handler, so it
// does nothing with it [code: K Packetcontrols.cpp ReceiveData, Packetproces.cpp DispatchPacket, whose families are 1
// to 52 and 249], and LIST (18) (docs/server/PROTOCOL-EXT.md).
constexpr unsigned char kFamilyOthersTp = 200;
constexpr unsigned char kActionList = 18;
constexpr int kTpDrain = 1;
constexpr int kTpRecovery = 2;
// The largest 2-byte EO number.
constexpr int kTwoByteMax = 64008;

// Each map's drained players since the last drain broadcast, as the original keeps the HP drain's in
// Map::hp_drain_others: the id (2), the percent (1) and the amount (2) of each.
std::map<int, String>& tpDrainLists()
{
    static std::map<int, String> lists;
    return lists;
}

// Player::HpPercent's rule for the TP.
int tpPercent(const Player* player)
{
    if (player->max_tp < 1) {
        return 0;
    }
    const double percent = static_cast<double>(player->tp) / static_cast<double>(player->max_tp) * 100.0;
    if (percent < 1.0) {
        return 0;
    }
    if (percent > 100.0) {
        return 100;
    }
    return static_cast<int>(percent);
}

String tpEntry(Packets* packets, const Player* player, int amount)
{
    return packets->EO_EncodeNumber(static_cast<unsigned int>(player->player_id), 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(tpPercent(player)), 1) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(std::clamp(amount, 0, kTwoByteMax)), 2);
}

bool getsOthersTp(const Player* viewer)
{
    return viewer->logged_in && verity::port::ClientIsV03(viewer->socket);
}

} // namespace

void TpDrained(Packets* packets, Player* player, int amount)
{
    if (!verity::port::V03ShowOthersTp()) {
        return;
    }
    String& list = tpDrainLists()[player->map_id];
    list = list + tpEntry(packets, player, amount);
}

void SendTpDrains(Packets* packets)
{
    auto& lists = tpDrainLists();
    if (lists.empty()) {
        return;
    }
    // As the HP drain's list goes to every player on the drain map (Effectcontrol.cpp, OP_EFFECT AC_TARGET), with
    // the receiver's own entry in it
    for (Player* viewer : packets->players->players) {
        const auto list = lists.find(viewer->map_id);
        if (list != lists.end() && viewer->map_has_tp_drain != 0 && getsOthersTp(viewer)) {
            packets->Client_SendEncoded(viewer, kActionList, kFamilyOthersTp,
                                        packets->EO_EncodeNumber(kTpDrain, 1) + list->second);
        }
    }
    lists.clear();
}

void TpRecovered(Packets* packets, Player* player, int amount)
{
    if (amount <= 0 || !verity::port::V03ShowOthersTp()) {
        return;
    }
    const String data = packets->EO_EncodeNumber(kTpRecovery, 1) + tpEntry(packets, player, amount);
    // Server_BroadcastNearby's reach, as the heal item's HP (GAMEBAR UPDATE): the map, in view, logged in, not the
    // player
    for (Player* viewer : packets->players->players) {
        if (viewer->map_id != player->map_id || viewer->player_id == player->player_id || !getsOthersTp(viewer)) {
            continue;
        }
        if (packets->Server_InViewRangeReverse(player->x, player->y, viewer->x, viewer->y) != 0) {
            packets->Client_SendEncoded(viewer, kActionList, kFamilyOthersTp, data);
        }
    }
}

namespace {

// S9: the captcha's id, which K sends back on a new picture's request; its answer it sends with 2 whatever the id
// [code: K Packetoperations.cpp SendCaptchaAnswer, RequestNewCaptcha], so the server keeps the captcha on the
// connection rather than by id (the release's decision).
constexpr int kCaptchaId = 1;
constexpr int kCaptchaLength = 5;

// Five letters A-Z, K's answer box's [code: K Ctrl_captcha.cpp; notes: "generated string (accepted chars A-Z)"].
std::string newCaptcha()
{
    std::string text;
    for (int i = 0; i < kCaptchaLength; i++) {
        text += static_cast<char>('A' + random(26));
    }
    return text;
}

String captchaFields(Packets* packets, const std::string& text)
{
    return packets->EO_EncodeNumber(kCaptchaId, 2) + String(text.c_str());
}

// CAPTCHA REQUEST (K's fifth wrong answer: a new picture) and a wrong CAPTCHA RESULT: a new text, CAPTCHA UPDATE.
void renewCaptcha(Packets* packets, Player* player)
{
    const std::string text = newCaptcha();
    player->socket->setV03Captcha(text);
    packets->Client_SendEncoded(player, AC_UPDATE, kFamilyCaptcha, captchaFields(packets, text));
}

// CAPTCHA RESULT: the id (K sends 2), then the five letters K's box took. The right ones close the captcha with the
// reward: CAPTCHA CLOSE with the experience now, which K shows ("You earned N exp ...") [code: K Packetproces.cpp
// OP_CAPTCHA AC_CLOSE]. Wrong ones, which K itself does not send, get a new text [inferred: a bot's guess].
void answerCaptcha(Packets* packets, Player* player, const String& data)
{
    const std::string pending = player->socket->v03Captcha();
    if (pending.empty()) {
        return; // no captcha open: taken without a reply, as before
    }
    const std::string typed =
        data.Length() > 2 ? std::string(UpperCase(data.SubString(3, data.Length() - 2)).c_str()) : std::string();
    if (typed != pending) {
        renewCaptcha(packets, player);
        return;
    }
    player->socket->setV03Captcha(std::string());
    player->experience += verity::port::V03CaptchaRewardExp();
    packets->Client_SendEncoded(player, AC_CLOSE, kFamilyCaptcha,
                                packets->EO_EncodeNumber(static_cast<unsigned int>(player->experience), 4));
}

} // namespace

namespace {

// S7, ADMIN CONFIRM: what K's #item and #npc memo lists [code: K Packetproces.cpp OP_ADMIN AC_CONFIRM]. Each list
// has a 1-byte count, so it stops at kListMax entries, and K reads a name by a 1-byte length.
constexpr int kListMax = 252;
constexpr int kNameMax = 252;
constexpr int kLookupItem = 1;
constexpr int kLookupNpc = 2;
// The original rolls a drop out of 64000 [code: Npcvalues.cpp GetDrop]; K shows a rate in hundredths of a percent
// [code: K FormatPercent].
constexpr int kDropRollRange = 64000;
constexpr int kPercentHundredths = 10000;

int dropRate(int rate)
{
    return std::min(64008, (rate * kPercentHundredths + kDropRollRange / 2) / kDropRollRange);
}

String number(Packets* packets, int value, int size)
{
    return packets->EO_EncodeNumber(static_cast<unsigned int>(std::max(0, value)), size);
}

// A list of names, each by a 1-byte length, once each, in the order found.
String nameList(Packets* packets, const std::vector<String>& names)
{
    std::vector<String> seen;
    String out;
    for (const String& name : names) {
        if (static_cast<int>(seen.size()) == kListMax) {
            break;
        }
        if (name.Length() < 1 || std::find(seen.begin(), seen.end(), name) != seen.end()) {
            continue;
        }
        seen.push_back(name);
        const String shown = name.SubString(1, kNameMax);
        out += number(packets, shown.Length(), 1) + shown;
    }
    return number(packets, static_cast<int>(seen.size()), 1) + out;
}

bool chestHolds(const MapChest& chest, int item_id)
{
    for (const ChestItem& slot : chest.slots) {
        if (slot.item_id == item_id || slot.alt_item_id0 == item_id || slot.alt_item_id1 == item_id ||
            slot.alt_item_id2 == item_id || slot.alt_item_id3 == item_id) {
            return true;
        }
    }
    return false;
}

// Kind 1, an item: the npcs that drop it with their rates (2 + 2 bytes each), the shops that craft it and those that
// sell it, the quests that give it, then the gather spots (the original has no gathering: 0) and the chests that hold
// it (2 bytes each) [code: K; inferred: a shop is named by its name in the shop file, the source the server has].
String itemLookup(Packets* packets, int item_id)
{
    String drops;
    int dropCount = 0;
    for (const NpcValue& npc : GUI->npc_values->record_list) {
        for (const NpcDropItem& drop : npc.drops) {
            if (drop.item_id == item_id && dropCount < kListMax) {
                drops += number(packets, npc.id, 2) + number(packets, dropRate(drop.rate), 2);
                dropCount++;
            }
        }
    }
    std::vector<String> crafts, sellers, quests;
    for (const ShopValue& shop : GUI->shop_values->record_list) {
        for (const ShopCraftVal& craft : shop.crafts) {
            if (craft.id == item_id) {
                crafts.push_back(shop.name);
            }
        }
        for (const ShopItemVal& trade : shop.trades) {
            if (trade.item_id == item_id && trade.buy_price > 0) {
                sellers.push_back(shop.name);
            }
        }
    }
    for (const Quest* quest : packets->quest_engine->quest_list) {
        for (const QuestState* state : quest->states) {
            for (const QuestAction* action : state->actions) {
                if (action->action == QuestActionId_GiveItem && action->args[0] == item_id) {
                    quests.push_back(quest->name);
                }
            }
        }
    }
    int chests = 0;
    for (const MapItem& map : packets->map_control->maps) {
        for (const MapChest& chest : map.chest_list) {
            if (chestHolds(chest, item_id)) {
                chests++;
            }
        }
    }
    return number(packets, dropCount, 1) + drops + nameList(packets, crafts) + nameList(packets, sellers) +
           nameList(packets, quests) + number(packets, 0, 2) + number(packets, std::min(chests, 64008), 2);
}

// Kind 2, an npc: its drops (item and rate, 2 + 2 bytes each), then the maps it spawns on and its spawn spots, the
// npcs of the maps' spawn lists (2 bytes each) [code: K].
String npcLookup(Packets* packets, int npc_id)
{
    String drops;
    int dropCount = 0;
    for (const NpcValue& npc : GUI->npc_values->record_list) {
        if (npc.id == npc_id) {
            for (const NpcDropItem& drop : npc.drops) {
                if (dropCount < kListMax) {
                    drops += number(packets, drop.item_id, 2) + number(packets, dropRate(drop.rate), 2);
                    dropCount++;
                }
            }
        }
    }
    int maps = 0;
    int spots = 0;
    for (const MapItem& map : packets->map_control->maps) {
        const int here = static_cast<int>(
            std::count_if(map.npc_list.begin(), map.npc_list.end(), [&](const Npc* npc) { return npc->id == npc_id; }));
        maps += here > 0 ? 1 : 0;
        spots += here;
    }
    return number(packets, dropCount, 1) + drops + number(packets, std::min(maps, 64008), 2) +
           number(packets, std::min(spots, 64008), 2);
}

// ADMIN GET: the kind (1) and the id (2) [code: K Packetoperations.cpp RequestItemInfo, RequestNpcInfo]. Anything
// else is taken without a reply.
void adminLookup(Packets* packets, Player* player, const String& data)
{
    if (data.Length() < 3) {
        return;
    }
    const int kind = static_cast<int>(packets->DecodeNumber(data.SubString(1, 1)));
    const int id = static_cast<int>(packets->DecodeNumber(data.SubString(2, 2)));
    if (kind != kLookupItem && kind != kLookupNpc) {
        return;
    }
    const String body = kind == kLookupItem ? itemLookup(packets, id) : npcLookup(packets, id);
    packets->Client_SendEncoded(player, AC_CONFIRM, OP_ADMIN, number(packets, kind, 1) + body);
}

} // namespace

int CaptchaKill(Packets* packets, Player* player, int experience)
{
    if (!verity::port::ClientIsV03(player->socket) || verity::port::V03CaptchaKills() == 0) {
        return experience;
    }
    // the inCaptcha flag: no experience from kills until the captcha is answered [notes: "flag the player with an
    // inCaptcha flag to avoid exploits with the reward"]
    if (!player->socket->v03Captcha().empty()) {
        return 0;
    }
    if (++player->socket->v03Kills() < verity::port::V03CaptchaKills()) {
        return experience;
    }
    player->socket->v03Kills() = 0;
    const std::string text = newCaptcha();
    player->socket->setV03Captcha(text);
    // CAPTCHA OPEN: the id, the reward (K reads 4 bytes), the text [code: K Packetproces.cpp OP_CAPTCHA AC_OPEN]
    packets->Client_SendEncoded(
        player, AC_OPEN, kFamilyCaptcha,
        packets->EO_EncodeNumber(kCaptchaId, 2) +
            packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03CaptchaRewardExp()), 4) +
            String(text.c_str()));
    return experience;
}

int CreateNameMaxLength(Player* player)
{
    return verity::port::ClientIsV03(player->socket) ? verity::port::V03NameMaxLength() : kNameMaxLength;
}

int CreateMinHairStyle(Player* player)
{
    // K's create screen has a bald button, which sends style 0 [code: K Sys_mouse.cpp, the create dialog's arrow;
    // techinfo: "change CreateMinHairStyle value to 0 ... to enable the creation of bald characters"]
    return verity::port::ClientIsV03(player->socket) ? kMinHairStyleV03 : kMinHairStyle;
}

int CreateHairStyles(Player* player)
{
    return verity::port::ClientIsV03(player->socket) ? verity::port::V03HairStyles() : kHairStyles;
}

int CreateSkins(Player* player)
{
    return verity::port::ClientIsV03(player->socket) ? verity::port::V03Skins() : kSkins;
}

String CreatedName(Player* player, const String& sanitized, const String& typed)
{
    // K's name box: the first letter upper case, then at most one more capital, never two in a row [code: K
    // Sys_edits.cpp EditCaseMode_Name; notes: "+ playernames allow 2 uppercase chars"]. The rest of the server
    // finds a name in any case, as the original's own lookups do (Players::FindByName, the database's case-insensitive
    // name column), and the 0.0.28 client shows a name as sent and compares names in any case [code: 0.0.28
    // Tmainform.h Capitalize, Ctrl_social.cpp].
    if (!verity::port::ClientIsV03(player->socket) || typed.Length() != sanitized.Length() ||
        LowerCase(typed) != sanitized) {
        return sanitized;
    }
    int capitals = 0;
    bool after_capital = false;
    for (int i = 1; i <= typed.Length(); i++) {
        const bool capital = typed[i] >= 'A' && typed[i] <= 'Z';
        if (capital && (after_capital || ++capitals > 2)) {
            return sanitized;
        }
        after_capital = capital;
    }
    return typed;
}

namespace {

// The looks the 0.0.28 client draws: skins 0 to 3 (its sprite sheet's rows, 58 * skin), hair styles 0 to 20 (its hair
// file's bitmaps, 40 * style + 4 * colour + 61; style 0 gives a number below 101, which it draws as no hair: bald)
// [code: 0.0.28 Gfx_sprites.cpp, Sys_players.cpp].
constexpr int kSkins0028 = 4;
constexpr int kHairStyles0028 = 20;

bool shownAsIs(Player* viewer)
{
    return !verity::port::ServesV03() || verity::port::ClientIsV03(viewer->socket);
}

bool drawable(int style, int skin)
{
    return style <= kHairStyles0028 && skin < kSkins0028;
}

// Avatar fields after the name's break (Player_SerializeAvatar): the id, the map, x, y (2 each), the direction, the
// class (1 each), the guild tag (3), the level and the gender (1 each), then the style, the colour and the skin.
constexpr int kAvatarStyleAt = 16;
constexpr int kAvatarSkinAt = 18;
// PLAYER UPDATE's appearance change: the id (2), the change (1), 0 (1), then the style or the skin.
constexpr int kChangeValueAt = 5;

void setByte(Packets* packets, String& data, int at, int value)
{
    if (at >= 1 && at <= data.Length()) {
        data[at] = packets->EO_EncodeNumber(static_cast<unsigned int>(value), 1)[1];
    }
}

template <typename Shown>
void broadcastShown(Packets* packets, Player* subject, unsigned char action, unsigned char family, const String& data,
                    Shown shown)
{
    // the original's Server_BroadcastNearby, each 0.0.28 viewer sent its copy
    for (Player* viewer : packets->players->players) {
        if (viewer->map_id != subject->map_id || viewer->player_id == subject->player_id || !viewer->logged_in) {
            continue;
        }
        if (!packets->Server_InViewRangeReverse(subject->x, subject->y, viewer->x, viewer->y)) {
            continue;
        }
        packets->Client_SendEncoded(viewer, action, family, shownAsIs(viewer) ? data : shown(viewer));
    }
}

} // namespace

int ShownSkin(Player* viewer, int skin)
{
    return shownAsIs(viewer) || skin < kSkins0028 ? skin : 0; // [inferred: the 0.0.28 client's first skin]
}

int ShownHairStyle(Player* viewer, int style)
{
    // [inferred: the same place in the 0.0.28 client's twenty]
    return shownAsIs(viewer) || style <= kHairStyles0028 ? style : (style - 1) % kHairStyles0028 + 1;
}

String ShownAvatar(Packets* packets, Player* viewer, const String& avatar)
{
    if (shownAsIs(viewer)) {
        return avatar;
    }
    const int name_break = avatar.Pos(packets->EO_GetBreakByte(EO_BREAK_BYTE));
    if (name_break < 1 || avatar.Length() < name_break + kAvatarSkinAt) {
        return avatar;
    }
    const int style = static_cast<int>(packets->DecodeNumber(avatar.SubString(name_break + kAvatarStyleAt, 1)));
    const int skin = static_cast<int>(packets->DecodeNumber(avatar.SubString(name_break + kAvatarSkinAt, 1)));
    String shown = avatar;
    setByte(packets, shown, name_break + kAvatarStyleAt, ShownHairStyle(viewer, style));
    setByte(packets, shown, name_break + kAvatarSkinAt, ShownSkin(viewer, skin));
    return shown;
}

void BroadcastNearbyAvatar(Packets* packets, Player* subject, unsigned char action, unsigned char family,
                           const String& data, int avatar_at)
{
    if (!verity::port::ServesV03() || drawable(subject->hair_style, subject->skin)) {
        packets->Server_BroadcastNearby(subject, action, family, data);
        return;
    }
    broadcastShown(packets, subject, action, family, data, [&](Player* viewer) {
        return data.SubString(1, avatar_at - 1) +
               ShownAvatar(packets, viewer, data.SubString(avatar_at, data.Length() - avatar_at + 1));
    });
}

void BroadcastNearbyHair(Packets* packets, Player* subject, unsigned char action, unsigned char family,
                         const String& data)
{
    if (!verity::port::ServesV03() || drawable(subject->hair_style, 0)) {
        packets->Server_BroadcastNearby(subject, action, family, data);
        return;
    }
    broadcastShown(packets, subject, action, family, data, [&](Player* viewer) {
        String shown = data;
        setByte(packets, shown, kChangeValueAt, ShownHairStyle(viewer, subject->hair_style));
        return shown;
    });
}

void BroadcastNearbySkin(Packets* packets, Player* subject, unsigned char action, unsigned char family,
                         const String& data)
{
    if (!verity::port::ServesV03() || drawable(0, subject->skin)) {
        packets->Server_BroadcastNearby(subject, action, family, data);
        return;
    }
    broadcastShown(packets, subject, action, family, data, [&](Player* viewer) {
        String shown = data;
        setByte(packets, shown, kChangeValueAt, ShownSkin(viewer, subject->skin));
        return shown;
    });
}

void AdminFeedback(Packets* packets, Player* player, bool error, const String& text)
{
    // K's CHAT UPDATE and CHAT ERROR put the text in the admin's chat as "Admin.cmd", with the notice or the error
    // sound; CHAT SYSTEM, the original's, shows it as a server notice in every chat tab [code: K Packetproces.cpp
    // OP_CHAT AC_UPDATE, AC_ERROR, AC_SYSTEM].
    if (!verity::port::ClientIsV03(player->socket)) {
        packets->Client_SendEncoded(player, AC_SYSTEM, OP_CHAT, text);
        return;
    }
    packets->Client_SendEncoded(player, error ? kActionError : AC_UPDATE, OP_CHAT, text);
}

String LevelUpMaxima(Packets* packets, Player* player, int level)
{
    // K reads the maxima when the packet is longer than 16 bytes and the level is above 0; without them a 0.3 player
    // levelled by a quest keeps the old max HP, TP and SP until the next GAMEBAR LIST [code: K Packetproces.cpp
    // OP_GAMEBAR AC_RESULT]. The original sends them only with an npc kill's level-up (NPC CONFIRM).
    if (level <= 0 || !verity::port::ClientIsV03(player->socket)) {
        return String();
    }
    return packets->EO_EncodeNumber(static_cast<unsigned int>(player->max_hp), 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(player->max_tp), 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(player->max_sp), 2);
}

String BarberOpenFields(Packets* packets, Player* player)
{
    // Without them K opens 20 styles at 0 plus 20 a level, while the original charges 200 a level: they are always
    // sent, so K shows what the server charges [code: K Packetproces.cpp OP_BARBER AC_OPEN, Ctrl_barber.cpp Open,
    // which offers at least 20 styles]
    if (!verity::port::ClientIsV03(player->socket)) {
        return String();
    }
    return packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03HairStyles()), 2) +
           packets->EO_EncodeNumber(0, 2) +
           packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03BarberPricePerLevel()), 2);
}

int BarberHairStyles(Player* player)
{
    // K's window offers at least 20 styles, whatever the count [code: K Ctrl_barber.cpp Open]
    return verity::port::ClientIsV03(player->socket) ? std::max(verity::port::V03HairStyles(), kHairStyles)
                                                     : kHairStyles;
}

int BarberPrice(Player* player, int original_price)
{
    // K's price: the base (0) plus the level times the price per level [code: K Ctrl_barber.cpp Open]
    if (!verity::port::ClientIsV03(player->socket)) {
        return original_price;
    }
    return player->level * verity::port::V03BarberPricePerLevel();
}

bool HandlePacket(Packets* packets, Player* player, int family, int action, const String& data)
{
    // S5: a used item and a chosen title, from a player in the game; from one not in the game they go on to the
    // original, which drops the connection
    if (family == OP_ITEM && action == AC_DO && player->logged_in) {
        return useItem(packets, player, data);
    }
    if (family == OP_ITEM && action == AC_PUBLIC && player->logged_in) {
        chooseTitle(packets, player, data);
        return true;
    }
    // S2: the account name's check. ACCOUNT CONFIG goes first, so the 0.3.29K client waits the server's reply time,
    // not its own 120 s, before it sends the new account, and sends it without a signup code (validation 0). The
    // original then checks the name as before [code: K Packetproces.cpp OP_ACCOUNT AC_CONFIG, Animationprotector.cpp
    // account_progress; notes: "Account Config (002/220): accountdelaytime(2), accountvalidation(1)"].
    if (family == OP_ACCOUNT && action == AC_REQUEST) {
        packets->Client_SendEncoded(
            player, kActionConfig, OP_ACCOUNT,
            packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03AccountReplyTimeout()), 2) +
                packets->EO_EncodeNumber(0, 1));
        return false;
    }
    // S3: a login. LOGIN CONFIG goes first, with the server's character-create limits ([v03] skins, hair_styles,
    // name_max_length), which the create checks follow (CreateSkins...), so the 0.3.29K client offers exactly what
    // the server takes; then the original's login runs as before [code: K Packetproces.cpp OP_LOGIN AC_CONFIG;
    // notes: "Login Config (004/220): maxSkins(2), maxHairModals(2), maxCharName(1)", "sent after the first login
    // request"].
    if (family == OP_LOGIN && action == AC_REQUEST) {
        packets->Client_SendEncoded(
            player, kActionConfig, OP_LOGIN,
            packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03Skins()), 2) +
                packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03HairStyles()), 2) +
                packets->EO_EncodeNumber(static_cast<unsigned int>(verity::port::V03NameMaxLength()), 1));
        return false;
    }
    if (family == OP_LOGIN) {
        // The recover button ("R"), the account name, the emailed code, the new password: the server has no
        // recovery (it needs a mail backend), so the form opens and the account name gets "Recover Disabled"
        // [code: the replies; inferred: opening the form, so the player reads why rather than a silent button]
        if (action == AC_GET) {
            sendNumber(packets, player, AC_GET, OP_LOGIN, kRecoverFormOpen);
            return true;
        }
        if (action == AC_NEW) {
            sendNumber(packets, player, AC_NEW, OP_LOGIN, kRecoverDisabled);
            return true;
        }
        if (action == AC_CONFIRM || action == AC_UPDATE) {
            sendNumber(packets, player, action, OP_LOGIN, kRecoverRefused);
            return true;
        }
        return false;
    }
    // The signup code request: K sends it only after ACCOUNT CONFIG turned confirmation on, which this server does
    // not; taken without a reply [code: 0.3.29K Packetoperations.cpp RequestSignupCode]
    if (family == OP_ACCOUNT && action == AC_CONFIRM) {
        return true;
    }
    // S9: a captcha's answer and a new picture's request, from a player in the game; without an open captcha (K sends
    // them only inside one) they are taken without a reply
    if (family == kFamilyCaptcha && action == AC_RESULT && player->logged_in) {
        answerCaptcha(packets, player, data);
        return true;
    }
    if (family == kFamilyCaptcha && action == AC_REQUEST && player->logged_in) {
        if (!player->socket->v03Captcha().empty()) {
            renewCaptcha(packets, player);
        }
        return true;
    }
    // S7: #item and #npc, answered with ADMIN CONFIRM. From a player not in the game the pair goes on to the original,
    // which has no handler for it and drops the connection, as its own in-game handlers drop such a player.
    // [v03] item_lookup off: taken with no reply, as an ADMIN GET of a kind K never sends.
    if (family == OP_ADMIN && action == AC_GET && player->logged_in) {
        if (verity::port::V03ItemLookup()) {
            adminLookup(packets, player, data);
        }
        return true;
    }
    return false;
}

} // namespace verity::v03
