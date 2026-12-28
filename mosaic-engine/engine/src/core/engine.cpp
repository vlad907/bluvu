#include "core/monitor_match.hpp"
#include "../../../common/font5x7.hpp"
#include "core/engine.hpp"
#include "io/capture.hpp"
#include "render/effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <future>
#include <iostream>
#include <set>

#include "util/cpu_usage.hpp"
#include "util/image.hpp"
#include "util/paths.hpp"
#include "util/realtime.hpp"

using nlohmann::json;

namespace mosaic {

namespace {
constexpr float kTileW = 1920.f, kTileH = 1080.f;  // test pattern tile size
constexpr int kPreviewEvery = 6;                   // previews at ~10 fps when running 60
constexpr auto kPreviewKeepAlive = std::chrono::seconds(3);
constexpr size_t kSyncWindow = 240;
const float kNoSignal[4] = {0.08f, 0.08f, 0.1f, 1.f};

uint32_t scaleModeIndex(ScaleMode m) { return m == ScaleMode::Fit ? 1u : m == ScaleMode::Fill ? 2u : 0u; }

bool covers(const Rect& a, const Rect& b) {
    return a.x <= b.x && a.y <= b.y && a.x + a.w >= b.x + b.w && a.y + a.h >= b.y + b.h;
}

// Sources that contribute to the picture: enabled, not transparent, on the
// canvas and not completely hidden under an opaque source drawn after them,
// plus any source an output samples directly. Everything else is skipped.
std::set<std::string> neededSources(const Layout& l) {
    std::set<std::string> needed;
    const Rect canvas{0, 0, l.canvas.width, l.canvas.height};
    for (size_t i = 0; i < l.sources.size(); ++i) {
        const SourceConfig& s = l.sources[i];
        if (!s.enabled || s.opacity <= 0.f) continue;
        Rect r = s.rect;
        r.x = std::max(r.x, 0);
        r.y = std::max(r.y, 0);
        r.w = std::min(s.rect.x + s.rect.w, canvas.w) - r.x;
        r.h = std::min(s.rect.y + s.rect.h, canvas.h) - r.y;
        if (r.w <= 0 || r.h <= 0) continue;
        bool hidden = false;
        for (size_t j = i + 1; j < l.sources.size() && !hidden; ++j) {
            const SourceConfig& o = l.sources[j];
            // Images may have transparent pixels, so they never hide what's under them.
            bool opaque = o.enabled && o.opacity >= 1.f && o.type != SourceType::Image && (o.type != SourceType::Solid || o.color[3] >= 1.f);
            hidden = opaque && covers(o.rect, r);
        }
        if (!hidden) needed.insert(s.id);
    }
    for (auto& o : l.outputs) {
        if (o.enabled && o.source != "canvas") needed.insert(o.source);
        // A screen that is a group of its own takes its one stream directly, covered on the canvas or not.
        if (const SourceConfig* s = o.enabled ? outputGroupStream(l, o) : nullptr) needed.insert(s->id);
    }
    return needed;
}

static nlohmann::json displayStatusOf(const std::string& monitor, const std::string& error, const std::string& modeError, bool open) {
    nlohmann::json j = {{"monitor", monitor}, {"error", error}, {"open", open}};
    if (!modeError.empty()) j["modeError"] = modeError;
    return j;
}

Uniforms makeUniforms(float dx, float dy, float dw, float dh) {
    Uniforms u{};
    u.dstRect[0] = dx;
    u.dstRect[1] = dy;
    u.dstRect[2] = dw;
    u.dstRect[3] = dh;
    u.sizes[2] = dw;
    u.sizes[3] = dh;
    u.bg[3] = 1.f;
    u.fparams[3] = 1.f;  // opaque
    u.xform[0] = 1.f;    // no tilt
    return u;
}
}  // namespace

Engine::Engine(Renderer& renderer, LayoutStore& store, NdiSystem* ndi, std::string canvasId)
    : renderer_(renderer), store_(store), ndi_(ndi), canvasId_(std::move(canvasId)), audio_(std::make_unique<AudioOutputs>(ndi)) {
    renderer_.onReadback = [this](ReadbackId rb, int slot, const ReadbackView& view, uint64_t) {
        std::shared_ptr<OutputChannel> ch;
        std::shared_ptr<PreviewState> pv;
        {
            std::lock_guard l(channelsMutex_);
            if (auto it = channelByReadback_.find(rb); it != channelByReadback_.end()) ch = it->second;
            else if (auto it2 = previewByReadback_.find(rb); it2 != previewByReadback_.end()) pv = it2->second;
        }
        if (ch) {
            ch->onReadback(slot, view);
        } else if (pv) {
            {
                std::lock_guard l(pv->m);
                pv->bgra.resize(static_cast<size_t>(view.width) * view.height * 4);
                for (int y = 0; y < view.height; ++y)
                    std::memcpy(pv->bgra.data() + static_cast<size_t>(y) * view.width * 4,
                                view.data + static_cast<size_t>(y) * view.stride, static_cast<size_t>(view.width) * 4);
                pv->has = true;
            }
            pv->ring.requestRelease(slot);
        }
    };
    renderer_.onFrameComplete = [this](uint64_t, const GpuFrameStats& st) {
        if (st.gpuMs > 0) gpuMs_.add(st.gpuMs);
    };
}

Engine::~Engine() { stop(); }

void Engine::start() {
    if (running_.exchange(true)) return;
    start_ = Clock::now();
    thread_ = std::thread([this] { loop(); });
}

void Engine::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
    if (failed_) {
        // The device is gone: GPU calls would fail. Senders stop; GPU objects go with the renderer.
        std::lock_guard l(channelsMutex_);
        for (auto& [id, ch] : channels_) ch->shutdown();
        return;
    }
    // Tear down: stop senders, let the GPU finish, then free resources (display outputs were
    // closed by the render thread).
    std::map<std::string, std::shared_ptr<OutputChannel>> channels;
    {
        std::lock_guard l(channelsMutex_);
        channels.swap(channels_);
    }
    for (auto& [id, ch] : channels) ch->shutdown();
    renderer_.waitIdle();
    for (auto& [id, ch] : channels) ch->destroyGpuResources();
    {
        std::lock_guard l(channelsMutex_);
        channelByReadback_.clear();
        for (auto& [id, pv] : previews_) {
            renderer_.destroyReadback(pv->rb);
            renderer_.destroyTexture(pv->tex);
        }
        previews_.clear();
        previewByReadback_.clear();
    }
    for (auto& [id, s] : sources_) destroySource(s);
    for (auto& [name, fb] : fallbacks_)
        if (fb.tex) renderer_.destroyTexture(fb.tex);
    fallbacks_.clear();
    sources_.clear();
    if (canvas_) renderer_.destroyTexture(canvas_);
    canvas_ = 0;
    if (fadeTex_) renderer_.destroyTexture(fadeTex_);
    fadeTex_ = 0;
}

bool Engine::captureForTransition(int ms, Rect region) {
    wanted();
    std::unique_lock l(transitionMutex_);
    transitionRequestMs_ = std::clamp(ms, 1, 10000);
    transitionRequestRect_ = region;
    transitionCaptured_ = false;
    return transitionCv_.wait_for(l, std::chrono::milliseconds(250), [this] { return transitionCaptured_; });
}

// ---------------------------------------------------------------------------
// Frame loop
// ---------------------------------------------------------------------------

void Engine::loop() {
    nameThread("canvas " + canvasId_);
    try {
        run();
    } catch (const std::exception& e) {
        // The GPU device was lost (driver reset, card removed) or a GPU call failed: this canvas
        // stops here and Canvases starts it again; the other canvases carry on.
        fail(e.what());
    }
    // Display windows belong to this thread: closed here (Windows won't let another thread).
    try {
        for (auto& [oid, d] : displays_) closeDisplay(d);
    } catch (...) {
    }
    displays_.clear();
}

void Engine::fail(const std::string& why) {
    {
        std::lock_guard l(statusMutex_);
        failure_ = why;
    }
    failed_ = true;
    std::cerr << "[engine] canvas " << canvasId_ << " stopped: " << why << "\n";
}

std::string Engine::failure() const {
    std::lock_guard l(statusMutex_);
    return failure_;
}

// A UYVY frame at half its width and height, each pixel the mean of the four it replaces (what
// the GPU's own filtering gives at half size). w a multiple of 4, h even. Rows may go to any pitch.
static void halveUyvy(const uint8_t* src, int stride, int w, int h, uint8_t* dst, int dstPitch) {
    for (int y = 0; y < h / 2; ++y) {
        const uint8_t* a = src + static_cast<size_t>(2 * y) * stride;
        const uint8_t* b = a + stride;
        uint8_t* o = dst + static_cast<size_t>(y) * dstPitch;
        for (int x = 0; x < w / 4; ++x, a += 8, b += 8, o += 4) {
            o[0] = static_cast<uint8_t>((a[0] + a[4] + b[0] + b[4] + 2) >> 2);
            o[1] = static_cast<uint8_t>((a[1] + a[3] + b[1] + b[3] + 2) >> 2);
            o[2] = static_cast<uint8_t>((a[2] + a[6] + b[2] + b[6] + 2) >> 2);
            o[3] = static_cast<uint8_t>((a[5] + a[7] + b[5] + b[7] + 2) >> 2);
        }
    }
}

constexpr double kIdleFps = 4;
constexpr auto kIdleAfter = std::chrono::seconds(15);

void Engine::wanted(int why) {
    wantedWhy_ = why;
    wantedUntil_ = (Clock::now() + std::chrono::seconds(5)).time_since_epoch().count();
}

// Is anyone watching this canvas? A screen that is open, a receiver connected to one of its
// streams, or a picture asked for a moment ago. A sink that can't count its receivers counts
// as watched. (Render thread; looks at the streams four times a second.)
bool Engine::watchedNow(const Layout& layout) {
    auto now = Clock::now();
    if (now.time_since_epoch().count() < wantedUntil_.load() || fadeMs_ > 0) {
        awake_ = fadeMs_ > 0 ? 4 : wantedWhy_.load();
        return watched_ = true;
    }
    if (now - watchChecked_ < std::chrono::milliseconds(250)) return watched_;
    watchChecked_ = now;
    bool watched = false;
    for (auto& [oid, d] : displays_)
        if (d.id) watched = true, awake_ = 1;
    if (!watched) {
        std::lock_guard l(channelsMutex_);
        for (auto& [id, ch] : channels_) {
            const OutputConfig* o = layout.findOutput(id);
            if (o && o->enabled && ch->connections() != 0) watched = true, awake_ = 2;
        }
    }
    return watched_ = watched;
}

