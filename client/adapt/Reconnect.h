// Seamless reconnect, the game side (docs/client/ADAPTATIONS.md, "Seamless reconnect"; the protocol is
// docs/server/PROTOCOL-EXT.md, the connection side platform/include/verity/net/Resume.h).
#pragma once

// Called first by Client::HandleDisconnect (hunk A010). True when the lost connection is being resumed instead:
// the game stays as it is behind its own "Reconnecting" box (A012), and the original's lost-connection box is not
// shown. False (the original path) when there is nothing to resume: no token, the server shut down for good, not in
// game, or a reconnect is already under way or has just given up.
bool VerityReconnectInstead();
