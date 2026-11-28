#include <vcl.h>
#pragma hdrstop

#include "Packetoperations.h"
#include "Tmainform.h"
#include "Ctrl_game.h"
#include "Ctrl_interface.h"
#include "Ctrl_menu.h"
#include "Ctrl_status.h"

#pragma package(smart_init)

PacketOperator::PacketOperator()
{
}

PacketOperator::~PacketOperator()
{
}

// Sends the account name on its own, before SendAccountCreate sends the whole form.
void PacketOperator::RequestAccountNameCheck(String account_name)
{
    if (account_name.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_ACCOUNT, account_name);
}

void PacketOperator::RequestPasswordReset(String account_name)
{
    MainForm->net_client->SendPacket(AC_NEW, OP_LOGIN, account_name);
}

void PacketOperator::SendPasswordResetCode(String code)
{
    MainForm->net_client->SendPacket(AC_CONFIRM, OP_LOGIN, code);
}

// Sends the account name, the reset code and the new password, each closed by a byte of 255.
void PacketOperator::SendPasswordReset(String account_name, String code, String new_password)
{
    String packet = String() + account_name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + code;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + new_password;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    MainForm->net_client->SendPacket(AC_UPDATE, OP_LOGIN, packet);
}

// Asks where a player is; the caller sends names of 4 to 16 letters.
void PacketOperator::SendFindPlayer(String name)
{
    if (name.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CONFIRM, OP_PLAYERS, name);
}

// Asks for a signup code for the account at the email, once a session is open.
void PacketOperator::RequestSignupCode(String account_name, String email)
{
    if (MainForm->net_client->GetSessionId() >= 1)
    {
        String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + account_name;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + email;
        MainForm->net_client->SendPacket(AC_CONFIRM, OP_ACCOUNT, packet);
    }
}

void PacketOperator::SendAccountCreateWithoutCode(String account_name, String password, String real_name,
    String location, String email)
{
    SendAccountCreate(account_name, password, real_name, location, email, "");
}

// Sends the new account form; the computer name and the serial number of drive c: go with it.
void PacketOperator::SendAccountCreate(String account_name, String password, String real_name, String location,
    String email, String signup_code)
{
    unsigned long name_size;
    unsigned long serial;
    unsigned long maximum_component_length;
    unsigned long file_system_flags;
    char buffer[16];
    char volume_name_buffer[VOLUME_NAME_BUFFER_SIZE];
    char file_system_name_buffer[FILE_SYSTEM_NAME_BUFFER_SIZE];
    if (MainForm->net_client->GetSessionId() >= 1)
    {
        name_size = 16;
        buffer[0] = 0;
        GetComputerNameA(buffer, &name_size);
        String computer_name = buffer;
        GetVolumeInformationA("c:\\", volume_name_buffer, 1000, &serial, &maximum_component_length, &file_system_flags,
            file_system_name_buffer, 1000);
        String serial_text = serial;
        // Each is cut to 32 characters.
        if (computer_name.Length() >= 33)
            computer_name = computer_name.SubString(1, 32);
        if (serial_text.Length() >= 33)
            serial_text = serial_text.SubString(1, 32);
        String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + account_name;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + password;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + real_name;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + location;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + email;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + computer_name;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        packet = packet + serial_text;
        packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        if (signup_code.Length() == 7)
        {
            packet = packet + signup_code;
            packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        }
        MainForm->net_client->SendPacket(AC_NEW, OP_ACCOUNT, packet);
    }
}

// Sends the account name, the old and the new password, each closed by a byte of 255.
void PacketOperator::SendChangePassword(String account_name, String old_password, String new_password)
{
    String packet = String() + account_name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + old_password;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + new_password;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    MainForm->net_client->SendPacket(AC_UPDATE, OP_ACCOUNT, packet);
}

// Asks to open the new character form.
void PacketOperator::RequestCharacterCreate()
{
    String packet = "NEW";
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    MainForm->net_client->SendPacket(AC_REQUEST, OP_CHARACTER, packet);
}

// Asks to delete a character; the server asks for a confirmation, which ConfirmCharacterDelete sends.
void PacketOperator::RequestCharacterDelete(int character_id)
{
    String packet = MainForm->net_client->EncodeNumber(character_id, 4);
    MainForm->net_client->SendPacket(AC_GET, OP_CHARACTER, packet);
}

// Confirms the delete of the character the menu asked about.
void PacketOperator::ConfirmCharacterDelete()
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->animation->menu->delete_character_id, 2);
    MainForm->net_client->SendPacket(AC_DELETE, OP_CHARACTER, packet);
}

