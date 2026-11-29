// Seamless reconnect, the client half (platform/include/verity/net/Resume.h; docs/server/PROTOCOL-EXT.md).
#include <verity/net/Resume.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

using verity::net::Transport;
using verity::net::TransportEvent;
namespace resume = verity::net::resume;

namespace {

// A connection the test scripts: what the client sent, and the events it will report on the next Poll.
struct Script {
    std::vector<std::string> sent_text;
    std::vector<std::string> sent_bytes;
    std::vector<TransportEvent> next;
    int connects = 0;
    int closes = 0;
    bool connected = false;
};

class FakeTransport final : public Transport {
public:
    explicit FakeTransport(std::shared_ptr<Script> script) : script_(std::move(script)) {}
    bool Connect(const std::string&, int) override
    {
        ++script_->connects;
        return true;
    }
    void Close() override
    {
        ++script_->closes;
        script_->connected = false;
    }
    int Send(const std::string& bytes) override
    {
        script_->sent_bytes.push_back(bytes);
        return static_cast<int>(bytes.size());
    }
    int SendText(const std::string& line) override
    {
        script_->sent_text.push_back(line);
        return static_cast<int>(line.size());
    }
    std::vector<TransportEvent> Poll() override
    {
        std::vector<TransportEvent> events;
        events.swap(script_->next);
        for (const TransportEvent& event : events)
            if (event.type == TransportEvent::Type::kConnected)
                script_->connected = true;
        return events;
    }
    bool Connected() const override { return script_->connected; }

private:
    std::shared_ptr<Script> script_;
};

TransportEvent Text(const std::string& line)
{
    TransportEvent event{TransportEvent::Type::kText};
    event.bytes = line;
    return event;
}

TransportEvent Connected()
{
    return TransportEvent{TransportEvent::Type::kConnected};
}

TransportEvent Refused()
{
    TransportEvent event{TransportEvent::Type::kError};
    event.during_connect = true;
    event.error_code = verity::net::kWsaConnectionRefused;
    return event;
}

resume::Grant AGrant()
{
    return resume::Grant{"verity-0.0.28-r1", "tok_EN-123", 30};
}

resume::Loaded SomeLoaded()
{
    resume::Loaded loaded;
    loaded.item = {101, 202, 303};
    loaded.npc = {11, 22, 33};
    loaded.spell = {1, 2, 3};
    loaded.klass = {4, 5, 6};
    loaded.map_id = 5;
    loaded.map_checksum_high = 1234;
    loaded.map_checksum_low = 567;
    loaded.map_file_size = 8910;
    return loaded;
}

// A resumer whose every attempt is a new FakeTransport sharing one script per attempt.
struct Harness {
    std::vector<std::shared_ptr<Script>> attempts;
    std::unique_ptr<resume::Resumer> resumer;

    explicit Harness(resume::Grant grant = AGrant())
    {
        resumer = std::make_unique<resume::Resumer>(
            [this] {
                attempts.push_back(std::make_shared<Script>());
                return std::make_unique<FakeTransport>(attempts.back());
            },
            "127.0.0.1", 47001, "build-1", grant, SomeLoaded(), 1000);
    }
};

} // namespace

TEST_CASE("extension lines: verb, fields and bare words")
{
    const resume::Line line = resume::ParseLine("resume-result refused reason=content_changed extra");
    CHECK(line.verb == "resume-result");
    CHECK(line.fields.at("reason") == "content_changed");
    REQUIRE(line.words.size() == 2);
    CHECK(line.words[0] == "refused");
    CHECK(resume::ParseLine("").verb.empty());
}

TEST_CASE("hello and resume lines carry exactly the protocol's fields")
{
    CHECK(resume::HelloLine("abc") == "hello ext=1 client=abc");
    CHECK(resume::ResumeLine(AGrant(), SomeLoaded()) ==
          "resume token=tok_EN-123 compat=verity-0.0.28-r1 item=101,202,303 npc=11,22,33 spell=1,2,3 class=4,5,6 "
          "map=5,1234,567,8910");
}

TEST_CASE("the session keeps the compat id and the token the server gives, and forgets it on request")
{
    resume::Session& session = resume::Session::Instance();
    session.Forget();
    session.OnServerLine("hello ext=1 compat=verity-0.0.28-r1 resume=on window=30");
    CHECK_FALSE(session.HasToken());
    session.OnServerLine("token value=AbC_-123 window=45");
    CHECK(session.HasToken());
    CHECK(session.GetGrant().token == "AbC_-123");
    CHECK(session.GetGrant().compat == "verity-0.0.28-r1");
    CHECK(session.GetGrant().window_s == 45);
    session.OnServerLine("token value=Next window=99999");
    CHECK(session.GetGrant().token == "Next");
    CHECK(session.GetGrant().window_s == 3600);
    session.Forget();
    CHECK_FALSE(session.HasToken());
    // A server with resume off offers no token.
    session.OnServerLine("token value=X window=30");
    session.OnServerLine("hello ext=1 compat=c resume=off window=30");
    CHECK_FALSE(session.HasToken());
}

