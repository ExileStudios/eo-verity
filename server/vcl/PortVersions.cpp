// A-VERSIONS: what the units call for the client's version (verity_port.h), on [game] clients.
#include <ScktComp.hpp>

#include "PortVersions.h"
#include "verity_port.h"

#include <atomic>

namespace verity::port {

namespace {
// Set once at start-up, before the listeners open; read on the event loop.
std::atomic<bool> gServes0028{true};
std::atomic<bool> gServes0329{false};
std::atomic<int> gAccountReplyTimeoutS{versions::V03Settings{}.accountReplyTimeoutS};
std::atomic<int> gSkins{versions::V03Settings{}.skins};
std::atomic<int> gHairStyles{versions::V03Settings{}.hairStyles};
std::atomic<int> gNameMaxLength{versions::V03Settings{}.nameMaxLength};
std::atomic<int> gBarberPricePerLevel{versions::V03Settings{}.barberPricePerLevel};
std::atomic<int> gCaptchaKills{versions::V03Settings{}.captchaKills};
std::atomic<int> gCaptchaRewardExp{versions::V03Settings{}.captchaRewardExp};
std::atomic<bool> gBossBars{versions::V03Settings{}.bossBars};
std::atomic<bool> gItemLookup{versions::V03Settings{}.itemLookup};
std::atomic<bool> gHotswap{versions::V03Settings{}.hotswap};
std::atomic<bool> gShowOthersTp{versions::V03Settings{}.showOthersTp};
} // namespace

void SetServedClients(const versions::ClientSet& clients)
{
    gServes0028 = clients.v0028;
    gServes0329 = clients.v0329;
}

void SetV03Settings(const versions::V03Settings& settings)
{
    gAccountReplyTimeoutS = settings.accountReplyTimeoutS;
    gSkins = settings.skins;
    gHairStyles = settings.hairStyles;
    gNameMaxLength = settings.nameMaxLength;
    gBarberPricePerLevel = settings.barberPricePerLevel;
    gCaptchaKills = settings.captchaKills;
    gCaptchaRewardExp = settings.captchaRewardExp;
    gBossBars = settings.bossBars;
    gItemLookup = settings.itemLookup;
    gHotswap = settings.hotswap;
    gShowOthersTp = settings.showOthersTp;
}

int V03AccountReplyTimeout()
{
    return gAccountReplyTimeoutS;
}

int V03Skins()
{
    return gSkins;
}

int V03HairStyles()
{
    return gHairStyles;
}

int V03NameMaxLength()
{
    return gNameMaxLength;
}

int V03BarberPricePerLevel()
{
    return gBarberPricePerLevel;
}

int V03CaptchaKills()
{
    return gCaptchaKills;
}

int V03CaptchaRewardExp()
{
    return gCaptchaRewardExp;
}

bool V03BossBars()
{
    return gBossBars;
}

bool V03ItemLookup()
{
    return gItemLookup;
}

bool V03Hotswap()
{
    return gHotswap;
}

bool V03ShowOthersTp()
{
    return gShowOthersTp;
}

AnsiString ClientVersionRefusal(Scktcomp::TCustomWinSocket* socket, int major, int minor, int patch)
{
    const versions::Verdict verdict = versions::Judge({gServes0028, gServes0329}, major, minor, patch);
    if (verdict.kind != versions::Verdict::Kind::Original) {
        const std::string reply = versions::BuildRefusal(verdict);
        return AnsiString(reply.data(), static_cast<unsigned int>(reply.size()));
    }
    if (socket != nullptr) {
        socket->setV03(verdict.protocol == versions::Protocol::V0329);
    }
    return AnsiString();
}

bool ServesV03()
{
    return gServes0329;
}

bool ClientIsV03(Scktcomp::TCustomWinSocket* socket)
{
    return socket != nullptr && socket->v03();
}

} // namespace verity::port
