#pragma once
// Macro readers: GDR2, GDR (msgpack or JSON) and xdBot CML. Game-independent; bad files throw.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "core.hpp"

namespace fc {

using Bytes = std::span<uint8_t const>;
using Inflate = std::function<std::vector<uint8_t>(Bytes)>;

constexpr size_t kMaxInputs = 200000;

// Reads bit by bit, so it serves both the byte-aligned formats and CML v7.
struct Reader {
    Bytes data;
    size_t bit = 0;

    uint64_t bits(int n) {
        if (bit + n > data.size() * 8) throw std::runtime_error("File ends too early");
        uint64_t v = 0;
        for (int i = 0; i < n; ++i, ++bit) v = (v << 1) | ((data[bit / 8] >> (7 - bit % 8)) & 1);
        return v;
    }
    uint8_t u8() { return static_cast<uint8_t>(bits(8)); }
    uint64_t var() {
        uint64_t v = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            auto b = u8();
            v |= static_cast<uint64_t>(b & 0x7f) << shift;
            if (!(b & 0x80)) return v;
        }
        throw std::runtime_error("Number is too long");
    }
    int64_t zigzag() { auto v = var(); return static_cast<int64_t>((v >> 1) ^ (0 - (v & 1))); }
    void skip(uint64_t bytes) {
        if (bytes > (data.size() * 8 - bit) / 8) throw std::runtime_error("File ends too early");
        bit += bytes * 8;
    }
    void str() { skip(var()); }
    double bigDouble() { auto v = bits(64); double d; std::memcpy(&d, &v, 8); return d; }
};

// A frame at `fps` to storage units at 240 ticks per second.
inline int units(double frame, double fps) {
    if (!(fps > 0)) fps = 240;
    double u = frame * 240.0 / fps * kSub;
    if (!(u >= 0 && u < 2e8)) throw std::runtime_error("Input time is out of range");
    return static_cast<int>(std::llround(u));
}

inline void add(std::vector<Input>& out, int tick, int button, bool down, bool p2) {
    if (out.size() >= kMaxInputs) throw std::runtime_error("Too many inputs");
    if (button < 1 || button > 3) button = 1;
    out.push_back({tick, button, down, !p2});
}

inline std::vector<Input> readGdr2(Bytes data) {
    Reader r{data};
    r.skip(3);                       // "GDR"
    r.var();                         // format version
    auto tagLength = r.var();        // non-empty: every input carries extra data
    r.skip(tagLength);
    r.str(); r.str();                // author, description
    r.skip(4);                       // duration
    r.var();                         // game version
    double fps = r.bigDouble();
    r.var(); r.var(); r.var();       // seed, coins, ldm
    bool platformer = r.var() != 0;
    r.str(); r.var();                // bot
    r.var(); r.str();                // level
    r.skip(r.var());                 // replay extension
    for (auto deaths = r.var(); deaths > 0; --deaths) r.var();
    auto total = r.var();
    auto p1Left = r.var();
    if (total > kMaxInputs) throw std::runtime_error("Too many inputs");
    std::vector<Input> out;
    uint64_t frame = 0;
    bool p2 = p1Left == 0;
    for (uint64_t i = 0; i < total; ++i) {
        auto packed = r.var();
        frame += packed >> (platformer ? 3 : 1);
        add(out, units(static_cast<double>(frame), fps),
            platformer ? static_cast<int>((packed >> 1) & 3) : 1, packed & 1, p2);
        if (tagLength) r.skip(r.var());
        // Player 1 comes first; frame numbers restart for player 2.
        if (p1Left > 0 && --p1Left == 0) { frame = 0; p2 = true; }
    }
    return out;
}

inline std::vector<Input> readGdr(Bytes data) {
    auto j = nlohmann::json::from_msgpack(data.begin(), data.end(), true, false);
    if (j.is_discarded() || !j.is_object())
        j = nlohmann::json::parse(data.begin(), data.end(), nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("inputs"))
        throw std::runtime_error("Unknown macro format");
    double fps = j.value("framerate", 240.0);
    std::vector<Input> out;
    for (auto const& in : j.at("inputs"))
        add(out, units(in.at("frame").get<double>(), fps), in.value("btn", 1),
            in.at("down").get<bool>(), in.value("2p", false));
    return out;
}

inline std::vector<Input> readCml(Bytes data, Inflate const& inflate) {
    Reader head{data};
    head.skip(4);
    auto version = head.var();
    if (version < 1 || version > 7 || version == 4) throw std::runtime_error("Unsupported CML version");
    std::vector<uint8_t> unpacked;
    Reader r = head;
    if (version >= 5) {
        head.var();  // unpacked size
        unpacked = inflate(data.subspan(head.bit / 8));
        r = {unpacked};
    }
    // Scrambled CML only XORs the strings, and every string is skipped.
    r.str(); r.str();                               // author, description
    r.skip(12);                                     // accuracy, duration, speedhack
    float fps;
    auto raw = static_cast<uint32_t>(r.bits(32));
    if (version != 7)                               // byte formats store floats little-endian
        raw = (raw >> 24) | ((raw >> 8) & 0xff00) | ((raw << 8) & 0xff0000) | (raw << 24);
    std::memcpy(&fps, &raw, 4);
    r.zigzag(); r.zigzag();
    r.bits(version == 7 ? 1 : 8);                   // flag
    r.zigzag();                                     // last frame
    r.str(); r.str(); r.var(); r.str();             // bot name, bot version, seed, macro name
    auto total = r.var();
    if (total > kMaxInputs) throw std::runtime_error("Too many inputs");
    double scale = version >= 5 ? 1e6 : 1.0;        // v5+ store millionths of a frame
    int64_t time = 0;
    std::vector<Input> out;
    for (uint64_t i = 0; i < total; ++i) {
        if (version == 7 && r.bits(1)) time += 1000000;
        else time += r.zigzag();
        auto flags = r.u8();
        add(out, units(std::max<int64_t>(0, time) / scale, fps), 1, flags & 1, flags & 2);
    }
    return out;
}

// The format is taken from the content, not the file name.
inline std::vector<Input> readMacro(Bytes data, Inflate const& inflate) {
    if (data.size() < 4) throw std::runtime_error("File is too short");
    std::vector<Input> out;
    if (!std::memcmp(data.data(), "GDR", 3)) out = readGdr2(data);
    else if (!std::memcmp(data.data(), "CML\0", 4) || !std::memcmp(data.data(), "\xd7\x8a\x3e\x91", 4))
        out = readCml(data, inflate);
    else out = readGdr(data);
    if (out.empty()) throw std::runtime_error("The macro has no inputs");
    std::stable_sort(out.begin(), out.end(), [](Input const& a, Input const& b) { return a.tick < b.tick; });
    return out;
}

}