void Engine::run() {
    raiseThreadPriority(ThreadRole::Render);
    PreciseSleeper sleeper;
    auto next = Clock::now();
    auto lastTick = next - std::chrono::seconds(1);
    while (running_) {
        if (simulateFailure_) throw std::runtime_error("simulated GPU device loss (test)");
        if (int ms = simulateHangMs_.exchange(0); ms > 0) {
            stage_ = "held by a test";
            for (auto until = Clock::now() + std::chrono::milliseconds(ms); running_ && Clock::now() < until;) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        stage_ = "getting ready for a frame";
        if (frameId_ % 60 == 0) {
            std::string lost = renderer_.deviceLost();
            if (!lost.empty()) return fail(lost);
        }
        auto layout = store_.snapshot(canvasId_);
        if (!layout) {  // the canvas is being stopped
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        if (layout != applied_) {
            applied_ = layout;
            reconcile(*layout);
            wanted(5);  // a change: at full rate while whoever made it looks at the result
        }
        if (watchedNow(*layout)) watchedAt_ = Clock::now();
        const bool idle = Clock::now() - watchedAt_ > kIdleAfter;
        if (idle != idle_) {
            idle_ = idle;
            next = Clock::now();
        }
        auto interval = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / (idle ? kIdleFps : layout->frameRate)));
        // Monitors that weren't there: try again. Only a canvas that has a screen asks Windows
        // about monitors at all: one that only sends streams has no reason to wait on it.
        if (frameId_ % 120 == 0 && (!displays_.empty() || std::any_of(layout->outputs.begin(), layout->outputs.end(), [](const OutputConfig& o) { return !o.display.empty(); }))) {
            stage_ = "asking Windows which monitors are on";
            syncDisplays(*layout, true);
            stage_ = "getting ready for a frame";
        }
        if (ndi_ && Clock::now() >= senderRetryAt_) retrySenders();

        // A canvas with display outputs runs on its first monitor's refresh (a frame every
        // refresh, or every other one for 30 fps on 60 Hz), so they never drop or repeat frames.
        DisplayId pace = 0;
        double paceHz = 0;
        for (auto& [oid, d] : displays_)
            if (d.id) {
                pace = d.id;
                paceHz = renderer_.displayStats(d.id).refreshHz;
                break;
            }
        bool paced = false;
        if (pace && paceHz > 0 && !idle) {
            int perFrame = std::max(1, static_cast<int>(std::lround(paceHz / layout->frameRate)));
            paced = true;
            stage_ = "waiting for its monitor's refresh";
            for (int i = 0; i < perFrame && paced; ++i) paced = renderer_.waitDisplayVBlank(pace);
            stage_ = "getting ready for a frame";
            // A monitor that is asleep, or whose output Windows has replaced, answers the wait
            // at once: without this the canvas would render as fast as it can (hundreds of
            // frames a second). Then the clock paces this frame instead.
            auto refresh = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(perFrame / paceHz));
            if (paced && Clock::now() - lastTick < refresh / 2) {
                paced = false;
                if (next < lastTick + interval) next = lastTick + interval;
                unpacedWaits_++;
            }
            if (paced) targetFps_ = paceHz / perFrame;
        }
        if (!paced && idle) {
            // In short steps: a picture asked for, or a receiver connecting, ends the wait.
            targetFps_ = kIdleFps;
            while (running_ && Clock::now() < next && !watchedNow(*layout)) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        } else if (!paced) {
            targetFps_ = layout->frameRate;
            sleeper.sleepUntil(next);
        }
        auto tick = Clock::now();
        lastTick = tick;
        if (paced) {
            next = tick + interval;
        } else {
            jitterMs_.add(msBetween(next, tick));  // how late the tick fired
            if (tick - next > interval) {
                // Fell behind by more than a frame: skip ahead instead of bursting.
                lateFrames_++;
                next = tick;
            }
            next += interval;
        }

        uint64_t frameId = ++frameId_;
        double seconds = std::chrono::duration<double>(tick - start_).count();
        stage_ = "drawing a frame";
        renderFrame(*layout, frameId, tick, seconds);
        stage_ = "waiting for the next frame";
        frameMs_.add(msBetween(tick, Clock::now()));
        renderRate_.tick();
    }
}

// A folder or file name inside the media folder: no path separators, no "..".
static bool plainName(const std::string& name) {
    return !name.empty() && name.find_first_of("/\\") == std::string::npos && name.find("..") == std::string::npos;
}

// The videos of a playlist folder in play order (by name, ignoring case), as paths relative
// to the media folder ("folder/clip.mp4").
static std::vector<std::string> playlistFiles(const std::filesystem::path& mediaDir, const std::string& folder) {
    std::vector<std::string> files;
    if (!plainName(folder)) return files;
    auto lower = [](std::string v) {
        for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return v;
    };
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(mediaDir / pathFromUtf8(folder), ec)) {
        std::string name = utf8(e.path().filename());
        std::string l = lower(name);
        if (e.is_regular_file(ec) && name[0] != '.' && (l.ends_with(".mp4") || l.ends_with(".mov") || l.ends_with(".m4v"))) files.push_back(folder + "/" + name);
    }
    std::sort(files.begin(), files.end(), [&](auto& a, auto& b) { return lower(a) < lower(b); });
    return files;
}

// The file after `current` in the list, going round; the first when `current` isn't in it.
static std::string playlistNext(const std::vector<std::string>& files, const std::string& current) {
    if (files.empty()) return "";
    auto it = std::find(files.begin(), files.end(), current);
    if (it == files.end() || ++it == files.end()) return files.front();
    return *it;
}

void Engine::renderFrame(const Layout& layout, uint64_t frameId, Clock::time_point tick, double seconds) {
    // Free readback slots the senders are done with (D3D11 unmaps here).
    {
        std::lock_guard l(channelsMutex_);
        for (auto& [id, ch] : channels_) ch->drainReleases();
        for (auto& [id, pv] : previews_) pv->ring.drainReleases([&](int s) { renderer_.releaseSlot(pv->rb, s); });
    }

    auto w0 = Clock::now();
    renderer_.beginFrame(frameId);
    auto t0 = Clock::now();
    waitMs_.add(msBetween(w0, t0));

    const std::set<std::string> needed = neededSources(layout);
    updateSources(layout, needed, frameId, seconds);
    updateTitles(layout, needed);

    // Transition: freeze what the canvas shows now; it fades out over the new content.
    int transitionMs = 0;
    Rect transitionRect;
    {
        std::lock_guard l(transitionMutex_);
        std::swap(transitionMs, transitionRequestMs_);
        transitionRect = transitionRequestRect_;
    }
    if (transitionMs > 0 && view_.tex) {
        if (!fadeTex_) fadeTex_ = renderer_.createTexture(canvasW_, canvasH_, TexUsage::RenderTarget);
        Uniforms u = makeUniforms(0, 0, float(canvasW_), float(canvasH_));
        u.crop[2] = u.sizes[0] = view_.w;
        u.crop[3] = u.sizes[1] = view_.h;
        renderer_.beginPass(fadeTex_, nullptr);
        renderer_.drawTextured(view_.tex, u);
        renderer_.endPass();
        fadeStart_ = tick;
        fadeMs_ = transitionMs;
        // Only that part of the canvas fades; elsewhere the live picture carries on untouched.
        int x0 = std::clamp(transitionRect.x, 0, canvasW_), y0 = std::clamp(transitionRect.y, 0, canvasH_);
        int x1 = std::clamp(transitionRect.x + transitionRect.w, 0, canvasW_), y1 = std::clamp(transitionRect.y + transitionRect.h, 0, canvasH_);
        fadeRect_ = transitionRect.w > 0 && transitionRect.h > 0 && x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0}
                                                                                         : Rect{0, 0, canvasW_, canvasH_};
        std::lock_guard l(transitionMutex_);
        transitionCaptured_ = true;
        transitionCv_.notify_all();
    }

    const bool celebrating = updateCelebration(layout, tick);

    // Direct path: one opaque, uncropped source covering exactly the canvas is
    // sampled by the outputs as is, saving a full-canvas pass per frame.
    const SourceConfig* only = nullptr;
    int drawn = 0;
    for (auto& sc : layout.sources)
        if (needed.count(sc.id) && sc.enabled && sc.opacity > 0.f) {
            only = &sc;
            ++drawn;
        }
    const SourceState* direct = nullptr;
    if (drawn == 1 && fadeMs_ <= 0 && !celebrating && only->opacity >= 1.f && only->type != SourceType::Solid && only->type != SourceType::Image && only->crop.w == 0 &&
        only->rect.x == 0 && only->rect.y == 0 && only->rect.w == canvasW_ && only->rect.h == canvasH_) {
        auto it = sources_.find(only->id);
        if (it != sources_.end() && it->second.hasFrame && !(it->second.signalLost && fallbackFor(layout, *only))) direct = &it->second;
    }
    if (direct) {
        view_ = {direct->tex[direct->current], float(direct->w), float(direct->h)};
        directFrames_++;
    } else {
        view_ = {canvas_, float(canvasW_), float(canvasH_)};
        renderCanvas(layout, needed, tick);
    }

    // Outputs: each samples the canvas (or one source) into its own target.
    int64_t timecode = std::chrono::duration_cast<std::chrono::nanoseconds>(tick - start_).count() / 100;
    int expected = 0;
    std::vector<std::shared_ptr<OutputChannel>> active;
    {
        std::lock_guard l(channelsMutex_);
        for (auto& o : layout.outputs) {
            if (!o.enabled) continue;
            auto it = channels_.find(o.id);
            if (it == channels_.end()) continue;
            active.push_back(it->second);
        }
    }
    outputDraws_.clear();
    // How an output samples the view (or its one source) into a w x h target.
    auto mapping = [&](const OutputConfig& oc, int w, int h, TexId& src) {
        const OutputConfig* o = &oc;
        // Crop is in canvas pixels; the view's texture covers exactly the canvas
        // (whatever its own resolution), so normalise by the canvas size.
        src = view_.tex;
        float sw = float(canvasW_), sh = float(canvasH_);
        bool solid = false;
        if (o->source != "canvas") {
            auto it = sources_.find(o->source);
            if (it != sources_.end() && it->second.hasFrame) {
                src = it->second.tex[it->second.current];
                sw = float(it->second.w);
                sh = float(it->second.h);
            } else {
                solid = true;
            }
        }
        // A screen that is a group of its own, showing one stream: it takes the stream itself, at
        // its own resolution (its patch of the canvas is far smaller than what it sends), upright
        // on the screen whatever the output's tilt, fitted or filled as the group says. With no
        // picture yet, or its signal lost and a fallback image to show, the canvas patch is it.
        OutputConfig own;
        ScaleMode fit = ScaleMode::Fill;
        if (const SourceConfig* one = outputGroupStream(layout, *o, &fit)) {
            auto it = sources_.find(one->id);
            if (it != sources_.end() && it->second.hasFrame && !(it->second.signalLost && fallbackFor(layout, *one))) {
                own = *o;
                own.source = one->id;
                own.angle = 0.f;
                own.scaleMode = fit;
                bool cropped = one->crop.w > 0 && one->crop.h > 0;
                own.crop = cropped ? one->crop : Rect{0, 0, it->second.w, it->second.h};
                o = &own;
                src = it->second.tex[it->second.current];
                sw = float(it->second.w);
                sh = float(it->second.h);
            }
        }
        Uniforms u = makeUniforms(0, 0, float(w), float(h));
        u.crop[0] = float(o->crop.x);
        u.crop[1] = float(o->crop.y);
        u.crop[2] = float(o->crop.w);
        u.crop[3] = float(o->crop.h);
        const float rad = o->angle * 3.14159265f / 180.f;
        u.xform[0] = std::cos(rad);
        u.xform[1] = std::sin(rad);
        u.sizes[0] = sw;
        u.sizes[1] = sh;
        if (o->source == "canvas") {
            // The view may be one source standing in for the canvas at its own resolution (the direct path).
            u.xform[2] = view_.w;
            u.xform[3] = view_.h;
        }
        std::copy(layout.canvas.background.begin(), layout.canvas.background.end(), u.bg);
        u.iparams[0] = static_cast<uint32_t>(frameId);
        u.iparams[1] = static_cast<uint32_t>(o->rotation);
        u.iparams[2] = scaleModeIndex(o->scaleMode);
        u.iparams[3] = solid ? 1u : 0u;
        if (o->smooth) u.iparams[3] |= 8u;
        if (!o->color.neutral()) {
            const ColorAdjust& c = o->color;
            u.iparams[3] |= 4u;
            u.grade0[0] = c.red;
            u.grade0[1] = c.green;
            u.grade0[2] = c.blue;
            u.grade0[3] = c.brightness;
            u.grade1[0] = c.contrast;
            u.grade1[1] = c.saturation;
            u.grade1[2] = c.gamma;
        }
        if (celebrating && o->source != "canvas") celebrateOver(oc, src, u, tick);
        return u;
    };
    // Display outputs: drawn straight into their monitor's back buffer, at its resolution.
    for (auto& [oid, d] : displays_) {
        const OutputConfig* o = layout.findOutput(oid);
        if (!o || !o->enabled || !d.id) continue;
        DisplayStats st = renderer_.displayStats(d.id);
        TexId src = 0;
        Uniforms u = mapping(*o, st.width, st.height, src);
        outputDraws_[oid] = {src, u};
        // Delay: frames held back = delay x frame rate, at most 120 and ~2 GB of GPU memory.
        int64_t frameBytes = std::max<int64_t>(1, int64_t(st.width) * st.height * 4);
        int held = std::clamp(static_cast<int>(std::lround(o->delayMs * targetFps_ / 1000.0)), 0,
                              static_cast<int>(std::min<int64_t>(120, (int64_t(2) << 30) / frameBytes)));
        if (held == 0) {
            if (!d.ring.empty()) freeRing(d);
            TexId target = renderer_.displayTarget(d.id);
            if (!target) continue;  // the monitor hasn't shown the last frame yet: skipped (counted)
            renderer_.beginPass(target, layout.canvas.background.data());
            renderer_.drawTextured(src, u);
            renderer_.endPass();
            stage_ = "showing a frame on a monitor";
            stage_ = "showing a frame on a monitor";
        renderer_.presentDisplay(d.id);
        stage_ = "drawing a frame";
            stage_ = "drawing a frame";
            continue;
        }
        if (int(d.ring.size()) != held + 1 || d.ringW != st.width || d.ringH != st.height) {
            freeRing(d);
            for (int i = 0; i <= held; ++i) d.ring.push_back(renderer_.createTexture(st.width, st.height, TexUsage::RenderTarget));
            d.ringW = st.width;
            d.ringH = st.height;
        }
        // Every frame goes into the ring, shown or not, so the delay stays the same.
        renderer_.beginPass(d.ring[d.head], layout.canvas.background.data());
        renderer_.drawTextured(src, u);
        renderer_.endPass();
        int size = static_cast<int>(d.ring.size());
        d.filled = std::min(d.filled + 1, size);
        int oldest = d.filled == size ? (d.head + 1) % size : 0;  // until it's full: the first frame held
        d.head = (d.head + 1) % size;
        TexId target = renderer_.displayTarget(d.id);
        if (!target) continue;
        Uniforms copy = makeUniforms(0, 0, float(st.width), float(st.height));
        copy.crop[2] = copy.sizes[0] = float(st.width);
        copy.crop[3] = copy.sizes[1] = float(st.height);
        renderer_.beginPass(target, nullptr);
        renderer_.drawTextured(d.ring[oldest], copy);
        renderer_.endPass();
        renderer_.presentDisplay(d.id);
    }
    if (frameId % 30 == 0 && !displays_.empty()) {
        // What reached each monitor, for metrics() (the renderer's displays are render-thread only).
        json status = json::object();
        double secs = std::chrono::duration<double>(tick - displayStatsAt_).count();
        for (auto& [oid, d] : displays_) {
            json j = displayStatusOf(d.monitor, d.error, d.modeError, d.id != 0);
            if (d.id) {
                DisplayStats st = renderer_.displayStats(d.id);
                double fps = secs > 0 && displayPresents_.count(oid) ? (st.presents - displayPresents_[oid]) / secs : 0;
                displayPresents_[oid] = st.presents;
                j.update({{"width", st.width}, {"height", st.height}, {"refreshHz", st.refreshHz}, {"fps", fps}, {"presents", st.presents},
                          {"busy", st.busy}, {"repeats", st.repeats}, {"heldFrames", d.ring.empty() ? 0 : int(d.ring.size()) - 1}});
                if (!st.error.empty()) j["error"] = st.error;
            }
            status[oid] = j;
        }
        displayStatsAt_ = tick;
        std::lock_guard l(displayStatusMutex_);
        displayStatus_ = status;
    }
    for (auto& ch : active) {
        const OutputConfig* o = layout.findOutput(ch->id);
        int slot = ch->acquireSlot({frameId, tick, timecode});
        if (slot < 0) {
            ch->countNoSlotDrop();
            continue;
        }
        TexId src = 0;
        Uniforms u = mapping(*o, ch->width, ch->height, src);
        if (ch->uyvy) {
            // Map, sample and pack to UYVY in one pass: half the readback bytes, NDI's
            // native format, and no full-size BGRA intermediate. The viewport is the
            // half-width packed target; sizes[2..3] stay the output's size.
            Uniforms p = u;
            p.dstRect[2] = float(ch->width / 2);
            renderer_.beginPass(ch->packed(), nullptr);
            renderer_.drawTexturedUYVY(src, p);
        } else {
            renderer_.beginPass(ch->target(), layout.canvas.background.data());
            renderer_.drawTextured(src, u);
        }
        renderer_.endPass();
        outputDraws_[ch->id] = {src, u};
        renderer_.copyToReadback(ch->readbackSource(), ch->readback(), slot);
        ++expected;
    }

    if (frameId % kPreviewEvery == 0) renderPreviews(layout);

    renderer_.endFrame();
    encodeMs_.add(msBetween(t0, Clock::now()));

    std::lock_guard l(syncMutex_);
    sync_.push_back({frameId, expected, 0, 0});
    while (sync_.size() > kSyncWindow) {
        auto& e = sync_.front();
        if (e.expected > 0) (e.delivered == e.expected ? framesComplete_ : framesPartial_)++;
        sync_.pop_front();
    }
}

