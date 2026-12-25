#include "receiver.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iostream>

#include "aligner.hpp"
#include "identify_input.hpp"
#include "ndi_input.hpp"
#include "synthetic_input.hpp"

using nlohmann::json;

namespace mosaic::rx {

static double median(std::deque<double> v) {
    if (v.empty()) return 0;
    auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

std::string localTime(std::chrono::system_clock::time_point t) {
    std::time_t secs = std::chrono::system_clock::to_time_t(t);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &secs);
#else
    localtime_r(&secs, &tm);
#endif
    char day[32], out[48];
    std::strftime(day, sizeof day, "%Y-%m-%d %H:%M:%S", &tm);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count() % 1000;
    std::snprintf(out, sizeof out, "%s.%03d", day, static_cast<int>(ms));
    return out;
}

// This many of a display's presents (~5 s at 30 fps) without Windows naming one as on screen: the
// display can't be measured.
constexpr uint64_t kUntimed = 150;

// Pictures of inputs taken straight from the network have no engine frame id. All those picked in
// the same pass get the same number, with this bit set, so that displays can still be compared
// with each other and never with one showing an engine frame.
constexpr uint64_t kDirectId = 1ull << 62;
static bool isDirect(uint64_t id) { return id & kDirectId; }

// An input that sent nothing for this long has stopped: the engine's picture takes over.
constexpr auto kDirectLost = std::chrono::milliseconds(1500);

static WindowSpec rectFrom(const json& j, WindowSpec def) {
    if (!j.is_object()) return def;
    return {j.value("x", def.x), j.value("y", def.y), j.value("w", def.w), j.value("h", def.h)};
}

void from_json(const json& j, ReceiverConfig& c) {
    c.lagFrames = std::clamp(j.value("lagFrames", c.lagFrames), 0, 30);
    c.lostAfterMs = std::clamp(j.value("lostAfterMs", c.lostAfterMs), 50, 10000);
    c.flashTest = j.value("flashTest", c.flashTest);
    c.plainScaling = j.value("plainScaling", c.plainScaling);
    c.probe = j.value("probe", c.probe);
    c.compensate = j.value("compensate", c.compensate);
    c.bufferMs = std::clamp(j.value("bufferMs", c.bufferMs), 0, 1000);
    c.displays.clear();
    int n = 0;
    for (auto& d : j.value("displays", json::array())) {
        DisplayConfig dc;
        dc.index = d.value("index", ++n);
        dc.stream = d.value("stream", "");
        dc.label = d.value("label", "");
        dc.window = rectFrom(d.value("window", json::object()), dc.window);
        dc.tile = rectFrom(d.value("tile", json::object()), dc.tile);
        if (d.contains("crop") && d.at("crop").is_object()) {
            const auto& cr = d.at("crop");
            dc.cropX = std::clamp(cr.value("x", 0.0), 0.0, 0.99);
            dc.cropY = std::clamp(cr.value("y", 0.0), 0.0, 0.99);
            dc.cropW = std::clamp(cr.value("w", 1.0), 0.01, 1.0 - dc.cropX);
            dc.cropH = std::clamp(cr.value("h", 1.0), 0.01, 1.0 - dc.cropY);
        }
        dc.hold = std::clamp(d.value("hold", -1), -1, kPictureHistory - 2);
        dc.synthetic = d.value("synthetic", json::object());
        dc.identify = d.value("identify", json::object());
        if (d.contains("direct") && d.at("direct").is_object()) {
            const auto& di = d.at("direct");
            dc.directFps = std::clamp(di.value("fps", dc.directFps), 1.0, 240.0);
            dc.directDelayMs = std::clamp(di.value("delayMs", dc.directDelayMs), 0, 1500);
            dc.directGpuDecode = di.value("gpuDecode", false);
            for (auto& y : di.value("layers", json::array())) {
                DirectLayer l;
                l.stream = y.value("stream", "");
                l.synthetic = y.value("synthetic", json::object());
                l.x = std::clamp(y.value("x", 0.0), 0.0, 1.0), l.y = std::clamp(y.value("y", 0.0), 0.0, 1.0);
                l.w = std::clamp(y.value("w", 1.0), 0.0, 1.0 - l.x), l.h = std::clamp(y.value("h", 1.0), 0.0, 1.0 - l.y);
                const json cr = y.value("crop", json::object());
                l.cx = std::clamp(cr.value("x", 0.0), 0.0, 0.999), l.cy = std::clamp(cr.value("y", 0.0), 0.0, 0.999);
                l.cw = std::clamp(cr.value("w", 1.0), 0.001, 1.0 - l.cx), l.ch = std::clamp(cr.value("h", 1.0), 0.001, 1.0 - l.cy);
                if (l.stream.empty() || l.w <= 0 || l.h <= 0) continue;
                dc.direct.push_back(l);
            }
        }
        c.displays.push_back(dc);
    }
}

json to_json(const ReceiverConfig& c) {
    json displays = json::array();
    for (auto& d : c.displays) {
        displays.push_back({{"index", d.index},
                            {"stream", d.stream},
                            {"label", d.label},
                            {"window", {{"x", d.window.x}, {"y", d.window.y}, {"w", d.window.w}, {"h", d.window.h}}},
                            {"tile", {{"x", d.tile.x}, {"y", d.tile.y}, {"w", d.tile.w}, {"h", d.tile.h}}},
                            {"crop", {{"x", d.cropX}, {"y", d.cropY}, {"w", d.cropW}, {"h", d.cropH}}},
                            {"hold", d.hold},
                            {"synthetic", d.synthetic},
                            {"identify", d.identify}});
        if (d.direct.empty()) continue;
        json layers = json::array();
        for (auto& l : d.direct) {
            layers.push_back({{"stream", l.stream}, {"x", l.x}, {"y", l.y}, {"w", l.w}, {"h", l.h}, {"crop", {{"x", l.cx}, {"y", l.cy}, {"w", l.cw}, {"h", l.ch}}}});
            if (!l.synthetic.empty()) layers.back()["synthetic"] = l.synthetic;
        }
        displays.back()["direct"] = {{"fps", d.directFps}, {"delayMs", d.directDelayMs}, {"gpuDecode", d.directGpuDecode}, {"layers", layers}};
    }
    return {{"displays", displays}, {"lagFrames", c.lagFrames}, {"lostAfterMs", c.lostAfterMs}, {"flashTest", c.flashTest}, {"plainScaling", c.plainScaling}, {"compensate", c.compensate}, {"bufferMs", c.bufferMs}};
}

static std::unique_ptr<FrameInput> makeSynthetic(const json& o) {
    SyntheticOptions s;
    s.width = o.value("width", s.width);
    s.height = o.value("height", s.height);
    s.fps = o.value("fps", s.fps);
    s.delayMs = o.value("delayMs", s.delayMs);
    s.jitterMs = o.value("jitterMs", s.jitterMs);
    s.dropEvery = o.value("dropEvery", s.dropEvery);
    s.stallAtS = o.value("stallAtS", s.stallAtS);
    s.stallForS = o.value("stallForS", s.stallForS);
    s.stallLate = o.value("stallLate", s.stallLate);
    s.colour = o.value("colour", s.colour);
    s.quadrants = o.value("quadrants", s.quadrants);
    s.as = o.value("as", s.as);
    s.sends = o.value("sends", s.sends);
    s.wrongConnects = o.value("wrongConnects", s.wrongConnects);
    return std::make_unique<SyntheticInput>(s);
}

static std::unique_ptr<FrameInput> makeInput(const DisplayConfig& d, std::string& error) {
    if (d.stream == "synthetic") return makeSynthetic(d.synthetic);
    if (d.stream == "identify") {
        // Drawn at half the window's size (sharp enough for big letters, a quarter of the memory).
        const json& o = d.identify;
        IdentifyOptions s;
        bool whole = d.tile.w <= 0 || d.tile.h <= 0;
        s.width = std::clamp((whole ? d.window.w : d.tile.w) / 2, 64, 4096);
        s.height = std::clamp((whole ? d.window.h : d.tile.h) / 2, 64, 4096);
        s.big = o.value("big", std::to_string(d.index));
        s.lines = o.value("lines", std::vector<std::string>{});
        s.colour = o.value("colour", identifyColour(d.index - 1));
        return std::make_unique<IdentifyInput>(s);
    }
    if (d.stream == "blank") {
        // A screen switched off from the control panel: black, while the PC and its other screens
        // carry on. (A monitor that can't be powered down by itself.)
        IdentifyOptions s;
        s.width = s.height = 64;
        s.colour = 0xFF000000;
        s.plain = true;
        return std::make_unique<IdentifyInput>(s);
    }
    return createNdiInput(d.stream, error);
}

// Frames a stream's queue keeps: its delay's worth at up to 60 fps, plus the usual few.
static size_t roomFor(int delayMs, const mosaic::FramePacer& pacer) {
    return static_cast<size_t>(3 + pacer.held()) + static_cast<size_t>(std::ceil(delayMs * 60.0 / 1000.0));
}

Receiver::Receiver(PresenterFactory factory) : factory_(std::move(factory)), thread_([this] { loop(); }) {}

Receiver::~Receiver() {
    stop_ = true;
    thread_.join();
}

void Receiver::setConfig(const ReceiverConfig& c) {
    std::lock_guard lock(configMutex_);
    config_ = c;
    configDirty_ = true;
}

ReceiverConfig Receiver::config() const {
    std::lock_guard lock(configMutex_);
    return config_;
}

json Receiver::status() const {
    std::lock_guard lock(statusMutex_);
    return status_;
}

void Receiver::loop() {
    presenter_ = factory_(presenterError_);
    if (!presenter_) {
        std::cerr << "[receiver] no presenter: " << presenterError_ << "\n";
        std::lock_guard lock(statusMutex_);
        status_ = {{"ok", false}, {"error", presenterError_}};
        return;
    }
    while (!stop_) {
        {
            std::unique_lock lock(configMutex_);
            if (configDirty_) {
                wanted_ = config_;
                configDirty_ = false;
                lock.unlock();
                wantedNew_ = true;
                wantedAt_ = Clock::now();
                retryAt_ = {};
                retryWait_ = std::chrono::seconds(10);
            }
        }
        steer();
        auto waitStart = Clock::now();
        presenter_->waitForRefresh();
        waitMs_ = std::chrono::duration<double, std::milli>(Clock::now() - waitStart).count();
        frame();
    }
    streams_.clear();
    warming_.clear();
    closing_.clear();
    presenter_.reset();
}

bool Receiver::wantsDirect(const ReceiverConfig& c) {
    return std::any_of(c.displays.begin(), c.displays.end(), [](auto& d) { return !d.direct.empty(); });
}

// The streams the displays need, with those that can taking their inputs themselves or not.
std::vector<Receiver::Need> Receiver::needs(const ReceiverConfig& c, bool direct) {
    std::vector<Need> out;
    for (auto& d : c.displays) {
        if (direct && !d.direct.empty()) {
            for (auto& l : d.direct) out.push_back({"direct:" + (l.stream == "synthetic" ? "synthetic:" + l.synthetic.dump() : l.stream), &d, &l});
            continue;
        }
        std::string key = d.stream == "synthetic" ? "synthetic:" + d.synthetic.dump()
                          : d.stream == "identify" ? "identify:" + std::to_string(d.index) + ":" + std::to_string(d.window.w) + "x" + std::to_string(d.window.h) + d.identify.dump()
                          : d.stream;
        out.push_back({key, &d, nullptr});
    }
    return out;
}

Receiver::Stream Receiver::connect(const Need& n, int bufferMs) {
    Stream s;
    s.name = n.key;
    s.direct = n.layer != nullptr;
    if (n.layer) {
        s.delayMs = n.display->directDelayMs;
        s.input = n.layer->stream == "synthetic" ? makeSynthetic(n.layer->synthetic) : createNdiInput(n.layer->stream, s.error, n.display->directGpuDecode);
    } else if (!n.display->stream.empty()) {
        s.input = makeInput(*n.display, s.error);
    } else {
        s.error = "no stream assigned";
    }
    if (s.input) s.input->queue().setCapacity(roomFor(s.direct ? s.delayMs : bufferMs, s.pacer));
    return s;
}

Receiver::Stream* Receiver::find(const std::string& key) {
    for (auto* list : {&streams_, &warming_})
        for (auto& s : *list)
            if (s.name == key) return &s;
    return nullptr;
}

// Connects to what isn't connected yet, off screen.
void Receiver::warm(const std::vector<Need>& list) {
    for (auto& n : list)
        if (!find(n.key)) warming_.push_back(connect(n, wanted_.bufferMs));
}

// Whether every one of these has a picture to show right now.
bool Receiver::ready(const std::vector<Need>& list, std::string* missing) {
    const auto now = Clock::now();
    // A PC's other screens, which only ever show the engine's streams, don't hold these up.
    const bool some = std::any_of(list.begin(), list.end(), [](auto& n) { return !n.display->direct.empty(); });
    for (auto& n : list) {
        if (some && n.display->direct.empty()) continue;
        Stream* s = find(n.key);
        bool ok = false;
        if (s && s->input) {
            const auto& q = s->input->queue();
            const bool still = n.display->stream == "identify" || n.display->stream == "blank";
            const bool fresh = q.received() > 0 && (still || now - q.lastArrival() < kDirectLost);
            if (n.layer) ok = fresh && q.dueAt(now - std::chrono::milliseconds(s->delayMs)).second > 0;
            else ok = fresh && (still || now - q.firstArrival() > std::chrono::milliseconds(wanted_.bufferMs + 50));
        }
        if (ok) continue;
        if (missing) *missing = n.layer ? n.layer->stream : n.display->stream;
        return false;
    }
    return true;
}

// Closing an NDI connection can take a tenth of a second: not while the screens wait.
void Receiver::discard(std::vector<Stream> old) {
    std::erase_if(closing_, [](auto& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    std::erase_if(old, [](auto& s) { return !s.input; });
    if (old.empty()) return;
    auto held = std::make_shared<std::vector<Stream>>(std::move(old));
    closing_.push_back(std::async(std::launch::async, [held] { held->clear(); }));
}

// Decides, every pass, what the displays show: what was last asked for, from the inputs themselves
// where that is wanted and works, else from the engine.
void Receiver::steer() {
    const auto now = Clock::now();
    const bool want = wantsDirect(wanted_);
    if (wantedNew_) {
        if (!want && !direct_) {
            // Nothing but the engine's streams, before and after: at once, as always.
            wantedNew_ = false;
            apply(wanted_, false);
            return;
        }
        // What is on screen stays until the new picture is there, the inputs' own if they come soon.
        const auto waited = now - wantedAt_;
        const auto own = needs(wanted_, true), engine = needs(wanted_, false);
        if (want) warm(own);
        warm(engine);
        const bool first = active_.displays.empty();
        // An input still playing beats a black screen while the engine's picture is slow to come.
        const auto patience = direct_ && ready(needs(active_, true)) ? std::chrono::seconds(15) : std::chrono::seconds(4);
        const bool ownReady = want && !first && ready(own);
        if (!ownReady && !first && waited < patience && !(ready(engine) && (!want || waited > std::chrono::milliseconds(1500)))) return;
        wantedNew_ = false;
        readySince_ = {};
        directNote_ = "waiting for its inputs";
        apply(wanted_, ownReady);
        return;
    }
    if (!want) return;
    std::string missing;
    if (direct_) {
        if (ready(needs(active_, true), &missing)) {
            if (!warming_.empty()) discard(std::move(warming_)), warming_.clear();  // all is well: let go of the engine's picture
            if (now - directSince_ > std::chrono::minutes(2)) retryWait_ = std::chrono::seconds(10);
            return;
        }
        warm(needs(active_, false));
        if (!ready(needs(active_, false))) return;  // nothing better to show
        directNote_ = missing + " stopped arriving here";
        ++directFallbacks_;
        std::cerr << "[receiver] " << localTime() << " " << directNote_ << ": showing the media server's picture; trying again in " << retryWait_.count() << " s\n";
        retryAt_ = now + retryWait_;
        retryWait_ = std::min(retryWait_ * 2, std::chrono::seconds(300));
        readySince_ = {};
        apply(active_, false);
        return;
    }
    if (now < retryAt_) return;
    const auto own = needs(active_, true);
    warm(own);
    if (!ready(own, &missing)) {
        readySince_ = {};
        directNote_ = "waiting for " + missing;
        return;
    }
    if (readySince_ == Clock::time_point{}) readySince_ = now;
    if (now - readySince_ >= std::chrono::seconds(1)) apply(active_, true);
}

// New displays: inputs for streams that are still used carry on (no reconnect); windows are rebuilt
// if the screens changed. `direct`: the displays that can show their inputs themselves do.
void Receiver::apply(const ReceiverConfig& given, bool direct) {
    const ReceiverConfig c = given;  // it may be active_, which changes below
    std::vector<Stream> next;
    displayStream_.clear();
    displayLayers_.assign(c.displays.size(), {});
    for (auto& n : needs(c, direct)) {
        auto have = std::find_if(next.begin(), next.end(), [&](auto& s) { return s.name == n.key; });
        if (have == next.end()) {
            Stream* old = find(n.key);
            next.push_back(old && old->input ? std::move(*old) : connect(n, c.bufferMs));
            next.back().name = n.key;
            next.back().delayMs = n.layer ? n.display->directDelayMs : 0;
            have = next.end() - 1;
        }
        const int index = static_cast<int>(have - next.begin());
        const size_t display = static_cast<size_t>(n.display - c.displays.data());
        if (displayStream_.size() <= display) displayStream_.push_back(index);
        if (n.layer) displayLayers_[display].push_back(index);
    }
    // Not on screen now: what a change back or forth still needs is kept connected, the rest let go.
    std::vector<Stream> keep, old;
    const auto later = !direct && wantsDirect(c) && Clock::now() >= retryAt_ ? needs(c, true) : std::vector<Need>{};
    for (auto* list : {&streams_, &warming_})
        for (auto& s : *list) {
            if (!s.input) continue;
            bool wanted = std::any_of(later.begin(), later.end(), [&](auto& n) { return n.key == s.name; });
            (wanted ? keep : old).push_back(std::move(s));
        }
    warming_ = std::move(keep);
    discard(std::move(old));
    streams_ = std::move(next);
    if (direct && !direct_) directSince_ = Clock::now(), directNote_.clear();
    if (direct != direct_ && wantsDirect(c))
        std::cerr << "[receiver] " << localTime() << (direct ? " the inputs are taken straight from the network now\n" : " the media server's picture is shown now\n");
    direct_ = direct;
    nextDirect_ = {};
    pickNow_ = true;
    for (auto& s : streams_) {
        s.shownHold = nullptr;  // textures are per stream index: upload again
        s.history.clear();
        s.gen = 0;
        if (s.input) s.input->queue().setCapacity(roomFor(s.direct ? s.delayMs : c.bufferMs, s.pacer));
    }

    // One window per distinct monitor rectangle; displays sharing one become tiles of it.
    std::vector<WindowSpec> windows;
    tiles_.clear();
    tileDisplay_.clear();
    for (size_t i = 0; i < c.displays.size(); ++i) {
        const auto& d = c.displays[i];
        auto w = std::find_if(windows.begin(), windows.end(), [&](auto& x) { return x.x == d.window.x && x.y == d.window.y && x.w == d.window.w && x.h == d.window.h; });
        if (w == windows.end()) windows.push_back(d.window), w = windows.end() - 1;
        TileDraw t;
        t.window = static_cast<int>(w - windows.begin());
        tileDisplay_.push_back(i);
        bool whole = d.tile.w <= 0 || d.tile.h <= 0;
        t.x = whole ? 0 : d.tile.x;
        t.y = whole ? 0 : d.tile.y;
        t.w = whole ? d.window.w : d.tile.w;
        t.h = whole ? d.window.h : d.tile.h;
        t.stream = displayStream_[i];
        t.cx = d.cropX;
        t.cy = d.cropY;
        t.cw = d.cropW;
        t.ch = d.cropH;
        if (displayLayers_[i].empty()) {
            tiles_.push_back(t);
            continue;
        }
        tileDisplay_.pop_back();
        for (size_t k = 0; k < d.direct.size(); ++k) {
            // Edges are rounded, not sizes, so that inputs side by side meet.
            const auto& l = d.direct[k];
            TileDraw u = t;
            const int x1 = static_cast<int>(std::lround((l.x + l.w) * t.w)), y1 = static_cast<int>(std::lround((l.y + l.h) * t.h));
            u.x = t.x + static_cast<int>(std::lround(l.x * t.w));
            u.y = t.y + static_cast<int>(std::lround(l.y * t.h));
            u.w = t.x + x1 - u.x;
            u.h = t.y + y1 - u.y;
            if (u.w <= 0 || u.h <= 0) continue;
            u.stream = displayLayers_[i][k];
            u.cx = l.cx, u.cy = l.cy, u.cw = l.cw, u.ch = l.ch;
            tiles_.push_back(u);
            tileDisplay_.push_back(i);
        }
    }
    // The windows are only made again when the screens changed. A change of streams alone (another
    // layout, a preset, identify off) keeps them, with what each display was measured to need:
    // making them again blanks the screens, and the hold-back that keeps the displays in step
    // takes several seconds to measure again, during which they'd be a refresh apart.
    auto sameRect = [](const WindowSpec& a, const WindowSpec& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; };
    bool sameWindows = windows.size() == windowSpecs_.size() && std::equal(windows.begin(), windows.end(), windowSpecs_.begin(), sameRect);
    presenter_->clearPictures();
    if (!sameWindows) {
        std::string error;
        if (!presenter_->configure(windows, error)) std::cerr << "[receiver] " << error << "\n";
        ++windowRebuilds_;
        // A screen that is still there keeps its hold-back; the measurements start over.
        std::vector<WindowTrack> next(windows.size());
        for (size_t w = 0; w < windows.size(); ++w)
            for (size_t k = 0; k < windowSpecs_.size() && k < windows_.size(); ++k)
                if (sameRect(windows[w], windowSpecs_[k])) next[w].hold = windows_[k].hold;
        windows_ = std::move(next);
        windowSpecs_ = windows;
    } else {
        for (auto& tr : windows_) tr.lastFrameId = tr.frameId = 0;
    }
    // Hold-backs set by hand apply at once. One no longer set goes back to what is measured (none
    // where nothing can be).
    for (size_t w = 0; w < windows_.size(); ++w) {
        int manual = -1;
        for (size_t i = 0; i < tiles_.size() && manual < 0; ++i)
            if (tiles_[i].window == static_cast<int>(w)) manual = c.displays[tileDisplay_[i]].hold;
        auto& tr = windows_[w];
        if (manual >= 0) tr.hold = manual;
        else if (tr.manualHold >= 0) tr.hold = 0;
        if (manual != tr.manualHold) tr.want = tr.wantCount = 0;
        tr.manualHold = manual;
    }
    presenter_->setProbe(c.probe);
    presenter_->setPlainScaling(c.plainScaling);
    windowStream_.assign(windows.size(), -1);
    drawn_.assign(windows.size(), UINT64_MAX);  // every window is drawn once
    tileGen_.clear();
    busySince_.assign(windows.size(), {});
    for (auto& t : tiles_)
        if (windowStream_[t.window] < 0) windowStream_[t.window] = t.stream;
    shownAt_.clear();
    streamGap_.assign(streams_.size(), {});
    lastPresent_ = {};  // rebuilding the windows isn't a freeze
    spreads_.clear();
    recentSpreads_.clear();
    active_ = c;
    target_ = 0;
    std::cerr << "[receiver] " << c.displays.size() << " display(s), " << streams_.size() << " stream(s), " << windows.size() << " window(s)\n";
}

void Receiver::frame() {
    auto now = Clock::now();
    const auto lost = std::chrono::milliseconds(active_.lostAfterMs);
    std::vector<StreamView> views(streams_.size());
    for (size_t i = 0; i < streams_.size(); ++i) {
        auto& s = streams_[i];
        if (!s.input) continue;
        auto& q = s.input->queue();
        if (!s.direct) {
            views[i].newest = q.newestId();
            if (views[i].newest) s.everSynced = true;
            views[i].synced = s.everSynced;
        }
        views[i].stale = q.lastArrival() == Clock::time_point{} || now - q.lastArrival() > lost;
        // Network freeze: nothing from the stream for over 100 ms (3 frames at 30 fps), logged once it sends again.
        auto last = q.lastArrival();
        if ((!s.everSynced && !s.direct) || last == Clock::time_point{} || i >= streamGap_.size()) continue;
        if (streamGap_[i] == Clock::time_point{}) {
            if (now - last > std::chrono::milliseconds(100)) streamGap_[i] = last;
        } else if (last > streamGap_[i]) {
            double ms = std::chrono::duration<double, std::milli>(last - streamGap_[i]).count();
            if (ms < (s.direct ? s.delayMs : active_.bufferMs)) ++gapsAbsorbed_;  // the buffer had enough frames in hand: not seen on screen
            else hiccup("network", ms, "no frames from " + s.name + " for " + std::to_string(std::lround(ms)) + " ms");
            streamGap_[i] = {};
        }
    }
    trackEngineClock(now);
    Choice c;
    if (active_.bufferMs > 0 && engineClockKnown_) {
        // Buffered: the frame due now is the newest the engine made at least `bufferMs` (plus the
        // fastest transit) ago. Every stream that has it shows it; one that doesn't (stalled for
        // longer than the buffer) shows its newest and counts as late.
        int64_t nowUs = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
        int64_t dueTimecode = (nowUs - engineOffsetUs_ - active_.bufferMs * 1000LL) * 10;
        uint64_t due = 0;
        for (size_t i = 0; i < streams_.size(); ++i)
            if (streams_[i].input && views[i].synced && !views[i].stale) due = std::max(due, streams_[i].input->queue().newestIdAtOrBefore(dueTimecode));
        c.show.assign(streams_.size(), 0);
        c.lagging.assign(streams_.size(), false);
        c.target = std::max(due, target_);
        const uint64_t pick = c.target ? c.target : 1;  // nothing due yet: nothing new (engine frame ids are larger)
        for (size_t i = 0; i < streams_.size(); ++i)
            if (views[i].synced && !views[i].stale) c.show[i] = pick;
    } else {
        c = chooseFrames(views, target_, static_cast<uint64_t>(active_.lagFrames));
    }
    target_ = c.target;

    // The inputs taken straight from the network: all get their next frame in the same pass, at the
    // canvas's rate, each from its own row of frames (engine/src/io/frame_pacer.hpp).
    const double hz = presenter_->refreshHz();
    bool pickDirect = false;
    double directFps = 60;
    if (direct_) {
        for (auto& d : active_.displays)
            if (!d.direct.empty()) directFps = std::min(d.directFps, hz);
        const auto step = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / directFps));
        const auto slack = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(0.5 / hz));
        pickDirect = pickNow_ || now + slack >= nextDirect_;
        if (pickDirect) {
            nextDirect_ = pickNow_ || nextDirect_ + step + slack < now ? now + step : nextDirect_ + step;
            ++directTick_;
        }
        pickNow_ = false;
    }

