// The receiver: its displays (stream + where on screen), one input per stream, and the
// render loop that shows the same engine frame on every display each refresh.
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "../../engine/src/io/frame_pacer.hpp"  // which frame of a stream to show next: the same rule as the engine's
#include "frames.hpp"
#include "presenter.hpp"

namespace mosaic::rx {

// An NDI input shown straight from the network, not through the engine: where on the display, and
// which part of the input's picture, as fractions. Several make up a display, the last on top.
struct DirectLayer {
    std::string stream;
    double x = 0, y = 0, w = 1, h = 1;
    double cx = 0, cy = 0, cw = 1, ch = 1;
    nlohmann::json synthetic;  // options for a synthetic stream
};

// One display: a stream shown in a window (a monitor), filling it unless a tile is given.
struct DisplayConfig {
    int index = 0;           // display number on this PC, as the endpoint numbers them
    std::string stream;      // full NDI name, or "synthetic" (see `synthetic`) for tests
    std::string label;       // for status only
    WindowSpec window;       // the monitor's desktop rectangle
    WindowSpec tile{0, 0, 0, 0};  // part of the window (w/h 0 = all of it); spanned monitors
    // The part of the stream's picture this display shows, as fractions of it (x, y, w, h; all of
    // it by default): several monitors showing cells of one stream (a 2 x 2 from a single stream).
    double cropX = 0, cropY = 0, cropW = 1, cropH = 1;
    // Refreshes this display is held back, set by hand (-1 = as measured, see `compensate`). For a
    // display whose timing Windows doesn't report: nothing can be measured there.
    int hold = -1;
    nlohmann::json synthetic;     // options for a synthetic stream
    // With stream "identify": the display shows which screen it is instead of a stream:
    // {big: "3", lines: ["RCV02", ...], colour: 0xAARRGGBB} (see identify_input.hpp).
    nlohmann::json identify;
    // Taking its inputs itself (docs/RECEIVER.md, "Straight from the inputs"): with these the
    // display makes its own picture, and `stream`, the engine's picture of the same thing, is what
    // it shows until every input has arrived and whenever one stops.
    std::vector<DirectLayer> direct;
    double directFps = 60;     // new pictures per second at most (the canvas's rate, as the engine would show them)
    int directDelayMs = 0;     // shown this long after a frame was due to arrive
    bool directGpuDecode = false;
};

struct ReceiverConfig {
    std::vector<DisplayConfig> displays;
    int lagFrames = 6;       // a stream this far behind the others stops holding them back (100 ms at 60 fps)
    int lostAfterMs = 500;   // no frame for this long = signal lost (stops being waited for)
    bool flashTest = false;  // every display flashes white on engine frames divisible by 30
    bool plainScaling = false;  // enlarge pictures with plain bilinear filtering instead of bicubic (lighter on the GPU, softer)
    bool probe = false;      // tests: status reports the colour drawn at each window's centre
    // Windows shows some displays a refresh later than others (it composites them: HDR on, an
    // overlay, a different setting). Measured, and the other displays are held back to match.
    bool compensate = true;
    // Buffer: every display shows each frame this long after the engine made it (plus the
    // fastest network transit), so a stream that stalls for less than this never shows it.
    // 0 = show frames as soon as every stream has them (lowest delay).
    int bufferMs = 0;
};

void from_json(const nlohmann::json& j, ReceiverConfig& c);
nlohmann::json to_json(const ReceiverConfig& c);

class Receiver {
public:
    // The presenter is created on the render thread (windows belong to the thread that made them).
    using PresenterFactory = std::function<std::unique_ptr<Presenter>(std::string& error)>;
    explicit Receiver(PresenterFactory factory);
    ~Receiver();

    void setConfig(const ReceiverConfig& c);
    ReceiverConfig config() const;
    nlohmann::json status() const;

private:
    struct Stream {
        std::string name;
        std::unique_ptr<FrameInput> input;
        std::string error;
        bool everSynced = false;
        uint64_t shownId = 0;          // frame id on screen now
        const void* shownHold = nullptr;  // which frame is uploaded (to skip re-uploads)
        uint64_t late = 0;             // refreshes it couldn't show the in-step frame
        uint64_t shown = 0;            // new pictures put on screen
        int width = 0, height = 0;
        // The stream's recent pictures (newest last), for displays held back by compensation.
        struct Picture {
            Clock::time_point at;  // when it became the newest
            uint64_t gen = 0, frameId = 0;
        };
        std::deque<Picture> history;
        uint64_t gen = 0;  // pictures uploaded
        // An input taken straight from the network: no engine frame ids, its own pace.
        bool direct = false;
        int delayMs = 0;
        mosaic::FramePacer pacer;
    };
    // A stream some display needs: its name in streams_, and how to connect to it.
    struct Need {
        std::string key;
        const DisplayConfig* display = nullptr;
        const DirectLayer* layer = nullptr;  // null: the engine's picture
    };
    static std::vector<Need> needs(const ReceiverConfig& c, bool direct);
    static bool wantsDirect(const ReceiverConfig& c);