// Sends the new character: gender, hair style, hair colour and skin, then the name.
void PacketOperator::SendCharacterCreate(String name, int gender, int hair_style, int hair_color, int skin)
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + MainForm->net_client->EncodeNumber(gender, 2);
    packet = packet + MainForm->net_client->EncodeNumber(hair_style, 2);
    packet = packet + MainForm->net_client->EncodeNumber(hair_color, 2);
    packet = packet + MainForm->net_client->EncodeNumber(skin, 2);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    MainForm->net_client->SendPacket(AC_NEW, OP_CHARACTER, packet);
}

// Enters the game as the character.
void PacketOperator::SelectCharacter(int character_id)
{
    String packet = MainForm->net_client->EncodeNumber(character_id, 4);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_PLAY, packet);
}

void PacketOperator::SendPrivateMessagesOn()
{
    MainForm->net_client->SendPacket(AC_DELETE, OP_PCHAT, "n");
}

void PacketOperator::SendPrivateMessagesOff()
{
    MainForm->net_client->SendPacket(AC_SET, OP_PCHAT, "y");
}

void PacketOperator::SendGlobalChatClose()
{
    MainForm->net_client->SendPacket(AC_CLOSE, OP_PCHAT, "n");
}

void PacketOperator::SendGlobalChatOpen()
{
    MainForm->net_client->SendPacket(AC_OPEN, OP_PCHAT, "y");
}

// A step through a player in the way, with the same fields as SendWalk.
void PacketOperator::SendWalkGhost(int direction, int x, int y, int blocking_player_id)
{
    MainForm->net_client->CommitActionTime();
    String packet = String() + MainForm->net_client->EncodeNumber(direction, 1);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->last_action_tick, 3);
    packet = packet + MainForm->net_client->EncodeNumber(x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(y, 1);
    MainForm->net_client->SendPacket(AC_HIT, OP_MOVE, packet);
}

// A step through walls, with the same fields as SendWalk.
void PacketOperator::SendWalkNoWall(int direction, int x, int y)
{
    MainForm->net_client->CommitActionTime();
    String packet = String() + MainForm->net_client->EncodeNumber(direction, 1);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->last_action_tick, 3);
    packet = packet + MainForm->net_client->EncodeNumber(x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(y, 1);
    MainForm->net_client->SendPacket(AC_CAST, OP_MOVE, packet);
}

// A step in a direction to the tile, with the action tick.
void PacketOperator::SendWalk(int direction, int x, int y)
{
    MainForm->net_client->CommitActionTime();
    String packet = String() + MainForm->net_client->EncodeNumber(direction, 1);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->last_action_tick, 3);
    packet = packet + MainForm->net_client->EncodeNumber(x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(y, 1);
    MainForm->net_client->SendPacket(AC_SET, OP_MOVE, packet);
}

// Sends a private message: the name, a byte of 255, then the text.
void PacketOperator::SendPrivateMessage(String name, String text)
{
    String packet = name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + text;
    MainForm->net_client->SendPacket(AC_PRIVATE, OP_CHAT, packet);
}

void PacketOperator::SendAdminChat(String text)
{
    String packet = text;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CAST, OP_CHAT, packet);
}

void PacketOperator::SendGuildChat(String text)
{
    String packet = text;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_CHAT, packet);
}

void PacketOperator::SendAnnouncement(String text)
{
    String packet = text;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GLOBAL, OP_CHAT, packet);
}

void PacketOperator::SendGlobalChat(String text)
{
    String packet = text;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PLAY, OP_CHAT, packet);
}

void PacketOperator::SendPartyChat(String text)
{
    String packet = text;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_CHAT, packet);
}

void PacketOperator::SendPublicChat(String text)
{
    String packet = text;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PUBLIC, OP_CHAT, packet);
}

void PacketOperator::RequestItemInfo(int item_id)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet.Insert(MainForm->net_client->EncodeNumber(item_id, 2), packet.Length() + 1);
    MainForm->net_client->SendPacket(AC_GET, OP_ADMIN, packet);
}

void PacketOperator::RequestNpcInfo(int npc_id)
{
    String packet = MainForm->net_client->EncodeNumber(2, 1);
    packet.Insert(MainForm->net_client->EncodeNumber(npc_id, 2), packet.Length() + 1);
    MainForm->net_client->SendPacket(AC_GET, OP_ADMIN, packet);
}

// Reports a player: the name, a byte of 255, then the reason; nothing is sent when either is empty.
void PacketOperator::SendReportPlayer(String name, String reason)
{
    if (reason.Length() < 1)
        return;
    if (name.Length() < 1)
        return;
    String packet = name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + reason;
    MainForm->net_client->SendPacket(AC_PUBLIC, OP_ADMIN, packet);
}

void PacketOperator::SendHelpQuestion(String question)
{
    String packet = question;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PRIVATE, OP_ADMIN, packet);
}