    uint64_t lo = UINT64_MAX, hi = 0;
    auto uploadStart = Clock::now();
    std::vector<RxFrame> fresh;
    std::vector<Upload> uploads;
    fresh.reserve(streams_.size());
    for (size_t i = 0; i < streams_.size(); ++i) {
        auto& s = streams_[i];
        if (!s.input) continue;
        std::optional<RxFrame> f;
        if (s.direct) {
            if (!pickDirect) continue;
            auto& q = s.input->queue();
            const auto [oldest, newest] = q.dueAt(now - std::chrono::milliseconds(s.delayMs));
            if (!newest) continue;
            const int room = s.pacer.held();
            const uint64_t want = s.pacer.pick(oldest, newest, q.rate(), directFps);
            if (s.pacer.held() != room) q.setCapacity(roomFor(s.delayMs, s.pacer));
            f = q.takeSeq(want);
            if (f) f->frameId = kDirectId | directTick_;
        } else {
            f = s.input->queue().takeUpTo(c.show[i]);
        }
        if (!f) continue;
        if (f->hold.get() != s.shownHold) {
            s.shownHold = f->hold.get();
            s.shownId = f->frameId;
            s.width = f->width;
            s.height = f->height;
            ++s.shown;
            s.history.push_back({now, ++s.gen, f->frameId});
            if (s.history.size() > static_cast<size_t>(kPictureHistory)) s.history.pop_front();
            windowHeldMs_ += std::chrono::duration<double, std::milli>(now - f->arrived).count();
            ++windowHeldCount_;
            fresh.push_back(std::move(*f));
            uploads.push_back({static_cast<int>(i), &fresh.back()});
        }
        // A stream catching up after a stall may only hold its old frame for a moment: it's late, not in step.
        bool inStep = views[i].synced && !views[i].stale && !c.lagging[i] && s.shownId + static_cast<uint64_t>(active_.lagFrames) >= c.target;
        if (views[i].synced && !views[i].stale && (c.lagging[i] || (c.target && s.shownId != c.target))) ++s.late;
        if (inStep) lo = std::min(lo, s.shownId), hi = std::max(hi, s.shownId);
    }
    presenter_->upload(uploads);
    lastUploadMs_ = std::chrono::duration<double, std::milli>(Clock::now() - uploadStart).count();
    windowUploadMs_ += lastUploadMs_;

