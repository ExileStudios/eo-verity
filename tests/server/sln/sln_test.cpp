// The SLN check-in (src/sln/Sln.h, ADAPTATIONS.md A-SLN): the request's parameters, the reply codes, the period, the
// [sln] settings; and the whole service against a local fake SLN over https, with one second of the protocol made one
// millisecond. Nothing here reaches the real SLN.
#include "app/Settings.h"
#include "sln/Sln.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(VERITY_WITH_TLS)
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl/context.hpp>
#include <boost/asio/ssl/stream.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/http/read.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/write.hpp>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#endif

namespace {

using verity::sln::Facts;
using verity::sln::Reply;
using verity::sln::Settings;

Settings listed()
{
    Settings s;
    s.enabled = true;
    s.host = "verity-server.example.org";
    s.port = 8078;
    s.name = "EO Verity";
    s.site = "https://example.org/eo-verity";
    s.clientUrl = "https://play.example.org/";
    s.zone = "Test";
    s.discord = "https://discord.gg/abc";
    return s;
}

Facts facts()
{
    Facts f = verity::sln::ClientFacts(false, true);
    f.version = "1.3.1";
    f.port = 9000;
    return f;
}

TEST(SlnCheckIn, UrlCarriesEveryParameter)
{
    EXPECT_EQ(verity::sln::CheckInUrl(listed(), facts(), 3600),
              "https://apollo-games.com/SLN/sln.php/check?software=EO%20Verity&v=1.3.1&retry=600"
              "&host=verity-server.example.org&port=8078&name=EO%20Verity&url=https%3A%2F%2Fexample.org%2Feo-verity"
              "&zone=Test&clientmajorversion=0&clientminorversion=3&clienturl=https%3A%2F%2Fplay.example.org%2F"
              "&uptime=3600&discord=https%3A%2F%2Fdiscord.gg%2Fabc");
}

TEST(SlnCheckIn, EmptySettingsAreLeftOut)
{
    Settings s;
    s.uptime = false;
    Facts f = verity::sln::ClientFacts(true, false);
    f.version = "1.3.1";
    f.port = 8078;
    EXPECT_EQ(verity::sln::CheckInUrl(s, f, 5),
              "https://apollo-games.com/SLN/sln.php/check?software=EO%20Verity&v=1.3.1&retry=600&port=8078"
              "&name=Untitled%20Server&clientmajorversion=0&clientminorversion=0");
}

TEST(SlnCheckIn, ClientVersionAsReoserv)
{
    // REOSERV splits its max_version at the dots: 0.3.29 gives 0 and 3, 0.0.28 gives 0 and 0
    EXPECT_EQ(verity::sln::ClientFacts(true, false).clientMinorVersion, "0");
    EXPECT_EQ(verity::sln::ClientFacts(true, true).clientMinorVersion, "3");
    EXPECT_EQ(verity::sln::ClientFacts(false, true).clientMajorVersion, "0");
}

TEST(SlnCheckIn, ParsesTheUrl)
{
    const auto u = verity::sln::ParseHttpsUrl("https://apollo-games.com/SLN/sln.php/check?x=1");
    ASSERT_TRUE(u);
    EXPECT_EQ(u->host, "apollo-games.com");
    EXPECT_EQ(u->port, "443");
    EXPECT_EQ(u->target, "/SLN/sln.php/check?x=1");
    const auto p = verity::sln::ParseHttpsUrl("https://127.0.0.1:4433/a/");
    ASSERT_TRUE(p);
    EXPECT_EQ(p->port, "4433");
    EXPECT_FALSE(verity::sln::ParseHttpsUrl("http://www.apollo-games.com/SLN/sln.php/"));
    EXPECT_FALSE(verity::sln::ParseHttpsUrl("https://host:99999/"));
}

TEST(SlnCheckIn, ReplyCodes)
{
    const Reply r = verity::sln::ParseReply("104\tPeriod\t300\r\n"
                                            "200\tOK\r\n"
                                            "300\tChanged\tname\tEO Verity\tThe name was changed\r\n"
                                            "301\tWarn\tA warning\r\n"
                                            "402\tBad\tUnknown zone\r\n"
                                            "500\tServer\tHost does not resolve to your IP\r\n"
                                            "\r\n");
    ASSERT_TRUE(r.period);
    EXPECT_EQ(*r.period, 300);
    ASSERT_TRUE(r.name);
    EXPECT_EQ(*r.name, "EO Verity");
    EXPECT_FALSE(r.retry);
    ASSERT_EQ(r.lines.size(), 6U);
    EXPECT_EQ(r.lines[0].first, Reply::Level::Info);
    EXPECT_EQ(r.lines[2].first, Reply::Level::Warning);
    EXPECT_NE(r.lines[2].second.find("The name was changed"), std::string::npos);
    EXPECT_EQ(r.lines[4].first, Reply::Level::Error);
    EXPECT_NE(r.lines[4].second.find("Unknown zone"), std::string::npos);
    EXPECT_NE(r.lines[5].second.find("(500) SLN error: Host does not resolve"), std::string::npos);

    const Reply retry = verity::sln::ParseReply("300\tChanged\tretry\t120\tPeriod out of range\n");
    ASSERT_TRUE(retry.retry);
    EXPECT_EQ(*retry.retry, 120);
    const Reply site = verity::sln::ParseReply("401\tBad\turl\tThat is a client download\n");
    ASSERT_TRUE(site.site);
    EXPECT_EQ(*site.site, "");
    const Reply junk = verity::sln::ParseReply("<html>not the SLN</html>");
    ASSERT_EQ(junk.lines.size(), 1U);
    EXPECT_EQ(junk.lines[0].first, Reply::Level::Warning);
}

TEST(SlnCheckIn, PeriodIsKeptInEoservsRange)
{
    EXPECT_EQ(verity::sln::NextPeriod(600, false), 600);
    EXPECT_EQ(verity::sln::NextPeriod(5, false), 45);
    EXPECT_EQ(verity::sln::NextPeriod(5000, false), 900);
    EXPECT_EQ(verity::sln::NextPeriod(600, true), 45);
}

TEST(SlnCheckIn, BotAccounts)
{
    const verity::sln::BotAccounts bots("vb[0-9]+");
    EXPECT_TRUE(bots.matches("vb1"));
    EXPECT_TRUE(bots.matches("VB0042"));
    EXPECT_FALSE(bots.matches("vbob"));
    EXPECT_FALSE(bots.matches("vb12x"));
    EXPECT_FALSE(bots.matches("avb12"));
    EXPECT_FALSE(bots.matches(""));
    EXPECT_TRUE(verity::sln::BotAccounts().empty());
    EXPECT_FALSE(verity::sln::BotAccounts().matches("vb1"));
    EXPECT_THROW(verity::sln::BotAccounts("vb[0-9"), std::runtime_error);
}

std::filesystem::path writeIni(const std::string& name, const std::string& text)
{
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path) << text;
    return path;
}

