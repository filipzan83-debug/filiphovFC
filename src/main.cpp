#include <Geode/Geode.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <deque>

#include "core.hpp"
#include "hud.hpp"

using namespace geode::prelude;
using namespace fc;
using Clock = std::chrono::steady_clock;

namespace {

enum class Mode { Idle, Recording, Scanning, Playing };

constexpr int kRingTag = 0x46433031;
// shortcut: only the newest rings stay, so long levels do not pile up draw calls. Raise if more must be visible.
constexpr size_t kMaxRings = 48;

struct Session {
    int levelID = 0;
    std::vector<Input> macro;
    int end = 0;
    Scanner scan;

    Mode mode = Mode::Idle;
    std::vector<Input> const* feed = nullptr;  // inputs being replayed
    size_t next = 0;
    int tick = 0;
    int deathTick = -1;
    bool inCommands = false;
    bool passThrough = false;  // let our own and the game's reset inputs through
    bool completed = false;
    int lastInput = -1;

    Hud* hud = nullptr;  // owned by PlayLayer
    std::deque<CCNode*> rings;  // children of the object layer, oldest first
    Clock::time_point since = Clock::now();
    int frames = 0;
    double fps = 0;
} S;

bool isPlayLayer(GJBaseGameLayer* layer) {
    return PlayLayer::get() && static_cast<GJBaseGameLayer*>(PlayLayer::get()) == layer;
}

void clearRings() {
    S.rings.clear();
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_objectLayer) return;
    while (auto node = pl->m_objectLayer->getChildByTag(kRingTag)) node->removeFromParent();
}

bool isTight(Window const& w) { return w.size() <= num("tight"); }

// Ring and "Last" colour: the palette, or the two user colours with colourful values off.
ccColor3B accentColor(Window const& w, char const* normal) {
    if (!opt<bool>("colorful")) return opt<ccColor3B>(isTight(w) ? "tight-color" : normal);
    return windowColor(std::min(w.size(), num("max-row") + 1));
}

std::string windowText(int ticks, bool capped) {
    if (opt<std::string>("unit") == "ms")
        return fmt::format("{:.{}f}{}ms", ticks * 1000.0 / num("tps"), num("precision"), capped ? "+" : "");
    return fmt::format("{}{}f", ticks, capped ? "+" : "");
}

void drawRing(PlayLayer* pl, int index) {
    if (!opt<bool>("circles") || index >= static_cast<int>(S.scan.results.size())) return;
    auto const& w = S.scan.results[index];
    auto const& in = S.macro[index];
    if (!w.done || !in.down) return;
    auto player = in.p1 ? pl->m_player1 : pl->m_player2;
    if (!player) return;

    auto rgb = accentColor(w, "circle-color");
    auto light = mix(rgb, {255, 255, 255}, .55f);
    float r = real("circle-size");
    constexpr int segments = 40;
    std::array<CCPoint, segments> points;
    for (int k = 0; k < segments; ++k) {
        float a = k * 6.2831853f / segments;
        points[k] = CCPoint{r * cosf(a), r * sinf(a)};
    }

    auto ring = CCDrawNode::create();
    // Dark disc for contrast, soft outer glow, then a ring shaded from top (light) to bottom.
    ring->drawDot({0.f, 0.f}, r, {0.f, 0.f, 0.f, .3f});
    auto glow = ccc4FFromccc3B(rgb);
    glow.a = .25f;
    ring->drawPolygon(points.data(), segments, {0.f, 0.f, 0.f, 0.f}, r * .18f, glow);
    for (int k = 0; k < segments; ++k) {
        auto const& from = points[k];
        auto const& to = points[(k + 1) % segments];
        float t = (from.y + to.y) / (4.f * r) + .5f;
        ring->drawSegment(from, to, std::max(.8f, r * .07f), ccc4FFromccc3B(mix(rgb, light, t)));
    }
    // With palette colours, a second outline still marks tight windows in the user's tight colour.
    if (isTight(w) && opt<bool>("colorful")) {
        auto warn = ccc4FFromccc3B(opt<ccColor3B>("tight-color"));
        for (int k = 0; k < segments; ++k)
            ring->drawSegment(points[k] * 1.25f, points[(k + 1) % segments] * 1.25f, .7f, warn);
    }
    ring->setPosition(player->getPosition());

    auto label = CCLabelBMFont::create(windowText(w.size(), w.capped).c_str(), "bigFont.fnt");
    label->setScale(r / 50.f);
    label->setColor(light);
    label->setPositionY(r * 1.5f);
    ring->addChild(label);
    if (opt<bool>("animations")) {
        ring->setScale(1.7f);
        ring->runAction(CCEaseBackOut::create(CCScaleTo::create(.22f, 1.f)));
    }
    pl->m_objectLayer->addChild(ring, 10000, kRingTag);
    S.rings.push_back(ring);
    if (S.rings.size() > kMaxRings) {
        S.rings.front()->removeFromParent();
        S.rings.pop_front();
    }
}

