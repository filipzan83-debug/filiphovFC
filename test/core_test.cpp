// g++ -std=c++20 -Wall -Wextra -Isrc test/core_test.cpp -o core_test && ./core_test
#include "core.hpp"
#include <cassert>
#include <cstdio>

using namespace fc;

struct Range { int lo, hi; };

// Fake level: the k-th press of the macro survives only inside ranges[k].
static void run(Scanner& s, std::vector<Range> const& ranges) {
    int guard = 0;
    while (!s.done()) {
        bool ok = true;
        int k = 0;
        for (auto const& in : s.replay) {
            if (!in.down) continue;
            auto r = ranges[k++];
            if (in.tick <= s.goal && (in.tick < r.lo || in.tick > r.hi)) ok = false;
        }
        s.report(ok);
        assert(++guard < 1000);
    }
}

int main() {
    assert(validCode("ganrbx809"));
    assert(validCode("  ganrbx809 "));
    assert(!validCode("GANRBX809"));
    assert(!validCode(""));

    std::vector<Input> m = {
        {100, 1, true, true}, {110, 1, false, true},
        {200, 1, true, true}, {240, 1, false, true},
    };
    Scanner s;
    for (bool deep : {false, true}) {
        s.start(m, 400, 12, 60, deep);
        run(s, {{99, 101}, {200, 200}});
        assert(!s.failed());
        assert(s.results[0].size() == 3 && s.results[0].lo == -1 && s.results[0].hi == 1);
        assert(s.results[2].size() == 1 && !s.results[2].capped);
        // Releases are unconstrained: capped by scan range or by the neighbouring press.
        assert(s.results[1].lo == -9 && s.results[1].hi == 12 && s.results[1].capped);
        for (auto const& w : s.results) assert(w.done);
    }

    s.start(m, 400, 12, 60, false);
    run(s, {{0, 50}, {200, 200}});  // baseline dies
    assert(s.failed());

    s.start({}, 400, 12, 60, false);
    s.report(true);
    assert(s.done() && !s.failed());

    std::puts("core tests passed");
}
