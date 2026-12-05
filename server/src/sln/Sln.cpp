#include "sln/Sln.h"

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/http/empty_body.hpp>
#include <boost/beast/http/read.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/write.hpp>

#if defined(VERITY_WITH_TLS)
#include <boost/asio/ssl/context.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#if defined(_WIN32)
#include <wincrypt.h>
#include <windows.h>
#endif
#endif

#include <algorithm>
#include <cctype>
#include <regex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace verity::sln {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = boost::beast::http;
using tcp = asio::ip::tcp;

namespace {

std::vector<std::string> split(std::string_view text, char by)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = text.find(by, start);
        parts.emplace_back(text.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start));
        if (at == std::string_view::npos) {
            return parts;
        }
        start = at + 1;
    }
}

std::optional<int> wholeNumber(const std::string& text)
{
    if (text.empty() || text.size() > 9 || !std::all_of(text.begin(), text.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c)) != 0;
        })) {
        return std::nullopt;
    }
    return std::stoi(text);
}

std::string field(const std::vector<std::string>& parts, std::size_t i)
{
    return i < parts.size() ? parts[i] : std::string();
}

} // namespace

void Validate(const Settings& s)
{
    if (!s.enabled) {
        return;
    }
#if !defined(VERITY_WITH_TLS)
    throw std::runtime_error("[sln] enabled = on, but this build has no TLS (VERITY_WITH_TLS): the SLN needs https");
#endif
    if (!ParseHttpsUrl(s.url)) {
        throw std::runtime_error("[sln] url must be https://host[:port]/path/ (the SLN requires https), got '" + s.url +
                                 "'");
    }
    if (s.name.empty()) {
        throw std::runtime_error("[sln] name must not be empty");
    }
    if (s.periodS < kMinPeriodS || s.periodS > kMaxPeriodS) {
        throw std::runtime_error("[sln] period must be from 45 to 900 seconds");
    }
    if (!s.botAccounts.empty()) {
        static_cast<void>(BotAccounts(s.botAccounts));
    }
}

Facts ClientFacts(bool /*v0028*/, bool v0329)
{
    Facts f;
    f.clientMajorVersion = "0";
    f.clientMinorVersion = v0329 ? "3" : "0";
    return f;
}

std::string UrlEncode(std::string_view text)
{
    static const char* const kHex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~') {
            out += ch;
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}

std::string CheckInUrl(const Settings& s, const Facts& f, std::optional<long long> uptimeS)
{
    std::string url = s.url + "check?software=" + UrlEncode("EO Verity") + "&v=" + UrlEncode(f.version);
    const auto add = [&url](const char* key, const std::string& value) {
        if (!value.empty()) {
            url += std::string("&") + key + "=" + UrlEncode(value);
        }
    };
    add("retry", std::to_string(s.periodS));
    add("host", s.host);
    add("port", std::to_string(s.port.value_or(f.port)));
    add("name", s.name);
    add("url", s.site);
    add("zone", s.zone);
    add("clientmajorversion", f.clientMajorVersion);
    add("clientminorversion", f.clientMinorVersion);
    add("clienturl", s.clientUrl);
    if (s.uptime && uptimeS) {
        add("uptime", std::to_string(*uptimeS));
    }
    add("discord", s.discord);
    add("facebook", s.facebook);
    add("twitter", s.twitter);
    add("youtube", s.youtube);
    return url;
}

