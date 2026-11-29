// ScktComp stand-in: TClientSocket over the platform transport, with the event order of Delphi 5's ScktComp.pas.
//
// - Active = true starts the connection; OnConnect follows when it is made.
// - Close (Active = false) on an open or opening socket fires OnDisconnect at once, then closes it
//   (TCustomWinSocket.Disconnect); Active is already false inside OnDisconnect (TCustomSocket.Event).
// - The server closing the connection fires OnDisconnect; arriving bytes fire OnRead, and ReceiveText takes all of
//   them.
// - A failure fires OnError with the Winsock code; if the handler leaves ErrorCode non-zero, ESocketError is raised.
#include <vcl.h>

#include <ScktComp.hpp>

#include "Runtime.h"

#include <verity/net/Resume.h>
#include <verity/net/Transport.h>

#include <algorithm>

namespace Scktcomp {

class ESocketError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

TClientSocket::TClientSocket(Classes::TComponent* owner)
    : TComponent(owner), socket_(std::make_unique<TCustomWinSocket>(this)), transport_(verity::net::Transport::Create())
{
    verity::legacy::LiveSockets().push_back(this);
}

TClientSocket::~TClientSocket()
{
    auto& sockets = verity::legacy::LiveSockets();
    sockets.erase(std::remove(sockets.begin(), sockets.end(), this), sockets.end());
    if (transport_)
        transport_->Close();
}

bool TClientSocket::GetActive() const
{
    return open_;
}

void TClientSocket::SetActive(bool value)
{
    if (value == open_)
        return;
    if (value) {
        open_ = true;
        received_.clear();
        // A resumed connection (Resume.h) is already open and past its `resume`: the socket takes it over and
        // reports it connected, and the game logs in on it as on a new connection.
        auto& session = verity::net::resume::Session::Instance();
        if (session.HasOffered()) {
            transport_ = session.TakeOffered();
            adopted_ = true;
            return;
        }
        const AnsiString target = Address.Length() > 0 ? Address : Host;
        transport_->Connect(target.c_str(), GetPort());
        return;
    }
    Disconnect(true);
}

void TClientSocket::Disconnect(bool on_purpose)
{
    if (!open_)
        return;
    // TCustomSocket.Event clears FActive before it calls OnDisconnect, so the handler sees the socket inactive, and
    // an Active = false there (Client::HandleDisconnect sets it) does nothing instead of disconnecting again.
    open_ = false;
    adopted_ = false;
    // Closing the connection on purpose (the player leaves the game or quits) ends the resume token first: `logout`,
    // then the close below (PROTOCOL-EXT.md, "The token"). A close from the server or the network sends nothing and
    // keeps the token for a resume; so does a page that is closed or left, which never comes here.
    if (on_purpose)
        verity::net::resume::Session::Instance().EndOnPurpose(*transport_);
    if (OnDisconnect)
        OnDisconnect(this, socket_.get());
    // The socket is closed after the event (closesocket follows it), unless the handler connected again.
    if (!open_) {
        transport_->Close();
        received_.clear();
    }
}

void TClientSocket::RaiseError(TErrorEvent kind, int code)
{
    int error_code = code;
    if (OnError)
        OnError(this, socket_.get(), kind, error_code);
    if (error_code != 0)
        throw ESocketError("Windows socket error: (" + IntToStr(error_code) + ")");
}

void TClientSocket::DispatchPending()
{
    using verity::net::TransportEvent;
    bool readable = false;
    auto& session = verity::net::resume::Session::Instance();
    if (open_ && adopted_) {
        adopted_ = false;
        if (OnConnect)
            OnConnect(this, socket_.get());
    }
    for (TransportEvent& event : transport_->Poll()) {
        if (!open_)
            break;
        switch (event.type) {
        case TransportEvent::Type::kConnected:
            // The extension hello (WebSocket only; TCP has no text messages and sends nothing).
            transport_->SendText(verity::net::resume::HelloLine(verity::net::resume::PageBuildId()));
            if (OnConnect)
                OnConnect(this, socket_.get());
            break;
        case TransportEvent::Type::kData:
            received_ += event.bytes;
            readable = true;
            break;
        case TransportEvent::Type::kText:
            session.OnServerLine(event.bytes);
            break;
        case TransportEvent::Type::kClosed:
            session.NoteClose(event.close_code);
            if (readable && OnRead) {
                OnRead(this, socket_.get());
                readable = false;
            }
            Disconnect(false);
            break;
        case TransportEvent::Type::kError:
            session.NoteClose(event.close_code);
            RaiseError(event.during_connect ? eeConnect : eeReceive, event.error_code);
            break;
        }
    }
    if (open_ && readable && !received_.empty() && OnRead)
        OnRead(this, socket_.get());
}

// TCustomWinSocket

int __fastcall TCustomWinSocket::SendText(const AnsiString& text)
{
    return owner_->transport_->Send(text.str());
}

AnsiString __fastcall TCustomWinSocket::ReceiveText()
{
    std::string bytes;
    bytes.swap(owner_->received_);
    return AnsiString(std::string_view(bytes));
}

void __fastcall TCustomWinSocket::Close()
{
    owner_->Disconnect(true);
}

} // namespace Scktcomp