    void loop();
    void apply(const ReceiverConfig& c, bool direct);
    void steer();
    void warm(const std::vector<Need>& list);
    Stream* find(const std::string& key);
    bool ready(const std::vector<Need>& list, std::string* missing = nullptr);
    void discard(std::vector<Stream> old);
    Stream connect(const Need& n, int bufferMs);
    void frame();
    void updateCompensation();

    PresenterFactory factory_;
    std::unique_ptr<Presenter> presenter_;
    std::string presenterError_;

    mutable std::mutex configMutex_;
    ReceiverConfig config_;
    bool configDirty_ = false;

    // Render thread only.
    ReceiverConfig active_;
    std::vector<Stream> streams_;
    std::vector<int> displayStream_;  // per display: index into streams_
    std::vector<std::vector<int>> displayLayers_;  // per display, when it takes its inputs itself: theirs
    // Between the engine's picture and the inputs themselves. The displays that can take their
    // inputs change over together, and only once everything needed has arrived: what is on screen
    // stays until then. (Render thread only.)
    ReceiverConfig wanted_;           // what was last asked for; active_ is what is on screen
    bool wantedNew_ = false;          // not on screen yet
    bool direct_ = false;             // the displays that can are showing their inputs themselves
    std::vector<Stream> warming_;     // connected, not on screen
    std::vector<std::future<void>> closing_;  // inputs being let go of (that takes a moment: not on this thread)
    Clock::time_point wantedAt_{}, directSince_{}, readySince_{}, retryAt_{};
    std::chrono::seconds retryWait_{10};
    std::string directNote_;          // why the engine's picture is on screen instead
    uint64_t directFallbacks_ = 0;    // times an input stopped and the engine's picture took over
    Clock::time_point nextDirect_{};  // when the inputs' next frames are picked
    bool pickNow_ = false;
    uint64_t directTick_ = 0;
    std::vector<TileDraw> tiles_;
    std::vector<size_t> tileDisplay_;  // per tile: its display
    uint64_t target_ = 0;

    // Telemetry.
    mutable std::mutex statusMutex_;
    nlohmann::json status_ = nlohmann::json::object();
    uint64_t presents_ = 0, alignedPresents_ = 0, comparedPresents_ = 0;
    // Measured each second: refreshes actually presented, new pictures per stream, upload time.
    Clock::time_point windowStart_ = Clock::now();
    uint64_t windowPresents_ = 0;
    double windowUploadMs_ = 0;
    std::vector<uint64_t> windowShown_;
    double presentFps_ = 0, uploadMs_ = 0;
    std::vector<double> streamFps_;

