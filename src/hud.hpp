#pragma once
#include <Geode/Geode.hpp>
#include <algorithm>
#include <string>
#include <vector>
using namespace geode::prelude;

namespace fc {

template <class T>
T opt(char const* key) { return Mod::get()->getSettingValue<T>(key); }
inline int num(char const* key) { return static_cast<int>(opt<int64_t>(key)); }
inline float real(char const* key) { return static_cast<float>(opt<double>(key)); }
inline bool unlocked() { return Mod::get()->getSavedValue<bool>("unlocked", false); }

// One colour per window size, so a counter row and its rings always match.
inline ccColor3B windowColor(int size) {
    static constexpr ccColor3B palette[] = {
        {255, 77, 94},  {255, 140, 66}, {255, 209, 64}, {168, 230, 61},  {61, 220, 132},
        {45, 212, 191}, {56, 189, 248}, {96, 140, 255}, {139, 124, 255}, {180, 110, 255},
        {224, 105, 230}, {255, 112, 180}, {190, 205, 225},
    };
    return palette[std::clamp(size, 1, 13) - 1];
}

inline ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
    auto f = [t](GLubyte x, GLubyte y) { return static_cast<GLubyte>(x + (y - x) * t); };
    return {f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
}

// One counter line: an optional name on the left and a value in its own right-aligned column.
struct Line {
    std::string name, value;
    ccColor3B color;
    float size = 1.f;
    bool accent = false;  // coloured bar on the left
    bool pulse = false;   // animate when the value changes
};

// Gradient panel with pooled labels. Text is only rebuilt when it changes.
class Hud : public CCNode {
    struct Slot {
        CCLabelBMFont* name;
        CCLabelBMFont* value;
        CCLayerColor* bar;
        std::string nameText, valueText;
    };
    CCLayerGradient* m_bg = nullptr;
    std::vector<Slot> m_slots;

    bool init() override {
        if (!CCNode::init()) return false;
        m_bg = CCLayerGradient::create({0, 0, 0, 110}, {0, 0, 0, 110});
        this->addChild(m_bg);
        return true;
    }

    Slot& slot(size_t i) {
        while (m_slots.size() <= i) {
            Slot s{CCLabelBMFont::create("", "bigFont.fnt"), CCLabelBMFont::create("", "bigFont.fnt"),
                CCLayerColor::create({255, 255, 255, 255}), {}, {}};
            s.name->setAnchorPoint({0.f, .5f});
            s.value->setAnchorPoint({1.f, .5f});
            this->addChild(s.bar);
            this->addChild(s.name);
            this->addChild(s.value);
            m_slots.push_back(s);
        }
        return m_slots[i];
    }

public:
    static Hud* create() {
        auto ret = new Hud();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }

    // Applies every style setting, so changes show on the next refresh.
    void show(std::vector<Line> const& lines) {
        float base = real("text-size");
        auto opacity = static_cast<GLubyte>(num("opacity"));
        auto textColor = opt<ccColor3B>("text-color");
        bool animate = opt<bool>("animations");
        constexpr float pad = 5.f, barW = 2.5f, gap = 10.f;

        float nameW = 0.f, valueW = 0.f, wideW = 0.f;
        for (size_t i = 0; i < lines.size(); ++i) {
            auto const& line = lines[i];
            auto& s = slot(i);
            float size = base * line.size;
            bool sameRow = s.nameText == line.name;
            bool changed = s.valueText != line.value;
            if (!sameRow) { s.nameText = line.name; s.name->setString(line.name.c_str()); }
            if (changed) { s.valueText = line.value; s.value->setString(line.value.c_str()); }

            s.name->setScale(size);
            if (changed && sameRow && line.pulse && animate) {
                s.value->stopAllActions();
                s.value->setScale(size * 1.3f);
                s.value->runAction(CCEaseSineOut::create(CCScaleTo::create(.18f, size)));
            }
            else if (!sameRow || !s.value->numberOfRunningActions()) {
                s.value->stopAllActions();
                s.value->setScale(size);
            }

            float nw = s.name->getContentSize().width * size;
            float vw = s.value->getContentSize().width * size;
            if (line.name.empty()) wideW = std::max(wideW, vw);
            else { nameW = std::max(nameW, nw); valueW = std::max(valueW, vw); }
        }
        float width = std::max(wideW, nameW + (nameW > 0.f ? gap + valueW : 0.f));

        float y = 0.f;
        for (size_t i = 0; i < m_slots.size(); ++i) {
            auto& s = m_slots[i];
            bool used = i < lines.size();
            s.name->setVisible(used);
            s.value->setVisible(used);
            s.bar->setVisible(used && lines[i].accent);
            if (!used) continue;
            auto const& line = lines[i];
            float height = s.value->getContentSize().height * base * line.size;
            float mid = y - height / 2;
            // Names are a muted version of the text colour so the numbers stand out.
            s.name->setColor(mix(textColor, {120, 130, 150}, .35f));
            s.name->setOpacity(opacity);
            s.value->setColor(line.color);
            s.value->setOpacity(opacity);
            s.name->setPosition({0.f, mid});
            // Lines without a name (status, FPS, tick) start at the left edge.
            s.value->setPosition({line.name.empty() ? s.value->getContentSize().width * base * line.size : width, mid});
            s.bar->setContentSize({barW, height * .7f});
            s.bar->setPosition({-pad, mid - height * .35f});
            s.bar->setColor(line.color);
            s.bar->setOpacity(opacity);
            y -= height;
        }

        auto bg = opt<ccColor3B>("bg-color");
        auto alpha = static_cast<GLubyte>(num("bg-opacity"));
        m_bg->setStartColor(mix(bg, {70, 90, 160}, .35f));
        m_bg->setEndColor(bg);
        m_bg->setStartOpacity(alpha);
        m_bg->setEndOpacity(alpha);
        m_bg->setContentSize({width + pad * 2 + barW, -y + pad * 2});
        m_bg->setPosition({-pad - barW, y - pad});
        this->setScale(real("scale"));
        this->setVisible(!lines.empty());
    }
};

}
