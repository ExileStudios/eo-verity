// The Server Link Network check-in (ADAPTATIONS.md A-SLN; docs/server/CONFIG.md, [sln]): the community list of
// Endless Online servers at https://apollo-games.com/SLN/sln.php/. Off by default.
//
// The protocol is EOSERV's and REOSERV's [code: EOSERV src/sln.cpp SLN::Request, SLN::TimedCleanup; REOSERV
// src/sln.rs ping_sln]: every period the server sends GET <url>check?software=..&v=..&retry=..&host=..&port=..&name=..
// &url=..&zone=.. (and the optional tags), and the SLN answers with lines of tab-separated fields, the first a code:
// 1xx information (104: the next check-in in field 3's seconds), 2xx success, 3xx a warning (300: field 3 named the
// setting the SLN changed to field 4: retry, name or url), 4xx a configuration error (401 url: the site was refused),
// 5xx the SLN's error (500: the host does not resolve to the server). The check-in carries no player count: the SLN
// connects to the game port and reads the online list itself (A-SLN in ADAPTATIONS.md has the details).
//
// The check-in runs on a thread of its own, with its own event loop: a slow or dead SLN never holds the game timer.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::sln {

// The SLN's own address, as its info page gives it (https: software outside the EOSERV brand must use it).
inline constexpr const char* kDefaultUrl = "https://apollo-games.com/SLN/sln.php/";

// [sln] in config/verity.ini.
struct Settings {
    bool enabled = false;
    std::string url = kDefaultUrl;
    std::string host;        // the host name that resolves to the server; empty: the SLN uses the caller's address
    std::optional<int> port; // the game port the SLN connects to; unset: the TCP listener's
    std::string name = "Untitled Server";
    std::string site;      // the server's web site (the check-in's url)
    std::string clientUrl; // a download or play page for the client (the clienturl tag)
    std::string zone;      // empty: Public; Test for a test server
    int periodS = 600;     // seconds between check-ins (retry); the SLN may change it
    bool uptime = true;    // the uptime tag: seconds since the server started
    std::string discord;   // the media tags, each sent when set
    std::string facebook;
    std::string twitter;
    std::string youtube;
    std::string botAccounts; // a regular expression: accounts whose characters are bots (A-SLN)
    std::string caFile;      // extra trusted certificates (PEM); empty: the system's
    bool operator==(const Settings&) const = default;
};

// The shortest and longest wait between check-ins, as EOSERV keeps it [code: EOSERV src/sln.cpp: 45 after a failed
// or timed-out request, at most 900].
inline constexpr int kMinPeriodS = 45;
inline constexpr int kMaxPeriodS = 900;

// Throws std::runtime_error naming the [sln] key when a setting cannot work: the url (https), the period, the
// bot_accounts expression, the name.
void Validate(const Settings& settings);

// What the check-in says about this server beyond the settings.
struct Facts {
    std::string version;            // the VERSION file's (v)
    int port = 0;                   // the game port when [sln] port is unset
    std::string clientMajorVersion; // as REOSERV: the highest served client's first and second version parts
    std::string clientMinorVersion;
};

// The highest client version a server serving `v0028` and/or `v0329` serves, as REOSERV sends it (its max_version,
// split at the dots: 0.3.29 gives 0 and 3; 0.0.28 gives 0 and 0).
Facts ClientFacts(bool v0028, bool v0329);

// Percent-encoding of a query value (RFC 3986 unreserved characters are kept).
std::string UrlEncode(std::string_view text);

// The check-in's address: <url>check?software=EO%20Verity&v=..&retry=..[&host=..]&port=..&name=..[&url=..][&zone=..]
// &clientmajorversion=..&clientminorversion=..[&clienturl=..][&uptime=..][&discord=..]... Empty settings are left out.
std::string CheckInUrl(const Settings& settings, const Facts& facts, std::optional<long long> uptimeS);

// An https URL taken apart.
struct Url {
    std::string host;
    std::string port = "443";
    std::string target; // the path and query, from the first '/'
};
// nullopt for anything but https://host[:port]/path...
std::optional<Url> ParseHttpsUrl(const std::string& url);

// What one reply says.
struct Reply {
    enum class Level { Info, Warning, Error };
    std::optional<int> period;                        // 104
    std::optional<int> retry;                         // 300 retry: the period setting itself
    std::optional<std::string> name;                  // 300 name
    std::optional<std::string> site;                  // 300 url (the new value) or 401 url (empty: dropped)
    std::vector<std::pair<Level, std::string>> lines; // what to log, one per line of the reply
};
Reply ParseReply(std::string_view body);

// The next wait: the period kept from 45 to 900 seconds; 45 after a failed request, as EOSERV.
int NextPeriod(int periodS, bool failed);

// [sln] bot_accounts: a case-insensitive regular expression the whole account name must match ("vb[0-9]+").
class BotAccounts {
public:
    BotAccounts() = default;
    // Throws std::runtime_error when `pattern` is not a regular expression.
    explicit BotAccounts(const std::string& pattern);
    bool empty() const { return !impl_; }
    bool matches(const std::string& account) const;

private:
    struct Impl;
    std::shared_ptr<const Impl> impl_;
};

// The check-in service: one thread with its own event loop; the first check-in at once, then every period.
class CheckIn {
public:
    using Log = std::function<void(const std::string&)>;
    // `second` is how long one second of the protocol lasts: 1 s, except in the tests.
    CheckIn(Settings settings, Facts facts, Log log, std::chrono::milliseconds second = std::chrono::seconds(1));
    ~CheckIn();
    CheckIn(const CheckIn&) = delete;
    CheckIn& operator=(const CheckIn&) = delete;
    CheckIn(CheckIn&&) = delete;
    CheckIn& operator=(CheckIn&&) = delete;

    // Stops the thread; a request under way is dropped. Also run by the destructor.
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The service for `settings`, or nullptr when [sln] enabled is off: the default sends nothing.
std::unique_ptr<CheckIn> Start(const Settings& settings, const Facts& facts, CheckIn::Log log,
                               std::chrono::milliseconds second = std::chrono::seconds(1));

} // namespace verity::sln