    // Compensation: a display held back `hold` refreshes shows the picture that was newest that
    // long ago (half a refresh of slack absorbs loop jitter).
    const auto period = std::chrono::duration<double>(1.0 / presenter_->refreshHz());
    std::vector<TileDraw> draw = tiles_;
    // What each window would show (its tiles' pictures): only windows where that changed are
    // drawn and presented, so a refresh costs only the displays that change in it.
    std::vector<uint64_t> look(windows_.size(), 0);
    auto mix = [](uint64_t h, uint64_t v) { return (h ^ v) * 0x100000001b3ULL; };
    if (tileGen_.size() != draw.size()) tileGen_.assign(draw.size(), 0), tileSkipped_.assign(draw.size(), false);
    for (size_t k = 0; k < draw.size(); ++k) {
        auto& t = draw[k];
        if (t.window >= static_cast<int>(windows_.size())) continue;
        auto& win = windows_[t.window];
        uint64_t gen = 0;
        if (t.stream >= 0 && !streams_[t.stream].history.empty()) {
            const auto& s = streams_[t.stream];
            const auto holdBack = std::chrono::duration_cast<Clock::duration>(period * (win.hold - 0.5));
            size_t pick = 0;
            for (size_t j = 0; j < s.history.size(); ++j)
                if (win.hold == 0 || s.history[j].at + holdBack <= now) pick = j;
            // A held display more than a refresh behind (the loop fell behind) with a newer
            // picture due by the next refresh keeps what it shows and takes the newer one then,
            // instead of presenting a stale picture alongside the others' new one: presenting
            // every display in one refresh is what made the loop fall behind. Once only: a display
            // skipped last refresh takes what's due now.
            bool skip = false;
            if (win.hold > 0 && !tileSkipped_[k] && pick + 1 < s.history.size() && now - (s.history[pick].at + holdBack) > period &&
                s.history[pick + 1].at + holdBack <= now + period) {
                auto shown = std::find_if(s.history.begin(), s.history.end(), [&](auto& p) { return p.gen == tileGen_[k]; });
                if (shown != s.history.end()) pick = static_cast<size_t>(shown - s.history.begin()), skip = true;
            }
            tileSkipped_[k] = skip;
            t.back = static_cast<int>(s.gen - s.history[pick].gen);
            gen = s.history[pick].gen;
            if (windowStream_[t.window] == t.stream) win.frameId = s.history[pick].frameId;
        }
        look[t.window] = mix(mix(look[t.window], static_cast<uint64_t>(t.stream + 1)), gen);
        tileWant_.resize(draw.size());
        tileWant_[k] = gen;
    }
    // Flash test: a window goes white while it shows an engine frame divisible by 30.
    std::vector<bool> flash(windows_.size(), false);
    for (size_t w = 0; w < windows_.size() && active_.flashTest; ++w) flash[w] = windows_[w].frameId && (windows_[w].frameId & ~kDirectId) % 30 == 0;
    std::vector<bool> which(windows_.size(), false);
    for (size_t w = 0; w < windows_.size(); ++w) {
        look[w] = mix(look[w], flash[w] ? 1 : 0);
        which[w] = look[w] != drawn_[w];
    }
    // Budget: if presenting every window wanted would run past this refresh (so the next one is
    // missed and every display stutters), the held-back displays wait one refresh instead.
    auto presentStart = Clock::now();
    {
        double usedMs = std::chrono::duration<double, std::milli>(presentStart - now).count();
        int wanted = static_cast<int>(std::count(which.begin(), which.end(), true));
        if (wanted > 1 && usedMs + wanted * msPerWindow_ > 0.8 * 1000.0 / presenter_->refreshHz()) {
            for (size_t w = 0; w < windows_.size(); ++w)
                if (which[w] && windows_[w].hold > 0 && std::count(which.begin(), which.end(), true) > 1) which[w] = false, ++deferred_;
        }
    }
    presenter_->present(draw, flash, which);
    auto presentedAt = Clock::now();
    presentMs_ = std::chrono::duration<double, std::milli>(presentedAt - presentStart).count();
    screenSkipped_ = 0;
    auto timings = presenter_->timings();
    {
        int n = 0;
        for (size_t w = 0; w < timings.size(); ++w) n += timings[w].presented ? 1 : 0;
        if (n) msPerWindow_ = msPerWindow_ ? 0.9 * msPerWindow_ + 0.1 * (presentMs_ / n) : presentMs_ / n;  // what one window's present costs, smoothed
    }
    const double periodMs = 1000.0 / presenter_->refreshHz();
    for (size_t w = 0; w < windows_.size(); ++w) {
        if (!which[w]) continue;
        bool done = w < timings.size() && timings[w].presented;
        if (!done) {
            if (busySince_[w] == Clock::time_point{}) busySince_[w] = presentStart;
            continue;
        }
        drawn_[w] = look[w];
        for (size_t k = 0; k < draw.size(); ++k)
            if (draw[k].window == static_cast<int>(w)) tileGen_[k] = tileWant_[k];
        if (busySince_[w] != Clock::time_point{}) {
            // Its swap chain didn't take the new picture for a while (Windows / the GPU behind on that monitor).
            double ms = std::chrono::duration<double, std::milli>(presentedAt - busySince_[w]).count() + periodMs;
            if (ms >= 2.5 * periodMs) hiccup("wait", ms, "window " + std::to_string(w) + "'s screen didn't take a new picture for " + std::to_string(std::lround(ms)) + " ms");
            busySince_[w] = {};
        }
        ++windowPresentCount_;
    }
    trackTiming(timings);