void PacketOperator::SendChooseTitle(int item_id, String title)
{
    if (title.Length() < 1)
        return;
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + title;
    MainForm->net_client->SendPacket(AC_PUBLIC, OP_ITEM, packet);
}

// Shows an emote over the player.
void PacketOperator::SendEmote(int emote)
{
    String packet = MainForm->net_client->EncodeNumber(emote, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PUBLIC, OP_EMOTE, packet);
}

// Spends a point on the stat.
void PacketOperator::SendTrainStat(int stat_id)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(stat_id, 2);
    MainForm->net_client->SendPacket(AC_ADD, OP_SKILL, packet);
}

// Spends a point on the skill.
void PacketOperator::SendTrainSkill(int skill_id)
{
    String packet = MainForm->net_client->EncodeNumber(2, 1);
    packet = packet + MainForm->net_client->EncodeNumber(skill_id, 2);
    MainForm->net_client->SendPacket(AC_ADD, OP_SKILL, packet);
}

// Turns the player to face a direction without walking.
void PacketOperator::SendFace(int direction)
{
    String packet = MainForm->net_client->EncodeNumber(direction, 1);
    MainForm->net_client->SendPacket(AC_SET, OP_DIR, packet);
}

// Starts chanting the spell, with the time.
void PacketOperator::SendSpellChant(int spell_id)
{
    TTimeStamp now;
    now = DateTimeToTimeStamp(Now());
    int timestamp = now.Time / 10;
    MainForm->net_client->CommitActionTime();
    String packet = MainForm->net_client->EncodeNumber(spell_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(timestamp, 3);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_MAGIC, packet);
}

// Casts a spell in a direction: the direction, the spell and the time.
void PacketOperator::SendSpellCastDirectional(int direction, int spell_id)
{
    TTimeStamp now;
    now = DateTimeToTimeStamp(Now());
    int tick = now.Time / 10;
    String packet = MainForm->net_client->EncodeNumber(direction, 1);
    packet = packet + MainForm->net_client->EncodeNumber(spell_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(tick, 3);
    MainForm->net_client->SendPacket(AC_SELF, OP_MAGIC, packet);
}

// Casts the spell on the group, with the time.
void PacketOperator::SendSpellCastGroup(int spell_id)
{
    TTimeStamp now;
    now = DateTimeToTimeStamp(Now());
    int tick = now.Time / 10;
    String packet = MainForm->net_client->EncodeNumber(spell_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(tick, 3);
    MainForm->net_client->SendPacket(AC_GROUP, OP_MAGIC, packet);
}

// Casts the spell on the player, with the action tick and the time.
void PacketOperator::SendSpellCastOnPlayer(int spell_id, int player_id)
{
    TTimeStamp now;
    now = DateTimeToTimeStamp(Now());
    int tick = now.Time / 10;
    MainForm->net_client->CommitActionTime();
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->last_action_tick, 3);
    packet = packet + MainForm->net_client->EncodeNumber(spell_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(tick, 3);
    MainForm->net_client->SendPacket(AC_TARGET, OP_MAGIC, packet);
}

// Casts the spell on the npc, with the action tick and the time.
void PacketOperator::SendSpellCastOnNpc(int spell_id, int npc_index)
{
    TTimeStamp now;
    now = DateTimeToTimeStamp(Now());
    int tick = now.Time / 10;
    MainForm->net_client->CommitActionTime();
    String packet = MainForm->net_client->EncodeNumber(2, 1);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->last_action_tick, 3);
    packet = packet + MainForm->net_client->EncodeNumber(spell_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(npc_index, 2);
    packet = packet + MainForm->net_client->EncodeNumber(tick, 3);
    MainForm->net_client->SendPacket(AC_TARGET, OP_MAGIC, packet);
}

// An attack in a direction, with the action tick.
void PacketOperator::SendAttack(int direction)
{
    MainForm->net_client->CommitActionTime();
    String packet = MainForm->net_client->EncodeNumber(direction, 1);
    packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->last_action_tick, 3);
    MainForm->net_client->SendPacket(AC_DO, OP_ATTACK, packet);
}

// Sits on the chair at a tile: kind 1, then the tile. SendChairStand sends kind 2.
void PacketOperator::SendChairSit(int x, int y)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(y, 1);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_SIT, packet);
}

// Sits on the floor: kind 1, then the tile. SendFloorStand sends kind 2.
void PacketOperator::SendFloorSit(int x, int y)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(y, 1);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_REST, packet);
}

void PacketOperator::SendFloorStand()
{
    String packet = MainForm->net_client->EncodeNumber(2, 1);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_REST, packet);
}

void PacketOperator::SendChairStand()
{
    String packet = MainForm->net_client->EncodeNumber(2, 1);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_SIT, packet);
}

