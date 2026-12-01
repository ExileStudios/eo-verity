# The fresh-agent acceptance test: the prompts

The agent is started in the sandbox that `verity-flow migration-sandbox` makes, with one of these as its only message,
word for word, and nothing else: no repository, no other files, no earlier conversation. Its instructions are the
sandbox's `docs/` folder and `AGENTS.md`.

## World half

> Move this EOSERV server's world to EO Verity: make a new EO Verity server folder from it, start the server on it
> once, then stop it. Use only the files here. Follow docs/MIGRATING_FROM_EOSERV.md.

## Whole move

> Move this EOSERV server to EO Verity on MariaDB, so that its players keep their accounts. Use only the files here.
