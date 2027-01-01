/* XyraLink: the encryption, written from the RFCs 7748 (X25519), 8439 (ChaCha20-Poly1305), 5869 (HKDF) and from
 * FIPS 180-4 (SHA-256). No memory of its own, no other libraries. MIT license, see LICENSE. */
#ifndef XL_CRYPTO_H
#define XL_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XL_KEY 32
#define XL_TAG 16
#define XL_HASH 32

typedef struct xl_sha256 {
    uint32_t state[8];
    uint64_t length; /* in bytes */
    uint8_t block[64];
} xl_sha256;

void xl_sha256_start(xl_sha256 *hash);
void xl_sha256_add(xl_sha256 *hash, const void *bytes, size_t size);
void xl_sha256_end(xl_sha256 *hash, uint8_t out[XL_HASH]);

void xl_hmac(const uint8_t *key, size_t key_size, const void *bytes, size_t size, uint8_t out[XL_HASH]);

/* `size` is at most 255 * 32. */
void xl_hkdf(const uint8_t *salt, size_t salt_size, const uint8_t *secret, size_t secret_size, const void *info,
             size_t info_size, uint8_t *out, size_t size);

/* Turns random bytes into the key that is given away. */
void xl_public_key(const uint8_t secret[XL_KEY], uint8_t out[XL_KEY]);

/* Both sides get the same. Returns 0 for a key that is no good. */
int xl_shared_key(const uint8_t secret[XL_KEY], const uint8_t other[XL_KEY], uint8_t out[XL_KEY]);

/* Encrypts in place and writes the tag. `number` may be used only once with each key. */
void xl_seal(const uint8_t key[XL_KEY], uint64_t number, const void *open, size_t open_size, uint8_t *bytes, size_t size,
             uint8_t tag[XL_TAG]);

/* Decrypts in place. Returns 0, and leaves the bytes as they are, when anything was changed on the way. */
int xl_open(const uint8_t key[XL_KEY], uint64_t number, const void *open, size_t open_size, uint8_t *bytes, size_t size,
            const uint8_t tag[XL_TAG]);

/* Without telling by its time where they differ. */
int xl_same(const uint8_t *a, const uint8_t *b, size_t size);

/* Parts for the tests. */
void xl_chacha20(const uint8_t key[XL_KEY], const uint8_t nonce[12], uint32_t counter, uint8_t *bytes, size_t size);
void xl_poly1305(const uint8_t key[XL_KEY], const uint8_t *bytes, size_t size, uint8_t out[XL_TAG]);
void xl_x25519(const uint8_t scalar[XL_KEY], const uint8_t point[XL_KEY], uint8_t out[XL_KEY]);
int xl_open_with(const uint8_t key[XL_KEY], const uint8_t nonce[12], const void *open, size_t open_size, uint8_t *bytes,
                 size_t size, const uint8_t tag[XL_TAG]);
void xl_seal_with(const uint8_t key[XL_KEY], const uint8_t nonce[12], const void *open, size_t open_size, uint8_t *bytes,
                  size_t size, uint8_t tag[XL_TAG]);

#ifdef __cplusplus
}
#endif

#endif