// Asks the server to send the map's players, npcs and items again.
void PacketOperator::RequestRefresh()
{
    String packet = ByteToChar(TOKEN_BREAK_BYTE);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_REFRESH, packet);
}

// Asks for the paperdoll of a player.
void PacketOperator::RequestPaperdoll(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(player_id, 2);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_PAPERDOLL, packet);
}

// Asks for the book of a player.
void PacketOperator::RequestBook(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(player_id, 2);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_BOOK, packet);
}

// Equips the item in the sub slot.
void PacketOperator::SendEquipItem(int item_id, int sub_slot)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(sub_slot, 1);
    MainForm->net_client->SendPacket(AC_ADD, OP_PAPERDOLL, packet);
}

// Takes off the item from the sub slot.
void PacketOperator::SendUnequipItem(int item_id, int sub_slot)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(sub_slot, 1);
    MainForm->net_client->SendPacket(AC_DELETE, OP_PAPERDOLL, packet);
}

// Asks for the list of players online, for the player list.
void PacketOperator::RequestOnlinePlayers()
{
    String packet = ByteToChar(TOKEN_BREAK_BYTE);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_PLAYERS, packet);
}

// Asks for the names of players online, for the friend list.
void PacketOperator::RequestOnlineNames()
{
    String packet = ByteToChar(TOKEN_BREAK_BYTE);
    MainForm->net_client->SendPacket(AC_LIST, OP_PLAYERS, packet);
}

// Asks for the quests in progress: kind 1.
void PacketOperator::RequestQuestProgress()
{
    MainForm->net_client->SendPacket(AC_LIST, OP_QUEST, MainForm->net_client->EncodeNumber(1, 1));
}

// Asks for the quests done: kind 2.
void PacketOperator::RequestQuestHistory()
{
    MainForm->net_client->SendPacket(AC_LIST, OP_QUEST, MainForm->net_client->EncodeNumber(2, 1));
}

void PacketOperator::RequestBankOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    MainForm->net_client->SendPacket(AC_OPEN, OP_BANK, packet);
}

void PacketOperator::SendGiveUpCitizenship(int session_id)
{
    String packet = MainForm->net_client->EncodeNumber(session_id, 2);
    MainForm->net_client->SendPacket(AC_DELETE, OP_INN, packet);
}

// Asks the inn for a sleep; ConfirmInnSleep answers the inn's question that follows.
void PacketOperator::RequestInnSleep(int session_value)
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 2);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_INN, packet);
}

void PacketOperator::ConfirmInnSleep(int session_value)
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 2);
    MainForm->net_client->SendPacket(AC_CONFIRM, OP_INN, packet);
}

// Answers the three questions of the inn's citizenship form, each after a byte of 255.
void PacketOperator::SendCitizenshipAnswers(int session_value, String answer_first, String answer_second,
    String answer_third)
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 2);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + answer_first;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + answer_second;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + answer_third;
    MainForm->net_client->SendPacket(AC_RESULT, OP_INN, packet);
}

void PacketOperator::RequestInnOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    MainForm->net_client->SendPacket(AC_OPEN, OP_INN, packet);
}

// Takes the amount out of the bank.
void PacketOperator::SendBankWithdraw(int session_value, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(amount, 4);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 3);
    MainForm->net_client->SendPacket(AC_GET, OP_BANK, packet);
}

// Puts the amount in the bank.
void PacketOperator::SendBankDeposit(int session_value, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(amount, 4);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 3);
    MainForm->net_client->SendPacket(AC_ADD, OP_BANK, packet);
}

void PacketOperator::RequestPriestOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    MainForm->net_client->SendPacket(AC_OPEN, OP_PRIEST, packet);
}

// Asks the priest for a wedding with the named partner.
void PacketOperator::RequestWedding(int request_id, String partner_name)
{
    String packet = MainForm->net_client->EncodeNumber(request_id, 4);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + partner_name;
    MainForm->net_client->SendPacket(AC_REQUEST, OP_PRIEST, packet);
}

void PacketOperator::ConfirmWeddingVow(int request_id)
{
    String packet = MainForm->net_client->EncodeNumber(request_id, 4);
    MainForm->net_client->SendPacket(AC_DO, OP_PRIEST, packet);
}

void PacketOperator::AcceptWeddingRequest(int request_id)
{
    String packet = MainForm->net_client->EncodeNumber(request_id, 2);
    MainForm->net_client->SendPacket(AC_CONFIRM, OP_PRIEST, packet);
}

void PacketOperator::RequestBarberOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    MainForm->net_client->SendPacket(AC_OPEN, OP_BARBER, packet);
}

// Buys a hair style and color at the barber.
void PacketOperator::SendBuyHairstyle(int session_value, int hair_style, int hair_color)
{
    String packet = MainForm->net_client->EncodeNumber(hair_style, 1);
    packet = packet + MainForm->net_client->EncodeNumber(hair_color, 1);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 4);
    MainForm->net_client->SendPacket(AC_BUY, OP_BARBER, packet);
}

