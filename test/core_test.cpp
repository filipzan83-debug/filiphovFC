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

    auto t = [](int ticks) { return ticks * kSub; };
    std::vector<Input> m = {
        {t(100), 1, true, true}, {t(110), 1, false, true},
        {t(200), 1, true, true}, {t(240), 1, false, true},
    };
    Scanner s;
    for (bool deep : {false, true}) {
        s.start(m, t(400), t(12), t(60), deep);
        run(s, {{t(99), t(101)}, {t(200), t(200)}});
        assert(!s.failed());
        assert(s.results[0].size() == t(3) && s.results[0].lo == -t(1) && s.results[0].hi == t(1));
        assert(s.results[2].size() == t(1) && !s.results[2].capped && s.results[2].done);
        assert(!s.results[1].done);  // releases are skipped
    }

    // Sub-tick precision finds the edge between whole ticks.
    s.start(m, t(400), t(12), t(60), false, 1);
    run(s, {{t(99) - 3, t(101) + 5}, {t(200), t(200) + 1}});
    assert(s.results[0].lo == -11 && s.results[0].hi == 13 && s.results[0].size() == 25);
    assert(s.results[2].size() == 2);

    // Range cap.
    s.start(m, t(400), t(4), t(60), false);
    run(s, {{0, t(150)}, {t(200), t(200)}});
    assert(s.results[0].capped && s.results[0].lo == -t(4) && s.results[0].hi == t(4));

    s.start(m, t(400), t(12), t(60), false);
    run(s, {{0, t(50)}, {t(200), t(200)}});  // baseline dies
    assert(s.failed());

    s.start({}, t(400), t(12), t(60), false);
    s.report(true);
    assert(s.done() && !s.failed());

    assert(snap({{t(5) + 5, 1, true, true}})[0].tick == t(6));

    // Respawn while holding at the checkpoint, button no longer held: a release is added.
    auto r = m;
    rewind(r, t(105), [](int, bool) { return false; });
    assert(r.size() == 2 && !r[1].down && r[1].tick == t(105));
    rewind(r, 0, [](int, bool) { return true; });
    assert(r.empty());

    std::puts("core tests passed");
}
