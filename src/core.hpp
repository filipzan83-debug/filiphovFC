#pragma once
// Game-independent logic, so it can be tested without Geometry Dash (test/core_test.cpp).
#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace fc {

// Local feature gate only. It is not security or DRM.
inline bool validCode(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s == "ganrbx809";
}

struct Input { int tick; int button; bool down; bool p1; };

struct Window {
    int lo = 0, hi = 0;   // earliest and latest passing offset, in physics ticks
    bool capped = false;  // hit the scan range: the real window may be wider
    bool done = false;
    int size() const { return hi - lo + 1; }
};

// Moves one input at a time: earlier until it fails, then later until it fails.
// The caller replays `replay` from the level start and reports whether it survived to `goal`.
class Scanner {
public:
    std::vector<Window> results;
    std::vector<Input> replay;
    int goal = 0;

    void start(std::vector<Input> macro, int endTick, int range, int horizon, bool deep) {
        m_macro = std::move(macro);
        m_end = endTick; m_range = range; m_horizon = horizon; m_deep = deep;
        results.assign(m_macro.size(), {});
        replay = m_macro;
        goal = m_end;
        m_i = -1;  // -1 is the baseline: the unmodified macro must survive
        m_done = m_failed = false;
    }
    bool done() const { return m_done; }
    bool failed() const { return m_failed; }  // baseline did not reproduce
    int index() const { return m_i; }
    int count() const { return static_cast<int>(m_macro.size()); }

    void report(bool survived) {
        if (m_done) return;
        if (m_i < 0) {
            if (!survived) { m_failed = m_done = true; return; }
            m_i = 0; m_dir = -1; m_off = 0;
            return advance();
        }
        auto& w = results[m_i];
        if (survived) {
            (m_dir < 0 ? w.lo : w.hi) = m_off;
            if (std::abs(m_off) >= m_range) { w.capped = true; turn(); }
        }
        else turn();
        advance();
    }

private:
    std::vector<Input> m_macro;
    int m_end = 0, m_range = 0, m_horizon = 0, m_i = 0, m_dir = -1, m_off = 0;
    bool m_deep = false, m_done = true, m_failed = false;

    void turn() {
        if (m_dir < 0) { m_dir = 1; m_off = 0; }
        else { results[m_i].done = true; ++m_i; m_dir = -1; m_off = 0; }
    }

    // An input may not cross another input of the same button and player.
    bool allowed(int tick) const {
        auto const& in = m_macro[m_i];
        if (tick < 0 || tick > m_end) return false;
        for (int j = m_i - 1; j >= 0; --j)
            if (m_macro[j].button == in.button && m_macro[j].p1 == in.p1) {
                if (tick <= m_macro[j].tick) return false;
                break;
            }
        for (int j = m_i + 1; j < count(); ++j)
            if (m_macro[j].button == in.button && m_macro[j].p1 == in.p1) {
                if (tick >= m_macro[j].tick) return false;
                break;
            }
        return true;
    }

    void advance() {
        while (m_i < count()) {
            int off = m_off + m_dir;
            int tick = m_macro[m_i].tick + off;
            if (!allowed(tick)) { turn(); continue; }
            m_off = off;
            replay = m_macro;
            replay[m_i].tick = tick;
            std::stable_sort(replay.begin(), replay.end(),
                [](Input const& a, Input const& b) { return a.tick < b.tick; });
            int next = m_i + 1 < count() ? m_macro[m_i + 1].tick : m_end;
            goal = m_deep ? m_end : std::min(m_end, std::max(next, tick) + m_horizon);
            return;
        }
        m_done = true;
    }
};

}
