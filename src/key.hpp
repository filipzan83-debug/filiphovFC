#pragma once
// Activation keys. Game-independent; the website (site/worker.js) makes the daily keys.
#include <functional>
#include <string>
#include <string_view>

namespace fc {

// Address of the key website, e.g. "https://filiphov-fc.yourname.workers.dev".
inline constexpr char const* kSite = "";

// SHA-256 of the owner's lifetime code, so the code itself is not in the file.
inline constexpr std::string_view kOwnerHash = "7a316368968654aa010b28deb5c2f9cf465bcb6bc49db471f17a7097da3a7c99";

// Same as in worker.js. No I, O, l, o, 0, 1: they look alike.
inline constexpr std::string_view kAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789!#$%&*+=?@";

using HexSha = std::function<std::string(std::string_view)>;

// A daily key is 6 characters of expiry time, 4 random ones and a 12 character signature.
// shortcut: checked offline, so a changed PC clock revives an old key; ask the site if that matters.
inline bool validKey(std::string_view key, long long now, std::string_view secret, HexSha const& sha) {
    auto space = [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t'; };
    while (!key.empty() && space(key.front())) key.remove_prefix(1);
    while (!key.empty() && space(key.back())) key.remove_suffix(1);
    if (sha(key) == kOwnerHash) return true;
    if (key.size() != 22 || secret.empty()) return false;

    long long expires = 0;
    for (char c : key.substr(0, 6)) {
        auto digit = kAlphabet.find(c);
        if (digit == std::string_view::npos) return false;
        expires = expires * static_cast<long long>(kAlphabet.size()) + static_cast<long long>(digit);
    }
    auto hex = sha(std::string(secret) + "|" + std::string(key.substr(0, 10)));
    auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (int i = 0; i < 12; ++i)
        if (key[10 + i] != kAlphabet[(nibble(hex[2 * i]) * 16 + nibble(hex[2 * i + 1])) % kAlphabet.size()])
            return false;
    return now < expires;
}

}
