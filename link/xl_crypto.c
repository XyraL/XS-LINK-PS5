#include "xl_crypto.h"

#include <string.h>

static uint32_t read32(const uint8_t *from) {
    return (uint32_t)from[0] | ((uint32_t)from[1] << 8) | ((uint32_t)from[2] << 16) | ((uint32_t)from[3] << 24);
}

static void write32(uint8_t *to, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        to[i] = (uint8_t)(value >> (8 * i));
    }
}

static void write64(uint8_t *to, uint64_t value) {
    for (int i = 0; i < 8; i++) {
        to[i] = (uint8_t)(value >> (8 * i));
    }
}

/* --- SHA-256 --- */

static const uint32_t rounds[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static uint32_t right(uint32_t value, int by) {
    return (value >> by) | (value << (32 - by));
}

static void hash_block(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    uint32_t v[8];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[(i * 4) + 1] << 16) |
               ((uint32_t)block[(i * 4) + 2] << 8) | (uint32_t)block[(i * 4) + 3];
    }
    for (int i = 16; i < 64; i++) {
        const uint32_t a = right(w[i - 15], 7) ^ right(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t b = right(w[i - 2], 17) ^ right(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    memcpy(v, state, sizeof v);
    for (int i = 0; i < 64; i++) {
        const uint32_t s1 = right(v[4], 6) ^ right(v[4], 11) ^ right(v[4], 25);
        const uint32_t choice = (v[4] & v[5]) ^ (~v[4] & v[6]);
        const uint32_t first = v[7] + s1 + choice + rounds[i] + w[i];
        const uint32_t s0 = right(v[0], 2) ^ right(v[0], 13) ^ right(v[0], 22);
        const uint32_t most = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        for (int j = 7; j > 0; j--) {
            v[j] = v[j - 1];
        }
        v[4] += first;
        v[0] = first + s0 + most;
    }
    for (int i = 0; i < 8; i++) {
        state[i] += v[i];
    }
}

void xl_sha256_start(xl_sha256 *hash) {
    static const uint32_t start[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(hash->state, start, sizeof start);
    hash->length = 0;
}

void xl_sha256_add(xl_sha256 *hash, const void *bytes, size_t size) {
    const uint8_t *from = (const uint8_t *)bytes;
    while (size > 0) {
        const size_t used = (size_t)(hash->length % 64);
        const size_t part = size < 64 - used ? size : 64 - used;
        memcpy(hash->block + used, from, part);
        hash->length += part;
        from += part;
        size -= part;
        if (used + part == 64) {
            hash_block(hash->state, hash->block);
        }
    }
}

void xl_sha256_end(xl_sha256 *hash, uint8_t out[XL_HASH]) {
    static const uint8_t zeros[64] = {0};
    const uint8_t mark = 0x80;
    const uint64_t bits = hash->length * 8;
    uint8_t length[8];
    for (int i = 0; i < 8; i++) {
        length[i] = (uint8_t)(bits >> (56 - (8 * i)));
    }
    xl_sha256_add(hash, &mark, 1);
    xl_sha256_add(hash, zeros, (size_t)((120 - (hash->length % 64)) % 64));
    xl_sha256_add(hash, length, sizeof length);
    for (int i = 0; i < 32; i++) {
        out[i] = (uint8_t)(hash->state[i / 4] >> (24 - (8 * (i % 4))));
    }
}

void xl_hmac(const uint8_t *key, size_t key_size, const void *bytes, size_t size, uint8_t out[XL_HASH]) {
    uint8_t whole[64] = {0};
    uint8_t pad[64];
    xl_sha256 hash;
    if (key_size > sizeof whole) {
        xl_sha256_start(&hash);
        xl_sha256_add(&hash, key, key_size);
        xl_sha256_end(&hash, whole);
    } else if (key_size > 0) {
        memcpy(whole, key, key_size);
    }
    for (int i = 0; i < 64; i++) {
        pad[i] = whole[i] ^ 0x36;
    }
    xl_sha256_start(&hash);
    xl_sha256_add(&hash, pad, sizeof pad);
    xl_sha256_add(&hash, bytes, size);
    xl_sha256_end(&hash, out);
    for (int i = 0; i < 64; i++) {
        pad[i] = whole[i] ^ 0x5c;
    }
    xl_sha256_start(&hash);
    xl_sha256_add(&hash, pad, sizeof pad);
    xl_sha256_add(&hash, out, XL_HASH);
    xl_sha256_end(&hash, out);
}

void xl_hkdf(const uint8_t *salt, size_t salt_size, const uint8_t *secret, size_t secret_size, const void *info,
             size_t info_size, uint8_t *out, size_t size) {
    uint8_t key[XL_HASH];
    uint8_t block[XL_HASH];
    uint8_t text[XL_HASH + 128 + 1];
    size_t block_size = 0;
    uint8_t number = 1;
    if (info_size > 128) {
        info_size = 128;
    }
    xl_hmac(salt, salt_size, secret, secret_size, key);
    while (size > 0) {
        const size_t part = size < XL_HASH ? size : XL_HASH;
        memcpy(text, block, block_size);
        memcpy(text + block_size, info, info_size);
        text[block_size + info_size] = number++;
        xl_hmac(key, sizeof key, text, block_size + info_size + 1, block);
        block_size = XL_HASH;
        memcpy(out, block, part);
        out += part;
        size -= part;
    }
}

/* --- ChaCha20 --- */

static uint32_t left(uint32_t value, int by) {
    return (value << by) | (value >> (32 - by));
}

static void quarter(uint32_t *x, int a, int b, int c, int d) {
    x[a] += x[b];
    x[d] = left(x[d] ^ x[a], 16);
    x[c] += x[d];
    x[b] = left(x[b] ^ x[c], 12);
    x[a] += x[b];
    x[d] = left(x[d] ^ x[a], 8);
    x[c] += x[d];
    x[b] = left(x[b] ^ x[c], 7);
}

static void chacha_block(const uint32_t input[16], uint8_t out[64]) {
    uint32_t x[16];
    memcpy(x, input, sizeof x);
    for (int i = 0; i < 10; i++) {
        quarter(x, 0, 4, 8, 12);
        quarter(x, 1, 5, 9, 13);
        quarter(x, 2, 6, 10, 14);
        quarter(x, 3, 7, 11, 15);
        quarter(x, 0, 5, 10, 15);
        quarter(x, 1, 6, 11, 12);
        quarter(x, 2, 7, 8, 13);
        quarter(x, 3, 4, 9, 14);
    }
    for (int i = 0; i < 16; i++) {
        write32(out + (i * 4), x[i] + input[i]);
    }
}

void xl_chacha20(const uint8_t key[XL_KEY], const uint8_t nonce[12], uint32_t counter, uint8_t *bytes, size_t size) {
    uint32_t input[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
    uint8_t stream[64];
    for (int i = 0; i < 8; i++) {
        input[4 + i] = read32(key + (i * 4));
    }
    input[12] = counter;
    for (int i = 0; i < 3; i++) {
        input[13 + i] = read32(nonce + (i * 4));
    }
    while (size > 0) {
        const size_t part = size < 64 ? size : 64;
        chacha_block(input, stream);
        for (size_t i = 0; i < part; i++) {
            bytes[i] ^= stream[i];
        }
        input[12]++;
        bytes += part;
        size -= part;
    }
}

/* --- Poly1305, with five parts of 26 bits --- */

typedef struct poly {
    uint32_t r[5];
    uint32_t h[5];
    uint32_t pad[4];
    uint8_t block[16];
    size_t used;
} poly;

static void poly_start(poly *p, const uint8_t key[32]) {
    memset(p, 0, sizeof *p);
    p->r[0] = read32(key) & 0x3ffffff;
    p->r[1] = (read32(key + 3) >> 2) & 0x3ffff03;
    p->r[2] = (read32(key + 6) >> 4) & 0x3ffc0ff;
    p->r[3] = (read32(key + 9) >> 6) & 0x3f03fff;
    p->r[4] = (read32(key + 12) >> 8) & 0x00fffff;
    for (int i = 0; i < 4; i++) {
        p->pad[i] = read32(key + 16 + (i * 4));
    }
}

static void poly_block(poly *p, const uint8_t block[16], uint32_t high) {
    const uint32_t *r = p->r;
    uint32_t *h = p->h;
    uint64_t d[5];
    uint64_t carry = 0;
    h[0] += read32(block) & 0x3ffffff;
    h[1] += (read32(block + 3) >> 2) & 0x3ffffff;
    h[2] += (read32(block + 6) >> 4) & 0x3ffffff;
    h[3] += (read32(block + 9) >> 6) & 0x3ffffff;
    h[4] += (read32(block + 12) >> 8) | high;
    for (int i = 0; i < 5; i++) {
        d[i] = 0;
        for (int j = 0; j < 5; j++) {
            /* What goes over the top comes back five times. */
            const uint64_t factor = j <= i ? r[i - j] : (uint64_t)r[i + 5 - j] * 5;
            d[i] += (uint64_t)h[j] * factor;
        }
    }
    for (int i = 0; i < 5; i++) {
        d[i] += carry;
        h[i] = (uint32_t)d[i] & 0x3ffffff;
        carry = d[i] >> 26;
    }
    h[0] += (uint32_t)(carry * 5);
    h[1] += h[0] >> 26;
    h[0] &= 0x3ffffff;
}

static void poly_add(poly *p, const uint8_t *bytes, size_t size) {
    while (size > 0) {
        const size_t part = size < 16 - p->used ? size : 16 - p->used;
        memcpy(p->block + p->used, bytes, part);
        p->used += part;
        bytes += part;
        size -= part;
        if (p->used == 16) {
            poly_block(p, p->block, 1U << 24);
            p->used = 0;
        }
    }
}

static void poly_end(poly *p, uint8_t out[16]) {
    uint32_t *h = p->h;
    uint32_t g[5];
    uint32_t carry = 0;
    uint64_t sum = 0;
    if (p->used > 0) {
        p->block[p->used] = 1;
        memset(p->block + p->used + 1, 0, 15 - p->used);
        poly_block(p, p->block, 0);
    }
    for (int round = 0; round < 2; round++) {
        carry = 0;
        for (int i = 0; i < 5; i++) {
            h[i] += carry;
            carry = h[i] >> 26;
            h[i] &= 0x3ffffff;
        }
        h[0] += carry * 5;
    }
    carry = 5;
    for (int i = 0; i < 5; i++) {
        g[i] = h[i] + carry;
        carry = g[i] >> 26;
        g[i] &= 0x3ffffff;
    }
    /* The smaller one of the two, without a branch. `carry` is 1 when h is not below the prime. */
    const uint32_t use = 0U - carry;
    for (int i = 0; i < 5; i++) {
        h[i] = (h[i] & ~use) | (g[i] & use);
    }
    const uint32_t words[4] = {h[0] | (h[1] << 26), (h[1] >> 6) | (h[2] << 20), (h[2] >> 12) | (h[3] << 14),
                               (h[3] >> 18) | (h[4] << 8)};
    for (int i = 0; i < 4; i++) {
        sum = (sum >> 32) + words[i] + p->pad[i];
        write32(out + (i * 4), (uint32_t)sum);
    }
}

void xl_poly1305(const uint8_t key[XL_KEY], const uint8_t *bytes, size_t size, uint8_t out[XL_TAG]) {
    poly p;
    poly_start(&p, key);
    poly_add(&p, bytes, size);
    poly_end(&p, out);
}

/* --- Both together --- */

int xl_same(const uint8_t *a, const uint8_t *b, size_t size) {
    uint32_t different = 0;
    for (size_t i = 0; i < size; i++) {
        different |= (uint32_t)(a[i] ^ b[i]);
    }
    return different == 0;
}

static void tag_of(const uint8_t key[XL_KEY], const uint8_t nonce[12], const void *open, size_t open_size,
                   const uint8_t *bytes, size_t size, uint8_t tag[XL_TAG]) {
    static const uint8_t zeros[16] = {0};
    uint8_t once[64] = {0};
    uint8_t lengths[16];
    poly p;
    xl_chacha20(key, nonce, 0, once, sizeof once);
    poly_start(&p, once);
    poly_add(&p, (const uint8_t *)open, open_size);
    poly_add(&p, zeros, (16 - (open_size % 16)) % 16);
    poly_add(&p, bytes, size);
    poly_add(&p, zeros, (16 - (size % 16)) % 16);
    write64(lengths, open_size);
    write64(lengths + 8, size);
    poly_add(&p, lengths, sizeof lengths);
    poly_end(&p, tag);
}

void xl_seal_with(const uint8_t key[XL_KEY], const uint8_t nonce[12], const void *open, size_t open_size, uint8_t *bytes,
                  size_t size, uint8_t tag[XL_TAG]) {
    xl_chacha20(key, nonce, 1, bytes, size);
    tag_of(key, nonce, open, open_size, bytes, size, tag);
}

int xl_open_with(const uint8_t key[XL_KEY], const uint8_t nonce[12], const void *open, size_t open_size, uint8_t *bytes,
                 size_t size, const uint8_t tag[XL_TAG]) {
    uint8_t right_tag[XL_TAG];
    tag_of(key, nonce, open, open_size, bytes, size, right_tag);
    if (!xl_same(tag, right_tag, XL_TAG)) {
        return 0;
    }
    xl_chacha20(key, nonce, 1, bytes, size);
    return 1;
}

static void nonce_of(uint64_t number, uint8_t nonce[12]) {
    write32(nonce, 0);
    write64(nonce + 4, number);
}

void xl_seal(const uint8_t key[XL_KEY], uint64_t number, const void *open, size_t open_size, uint8_t *bytes, size_t size,
             uint8_t tag[XL_TAG]) {
    uint8_t nonce[12];
    nonce_of(number, nonce);
    xl_seal_with(key, nonce, open, open_size, bytes, size, tag);
}

int xl_open(const uint8_t key[XL_KEY], uint64_t number, const void *open, size_t open_size, uint8_t *bytes, size_t size,
            const uint8_t tag[XL_TAG]) {
    uint8_t nonce[12];
    nonce_of(number, nonce);
    return xl_open_with(key, nonce, open, open_size, bytes, size, tag);
}

/* --- X25519: numbers below 2^255 - 19, as sixteen parts of 16 bits --- */

typedef int64_t field[16];

static void tidy(field a) {
    for (int i = 0; i < 16; i++) {
        /* Rounded down also below zero, as all compilers for these machines shift with the sign. */
        const int64_t carry = a[i] >> 16;
        a[i] -= carry * 65536;
        if (i < 15) {
            a[i + 1] += carry;
        } else {
            a[0] += 38 * carry;
        }
    }
}

static void add(field out, const field a, const field b) {
    for (int i = 0; i < 16; i++) {
        out[i] = a[i] + b[i];
    }
}

static void subtract(field out, const field a, const field b) {
    for (int i = 0; i < 16; i++) {
        out[i] = a[i] - b[i];
    }
}

static void multiply(field out, const field a, const field b) {
    int64_t wide[31] = {0};
    for (int i = 0; i < 16; i++) {
        for (int j = 0; j < 16; j++) {
            wide[i + j] += a[i] * b[j];
        }
    }
    for (int i = 0; i < 15; i++) {
        wide[i] += 38 * wide[i + 16];
    }
    memcpy(out, wide, sizeof(field));
    tidy(out);
    tidy(out);
}

/* One over it: to the power of the prime minus two. */
static void invert(field out, const field a) {
    field power;
    memcpy(power, a, sizeof power);
    for (int bit = 253; bit >= 0; bit--) {
        multiply(power, power, power);
        if (bit != 2 && bit != 4) {
            multiply(power, power, a);
        }
    }
    memcpy(out, power, sizeof power);
}

/* Changes places when `yes` is 1, in the same time either way. */
static void swap(field a, field b, int64_t yes) {
    const int64_t mask = -yes;
    for (int i = 0; i < 16; i++) {
        const int64_t difference = mask & (a[i] ^ b[i]);
        a[i] ^= difference;
        b[i] ^= difference;
    }
}

static void unpack(field out, const uint8_t bytes[32]) {
    for (int i = 0; i < 16; i++) {
        out[i] = bytes[i * 2] + ((int64_t)bytes[(i * 2) + 1] << 8);
    }
    out[15] &= 0x7fff;
}

static void pack(uint8_t out[32], const field a) {
    field value;
    field less;
    memcpy(value, a, sizeof value);
    tidy(value);
    tidy(value);
    tidy(value);
    for (int round = 0; round < 2; round++) {
        /* Less the prime, kept when that is not below zero. */
        less[0] = value[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            less[i] = value[i] - 0xffff - ((less[i - 1] >> 16) & 1);
            less[i - 1] &= 0xffff;
        }
        less[15] = value[15] - 0x7fff - ((less[14] >> 16) & 1);
        const int64_t below = (less[15] >> 16) & 1;
        less[14] &= 0xffff;
        swap(value, less, 1 - below);
    }
    for (int i = 0; i < 16; i++) {
        out[i * 2] = (uint8_t)value[i];
        out[(i * 2) + 1] = (uint8_t)(value[i] >> 8);
    }
}

void xl_x25519(const uint8_t scalar[XL_KEY], const uint8_t point[XL_KEY], uint8_t out[XL_KEY]) {
    static const field factor = {0xdb41, 1}; /* 121665 */
    uint8_t secret[32];
    field x1;
    field x2 = {1};
    field z2 = {0};
    field x3;
    field z3 = {1};
    memcpy(secret, scalar, sizeof secret);
    secret[0] &= 248;
    secret[31] = (uint8_t)((secret[31] & 127) | 64);
    unpack(x1, point);
    memcpy(x3, x1, sizeof x3);
    for (int bit = 254; bit >= 0; bit--) {
        const int64_t set = (secret[bit / 8] >> (bit % 8)) & 1;
        field a;
        field b;
        field c;
        field d;
        field e;
        field aa;
        field bb;
        swap(x2, x3, set);
        swap(z2, z3, set);
        add(a, x2, z2);
        subtract(b, x2, z2);
        add(c, x3, z3);
        subtract(d, x3, z3);
        multiply(aa, a, a);
        multiply(bb, b, b);
        multiply(d, d, a);
        multiply(c, c, b);
        add(x3, d, c);
        multiply(x3, x3, x3);
        subtract(z3, d, c);
        multiply(z3, z3, z3);
        multiply(z3, z3, x1);
        multiply(x2, aa, bb);
        subtract(e, aa, bb);
        multiply(a, e, factor);
        add(a, a, aa);
        multiply(z2, e, a);
        swap(x2, x3, set);
        swap(z2, z3, set);
    }
    invert(z2, z2);
    multiply(x2, x2, z2);
    pack(out, x2);
}

void xl_public_key(const uint8_t secret[XL_KEY], uint8_t out[XL_KEY]) {
    static const uint8_t base[32] = {9};
    xl_x25519(secret, base, out);
}

int xl_shared_key(const uint8_t secret[XL_KEY], const uint8_t other[XL_KEY], uint8_t out[XL_KEY]) {
    static const uint8_t zeros[32] = {0};
    xl_x25519(secret, other, out);
    return !xl_same(out, zeros, sizeof zeros);
}