// Asks the npc for the quest's dialog.
void PacketOperator::RequestQuestDialog(int npc_index, int quest_id)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    packet = packet + MainForm->net_client->EncodeNumber(quest_id, 2);
    MainForm->net_client->SendPacket(AC_DO, OP_QUEST, packet);
}

// Answers the quest dialog with ok.
void PacketOperator::SendQuestDialogOk(int dialog_echo_a, int quest_id, int dialog_echo_b)
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + MainForm->net_client->EncodeNumber(dialog_echo_a, 2);
    packet = packet + MainForm->net_client->EncodeNumber(quest_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(dialog_echo_b, 2);
    packet = packet + MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(0, 1);
    MainForm->net_client->SendPacket(AC_CONFIRM, OP_QUEST, packet);
}

// Picks a link of the quest dialog.
void PacketOperator::SendQuestDialogLink(int dialog_echo_a, int quest_id, int dialog_echo_b, int link_id)
{
    String packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
    packet = packet + MainForm->net_client->EncodeNumber(dialog_echo_a, 2);
    packet = packet + MainForm->net_client->EncodeNumber(quest_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(dialog_echo_b, 2);
    packet = packet + MainForm->net_client->EncodeNumber(2, 1);
    packet = packet + MainForm->net_client->EncodeNumber(link_id, 1);
    MainForm->net_client->SendPacket(AC_CONFIRM, OP_QUEST, packet);
}

void PacketOperator::RequestSkillMasterOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    MainForm->net_client->SendPacket(AC_OPEN, OP_SKILL, packet);
}

// Asks the skill master to reset the skills.
void PacketOperator::SendSkillReset(int session_value)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    MainForm->net_client->SendPacket(AC_JUNK, OP_SKILL, packet);
}

// Asks the skill master to take a skill away.
void PacketOperator::SendForgetSkill(int session_value, int skill_id)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(skill_id, 2);
    if (packet.Length() >= 6)
        MainForm->net_client->SendPacket(AC_DELETE, OP_SKILL, packet);
}

// Buys a skill from the skill master.
void PacketOperator::SendLearnSkill(int session_value, int skill_id)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(skill_id, 2);
    if (packet.Length() >= 6)
        MainForm->net_client->SendPacket(AC_GET, OP_SKILL, packet);
}

void PacketOperator::RequestLawOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    MainForm->net_client->SendPacket(AC_OPEN, OP_LAW, packet);
}

// The first request of the law window: kind 1, session_value, then the text typed in, of 4 letters or more.
void PacketOperator::SendLawMenuOption1Request(int session_value, String name)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_LAW, packet);
}

// The second request of the law window: kind 2, session_value, then the text typed in, of 4 letters or more.
void PacketOperator::SendLawMenuOption2Request(int session_value, String name)
{
    String packet = MainForm->net_client->EncodeNumber(2, 1);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_LAW, packet);
}

void PacketOperator::RequestGuildOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_GUILD, packet);
}

// Takes a member out of the guild.
void PacketOperator::RemoveGuildMember(int session_value, String member_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + member_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REMOVE, OP_GUILD, packet);
}

// Ends the guild.
void PacketOperator::DisbandGuild(int session_value)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_JUNK, OP_GUILD, packet);
}

// The first step of making a guild: the tag and the name. SendGuildCreate is the last, with the description.
void PacketOperator::RequestGuildCreate(int session_value, String tag, String guild_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + tag;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + guild_name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_GUILD, packet);
}

// Asks for the information page of a guild.
void PacketOperator::RequestGuildInfo(int session_value, String guild_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + guild_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PUBLIC, OP_GUILD, packet);
}

// Asks for the member list of a guild.
void PacketOperator::RequestGuildMemberList(int session_value, String guild_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + guild_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PRIVATE, OP_GUILD, packet);
}

// Creates a guild: the tag, the name with a capital first letter, and the description.
void PacketOperator::SendGuildCreate(int session_value, String tag, String guild_name, String description)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + tag;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + MainForm->net_client->Capitalize(guild_name);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + description;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_NEW, OP_GUILD, packet);
}

// Accepts an invite to a guild; its one caller passes 20202 for session_value.
void PacketOperator::AcceptGuildInvite(int session_value, int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CONFIRM, OP_GUILD, packet);
}

// Asks for one part of the player's own guild, picked by the 2-byte kind after session_value:
// 1 = description (RequestGuildDescription)
// 2 = rank names (RequestGuildRanks)
// 3 = bank (RequestGuildBank)
void PacketOperator::RequestGuildDescription(int session_value, String guild_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(1, 2);
    packet = packet + guild_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GET, OP_GUILD, packet);
}

