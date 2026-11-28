// The original's packet scramble (Packets.cpp): the top-bit flip of every byte but 128, and the interleave of a
// packet's bytes by the connection's multiple (EO_Encode_Interleave, EO_Decode_Deinterleave). Bytes are std::string.
#pragma once

#include <string>
#include <string_view>

namespace verity::tools {

// Each byte but 128 with its top bit flipped (b + 128, modulo 256): both directions, as the original flips them.
std::string FlipEoBytes(std::string_view bytes);

// EO_Encode_Interleave: the runs of bytes divisible by `multiple` reversed, then the bytes taken first, last, second,
// second to last, and so on. A multiple of 0 or less gives nothing, as the decoder does.
std::string InterleaveEo(int multiple, std::string_view bytes);

// EO_Decode_Deinterleave: the bytes at even places, then those at odd places from the last back, with the runs of
// bytes divisible by `multiple` reversed again. A multiple of 0 or less gives nothing (the original's guard).
std::string DeinterleaveEo(int multiple, std::string_view bytes);

} // namespace verity::tools
