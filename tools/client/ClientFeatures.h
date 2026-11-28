// verity-clientdev features: the feature ledger's source tables for the 0.0.28 GameClient
// (docs/client/FEATURES.generated.md), read from the archived source:
//   * every server packet the client handles: PacketProcessor::DispatchPacket's family/action branches, and the raw
//     frames Client::HandleRawPacket routes into it;
//   * every packet the client sends: PacketOperator's methods and the family/action each one sends;
//   * every UI controller (Ctrl_*.h) with the comment that introduces it.
//
// docs/client/FEATURES.md groups these rows into player-visible features and tracks each one's proof; this keeps the
// raw lists complete, so a handler can never be missing from the ledger.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::clientdev::features {

// The Markdown document (UTF-8) for the archive's GameClient/src, without a final newline.
std::string Render(const std::filesystem::path& src);

// The command: features <archive GameClient/src> [--out FILE].
int Command(const std::vector<std::string>& args);

} // namespace verity::clientdev::features
