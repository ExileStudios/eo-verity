// The browser transport: a WebSocket to the server's listener, one binary message per send, the received messages'
// bytes concatenated into the stream the client reads (Emscripten's websocket.h).
#if defined(__EMSCRIPTEN__)

#include <verity/net/ConnectionGuard.h>
#include <verity/net/Transport.h>
#include <verity/net/WebSocketUrl.h>

#include <cstdlib>
#include <string>

#include <emscripten/em_js.h>
#include <emscripten/websocket.h>

namespace verity::net {

namespace {

// The close code a browser gives for a connection that failed or dropped abnormally.
constexpr unsigned short kAbnormalClosure = 1006;

// A socket event ends the application loop's wait (SdlHost's WaitForWake), as FD_READ's window message woke the
// original's message loop. It also tells the page's asset store (verity-loader.js, Module.verityTick), whose waits
// inside a pass of the loop end on time even where the browser holds the page's timers back (a hidden page).
// clang-format off
EM_JS(void, WakeTheLoop, (), {
    if (Module.verityTick) Module.verityTick();
    if (Module.verityWake) Module.verityWake();
});
// Whether the game is connected to its server (Module.verityOnline): then a pass of the loop waits on assets only so
// long (verity-loader.js, PASS_ASSET_MS), or the server's keep-alive would go unanswered. And each message, counted
// for the page's stall recorder (Module.verityMessages).
EM_JS(void, NoteOnline, (int online), {
    Module.verityOnline = online !== 0;
});
EM_JS(void, NoteMessage, (), {
    Module.verityMessages = (Module.verityMessages || 0) + 1;
});
// clang-format on

// The page's part of the URL (WebSocketUrl.h): wss:// when the page itself came over https, where a browser refuses
// ws:// (mixed content; ws:// outside a page, as under node in the unit tests), and the path the site names in
// verity-site.json ("server.path": verity-loader.js keeps it as Module.verityServerPath before the game starts; "/"
// without one).
// clang-format off
EM_JS(int, PageIsSecure, (), {
    return typeof location !== "undefined" && location.protocol === "https:" ? 1 : 0;
});
EM_JS(char*, SiteServerPath, (), {
    return stringToNewUTF8(String(Module.verityServerPath || "/"));
});
// clang-format on

std::string ServerPath()
{
    char* path = SiteServerPath();
    std::string copy = path ? path : "/";
    std::free(path);
    return copy;
}

class WebSocketTransport final : public Transport {
public:
    ~WebSocketTransport() override { Close(); }

    bool Connect(const std::string& host, int port) override
    {
        Close();
        const std::string path = ServerPath();
        if (CheckEndpoint(host, port) != EndpointVerdict::Allowed || !IsValidWebSocketPath(path) ||
            !emscripten_websocket_is_supported()) {
            pending_.push_back(Error(kWsaAccessDenied, true));
            return false;
        }
        const std::string url = WebSocketUrl(PageIsSecure() != 0, host, port, path);
        EmscriptenWebSocketCreateAttributes attributes;
        emscripten_websocket_init_create_attributes(&attributes);
        attributes.url = url.c_str();
        attributes.createOnMainThread = EM_TRUE;
        socket_ = emscripten_websocket_new(&attributes);
        if (socket_ <= 0) {
            socket_ = 0;
            pending_.push_back(Error(kWsaHostNotFound, true));
            return false;
        }
        connecting_ = true;
        emscripten_websocket_set_onopen_callback(socket_, this, OnOpen);
        emscripten_websocket_set_onmessage_callback(socket_, this, OnMessage);
        emscripten_websocket_set_onclose_callback(socket_, this, OnClose);
        emscripten_websocket_set_onerror_callback(socket_, this, OnError);
        return true;
    }

    void Close() override
    {
        if (socket_ > 0) {
            emscripten_websocket_close(socket_, 1000, "");
            emscripten_websocket_delete(socket_);
        }
        socket_ = 0;
        connecting_ = false;
        if (connected_)
            NoteOnline(0);
        connected_ = false;
    }

    int Send(const std::string& bytes) override
    {
        if (!connected_ || bytes.empty())
            return 0;
        // The bytes are copied by the call; the binary message carries them unchanged.
        if (emscripten_websocket_send_binary(socket_, const_cast<char*>(bytes.data()),
                                             static_cast<uint32_t>(bytes.size())) != EMSCRIPTEN_RESULT_SUCCESS)
            return 0;
        return static_cast<int>(bytes.size());
    }

    int SendText(const std::string& line) override
    {
        if (!connected_ || line.empty())
            return 0;
        if (emscripten_websocket_send_utf8_text(socket_, line.c_str()) != EMSCRIPTEN_RESULT_SUCCESS)
            return 0;
        return static_cast<int>(line.size());
    }

    std::vector<TransportEvent> Poll() override
    {
        std::vector<TransportEvent> events;
        events.swap(pending_);
        return events;
    }

    bool Connected() const override { return connected_; }

private:
    static TransportEvent Error(int code, bool during_connect)
    {
        TransportEvent event{TransportEvent::Type::kError};
        event.error_code = code;
        event.during_connect = during_connect;
        return event;
    }

    static EM_BOOL OnOpen(int, const EmscriptenWebSocketOpenEvent*, void* user)
    {
        auto* self = static_cast<WebSocketTransport*>(user);
        self->connecting_ = false;
        self->connected_ = true;
        self->pending_.push_back(TransportEvent{TransportEvent::Type::kConnected});
        NoteOnline(1);
        WakeTheLoop();
        return EM_TRUE;
    }

    static EM_BOOL OnMessage(int, const EmscriptenWebSocketMessageEvent* event, void* user)
    {
        auto* self = static_cast<WebSocketTransport*>(user);
        TransportEvent data{event->isText ? TransportEvent::Type::kText : TransportEvent::Type::kData};
        // A text message's bytes end with the terminating zero Emscripten adds.
        const uint32_t length = event->isText && event->numBytes > 0 ? event->numBytes - 1 : event->numBytes;
        data.bytes.assign(reinterpret_cast<const char*>(event->data), length);
        self->pending_.push_back(std::move(data));
        NoteMessage();
        WakeTheLoop();
        return EM_TRUE;
    }

    static EM_BOOL OnClose(int, const EmscriptenWebSocketCloseEvent* event, void* user)
    {
        auto* self = static_cast<WebSocketTransport*>(user);
        TransportEvent closed{TransportEvent::Type::kClosed};
        if (self->connecting_)
            closed = Error(kWsaConnectionRefused, true);
        else if (event->code == kAbnormalClosure)
            closed = Error(kWsaConnectionReset, false);
        closed.close_code = event->code;
        self->pending_.push_back(std::move(closed));
        self->connecting_ = false;
        self->connected_ = false;
        NoteOnline(0);
        WakeTheLoop();
        return EM_TRUE;
    }

    static EM_BOOL OnError(int, const EmscriptenWebSocketErrorEvent*, void*)
    {
        // A close event always follows with the outcome.
        return EM_TRUE;
    }

    EMSCRIPTEN_WEBSOCKET_T socket_ = 0;
    bool connecting_ = false;
    bool connected_ = false;
    std::vector<TransportEvent> pending_;
};

} // namespace

std::unique_ptr<Transport> Transport::Create()
{
    return std::make_unique<WebSocketTransport>();
}

} // namespace verity::net

#endif