TEST(SlnSettings, OffByDefault)
{
    const auto s = verity::app::LoadSettings("no-such-file.ini", {});
    EXPECT_FALSE(s.sln.enabled);
    EXPECT_EQ(s.sln.url, "https://apollo-games.com/SLN/sln.php/");
    EXPECT_EQ(s.sln.periodS, 600);
    EXPECT_TRUE(s.sln.botAccounts.empty());
}

TEST(SlnSettings, ReadsTheSection)
{
    const auto path = writeIni("verity_sln_settings.ini", "[sln]\n"
                                                          "enabled = on\n"
                                                          "host = verity-server.example.org\n"
                                                          "port = 8078\n"
                                                          "name = EO Verity\n"
                                                          "site = https://example.org/\n"
                                                          "clienturl = https://play.example.org/\n"
                                                          "zone = Test\n"
                                                          "period = 300\n"
                                                          "uptime = off\n"
                                                          "youtube = https://youtube.com/x\n"
                                                          "bot_accounts = vb[0-9]+\n");
    const auto s = verity::app::LoadSettings(path.string(), {});
    std::filesystem::remove(path);
    EXPECT_TRUE(s.sln.enabled);
    EXPECT_EQ(s.sln.host, "verity-server.example.org");
    EXPECT_EQ(s.sln.port.value_or(0), 8078);
    EXPECT_EQ(s.sln.name, "EO Verity");
    EXPECT_EQ(s.sln.zone, "Test");
    EXPECT_EQ(s.sln.periodS, 300);
    EXPECT_FALSE(s.sln.uptime);
    EXPECT_EQ(s.sln.youtube, "https://youtube.com/x");
    EXPECT_EQ(s.sln.botAccounts, "vb[0-9]+");
}