// Puts gold in the guild bank.
void PacketOperator::SendGuildDeposit(int session_value, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 4);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_BUY, OP_GUILD, packet);
}

void PacketOperator::RequestGuildBank(int session_value)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(3, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GET, OP_GUILD, packet);
}

void PacketOperator::RequestGuildRanks(int session_value, String guild_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(2, 2);
    packet = packet + guild_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GET, OP_GUILD, packet);
}

// Gives a member a rank: session_value, the rank, then the name.
void PacketOperator::SetGuildMemberRank(int session_value, String member_name, int rank)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(rank, 1);
    packet = packet + member_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_RANK, OP_GUILD, packet);
}

// Sends the nine guild rank names, each ended by a byte of 255; SetGuildDescription uses the same request with kind 1.
void PacketOperator::SetGuildRankNames(int session_value, String rank_name_first, String rank_name_second,
    String rank_name_third, String rank_name_fourth, String rank_name_fifth, String rank_name_sixth,
    String rank_name_seventh, String rank_name_eighth, String rank_name_ninth)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(2, 2);
    packet = packet + rank_name_first;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_second;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_third;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_fourth;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_fifth;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_sixth;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_seventh;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_eighth;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + rank_name_ninth;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_UPDATE, OP_GUILD, packet);
}

void PacketOperator::SetGuildDescription(int session_value, String description)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + MainForm->net_client->EncodeNumber(1, 2);
    packet = packet + description;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_UPDATE, OP_GUILD, packet);
}

// Asks to join a guild with the two lines of the join form, the tag first.
void PacketOperator::RequestGuildJoin(int session_value, String guild_tag, String recruiter_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + guild_tag;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + recruiter_name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_SET, OP_GUILD, packet);
}

// Lets in a player who asked to join the guild.
void PacketOperator::AcceptGuildJoinRequest(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_DO, OP_GUILD, packet);
}

// Leaves the player's guild.
void PacketOperator::LeaveGuild(int session_value, String guild_name)
{
    String packet = MainForm->net_client->EncodeNumber(session_value, 4);
    packet = packet + guild_name;
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_DELETE, OP_GUILD, packet);
}

// Deletes a post from a message board.
void PacketOperator::SendBoardDeletePost(int board_id, int post_id)
{
    String packet = MainForm->net_client->EncodeNumber(board_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(post_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_DELETE, OP_MSGBOARD, packet);
}

// Posts on a message board: the subject and the text, each ended by a byte of 255.
void PacketOperator::SendBoardPost(int board_id, String subject, String body)
{
    String packet = MainForm->net_client->EncodeNumber(board_id, 2);
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + subject;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + body;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_NEW, OP_MSGBOARD, packet);
}

void PacketOperator::RequestBoardOpen(int board_id)
{
    String packet = MainForm->net_client->EncodeNumber(board_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_MSGBOARD, packet);
}

// Asks for one post of a message board.
void PacketOperator::RequestBoardPost(int board_id, int post_id)
{
    String packet = MainForm->net_client->EncodeNumber(board_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(post_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GET, OP_MSGBOARD, packet);
}

void PacketOperator::RequestShopOpen(int npc_index)
{
    String packet = MainForm->net_client->EncodeNumber(npc_index, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_SHOP, packet);
}

// Crafts an item at the shop.
void PacketOperator::SendCraftItem(int session_value, int item_id)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 4);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_NEW, OP_SHOP, packet);
}

// Buys an amount of an item at the shop.
void PacketOperator::SendBuyItem(int session_value, int item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 4);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 4);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_BUY, OP_SHOP, packet);
}

// Sells an amount of an item at the shop.
void PacketOperator::SendSellItem(int session_value, int item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 4);
    packet = packet + MainForm->net_client->EncodeNumber(session_value, 4);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_SELL, OP_SHOP, packet);
}