    // Loop freeze: this pass (one per refresh, presenting whatever changed) came 2.5 refreshes or
    // more after the last one. The slowest step (if it took over a refresh) is what held it up.
    if (lastPresent_ != Clock::time_point{}) {
        double gap = std::chrono::duration<double, std::milli>(presentedAt - lastPresent_).count();
        if (gap >= 2.5 * periodMs) {
            std::pair<double, const char*> steps[] = {{waitMs_, "wait"}, {lastUploadMs_, "upload"}, {presentMs_, "present"}};
            auto slowest = *std::max_element(std::begin(steps), std::end(steps));
            char detail[160];
            std::snprintf(detail, sizeof detail, "no pass for %.0f ms (refresh wait %.0f ms, upload %.0f ms, present %.0f ms)", gap, waitMs_,
                          lastUploadMs_, presentMs_);
            hiccup(slowest.first > periodMs ? slowest.second : "loop", gap, detail);
            lastLoopHiccup_ = presentedAt;
        } else if (screenSkipped_ >= 2 && presentedAt - lastLoopHiccup_ > std::chrono::milliseconds(500)) {
            // The monitors' statistics trail by a few presents, so skips right after a loop freeze are that freeze.
            hiccup("screen", screenSkipped_ * periodMs,
                   "a monitor showed a picture " + std::to_string(screenSkipped_) + " refreshes later than usual though the receiver presented on time");
        }
    }
    lastPresent_ = presentedAt;

