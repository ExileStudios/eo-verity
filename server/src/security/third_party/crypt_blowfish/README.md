# crypt_blowfish 1.3

`crypt_blowfish.c` and `crypt_blowfish.h` from Solar Designer's crypt_blowfish 1.3
(https://www.openwall.com/crypt/, `crypt_blowfish-1.3.tar.gz`, SHA-256
`83fa01fca6996fe8d882b7f8e9ba0305a5664936100b01481ea3c6a8ce8d72fd`), unchanged. Public domain, with a fallback
licence that permits use and redistribution with or without modification (the text at the top of each file;
THIRD_PARTY_NOTICES.md).

`verity-dbtool` and `verity-server` use only `_crypt_blowfish_rn`, to check the bcrypt values etheos stores
(`password_version = 2`) when an imported account first logs in (security/ImportedPassword.cpp,
docs/server/EOSERV_IMPORT.md 2.3). Nothing here makes a new bcrypt hash for an account.

`crypt_blowfish_c_rounds.c` is ours: it builds `crypt_blowfish.c` with its portable C rounds on every target. On
32-bit x86 the file otherwise calls `_BF_body_r` from upstream's `x86.S`, which is not vendored, and the i686 build
fails to link. The C rounds give the same hashes.