// What a layer's title says: its own text, else its name up to " (" ("BOX1 (ZowieBoxPro-54506)"
// -> "BOX1"). At most 40 characters.
static std::string titleOf(const SourceConfig& sc) {
    std::string t = sc.titleText;
    if (t.empty()) {
        t = !sc.name.empty() ? sc.name : !sc.ndiName.empty() ? sc.ndiName : sc.id;
        auto cut = t.find(" (");
        if (cut != std::string::npos && cut > 0) t.resize(cut);
    }
    if (t.size() > 40) t.resize(40);
    return t;
}

// Titles: a tag per layer that has one switched on (white text on a dark box, in the built-in
// 5 x 7 font), sized to the layer and made again only when its text or size changes.
void Engine::updateTitles(const Layout& layout, const std::set<std::string>& needed) {
    for (auto& sc : layout.sources) {
        auto it = sources_.find(sc.id);
        if (it == sources_.end()) continue;
        SourceState& s = it->second;
        std::string text = sc.title && needed.count(sc.id) && sc.enabled ? titleOf(sc) : "";
        // A dot is about 1/100 of the layer's height (text 7% of it), smaller if the layer is too narrow.
        int n = static_cast<int>(text.size());
        int dot = std::clamp(static_cast<int>(std::lround(sc.rect.h / 100.0)), 2, 32);
        while (dot > 1 && (n * 6 - 1 + 8) * dot > sc.rect.w) --dot;
        std::string key = text.empty() ? "" : text + "\n" + std::to_string(dot);
        if (key == s.titleKey) continue;
        if (s.titleTex) renderer_.destroyTexture(s.titleTex), s.titleTex = 0;
        s.titleKey = key;
        if (text.empty()) continue;
        int pad = 2 * dot;
        s.titleW = (n * 6 - 1) * dot + 2 * pad;
        s.titleH = 7 * dot + 2 * pad;
        std::vector<uint8_t> px(size_t(s.titleW) * s.titleH * 4);
        for (size_t i = 0; i < px.size(); i += 4) px[i + 3] = 200;  // the box: black, a little see-through
        for (int c = 0; c < n; ++c) {
            const char* g = font5x7Glyph(text[c]);
            for (int gy = 0; gy < 7; ++gy)
                for (int gx = 0; gx < 5; ++gx) {
                    if (g[gy * 5 + gx] != '1') continue;
                    for (int y = 0; y < dot; ++y) {
                        uint8_t* row = &px[(size_t(pad + gy * dot + y) * s.titleW + pad + (c * 6 + gx) * dot) * 4];
                        std::fill(row, row + size_t(dot) * 4, uint8_t(255));
                    }
                }
        }
        s.titleTex = renderer_.createTexture(s.titleW, s.titleH, TexUsage::Upload);
        renderer_.uploadBGRA(s.titleTex, px.data(), s.titleW * 4);
    }
}

// Inside renderCanvas's pass: the layer's title over its top-left corner, as see-through as the layer.
void Engine::drawTitle(const SourceConfig& sc, const SourceState& s) {
    if (!s.titleTex) return;
    int margin = std::max(2, s.titleH / 5);
    Uniforms u = makeUniforms(float(sc.rect.x + margin), float(sc.rect.y + margin), float(s.titleW), float(s.titleH));
    u.sizes[0] = u.crop[2] = float(s.titleW);
    u.sizes[1] = u.crop[3] = float(s.titleH);
    u.fparams[3] = sc.opacity;
    u.iparams[3] |= 2;  // blend by the tag's own alpha
    renderer_.drawTextured(s.titleTex, u);
}

// Canvas: needed sources in order, each blended over the ones before it.
void Engine::renderCanvas(const Layout& layout, const std::set<std::string>& needed, Clock::time_point tick) {
    renderer_.beginPass(canvas_, layout.canvas.background.data());
    const bool hidden = celebration_ && celebrationPainter_.covers(celebration_->at(tick));
    for (auto& sc : layout.sources) {
        if (hidden) break;
        if (!needed.count(sc.id) || !sc.enabled || sc.opacity <= 0.f) continue;
        auto it = sources_.find(sc.id);
        if (it == sources_.end()) continue;
        SourceState& s = it->second;
        Uniforms u = makeUniforms(float(sc.rect.x), float(sc.rect.y), float(sc.rect.w), float(sc.rect.h));
        u.fparams[3] = sc.opacity;
        if ((sc.type == SourceType::Ndi || sc.type == SourceType::Capture) && s.signalLost) {
            if (const ImageTex* fb = fallbackFor(layout, sc)) {
                u.sizes[0] = u.crop[2] = float(fb->w);
                u.sizes[1] = u.crop[3] = float(fb->h);
                if (fb->hasAlpha) u.iparams[3] |= 2;
                renderer_.drawTextured(fb->tex, u);
                drawTitle(sc, s);
                continue;
            }
        }
        if (sc.type == SourceType::Solid || !s.hasFrame) {
            const float* c = sc.type == SourceType::Solid ? sc.color.data() : kNoSignal;
            std::copy(c, c + 3, u.bg);
            u.fparams[3] = sc.opacity * c[3];
            u.iparams[3] = 1;  // solid
            renderer_.drawTextured(canvas_, u);
            drawTitle(sc, s);
            continue;
        }
        bool cropped = sc.crop.w > 0 && sc.crop.h > 0;
        float cx = cropped ? float(sc.crop.x) : 0.f, cy = cropped ? float(sc.crop.y) : 0.f;
        float cw = cropped ? float(sc.crop.w) : float(s.w), ch = cropped ? float(sc.crop.h) : float(s.h);
        // Another shape than its rect: fill cuts the picture to the rect's shape (about its
        // middle); fit shows all of it on black. Stretch (the default) leaves both as they are.
        const float rectAspect = float(sc.rect.w) / float(std::max(1, sc.rect.h)), picAspect = cw / std::max(1.f, ch);
        if (sc.fit == ScaleMode::Fill && cw > 0 && ch > 0) {
            if (picAspect > rectAspect) {
                float keep = ch * rectAspect;
                cx += (cw - keep) / 2, cw = keep;
            } else {
                float keep = cw / rectAspect;
                cy += (ch - keep) / 2, ch = keep;
            }
        } else if (sc.fit == ScaleMode::Fit && cw > 0 && ch > 0 && std::fabs(picAspect - rectAspect) > 0.001f) {
            Uniforms bars = u;
            const float black[3] = {0.f, 0.f, 0.f};
            std::copy(black, black + 3, bars.bg);
            bars.iparams[3] = 1;  // solid
            renderer_.drawTextured(canvas_, bars);
            float dw = float(sc.rect.w), dh = float(sc.rect.h);
            if (picAspect > rectAspect) dh = dw / picAspect;
            else dw = dh * picAspect;
            u = makeUniforms(float(sc.rect.x) + (float(sc.rect.w) - dw) / 2, float(sc.rect.y) + (float(sc.rect.h) - dh) / 2, dw, dh);
            u.fparams[3] = sc.opacity;
        }
        u.sizes[0] = float(s.w);
        u.sizes[1] = float(s.h);
        u.crop[0] = cx;
        u.crop[1] = cy;
        u.crop[2] = cw;
        u.crop[3] = ch;
        if (s.hasAlpha) u.iparams[3] |= 2;  // blend by the image's own alpha too
        // A soft picture gains nothing from the sharper (and dearer) way of enlarging.
        if (sc.type == SourceType::Effect && s.w * s.h <= effects::kSoft) u.iparams[3] |= 8;
        renderer_.drawTextured(s.tex[s.current], u);
        drawTitle(sc, s);
    }
    if (fadeMs_ > 0) {
        double t = msBetween(fadeStart_, tick) / fadeMs_;
        if (t < 1.0) {
            const Rect& r = fadeRect_;
            Uniforms u = makeUniforms(float(r.x), float(r.y), float(r.w), float(r.h));
            u.crop[0] = float(r.x);
            u.crop[1] = float(r.y);
            u.crop[2] = float(r.w);
            u.crop[3] = float(r.h);
            u.sizes[0] = float(canvasW_);
            u.sizes[1] = float(canvasH_);
            u.fparams[3] = static_cast<float>(1.0 - t * t * (3.0 - 2.0 * t));  // smoothstep fade-out
            renderer_.drawTextured(fadeTex_, u);
        } else {
            fadeMs_ = 0;
        }
    }
    if (celebration_) celebrationPainter_.draw(celebration_->at(tick), {0, 0, canvasW_, canvasH_}, canvasW_, canvasH_, celebrationScreens_);
    renderer_.endPass();
}

