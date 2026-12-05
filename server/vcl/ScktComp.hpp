// <ScktComp.hpp>: TServerSocket and TCustomWinSocket for the ported server (ADAPTATIONS.md A-SOCK).
//
// The VCL's non-blocking Winsock components become a front over verity::net, which runs the original TCP listener
// and the new WebSocket listener on one Boost.Asio event loop. The rules of Delphi 5's ScktComp are kept:
// - accept: the client socket is created and counted in ActiveConnections, then OnClientConnect fires;
// - data: OnClientRead fires; ReceiveText() takes everything received so far;
// - Close(), or an orderly close by the peer: OnClientDisconnect fires while SocketHandle is still valid, then the
//   connection closes and SocketHandle reads -1 (INVALID_SOCKET); the object is freed later from the event loop
//   (ScktComp's DeferFree), and it leaves ActiveConnections then. Close() on a closed socket does nothing;
// - a failed connection: OnClientError(eeDisconnect, code); if the handler leaves the code non-zero, ESocketError is
//   raised to the application; the socket stays until Close();
// - Active = false frees every client socket without OnClientDisconnect (TServerWinSocket.Disconnect). The port
//   keeps those objects alive (closed) instead of freeing them under the players that still point at them.
// SocketHandle is a port-issued player id in 1..64008, not an OS handle (SEMANTICS.md S-SOCKID).
#pragma once

#include <vcl.h>

#include <compat/Property.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace verity::net {
class Connection;
class Endpoint;
class IdAllocator;
} // namespace verity::net

namespace Scktcomp {

enum TErrorEvent { eeGeneral, eeSend, eeReceive, eeConnect, eeDisconnect, eeAccept };
enum TServerType { stNonBlocking, stThreadBlocking };

class TServerSocket;

class TCustomWinSocket : public TObject {
public:
    TCustomWinSocket(TServerSocket* server, std::shared_ptr<verity::net::Connection> connection, int handle);
    ~TCustomWinSocket() override;

    int SendText(const AnsiString& s);
    AnsiString ReceiveText();
    void Close();

    int SocketHandle;         // NOLINT(misc-non-private-member-variables-in-classes): VCL property
    AnsiString RemoteAddress; // NOLINT(misc-non-private-member-variables-in-classes)

    // Port internals (new code).
    bool connected() const { return connected_; }
    bool isWebSocket() const;
    void received(const std::string& bytes) { inbox_ += bytes; }
    void closeQuietly(); // closes without events (Active = false)
    verity::net::Connection& connection() const { return *connection_; }
    // A-VERSIONS: the connection's client is a 0.3.29K client (set from its init packet).
    bool v03() const { return v03_; }
    void setV03(bool v03) { v03_ = v03; }
    // A-V03-CAPTCHA: the captcha the connection's player must answer ("" for none), and its kills since the last one.
    const std::string& v03Captcha() const { return v03Captcha_; }
    void setV03Captcha(std::string text) { v03Captcha_ = std::move(text); }
    int& v03Kills() { return v03Kills_; }
    // A-ACTIVITY: what the connection's activity lines name, and how it ended.
    struct Activity {
        std::string account;
        std::string character;      // in the game
        bool resuming = false;      // a resume was granted: its login and entry are the resume's
        bool closedByPeer = false;  // the client closed it (end of stream, or a WebSocket close)
        int socketError = 0;        // the first socket error (a client's reset)
        bool heldForResume = false; // its resume token is held for the window
        std::string packet;         // the family and action of the packet being handled ("" before they are read)
        std::string droppedFor;     // the server closed it while handling this packet
    };
    Activity& activity() { return activity_; }
    const Activity& activity() const { return activity_; }

private:
    TServerSocket* server_;
    std::shared_ptr<verity::net::Connection> connection_;
    std::string inbox_;
    bool connected_ = true;
    bool v03_ = false;
    std::string v03Captcha_;
    int v03Kills_ = 0;
    Activity activity_;
};

class TServerWinSocket : public TObject {
public:
    int ActiveConnections = 0; // NOLINT(misc-non-private-member-variables-in-classes): VCL property
};

using TSocketNotifyEvent = std::function<void(TObject* sender, TCustomWinSocket* socket)>;
using TSocketErrorEvent =
    std::function<void(TObject* sender, TCustomWinSocket* socket, TErrorEvent errorEvent, int& errorCode)>;

// Raised when an error event leaves ErrorCode non-zero, as ScktComp raised ESocketError.
class ESocketError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

class TServerSocket : public TComponent {
public:
    explicit TServerSocket(TComponent* owner = nullptr);
    ~TServerSocket() override;

