// Port settings the adapted units read (ADAPTATIONS.md A-LICENCE, A-PWHASH, A-RESUME, A-STEPSYNC). Set once by the
// application from config/verity.ini.
#pragma once

#include <string>

namespace System {
class AnsiString;
}
namespace Scktcomp {
class TCustomWinSocket;
}

namespace verity::port {

using System::AnsiString;

// licence = on in port.ini: the original's licence check runs as written. Off (the default, the author's decision):
// the listener opens without a licence and the periodic registration check does not close it.
bool LicenceRequired();
void SetLicenceRequired(bool required);

// A-STEPSYNC: [server] refused_step_refresh. On (the default): a step the original refuses without a word, onto a
// tile an npc stands on, gets the refresh the original sends when the client is more than 3 tiles off, so the client
// is put back where the server has it. Off: the original's silence, exactly.
bool RefusedStepRefresh();
void SetRefusedStepRefresh(bool refresh);

// --- A-PWHASH: [security] password_hash. With legacy (the default) every function below gives the original's text
// and behaviour exactly: the empty string, the mirrored password itself, the original comparison. ---

// argon2id is on.
bool PasswordHashing();
// "password_hash, " for a column list (SELECT, INSERT), or "".
AnsiString PasswordHashColumn();
// What goes into ENCODE(...): the mirrored password (legacy), or "" (argon2id: no reversible copy is kept).
AnsiString LegacyPasswordText(const AnsiString& mirrored);
// The INSERT value for password_hash: "'<PHC string>'," or "".
AnsiString PasswordHashValue(const AnsiString& password);
// The UPDATE assignment: ", password_hash = '<PHC string>'" or "".
AnsiString PasswordHashAssignment(const AnsiString& password);
// The password check. legacy: typed == legacyDecoded, as the original compared. argon2id: the stored hash is
// verified in constant time; an account without one is checked the legacy way (and an empty legacy value never
// matches). When the account should be rewritten (upgrade_on_login, or a hash made with other parameters),
// `upgradedHash` receives the new PHC string; otherwise it is left empty.
bool PasswordMatches(const AnsiString& typed, const AnsiString& legacyDecoded, const AnsiString& storedHash,
                     AnsiString& upgradedHash);

// --- A-RESUME: seamless reconnect for WebSocket clients (docs/server/PROTOCOL-EXT.md). With [network] resume = off,
// or for a client that never sent `hello` (every TCP client), each is a no-op and ResumeGranted is false. ---

// A LOGIN whose password did not match: true only when a resume on this socket granted this exact account within the
// last few seconds. One-shot: the call uses the grant up, so every other login fails exactly as the original's.
bool ResumeGranted(Scktcomp::TCustomWinSocket* socket, int accountIdent);
// The socket's player entered the game: a new token goes to the client, and the one it resumed with ends.
void ResumeEnteredGame(Scktcomp::TCustomWinSocket* socket, int accountIdent, int characterId);
// The account's password changed: its tokens end.
void ResumePasswordChanged(int accountIdent);

// --- A-LOGTEXT: a client's text in a line-based log (server/vcl/PortLogText.cpp). Always on: a security fix. ---

// The text with each control character (0x00 to 0x1F and 0x7F) written as \xNN, two capital hex digits (a newline is
// \x0A), and every other byte as it is (the whisper's 0xFF break byte among them): one entry stays one line of the
// chat log or error.log, whatever a client put in it. Text without a control character is unchanged.
std::string LogText(const std::string& text);
AnsiString LogText(const AnsiString& text);

} // namespace verity::port