// Restarts the level from the very beginning.
void restart(PlayLayer* pl) {
    S.passThrough = true;
    pl->removeAllCheckpoints();
    pl->resetLevel();
    S.passThrough = false;
    clearRings();
    S.next = 0;
    S.tick = 0;
    S.deathTick = -1;
    S.completed = false;
    S.lastInput = -1;
}

void stop() {
    S.mode = Mode::Idle;
    S.feed = nullptr;
}

void finishRecording(int end) {
    S.end = std::max(0, end);
    std::erase_if(S.macro, [](Input const& in) { return in.tick > S.end; });
    stop();
    Notification::create(fmt::format("Recorded {} inputs", S.macro.size()))->show();
}

bool ready(PlayLayer* pl) {
    if (!opt<bool>("enabled")) {
        FLAlertLayer::create("FilipHov FC", "The mod is disabled in settings.", "OK")->show();
        return false;
    }
    // Practice mode keeps replayed attempts out of your normal progress and stats.
    if (!pl->m_isPracticeMode) {
        FLAlertLayer::create("FilipHov FC", "Turn on <cg>practice mode</c> first.", "OK")->show();
        return false;
    }
    return true;
}

void startRecording(PlayLayer* pl) {
    S.macro.clear();
    S.macro.reserve(2048);
    S.end = 0;
    S.scan.results.clear();
    restart(pl);
    S.mode = Mode::Recording;
}

void startScan(PlayLayer* pl) {
    // shortcut: every trial replays from the level start, so cost grows with length squared.
    // Add checkpoint restore if long levels need to scan faster.
    S.scan.start(S.macro, S.end, num("scan-range"), num("horizon"), opt<bool>("deep-scan"));
    S.mode = Mode::Scanning;
    S.feed = &S.scan.replay;
    restart(pl);
}

void startPlayback(PlayLayer* pl) {
    S.mode = Mode::Playing;
    S.feed = &S.macro;
    restart(pl);
}

// Called after every game update while replaying.
void evaluate(PlayLayer* pl) {
    if (S.mode == Mode::Recording) {
        if (S.deathTick >= 0) finishRecording(S.deathTick - 1);
    }
    else if (S.mode == Mode::Playing) {
        if (S.deathTick >= 0 || S.completed || S.tick >= S.end) stop();
    }
    else if (S.mode == Mode::Scanning) {
        // The end of a trial is its goal tick, or level completion.
        bool died = S.deathTick >= 0 && S.deathTick <= S.scan.goal;
        if (!died && !S.completed && S.tick < S.scan.goal && S.deathTick < 0) return;
        S.scan.report(!died);
        if (!S.scan.done()) return restart(pl);
        stop();
        restart(pl);
        FLAlertLayer::create("FilipHov FC", S.scan.failed()
            ? "The unchanged recording did not survive its own replay, so no windows were measured. "
              "Record again with CBF, speedhack and random triggers off."
            : "Scan finished. Choose <cg>Play</c> to see the windows.", "OK")->show();
    }
}

