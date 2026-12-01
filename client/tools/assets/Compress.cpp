#include "Compress.h"

#include "Files.h"

#include <brotli/decode.h>
#include <brotli/encode.h>
#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>

namespace verity::tools::assets {

namespace {

// zlib at level 9 with `windowBits` (31: the gzip wrapper; -15: raw), its default memory level (8) and strategy, the
// whole input given at once and then finished.
std::string Deflate(std::string_view data, int windowBits)
{
    z_stream stream{};
    if (deflateInit2(&stream, 9, Z_DEFLATED, windowBits, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        throw AssetError("zlib: cannot start a deflate");
    }
    const std::unique_ptr<z_stream, int (*)(z_stream*)> guard(&stream, deflateEnd);
    std::string out;
    std::string buffer(std::size_t{1} << 16U, '\0');
    std::size_t done = 0;
    int flush = Z_NO_FLUSH;
    for (;;) {
        if (stream.avail_in == 0 && flush == Z_NO_FLUSH) {
            const std::size_t piece = std::min<std::size_t>(data.size() - done, std::numeric_limits<uInt>::max());
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data() + done));
            stream.avail_in = static_cast<uInt>(piece);
            done += piece;
            if (done == data.size()) {
                flush = Z_FINISH;
            }
        }
        stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
        stream.avail_out = static_cast<uInt>(buffer.size());
        const int result = deflate(&stream, flush);
        if (result == Z_STREAM_ERROR) {
            throw AssetError("zlib: deflate failed");
        }
        out.append(buffer.data(), buffer.size() - stream.avail_out);
        if (result == Z_STREAM_END) {
            return out;
        }
    }
}

} // namespace

std::string Gzip(std::string_view data)
{
    return Deflate(data, 31);
}

std::string DeflateRaw(std::string_view data)
{
    return Deflate(data, -15);
}

namespace {

// zlib's inflate with `windowBits` (-15: raw; 31: the gzip wrapper): the bytes, or none when the data is not one whole
// stream with nothing after it, or holds more than `limit` bytes.
std::optional<std::string> Inflate(std::string_view data, int windowBits, std::size_t limit)
{
    if (data.size() > std::numeric_limits<uInt>::max()) {
        return std::nullopt;
    }
    z_stream stream{};
    if (inflateInit2(&stream, windowBits) != Z_OK) {
        throw AssetError("zlib: cannot start an inflate");
    }
    const std::unique_ptr<z_stream, int (*)(z_stream*)> guard(&stream, inflateEnd);
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    stream.avail_in = static_cast<uInt>(data.size());
    std::string out;
    std::string buffer(std::size_t{1} << 16U, '\0');
    for (;;) {
        stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
        stream.avail_out = static_cast<uInt>(buffer.size());
        const int result = inflate(&stream, Z_NO_FLUSH);
        out.append(buffer.data(), buffer.size() - stream.avail_out);
        if (out.size() > limit) {
            return std::nullopt;
        }
        if (result == Z_STREAM_END) {
            return stream.avail_in == 0 ? std::optional<std::string>(std::move(out)) : std::nullopt;
        }
        if (result != Z_OK) {
            return std::nullopt;
        }
    }
}

} // namespace

std::string InflateRaw(std::string_view data)
{
    std::optional<std::string> out = Inflate(data, -15, std::numeric_limits<std::size_t>::max());
    if (!out) {
        throw AssetError("a packed bitmap that does not inflate");
    }
    return std::move(*out);
}

std::optional<std::string> Gunzip(std::string_view data, std::size_t limit)
{
    return Inflate(data, 31, limit);
}

std::optional<std::string> Unbrotli(std::string_view data, std::size_t limit)
{
    BrotliDecoderState* state = BrotliDecoderCreateInstance(nullptr, nullptr, nullptr);
    if (state == nullptr) {
        throw AssetError("brotli: cannot start a decoder");
    }
    const std::unique_ptr<BrotliDecoderState, void (*)(BrotliDecoderState*)> guard(state, BrotliDecoderDestroyInstance);
    std::string out;
    std::string buffer(std::size_t{1} << 16U, '\0');
    const auto* next = reinterpret_cast<const std::uint8_t*>(data.data());
    std::size_t available = data.size();
    for (;;) {
        auto* outNext = reinterpret_cast<std::uint8_t*>(buffer.data());
        std::size_t outAvailable = buffer.size();
        const BrotliDecoderResult result =
            BrotliDecoderDecompressStream(state, &available, &next, &outAvailable, &outNext, nullptr);
        out.append(buffer.data(), buffer.size() - outAvailable);
        if (out.size() > limit) {
            return std::nullopt;
        }
        if (result == BROTLI_DECODER_RESULT_SUCCESS) {
            return available == 0 ? std::optional<std::string>(std::move(out)) : std::nullopt;
        }
        if (result != BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT) {
            return std::nullopt; // an error, or input that ends before the stream does
        }
    }
}

std::string Brotli(std::string_view data, int quality, int lgwin)
{
    BrotliEncoderState* state = BrotliEncoderCreateInstance(nullptr, nullptr, nullptr);
    if (state == nullptr) {
        throw AssetError("brotli: cannot start an encoder");
    }
    const std::unique_ptr<BrotliEncoderState, void (*)(BrotliEncoderState*)> guard(state, BrotliEncoderDestroyInstance);
    BrotliEncoderSetParameter(state, BROTLI_PARAM_MODE, BROTLI_MODE_GENERIC);
    BrotliEncoderSetParameter(state, BROTLI_PARAM_QUALITY, static_cast<std::uint32_t>(quality));
    BrotliEncoderSetParameter(state, BROTLI_PARAM_LGWIN, static_cast<std::uint32_t>(lgwin));
    BrotliEncoderSetParameter(state, BROTLI_PARAM_LGBLOCK, 0);
    std::string out;
    std::string buffer(std::size_t{1} << 16U, '\0');
    const auto* next = reinterpret_cast<const std::uint8_t*>(data.data());
    std::size_t available = data.size();
    // The input as one piece to process, then the finish: brotli's streaming interface, as the step has always used.
    for (const BrotliEncoderOperation operation : {BROTLI_OPERATION_PROCESS, BROTLI_OPERATION_FINISH}) {
        for (;;) {
            auto* outNext = reinterpret_cast<std::uint8_t*>(buffer.data());
            std::size_t outAvailable = buffer.size();
            if (BrotliEncoderCompressStream(state, operation, &available, &next, &outAvailable, &outNext, nullptr) ==
                BROTLI_FALSE) {
                throw AssetError("brotli: the encoder failed");
            }
            out.append(buffer.data(), buffer.size() - outAvailable);
            const bool more = BrotliEncoderHasMoreOutput(state) != 0;
            if (operation == BROTLI_OPERATION_PROCESS ? available == 0 && !more
                                                      : BrotliEncoderIsFinished(state) != 0 && !more) {
                break;
            }
        }
    }
    return out;
}

} // namespace verity::tools::assets
