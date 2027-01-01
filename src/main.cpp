#include <Geode/Geode.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/crypto.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/cocos/support/zip_support/ZipUtils.h>

#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <deque>

#include "core.hpp"
#include "hud.hpp"
#include "import.hpp"
#include "key.hpp"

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
    int end = 0;               // 1/kSub ticks
    bool imported = false;     // an imported macro has no recorded end
    std::vector<Input> play;   // macro as replayed (whole ticks with CBF off)
    std::vector<Input> sub;    // inputs that fall inside the current tick
    Scanner scan;

    Mode mode = Mode::Idle;
    std::vector<Input> const* feed = nullptr;  // inputs being replayed
    size_t next = 0;
    int tick = 0;
    int deathTick = -1;
    bool inCommands = false;
    bool passThrough = false;  // let our own and the game's reset inputs through
    bool completed = false;
    bool resetting = false;    // ignore the game's own inputs during a practice respawn
    bool unlocked = false;     // code entered since the game started
    int lastInput = -1;
    CCLabelBMFont* msLabel = nullptr;  // owned by PlayLayer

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

bool isTight(Window const& w) { return w.size() <= num("tight") * kSub; }

// Whole frames a window falls into: 2.125f counts as 3.
int bucket(Window const& w) { return (w.size() + kSub - 1) / kSub; }

// Ring and "Last" colour: the palette, or the two user colours with colourful values off.
ccColor3B accentColor(Window const& w, char const* normal) {
    if (!opt<bool>("colorful")) return opt<ccColor3B>(isTight(w) ? "tight-color" : normal);
    return windowColor(std::min(bucket(w), num("max-row") + 1));
}

std::string windowText(int units, bool capped) {
    double frames = static_cast<double>(units) / kSub;
    if (opt<std::string>("unit") == "ms")
        return fmt::format("{:.{}f}{}ms", frames * 1000.0 / num("tps"), num("precision"), capped ? "+" : "");
    return fmt::format("{}{}f", frames, capped ? "+" : "");
}