void refreshHud(PlayLayer* pl) {
    ++S.frames;
    auto now = Clock::now();
    double elapsed = std::chrono::duration<double>(now - S.since).count();
    if (elapsed < 1.0 / num("update-hz")) return;
    S.fps = S.frames / elapsed;
    S.frames = 0;
    S.since = now;
    if (!S.hud) return;

    std::vector<Line> lines;
    if (opt<bool>("enabled") && opt<bool>("show-counter")) {
        auto textColor = opt<ccColor3B>("text-color");
        auto dim = mix(textColor, {120, 130, 150}, .5f);
        bool colorful = opt<bool>("colorful");
        if (S.mode == Mode::Recording)
            lines.push_back({"", fmt::format("REC {}", S.macro.size()), {255, 77, 94}, 1.f, true});
        if (S.mode == Mode::Scanning)
            lines.push_back({"", fmt::format("SCAN {}/{}", std::max(0, S.scan.index()), S.scan.count()),
                {255, 209, 64}, 1.f, true});

        auto const& results = S.scan.results;
        bool playing = S.mode == Mode::Playing;
        Window const* last = nullptr;
        if (playing && S.lastInput >= 0 && S.lastInput < static_cast<int>(results.size())
            && results[S.lastInput].done)
            last = &results[S.lastInput];
        // The newest window is the headline.
        if (last && opt<bool>("show-last"))
            lines.push_back({"Last", windowText(last->size(), last->capped),
                isTight(*last) ? opt<ccColor3B>("tight-color") : accentColor(*last, "text-color"), 1.4f, true, true});

        // During playback the counts grow as inputs happen; otherwise they are totals.
        int shown = playing ? S.lastInput + 1 : static_cast<int>(results.size());
        if (opt<bool>("show-rows") && !results.empty()) {
            int rows = num("max-row");
            std::array<int, 13> counts{};
            for (int i = 0; i < shown; ++i)
                // A capped window inside the rows has no known size, so it is not counted.
                if (results[i].done && S.macro[i].down && !(results[i].capped && results[i].size() <= rows))
                    ++counts[std::min(results[i].size(), rows + 1) - 1];
            for (int k = 0; k <= rows; ++k)
                lines.push_back({k < rows ? windowText(k + 1, false) : windowText(rows + 1, true),
                    fmt::format("{}", counts[k]), colorful ? windowColor(k + 1) : textColor, 1.f, true, true});
        }
        if (opt<bool>("show-info")) {
            if (last) lines.push_back({"", fmt::format("Early {}  Late +{}", last->lo, last->hi), dim, .7f});
            lines.push_back({"", fmt::format("Tick {}  Input {}/{}", pl->m_gameState.m_currentProgress,
                std::max(0, S.lastInput + 1), S.macro.size()), dim, .7f});
        }
        if (opt<bool>("show-fps"))
            lines.push_back({"", fmt::format("FPS {:.{}f}", S.fps, num("precision")), dim, .7f});
    }

    auto win = CCDirector::get()->getWinSize();
    S.hud->setPosition({win.width * real("pos-x") / 100.f, win.height * real("pos-y") / 100.f});
    S.hud->show(lines);
}

class ActivationPopup : public Popup {
    TextInput* m_input = nullptr;

    bool init() {
        if (!Popup::init(320.f, 190.f)) return false;
        this->setTitle("Welcome to FilipHov FC!");
        auto size = m_mainLayer->getContentSize();

        auto info = CCLabelBMFont::create("Enter your activation code to unlock all features.", "chatFont.fnt");
        info->setScale(0.6f);
        info->setPosition({size.width / 2, size.height - 55.f});
        m_mainLayer->addChild(info);

        m_input = TextInput::create(220.f, "Activation code");
        m_input->setPosition({size.width / 2, size.height - 95.f});
        m_mainLayer->addChild(m_input);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto unlock = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Unlock"), [this](auto) {
            if (!validCode(m_input->getString())) {
                FLAlertLayer::create("Error", "<cr>Incorrect activation code.</c>", "OK")->show();
                return;
            }
            Mod::get()->setSavedValue("unlocked", true);
            (void)Mod::get()->saveData();
            Notification::create("All features unlocked", NotificationIcon::Success)->show();
            this->onClose(nullptr);
        });
        unlock->setPosition({size.width / 2, 40.f});
        menu->addChild(unlock);
        return true;
    }