    // On-screen timing per window (monitor), from the presenter's statistics: when each new
    // picture really appeared, so displays can be compared in milliseconds.
    struct Pending {
        uint32_t present = 0;   // present number
        uint64_t frameId = 0;   // the new picture it showed (0 = not a new one)
        int64_t dueUs = 0;      // the first refresh after we presented it (the presenter's clock)
    };
    struct WindowTrack {
        std::deque<Pending> pending;  // our presents not yet seen on screen
        uint64_t lastFrameId = 0, frameId = 0;  // frame id on screen (after any hold-back)
        bool valid = false;
        std::deque<double> lateUs;  // per present: on screen minus the refresh it was presented after, us (recent)
        double lateMs = 0;          // how much later than the soonest display Windows shows this one (median, ms)
        uint64_t missed = 0;        // refreshes the monitor showed our pictures later than it usually does
        std::deque<double> offsets;  // ms behind the earliest display, per frame (recent), as seen
        std::deque<double> lag;      // the same without our hold-back: how late Windows shows this display
        int hold = 0;                // refreshes this display is held back (compensation)
        int manualHold = -1;         // the hold-back set by hand for this display (-1 = as measured)
        uint64_t untimed = 0;        // presents made since Windows last said when one reached the screen
        bool untimedLogged = false;
        int want = 0, wantCount = 0;  // a different hold-back measured, and for how many seconds in a row
    };
    std::vector<WindowTrack> windows_;
    std::vector<WindowSpec> windowSpecs_;  // the windows as last given to the presenter
    uint64_t windowRebuilds_ = 0;          // times the windows were made again (a change of screens, not of streams)
    std::vector<int> windowStream_;  // per window: the stream of its first tile
    std::vector<uint64_t> drawn_;    // per window: what its last present showed (pictures, flash)
    std::vector<uint64_t> tileGen_, tileWant_;  // per tile: picture (gen) on screen; wanted this refresh
    std::vector<bool> tileSkipped_;             // per tile: kept its picture last refresh instead of a stale one
    std::vector<Clock::time_point> busySince_;  // per window: wanted a present its swap chain couldn't take yet, since
    uint64_t windowPresentCount_ = 0, holdChanges_ = 0;
    double windowPresentsPerS_ = 0;  // window presents per second (all windows)
    double msPerWindow_ = 0;         // one window's present (draw + present), smoothed
    uint64_t deferred_ = 0;          // held-back displays' presents put off a refresh to keep within it
    struct ShownAt {
        std::vector<int64_t> at, lag;  // per window, us: when it appeared; minus our hold-back (-1 = not yet)
    };
    std::map<uint64_t, ShownAt> shownAt_;  // frame id -> when it appeared on each window
    std::deque<double> spreads_;  // ms between the first and last display to show each frame (recent)
    std::deque<double> recentSpreads_;  // the same, last ~2 s (shows compensation taking effect)
    void trackTiming(const std::vector<PresentTiming>& t);
    std::vector<uint64_t> recentSpread_;  // last ~10 s
    Clock::time_point started_ = Clock::now();

    // Freezes: the screens kept the same picture for a while. Each is logged with what held it
    // up, so it can be matched against what else the PC was doing at that time.
    //   network  a stream sent nothing for a while (the loop kept presenting its last frame)
    //   wait     Windows / the GPU didn't take a new frame (a swap chain still busy, or the refresh wait)
    //   upload   copying the pictures to the GPU took too long
    //   present  drawing / presenting took too long (GPU or driver busy)
    //   screen   presented on time, but the monitors skipped refreshes anyway
    //   loop     none of the steps was slow: the receiver's thread didn't get to run (CPU busy)
    struct Hiccup {
        std::string at;  // local time it started
        double ms = 0;   // how long
        std::string cause, detail;
    };
    std::deque<Hiccup> hiccups_;               // the most recent ones
    std::deque<Clock::time_point> hiccupTimes_;  // last minute, for the count
    uint64_t hiccupTotal_ = 0;
    Clock::time_point lastPresent_{}, lastLoopHiccup_{};
    double waitMs_ = 0, presentMs_ = 0;           // this refresh's steps (upload: lastUploadMs_)
    double lastUploadMs_ = 0;
    std::vector<Clock::time_point> streamGap_;  // per stream: last arrival before it went quiet (zero = receiving)
    uint32_t screenSkipped_ = 0;                // most refreshes a monitor skipped since the last present
    void hiccup(const std::string& cause, double ms, const std::string& detail);
    uint64_t gapsAbsorbed_ = 0;  // network gaps shorter than the buffer (not seen on screen)

    // The engine's clock as seen here: the smallest arrival-minus-timecode over the last ~10 s
    // (a frame that came straight through). Frames are shown at timecode + this + the buffer.
    std::deque<std::pair<Clock::time_point, int64_t>> transits_;
    int64_t engineOffsetUs_ = 0;
    bool engineClockKnown_ = false;
    void trackEngineClock(Clock::time_point now);
    double windowHeldMs_ = 0, heldMs_ = 0;  // time from arrival to on screen, per new picture
    // Recent frames: id and when the first display showed it, in engine-clock microseconds.
    std::deque<std::pair<uint64_t, int64_t>> shownAtEngine_;
    nlohmann::json shownAtEngineJson() const {
        nlohmann::json a = nlohmann::json::array();
        for (size_t i = shownAtEngine_.size() > 60 ? shownAtEngine_.size() - 60 : 0; i < shownAtEngine_.size(); ++i)
            a.push_back({shownAtEngine_[i].first, shownAtEngine_[i].second});
        return a;
    }
    uint64_t windowHeldCount_ = 0;

    std::atomic<bool> stop_{false};
    std::thread thread_;
};

}  // namespace mosaic::rx
