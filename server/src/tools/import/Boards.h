// The original's message boards file, pub/dbb001.ebf (docs/server/EOSERV_IMPORT.md 1.7, step D4), as
// Msgboardcontrol.cpp reads and writes it: the eight boards' data lengths (EncodeNumber, 4 bytes each), then each
// board's data: its post count (2 bytes and the break byte 255), each post's poster, subject and message lengths
// (2 bytes and 255 each), then the posts' texts one after another. A board's posts are kept newest first.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace verity::import {

inline constexpr std::size_t kBoardCount = 8;            // Msgboardcontrol.h BOARD_COUNT
inline constexpr std::size_t kBoardPostsKept = 28;       // post_limit 24 + 4: what AddPost keeps of a board
inline constexpr std::size_t kBoardSubjectLength = 32;   // Packets.cpp, a new post: the subject cut to 32
inline constexpr std::size_t kBoardMessageLength = 1200; // and the message to 1200

struct BoardPost {
    std::string poster; // the character's name
    std::string subject;
    std::string message;
};

// Board 1 to 8 at index 0 to 7, each newest first.
using Boards = std::array<std::vector<BoardPost>, kBoardCount>;

// The bytes SaveBoards writes for `boards`.
std::string BoardsFileBytes(const Boards& boards);

// True for the file the original writes when no board holds a post.
bool IsEmptyBoardsFile(const std::string& bytes);

} // namespace verity::import