    // Real rates, once a second: how often we presented, how many new pictures each stream showed.
    ++windowPresents_;
    double span = std::chrono::duration<double>(now - windowStart_).count();
    if (windowShown_.size() != streams_.size()) windowShown_.assign(streams_.size(), 0), streamFps_.assign(streams_.size(), 0);
    if (span >= 1.0) {
        presentFps_ = windowPresents_ / span;
        windowPresentsPerS_ = windowPresentCount_ / span;
        windowPresentCount_ = 0;
        uploadMs_ = windowUploadMs_ / static_cast<double>(windowPresents_);
        for (size_t i = 0; i < streams_.size(); ++i) {
            streamFps_[i] = (streams_[i].shown - windowShown_[i]) / span;
            windowShown_[i] = streams_[i].shown;
        }
        heldMs_ = windowHeldCount_ ? windowHeldMs_ / static_cast<double>(windowHeldCount_) : 0;
        windowHeldMs_ = 0;
        windowHeldCount_ = 0;
        windowStart_ = now;
        windowPresents_ = 0;
        windowUploadMs_ = 0;
        updateCompensation();
    }

    // Spread: how many frames apart the in-step displays are this refresh (0 = all the same frame).
    ++presents_;
    recentSpread_.push_back(lo != UINT64_MAX ? hi - lo : 0);
    if (lo != UINT64_MAX && streams_.size() > 1) {
        ++comparedPresents_;
        if (hi == lo) ++alignedPresents_;
    }
    size_t keep = static_cast<size_t>(presenter_->refreshHz() * 10);
    if (recentSpread_.size() > keep) recentSpread_.erase(recentSpread_.begin(), recentSpread_.end() - static_cast<std::ptrdiff_t>(keep));

