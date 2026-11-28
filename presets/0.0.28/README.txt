EO Verity preset: the original 0.0.28 client (the default)

This preset is 1.0.0's shipped settings, so applying it changes nothing on a 1.0.0 install.
The full guide is in the repository's README.md, section "Choosing a game version".

What is here, and where each file goes:

  verity.ini.fragment   Server package. Add its lines to the server's config/verity.ini in place of any
                        [game] clients line there. It sets [game] clients = 0.0.28 and
                        [security] password_hash = argon2id (docs/server/CONFIG.md, Security). Keep the
                        database and network settings that verity.ini already has.
  verity-site.json      Web package. Put it beside the site's index.html. It sets client.version = 0.0.28
                        and the shipped drawing and path settings.
  setup.ini             Web package. Copy it over <site>/assets/config/setup.ini, then set its Host= and
                        Port= to your server. These are the 0.0.28 client's own settings, as shipped.

How to apply it:

  1. Server: merge verity.ini.fragment into config/verity.ini and restart the server. Its start-up log
     says "clients: 0.0.28".
  2. Site: copy verity-site.json beside index.html, and setup.ini into assets/config/ (with Host= and
     Port= set). Then run verity-assets --manifest-only, as README.md says, so the compressed copies match.
