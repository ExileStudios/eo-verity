// One client connection, TCP or WebSocket, on the server's single event loop (ADAPTATIONS.md A-SOCK, A-WS).
//
// Bytes are bytes: a TCP connection delivers what the socket read; a WebSocket connection delivers the payload of
// each message, and send() writes one binary message per call, so a frame carries exactly the bytes the original
// SendText put on the wire. All callbacks run on the event loop thread.
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace verity::net {

class Connection : public std::enable_shared_from_this<Connection> {
public:
    struct Handlers {
        std::function<void(std::string bytes)> onData;
        std::function<void()> onPeerClosed;    // orderly close by the peer
        std::function<void(int code)> onError; // the connection failed; it stays until close()
        // A WebSocket text frame: the extension channel (docs/server/PROTOCOL-EXT.md), never game bytes.
        std::function<void(std::string text)> onText;
    };

    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;
    virtual ~Connection() = default;

    // Starts reading; the handlers are called until close().
    virtual void start(Handlers handlers) = 0;
    // Queues bytes; they are written in order. Ignored after close().
    virtual void send(std::string bytes) = 0;
    // Stops the handlers, writes what is queued, then closes (a graceful close, as closesocket with the default
    // linger did).
    virtual void close() = 0;
    // A WebSocket text frame (PROTOCOL-EXT.md), queued in order with send()'s frames. TCP: ignored.
    virtual void sendText(std::string text) { static_cast<void>(text); }
    // True once the socket is closed: after close(), when what was queued (and a WebSocket's close frame) is written.
    virtual bool socketClosed() const { return true; }

    virtual std::string remoteAddress() const = 0;
    virtual bool isWebSocket() const = 0;
};

} // namespace verity::net