    if (presents_ % 6 != 0) return;  // status ~10 times a second is plenty
    auto maxOf = [](const std::deque<double>& v) { return v.empty() ? 0.0 : *std::max_element(v.begin(), v.end()); };
    auto avgOf = [](const std::deque<double>& v) {
        double sum = 0;
        for (double x : v) sum += x;
        return v.empty() ? 0.0 : sum / static_cast<double>(v.size());
    };
    bool timingOk = !windows_.empty() && std::all_of(windows_.begin(), windows_.end(), [](auto& w) { return w.valid; });
    auto isTimed = [](const WindowTrack& w) { return w.untimed < kUntimed; };
    json displays = json::array();
    for (size_t i = 0; i < active_.displays.size(); ++i) {
        const auto& d = active_.displays[i];
        const auto& s = streams_[displayStream_[i]];
        const auto which = s.input ? s.input->check() : StreamCheck::State{};
        const int tile = static_cast<int>(std::find(tileDisplay_.begin(), tileDisplay_.end(), i) - tileDisplay_.begin());
        const int window = tile < static_cast<int>(tiles_.size()) ? tiles_[static_cast<size_t>(tile)].window : INT_MAX;
        std::string state = s.input ? s.input->status() : s.error;
        double fps = displayStream_[i] < static_cast<int>(streamFps_.size()) ? streamFps_[displayStream_[i]] : 0.0;
        json layers = json::array();
        for (int k : displayLayers_[i]) {
            // It is as well as the worst of its inputs, and moves as its fastest.
            const auto& in = streams_[static_cast<size_t>(k)];
            const std::string how = in.input ? in.input->status() : in.error;
            const double rate = k < static_cast<int>(streamFps_.size()) ? streamFps_[static_cast<size_t>(k)] : 0.0;
            if (how.rfind("ok", 0) != 0) state = how;
            fps = std::max(fps, rate);
            layers.push_back({{"stream", in.name.substr(7)}, {"status", how}, {"fps", rate}, {"inputFps", in.input ? in.input->queue().rate() : 0.0}, {"width", in.width}, {"height", in.height},
                              {"late", in.pacer.late()}, {"hurried", in.pacer.hurried()}, {"lost", in.pacer.lost()}});
        }
        displays.push_back({{"index", d.index},
                            {"label", d.label},
                            {"stream", d.stream},
                            {"status", state},
                            {"wrongStream", which.wrong},  // the output arriving instead of this one ("" = the right one)
                            {"reconnects", which.reconnects},
                            {"gaveUp", which.gaveUp},
                            {"shownFrameId", s.shownId & ~kDirectId},
                            {"late", s.late},
                            {"framesShown", s.shown},
                            {"offsetMs", window < static_cast<int>(windows_.size()) ? avgOf(windows_[window].offsets) : 0.0},
                            {"offsetMaxMs", window < static_cast<int>(windows_.size()) ? maxOf(windows_[window].offsets) : 0.0},
                            {"missedRefreshes", window < static_cast<int>(windows_.size()) ? windows_[window].missed : 0},
                            {"windowsLateMs", window < static_cast<int>(windows_.size()) ? windows_[window].lateMs : 0.0},
                            // False: Windows doesn't say when this display shows a picture, so the figures above are no measurement.
                            {"timed", window < static_cast<int>(windows_.size()) && isTimed(windows_[window])},
                            {"heldRefreshes", window < static_cast<int>(windows_.size()) ? windows_[window].hold : 0},
                            {"fps", fps},
                            {"received", s.input ? s.input->queue().received() : 0},
                            {"width", s.width},
                            {"height", s.height}});
        if (!d.direct.empty()) {
            displays.back()["source"] = direct_ ? "direct" : "server";
            if (direct_) displays.back()["layers"] = layers;
            else displays.back()["sourceNote"] = directNote_;
        }
    }
    while (!hiccupTimes_.empty() && now - hiccupTimes_.front() > std::chrono::minutes(1)) hiccupTimes_.pop_front();
    json hiccups = json::array();
    for (auto it = hiccups_.rbegin(); it != hiccups_.rend(); ++it)
        hiccups.push_back({{"at", it->at}, {"ms", std::round(it->ms)}, {"cause", it->cause}, {"detail", it->detail}});
    uint64_t spreadMax = recentSpread_.empty() ? 0 : *std::max_element(recentSpread_.begin(), recentSpread_.end());
    std::lock_guard lock(statusMutex_);
    status_ = {{"ok", true},
               {"presenter", presenter_->name()},
               {"refreshHz", presenter_->refreshHz()},
               {"presentFps", presentFps_},
               {"windowPresentsPerS", windowPresentsPerS_},
               {"compensationChanges", holdChanges_},
               {"windowRebuilds", windowRebuilds_},
               {"presentMsPerWindow", msPerWindow_},
               {"heldDeferred", deferred_},
               {"timing", timingOk ? "measured" : "not available"},
               {"screenSpreadMs", avgOf(spreads_)},
               {"screenSpreadMaxMs", maxOf(spreads_)},
               {"screenSpreadNowMs", avgOf(recentSpreads_)},
               {"compensate", active_.compensate},
               {"flashTest", active_.flashTest},
               {"plainScaling", active_.plainScaling},
               {"uploadMs", uploadMs_},
               {"uptimeS", std::chrono::duration<double>(now - started_).count()},
               {"presents", presents_},
               {"targetFrameId", target_},
               {"spread", recentSpread_.empty() ? 0 : recentSpread_.back()},
               {"spreadMax10s", spreadMax},
               {"alignedRatio", comparedPresents_ ? double(alignedPresents_) / double(comparedPresents_) : 1.0},
               {"bufferMs", active_.bufferMs},
               {"bufferReady", active_.bufferMs > 0 && engineClockKnown_},
               {"heldMs", heldMs_},
               {"gapsAbsorbed", gapsAbsorbed_},
               {"directFallbacks", directFallbacks_},
               {"shownAtEngine", shownAtEngineJson()},
               {"freezesLastMinute", hiccupTimes_.size()},
               {"freezesTotal", hiccupTotal_},
               {"freezes", hiccups},
               {"displays", displays}};
    if (active_.probe) status_["probe"] = presenter_->probe();
}

