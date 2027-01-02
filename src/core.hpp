#pragma once
// Game-independent logic, so it can be tested without Geometry Dash (test/core_test.cpp).
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <string_view>
#include <vector>

namespace fc {

// Local feature gate only. It is not security or DRM.
inline bool validCode(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s == "ganrbx809";
}

// All times are stored in 1/kSub of a physics tick, so sub-tick (CBF) inputs fit in an int.
constexpr int kSub = 8;

struct Input { int tick; int button; bool down; bool p1; };

// Rounds every input to a whole tick (CBF off).
inline std::vector<Input> snap(std::vector<Input> m) {
    for (auto& in : m) in.tick = (in.tick + kSub / 2) / kSub * kSub;
    return m;
}

// Practice respawn: drop everything from the checkpoint on, then match what the game is holding now.
inline void rewind(std::vector<Input>& m, int tick, std::function<bool(int button, bool p1)> const& held) {
    std::erase_if(m, [tick](Input const& in) { return in.tick >= tick; });
    for (bool p1 : {true, false})
        for (int button = 1; button <= 3; ++button) {
            auto last = std::find_if(m.rbegin(), m.rend(),
                [&](Input const& in) { return in.button == button && in.p1 == p1; });
            if (last == m.rend()) continue;
            bool now = held(button, p1);
            if (now != last->down) m.push_back({tick, button, now, p1});
        }
}

struct Window {
    int lo = 0, hi = 0;   // earliest and latest passing offset, in 1/kSub ticks
    bool capped = false;  // hit the scan range: the real window may be wider
    bool done = false;
    // Width in 1/kSub ticks, counted in steps of the precision that was scanned.
    int step = kSub;
    int size() const { return hi - lo + step; }
};

// Moves one press at a time: whole ticks earlier until it fails, then later; with fine < kSub the
// edge is then bisected. Releases are not measured: nothing ever displays them.
// The caller replays `replay` from the level start and reports whether it survived to `goal`.
class Scanner {
public:
    std::vector<Window> results;
    std::vector<Input> replay;
    int goal = 0;

    void start(std::vector<Input> macro, int endTick, int range, int horizon, bool deep, int fine = kSub) {
        m_macro = std::move(macro);
        m_end = endTick; m_range = range; m_horizon = horizon; m_deep = deep;
        m_fine = fine;
        results.assign(m_macro.size(), {0, 0, false, false, fine});
        lastDone = -1;
        replay = m_macro;
        goal = m_end;
        m_i = -1;  // -1 is the baseline: the unmodified macro must survive
        m_done = m_failed = false;
    }
    int lastDone = -1;  // newest measured input
    bool done() const { return m_done; }
    bool failed() const { return m_failed; }  // baseline did not reproduce
    int index() const { return m_i; }
    int count() const { return static_cast<int>(m_macro.size()); }

    void report(bool survived) {
        if (m_done) return;
        if (m_i < 0) {
            if (!survived) { m_failed = m_done = true; return; }
            m_i = -1;
            nextPress();
            return advance();
        }
        record(survived);
        advance();
    }

private:
    std::vector<Input> m_macro;
    int m_end = 0, m_range = 0, m_horizon = 0, m_i = 0, m_dir = -1, m_off = 0;
    int m_good = 0, m_bad = 0, m_fine = kSub;  // farthest passing offset, nearest failing one
    bool m_failedSide = false;
    bool m_deep = false, m_done = true, m_failed = false;

    void side(int dir) { m_dir = dir; m_good = m_off = 0; m_failedSide = false; }

    void nextPress() {
        do ++m_i; while (m_i < count() && !m_macro[m_i].down);
        side(-1);
    }

    void turn() {
        if (m_dir < 0) side(1);
        else {
            results[m_i].done = true;
            lastDone = m_i;
            nextPress();
        }
    }

    void record(bool survived) {
        auto& w = results[m_i];
        if (survived) {
            m_good = m_off;
            (m_dir < 0 ? w.lo : w.hi) = m_off;
            if (std::abs(m_off) >= m_range) { w.capped = true; return turn(); }
        }
        else { m_bad = m_off; m_failedSide = true; }
        if (m_failedSide && std::abs(m_bad - m_good) <= m_fine) turn();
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
            // Coarse: one whole tick further out. After a failure: bisect towards the edge.
            m_off = m_failedSide
                ? m_good + (m_bad - m_good) / 2 / m_fine * m_fine
                : m_dir * std::min(std::abs(m_good) + kSub, m_range);
            int tick = m_macro[m_i].tick + m_off;
            if (!allowed(tick)) { record(false); continue; }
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