TEST_CASE("a close on purpose sends logout and forgets the token; without a token or a connection it sends nothing")
{
    resume::Session& session = resume::Session::Instance();
    auto script = std::make_shared<Script>();
    FakeTransport connection(script);
    script->next.push_back(Connected());
    connection.Poll();
    session.OnServerLine("hello ext=1 compat=verity-0.0.28-r1 resume=on window=30");
    session.OnServerLine("token value=AbC_-123 window=30");
    REQUIRE(session.HasToken());
    session.EndOnPurpose(connection);
    CHECK(script->sent_text == std::vector<std::string>{"logout"});
    CHECK_FALSE(session.HasToken());
    CHECK(script->closes == 0); // the caller closes after
    // No token (before the game, or after a logout already): nothing.
    session.EndOnPurpose(connection);
    CHECK(script->sent_text.size() == 1);
    // A connection that is no longer open (the server or the network closed it): nothing, and the token is kept.
    session.OnServerLine("token value=Kept window=30");
    connection.Close();
    session.EndOnPurpose(connection);
    CHECK(script->sent_text.size() == 1);
    CHECK(session.GetGrant().token == "Kept");
    session.Forget();
}

TEST_CASE("a resume waits 0.25 s, sends hello then resume, and is ready on ok")
{
    Harness harness;
    CHECK(harness.resumer->Poll(1000) == resume::Resumer::State::kTrying);
    CHECK(harness.attempts.empty());
    CHECK(harness.resumer->Poll(1249) == resume::Resumer::State::kTrying);
    CHECK(harness.attempts.empty());
    CHECK(harness.resumer->Poll(1500) == resume::Resumer::State::kTrying);
    REQUIRE(harness.attempts.size() == 1);
    Script& attempt = *harness.attempts[0];
    CHECK(attempt.connects == 1);
    attempt.next.push_back(Connected());
    CHECK(harness.resumer->Poll(1510) == resume::Resumer::State::kTrying);
    REQUIRE(attempt.sent_text.size() == 2);
    CHECK(attempt.sent_text[0] == "hello ext=1 client=build-1");
    CHECK(attempt.sent_text[1].rfind("resume token=tok_EN-123 ", 0) == 0);
    CHECK(attempt.sent_bytes.empty()); // nothing binary before the result
    attempt.next.push_back(Text("hello ext=1 compat=verity-0.0.28-r1 resume=on window=30"));
    attempt.next.push_back(Text("resume-result ok account=tester character=7"));
    CHECK(harness.resumer->Poll(1520) == resume::Resumer::State::kReady);
    CHECK(harness.resumer->Account() == "tester");
    CHECK(harness.resumer->Character() == 7);
    const std::unique_ptr<Transport> connection = harness.resumer->TakeConnection();
    REQUIRE(connection);
    CHECK(connection->Connected());
    CHECK(attempt.closes == 0);
}

TEST_CASE("while the server is down an attempt goes every 0.25 s for 10 s, then every 1 s, until the window ends")
{
    Harness harness;
    std::vector<std::uint64_t> attempt_times;
    for (std::uint64_t now = 1000; now <= 40000; now += 10) {
        const std::size_t before = harness.attempts.size();
        const auto state = harness.resumer->Poll(now);
        if (harness.attempts.size() > before) {
            attempt_times.push_back(now);
            harness.attempts.back()->next.push_back(Refused());
        }
        if (state == resume::Resumer::State::kFailed)
            break;
    }
    CHECK(harness.resumer->GetState() == resume::Resumer::State::kFailed);
    CHECK(harness.resumer->Reason() == "timeout");
    REQUIRE(attempt_times.size() >= 40);
    // Each refusal is seen on the poll after its attempt (10 ms later); the next attempt follows the wait: 0.25 s
    // while the refusal came less than 10 s after the connection was lost, 1 s after that.
    CHECK(attempt_times[0] == 1250);
    for (std::size_t i = 1; i < attempt_times.size(); ++i) {
        const std::uint64_t refused = attempt_times[i - 1] + 10;
        CHECK(attempt_times[i] == refused + (refused - 1000 < 10000 ? 250 : 1000));
    }
    CHECK(attempt_times.back() < 31000);
    for (const auto& attempt : harness.attempts)
        CHECK(attempt->closes == 1);
}

TEST_CASE("a resume that is refused for good fails with the server's reason; in_use is tried again")
{
    for (const std::string reason : {"invalid", "expired", "compat", "content_changed", "disabled", "bad_message"}) {
        Harness harness;
        harness.resumer->Poll(1500);
        harness.attempts[0]->next = {Connected(), Text("resume-result refused reason=" + reason)};
        CHECK(harness.resumer->Poll(1510) == resume::Resumer::State::kFailed);
        CHECK(harness.resumer->Reason() == reason);
        CHECK(harness.attempts[0]->closes == 1);
    }
    Harness harness;
    harness.resumer->Poll(1500);
    harness.attempts[0]->next = {Connected(), Text("resume-result refused reason=in_use")};
    CHECK(harness.resumer->Poll(1510) == resume::Resumer::State::kTrying);
    harness.resumer->Poll(1759);
    CHECK(harness.attempts.size() == 1);
    harness.resumer->Poll(1760);
    REQUIRE(harness.attempts.size() == 2);
    harness.attempts[1]->next = {Connected(), Text("resume-result ok account=a character=1")};
    CHECK(harness.resumer->Poll(2520) == resume::Resumer::State::kReady);
}