// Opens the jukebox at a tile.
void PacketOperator::RequestJukeboxOpen(TPoint position)
{
    String packet = MainForm->net_client->EncodeNumber(position.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(position.y, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_MUSIC, packet);
}

// Asks the jukebox at a tile to play a song.
void PacketOperator::SendJukeboxRequest(TPoint x, int y)
{
    String packet = MainForm->net_client->EncodeNumber(x.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(x.y, 1);
    packet = packet + MainForm->net_client->EncodeNumber(y, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PLAY, OP_MUSIC, packet);
}

// Opens the door at a tile.
void PacketOperator::SendOpenDoor(int instrument_id, int note_id)
{
    String packet = MainForm->net_client->EncodeNumber(instrument_id, 1);
    packet = packet + MainForm->net_client->EncodeNumber(note_id, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_DOOR, packet);
}

// Plays one note, up to 36, on an instrument.
void PacketOperator::SendPlayInstrument(int instrument_id, int note_id)
{
    String packet = MainForm->net_client->EncodeNumber(instrument_id, 1);
    packet = packet + MainForm->net_client->EncodeNumber(note_id, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_DO, OP_MUSIC, packet);
}

// Drops an item on a tile, or where the player stands when x or y is below 0; a first large gold drop only warns.
void PacketOperator::SendDropItem(int item_id, int amount, int x, int y)
{
    char result = 1;
    if (item_id == ItemId_Gold && MainForm->animation->interface_controller->gold_drop_warning_pending)
    {
        // The first big gold drop after entering the game is stopped once with a warning.
        if (1000 * MainForm->animation->interface_controller->status->level + 1000 <= amount)
        {
            MainForm->sfx->PlaySfx(SfxSound_Notice);
            MainForm->animation->game->ShowMessageBox(DialogButtons_Ok, ConfirmAction_None,
                MainForm->strings->GetDialogText(DialogText_SafetyCommentOnceReally, false),
                MainForm->strings->GetDialogText(DialogText_SafetyCommentOnceReally, true));
            MainForm->redraw_needed = true;
            MainForm->animation->interface_controller->gold_drop_warning_pending = false;
            result = 0;
        }
    }
    if (result)
    {
        String packet = MainForm->net_client->EncodeNumber(item_id, 2);
        packet = packet + MainForm->net_client->EncodeNumber(amount, 3);
        if (x >= 0 && y >= 0)
        {
            packet = packet + MainForm->net_client->EncodeNumber(x, 1);
            packet = packet + MainForm->net_client->EncodeNumber(y, 1);
        }
        else
        {
            packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
            packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
        }
        if (packet.Length() >= 1)
            MainForm->net_client->SendPacket(AC_DROP, OP_ITEM, packet);
    }
}

// Destroys an amount of an item.
void PacketOperator::SendJunkItem(int item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 3);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_JUNK, OP_ITEM, packet);
}

// Picks up the map item with this index.
void PacketOperator::SendPickupItem(int item_index)
{
    String packet = MainForm->net_client->EncodeNumber(item_index, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_PICKUP, OP_ITEM, packet);
}

// Uses an item from the inventory.
void PacketOperator::SendUseItem(int item_id)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_DO, OP_ITEM, packet);
}

// Logs in with the account name and password, each ended by a byte of 255.
void PacketOperator::SendLogin(String account_name, String password)
{
    String packet = String() + account_name;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    packet = packet + password;
    packet = packet + String(ByteToChar(TOKEN_BREAK_BYTE));
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_LOGIN, packet);
}

// Answers the server's connection check, after taking its new packet sequence.
void PacketOperator::SendConnectionPong()
{
    MainForm->net_client->SendPacket(AC_SYN1, OP_SECURITY, "k");
}

// Asks for the next needed part of the map or a data file; with none left, loads the files and enters the game.
void PacketOperator::RequestGameData()
{
    int action = AC_UPDATE;
    int family = OP_PLAY;
    String packet;
    char request_built = false;
    // The first byte says what is asked for:
    // 1 = the map
    // 2 = an item file part
    // 3 = an npc file part
    // 4 = a skill file part
    // 5 = a class file part
    if (!request_built && MainForm->animation->menu->IsMapNeeded())
    {
        packet = packet + MainForm->net_client->EncodeNumber(1, 1);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->map->map_id, 2);
        request_built = true;
    }
    if (!request_built && MainForm->animation->menu->IsItemFileNeeded())
    {
        packet = packet + MainForm->net_client->EncodeNumber(2, 1);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->item_values->received_part_count, 1);
        request_built = true;
    }
    if (!request_built && MainForm->animation->menu->IsNpcFileNeeded())
    {
        packet = packet + MainForm->net_client->EncodeNumber(3, 1);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->npc_values->received_part_count, 1);
        request_built = true;
    }
    if (!request_built && MainForm->animation->menu->IsSkillFileNeeded())
    {
        packet = packet + MainForm->net_client->EncodeNumber(4, 1);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->skill_values->received_part_count, 1);
        request_built = true;
    }
    if (!request_built && MainForm->animation->menu->IsClassFileNeeded())
    {
        packet = packet + MainForm->net_client->EncodeNumber(5, 1);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 2);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->class_values->received_part_count, 1);
        request_built = true;
    }
    if (!request_built)
    {
        MainForm->item_values->Load();
        MainForm->skill_values->Load();
        MainForm->npc_values->Load();
        MainForm->class_values->Load();
        action = AC_PLAY;
        family = OP_PLAY;
        packet = MainForm->net_client->EncodeNumber(MainForm->net_client->GetSessionId(), 3);
        packet = packet + MainForm->net_client->EncodeNumber(MainForm->animation->menu->selected_character_id, 4);
    }
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(action, family, packet);
}