void Engine::celebrate(std::shared_ptr<const Celebration> c) {
    std::lock_guard l(celebrationMutex_);
    celebrationWanted_ = std::move(c);
}

bool Engine::updateCelebration(const Layout& layout, Clock::time_point tick) {
    std::shared_ptr<const Celebration> next;
    {
        std::lock_guard l(celebrationMutex_);
        if (celebrationWanted_ && celebrationWanted_->over(tick)) celebrationWanted_.reset();
        next = celebrationWanted_;
    }
    if (next != celebration_) {
        if (celebration_) {
            // Its textures may still be in use by the frames on the GPU.
            renderer_.waitIdle();
            celebrationPainter_.release();
            for (auto& [id, o] : overlaid_) renderer_.destroyTexture(o.tex);
            overlaid_.clear();
        }
        celebration_ = next;
        // Copied to the GPU before it begins (it is asked for a moment ahead).
        if (celebration_) celebrationPainter_.prepare(celebration_);
    }
    if (celebration_) celebrationPainter_.load(12 << 20);
    if (!celebration_ || celebration_->at(tick) < 0) return false;
    celebrationScreens_ = celebrationScreens(layout);
    return true;
}

void Engine::celebrateOver(const OutputConfig& o, TexId& src, Uniforms& u, Clock::time_point tick) {
    // The picture upright and in its own colours; the output's rotation and colour correction
    // are applied afterwards, to picture and celebration alike.
    const bool sideways = o.rotation == 90 || o.rotation == 270;
    const int w = int(sideways ? u.sizes[3] : u.sizes[2]), h = int(sideways ? u.sizes[2] : u.sizes[3]);
    Overlaid& over = overlaid_[o.id];
    if (over.w != w || over.h != h) {
        if (over.tex) {
            renderer_.waitIdle();
            renderer_.destroyTexture(over.tex);
        }
        over = {renderer_.createTexture(w, h, TexUsage::RenderTarget), w, h};
    }
    Uniforms picture = u;
    picture.dstRect[2] = picture.sizes[2] = float(w);
    picture.dstRect[3] = picture.sizes[3] = float(h);
    picture.iparams[1] = 0;
    picture.iparams[3] &= ~4u;
    // Its part of the picture that spans all screens; one that samples a source of its own has no
    // place on the canvas and gets the picture to itself.
    const bool placed = o.source == "canvas";
    const Rect region = placed ? o.crop : Rect{0, 0, w, h};
    renderer_.beginPass(over.tex, u.bg);
    renderer_.drawTextured(src, picture);
    celebrationPainter_.draw(celebration_->at(tick), region, w, h, placed ? celebrationScreens_ : std::vector<CelebrationScreen>{{0, 0, float(w), float(h), 0}});
    renderer_.endPass();
    src = over.tex;
    u.crop[0] = u.crop[1] = 0;
    u.crop[2] = u.sizes[0] = float(w);
    u.crop[3] = u.sizes[1] = float(h);
    u.xform[0] = 1, u.xform[1] = u.xform[2] = u.xform[3] = 0;
    u.iparams[2] = scaleModeIndex(ScaleMode::Stretch);
    u.iparams[3] &= ~1u;
}

void Engine::syncDelivered(uint64_t frameId, bool delivered) {
    std::lock_guard l(syncMutex_);
    for (auto it = sync_.rbegin(); it != sync_.rend(); ++it) {
        if (it->frameId == frameId) {
            (delivered ? it->delivered : it->dropped)++;
            return;
        }
        if (it->frameId < frameId) return;
    }
}

// No frame for 2 s (or none at all 3 s after connecting) counts as a lost signal.
constexpr auto kSignalLostAfter = std::chrono::seconds(2);
constexpr auto kNoFirstFrameAfter = std::chrono::seconds(3);

const Engine::ImageTex* Engine::fallbackFor(const Layout& layout, const SourceConfig& sc) const {
    const WallConfig* w = layout.findWall(sc.group);
    const std::string& name = w && !w->fallbackImage.empty() ? w->fallbackImage : layout.fallbackImage;
    auto it = name.empty() ? fallbacks_.end() : fallbacks_.find(name);
    return it != fallbacks_.end() && it->second.uploaded ? &it->second : nullptr;
}

// Animated backgrounds. Drawn at up to 30 pictures a second and at the effect's own size at most
// (effects.hpp), then enlarged: on a canvas of several screens that is a small part of the work of
// drawing every pixel. Hidden ones aren't drawn and hold still.
//
// One effect stays on for `everyMinutes` when several take turns, else 20 minutes; then the next
// one (or the same one from its start) fades in over it. Starting over keeps the movement smooth:
// the clock reaches the GPU as a float, which gets too coarse for even motion after some hours.
constexpr double kEffectFadeS = 3.0, kEffectFirstFadeS = 1.0, kEffectRunS = 20 * 60;

void Engine::drawEffectSource(SourceState& s, bool shown, double fps, uint64_t frameId, double seconds, json& st) {
    const EffectLook& look = s.cfg.effect;
    const int every = std::max(1, static_cast<int>(std::lround(fps / 30.0)));
    st["inputFps"] = shown ? renderRate_.rate() / every : 0.0;
    st["status"] = !shown ? "hidden (not drawn)" : "ok";
    if (s.fxAt < 0) s.fxAt = seconds;
    if (!shown) {
        s.fxAt = seconds;
        return;
    }
    // Every second frame of a 60 fps canvas; always the first one, so there's a picture at once.
    if (s.hasFrame && frameId % static_cast<uint64_t>(every) != 0) return;
    // Turns and fades go by the time that passed; the movement doesn't jump after a held-up frame.
    const double passed = std::max(0.0, seconds - s.fxAt), dt = std::min(passed, 0.25);
    s.fxAt = seconds;
    s.fx.clock += dt * look.speed;
    s.fxNext.clock += dt * look.speed;
    s.fxAge += passed;

    const bool turns = look.cycle.size() > 1;
    // What should be on: the chosen effect, or while they take turns whichever is showing.
    std::string want = look.id;
    if (turns && !s.fx.id.empty() && std::find(look.cycle.begin(), look.cycle.end(), s.fx.id) != look.cycle.end()) want = s.fx.id;
    std::string after = want;
    if (turns) {
        auto it = std::find(look.cycle.begin(), look.cycle.end(), want);
        after = it == look.cycle.end() || ++it == look.cycle.end() ? look.cycle.front() : *it;
    }
    // One that can't be drawn is passed over, so the turns go on.
    std::string error;
    for (size_t i = 0; turns && i < look.cycle.size() && renderer_.effectState(after, error) < 0; ++i) {
        auto it = std::find(look.cycle.begin(), look.cycle.end(), after);
        after = ++it == look.cycle.end() ? look.cycle.front() : *it;
    }
    if (s.fxNext.id.empty()) {
        const bool over = !s.fx.id.empty() && s.fxAge >= (turns ? look.everyMinutes * 60.0 : kEffectRunS);
        const std::string next = s.fx.id != want ? want : over ? after : "";
        if (!next.empty()) {
            int ready = renderer_.effectState(next, error);
            if (ready > 0) s.fxNext = {next, 0.0}, s.fxFade = 0;
            else if (ready == 0) st["status"] = "getting ready";
            else {
                st["status"] = error;
                if (turns && s.fx.id.empty()) s.fxNext = {after, 0.0}, s.fxFade = 0;  // `after` was checked above
            }
        }
    }
    if (!s.fxNext.id.empty()) {
        s.fxFade += passed;
        if (s.fxFade >= (s.fx.id.empty() ? kEffectFirstFadeS : kEffectFadeS)) {
            s.fx = s.fxNext;
            s.fxNext = {};
            s.fxAge = 0;
        }
    }

    // The texture: the source's shape, at most as large as what it shows is drawn.
    int most = effects::kSoft;
    for (auto* r : {&s.fx, &s.fxNext})
        if (const effects::Effect* e = effects::find(r->id)) most = std::max(most, e->maxPixels);
    // Windows drawing on the processor (no graphics card): small, or it holds up everything else.
    if (renderer_.deviceName().find("Basic Render") != std::string::npos) most = 200000;
    const double shrink = std::min(1.0, std::sqrt(double(most) / (double(s.cfg.rect.w) * s.cfg.rect.h)));
    const int w = std::max(2, static_cast<int>(s.cfg.rect.w * shrink)) & ~1, h = std::max(2, static_cast<int>(s.cfg.rect.h * shrink)) & ~1;
    if (!s.texCount || s.w != w || s.h != h) {
        for (int i = 0; i < s.texCount; ++i) renderer_.destroyTexture(s.tex[i]);
        s.tex[0] = renderer_.createTexture(w, h, TexUsage::RenderTarget);
        s.texCount = 1;
        s.current = 0;
        s.w = w;
        s.h = h;
    }
    const float black[4] = {0.f, 0.f, 0.f, 1.f};
    auto draw = [&](const EffectRun& r, float opacity) {
        const effects::Effect* e = effects::find(r.id);
        if (!e || opacity <= 0.f || renderer_.effectState(r.id, error) <= 0) return;
        Uniforms u = makeUniforms(0, 0, float(w), float(h));
        u.fparams[0] = static_cast<float>(r.clock);
        u.fparams[1] = look.brightness;
        u.fparams[3] = opacity;
        float* to[3] = {u.bg, u.grade0, u.grade1};
        for (size_t i = 0; i < 3; ++i) {
            const auto& c = look.colors.size() == 3 ? look.colors[i] : e->colors[i];
            std::copy(c.begin(), c.end(), to[i]);
        }
        renderer_.drawEffect(r.id, u);
    };
    renderer_.beginPass(s.tex[0], black);
    draw(s.fx, 1.f);
    const double k = std::clamp(s.fxFade / (s.fx.id.empty() ? kEffectFirstFadeS : kEffectFadeS), 0.0, 1.0);
    draw(s.fxNext, static_cast<float>(k * k * (3.0 - 2.0 * k)));
    renderer_.endPass();
    s.hasFrame = true;
    st["width"] = w;
    st["height"] = h;
    st["effect"] = !s.fxNext.id.empty() ? s.fxNext.id : s.fx.id;
}

