// A-RESUME: what the units call for the seamless reconnect (verity_port.h), on the application's resume service.
#include <ScktComp.hpp>

#include "PortResume.h"
#include "net/Connection.h"
#include "resume/Resume.h"
#include "verity_port.h"

#include <utility>

namespace verity::port {

namespace {
resume::Service* gService = nullptr;
}

void SetResumeService(resume::Service* service)
{
    gService = service;
}

bool ResumeGranted(Scktcomp::TCustomWinSocket* socket, int accountIdent)
{
    return gService != nullptr && socket != nullptr && gService->takeGrant(&socket->connection(), accountIdent);
}

void ResumeEnteredGame(Scktcomp::TCustomWinSocket* socket, int accountIdent, int characterId)
{
    if (gService == nullptr || socket == nullptr || !socket->connected()) {
        return;
    }
    if (auto frame = gService->enteredGame(&socket->connection(), accountIdent, characterId)) {
        socket->connection().sendText(std::move(*frame));
    }
}

void ResumePasswordChanged(int accountIdent)
{
    if (gService != nullptr) {
        gService->passwordChanged(accountIdent);
    }
}

} // namespace verity::port