    bool GetActive() const { return active_; }
    void SetActive(bool value);
    int GetPort() const { return port_; }
    void SetPort(int value) { port_ = value; }

    compat::Property<TServerSocket, bool, &TServerSocket::GetActive, &TServerSocket::SetActive> Active;
    compat::Property<TServerSocket, int, &TServerSocket::GetPort, &TServerSocket::SetPort> Port;
    TServerType ServerType = stNonBlocking; // NOLINT(misc-non-private-member-variables-in-classes)
    TServerWinSocket* Socket;               // NOLINT(misc-non-private-member-variables-in-classes)

    TSocketNotifyEvent OnClientConnect;    // NOLINT(misc-non-private-member-variables-in-classes)
    TSocketNotifyEvent OnClientDisconnect; // NOLINT(misc-non-private-member-variables-in-classes)
    TSocketNotifyEvent OnClientRead;       // NOLINT(misc-non-private-member-variables-in-classes)
    TSocketErrorEvent OnClientError;       // NOLINT(misc-non-private-member-variables-in-classes)

    // Port internals (new code). The application gives the listeners and a way to run a call later on the loop.
    using Poster = std::function<void(std::function<void()>)>;
    void attach(verity::net::Endpoint* endpoint, Poster post);
    // The in-process tests (tests/server/world): no listener opens; Active = true only marks the server active, and
    // each connection is handed in by acceptInProcess, as a listener's accept would hand it.
    void attachInProcess(Poster post);
    void acceptInProcess(const std::shared_ptr<verity::net::Connection>& connection) { accepted(connection); }
    void disconnected(TCustomWinSocket* socket); // after OnClientDisconnect: release the id, free later
    std::size_t clientCount() const { return clients_.size(); }
    // The WebSocket extension channel (docs/server/PROTOCOL-EXT.md): each text frame, and the end of each
    // connection (closed by either side, or by Active = false), for the application's resume service.
    using TextHandler = std::function<void(TCustomWinSocket* socket, const std::string& text)>;
    using EndedHandler = std::function<void(TCustomWinSocket* socket)>;
    void setExtensionHandlers(TextHandler onText, EndedHandler onEnded);
    void ended(TCustomWinSocket* socket);
#if defined(VERITY_TEST_HOOKS)
    // Lockstep replays (compat/TestHooks.h): the next connections' ids, and how far the game has got.
    verity::net::IdAllocator& testIds() { return *ids_; }
    unsigned long long testBytesHandled = 0; // NOLINT(misc-non-private-member-variables-in-classes)
    unsigned long long testAccepted = 0;     // NOLINT(misc-non-private-member-variables-in-classes)
#endif

private:
    void accepted(const std::shared_ptr<verity::net::Connection>& connection);
    void fireError(TCustomWinSocket* socket, TErrorEvent event, int code);

    bool active_ = false;
    bool inProcess_ = false;
    int port_ = 0;
    verity::net::Endpoint* endpoint_ = nullptr;
    Poster post_;
    TextHandler onText_;
    EndedHandler onEnded_;
    std::unique_ptr<verity::net::IdAllocator> ids_;
    std::unique_ptr<TServerWinSocket> socketInfo_;
    std::vector<std::unique_ptr<TCustomWinSocket>> clients_;
    std::vector<std::unique_ptr<TCustomWinSocket>> orphans_; // closed by Active = false, kept alive
    std::shared_ptr<bool> alive_;
};

} // namespace Scktcomp

using namespace Scktcomp; // NOLINT(google-global-names-in-headers): the VCL did the same
