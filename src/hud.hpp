#pragma once
#include <Geode/Geode.hpp>
using namespace geode::prelude;

namespace fc {

template <class T>
T opt(char const* key) { return Mod::get()->getSettingValue<T>(key); }
inline int num(char const* key) { return static_cast<int>(opt<int64_t>(key)); }
inline float real(char const* key) { return static_cast<float>(opt<double>(key)); }
inline bool unlocked() { return Mod::get()->getSavedValue<bool>("unlocked", false); }

// One background and one label. Text is only rebuilt when it changes.
class Hud : public CCNode {
    CCLayerColor* m_bg = nullptr;
    CCLabelBMFont* m_label = nullptr;
    std::string m_text;

    bool init() override {
        if (!CCNode::init()) return false;
        m_bg = CCLayerColor::create({0, 0, 0, 110});
        m_label = CCLabelBMFont::create("", "bigFont.fnt");
        m_label->setAnchorPoint({0.f, 1.f});
        this->addChild(m_bg);
        this->addChild(m_label);
        return true;
    }

public:
    static Hud* create() {
        auto ret = new Hud();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }

    // Applies every style setting, so changes show on the next refresh.
    void show(std::string const& text, bool tight) {
        float size = real("text-size");
        if (text != m_text) { m_text = text; m_label->setString(m_text.c_str()); }
        m_label->setScale(size);
        m_label->setOpacity(static_cast<GLubyte>(num("opacity")));
        m_label->setColor(opt<ccColor3B>(tight ? "tight-color" : "text-color"));

        auto box = m_label->getContentSize() * size;
        constexpr float pad = 3.f;
        m_bg->setContentSize({box.width + pad * 2, box.height + pad * 2});
        m_bg->setPosition({-pad, -box.height - pad});
        m_bg->setColor(opt<ccColor3B>("bg-color"));
        m_bg->setOpacity(static_cast<GLubyte>(num("bg-opacity")));
        this->setScale(real("scale"));
        this->setVisible(!m_text.empty());
    }
};

}
