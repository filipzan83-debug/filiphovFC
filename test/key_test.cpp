// g++ -std=c++20 -Wall -Wextra -Isrc test/key_test.cpp -lcrypto -o key_test && ./key_test
#include "key.hpp"
#include <openssl/sha.h>
#include <cassert>
#include <cstdio>

using namespace fc;

static std::string sha(std::string_view s) {
    unsigned char out[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<unsigned char const*>(s.data()), s.size(), out);
    std::string hex;
    for (auto b : out) { hex += "0123456789abcdef"[b >> 4]; hex += "0123456789abcdef"[b & 15]; }
    return hex;
}

int main() {
    std::string secret = "testsecret0123456789testsecret0123456789";
    std::string key = "Be#TBGAb2!Gd+9ZVHz&EmP";  // made by site/worker.js
    long long expires = 1800086580;

    assert(validKey("ganrbx809", 0, secret, sha));
    assert(validKey("  ganrbx809 \n", 4000000000LL, "", sha));  // lifetime
    assert(!validKey("GANRBX809", 0, secret, sha));
    assert(!validKey("", 0, secret, sha));

    assert(validKey(key, expires - 1, secret, sha));
    assert(validKey(" " + key + "\r\n", expires - 1, secret, sha));
    assert(!validKey(key, expires, secret, sha));  // expired
    assert(!validKey(key, 0, "othersecret", sha));
    for (size_t i = 0; i < key.size(); ++i) {       // any changed character is rejected
        auto bad = key;
        bad[i] = bad[i] == 'A' ? 'B' : 'A';
        assert(!validKey(bad, expires - 1, secret, sha));
    }
    std::puts("key tests passed");
}