void Engine::updateSources(const Layout& layout, const std::set<std::string>& needed, uint64_t frameId, double seconds) {
    for (auto& [name, fb] : fallbacks_)
        if (!fb.pending.empty()) {
            renderer_.uploadBGRA(fb.tex, fb.pending.data(), fb.w * 4);
            fb.pending.clear();
            fb.pending.shrink_to_fit();
            fb.uploaded = true;
        }
    auto now = Clock::now();
    std::vector<std::string> restarts;
    {
        std::lock_guard l(videoRestartMutex_);
        restarts.swap(videoRestarts_);
    }
    for (auto& id : restarts) {
        auto it = sources_.find(id);
        if (it == sources_.end() || !it->second.video) continue;
        it->second.video->restart();
        it->second.playStart = now;
        if (it->second.pausedAt >= 0) it->second.pausedAt = 0;
        if (it->second.offAt >= 0) it->second.offAt = 0;
    }
    // Several layers showing the same stream on this canvas (one box in two tiles): the first copies
    // each frame to the GPU and the others draw its texture. A 4K60 stream is a gigabyte a second
    // to copy, and four tiles of two such streams took a 60 fps canvas down to 25.
    std::map<std::string, std::string> firstWith;  // stream -> the layer that copies it
    std::map<std::string, std::string> follows;    // layer -> the layer whose textures it draws
    for (auto& [id, s] : sources_) {
        const bool ndi = s.cfg.type == SourceType::Ndi;
        if (!s.rx || !needed.count(id) || (!ndi && s.cfg.type != SourceType::Capture)) continue;
        auto [it, first] = firstWith.emplace(ndi ? "n:" + s.cfg.ndiName : "c:" + s.cfg.device, id);
        if (!first) follows[id] = it->second;
    }
    // How large each stream is shown, as a share of its own size: the largest of its layers, times
    // how much the outputs enlarge the canvas. At half or less it is copied at half size.
    float enlarge = 1.f;
    std::set<std::string> shownWhole;  // sources an output shows by themselves, at the output's size
    for (auto& o : layout.outputs) {
        if (!o.enabled) continue;
        if (o.source != "canvas") {
            shownWhole.insert(o.source);
            continue;
        }
        if (o.crop.w <= 0 || o.crop.h <= 0) continue;
        float along = std::max(float(o.width) / float(o.crop.w), float(o.height) / float(o.crop.h));
        float across = std::max(float(o.width) / float(o.crop.h), float(o.height) / float(o.crop.w));
        enlarge = std::max(enlarge, o.rotation % 180 == 0 && o.angle == 0.f ? along : std::max(along, across));
    }
    std::map<std::string, float> shownAt;  // the copying layer -> the largest share its stream is shown at
    for (auto& [id, s] : sources_) {
        if (!s.rx || !needed.count(id) || (s.cfg.type != SourceType::Ndi && s.cfg.type != SourceType::Capture)) continue;
        auto f = follows.find(id);
        float& most = shownAt[f == follows.end() ? id : f->second];
        const bool cropped = s.cfg.crop.w > 0 && s.cfg.crop.h > 0;
        const float w = float(cropped ? s.cfg.crop.w : s.seenW), h = float(cropped ? s.cfg.crop.h : s.seenH);
        if (w <= 0 || h <= 0 || shownWhole.count(id)) most = 1.f;  // not known yet, or shown whole: as it comes
        else most = std::max(most, std::max(float(s.cfg.rect.w) * enlarge / w, float(s.cfg.rect.h) * enlarge / h));
    }
    // The frames to copy this time: their textures are mapped, filled side by side (one frame
    // each, on its own thread: five in turn took half of a 60 fps frame), then handed back.
    struct Copy {
        SourceState* s = nullptr;
        InputFrame f;
        TexId target = 0;
        int rowBytes = 0, rows = 0, div = 1;
        bool uyvy = false;
        uint8_t* dst = nullptr;
        int pitch = 0;
        bool mapped = false;
        std::vector<uint8_t> own;
    };
    std::vector<Copy> copies;
    json status = json::array();
    for (auto& [id, s] : sources_) {
        json st = {{"id", id}, {"type", toString(s.cfg.type)}, {"width", s.w}, {"height", s.h}};
        if (s.cfg.type == SourceType::TestPattern) {
            st["status"] = needed.count(id) ? "ok" : "hidden (not rendered)";
            st["inputFps"] = renderRate_.rate();
            // A frozen pattern only needs drawing once; a hidden one not at all.
            if (!needed.count(id) || (!s.cfg.animated && s.patternDrawn)) {
                status.push_back(st);
                continue;
            }
            s.patternDrawn = true;
            Uniforms u = makeUniforms(0, 0, float(s.w), float(s.h));
            u.fparams[0] = s.cfg.animated ? static_cast<float>(seconds) : 0.f;
            u.fparams[1] = kTileW;
            u.fparams[2] = kTileH;
            u.iparams[0] = s.cfg.animated ? static_cast<uint32_t>(frameId) : 0u;
            renderer_.beginPass(s.tex[0], nullptr);
            renderer_.drawTestPattern(u);
            renderer_.endPass();
        } else if (s.cfg.type == SourceType::Effect) {
            drawEffectSource(s, needed.count(id) > 0, idle_ ? kIdleFps : layout.frameRate, frameId, seconds, st);
        } else if (s.cfg.type == SourceType::Ndi || s.cfg.type == SourceType::Capture) {
            if (!s.rx) {
                st["status"] = s.cfg.type == SourceType::Capture ? s.error : ndi_ ? "receiver failed" : "NDI unavailable";
                s.signalLost = now - s.createdAt > kNoFirstFrameAfter;  // nothing will arrive
                st["signal"] = s.signalLost ? "lost" : "ok";
                if (s.signalLost && fallbackFor(layout, s.cfg)) st["showing"] = "fallback image";
            } else {
                const bool follower = follows.count(id) > 0;
                if (s.borrowed && !follower) {
                    // On its own again: the textures it drew were never its own. The newest frame
                    // once more, into textures of its own.
                    for (TexId& t : s.tex) t = 0;
                    s.w = s.h = s.current = 0;
                    s.div = 1;
                    s.hasFrame = s.borrowed = false;
                    s.rx->takeAgain();
                    s.lastSequence = 0;
                } else if (follower && !s.borrowed) {
                    for (int i = 0; i < s.texCount; ++i) renderer_.destroyTexture(s.tex[i]), s.tex[i] = 0;
                    for (TexId& t : s.packed)
                        if (t) renderer_.destroyTexture(t), t = 0;
                    s.texCount = 0;
                    s.hasFrame = false;  // until the pass below gives it the other layer's
                }
                // A layer drawn at the canvas's full rate gets its frames one after another instead
                // of the newest each time (io/frame_pacer.hpp).
                s.rx->pace(!idle_ && !follower && needed.count(id) && ndi_ && ndi_->evenFrames() ? layout.frameRate : 0.0);
                InputFrame f;
                if (s.rx->acquireLatest(f) && (follower || !needed.count(id))) {
                    // Not on screen (switched off, covered, or off the canvas), or another layer
                    // copies this stream: the frame is taken so the signal stays known, but not
                    // copied to the GPU. Every canvas has every input in its list, and copying
                    // them all cost each one gigabytes a second.
                    s.seenW = f.width;
                    s.seenH = f.height;
                    s.rx->release(f);
                    s.gotFrame = true;
                    s.lastFrameAt = now;
                    s.lastSequence = 0;  // not drawn: what it misses meanwhile isn't a skipped frame
                } else if (f.data) {
                    if (idle_) s.lastSequence = 0;  // at the idle rate nearly every frame is passed over
                    else {
                        if (s.lastSequence && f.sequence > s.lastSequence + 1) s.skipped += f.sequence - s.lastSequence - 1;
                        s.lastSequence = f.sequence;
                        ++s.drawn;
                    }
                    bool uyvy = f.uyvy && f.width % 2 == 0;
                    auto share = shownAt.find(id);
                    const int div = uyvy && share != shownAt.end() && share->second <= 0.5001f && f.width % 4 == 0 && f.height % 2 == 0 ? 2 : 1;
                    const int tw = f.width / div, th = f.height / div;
                    if (f.width != s.w || f.height != s.h || uyvy != (s.packed[0] != 0) || div != s.div) {
                        // New resolution or format: replace the textures (in-flight
                        // frames keep the old ones alive until they finish).
                        for (int i = 0; i < s.texCount; ++i) renderer_.destroyTexture(s.tex[i]);
                        for (TexId& t : s.packed)
                            if (t) renderer_.destroyTexture(t), t = 0;
                        s.texCount = 3;
                        for (int i = 0; i < 3; ++i) {
                            s.tex[i] = renderer_.createTexture(tw, th, uyvy ? TexUsage::RenderTarget : TexUsage::Upload);
                            if (uyvy) s.packed[i] = renderer_.createTexture(tw / 2, th, TexUsage::Upload);
                        }
                        s.w = f.width;
                        s.h = f.height;
                        s.div = div;
                    }
                    // Rotate through 3 textures so we never write one the GPU may still read.
                    s.current = (s.current + 1) % s.texCount;
                    // Copied below with the others (the frame is held until then).
                    Copy c;
                    c.s = &s;
                    c.f = f;
                    c.target = uyvy ? s.packed[s.current] : s.tex[s.current];
                    c.rowBytes = uyvy ? tw * 2 : tw * 4;
                    c.rows = th;
                    c.div = div;
                    c.uyvy = uyvy;
                    copies.push_back(std::move(c));
                    s.seenW = f.width;
                    s.seenH = f.height;
                    s.hasFrame = true;
                    inputBytes_ += static_cast<uint64_t>(uyvy ? tw * 2 : tw * 4) * static_cast<uint64_t>(th);
                    s.gotFrame = true;
                    s.lastFrameAt = now;
                } else if (!idle_ && !follower && s.hasFrame && s.lastSequence && !s.signalLost && needed.count(id)) {
                    ++s.repeated;  // on screen, and this canvas frame shows the frame the last one did
                }
                s.signalLost = s.gotFrame ? now - s.lastFrameAt > kSignalLostAfter : now - s.createdAt > kNoFirstFrameAfter;
                st["signal"] = s.signalLost ? "lost" : "ok";
                if (s.signalLost && fallbackFor(layout, s.cfg)) st["showing"] = "fallback image";
                st["status"] = s.rx->connected() ? "ok" : (s.gotFrame ? "no signal (holding last frame)" : "waiting for source");
                st["inputFps"] = s.rx->inputFps();
                st["framesReceived"] = s.rx->framesReceived();
                if (double sent = s.rx->sentFps(); sent > 0) st["sentFps"] = sent;
                st["framesDropped"] = s.rx->framesDropped();
                if (uint64_t moved = s.rx->moved()) st["moved"] = moved;
                st["framesDrawn"] = s.drawn;
                st["framesRepeated"] = s.repeated;
                st["framesSkipped"] = s.skipped;
                if (const NdiReceiver::Pacing p = s.rx->pacing(); p.step > 0)
                    st["paced"] = {{"step", p.step}, {"behind", p.behind}, {"late", p.late}, {"hurried", p.hurried}, {"lost", p.lost}};
                st["width"] = s.seenW;
                st["height"] = s.seenH;
                if (follower) st["sharedWith"] = follows[id];
                if (s.div > 1) st["copiedAt"] = std::to_string(s.seenW / s.div) + "x" + std::to_string(s.seenH / s.div);
            }
        } else if (s.cfg.type == SourceType::Video) {
            if (!s.video && !s.cfg.playlist.empty() && plainName(s.cfg.playlist) && now - s.playlistTried > std::chrono::seconds(2)) {
                // A playlist that had nothing to play: look again (videos may have been added).
                s.playlistTried = now;
                std::string next = playlistNext(playlistFiles(mediaDir_, s.cfg.playlist), s.videoFile);
                if (!next.empty()) {
                    std::string err;
                    s.videoFile = next;
                    s.video = openVideoFile(utf8(mediaDir_ / pathFromUtf8(next)), renderer_.nativeDevice(), false, err);
                    if (s.video) s.error.clear(), s.playStart = now;
                    else s.error = "cannot play " + next + ": " + err;
                }
            }
            if (!s.video) {
                st["status"] = s.error;
            } else {
                // Switched off: its clock stops, so the decoder (which only works to keep up with the
                // clock) idles. Switched back on: it carries on from where it was.
                if (!s.cfg.enabled && s.offAt < 0) {
                    s.offAt = s.pausedAt >= 0 ? s.pausedAt : std::chrono::duration<double>(now - s.playStart).count();
                } else if (s.cfg.enabled && s.offAt >= 0) {
                    s.playStart = now - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(s.offAt));
                    s.offAt = -1;
                }
                double t = s.offAt >= 0 ? s.offAt : s.pausedAt >= 0 ? s.pausedAt : std::chrono::duration<double>(now - s.playStart).count();
                if (auto f = s.video->frameDue(t)) {
                    bool gpu = f->gpuTexture != nullptr;
                    if (!s.texCount || s.w != f->width || s.h != f->height || s.gpuFrames != gpu) {
                        for (int i = 0; i < s.texCount; ++i) renderer_.destroyTexture(s.tex[i]);
                        s.tex[0] = renderer_.createTexture(f->width, f->height, gpu ? TexUsage::RenderTarget : TexUsage::Upload);
                        s.texCount = 1;
                        s.current = 0;
                        s.w = f->width;
                        s.h = f->height;
                        s.gpuFrames = gpu;
                    }
                    // Hidden videos keep time but aren't copied to the GPU.
                    if (needed.count(id)) {
                        bool ok = gpu ? renderer_.blitVideoFrame(s.tex[0], f->gpuTexture, f->arraySlice, f->colorSpace) : (renderer_.uploadBGRA(s.tex[0], f->bgra, f->stride), true);
                        if (ok) s.hasFrame = true;
                        else if (gpu && !s.softwareVideo) s.wantSoftwareVideo = true;
                        else s.error = "the GPU couldn't convert the video frame";
                    }
                }
                if (s.wantSoftwareVideo && !s.softwareVideo) {
                    // This GPU has no video processor for decoded frames (a software renderer, an old
                    // card): open the file again decoding on the CPU, which hands over BGRA.
                    s.softwareVideo = true;
                    std::string err;
                    auto sw = openVideoFile(utf8(mediaDir_ / pathFromUtf8(s.videoFile)), nullptr, s.cfg.playlist.empty() && s.cfg.loop, err);
                    if (sw) {
                        s.video = std::move(sw);
                        s.playStart = now;
                        if (s.pausedAt >= 0) s.pausedAt = 0;
                        std::cerr << "[engine] video '" << s.videoFile << "': the GPU can't convert its frames, decoding on the CPU\n";
                    } else {
                        s.error = "the GPU couldn't convert the video frame, and it can't be decoded on the CPU: " + err;
                    }
                }
                if (!s.cfg.playlist.empty() && s.offAt < 0 && s.pausedAt < 0) {
                    // Playlist: near the end of a file the next one is opened on another thread;
                    // when this one has played out (or broke), the next takes over.
                    double length = s.video->info().durationS;
                    bool over = s.video->finished() || s.video->status() != "ok";
                    if ((over || length <= 0 || t > length - 5.0) && !s.nextVideo.valid() && now - s.playlistTried > std::chrono::seconds(1)) {
                        std::string next = playlistNext(playlistFiles(mediaDir_, s.cfg.playlist), s.videoFile);
                        if (!next.empty()) {
                            std::string path = utf8(mediaDir_ / pathFromUtf8(next));
                            void* device = s.softwareVideo ? nullptr : renderer_.nativeDevice();
                            s.nextVideo = std::async(std::launch::async, [path, device, next] {
                                SourceState::NextVideo n;
                                n.file = next;
                                n.video = openVideoFile(path, device, false, n.error);
                                return n;
                            });
                        }
                    }
                    if (over && s.nextVideo.valid() && s.nextVideo.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                        SourceState::NextVideo n = s.nextVideo.get();
                        s.videoFile = n.file;  // a file that can't be played is passed over: the one after it is tried next
                        if (n.video) {
                            s.video = std::move(n.video);
                            s.playStart = now;
                            t = 0;
                            s.error.clear();
                        } else {
                            s.playlistTried = now;
                            std::cerr << "[engine] playlist '" << s.cfg.playlist << "': cannot play " << n.file << ": " << n.error << "\n";
                        }
                    }
                }
                VideoInfo vi = s.video->info();
                std::string vs = s.video->status();
                st["status"] = vs != "ok" ? vs : !s.error.empty() ? s.error : s.video->finished() ? "ended (holding the last frame)" : s.offAt >= 0 ? "off (not decoding)" : s.pausedAt >= 0 ? "paused" : "playing";
                st["video"] = {{"width", vi.width},  {"height", vi.height},       {"fps", vi.fps},
                               {"codec", vi.codec},  {"hardware", vi.hardware}, {"decoder", vi.decoder},   {"durationS", vi.durationS},
                               {"positionS", vi.durationS > 0 ? std::fmod(t, vi.durationS) : t},
                               // Paused or off, the decoder idles: its last rate says nothing about the file.
                               {"decodeFps", s.pausedAt >= 0 || s.offAt >= 0 ? 0.0 : s.video->decodeFps()}, {"playing", s.pausedAt < 0},
                               {"hdr", vi.hdr},      {"bitDepth", vi.bitDepth}, {"file", s.videoFile}};
                if (!s.cfg.playlist.empty()) st["video"]["playlist"] = s.cfg.playlist;
                st["width"] = s.w;
                st["height"] = s.h;
            }
        } else if (s.cfg.type == SourceType::Image) {
            if (!s.pending.empty()) {
                renderer_.uploadBGRA(s.tex[0], s.pending.data(), s.w * 4);
                s.pending.clear();
                s.pending.shrink_to_fit();
                s.hasFrame = true;
            }
            st["status"] = s.error.empty() ? "ok" : s.error;
        } else {
            st["status"] = "ok";
        }
        status.push_back(st);
    }
    for (Copy& c : copies) {
        c.dst = renderer_.mapUpload(c.target, c.pitch);
        c.mapped = c.dst != nullptr;
        if (!c.mapped) {
            c.own.resize(static_cast<size_t>(c.rowBytes) * c.rows);
            c.dst = c.own.data();
            c.pitch = c.rowBytes;
        }
    }
    auto fill = [](const Copy& c) {
        if (c.div == 2) return halveUyvy(c.f.data, c.f.stride, c.f.width, c.f.height, c.dst, c.pitch);
        for (int y = 0; y < c.rows; ++y) std::memcpy(c.dst + static_cast<size_t>(y) * c.pitch, c.f.data + static_cast<size_t>(y) * c.f.stride, c.rowBytes);
    };
    std::vector<std::future<void>> side;
    for (size_t i = 1; i < copies.size(); ++i) side.push_back(std::async(std::launch::async, fill, std::cref(copies[i])));
    if (!copies.empty()) fill(copies[0]);
    for (auto& f : side) f.get();
    for (Copy& c : copies) {
        if (c.mapped) renderer_.unmapUpload(c.target);
        else renderer_.uploadBGRA(c.target, c.own.data(), c.pitch);
        if (c.uyvy) {
            renderer_.beginPass(c.s->tex[c.s->current], nullptr);
            renderer_.drawUnpackUYVY(c.target);
            renderer_.endPass();
        }
        c.s->rx->release(c.f);
    }
    for (auto& [id, first] : follows) {
        SourceState& s = sources_.at(id);
        const SourceState& from = sources_.at(first);
        for (int i = 0; i < 3; ++i) s.tex[i] = from.tex[i];
        s.current = from.current;
        s.w = from.w;
        s.h = from.h;
        s.hasFrame = from.hasFrame;
        s.div = from.div;
        s.borrowed = true;
    }
    std::lock_guard l(statusMutex_);
    sourceStatus_ = std::move(status);
}

