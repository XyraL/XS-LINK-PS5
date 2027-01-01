/* Friend codes: where a game is and its password, in 16 or 20 letters that somebody can read out or type. They need
 * nothing else of the library. MIT license, see LICENSE. */
#ifndef XL_CODE_H
#define XL_CODE_H

#include <stdint.h>

#include "xyralink.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XL_CODE 25         /* "7KQF-M2PX-9TRA-4WNB-X3D8" with the zero at its end */
#define XL_CODE_PORTS 15   /* the ports from XL_PORT on, this many, fit into 16 letters. The others need 20 */
#define XL_CODE_PASSWORD 8 /* with the zero at its end */

/* Makes a password that fits into a code. */
void xl_make_code_password(const uint8_t random[8], char out[XL_CODE_PASSWORD]);

/* A password of any other kind is not in the code, and friends are asked for it. Returns 0 for an address without a
 * port. Library versions before 1.2 cannot read the codes of 20 letters. */
int xl_write_code(const xl_address *address, const char *password, char out[XL_CODE]);

/* Takes what somebody typed: small letters, spaces and missing dashes are fine. `password` is empty when the code has
 * none. Returns 0 when it is not a code, or when something in it is mistyped. */
int xl_read_code(const char *text, xl_address *address, char password[XL_CODE_PASSWORD]);

#ifdef __cplusplus
}
#endif

#endif
