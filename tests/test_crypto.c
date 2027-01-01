/* The examples from the RFCs. */
#include "xl_test.h"

#include "../link/xl_crypto.h"

static size_t from_hex(const char *text, uint8_t *out) {
    size_t size = 0;
    for (; text[0] && text[1]; text += 2) {
        unsigned value = 0;
        sscanf(text, "%2x", &value);
        out[size++] = (uint8_t)value;
    }
    return size;
}

static int is_hex(const uint8_t *bytes, size_t size, const char *text) {
    uint8_t right[512];
    return from_hex(text, right) == size && memcmp(bytes, right, size) == 0;
}

static void test_sha256(void) {
    uint8_t out[32];
    xl_sha256 hash;
    xl_sha256_start(&hash);
    xl_sha256_add(&hash, "abc", 3);
    xl_sha256_end(&hash, out);
    CHECK(is_hex(out, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    xl_sha256_start(&hash);
    xl_sha256_end(&hash, out);
    CHECK(is_hex(out, 32, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    const char *const longer = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    xl_sha256_start(&hash);
    for (size_t i = 0; i < strlen(longer); i++) {
        xl_sha256_add(&hash, longer + i, 1);
    }
    xl_sha256_end(&hash, out);
    CHECK(is_hex(out, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    xl_sha256_start(&hash);
    for (int i = 0; i < 1000000; i++) {
        xl_sha256_add(&hash, "a", 1);
    }
    xl_sha256_end(&hash, out);
    CHECK(is_hex(out, 32, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}

static void test_hkdf(void) {
    uint8_t secret[80];
    uint8_t salt[80];
    uint8_t info[80];
    uint8_t out[82];
    size_t size = from_hex("0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b", secret);
    size_t salt_size = from_hex("000102030405060708090a0b0c", salt);
    size_t info_size = from_hex("f0f1f2f3f4f5f6f7f8f9", info);
    xl_hkdf(salt, salt_size, secret, size, info, info_size, out, 42);
    CHECK(is_hex(out, 42, "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865"));
    for (int i = 0; i < 80; i++) {
        secret[i] = (uint8_t)i;
        salt[i] = (uint8_t)(0x60 + i);
        info[i] = (uint8_t)(0xb0 + i);
    }
    xl_hkdf(salt, 80, secret, 80, info, 80, out, 82);
    CHECK(is_hex(out, 82,
                 "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c59045a99cac7827271cb41c65e590e09da"
                 "3275600c2f09b8367793a9aca3db71cc30c58179ec3e87c14c01d5c1f3434f1d87"));
}

static void test_cipher(void) {
    uint8_t key[32];
    uint8_t nonce[12];
    uint8_t out[16];
    uint8_t bytes[160];
    const char *const text = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the "
                             "future, sunscreen would be it.";
    const size_t size = strlen(text);
    from_hex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", key);
    from_hex("000000000000004a00000000", nonce);
    memcpy(bytes, text, size);
    xl_chacha20(key, nonce, 1, bytes, size);
    CHECK(is_hex(bytes, size,
                 "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab8f593dabcd62b3571639d6"
                 "24e65152ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab77937365af90bbf74"
                 "a35be6b40b8eedf2785e42874d"));

    from_hex("85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b", key);
    const char *const group = "Cryptographic Forum Research Group";
    xl_poly1305(key, (const uint8_t *)group, strlen(group), out);
    CHECK(is_hex(out, 16, "a8061dc1305136c6c22b8baf0c0127a9"));

    uint8_t open[12];
    from_hex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f", key);
    from_hex("070000004041424344454647", nonce);
    from_hex("50515253c0c1c2c3c4c5c6c7", open);
    memcpy(bytes, text, size);
    xl_seal_with(key, nonce, open, sizeof open, bytes, size, out);
    CHECK(is_hex(out, 16, "1ae10b594f09e26a7e902ecbd0600691"));
    CHECK(is_hex(bytes, size,
                 "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de"
                 "0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e"
                 "4b7a9de576d26586cec64b6116"));
    bytes[3] ^= 1;
    CHECK(!xl_open_with(key, nonce, open, sizeof open, bytes, size, out));
    bytes[3] ^= 1;
    open[0] ^= 1;
    CHECK(!xl_open_with(key, nonce, open, sizeof open, bytes, size, out));
    open[0] ^= 1;
    CHECK(xl_open_with(key, nonce, open, sizeof open, bytes, size, out) && memcmp(bytes, text, size) == 0);
}

/* From RFC 8439, A.3: numbers at the edge of the prime. */
static void test_poly_edges(void) {
    static const struct {
        const char *key;
        const char *text;
        const char *tag;
    } cases[] = {
        {"0200000000000000000000000000000000000000000000000000000000000000", "ffffffffffffffffffffffffffffffff",
         "03000000000000000000000000000000"},
        {"02000000000000000000000000000000ffffffffffffffffffffffffffffffff", "02000000000000000000000000000000",
         "03000000000000000000000000000000"},
        {"0100000000000000000000000000000000000000000000000000000000000000",
         "fffffffffffffffffffffffffffffffff0ffffffffffffffffffffffffffffff11000000000000000000000000000000",
         "05000000000000000000000000000000"},
        {"0100000000000000000000000000000000000000000000000000000000000000",
         "fffffffffffffffffffffffffffffffffbfefefefefefefefefefefefefefefe01010101010101010101010101010101",
         "00000000000000000000000000000000"},
        {"0200000000000000000000000000000000000000000000000000000000000000", "fdffffffffffffffffffffffffffffff",
         "faffffffffffffffffffffffffffffff"},
        {"0100000000000000040000000000000000000000000000000000000000000000",
         "e33594d7505e43b900000000000000003394d7505e4379cd01000000000000000000000000000000000000000000000001000000"
         "000000000000000000000000",
         "14000000000000005500000000000000"},
        {"0100000000000000040000000000000000000000000000000000000000000000",
         "e33594d7505e43b900000000000000003394d7505e4379cd010000000000000000000000000000000000000000000000",
         "13000000000000000000000000000000"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint8_t key[32];
        uint8_t text[128];
        uint8_t out[16];
        from_hex(cases[i].key, key);
        const size_t size = from_hex(cases[i].text, text);
        xl_poly1305(key, text, size, out);
        CHECK(is_hex(out, 16, cases[i].tag));
    }
}

static void test_x25519(void) {
    uint8_t scalar[32];
    uint8_t point[32];
    uint8_t out[32];
    from_hex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", scalar);
    from_hex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", point);
    xl_x25519(scalar, point, out);
    CHECK(is_hex(out, 32, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"));
    from_hex("4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d", scalar);
    from_hex("e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493", point);
    xl_x25519(scalar, point, out);
    CHECK(is_hex(out, 32, "95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957"));

    uint8_t k[32] = {9};
    uint8_t u[32] = {9};
    for (int i = 0; i < 1000; i++) {
        xl_x25519(k, u, out);
        memcpy(u, k, 32);
        memcpy(k, out, 32);
        if (i == 0) {
            CHECK(is_hex(k, 32, "422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079"));
        }
    }
    CHECK(is_hex(k, 32, "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51"));

    uint8_t a[32];
    uint8_t b[32];
    uint8_t shared[32];
    from_hex("77076d0a7318a57d3c16c17251b26645f6d01a7a5e5c5d2f0c8d1c5b0f6b8c2a", a);
    from_hex("77076d0a7318a57d3c16c17251b26645" "d4c4f7b8b7a7e0c3a5d8a3c9c9f0e1b2", b);
    uint8_t public_a[32];
    uint8_t public_b[32];
    xl_public_key(a, public_a);
    xl_public_key(b, public_b);
    CHECK(xl_shared_key(a, public_b, out) && xl_shared_key(b, public_a, shared) && xl_same(out, shared, 32));
    const uint8_t nothing[32] = {0};
    CHECK(!xl_shared_key(a, nothing, out));
}

void test_crypto(void) {
    test_sha256();
    test_hkdf();
    test_cipher();
    test_poly_edges();
    test_x25519();
}