TEST(SlnSettings, RefusesWhatCannotWork)
{
    const auto bad = [](const std::string& line) {
        const auto path = writeIni("verity_sln_bad.ini", "[sln]\n" + line + "\n");
        bool threw = false;
        try {
            static_cast<void>(verity::app::LoadSettings(path.string(), {}));
        } catch (const std::runtime_error&) {
            threw = true;
        }
        std::filesystem::remove(path);
        return threw;
    };
    EXPECT_TRUE(bad("period = 10"));
    EXPECT_TRUE(bad("period = 1000"));
    EXPECT_TRUE(bad("bot_accounts = vb[0-9"));
    EXPECT_TRUE(bad("port = 70000"));
    EXPECT_TRUE(bad("colour = red"));
    Settings s;
    s.enabled = true;
    s.url = "http://www.apollo-games.com/SLN/sln.php/";
    EXPECT_THROW(verity::sln::Validate(s), std::runtime_error);
    s.url = verity::sln::kDefaultUrl;
    s.name.clear();
    EXPECT_THROW(verity::sln::Validate(s), std::runtime_error);
}

#if defined(VERITY_WITH_TLS)

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = boost::beast::http;
using tcp = asio::ip::tcp;

// A throwaway self-signed certificate for 127.0.0.1 (its subject alternative name too, which the check-in verifies).
struct TestCertificate {
    std::filesystem::path cert;
    std::filesystem::path key;

    TestCertificate()
    {
        const auto dir = std::filesystem::temp_directory_path();
        const std::string tag = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        cert = dir / ("verity_sln_cert_" + tag + ".pem");
        key = dir / ("verity_sln_key_" + tag + ".pem");
        EVP_PKEY* pkey = EVP_EC_gen("P-256");
        X509* x = X509_new();
        X509_set_version(x, 2);
        ASN1_INTEGER_set(X509_get_serialNumber(x), 1);
        X509_gmtime_adj(X509_getm_notBefore(x), -60);
        X509_gmtime_adj(X509_getm_notAfter(x), 3600);
        X509_set_pubkey(x, pkey);
        X509_NAME* name = X509_get_subject_name(x);
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("127.0.0.1"), -1,
                                   -1, 0);
        X509_set_issuer_name(x, name);
        X509_EXTENSION* san = X509V3_EXT_conf_nid(nullptr, nullptr, NID_subject_alt_name, "IP:127.0.0.1");
        X509_add_ext(x, san, -1);
        X509_EXTENSION_free(san);
        X509_sign(x, pkey, EVP_sha256());
        BIO* c = BIO_new_file(cert.string().c_str(), "w");
        PEM_write_bio_X509(c, x);
        BIO_free(c);
        BIO* k = BIO_new_file(key.string().c_str(), "w");
        PEM_write_bio_PrivateKey(k, pkey, nullptr, nullptr, 0, nullptr, nullptr);
        BIO_free(k);
        X509_free(x);
        EVP_PKEY_free(pkey);
    }
    TestCertificate(const TestCertificate&) = delete;
    TestCertificate& operator=(const TestCertificate&) = delete;
    TestCertificate(TestCertificate&&) = delete;
    TestCertificate& operator=(TestCertificate&&) = delete;
    ~TestCertificate()
    {
        std::error_code ec;
        std::filesystem::remove(cert, ec);
        std::filesystem::remove(key, ec);
    }
};

// The fake SLN: https on 127.0.0.1, one request per connection, the scripted replies in turn (then "200 OK").
class FakeSln {
public:
    struct Answer {
        int status = 200;
        std::string body;
    };
    struct Seen {
        std::string target;
        std::string userAgent;
    };

