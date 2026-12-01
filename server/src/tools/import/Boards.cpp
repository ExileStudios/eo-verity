#include "tools/import/Boards.h"

#include "verity/tools/EoNumber.h"

namespace verity::import {

namespace {

constexpr char kBreak = static_cast<char>(255); // Constants.h EO_BREAK_BYTE

// BuildBoardData. The numbers are the original's EncodeNumber (tools::EncodeEoNumber): the posts kept and each
// part's length (kBoardPostsKept, kBoardMessageLength) are far below the 64008 two bytes hold.
std::string boardData(const std::vector<BoardPost>& posts)
{
    std::string result = tools::EncodeEoNumber(posts.size(), 2) + kBreak;
    std::string text;
    for (const BoardPost& post : posts) {
        text += post.poster + post.subject + post.message;
        for (const std::string* part : {&post.poster, &post.subject, &post.message}) {
            result += tools::EncodeEoNumber(part->size(), 2) + kBreak;
        }
    }
    return result + text;
}

} // namespace

std::string BoardsFileBytes(const Boards& boards)
{
    std::string lengths;
    std::string contents;
    for (const auto& posts : boards) {
        const std::string data = boardData(posts);
        lengths += tools::EncodeEoNumber(data.size(), 4);
        contents += data;
    }
    return lengths + contents;
}

bool IsEmptyBoardsFile(const std::string& bytes)
{
    return bytes == BoardsFileBytes(Boards{});
}

} // namespace verity::import