std::optional<Url> ParseHttpsUrl(const std::string& url)
{
    constexpr std::string_view kScheme = "https://";
    if (url.size() <= kScheme.size() || url.compare(0, kScheme.size(), kScheme) != 0) {
        return std::nullopt;
    }
    const std::size_t slash = url.find('/', kScheme.size());
    const std::string authority =
        url.substr(kScheme.size(), slash == std::string::npos ? std::string::npos : slash - kScheme.size());
    Url u;
    u.target = slash == std::string::npos ? "/" : url.substr(slash);
    const std::size_t colon = authority.rfind(':');
    if (colon != std::string::npos && authority.find(']') == std::string::npos) {
        u.host = authority.substr(0, colon);
        const auto port = wholeNumber(authority.substr(colon + 1));
        if (!port || *port < 1 || *port > 65535) {
            return std::nullopt;
        }
        u.port = std::to_string(*port);
    } else {
        u.host = authority;
    }
    if (u.host.empty() || u.host.find_first_of(" @?#") != std::string::npos ||
        u.target.find_first_of(" \r\n") != std::string::npos) {
        return std::nullopt;
    }
    return u;
}

Reply ParseReply(std::string_view body)
{
    using Level = Reply::Level;
    Reply r;
    for (std::string line : split(body, '\n')) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> parts = split(line, '\t');
        const auto code = wholeNumber(parts[0]);
        if (!code) {
            r.lines.emplace_back(Level::Warning, "unreadable reply line: " + line);
            continue;
        }
        const std::string head = "(" + parts[0] + ") ";
        switch (*code / 100) {
        case 1:
            if (*code == 104) {
                if (const auto seconds = wholeNumber(field(parts, 2))) {
                    r.period = *seconds;
                    r.lines.emplace_back(Level::Info, head + "next check-in in " + field(parts, 2) + " s");
                    break;
                }
            }
            r.lines.emplace_back(Level::Info, head + line.substr(parts[0].size()));
            break;
        case 2:
            r.lines.emplace_back(Level::Info, head + "check-in accepted");
            break;
        case 3:
            if (*code == 300) {
                const std::string key = field(parts, 2);
                const std::string value = field(parts, 3);
                if (key == "retry") {
                    if (const auto seconds = wholeNumber(value)) {
                        r.retry = *seconds;
                    }
                } else if (key == "name") {
                    r.name = value;
                } else if (key == "url") {
                    r.site = value;
                }
                r.lines.emplace_back(Level::Warning, head + "warning: " + field(parts, 4) + " (" + key + " = " + value +
                                                         ", used from the next check-in)");
            } else {
                r.lines.emplace_back(Level::Warning, head + "warning: " + field(parts, 2));
            }
            break;
        case 4:
            if (*code == 400 || *code == 401) {
                if (*code == 401 && field(parts, 2) == "url") {
                    r.site = std::string();
                }
                r.lines.emplace_back(Level::Error, head + "configuration error: " + field(parts, 3) +
                                                       (*code == 401 && field(parts, 2) == "url"
                                                            ? " (the site is left out from the next check-in)"
                                                            : ""));
            } else {
                r.lines.emplace_back(Level::Error, head + "configuration error: " + field(parts, 2));
            }
            break;
        case 5:
            r.lines.emplace_back(Level::Error, head + "SLN error: " + field(parts, 2));
            break;
        default:
            r.lines.emplace_back(Level::Warning, head + "unknown code: " + line);
            break;
        }
    }
    return r;
}

int NextPeriod(int periodS, bool failed)
{
    if (failed) {
        return kMinPeriodS;
    }
    return std::clamp(periodS, kMinPeriodS, kMaxPeriodS);
}

// --- BotAccounts ----------------------------------------------------------------------------------------------------

struct BotAccounts::Impl {
    std::regex expression;
};

BotAccounts::BotAccounts(const std::string& pattern)
{
    if (pattern.empty()) {
        return;
    }
    try {
        auto impl = std::make_shared<Impl>();
        impl->expression = std::regex(pattern, std::regex::ECMAScript | std::regex::icase);
        impl_ = std::move(impl);
    } catch (const std::regex_error& e) {
        throw std::runtime_error("[sln] bot_accounts is not a regular expression ('" + pattern + "'): " + e.what());
    }
}

bool BotAccounts::matches(const std::string& account) const
{
    return impl_ && !account.empty() && std::regex_match(account, impl_->expression);
}

// --- CheckIn --------------------------------------------------------------------------------------------------------