// Matches each window's "this present reached the screen at T" with the present it was. How
// long after we presented it Windows showed it is that display's lateness (our hold-back isn't
// in it); a new picture seen on several windows gives their offsets: how much later than the
// first display each one showed it, in milliseconds. A present shown later than that display
// usually shows them counts as skipped refreshes (the monitor or Windows fell behind).
void Receiver::trackTiming(const std::vector<PresentTiming>& timings) {
    const size_t keep = static_cast<size_t>(presenter_->refreshHz() * 10);  // ~10 s
    uint64_t newest[2] = {0, 0};  // of the engine's frames, and of the inputs' own (kDirectId)
    for (size_t w = 0; w < windows_.size() && w < timings.size(); ++w) {
        auto& tr = windows_[w];
        const auto& t = timings[w];
        uint64_t id = tr.frameId;
        newest[isDirect(id)] = std::max(newest[isDirect(id)], id);
        if (t.presented) {
            // Every present is remembered with when it was made; a new picture also gets timed across windows.
            // The first refresh after the present: the pass's refresh plus however many whole
            // refreshes had gone by when it was made (one, unless the pass overran).
            const double periodUs = 1e6 / presenter_->refreshHz();
            double behind = std::max(1.0, std::ceil((t.submitMicros - t.refreshMicros) / periodUs));
            tr.pending.push_back({t.presentCount, id && id != tr.lastFrameId ? id : 0, t.refreshMicros + static_cast<int64_t>(behind * periodUs)});
            if (tr.pending.size() > 32) tr.pending.pop_front();
            if (id) tr.lastFrameId = id;
            // Windows answers but never names one of our presents: this display can't be measured,
            // and neither can how the others compare with it. Said once, with what it did answer.
            if (++tr.untimed == kUntimed && !tr.untimedLogged) {
                tr.untimedLogged = true;
                std::cerr << "[receiver] window " << w << ": Windows doesn't say when its pictures reach the screen (present " << t.presentCount
                          << ", newest on screen " << t.syncPresentCount << (t.valid ? "" : ", no statistics")
                          << "); the displays can't be lined up by measuring, set a hold-back by hand\n";
            }
        }
        tr.valid = t.valid;
        if (!t.valid) continue;
        const double periodUs = 1e6 / presenter_->refreshHz();
        while (!tr.pending.empty() && static_cast<int32_t>(tr.pending.front().present - t.syncPresentCount) <= 0) {
            const auto& p = tr.pending.front();
            if (p.present == t.syncPresentCount) {
                // How late Windows showed it: on screen minus the first refresh after we presented it
                // (0 normally; a refresh or more for a display Windows composites). Our hold-back
                // isn't in it (a held display is presented later, not shown later), and neither is
                // where in the refresh the loop got round to presenting it.
                int64_t lateUs = t.syncMicros - p.dueUs;
                if (tr.lateUs.size() >= 20) {
                    double usual = median(tr.lateUs);
                    double extra = (lateUs - usual) / periodUs;
                    if (extra >= 1.5) {
                        auto skipped = static_cast<uint32_t>(std::lround(extra));
                        tr.missed += skipped;
                        screenSkipped_ = std::max(screenSkipped_, skipped);
                    }
                }
                tr.untimed = 0;
                tr.lateUs.push_back(static_cast<double>(lateUs));
                if (tr.lateUs.size() > 180) tr.lateUs.pop_front();
                if (p.frameId) {
                    auto& sa = shownAt_[p.frameId];
                    if (sa.at.empty()) sa.at.assign(windows_.size(), -1), sa.lag.assign(windows_.size(), -1);
                    sa.at[w] = t.syncMicros;
                    sa.lag[w] = lateUs;
                }
            }
            tr.pending.pop_front();
        }
    }
    // A frame is judged once every window has shown it, or once it's well in the past.
    for (auto it = shownAt_.begin(); it != shownAt_.end();) {
        auto& at = it->second.at;
        const auto& lag = it->second.lag;
        const bool own = isDirect(it->first);
        bool complete = true;
        for (size_t w = 0; w < at.size(); ++w) complete = complete && (at[w] >= 0 || isDirect(windows_[w].frameId) != own);
        if (!complete && it->first + 30 > newest[own]) {
            ++it;
            continue;
        }
        int64_t first = INT64_MAX, last = INT64_MIN;
        int n = 0;
        for (int64_t v : at)
            if (v >= 0) first = std::min(first, v), last = std::max(last, v), ++n;
        // When the frame appeared, on the engine's clock (this PC's estimate of it: see
        // trackEngineClock), so the engine can compare the PCs of one canvas with each other.
        if (n >= 1 && engineClockKnown_ && !own) {
            shownAtEngine_.push_back({it->first, first - engineOffsetUs_});
            if (shownAtEngine_.size() > 120) shownAtEngine_.pop_front();
        }
        if (n >= 2) {
            // Of the windows that showed it (a lateness may be a little under zero: a display shown
            // exactly when due measures a few microseconds either side).
            int64_t lagFirst = INT64_MAX;
            for (size_t w = 0; w < at.size(); ++w)
                if (at[w] >= 0) lagFirst = std::min(lagFirst, lag[w]);
            for (size_t w = 0; w < at.size(); ++w)
                if (at[w] >= 0) {
                    auto& tr = windows_[w];
                    tr.offsets.push_back((at[w] - first) / 1000.0);
                    if (tr.offsets.size() > keep) tr.offsets.pop_front();
                    tr.lag.push_back((lag[w] - lagFirst) / 1000.0);
                    if (tr.lag.size() > keep / 3) tr.lag.pop_front();  // ~3 s: compensation follows changes quickly
                }
            spreads_.push_back((last - first) / 1000.0);
            if (spreads_.size() > keep) spreads_.pop_front();
            recentSpreads_.push_back((last - first) / 1000.0);
            if (recentSpreads_.size() > keep / 5) recentSpreads_.pop_front();
        }
        it = shownAt_.erase(it);
    }
    while (shownAt_.size() > 240) shownAt_.erase(shownAt_.begin());
}

