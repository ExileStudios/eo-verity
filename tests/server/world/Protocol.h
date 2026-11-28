// The game protocol as a client speaks it, for the in-process tests: the same rules as tools/flows/EoClient.h, written
// from the server's code paths (Packets.cpp), not from a capture. Bytes are std::string, one char per byte.
//
// - A packet on the wire: its length (2 EO bytes), then the payload.
// - Client to server: [action, family, sequence byte, data...], interleaved with the client multiple, top bit flipped.
// - Server to client: [action, family, data...], the same with the server multiple. The init reply is not encoded.
#pragma once

#include <initializer_list>
#include <string>

namespace verity::test::eo {

inline constexpr unsigned char kBreak = 0xFF;
inline constexpr unsigned char kEmpty = 254;

// The families and actions are the server's own (Packets.h OP_*, AC_*).

// EO_EncodeNumber: base 253, each digit + 1, padded with 254.
std::string EncodeNumber(unsigned long value, int width);
// EO_DecodeNumber of up to 4 bytes (254 or 0 ends it).
unsigned long DecodeNumber(const std::string& bytes);
std::string Interleave(int multiple, const std::string& data);
std::string Deinterleave(int multiple, const std::string& data);
std::string Flip(const std::string& data);
// The client's init packet, framed: 255 255, the challenge, the version, 113, the hard disk id.
std::string InitPacket(int major, int minor, int patch, const std::string& hdid, unsigned long challenge = 12345);
// Break-terminated strings, as PacketReader_GetBreakString reads them.
std::string Fields(std::initializer_list<std::string> values);
// The bytes as hex, for messages.
std::string Hex(const std::string& bytes);

} // namespace verity::test::eo
