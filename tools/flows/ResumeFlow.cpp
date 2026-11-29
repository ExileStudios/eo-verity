#include "ResumeFlow.h"

#include "AccountFlow.h"
#include "EoClient.h"
#include "Flow.h"
#include "Play.h"
#include "Server.h"
#include "Sqlite.h"
#include "Walk.h"

#include "verity/tools/Text.h"

#include <cstdio>
#include <exception>
#include <map>
#include <optional>

namespace verity::flows::resume {

namespace fs = std::filesystem;
using play::Player;

namespace {

constexpr Seconds kWindow{30.0}; // [network] resume_window_s, the default
constexpr int kRestarting = 4001;

std::string CodeText(const std::optional<int>& code)
{
    return code ? std::to_string(*code) : std::string("none");
}

bool StartsWith(std::string_view text, std::string_view start)
{
    return text.rfind(start, 0) == 0;
}

bool EndsWith(std::string_view text, std::string_view end)
{
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

bool Has(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

std::string Joined(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& line : lines) {
        out += (out.empty() ? "" : " | ") + line;
    }
    return out;
}

// A resume while the server shuts down, on a new connection or on `opened` (connected before the shutdown): what the
// client got. Anything but a `resume-result ok` line is a refusal.
std::string ResumeWhileSaving(int ws, const Player& p, Session* opened = nullptr)
{
    std::optional<Session> own;
    try {
        Session* s = opened;
        if (s == nullptr) {
            own.emplace(play::Connect(ws));
            s = &*own;
        }
        s->SendText("resume token=" + p.token + " compat=" + std::string(play::kCompat) + p.content);
        std::string result = s->RecvText(Seconds(5));
        s->Close();
        return result;
    } catch (const ConnectionError&) {
        return "no resume (ConnectionError)";
    } catch (const TimeoutError&) {
        return "no resume (TimeoutError)";
    } catch (const FlowError&) {
        return "no resume (no hello)";
    }
}

std::vector<Row> Position(const fs::path& db, long long character)
{
    Database con(db, Database::Mode::ReadOnly);
    return con.Rows("SELECT nav_map, nav_x, nav_y FROM endl_characters WHERE ident = ?", {Value(character)});
}

void SetBanned(const fs::path& db, const std::string& account, int banned)
{
    walk::SetAccount(db, account, {{"banned", Value(static_cast<long long>(banned))}});
}

class Flow {
public:
    Flow(fs::path exe, fs::path dbtool, fs::path root)
        : exe_(std::move(exe)), dbtool_(std::move(dbtool)), root_(std::move(root))
    {
    }
    void Run();
    const Checks& checks() const { return check_; }

private:
    void RunIn();

    fs::path exe_;
    fs::path dbtool_;
    fs::path root_;
    Checks check_;
};

void Flow::RunIn()
{
    const std::string dbName = "resume_flow.sqlite";
    const fs::path db = root_ / "data" / dbName;
    Remove(db);
    Dbtool(dbtool_, {"init", Utf8(db)});
    account::Started started = play::Start(exe_, root_, dbName);
    int ws = started.ws;
    const int tcp = started.tcp;
    Finally(
        [&] {
            try {
                Player alice = play::MakePlayer(ws, "ralice");
                check_(alice.token.size() == 43, "entering the game gives a 43-character token");

                // 1. a dropped connection resumes, and the token rotates
                play::Drop(alice);
                const std::string old = alice.token;
                play::Resumed r = play::ResumeAndLogin(ws, alice);
                check_(r.result == "resume-result ok account=ralice character=" + std::to_string(alice.character),
                       "resume after a drop: " + r.result);
                check_(r.code == LOGIN_OK, "the resumed LOGIN with an empty password is accepted: " + CodeText(r.code));
                check_(alice.token != old, "the resumed connection gets a new token");
                {
                    auto [s, result] = play::Resume(ws, old, alice.content);
                    check_(result == "resume-result refused reason=invalid", "the old token is refused: " + result);
                    s.Close();
                }

                // 2. an empty password without a valid grant fails as the original's
                Player bob = play::MakePlayer(ws, "rbob");
                {
                    Session s = play::Connect(ws, false);
                    s.Init();
                    check_(play::LoginCode(s, "ralice", "") == LOGIN_WRONG_PASSWORD,
                           "an empty password without a resume is refused");
                    s.Close();
                }
                play::Drop(bob);
                {
                    auto [s, result] = play::Resume(ws, bob.token, bob.content);
                    check_(StartsWith(result, "resume-result ok"), "bob resumes: " + result);
                    s.Init();
                    check_(play::LoginCode(s, "ralice", "") == LOGIN_WRONG_PASSWORD,
                           "an empty password for another account than the token's is refused");
                    check_(play::LoginCode(s, "rbob", "") == LOGIN_WRONG_PASSWORD,
                           "the grant is used up by the first LOGIN");
                    s.Close();
                }
                Sleep(Seconds(1.0));

                // 3. a resume while the character is still online gets the original's LoggedIn
                r = play::ResumeAndLogin(ws, alice);
                check_(StartsWith(r.result, "resume-result ok"), "a live token is accepted: " + r.result);
                check_(r.code == account::LOGIN_LOGGED_IN,
                       "the account is online: the original's LoggedIn: " + CodeText(r.code));

                // 4. a ban during the window
                play::Drop(alice);
                SetBanned(db, "ralice", 1);
                r = play::ResumeAndLogin(ws, alice);
                check_(StartsWith(r.result, "resume-result ok") && r.code == play::LOGIN_BANNED,
                       "a ban during the window: the original's Banned (" + r.result + ", " + CodeText(r.code) + ")");
                SetBanned(db, "ralice", 0);
                Sleep(Seconds(1.0));

                // 5. a planned restart under load
                r = play::ResumeAndLogin(ws, alice);
                check_(r.code == LOGIN_OK, "alice is back in the game: " + CodeText(r.code));
                r = play::ResumeAndLogin(ws, bob);
                check_(r.code == LOGIN_OK, "bob is back in the game: " + CodeText(r.code));
                Player carol = play::MakePlayer(ws, "rcarol");
                Player dave = play::MakePlayer(ws, "rdave");
                const std::vector<Player*> players{&alice, &bob, &carol, &dave};
                std::vector<Session> idle;
                for (int i = 0; i < 2; ++i) {
                    Session t = Session::Tcp("127.0.0.1", tcp);
                    t.Init();
                    idle.push_back(std::move(t));
                }
                Player eve = play::MakePlayer(ws, "reve");
                play::Drop(eve); // her token has its window: she resumes during the save, and again on the next process
                Session waiting = play::Connect(ws); // connected before the restart, resumes during it
                const std::string reply = started.server->Command("restart");
                check_(StartsWith(reply, "restarting:"), "console restart: " + reply);
                for (const std::string& result : {ResumeWhileSaving(ws, eve), ResumeWhileSaving(ws, eve, &waiting)}) {
                    check_(
                        !StartsWith(result, "resume-result ok") &&
                            (StartsWith(result, "no resume") || result == "resume-result refused reason=shutting_down"),
                        "a resume while the server saves is refused or cannot connect: " + result);
                }
                for (Player* p : players) {
                    p->session.WaitClosed(Seconds(30));
                    check_(p->session.closeCode == kRestarting && p->session.closeReason == "restarting",
                           p->name + ": closed with " + CodeText(p->session.closeCode) + " '" + p->session.closeReason +
                               "'");
                }
                const int code = started.server->Finish().first;
                check_(code == 75, "restart exits with 75: " + std::to_string(code));
                for (Session& t : idle) {
                    t.WaitClosed(Seconds(5));
                    check_(!t.closeCode, "a TCP client sees a plain close");
                }
                std::map<long long, std::vector<Row>> saved;
                for (const Player* p : players) {
                    saved[p->character] = Position(db, p->character);
                }
                started = play::Start(exe_, root_, dbName);
                ws = started.ws;
                for (Player* p : players) {
                    r = play::ResumeAndLogin(ws, *p, true);
                    check_(StartsWith(r.result, "resume-result ok") && r.code == LOGIN_OK,
                           p->name + " resumes after the restart (" + r.result + ", " + CodeText(r.code) + ")");
                    check_(Position(db, p->character) == saved[p->character], p->name + " is where the shutdown saved");
                }
                r = play::ResumeAndLogin(ws, eve, true);
                check_(StartsWith(r.result, "resume-result ok") && r.code == LOGIN_OK,
                       "the resume refused during the save succeeds on the new process (" + r.result + ", " +
                           CodeText(r.code) + ")");

                // 6. a deliberate exit and a drop, on the new process, in the activity log: `logout` then the close
                // releases the token, and the log has a plain logout; a close without it is held for resume, and the
                // window's end, unresumed, is the logout
                Player quitter = play::MakePlayer(ws, "rquit");
                quitter.session.SendText("logout");
                quitter.session.Close();
                Player dropper = play::MakePlayer(ws, "rdrop");
                play::Drop(dropper);
                Sleep(Seconds(1.0));
                started.server->Drain();
                const std::vector<std::string> log = started.server->log();
                std::vector<std::string> quitLines;
                std::vector<std::string> dropLines;
                for (const std::string& x : log) {
                    if (Has(x, "account=rquit ") || EndsWith(x, "account=rquit")) {
                        quitLines.push_back(x);
                    }
                    if (Has(x, "account=rdrop ")) {
                        dropLines.push_back(x);
                    }
                }
                bool loggedOut = false;
                bool closed = false;
                for (const std::string& x : quitLines) {
                    loggedOut = loggedOut || (Has(x, " logout #") && Has(x, "character=rquitc"));
                    closed = closed ||
                             (Has(x, " disconnect #") && Has(x, "closed by the client") && !Has(x, "held for resume"));
                }
                check_(loggedOut && closed, "activity log: a WebSocket logout is a logout: " + Joined(quitLines));
                {
                    auto [s, result] = play::Resume(ws, quitter.token, quitter.content);
                    check_(result == "resume-result refused reason=invalid", "the logged-out token is gone: " + result);
                    s.Close();
                }
                bool dropLogout = false;
                bool held = false;
                for (const std::string& x : dropLines) {
                    dropLogout = dropLogout || Has(x, " logout #");
                    held = held || (Has(x, " disconnect #") && EndsWith(x, ", held for resume"));
                }
                check_(!dropLogout && held, "activity log: a drop is held for resume, no logout: " + Joined(dropLines));
                Sleep(kWindow + Seconds(2.0));
                started.server->Drain();
                std::vector<std::string> expired;
                for (const std::string& x : started.server->log()) {
                    if (Has(x, " logout #") && Has(x, "account=rdrop ")) {
                        expired.push_back(x);
                    }
                }
                check_(expired.size() == 1 && EndsWith(expired[0], ", resume window expired"),
                       "activity log: the window's end is the drop's logout: " + Joined(expired));
            } catch (...) {
                started.server->Drain();
                const auto& log = started.server->log();
                std::string last = "server log (last lines):";
                for (std::size_t i = log.size() > 25 ? log.size() - 25 : 0; i < log.size(); ++i) {
                    last += "\n  " + log[i];
                }
                Checks::Line(last);
                throw;
            }
        },
        [&] {
            started.server->Stop();
            Remove(db);
        });
}

void Flow::Run()
{
    // On a copy of the server folder whose server.ini allows enough connections from one address (MaxClones): the
    // load step has six at once from 127.0.0.1, and the original refuses more than MaxClones.
    const fs::path tmp = TemporaryFolder("verity_resume_");
    const fs::path given = root_;
    Finally(
        [&] {
            const fs::path root = tmp / "root";
            CopyFolder(given, root, [](const std::string& name) {
                return name == "logs" || EndsWith(name, ".sqlite") || Has(name, ".sqlite-");
            });
            fs::create_directories(root / "logs");
            fs::create_directories(root / "data");
            const fs::path ini = root / "config" / "server.ini";
            const std::string text = tools::ReadFile(ini);
            std::string out;
            for (std::size_t at = 0; at < text.size();) {
                const std::size_t end = text.find('\n', at);
                const std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
                std::size_t key = 9;
                const bool maxClones = tools::Lower(line.substr(0, 9)) == "maxclones";
                while (maxClones && key < line.size() && (line[key] == ' ' || line[key] == '\t' || line[key] == '\r')) {
                    ++key;
                }
                out += maxClones && key < line.size() && line[key] == '=' ? std::string("MaxClones = 20") : line;
                if (end != std::string::npos) {
                    out += "\n";
                }
                at = end == std::string::npos ? text.size() : end + 1;
            }
            tools::WriteFile(ini, out);
            root_ = root;
            RunIn();
        },
        [&] {
            root_ = given;
            Remove(tmp);
        });
}

} // namespace

int ResumeFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow resume --exe EXE --dbtool DBTOOL --root ROOT");
        return 0;
    }
    Flow flow(a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root"));
    flow.Run();
    const std::size_t failed = flow.checks().failures().size();
    Checks::Line("resume flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

} // namespace verity::flows::resume
