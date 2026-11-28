// A byte-stream connection to the game server, non-blocking: Connect starts it, Poll reports what happened since
// the last call. Natively a TCP socket; in the browser a WebSocket to the server's listener carrying the same bytes
// in binary messages (docs/client/ARCHITECTURE.md, "Network").
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace verity::net {

struct TransportEvent {
    enum class Type {
        kConnected,
        kData,
        kClosed,
        kError,
        kText, // a WebSocket text message: one extension line (docs/server/PROTOCOL-EXT.md)
    };
    explicit TransportEvent(Type event_type = Type::kError) : type(event_type) {}

    Type type;
    std::string bytes;  // kData; kText: the line
    int error_code = 0; // kError: the Winsock error the original would have seen (WSAECONNREFUSED ...)
    int close_code = 0; // kClosed, kError: the WebSocket close code (0 natively)
    bool during_connect = false;
};

class Transport {
public:
    virtual ~Transport() = default;

    // Starts connecting. False (with an error event queued) when the endpoint is refused by the guard
    // (ConnectionGuard.h) or the attempt cannot start.
    virtual bool Connect(const std::string& host, int port) = 0;
    virtual void Close() = 0;
    // Queues bytes for sending; returns how many were accepted (all of them while connected, else 0).
    virtual int Send(const std::string& bytes) = 0;
    // Sends one extension line as a text message; 0 where the transport has none (TCP) or is not connected.
    virtual int SendText(const std::string&) { return 0; }
    virtual std::vector<TransportEvent> Poll() = 0;
    virtual bool Connected() const = 0;

    // The platform's transport: TCP natively, WebSocket on the web.
    static std::unique_ptr<Transport> Create();
};

// Winsock error codes the client can be told about.
inline constexpr int kWsaConnectionRefused = 10061;
inline constexpr int kWsaHostNotFound = 11001;
inline constexpr int kWsaConnectionReset = 10054;
inline constexpr int kWsaAccessDenied = 10013; // the guard refused the endpoint

} // namespace verity::net
