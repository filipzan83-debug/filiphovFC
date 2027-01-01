// g++ -std=c++23 -Isrc -I<json>/include -I<GDReplayFormat>/include test/import_test.cpp -lz
#include "import.hpp"
#include <gdr/gdr.hpp>
#include <zlib.h>
#include <cassert>
#include <cstdio>
using namespace fc;

static std::vector<uint8_t> unzip(Bytes in) {
    std::vector<uint8_t> out(1 << 16);
    z_stream z{};
    inflateInit2(&z, 31);
    z.next_in = const_cast<uint8_t*>(in.data()); z.avail_in = in.size();
    z.next_out = out.data(); z.avail_out = out.size();
    assert(inflate(&z, Z_FINISH) == Z_STREAM_END);
    out.resize(z.total_out);
    inflateEnd(&z);
    return out;
}

static void var(std::vector<uint8_t>& o, uint64_t v) {
    do { o.push_back((v & 0x7f) | (v > 0x7f ? 0x80 : 0)); v >>= 7; } while (v);
}

int main() {
    // GDR2 written by the official library.
    for (bool platformer : {false, true}) {
        gdr::Replay<> rep("bot", 1);
        rep.author = "a"; rep.seed = 123456; rep.platformer = platformer; rep.framerate = 480;
        rep.deaths = {5, 90};
        rep.inputs = {{100, 1, false, true}, {150, 1, true, true}, {300, 1, false, false}};
        auto bytes = rep.exportData().unwrap();
        auto m = readMacro(bytes, unzip);
        assert(m.size() == 3 && m[0].tick == 50 * kSub && m[0].down && m[0].p1);
        assert(m[1].tick == 75 * kSub && !m[1].p1 && m[2].tick == 150 * kSub && !m[2].down);
    }
    nlohmann::json j = {{"framerate", 240}, {"inputs", {{{"frame", 7}, {"btn", 1}, {"2p", false}, {"down", true}}}}};
    for (auto bytes : {nlohmann::json::to_msgpack(j), [&] { auto s = j.dump(); return std::vector<uint8_t>(s.begin(), s.end()); }()}) {
        auto m = readMacro(bytes, unzip);
        assert(m.size() == 1 && m[0].tick == 7 * kSub);
    }
    // CML v1 (plain) and v5 (gzip, millionths of a frame), laid out as the reference parser reads them.
    for (int version : {1, 5}) {
        std::vector<uint8_t> body = {0, 0};
        body.insert(body.end(), 12, 0);
        float fps = 240; uint8_t f[4]; std::memcpy(f, &fps, 4); body.insert(body.end(), f, f + 4);
        body.insert(body.end(), {0, 0, 0, 0, 0, 0, 0, 0, 1});
        var(body, (version == 5 ? 10500000ull : 10ull) * 2);
        body.push_back(1);
        std::vector<uint8_t> file = {'C', 'M', 'L', 0, uint8_t(version)};
        if (version == 5) {
            var(file, body.size());
            std::vector<uint8_t> packed(body.size() + 128);
            z_stream z{};
            deflateInit2(&z, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY);
            z.next_in = body.data(); z.avail_in = body.size();
            z.next_out = packed.data(); z.avail_out = packed.size();
            deflate(&z, Z_FINISH);
            file.insert(file.end(), packed.begin(), packed.begin() + z.total_out);
            deflateEnd(&z);
        }
        else file.insert(file.end(), body.begin(), body.end());
        auto m = readMacro(file, unzip);
        assert(m.size() == 1 && m[0].tick == (version == 5 ? 84 : 80) && m[0].down);
    }
    // Damaged files must throw, never crash.
    for (std::string bad : {"GDR", "GDR\x02\x7f", "CML\0\x05", "hello world", "{\"inputs\":[{}]}"}) {
        std::vector<uint8_t> b(bad.begin(), bad.end());
        try { readMacro(b, unzip); assert(false); } catch (std::exception const&) {}
    }
    std::puts("import tests passed");
}