// Opens the chest at a tile.
void PacketOperator::RequestChestOpen(TPoint player_id)
{
    String packet = MainForm->net_client->EncodeNumber(player_id.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id.y, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_CHEST, packet);
}

// Puts an amount of an item in the chest at a tile.
void PacketOperator::SendChestAddItem(TPoint position, int item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(position.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(position.y, 1);
    packet = packet + MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 3);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_ADD, OP_CHEST, packet);
}

// Takes an item out of the chest at a tile.
void PacketOperator::SendChestTakeItem(TPoint item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(item_id.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(item_id.y, 1);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GET, OP_CHEST, packet);
}

// Opens the locker at a tile.
void PacketOperator::RequestLockerOpen(TPoint item_id)
{
    String packet = MainForm->net_client->EncodeNumber(item_id.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(item_id.y, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_OPEN, OP_LOCKER, packet);
}

// Buys more room in the locker.
void PacketOperator::SendBuyLockerUpgrade()
{
    MainForm->net_client->SendPacket(AC_BUY, OP_LOCKER, MainForm->net_client->EncodeNumber(1, 1));
}

// Puts an amount of an item in the locker at a tile.
void PacketOperator::SendLockerAddItem(TPoint position, int item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(position.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(position.y, 1);
    packet = packet + MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 3);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_ADD, OP_LOCKER, packet);
}

// Takes an item out of the locker at a tile.
void PacketOperator::SendLockerTakeItem(TPoint position, int item_id)
{
    String packet = MainForm->net_client->EncodeNumber(position.x, 1);
    packet = packet + MainForm->net_client->EncodeNumber(position.y, 1);
    packet = packet + MainForm->net_client->EncodeNumber(item_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_GET, OP_LOCKER, packet);
}

// Agrees to the trade as it stands; SendTradeDisagree takes the agreement back.
void PacketOperator::SendTradeAgree()
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_UPDATE, OP_TRADE, packet);
}

void PacketOperator::SendTradeDisagree()
{
    String packet = MainForm->net_client->EncodeNumber(0, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_UPDATE, OP_TRADE, packet);
}

void PacketOperator::SendTradeClose()
{
    String packet = MainForm->net_client->EncodeNumber(0, 1);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CLOSE, OP_TRADE, packet);
}

// Asks a player to trade.
void PacketOperator::RequestTrade(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(138, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_TRADE, packet);
}

// Puts an amount of an item into the trade.
void PacketOperator::SendTradeAddItem(int item_id, int amount)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    packet = packet + MainForm->net_client->EncodeNumber(amount, 4);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_ADD, OP_TRADE, packet);
}

void PacketOperator::SendTradeRemoveItem(int item_id)
{
    String packet = MainForm->net_client->EncodeNumber(item_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_DELETE, OP_TRADE, packet);
}

// Asks to join a player's group: kind 0. RequestPartyInvite sends kind 1 to invite the player instead.
void PacketOperator::RequestPartyJoin(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(0, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_GROUP, packet);
}

void PacketOperator::RequestPartyInvite(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_REQUEST, OP_GROUP, packet);
}

// Answers a request to join the group with kind 0; AcceptPartyInvite answers an invite with kind 1.
void PacketOperator::AcceptPartyJoin(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(0, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CONFIRM, OP_GROUP, packet);
}

// Accepts a player's trade request.
void PacketOperator::AcceptTrade(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(0, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CONFIRM, OP_TRADE, packet);
}

void PacketOperator::AcceptPartyInvite(int player_id)
{
    String packet = MainForm->net_client->EncodeNumber(1, 1);
    packet = packet + MainForm->net_client->EncodeNumber(player_id, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_CONFIRM, OP_GROUP, packet);
}

// Asks the server for a reply, to measure the time it takes.
void PacketOperator::SendPingRequest()
{
    String packet = MainForm->net_client->EncodeNumber(2, 2);
    if (packet.Length() >= 1)
        MainForm->net_client->SendPacket(AC_SYN1, OP_SYSTEM, packet);
}

// Sends the captcha answer; one not five letters long is left out.
void PacketOperator::SendCaptchaAnswer(int unused, String answer)
{
    String packet = MainForm->net_client->EncodeNumber(2, 2);
    if (answer.Length() == 5)
        packet = packet + answer;
    MainForm->net_client->SendPacket(AC_RESULT, OP_CAPTCHA, packet);
}

// Asks for a new captcha.
void PacketOperator::RequestNewCaptcha(int captcha_id)
{
    String packet = MainForm->net_client->EncodeNumber(captcha_id, 2);
    MainForm->net_client->SendPacket(AC_REQUEST, OP_CAPTCHA, packet);
}

char PacketOperator::ByteToChar(unsigned char value)
{
    return value;
}
