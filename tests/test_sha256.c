/* SHA-256: Referenzwerte aus FIPS 180-4 / NIST. */
#include <string.h>

#include "core/sha256.h"
#include "test.h"

static void hex_of(const void *d, size_t n, char *out) {
    Sha256 s;
    uint8_t h[32];
    sha256_init(&s);
    sha256_update(&s, d, n);
    sha256_final(&s, h);
    sha256_hex(h, out);
}

TEST(sha256_matches_the_nist_reference_values, "S-62") {
    char o[65];
    hex_of("", 0, o);
    CHECK_EQ_STR(o, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    hex_of("abc", 3, o);
    CHECK_EQ_STR(o, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    hex_of(m, strlen(m), o);
    CHECK_EQ_STR(o, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST(sha256_is_independent_of_how_the_data_is_split, "S-62") {
    uint8_t data[1000];
    for (int i = 0; i < 1000; i++) data[i] = (uint8_t)(i * 31 + 7);
    char a[65], b[65];
    hex_of(data, sizeof data, a);
    Sha256 s;
    uint8_t h[32];
    sha256_init(&s);
    for (int i = 0; i < 1000; i += 7) sha256_update(&s, data + i, 1000 - i < 7 ? (size_t)(1000 - i) : 7);
    sha256_final(&s, h);
    sha256_hex(h, b);
    CHECK_EQ_STR(a, b);
    /* eine Million „a“ */
    sha256_init(&s);
    for (int i = 0; i < 10000; i++) {
        char blk[100];
        memset(blk, 'a', sizeof blk);
        sha256_update(&s, blk, sizeof blk);
    }
    sha256_final(&s, h);
    sha256_hex(h, a);
    CHECK_EQ_STR(a, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

int main(void) {
    RUN(sha256_matches_the_nist_reference_values);
    RUN(sha256_is_independent_of_how_the_data_is_split);
    return test_report();
}