void Engine::renderPreviews(const Layout& layout) {
    auto now = Clock::now();
    std::vector<std::string> wanted;
    {
        std::lock_guard l(previewReqMutex_);
        for (auto it = previewRequests_.begin(); it != previewRequests_.end();) {
            if (now - it->second > kPreviewKeepAlive) it = previewRequests_.erase(it);
            else wanted.push_back((it++)->first);
        }
    }
    for (auto& target : wanted) {
        TexId src = 0;
        int sw = 0, sh = 0;
        const OutputDraw* draw = nullptr;  // outputs: redrawn small with this frame's mapping
        if (target == "canvas") {
            src = view_.tex;
            sw = canvasW_;
            sh = canvasH_;
        } else {
            auto it = outputDraws_.find(target);
            const OutputConfig* o = layout.findOutput(target);
            if (it == outputDraws_.end() || !o || !o->enabled) continue;
            draw = &it->second;
            src = draw->src;
            sw = static_cast<int>(draw->u.sizes[2]);
            sh = static_cast<int>(draw->u.sizes[3]);
        }
        int maxW = target == "canvas" ? 960 : 480;
        int pw = std::min(maxW, sw);
        int ph = std::max(1, static_cast<int>(std::lround(double(pw) * sh / sw)));
        if (ph > maxW) {
            ph = maxW;
            pw = std::max(1, static_cast<int>(std::lround(double(ph) * sw / sh)));
        }

        std::shared_ptr<PreviewState> pv;
        {
            std::lock_guard l(channelsMutex_);
            auto it = previews_.find(target);
            // A size change is handled by reconcile() between frames (it needs a GPU wait).
            if (it != previews_.end() && (it->second->w != pw || it->second->h != ph)) continue;
            if (it == previews_.end()) {
                pv = std::make_shared<PreviewState>();
                pv->target = target;
                pv->w = pw;
                pv->h = ph;
                pv->tex = renderer_.createTexture(pw, ph, TexUsage::RenderTarget);
                pv->rb = renderer_.createReadback(pw, ph, 2);
                previews_[target] = pv;
                previewByReadback_[pv->rb] = pv;
            } else {
                pv = it->second;
            }
        }
        int slot = pv->ring.acquire();
        if (slot < 0) continue;
        Uniforms u = makeUniforms(0, 0, float(pw), float(ph));
        if (draw) {
            u = draw->u;
            u.dstRect[2] = u.sizes[2] = float(pw);
            u.dstRect[3] = u.sizes[3] = float(ph);
        } else {
            u.crop[2] = u.sizes[0] = view_.w;
            u.crop[3] = u.sizes[1] = view_.h;
        }
        renderer_.beginPass(pv->tex, nullptr);
        renderer_.drawTextured(src, u);
        renderer_.endPass();
        renderer_.copyToReadback(pv->tex, pv->rb, slot);
    }
}

// ---------------------------------------------------------------------------
// Keeping GPU resources in step with the layout
// ---------------------------------------------------------------------------

std::unique_ptr<VideoSink> Engine::makeSink(const std::string& ndiName, std::string& kind) {
    if (ndi_) {
        // A sender that just closed can hold the name for a moment; retry briefly.
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (auto s = ndi_->createSender(ndiName)) return s;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        std::cerr << "[engine] NDI sender '" << ndiName << "' failed; using null sink\n";
    }
    return createNullSink();
}

