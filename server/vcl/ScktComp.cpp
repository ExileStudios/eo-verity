#include <Forms.hpp>
#include <ScktComp.hpp>

#include "net/Endpoint.h"
#include "net/IdAllocator.h"
#include "verity_port.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace Scktcomp {

namespace {
constexpr int kInvalidSocket = -1;
}

TCustomWinSocket::TCustomWinSocket(TServerSocket* server, std::shared_ptr<verity::net::Connection> connection,
                                   int handle)
    : SocketHandle(handle), RemoteAddress(connection->remoteAddress().c_str()), server_(server),
      connection_(std::move(connection))
{
}

TCustomWinSocket::~TCustomWinSocket()
{
    if (connected_) {
        closeQuietly();
    }
}

bool TCustomWinSocket::isWebSocket() const
{
    return connection_->isWebSocket();
}

// SendBuf: nothing is sent once the socket is closed. The port queues what the kernel cannot take at once (Winsock
// returned SOCKET_ERROR/WSAEWOULDBLOCK and the original dropped the bytes; SEMANTICS.md S-SEND).
int TCustomWinSocket::SendText(const AnsiString& s)
{
    if (!connected_) {
        return 0;
    }
    connection_->send(s.str());
    return s.Length();
}

AnsiString TCustomWinSocket::ReceiveText()
{
    if (!connected_) {
        return "";
    }
    AnsiString text(inbox_.data(), static_cast<unsigned>(inbox_.size()));
    inbox_.clear();
    return text;
}

// TCustomWinSocket.Disconnect: the disconnect event while the handle is valid, then the socket closes.
void TCustomWinSocket::Close()
{
    if (!connected_) {
        return;
    }
    if (server_->OnClientDisconnect) {
        server_->OnClientDisconnect(server_, this);
    }
    if (!connected_) {
        return; // the handler closed it already
    }
    connected_ = false;
    if (server_ != nullptr) {
        server_->ended(this);
    }
    connection_->close();
    server_->disconnected(this);
}

void TCustomWinSocket::closeQuietly()
{
    if (!connected_) {
        return;
    }
    connected_ = false;
    if (server_ != nullptr) {
        server_->ended(this);
    }
    connection_->close();
    SocketHandle = kInvalidSocket;
}

TServerSocket::TServerSocket(TComponent* owner)
    : TComponent(owner), Active(this), Port(this), Socket(nullptr), ids_(std::make_unique<verity::net::IdAllocator>()),
      socketInfo_(std::make_unique<TServerWinSocket>()), alive_(std::make_shared<bool>(true))
{
    Socket = socketInfo_.get();
}

TServerSocket::~TServerSocket()
{
    *alive_ = false;
    if (endpoint_ != nullptr) {
        endpoint_->stop();
    }
    for (auto& client : clients_) {
        client->closeQuietly();
    }
}

void TServerSocket::attach(verity::net::Endpoint* endpoint, Poster post)
{
    endpoint_ = endpoint;
    post_ = std::move(post);
}

void TServerSocket::attachInProcess(Poster post)
{
    endpoint_ = nullptr;
    inProcess_ = true;
    post_ = std::move(post);
}

void TServerSocket::setExtensionHandlers(TextHandler onText, EndedHandler onEnded)
{
    onText_ = std::move(onText);
    onEnded_ = std::move(onEnded);
}

void TServerSocket::ended(TCustomWinSocket* socket)
{
    if (onEnded_) {
        onEnded_(socket);
    }
    verity::port::ActivityEnded(socket); // A-ACTIVITY: each connection ends here once, by either side
}

