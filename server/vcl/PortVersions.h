// A-VERSIONS: the application gives the units' version hooks (verity_port.h) the clients it serves.
#pragma once

#include "versions/Versions.h"

namespace verity::port {

// [game] clients; the default is 0.0.28 alone.
void SetServedClients(const versions::ClientSet& clients);
// [v03]; the defaults are V03Settings's.
void SetV03Settings(const versions::V03Settings& settings);

} // namespace verity::port