    FakeSln(const TestCertificate& certificate, std::vector<Answer> answers) : answers_(std::move(answers))
    {
        tls_.use_certificate_chain_file(certificate.cert.string());
        tls_.use_private_key_file(certificate.key.string(), asio::ssl::context::pem);
        acceptor_.open(tcp::v4());
        acceptor_.bind({asio::ip::make_address("127.0.0.1"), 0});
        acceptor_.listen();
        port_ = acceptor_.local_endpoint().port();
        thread_ = std::thread([this] { serve(); });
    }
    FakeSln(const FakeSln&) = delete;
    FakeSln& operator=(const FakeSln&) = delete;
    FakeSln(FakeSln&&) = delete;
    FakeSln& operator=(FakeSln&&) = delete;
    ~FakeSln()
    {
        stopping_ = true;
        // a connection of its own wakes the blocking accept, which then sees stopping_
        asio::io_context wake;
        tcp::socket knock(wake);
        boost::system::error_code ec;
        knock.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(port_)}, ec);
        knock.close(ec);
        thread_.join();
    }

    std::string url() const { return "https://127.0.0.1:" + std::to_string(port_) + "/SLN/sln.php/"; }

    // Waits up to 30 s for `count` requests; the requests seen.
    std::vector<Seen> waitFor(std::size_t count)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait_for(lock, std::chrono::seconds(30), [&] { return seen_.size() >= count; });
        return seen_;
    }
    int handshakes() const { return handshakes_; }

private:
    void serve()
    {
        while (!stopping_) {
            tcp::socket socket(io_);
            boost::system::error_code ec;
            acceptor_.accept(socket, ec);
            if (ec || stopping_) {
                return;
            }
            asio::ssl::stream<tcp::socket> stream(std::move(socket), tls_);
            stream.handshake(asio::ssl::stream_base::server, ec);
            if (ec) {
                continue;
            }
            ++handshakes_;
            beast::flat_buffer buffer;
            http::request<http::string_body> request;
            http::read(stream, buffer, request, ec);
            if (ec) {
                continue;
            }
            Answer answer;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (next_ < answers_.size()) {
                    answer = answers_[next_++];
                } else {
                    answer.body = "200\tOK\r\n";
                }
                seen_.push_back({std::string(request.target()), std::string(request[http::field::user_agent])});
            }
            changed_.notify_all();
            http::response<http::string_body> response{static_cast<http::status>(answer.status), 11};
            response.set(http::field::content_type, "text/plain");
            response.set(http::field::connection, "close");
            response.body() = answer.body;
            response.prepare_payload();
            http::write(stream, response, ec);
            stream.shutdown(ec);
        }
    }

    asio::io_context io_;
    asio::ssl::context tls_{asio::ssl::context::tls_server};
    tcp::acceptor acceptor_{io_};
    int port_ = 0;
    std::vector<Answer> answers_;
    std::size_t next_ = 0;
    std::vector<Seen> seen_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::atomic<bool> stopping_{false};
    std::atomic<int> handshakes_{0};
    std::thread thread_;
};