void Engine::retrySenders() {
    senderRetryAt_ = Clock::now() + std::chrono::seconds(3);
    std::vector<std::shared_ptr<OutputChannel>> stuck;
    {
        std::lock_guard l(channelsMutex_);
        for (auto& [id, ch] : channels_)
            if (ch->sinkKind() == "null") stuck.push_back(ch);
    }
    for (auto& ch : stuck)
        if (auto s = ndi_->createSender(ch->ndiName)) {
            ch->replaceSink(std::move(s));
            std::cerr << "[engine] NDI sender '" << ch->ndiName << "' started (it couldn't at first)\n";
        }
}

void Engine::restartVideo(const std::string& sourceId) {
    std::lock_guard l(videoRestartMutex_);
    videoRestarts_.push_back(sourceId);
}

void Engine::destroySource(SourceState& s) {
    s.rx.reset();
    if (s.nextVideo.valid()) s.nextVideo.wait();  // a playlist's next file, being opened
    s.nextVideo = {};
    s.video.reset();  // before its textures: hardware decoders hold GPU surfaces
    for (int i = 0; i < s.texCount; ++i) renderer_.destroyTexture(s.tex[i]);
    for (TexId& t : s.packed)
        if (t) renderer_.destroyTexture(t), t = 0;
    s.texCount = 0;
    s.hasFrame = false;
    if (s.titleTex) renderer_.destroyTexture(s.titleTex), s.titleTex = 0;
    s.titleKey.clear();
}

// Display outputs: a window opened on the monitor an output names, closed when the output goes,
// is turned off or names another monitor. One that couldn't open is tried again when asked.
void Engine::freeRing(DisplayOut& d) {
    for (TexId t : d.ring) renderer_.destroyTexture(t);
    d.ring.clear();
    d.ringW = d.ringH = d.head = d.filled = 0;
}

// Monitors in use by display outputs, across all canvases: one window per monitor (two would take
// turns on top of each other, the screen flashing between them).
namespace {
std::mutex monitorsMutex;
std::map<std::string, std::string> monitorOwners;  // monitor -> "canvas / output"
}  // namespace

void Engine::closeDisplay(DisplayOut& d) {
    if (d.claimed) {
        std::lock_guard l(monitorsMutex);
        monitorOwners.erase(d.monitor);
        d.claimed = false;
    }
    freeRing(d);
    if (d.id) renderer_.destroyDisplay(d.id);
    d.id = 0;
}

// Display outputs: a window opened on the monitor an output names, closed when the output goes,
// is turned off, names another monitor or another mode. One that couldn't open is tried again when asked.
void Engine::syncDisplays(const Layout& layout, bool retryFailed) {
    // Which monitor each display name is now: an output follows its monitor when Windows renames
    // it, and closes (instead of landing on another screen) while its monitor is off.
    const auto monitors = listMonitorIdentities();
    std::map<std::string, std::string> learned;  // output id -> its monitor's id, known from now on
    for (auto it = displays_.begin(); it != displays_.end();) {
        const OutputConfig* o = layout.findOutput(it->first);
        DisplayOut& d = it->second;
        bool keep = o && o->enabled && o->display == d.wanted && o->displayId == d.wantedId && o->modeWidth == d.modeW && o->modeHeight == d.modeH &&
                    o->modeHz == d.modeHz && (d.id || !retryFailed);
        if (keep && d.id) {
            MonitorMatch m = matchMonitor(o->display, o->displayId, monitors);
            keep = m.error.empty() && m.name == d.monitor;
            if (!keep) std::cerr << "[engine] display output '" << it->first << "': its monitor left " << d.monitor << "; closing it\n";
        }
        if (keep) {
            ++it;
            continue;
        }
        closeDisplay(it->second);
        it = displays_.erase(it);
    }
    for (auto& o : layout.outputs) {
        if (o.display.empty() || !o.enabled || displays_.count(o.id)) continue;
        DisplayOut d;
        MonitorMatch match = matchMonitor(o.display, o.displayId, monitors);
        const std::string monitor = match.error.empty() ? match.name : o.display;
        d.monitor = monitor;
        d.wanted = o.display;
        d.wantedId = o.displayId;
        d.label = match.label;
        d.error = match.error;
        d.modeW = o.modeWidth;
        d.modeH = o.modeHeight;
        d.modeHz = o.modeHz;
        for (auto& [oid, other] : displays_)
            if (d.error.empty() && other.error.rfind("its monitor is off", 0) != 0 && other.monitor == monitor) d.error = monitor + " already shows the output " + oid;
        if (d.error.empty()) {
            std::lock_guard l(monitorsMutex);
            auto [it, fresh] = monitorOwners.emplace(monitor, "the canvas \"" + layout.name + "\" (" + o.name + ")");
            if (fresh) d.claimed = true;
            else d.error = monitor + " is already used by " + it->second + ": a monitor shows one output";
        }
        // The mode first: the window and its swap chain take the monitor's size when they open.
        if (d.error.empty() && o.modeWidth > 0 && !renderer_.setDisplayMode(monitor, o.modeWidth, o.modeHeight, o.modeHz, d.modeError))
            std::cerr << "[engine] display output '" << o.id << "': " << d.modeError << "\n";
        if (d.error.empty()) d.id = renderer_.createDisplay(monitor, d.error);
        if (!d.id && !retryFailed) std::cerr << "[engine] display output '" << o.id << "': " << d.error << "\n";
        if (d.id && retryFailed) std::cerr << "[engine] display output '" << o.id << "' opened on " << monitor << (d.label.empty() ? "" : " (" + d.label + ")") << "\n";
        if (d.id && !match.learnedId.empty()) {
            learned[o.id] = match.learnedId;
            d.wantedId = match.learnedId;  // so saving it below doesn't reopen the display
        }
        displays_[o.id] = d;
    }
    if (!learned.empty()) {
        // Remember which monitor each of these outputs is on, so it stays there from now on.
        LayoutStore::setRequestCanvas(canvasId_);
        store_.mutateActive([&](Layout& l) {
            for (auto& [oid, id] : learned)
                if (OutputConfig* o = l.findOutput(oid); o && o->displayId.empty()) o->displayId = id;
            return true;
        });
    }
    std::lock_guard l(displayStatusMutex_);
    json status = json::object();
    for (auto& [oid, d] : displays_) {
        // Keeps what reached the monitor (refreshed every 30 frames) while it's the same window.
        json j = displayStatus_.contains(oid) && d.id && displayStatus_[oid].value("open", false) && displayStatus_[oid].value("monitor", "") == d.monitor
                     ? displayStatus_[oid] : json::object();
        j.update(displayStatusOf(d.monitor, d.error, d.modeError, d.id != 0));
        if (d.modeError.empty()) j.erase("modeError");
        if (!d.label.empty()) j["label"] = d.label;
        j["waiting"] = !d.id && d.error.rfind("its monitor is off", 0) == 0;
        status[oid] = j;
    }
    displayStatus_ = status;
}

void Engine::reconcile(const Layout& layout) {
    // Sound outputs line up with the wall by default: a frame reaches the screens about half a
    // frame (waiting for the next render) + ~55 ms (rendering, NDI to the receivers, their
    // refresh and scan-out) + their buffer after it arrives here. The TVs' own processing isn't
    // known: each output's trim adds it.
    audio_->configure(layout.audioOutputs, layout.receiverBufferMs + 500.0 / layout.frameRate + 55.0);
    bool canvasChanged = layout.canvas.width != canvasW_ || layout.canvas.height != canvasH_;
    bool outputsResized = false;
    {
        std::lock_guard l(channelsMutex_);
        for (auto& [id, ch] : channels_) {
            const OutputConfig* o = layout.findOutput(id);
            if (!o || o->width != ch->width || o->height != ch->height) outputsResized = true;
        }
    }
    if (canvasChanged || outputsResized) {
        // Preview sizes depend on these; drop them all (recreated on demand).
        renderer_.waitIdle();
        std::lock_guard l(channelsMutex_);
        for (auto& [id, pv] : previews_) {
            renderer_.destroyReadback(pv->rb);
            renderer_.destroyTexture(pv->tex);
        }
        previews_.clear();
        previewByReadback_.clear();
    }

    // Canvas
    if (canvasChanged) {
        // reached only after the waitIdle above, so the fade texture is not in use
        if (fadeTex_) renderer_.destroyTexture(fadeTex_);
        fadeTex_ = 0;
        fadeMs_ = 0;
        if (canvas_) renderer_.destroyTexture(canvas_);
        canvas_ = renderer_.createTexture(layout.canvas.width, layout.canvas.height, TexUsage::RenderTarget);
        canvasW_ = layout.canvas.width;
        canvasH_ = layout.canvas.height;
    }

    // Sources: recreate only those whose type, NDI name or pattern size changed. An NDI
    // source that goes away hands its receiver (and last frame) to a new source showing
    // the same stream, so recalling a preset doesn't reconnect streams it keeps.
    std::multimap<std::string, SourceState> spare;
    for (auto it = sources_.begin(); it != sources_.end();) {
        const SourceConfig* c = layout.findSource(it->first);
        bool keep = c && c->type == it->second.cfg.type && c->ndiName == it->second.cfg.ndiName &&
                    c->image == it->second.cfg.image && c->video == it->second.cfg.video && c->playlist == it->second.cfg.playlist &&
                    c->device == it->second.cfg.device &&
                    (c->type != SourceType::TestPattern || (c->rect.w == it->second.w && c->rect.h == it->second.h));
        if (keep) {
            if (c->animated != it->second.cfg.animated) it->second.patternDrawn = false;
            SourceState& v = it->second;
            if (v.video) {
                if (c->playlist.empty() && c->loop != v.cfg.loop) v.video->setLoop(c->loop);
                double pos = v.offAt >= 0 ? v.offAt : std::chrono::duration<double>(Clock::now() - v.playStart).count();
                if (!c->playing && v.pausedAt < 0) v.pausedAt = pos;  // pause: hold the position
                if (c->playing && v.pausedAt >= 0) {                  // resume from it
                    v.playStart = Clock::now() - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(v.pausedAt));
                    v.pausedAt = -1;
                }
            }
            it->second.cfg = *c;
            ++it;
        } else {
            if (it->second.cfg.type == SourceType::Ndi && it->second.rx) spare.emplace(it->second.cfg.ndiName, std::move(it->second));
            else destroySource(it->second);
            it = sources_.erase(it);
        }
    }
    for (auto& c : layout.sources) {
        if (sources_.count(c.id)) continue;
        if (c.type == SourceType::Ndi) {
            auto sp = spare.find(c.ndiName);
            if (sp != spare.end()) {
                SourceState& s = sources_[c.id];
                s = std::move(sp->second);
                s.cfg = c;
                spare.erase(sp);
                continue;
            }
        }
        SourceState& s = sources_[c.id];
        s.cfg = c;
        if (c.type == SourceType::TestPattern) {
            s.w = c.rect.w;
            s.h = c.rect.h;
            s.tex[0] = renderer_.createTexture(s.w, s.h, TexUsage::RenderTarget);
            s.texCount = 1;
            s.hasFrame = true;
        } else if (c.type == SourceType::Ndi && ndi_) {
            s.rx = ndi_->createReceiver(c.ndiName);
        } else if (c.type == SourceType::Capture) {
            // Shared with any other canvas showing the same device (it can only be opened once).
            if (c.device.empty()) s.error = "no capture device chosen";
            else if (!(s.rx = openCapture(c.device, s.error))) std::cerr << "[engine] capture '" << c.device << "': " << s.error << "\n";
        } else if (c.type == SourceType::Video) {
            if (!c.playlist.empty()) {
                // A folder of videos: the first one now, the rest as each ends (see the frame loop).
                auto files = playlistFiles(mediaDir_, c.playlist);
                if (!plainName(c.playlist)) s.error = "bad playlist name";
                else if (files.empty()) s.error = "playlist '" + c.playlist + "' has no videos (.mp4 .mov .m4v) yet", s.playlistTried = Clock::now();
                else s.videoFile = files.front();
            } else if (!plainName(c.video)) {
                s.error = c.video.empty() ? "no video chosen" : "bad video name";
            } else {
                s.videoFile = c.video;
            }
            if (!s.videoFile.empty()) {
                std::string err;
                s.video = openVideoFile(utf8(mediaDir_ / pathFromUtf8(s.videoFile)), renderer_.nativeDevice(), c.playlist.empty() && c.loop, err);
                if (!s.video) s.error = "cannot play " + s.videoFile + ": " + err, s.playlistTried = Clock::now();
            }
            s.playStart = Clock::now();
            s.pausedAt = c.playing ? -1 : 0;
        } else if (c.type == SourceType::Image) {
            // Decoded here, uploaded on the next frame. Names are plain file names inside the media folder.
            std::string err;
            bool safe = !c.image.empty() && c.image.find_first_of("/\\") == std::string::npos && c.image.find("..") == std::string::npos;
            if (!safe) s.error = c.image.empty() ? "no image chosen" : "bad image name";
            else if (!loadImageBGRA(utf8(mediaDir_ / pathFromUtf8(c.image)), s.pending, s.w, s.h, err)) s.error = "image not found or unreadable: " + err;
            else {
                for (size_t i = 3; i < s.pending.size() && !s.hasAlpha; i += 4) s.hasAlpha = s.pending[i] < 255;
                s.tex[0] = renderer_.createTexture(s.w, s.h, TexUsage::Upload);
                s.texCount = 1;
            }
        }
    }
    for (auto& [name, s] : spare) destroySource(s);

    // Fallback images: load the ones the layout names, free the rest.
    std::set<std::string> wanted;
    if (!layout.fallbackImage.empty()) wanted.insert(layout.fallbackImage);
    for (auto& w : layout.walls)
        if (!w.fallbackImage.empty()) wanted.insert(w.fallbackImage);
    for (auto it = fallbacks_.begin(); it != fallbacks_.end();) {
        if (wanted.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second.tex) renderer_.destroyTexture(it->second.tex);
        it = fallbacks_.erase(it);
    }
    for (auto& name : wanted) {
        if (fallbacks_.count(name) || name.find_first_of("/\\") != std::string::npos || name.find("..") != std::string::npos) continue;
        ImageTex& fb = fallbacks_[name];
        if (!loadImageBGRA(utf8(mediaDir_ / pathFromUtf8(name)), fb.pending, fb.w, fb.h, fb.error)) {
            std::cerr << "[engine] fallback image '" << name << "': " << fb.error << "\n";
            continue;
        }
        for (size_t i = 3; i < fb.pending.size() && !fb.hasAlpha; i += 4) fb.hasAlpha = fb.pending[i] < 255;
        fb.tex = renderer_.createTexture(fb.w, fb.h, TexUsage::Upload);
    }

    // Outputs: a channel is recreated only when its resolution or stream name
    // changes. Crop, rotation, scaling, source and enable apply live per frame.
    std::vector<std::shared_ptr<OutputChannel>> retired;
    {
        std::lock_guard l(channelsMutex_);
        for (auto it = channels_.begin(); it != channels_.end();) {
            const OutputConfig* o = layout.findOutput(it->first);
            bool keep = o && o->display.empty() && o->width == it->second->width && o->height == it->second->height &&
                        o->ndiName == it->second->ndiName && (o->pixelFormat == PixelFormat::Uyvy) == it->second->uyvy;
            if (keep) {
                ++it;
            } else {
                retired.push_back(it->second);
                channelByReadback_.erase(it->second->readback());
                it = channels_.erase(it);
            }
        }
    }
    if (!retired.empty()) {
        for (auto& ch : retired) ch->shutdown();  // also releases their NDI names
        renderer_.waitIdle();
        for (auto& ch : retired) ch->destroyGpuResources();
        retired.clear();
        // Frames in flight counted on the streams just closed: they can't arrive now, and that's
        // the change asked for, not a delivery failure. Not counted either way.
        std::lock_guard l(syncMutex_);
        sync_.clear();
    }
    for (auto& o : layout.outputs) {
        if (!o.display.empty()) continue;  // a display output: no stream (see syncDisplays)
        {
            std::lock_guard l(channelsMutex_);
            if (channels_.count(o.id)) continue;
        }
        std::string kind;
        auto ch = std::make_shared<OutputChannel>(o.id, o.width, o.height, o.ndiName, layout.frameRate,
                                                  o.pixelFormat == PixelFormat::Uyvy, renderer_, makeSink(o.ndiName, kind));
        ch->onDelivered = [this](uint64_t f) { syncDelivered(f, true); };
        ch->onDropped = [this](uint64_t f) { syncDelivered(f, false); };
        std::lock_guard l(channelsMutex_);
        channelByReadback_[ch->readback()] = ch;
        channels_[o.id] = ch;
    }
    syncDisplays(layout, false);
    view_ = {};  // may point at a source texture destroyed above; set again next frame
    std::cerr << "[engine] applied layout '" << layout.id << "': canvas " << canvasW_ << "x" << canvasH_ << ", "
              << sources_.size() << " source(s), " << layout.outputs.size() << " output(s)\n";
}