// A window of N frames lasts N / tps seconds; you need tps / N Hz to always hit it.
std::string msHzText(int index) {
    auto const& w = S.scan.results[index];
    double frames = static_cast<double>(w.size()) / kSub;
    return fmt::format("#{}  {}{}f  {}{:.2f} ms  {}{:.1f} Hz", index + 1, frames, w.capped ? "+" : "",
        w.capped ? ">=" : "", frames * 1000.0 / num("tps"), w.capped ? "<=" : "", num("tps") / frames);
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

// The game's own sub-step input options would move inputs away from their recorded tick.
void setGameSubsteps(PlayLayer* pl, bool restore) {
    auto gm = GameManager::sharedState();
    pl->m_clickBetweenSteps = restore && gm->getGameVariable("0177");
    pl->m_clickOnSteps = restore && gm->getGameVariable("0176");
}

// Restarts the level from the very beginning.
void restart(PlayLayer* pl) {
    S.passThrough = true;
    pl->removeAllCheckpoints();
    pl->resetLevel();
    S.passThrough = false;
    clearRings();
    setGameSubsteps(pl, false);
    S.sub.clear();
    S.next = 0;
    S.tick = 0;
    S.deathTick = -1;
    S.completed = false;
    S.lastInput = -1;
}

void stop() {
    S.mode = Mode::Idle;
    S.feed = nullptr;
    S.sub.clear();
    if (auto pl = PlayLayer::get()) setGameSubsteps(pl, true);
}

void finishRecording(int end) {
    S.end = std::max(0, end) * kSub;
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
    auto cbf = Loader::get()->getLoadedMod("syzzi.click_between_frames");
    if (cbf && !cbf->getSettingValue<bool>("soft-toggle")) {
        FLAlertLayer::create("FilipHov FC", "Turn the <cr>Click Between Frames</c> mod off first "
            "(its Soft Toggle setting).", "OK")->show();
        return false;
    }
    return true;
}

void startRecording(PlayLayer* pl) {
    S.macro.clear();
    S.macro.reserve(2048);
    S.end = 0;
    S.scan.results.clear();
    S.imported = false;
    restart(pl);
    S.mode = Mode::Recording;
}

// The macro as it will be replayed, and its end.
void prepareMacro() {
    S.play = opt<bool>("cbf") ? S.macro : snap(S.macro);
    if (S.imported) S.end = S.play.back().tick + num("horizon") * kSub;
}

void startScan(PlayLayer* pl) {
    // shortcut: every trial replays from the level start, so cost grows with length squared.
    // Checkpoint restore would be faster but is not exact in GD; add it with a practice fix.
    prepareMacro();
    S.scan.start(S.play, S.end, num("scan-range") * kSub, num("horizon") * kSub, opt<bool>("deep-scan"),
        opt<bool>("cbf") ? 1 : kSub);
    S.mode = Mode::Scanning;
    S.feed = &S.scan.replay;
    restart(pl);
}

void startPlayback(PlayLayer* pl) {
    prepareMacro();
    S.mode = Mode::Playing;
    S.feed = &S.play;
    restart(pl);
}

void importMacro() {
    async::spawn(file::pick(file::PickMode::OpenFile, file::FilePickOptions {
        .filters = { file::FilePickOptions::Filter {
            .description = "Macros (.gdr .gdr2 .json .cml)",
            .files = { "*.gdr", "*.gdr2", "*.json", "*.cml" },
        }}
    }), [](Result<std::optional<asp::fs::Path>> picked) {
        if (!picked.isOk() || !picked.unwrap().has_value()) return;
        auto fail = [](std::string_view why) {
            FLAlertLayer::create("Import failed", std::string(why), "OK")->show();
        };
        auto bytes = file::readBinary(*picked.unwrap());
        if (!bytes.isOk()) return fail("Cannot read the file.");
        auto const data = std::move(bytes).unwrap();
        try {
            auto macro = readMacro(data, [](Bytes in) {
                unsigned char* out = nullptr;
                int size = ZipUtils::ccInflateMemory(const_cast<unsigned char*>(in.data()),
                    static_cast<unsigned>(in.size()), &out);
                if (size <= 0 || !out) throw std::runtime_error("Cannot unpack the file");
                std::vector<uint8_t> result(out, out + size);
                free(out);
                return result;
            });
            // Bots disagree on which tick is the first; this shifts the whole macro.
            for (auto& in : macro) in.tick = std::max(0, in.tick + num("import-offset") * kSub);
            stop();
            S.macro = std::move(macro);
            S.imported = true;
            S.scan.results.clear();
            Notification::create(fmt::format("Imported {} inputs", S.macro.size()))->show();
        }
        catch (std::exception const& e) { fail(e.what()); }
    });
}

// Called after every game update while replaying.
void evaluate(PlayLayer* pl) {
    if (S.mode == Mode::Playing) {
        if (S.deathTick >= 0 || S.completed || S.tick >= S.end / kSub) stop();
    }
    else if (S.mode == Mode::Scanning) {
        // The end of a trial is its goal tick, or level completion.
        int goal = S.scan.goal / kSub;
        bool died = S.deathTick >= 0 && S.deathTick <= goal;
        if (!died && !S.completed && S.tick < goal && S.deathTick < 0) return;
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
    if (S.msLabel) {
        int index = S.mode == Mode::Playing ? S.lastInput : S.mode == Mode::Scanning ? S.scan.lastDone : -1;
        bool show = S.unlocked && opt<bool>("enabled") && opt<bool>("show-ms-hz")
            && index >= 0 && index < static_cast<int>(S.scan.results.size()) && S.scan.results[index].done;
        S.msLabel->setVisible(show);
        if (show) S.msLabel->setString(msHzText(index).c_str());
    }
    ++S.frames;
    auto now = Clock::now();
    double elapsed = std::chrono::duration<double>(now - S.since).count();
    if (elapsed < 1.0 / num("update-hz")) return;
    S.fps = S.frames / elapsed;
    S.frames = 0;
    S.since = now;
    if (!S.hud) return;

    std::vector<Line> lines;
    if (S.unlocked && opt<bool>("enabled") && opt<bool>("show-counter")) {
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
                if (results[i].done && S.macro[i].down && !(results[i].capped && bucket(results[i]) <= rows))
                    ++counts[std::min(bucket(results[i]), rows + 1) - 1];
            for (int k = 0; k <= rows; ++k)
                lines.push_back({windowText((k < rows ? k + 1 : rows + 1) * kSub, k >= rows),
                    fmt::format("{}", counts[k]), colorful ? windowColor(k + 1) : textColor, 1.f, true, true});
        }
        if (opt<bool>("show-info")) {
            if (last) lines.push_back({"", fmt::format("Early {}  Late +{}", last->lo / double(kSub), last->hi / double(kSub)), dim, .7f});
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
    geode::Function<void()> m_unlocked;

    bool init(geode::Function<void()> onUnlock) {
        m_unlocked = std::move(onUnlock);
        if (!Popup::init(340.f, 190.f)) return false;
        this->setTitle("FilipHov FC");
        auto size = m_mainLayer->getContentSize();

        auto info = CCLabelBMFont::create("Enter your key. Once per game start.", "chatFont.fnt");
        info->setScale(0.6f);
        info->setPosition({size.width / 2, size.height - 55.f});
        m_mainLayer->addChild(info);

        m_input = TextInput::create(280.f, "Activation key");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setPosition({size.width / 2, size.height - 95.f});
        m_mainLayer->addChild(m_input);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        auto unlock = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Unlock"), [this](auto) {
            auto sha = [](std::string_view data) { return geode::sha256(data).toString(); };
            if (!validKey(m_input->getString(), std::time(nullptr), FC_SECRET, sha)) {
                FLAlertLayer::create("Error", "<cr>Wrong or expired key.</c>", "OK")->show();
                return;
            }
            S.unlocked = true;
            auto next = std::move(m_unlocked);
            this->onClose(nullptr);
            next();
        });
        unlock->setPosition({size.width / 2, 40.f});
        menu->addChild(unlock);
        auto paste = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Paste"), [this](auto) {
            m_input->setString(geode::utils::clipboard::read());
        });
        paste->setPosition({size.width * 0.18f, 40.f});
        menu->addChild(paste);
        auto get = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Get key"), [](auto) {
            if (*kSite) web::openLinkInBrowser(kSite);
            else FLAlertLayer::create("FilipHov FC", "The key website is not set in this build.", "OK")->show();
        });
        get->setPosition({size.width * 0.82f, 40.f});
        menu->addChild(get);
        return true;
    }