class Lines {
public:
    verity::sln::CheckIn::Log log()
    {
        return [this](const std::string& line) {
            std::lock_guard<std::mutex> lock(mutex_);
            lines_.push_back(line);
        };
    }
    bool has(const std::string& text) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& l : lines_) {
            if (l.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
    std::string all() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string text;
        for (const auto& l : lines_) {
            text += l + "\n";
        }
        return text;
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::string> lines_;
};

constexpr std::chrono::milliseconds kFastSecond{1};

TEST(SlnFake, ChecksInWithTheParametersAndFollowsTheReplies)
{
    const TestCertificate certificate;
    FakeSln fake(certificate, {
                                  {200, "104\tPeriod\t50\r\n200\tOK\r\n"},
                                  {200, "300\tChanged\tretry\t120\tThe period was changed\r\n"},
                                  {200, "300\tChanged\tname\tEO Verity Test\tThe name was changed\r\n"},
                                  {200, "401\tBad\turl\tYour url is a client download\r\n"},
                                  {200, "500\tServer\tHost does not resolve to your IP\r\n"},
                                  {503, "busy"},
                              });
    Settings s = listed();
    s.url = fake.url();
    s.caFile = certificate.cert.string();
    Lines lines;
    auto service = verity::sln::Start(s, facts(), lines.log(), kFastSecond);
    ASSERT_TRUE(service);
    const auto seen = fake.waitFor(7);
    service->stop();
    ASSERT_GE(seen.size(), 7U) << lines.all();

    const std::string first = seen[0].target;
    EXPECT_EQ(first.rfind("/SLN/sln.php/check?software=EO%20Verity&v=1.3.1&retry=600&host=verity-server.example.org"
                          "&port=8078&name=EO%20Verity&url=https%3A%2F%2Fexample.org%2Feo-verity&zone=Test"
                          "&clientmajorversion=0&clientminorversion=3&clienturl=https%3A%2F%2Fplay.example.org%2F"
                          "&uptime=",
                          0),
              0U)
        << first;
    EXPECT_NE(first.find("&discord=https%3A%2F%2Fdiscord.gg%2Fabc"), std::string::npos);
    EXPECT_EQ(seen[0].userAgent, "EO Verity/1.3.1");

    EXPECT_TRUE(lines.has("sln: (104) next check-in in 50 s")) << lines.all();
    EXPECT_TRUE(lines.has("sln: next check-in in 50 s")) << lines.all();
    // 300 retry: the period itself changes, and the next check-in says so
    EXPECT_TRUE(lines.has("The period was changed")) << lines.all();
    EXPECT_TRUE(lines.has("sln: next check-in in 120 s")) << lines.all();
    EXPECT_NE(seen[2].target.find("&retry=120&"), std::string::npos) << seen[2].target;
    // 300 name: the next check-in carries the SLN's name
    EXPECT_NE(seen[3].target.find("&name=EO%20Verity%20Test&"), std::string::npos) << seen[3].target;
    // 401 url: the site is left out from then on
    EXPECT_TRUE(lines.has("(401) configuration error: Your url is a client download")) << lines.all();
    EXPECT_EQ(seen[4].target.find("&url="), std::string::npos) << seen[4].target;
    // 5xx and a refused request are logged; a failed check-in tries again after 45 s
    EXPECT_TRUE(lines.has("(500) SLN error: Host does not resolve to your IP")) << lines.all();
    EXPECT_TRUE(lines.has("check-in failed: HTTP 503")) << lines.all();
    EXPECT_TRUE(lines.has("sln: next check-in in 45 s")) << lines.all();
}

TEST(SlnFake, AnUntrustedCertificateIsRefused)
{
    const TestCertificate certificate;
    FakeSln fake(certificate, {});
    Settings s = listed();
    s.url = fake.url(); // no ca_file: the system's roots do not trust the test's certificate
    Lines lines;
    auto service = verity::sln::Start(s, facts(), lines.log(), kFastSecond);
    ASSERT_TRUE(service);
    for (int i = 0; i < 1000 && !lines.has("check-in failed (TLS)"); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    service->stop();
    EXPECT_TRUE(lines.has("check-in failed (TLS)")) << lines.all();
    EXPECT_EQ(fake.handshakes(), 0);
}

TEST(SlnFake, TheDefaultSendsNothing)
{
    const TestCertificate certificate;
    FakeSln fake(certificate, {});
    Settings s; // [sln] as a 1.0-1.3.0 config has it: absent
    s.url = fake.url();
    s.caFile = certificate.cert.string();
    Lines lines;
    const auto service = verity::sln::Start(s, facts(), lines.log(), kFastSecond);
    EXPECT_FALSE(service);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(fake.handshakes(), 0);
    EXPECT_EQ(lines.all(), "");
}

TEST(SlnFake, StopsAtOnceWhileWaiting)
{
    const TestCertificate certificate;
    FakeSln fake(certificate, {});
    Settings s = listed();
    s.url = fake.url();
    s.caFile = certificate.cert.string();
    Lines lines;
    auto service = verity::sln::Start(s, facts(), lines.log()); // real seconds: the next check-in is 600 s away
    ASSERT_EQ(fake.waitFor(1).size(), 1U) << lines.all();
    const auto before = std::chrono::steady_clock::now();
    service.reset();
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds(2));
}

#endif

} // namespace