void TServerSocket::SetActive(bool value)
{
    if (value == active_) {
        return;
    }
    if (value) {
        if (inProcess_) {
            active_ = true;
            return;
        }
        if (endpoint_ == nullptr) {
            throw ESocketError("Windows socket error: no listener configured");
        }
        try {
            endpoint_->listen(port_, [this](std::shared_ptr<verity::net::Connection> c) { accepted(std::move(c)); });
        } catch (const std::system_error& e) {
            throw ESocketError(AnsiString("Windows socket error: ") + e.what() + " (" + e.code().value() +
                               "), on API 'bind'");
        }
        active_ = true;
        return;
    }
    // TServerWinSocket.Disconnect: every client freed without an event; the port keeps the objects (closed).
    if (endpoint_ != nullptr) {
        endpoint_->stop();
    }
    for (auto& client : clients_) {
        ids_->release(client->SocketHandle);
        client->closeQuietly();
        orphans_.push_back(std::move(client));
    }
    clients_.clear();
    Socket->ActiveConnections = 0;
    active_ = false;
}

void TServerSocket::accepted(std::shared_ptr<verity::net::Connection> connection)
{
    const auto id = ids_->acquire();
    if (!id) {
        connection->close(); // every two-byte id in use: refused before any event (S-SOCKID)
        return;
    }
    auto owned = std::make_unique<TCustomWinSocket>(this, connection, *id);
    TCustomWinSocket* socket = owned.get();
    clients_.push_back(std::move(owned));
    Socket->ActiveConnections = static_cast<int>(clients_.size());

    verity::net::Connection::Handlers handlers;
    handlers.onData = [this, socket](std::string bytes) {
        try {
            socket->received(bytes);
            if (socket->connected() && OnClientRead) {
                OnClientRead(this, socket);
            }
        } catch (...) {
            Application->HandleException(this);
        }
#if defined(VERITY_TEST_HOOKS)
        testBytesHandled += bytes.size();
#endif
    };
    handlers.onText = [this, socket](std::string text) {
        try {
            if (socket->connected() && onText_) {
                onText_(socket, text);
            }
        } catch (...) {
            Application->HandleException(this);
        }
    };
    handlers.onPeerClosed = [this, socket] {
        try {
            socket->activity().closedByPeer = true;
            socket->Close();
        } catch (...) {
            Application->HandleException(this);
        }
    };
    handlers.onError = [this, socket](int code) {
        try {
            verity::port::ActivitySocketError(socket, code);
            fireError(socket, eeDisconnect, code);
        } catch (...) {
            Application->HandleException(this);
        }
    };
    connection->start(std::move(handlers));
    verity::port::ActivityConnected(socket); // A-ACTIVITY

    try {
        if (OnClientConnect) {
            OnClientConnect(this, socket);
        }
    } catch (...) {
        Application->HandleException(this);
    }
#if defined(VERITY_TEST_HOOKS)
    ++testAccepted;
#endif
}

void TServerSocket::fireError(TCustomWinSocket* socket, TErrorEvent event, int code)
{
    int errorCode = code;
    if (OnClientError) {
        OnClientError(this, socket, event, errorCode);
    }
    if (errorCode != 0) {
        throw ESocketError(AnsiString("Asynchronous socket error ") + errorCode);
    }
}

// After the disconnect event: the id is free again (reused only after a full round, S-SOCKID), the handle reads
// INVALID_SOCKET, and the object is freed on a later turn of the loop (DeferFree).
void TServerSocket::disconnected(TCustomWinSocket* socket)
{
    ids_->release(socket->SocketHandle);
    socket->SocketHandle = kInvalidSocket;
    auto free = [this, socket, alive = std::weak_ptr<bool>(alive_)] {
        const auto lock = alive.lock();
        if (!lock || !*lock) {
            return;
        }
        const auto it =
            std::find_if(clients_.begin(), clients_.end(),
                         [socket](const std::unique_ptr<TCustomWinSocket>& c) { return c.get() == socket; });
        if (it != clients_.end()) {
            clients_.erase(it);
            Socket->ActiveConnections = static_cast<int>(clients_.size());
        }
    };
    if (post_) {
        post_(std::move(free));
    } else {
        free();
    }
}

} // namespace Scktcomp
