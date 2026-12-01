/* crypt_blowfish.c, built for every target with its portable C rounds.
 *
 * On 32-bit x86 (__i386__) the vendored file selects BF_ASM and calls _BF_body_r from upstream's x86.S, which is not
 * vendored: the i686 MinGW build then fails to link. The C rounds give the same hashes, so __i386__ is withdrawn after
 * the system headers the file uses are in, and the vendored file stays unchanged. */

#include <errno.h>
#include <string.h>

#include "crypt_blowfish.h"

#undef __i386__

#include "crypt_blowfish.c"