// Collects each stream's fastest frame (arrival minus engine timecode) and keeps the smallest of
// the last ~10 s as the engine's clock. A jump of over a second (the engine restarted, so its
// timecodes started again) starts the estimate over.
void Receiver::trackEngineClock(Clock::time_point now) {
    int64_t fastest = INT64_MAX;
    for (auto& s : streams_)
        if (s.input && !s.direct) fastest = std::min(fastest, s.input->queue().takeMinTransitUs());
    if (fastest != INT64_MAX) {
        if (engineClockKnown_ && std::llabs(fastest - engineOffsetUs_) > 1000000) transits_.clear();
        transits_.push_back({now, fastest});
    }
    while (!transits_.empty() && now - transits_.front().first > std::chrono::seconds(10)) transits_.pop_front();
    engineClockKnown_ = !transits_.empty();
    if (engineClockKnown_)
        engineOffsetUs_ = std::min_element(transits_.begin(), transits_.end(), [](auto& a, auto& b) { return a.second < b.second; })->second;
}

// Records a freeze (newest last) and logs it with the local time.
void Receiver::hiccup(const std::string& cause, double ms, const std::string& detail) {
    auto start = std::chrono::system_clock::now() - std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::duration<double, std::milli>(ms));
    Hiccup h{localTime(start), ms, cause, detail};
    std::cerr << "[receiver] " << h.at << " freeze " << std::lround(ms) << " ms (" << cause << "): " << detail << "\n";
    hiccups_.push_back(std::move(h));
    if (hiccups_.size() > 20) hiccups_.pop_front();
    hiccupTimes_.push_back(Clock::now());
    ++hiccupTotal_;
}

// Once a second: how much later Windows shows each display than the soonest one (median of the
// last ~3 s, without our hold-back), in whole refreshes. Displays shown sooner are held back by
// the difference, so every display shows each frame on the same refresh. A new value must hold
// for 3 s before it's applied, and one halfway between two refresh counts is ignored (displays
// whose refreshes aren't lined up can't be matched by holding back anyway).
void Receiver::updateCompensation() {
    const double period = 1000.0 / presenter_->refreshHz();
    std::vector<double> late(windows_.size(), 0);
    bool measured = active_.compensate && windows_.size() > 1;
    for (size_t w = 0; w < windows_.size() && measured; ++w) {
        // Each display's own lateness (on screen minus when it was due), not its lateness on the
        // frames every display happened to show: when two rows of a wall were judged on different
        // frames, neither row had anything to be compared with and nothing was held back.
        if (windows_[w].lateUs.size() < 20 || windows_[w].untimed >= kUntimed) measured = false;
        else late[w] = median(windows_[w].lateUs) / 1000.0;
    }
    if (measured) {
        const double soonest = *std::min_element(late.begin(), late.end());
        for (size_t w = 0; w < windows_.size(); ++w) windows_[w].lateMs = late[w] - soonest;
    }
    double latest = measured ? *std::max_element(late.begin(), late.end()) : 0;
    for (size_t w = 0; w < windows_.size(); ++w) {
        auto& tr = windows_[w];
        if (tr.manualHold >= 0) continue;  // set by hand
        if (!active_.compensate || windows_.size() < 2) {
            tr.hold = tr.want = tr.wantCount = 0;
            continue;
        }
        if (!measured) continue;
        double x = std::clamp((latest - late[w]) / period, 0.0, double(kPictureHistory));  // never a number too large to round
        int want = std::clamp(static_cast<int>(std::lround(x)), 0, kPictureHistory - 2);
        if (std::fabs(x - std::lround(x)) > 0.3 || want == tr.hold) {
            tr.wantCount = 0;
            continue;
        }
        tr.wantCount = want == tr.want ? tr.wantCount + 1 : 1;
        tr.want = want;
        if (tr.wantCount >= 3) {
            std::cerr << "[receiver] window " << w << ": shown " << latest - late[w] << " ms sooner than the latest; holding it back " << want << " refresh(es)\n";
            tr.hold = want;
            tr.wantCount = 0;
            ++holdChanges_;
        }
    }
}

}  // namespace mosaic::rx