struct CheckIn::Impl {
    Settings settings;
    Facts facts;
    Log log;
    std::chrono::milliseconds second;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
#if defined(VERITY_WITH_TLS)
    // before the loop: the exchanges still pending in it, destroyed with it, use the context
    asio::ssl::context tls{asio::ssl::context::tls_client};
    bool tlsReady = false;
#endif
    asio::io_context io;
    asio::steady_timer wait{io};
    std::thread thread;

    void say(const std::string& line) const
    {
        if (log) {
            log("sln: " + line);
        }
    }

    void setUpTls()
    {
#if defined(VERITY_WITH_TLS)
        tls.set_verify_mode(asio::ssl::verify_peer);
        boost::system::error_code ec;
        if (!settings.caFile.empty()) {
            tls.load_verify_file(settings.caFile, ec);
            if (ec) {
                say("cannot read ca_file '" + settings.caFile + "': " + ec.message());
                return;
            }
        } else {
#if defined(_WIN32)
            // OpenSSL does not read Windows' certificate store: its trusted roots are copied in.
            X509_STORE* store = SSL_CTX_get_cert_store(tls.native_handle());
            if (HCERTSTORE roots = CertOpenSystemStoreW(0, L"ROOT")) {
                const CERT_CONTEXT* cert = nullptr;
                while ((cert = CertEnumCertificatesInStore(roots, cert)) != nullptr) {
                    const unsigned char* bytes = cert->pbCertEncoded;
                    if (X509* x = d2i_X509(nullptr, &bytes, static_cast<long>(cert->cbCertEncoded))) {
                        X509_STORE_add_cert(store, x);
                        X509_free(x);
                    }
                }
                CertCloseStore(roots, 0);
            }
#else
            tls.set_default_verify_paths(ec);
            if (ec) {
                say("cannot load the system's trusted certificates: " + ec.message());
                return;
            }
#endif
        }
        tlsReady = true;
#endif
    }

    std::optional<long long> uptime() const
    {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count();
    }

    void schedule(int seconds)
    {
        say("next check-in in " + std::to_string(seconds) + " s");
        wait.expires_after(second * seconds);
        wait.async_wait([this](const boost::system::error_code& ec) {
            if (!ec) {
                request();
            }
        });
    }

    void finish(bool failed, const std::string& body, int status)
    {
        int period = settings.periodS;
        if (failed) {
            schedule(NextPeriod(period, true));
            return;
        }
        if (status / 100 != 2) {
            say("check-in failed: HTTP " + std::to_string(status));
            schedule(NextPeriod(period, true));
            return;
        }
        const Reply reply = ParseReply(body);
        for (const auto& [level, line] : reply.lines) {
            say(line);
        }
        if (reply.retry) {
            period = settings.periodS = std::clamp(*reply.retry, kMinPeriodS, kMaxPeriodS);
        }
        if (reply.name) {
            settings.name = *reply.name;
        }
        if (reply.site) {
            settings.site = *reply.site;
        }
        if (reply.period) {
            period = *reply.period;
        }
        schedule(NextPeriod(period, false));
    }

#if defined(VERITY_WITH_TLS)
    struct Exchange {
        explicit Exchange(asio::io_context& io, asio::ssl::context& tls) : resolver(io), stream(io, tls) {}
        tcp::resolver resolver;
        beast::ssl_stream<beast::tcp_stream> stream;
        http::request<http::empty_body> request;
        beast::flat_buffer buffer;
        http::response<http::string_body> response;
    };
#endif