public:
    static ActivationPopup* create(geode::Function<void()> onUnlock) {
        auto ret = new ActivationPopup();
        if (ret->init(std::move(onUnlock))) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

class HubPopup : public Popup {
    PauseLayer* m_pause = nullptr;
    Hud* m_preview = nullptr;

    bool init(PauseLayer* pause) {
        if (!Popup::init(440.f, 250.f)) return false;
        // No open animation: it would override the window size setting.
        m_noElasticity = true;
        m_mainLayer->setScale(real("window-scale"));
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
        float x = size.width * 0.15f;
        button("Record", {x, 185.f}, [this] { this->run(startRecording, false); });
        button("Scan", {x, 150.f}, [this] { this->run(startScan, true); });
        button("Play", {x, 115.f}, [this] { this->run(startPlayback, true); });
        button("Stop", {x, 80.f}, [] {
            if (S.mode == Mode::Recording) finishRecording(S.tick);
            else stop();
            clearRings();
        });
        float mid = size.width * 0.42f;
        button("Import macro", {mid, 185.f}, [] { importMacro(); });
        auto toggle = [&](char const* name, char const* key, float y) {
            auto text = [name, key] { return fmt::format("{}: {}", name, opt<bool>(key) ? "ON" : "OFF"); };
            auto spr = ButtonSprite::create(text().c_str());
            spr->setScale(0.7f);
            auto item = CCMenuItemExt::createSpriteExtra(spr, [spr, key, text](auto) {
                Mod::get()->setSettingValue<bool>(key, !opt<bool>(key));
                spr->setString(text().c_str());
            });
            item->setPosition({mid, y});
            menu->addChild(item);
        };
        toggle("CBF", "cbf", 150.f);
        toggle("ms / Hz", "show-ms-hz", 115.f);
        button("Settings", {x, 45.f}, [] { openSettingsPopup(Mod::get()); });
        button("Reset settings", {mid, 45.f}, [] {
            createQuickPopup("Reset", "Restore all default settings?", "Cancel", "Reset", [](auto, bool yes) {
                if (!yes) return;
                for (auto const& key : Mod::get()->getSettingKeys())
                    if (auto setting = Mod::get()->getSetting(key)) setting->reset();
            });
        });

        auto caption = CCLabelBMFont::create("Style preview", "goldFont.fnt");
        caption->setScale(0.5f);
        caption->setPosition({size.width * 0.78f, 190.f});
        m_mainLayer->addChild(caption);
        m_preview = Hud::create();
        m_preview->setPosition({size.width * 0.65f, 172.f});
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
                lines.push_back({"Last", windowText(3 * kSub, false), color(3), 1.4f, true});
            if (opt<bool>("show-rows"))
                for (int k = 1; k <= 3; ++k)
                    lines.push_back({windowText(k * kSub, false), fmt::format("{}", k * 3 - 1), color(k), 1.f, true});
            if (opt<bool>("show-info")) lines.push_back({"", "Early -1  Late +1", dim, .7f});
            if (opt<bool>("show-fps"))
                lines.push_back({"", fmt::format("FPS {:.{}f}", 240.0, num("precision")), dim, .7f});
        }
        m_preview->show(lines);
    }

    void run(void (*action)(PlayLayer*), bool needsMacro) {
        auto pl = PlayLayer::get();
        if (!pl || !ready(pl)) return;
        if (needsMacro && S.mode == Mode::Recording) finishRecording(S.tick);
        if (needsMacro && S.macro.empty()) {
            FLAlertLayer::create("FilipHov FC", "Record a run or import a macro first.", "OK")->show();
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

// Applies one replayed input.
void feedInput(GJBaseGameLayer* layer, Input const& in) {
    S.passThrough = true;
    layer->handleButton(in.down, in.button, in.p1);
    S.passThrough = false;
}

// PlayerObject::resetCollisionLog is inlined on Windows (as in Click Between Frames, MIT).
void resetCollisionLog(PlayerObject* p) {
    p->m_collisionLogTop->removeAllObjects();
    p->m_collisionLogBottom->removeAllObjects();
    p->m_collisionLogLeft->removeAllObjects();
    p->m_collisionLogRight->removeAllObjects();
    p->m_lastCollisionTop = p->m_lastCollisionBottom = -1;
    p->m_lastCollisionLeft = p->m_lastCollisionRight = -1;
}

bool splitting = false;
struct Rest { PlayerObject* player; float dt; CCPoint from; };
std::vector<Rest> rests;  // what updateRotation still owes each split player

// Splits one physics tick at each sub-tick input, following Click Between Frames (MIT, theyareonit).
class $modify(FCPlayer, PlayerObject) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (splitting || !pl) return PlayerObject::update(dt);
        bool dual = pl->m_gameState.m_isDualMode;
        // Player 2 was already advanced together with player 1.
        if (dual && this == pl->m_player2 && std::ranges::any_of(rests, [this](Rest const& r) { return r.player == this; }))
            return;
        if (this != pl->m_player1 || S.sub.empty()) return PlayerObject::update(dt);

        std::array<PlayerObject*, 2> players{pl->m_player1, dual ? pl->m_player2 : nullptr};
        std::array<bool, 2> ground{};
        std::array<CCPoint, 2> from{};
        for (int i = 0; i < 2; ++i)
            if (players[i]) { ground[i] = players[i]->m_isOnGround; from[i] = players[i]->getPosition(); }

        splitting = true;
        auto inputs = std::move(S.sub);
        S.sub.clear();
        float done = 0.f;
        for (size_t k = 0; k <= inputs.size(); ++k) {
            bool last = k == inputs.size();
            float to = last ? 1.f : static_cast<float>(inputs[k].tick % kSub) / kSub;
            float part = dt * (to - done);
            done = to;
            for (int i = 0; i < 2; ++i) {
                auto p = players[i];
                if (!p || p->m_isDead) continue;
                if (part > 0.f) {
                    p->PlayerObject::update(part);
                    if (!last) {
                        if (k == 0 && ((p->m_yVelocity < 0) ^ p->m_isUpsideDown)) p->m_isOnGround = ground[i];
                        pl->checkCollisions(p, p->m_isOnSlope && !p->m_isDart ? dt : 0.f, true);
                        p->updateRotation(part);
                        resetCollisionLog(p);
                    }
                }
                if (last) rests.push_back({p, part, from[i]});
            }
            if (!last) feedInput(pl, inputs[k]);
        }
        splitting = false;
    }

    void updateRotation(float dt) {
        auto it = std::ranges::find_if(rests, [this](Rest const& r) { return r.player == this; });
        if (splitting || it == rests.end()) return PlayerObject::updateRotation(dt);
        PlayerObject::updateRotation(it->dt);
        m_lastPosition = it->from;
        rests.erase(it);
    }
};

class $modify(FCGameLayer, GJBaseGameLayer) {
    void update(float dt) {
        if (!isPlayLayer(this)) return GJBaseGameLayer::update(dt);
        auto pl = PlayLayer::get();
        if (S.mode == Mode::Scanning) {
            auto until = Clock::now() + std::chrono::milliseconds(num("scan-budget"));
            do {
                // 8 ticks per call: half the visual work of a 60 FPS step, same physics.
                GJBaseGameLayer::update(1.f / 30.f);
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
        rests.clear();
        // The player update that should have consumed these never ran: apply them now.
        for (auto const& in : S.sub) feedInput(this, in);
        S.sub.clear();
        while (S.feed && S.next < S.feed->size() && (*S.feed)[S.next].tick / kSub <= S.tick) {
            auto const in = (*S.feed)[S.next];
            if (in.tick % kSub && in.tick / kSub == S.tick) S.sub.push_back(in);
            else feedInput(this, in);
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
            if (S.mode == Mode::Recording && !S.resetting) {
                int tick = S.inCommands ? S.tick : m_gameState.m_currentProgress;
                S.macro.push_back({tick * kSub, button, down, isPlayer1});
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
        S.hud = Hud::create();
        S.hud->setVisible(false);
        this->addChild(S.hud, 1000);
        S.msLabel = CCLabelBMFont::create("", "bigFont.fnt");
        S.msLabel->setScale(0.4f);
        S.msLabel->setPosition({CCDirector::get()->getWinSize().width / 2, 14.f});
        S.msLabel->setVisible(false);
        this->addChild(S.msLabel, 1000);
        return true;
    }

    void resetLevel() {
        rests.clear();
        // Recording survives deaths: rewind to the checkpoint the game restores.
        if (!S.passThrough && S.mode == Mode::Recording) {
            S.resetting = true;
            PlayLayer::resetLevel();
            S.resetting = false;
            S.tick = m_gameState.m_currentProgress;
            S.deathTick = -1;
            rewind(S.macro, S.tick * kSub, [this](int button, bool p1) {
                auto player = p1 || !m_gameState.m_isDualMode ? m_player1 : m_player2;
                return player->m_holdingButtons[button];
            });
            S.lastInput = static_cast<int>(S.macro.size()) - 1;
            return;
        }
        // A restart by the player cancels a scan or playback.
        if (!S.passThrough && S.deathTick < 0) stop();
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
        S.msLabel = nullptr;
        rests.clear();
        PlayLayer::onQuit();
    }
};

class $modify(FCPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = CCMenu::create();
        auto win = CCDirector::get()->getWinSize();
        menu->setPosition({win.width * real("icon-x") / 100.f, win.height * real("icon-y") / 100.f});
        auto spr = ButtonSprite::create("FC");
        spr->setScale(real("icon-scale"));
        menu->addChild(CCMenuItemExt::createSpriteExtra(spr, [this](auto) {
            if (S.unlocked) HubPopup::create(this)->show();
            else ActivationPopup::create([this] { HubPopup::create(this)->show(); })->show();
        }));
        this->addChild(menu, 20);
    }
};

$on_game(Loaded) {
    listenForKeybindSettingPresses("toggle-key", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && S.unlocked)
            Mod::get()->setSettingValue<bool>("show-counter", !opt<bool>("show-counter"));
    });
}