public:
    static ActivationPopup* create() {
        auto ret = new ActivationPopup();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

class HubPopup : public Popup {
    PauseLayer* m_pause = nullptr;
    Hud* m_preview = nullptr;

    bool init(PauseLayer* pause) {
        if (!Popup::init(360.f, 250.f)) return false;
        m_pause = pause;
        this->setTitle("FilipHov FC");
        auto size = m_mainLayer->getContentSize();

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto button = [&](char const* name, CCPoint pos, auto action) {
            auto spr = ButtonSprite::create(name);
            spr->setScale(0.7f);
            auto item = CCMenuItemExt::createSpriteExtra(spr, [action](auto) { action(); });
            item->setPosition(pos);
            menu->addChild(item);
        };
        float x = size.width * 0.27f;
        button("Record", {x, 185.f}, [this] { this->run(startRecording, false); });
        button("Scan", {x, 150.f}, [this] { this->run(startScan, true); });
        button("Play", {x, 115.f}, [this] { this->run(startPlayback, true); });
        button("Stop", {x, 80.f}, [] { stop(); clearRings(); });
        button("Settings", {x, 45.f}, [] { openSettingsPopup(Mod::get()); });
        button("Reset settings", {size.width * 0.72f, 45.f}, [] {
            createQuickPopup("Reset", "Restore all default settings?", "Cancel", "Reset", [](auto, bool yes) {
                if (!yes) return;
                for (auto const& key : Mod::get()->getSettingKeys())
                    if (auto setting = Mod::get()->getSetting(key)) setting->reset();
            });
        });

        auto caption = CCLabelBMFont::create("Style preview", "goldFont.fnt");
        caption->setScale(0.5f);
        caption->setPosition({size.width * 0.72f, 190.f});
        m_mainLayer->addChild(caption);
        m_preview = Hud::create();
        m_preview->setPosition({size.width * 0.55f, 172.f});
        m_mainLayer->addChild(m_preview);
        this->preview(0.f);
        this->schedule(schedule_selector(HubPopup::preview), 0.1f);
        return true;
    }

    void preview(float) {
        std::vector<Line> lines;
        if (opt<bool>("show-counter")) {
            auto textColor = opt<ccColor3B>("text-color");
            auto dim = mix(textColor, {120, 130, 150}, .5f);
            bool colorful = opt<bool>("colorful");
            auto color = [&](int size) { return colorful ? windowColor(size) : textColor; };
            if (opt<bool>("show-last"))
                lines.push_back({"Last", windowText(3, false), color(3), 1.4f, true});
            if (opt<bool>("show-rows"))
                for (int k = 1; k <= 3; ++k)
                    lines.push_back({windowText(k, false), fmt::format("{}", k * 3 - 1), color(k), 1.f, true});
            if (opt<bool>("show-info")) lines.push_back({"", "Early -1  Late +1", dim, .7f});
            if (opt<bool>("show-fps"))
                lines.push_back({"", fmt::format("FPS {:.{}f}", 240.0, num("precision")), dim, .7f});
        }
        m_preview->show(lines);
    }

    void run(void (*action)(PlayLayer*), bool needsMacro) {
        auto pl = PlayLayer::get();
        if (!pl || !ready(pl)) return;
        if (needsMacro && S.macro.empty()) {
            FLAlertLayer::create("FilipHov FC", "Record a run first.", "OK")->show();
            return;
        }
        auto pause = m_pause;
        this->onClose(nullptr);
        pause->onResume(nullptr);
        action(pl);
    }

public:
    static HubPopup* create(PauseLayer* pause) {
        auto ret = new HubPopup();
        if (ret->init(pause)) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

}

class $modify(FCGameLayer, GJBaseGameLayer) {
    void update(float dt) {
        if (!isPlayLayer(this)) return GJBaseGameLayer::update(dt);
        auto pl = PlayLayer::get();
        if (S.mode == Mode::Scanning) {
            auto until = Clock::now() + std::chrono::milliseconds(num("scan-budget"));
            do {
                GJBaseGameLayer::update(1.f / 60.f);
                evaluate(pl);
            } while (S.mode == Mode::Scanning && Clock::now() < until);
        }
        else {
            GJBaseGameLayer::update(dt);
            if (S.mode != Mode::Idle) evaluate(pl);
        }
        refreshHud(pl);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (S.mode == Mode::Idle || !isPlayLayer(this))
            return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        S.tick = m_gameState.m_currentProgress;
        S.inCommands = true;
        while (S.feed && S.next < S.feed->size() && (*S.feed)[S.next].tick <= S.tick) {
            auto const in = (*S.feed)[S.next];
            S.passThrough = true;
            static_cast<GJBaseGameLayer*>(this)->handleButton(in.down, in.button, in.p1);
            S.passThrough = false;
            if (S.mode == Mode::Playing && in.down) {
                S.lastInput = static_cast<int>(S.next);
                drawRing(PlayLayer::get(), S.lastInput);
            }
            ++S.next;
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        S.inCommands = false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (isPlayLayer(this) && !S.passThrough) {
            // Real input is ignored while replaying.
            if (S.mode == Mode::Scanning || S.mode == Mode::Playing) return;
            if (S.mode == Mode::Recording) {
                int tick = S.inCommands ? S.tick : m_gameState.m_currentProgress;
                S.macro.push_back({tick, button, down, isPlayer1});
                S.lastInput = static_cast<int>(S.macro.size()) - 1;
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(FCPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        stop();
        int id = level->m_levelID.value();
        // Local levels all report ID 0, so never carry their data over.
        if (id != S.levelID || id == 0) {
            S.macro.clear();
            S.scan.results.clear();
        }
        S.levelID = id;
        S.lastInput = -1;
        S.hud = nullptr;
        if (unlocked()) {
            S.hud = Hud::create();
            S.hud->setVisible(false);
            this->addChild(S.hud, 1000);
        }
        return true;
    }

    void resetLevel() {
        // A restart by the player cancels whatever was running.
        if (!S.passThrough && S.mode == Mode::Recording) finishRecording(m_gameState.m_currentProgress);
        else if (!S.passThrough && S.deathTick < 0) stop();
        PlayLayer::resetLevel();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        if (S.mode != Mode::Idle && S.deathTick < 0 && player && player->m_isDead) S.deathTick = S.tick;
    }

    void levelComplete() {
        if (S.mode == Mode::Scanning || S.mode == Mode::Playing) {
            S.completed = true;
            return;
        }
        if (S.mode == Mode::Recording) finishRecording(S.tick);
        PlayLayer::levelComplete();
    }

    void onQuit() {
        // A recording with no end tick cannot be scanned.
        if (S.mode == Mode::Recording) S.macro.clear();
        stop();
        S.hud = nullptr;
        PlayLayer::onQuit();
    }
};

class $modify(FCPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = CCMenu::create();
        auto win = CCDirector::get()->getWinSize();
        menu->setPosition({40.f, win.height - 22.f});
        auto spr = ButtonSprite::create("FC");
        spr->setScale(0.7f);
        menu->addChild(CCMenuItemExt::createSpriteExtra(spr, [this](auto) {
            if (!unlocked()) return ActivationPopup::create()->show();
            // Stopping here also covers a recording the player wants to end by hand.
            if (S.mode == Mode::Recording) finishRecording(S.tick);
            HubPopup::create(this)->show();
        }));
        this->addChild(menu, 20);
    }
};

class $modify(FCMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool asked = false;
        if (!asked && !unlocked()) {
            asked = true;
            auto popup = ActivationPopup::create();
            popup->m_scene = this;
            popup->show();
        }
        return true;
    }
};

$on_game(Loaded) {
    listenForKeybindSettingPresses("toggle-key", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && unlocked())
            Mod::get()->setSettingValue<bool>("show-counter", !opt<bool>("show-counter"));
    });
}