// ---------------------------------------------------------------------------
// Introspection
// ---------------------------------------------------------------------------

json Engine::metrics() {
    auto layout = store_.snapshot(canvasId_);
    if (!layout) return json::object();
    json outputs = json::array();
    std::vector<std::pair<std::string, std::shared_ptr<OutputChannel>>> chans;
    {
        std::lock_guard l(channelsMutex_);
        for (auto& [id, ch] : channels_) chans.emplace_back(id, ch);
    }
    uint64_t minId = UINT64_MAX, maxId = 0;
    double readbackBytesPerSec = 0;
    json displays;
    {
        std::lock_guard l(displayStatusMutex_);
        displays = displayStatus_;
    }
    for (auto& o : layout->outputs) {
        if (!o.display.empty()) {
            // A display output: the monitor it's on and what reached it.
            json d = displays.contains(o.id) ? displays[o.id] : json{{"monitor", o.display}, {"error", o.enabled ? "starting" : "switched off"}, {"open", false}};
            json m = {{"id", o.id}, {"name", o.name}, {"sink", "display"}, {"display", o.display}, {"enabled", o.enabled}};
            for (auto& [k, v] : d.items()) m[k] = v;
            outputs.push_back(m);
            continue;
        }
        auto it = std::find_if(chans.begin(), chans.end(), [&](auto& p) { return p.first == o.id; });
        if (it == chans.end()) continue;
        OutputMetrics m = it->second->metrics();
        if (o.enabled) readbackBytesPerSec += double(it->second->bytesPerFrame()) * m.fps;
        if (o.enabled && m.sent > 0) {
            minId = std::min(minId, m.lastFrameId);
            maxId = std::max(maxId, m.lastFrameId);
        }
        outputs.push_back({{"id", o.id},
                           {"name", o.name},
                           {"ndiName", o.ndiName},
                           {"sink", it->second->sinkKind()},
                           {"error", ndi_ && it->second->sinkKind() == "null" ? "its NDI stream couldn't start (the name is still held, usually by a stream being closed); trying again every 3 s" : ""},
                           {"pixelFormat", it->second->uyvy ? "uyvy" : "bgra"},
                           {"enabled", o.enabled},
                           {"width", o.width},
                           {"height", o.height},
                           {"fps", m.fps},
                           {"framesSent", m.sent},
                           {"droppedNoBuffer", m.droppedNoSlot},
                           {"droppedQueue", m.droppedQueue},
                           {"queueDepth", m.queueDepth},
                           {"buffersInUse", m.slotsInUse},
                           {"sendMs", m.sendMs},
                           {"sendMsMax", m.sendMsMax},
                           {"latencyMs", m.latencyMs},
                           {"lastFrameId", m.lastFrameId},
                           {"connections", m.connections}});
    }
    json sync;
    {
        std::lock_guard l(syncMutex_);
        uint64_t total = framesComplete_ + framesPartial_;
        sync = {{"framesComplete", framesComplete_},
                {"framesPartial", framesPartial_},
                {"completeRatio", total ? double(framesComplete_) / double(total) : 1.0},
                {"lastFrameIdSpread", maxId >= minId && maxId ? maxId - minId : 0}};
    }
    json src;
    {
        std::lock_guard l(statusMutex_);
        src = sourceStatus_;
    }
    return {{"engine",
             {{"backend", renderer_.backendName()},
              {"device", renderer_.deviceName()},
              {"targetFps", targetFps_.load()},
              {"renderFps", renderRate_.rate()},
              {"frameId", frameId_.load()},
              {"stage", stage_.load()},
              {"encodeMs", encodeMs_.value()},
              {"gpuWaitMs", waitMs_.value()},
              {"gpuMs", gpuMs_.value()},
              {"frameMs", frameMs_.value()},
              {"frameMsMax", frameMs_.takeMax()},
              {"tickJitterMs", jitterMs_.value()},
              {"tickJitterMsMax", jitterMs_.takeMax()},
              {"gpuUtilization", renderer_.gpuUtilization()},
              {"readbackMBps", readbackBytesPerSec / 1e6},
              {"lateFrames", lateFrames_.load()},
              {"unpacedWaits", unpacedWaits_.load()},
              {"directFrames", directFrames_.load()},
              {"idle", idle_.load()},
              // Why it is rendering at full rate, when it would otherwise idle.
              {"awake", std::string(idle_.load() ? "" : std::array<const char*, 6>{"", "a screen is open", "a receiver is connected", "a picture was asked for", "a crossfade", "the layout changed"}[static_cast<size_t>(std::clamp(awake_.load(), 0, 5))])},
              {"inputCopiedMB", static_cast<double>(inputBytes_.load()) / 1e6},
              {"ndi", ndi_ ? ndi_->version() : "unavailable"},
              {"layout", layout->id},
              {"uptimeSec", std::chrono::duration<double>(Clock::now() - start_).count()}}},
            {"sources", src},
            {"outputs", outputs},
            {"sync", sync}};
}

json Engine::sourceStatus() {
    std::lock_guard l(statusMutex_);
    return sourceStatus_;
}

std::vector<std::string> Engine::discoveredNdiSources() { return ndi_ ? ndi_->discoveredSources() : std::vector<std::string>{}; }

bool Engine::previewJpeg(const std::string& target, std::string& jpeg) {
    wanted();
    {
        std::lock_guard l(previewReqMutex_);
        previewRequests_[target] = Clock::now();
    }
    std::shared_ptr<PreviewState> pv;
    {
        std::lock_guard l(channelsMutex_);
        auto it = previews_.find(target);
        if (it != previews_.end()) pv = it->second;
    }
    if (!pv) return false;
    std::vector<uint8_t> bgra;
    {
        std::lock_guard l(pv->m);
        if (!pv->has) return false;
        bgra = pv->bgra;
    }
    jpeg = encodeJpegBGRA(bgra.data(), pv->w, pv->h, pv->w * 4, 80);
    return !jpeg.empty();
}

bool Engine::snapshotJpeg(const std::string& outputId, std::string& jpeg, uint64_t& frameId) {
    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    if (!snapshotBgra(outputId, bgra, w, h, frameId)) return false;
    jpeg = encodeJpegBGRA(bgra.data(), w, h, w * 4, 92);
    return !jpeg.empty();
}

bool Engine::snapshotBgra(const std::string& outputId, std::vector<uint8_t>& bgra, int& w, int& h, uint64_t& frameId) {
    std::shared_ptr<OutputChannel> ch;
    {
        std::lock_guard l(channelsMutex_);
        auto it = channels_.find(outputId);
        if (it == channels_.end()) return false;
        ch = it->second;
    }
    std::vector<uint8_t> data;
    wanted();
    if (!ch->snapshot(data, w, h, frameId, 1000)) return false;
    if (ch->uyvy) decodeUyvyToBgra(data.data(), w, h, w * 2, bgra);
    else bgra.swap(data);
    return true;
}

}  // namespace mosaic
