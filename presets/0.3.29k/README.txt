EO Verity preset: the 0.3.29K client

The settings for a server and site that serve the 0.3.29K client, the last 0.3 build in the archive.
The full steps, including the 0.3.29K assets, are in the repository's README.md, section
"Choosing a game version".

What is here, and where each file goes:

  verity.ini.fragment   Server package. Add its lines to the server's config/verity.ini in place of any
                        [game] clients line and [v03] section there. It sets [game] clients = 0.3.29,
                        [security] password_hash = argon2id, and the [v03] keys. Keep the database and
                        network settings that verity.ini already has. For both clients on one server, use
                        clients = 0.0.28, 0.3.29 instead.
  verity-site.json      Web package. The site's settings: client.version = 0.3.29k, so the page loads the
                        0.3.29K client. The web package's site-0.3.29k/ already holds a copy beside its
                        index.html.
  setup.ini             Web package. Copy it over <site>/assets-0.3.29k/config/setup.ini, then set its
                        Host= and Port= to your server. These are the 0.3.29K client's own defaults.

The [v03] keys, all for 0.3.29K connections only (docs/server/CONFIG.md, [v03]):

  account_reply_timeout_s   the client's wait after an accepted account name (10)
  boss_bars                 boss health bars (on)
  item_lookup               the #item and #npc lookups (on)
  hotswap                   swapping a worn weapon or shield (on)

The server's other [v03] keys (character-create limits, barber price, captcha) keep their defaults
unless you add them. The captcha is off by default (captcha_kills = 0).

How to apply it:

  1. Server: merge verity.ini.fragment into config/verity.ini and restart the server. Its start-up log
     says "clients: 0.3.29".
  2. Assets: build assets-0.3.29k/ with the tools package's verity-assets --version 0.3.29k (README.md).
  3. Site: serve the web package's site-0.3.29k/ with assets-0.3.29k/ inside it, and put setup.ini in
     assets-0.3.29k/config/ (with Host= and Port= set). Then run verity-assets --manifest-only, as README.md
     says, so the compressed copies match.

Email PIN at signup and password recovery stay off: they need a mail service the server does not have.