    void request()
    {
        const std::string full = CheckInUrl(settings, facts, settings.uptime ? uptime() : std::nullopt);
        const auto url = ParseHttpsUrl(full);
#if defined(VERITY_WITH_TLS)
        if (!url || !tlsReady) {
            say("check-in failed: no https address or no trusted certificates");
            finish(true, {}, 0);
            return;
        }
        auto x = std::make_shared<Exchange>(io, tls);
        // SSL_set_tlsext_host_name, spelled out: OpenSSL's macro casts in C style, which -Wold-style-cast refuses
        if (SSL_ctrl(x->stream.native_handle(), SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name,
                     const_cast<char*>(url->host.c_str())) != 1) {
            say("check-in failed: cannot set the TLS server name");
            finish(true, {}, 0);
            return;
        }
        x->stream.set_verify_callback(asio::ssl::host_name_verification(url->host));
        x->request = {http::verb::get, url->target, 11};
        x->request.set(http::field::host, url->host);
        x->request.set(http::field::user_agent, "EO Verity/" + facts.version);
        x->request.set(http::field::connection, "close");
        const auto fail = [this](const char* step, const boost::system::error_code& ec) {
            say(std::string("check-in failed (") + step + "): " + ec.message());
            finish(true, {}, 0);
        };
        // EOSERV gives a request 30 s [code: EOSERV src/sln.cpp RequestThread]; real seconds, also in the tests
        const auto timeout = std::chrono::seconds(30);
        x->resolver.async_resolve(
            url->host, url->port,
            [this, x, fail, timeout](const boost::system::error_code& ec, const tcp::resolver::results_type& at) {
                if (ec) {
                    fail("resolve", ec);
                    return;
                }
                beast::get_lowest_layer(x->stream).expires_after(timeout);
                beast::get_lowest_layer(x->stream).async_connect(
                    at, [this, x, fail](const boost::system::error_code& connectEc, const tcp::endpoint&) {
                        if (connectEc) {
                            fail("connect", connectEc);
                            return;
                        }
                        x->stream.async_handshake(
                            asio::ssl::stream_base::client, [this, x, fail](const boost::system::error_code& tlsEc) {
                                if (tlsEc) {
                                    fail("TLS", tlsEc);
                                    return;
                                }
                                http::async_write(
                                    x->stream, x->request,
                                    [this, x, fail](const boost::system::error_code& sendEc, std::size_t) {
                                        if (sendEc) {
                                            fail("send", sendEc);
                                            return;
                                        }
                                        http::async_read(
                                            x->stream, x->buffer, x->response,
                                            [this, x, fail](const boost::system::error_code& replyEc, std::size_t) {
                                                if (replyEc) {
                                                    fail("reply", replyEc);
                                                    return;
                                                }
                                                const int status = static_cast<int>(x->response.result_int());
                                                finish(false, x->response.body(), status);
                                                // the TLS close is a courtesy; its result changes nothing
                                                x->stream.async_shutdown([x](const boost::system::error_code&) {});
                                            });
                                    });
                            });
                    });
            });
#else
        static_cast<void>(url);
        say("check-in failed: this build has no TLS");
        finish(true, {}, 0);
#endif
    }
};

CheckIn::CheckIn(Settings settings, Facts facts, Log log, std::chrono::milliseconds second)
    : impl_(std::make_unique<Impl>())
{
    impl_->settings = std::move(settings);
    impl_->facts = std::move(facts);
    impl_->log = std::move(log);
    impl_->second = second;
    impl_->setUpTls();
    Impl* impl = impl_.get();
    asio::post(impl->io, [impl] { impl->request(); });
    impl_->thread = std::thread([impl] {
        for (;;) {
            try {
                impl->io.run();
                return;
            } catch (const std::exception& e) {
                impl->say(std::string("check-in error: ") + e.what());
                impl->schedule(kMinPeriodS);
            }
        }
    });
}

CheckIn::~CheckIn()
{
    stop();
}

void CheckIn::stop()
{
    if (!impl_ || !impl_->thread.joinable()) {
        return;
    }
    impl_->io.stop();
    impl_->thread.join();
}

std::unique_ptr<CheckIn> Start(const Settings& settings, const Facts& facts, CheckIn::Log log,
                               std::chrono::milliseconds second)
{
    if (!settings.enabled) {
        return nullptr;
    }
    return std::make_unique<CheckIn>(settings, facts, std::move(log), second);
}

} // namespace verity::sln
