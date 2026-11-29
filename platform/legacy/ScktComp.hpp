// <ScktComp.hpp> of C++Builder 5: the TClientSocket the 0.0.28 client talks to the server with, non-blocking
// (ctNonBlocking), as far as the client uses it.
//
// Behaviour kept from the VCL over Winsock: setting Active = true starts the lookup and connection and returns at
// once; OnConnect, OnRead, OnDisconnect and OnError arrive later as window messages, which the platform delivers
// on the main thread between loop passes. SendText sends the bytes as they are (no framing). ReceiveText returns
// everything that has arrived. Natively the transport is a TCP socket; in the browser it is a WebSocket to the
// server's listener carrying the same bytes (docs/client/ARCHITECTURE.md, "Network"). Every connection goes through
// verity::net::CheckEndpoint first.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"

#include <compat/Classes.h>
#include <compat/Property.h>

#include <functional>
#include <memory>
#include <string>

namespace verity::net {
class Transport;
}

namespace Scktcomp {

enum TErrorEvent { eeGeneral, eeSend, eeReceive, eeConnect, eeDisconnect, eeAccept, eeLookup };

enum TClientType { ctNonBlocking, ctBlocking };

class TClientSocket;

class TCustomWinSocket : public System::TObject {
public:
    explicit TCustomWinSocket(TClientSocket* owner) : owner_(owner) {}
    int __fastcall SendText(const AnsiString& text);
    AnsiString __fastcall ReceiveText();
    void __fastcall Close();

private:
    TClientSocket* owner_;
};

using TSocketNotifyEvent = std::function<void(System::TObject* sender, TCustomWinSocket* socket)>;
using TSocketErrorEvent =
    std::function<void(System::TObject* sender, TCustomWinSocket* socket, TErrorEvent error_event, int& error_code)>;

class TClientSocket : public Classes::TComponent {
public:
    explicit TClientSocket(Classes::TComponent* owner = nullptr);
    ~TClientSocket() override;

    bool GetActive() const;
    void SetActive(bool value);
    int GetPort() const { return port_; }
    void SetPort(int value) { port_ = value; }

    compat::Property<TClientSocket, bool, &TClientSocket::GetActive, &TClientSocket::SetActive> Active{this};
    compat::Property<TClientSocket, int, &TClientSocket::GetPort, &TClientSocket::SetPort> Port{this};

    // The server: Address (a dotted IP) when set, else Host (a name to look up). Plain fields, as the VCL's setters
    // only stored them while the socket was closed.
    AnsiString Host;
    AnsiString Address;
    TClientType ClientType = ctNonBlocking;

    class SocketProperty {
    public:
        explicit SocketProperty(TClientSocket* owner) : owner_(owner) {}
        TCustomWinSocket* operator->() const { return owner_->socket_.get(); }
        operator TCustomWinSocket*() const { return owner_->socket_.get(); } // NOLINT(google-explicit-constructor)

    private:
        TClientSocket* owner_;
    };
    SocketProperty Socket{this};

    TSocketNotifyEvent OnConnect;
    TSocketNotifyEvent OnDisconnect;
    TSocketNotifyEvent OnRead;
    TSocketErrorEvent OnError;

    void __fastcall Open() { SetActive(true); }
    void __fastcall Close() { SetActive(false); }

    // Platform side: delivers what the transport reported since the last call (connect, data, close, errors) as
    // the events above, in order.
    void DispatchPending();

private:
    friend class TCustomWinSocket;
    // TCustomWinSocket.Disconnect: OnDisconnect, then the socket closes (a no-op when it is not open). on_purpose:
    // the game closed it (Active = false, Close), not the server or the network.
    void Disconnect(bool on_purpose);
    // TCustomWinSocket.Error: OnError, then ESocketError unless the handler cleared the code.
    void RaiseError(TErrorEvent kind, int code);

    bool open_ = false;
    bool adopted_ = false; // the connection came from a resume (Resume.h): OnConnect is still owed
    std::string received_; // bytes arrived and not yet taken by ReceiveText
    std::unique_ptr<TCustomWinSocket> socket_;
    std::unique_ptr<verity::net::Transport> transport_;
    int port_ = 0;
};

} // namespace Scktcomp

using namespace Scktcomp; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
