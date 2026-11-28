#include <verity/net/WebSocketUrl.h>

#include <doctest/doctest.h>

#include <string>

using verity::net::IsValidWebSocketPath;
using verity::net::WebSocketUrl;

TEST_CASE("the scheme follows the page, and a default port is left out")
{
    CHECK(WebSocketUrl(false, "127.0.0.1", 47001, "/") == "ws://127.0.0.1:47001/");
    CHECK(WebSocketUrl(true, "127.0.0.1", 47001, "/") == "wss://127.0.0.1:47001/");
    CHECK(WebSocketUrl(true, "eo.example.org", 443, "/game") == "wss://eo.example.org/game");
    CHECK(WebSocketUrl(false, "eo.example.org", 80, "/game") == "ws://eo.example.org/game");
    CHECK(WebSocketUrl(false, "eo.example.org", 443, "/") == "ws://eo.example.org:443/");
    CHECK(WebSocketUrl(true, "eo.example.org", 80, "/") == "wss://eo.example.org:80/");
}

TEST_CASE("an IPv6 literal goes in brackets once")
{
    CHECK(WebSocketUrl(false, "::1", 47001, "/") == "ws://[::1]:47001/");
    CHECK(WebSocketUrl(true, "[2001:db8::5]", 443, "/ws") == "wss://[2001:db8::5]/ws");
}

TEST_CASE("a WebSocket path is a plain absolute path")
{
    for (const char* path : {"/", "/game", "/ws", "/eo/game", "/eo/game/", "/a-b_c.d~e", "/%7Eeo", "/v1.2/ws"})
        CHECK(IsValidWebSocketPath(path));
    for (const char* path : {"", "game", "//", "/game//ws", "/./game", "/../game", "/game/..", "/game?x=1", "/game#top",
                             "/ga me", "/%7", "/%zz", "/game\\ws", "http://example.org/game", "/\xC3\xA9"})
        CHECK_FALSE(IsValidWebSocketPath(path));
    CHECK(IsValidWebSocketPath("/" + std::string(255, 'a')));
    CHECK_FALSE(IsValidWebSocketPath("/" + std::string(256, 'a')));
}
