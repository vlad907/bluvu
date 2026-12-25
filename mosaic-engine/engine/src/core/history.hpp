// What happened, kept on disk: the wall's vitals every half minute and an event each time
// something worth knowing changes (a receiver's screen freezes, an input loses its signal or
// changes resolution, a canvas falls behind, frames are dropped, a PC goes offline).
//
// The live numbers (GET /api/metrics, /api/endpoints) say how things are now; a stutter someone
// saw an hour ago is gone from them. This is where to look afterwards.
//
// Files, one per day, in <data>/history: events-YYYY-MM-DD.jsonl and vitals-YYYY-MM-DD.jsonl
// (one JSON object per line). Events are kept 60 days, vitals 14.
#pragma once

#include <filesystem>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace mosaic {

// What deriveEvents() carries from one snapshot to the next.
struct HistoryState {
    struct Slow {
        double since = 0, lowest = 0;
    };
    std::map<std::string, Slow> slow;      // canvas id -> behind since
    std::map<std::string, Slow> shortInputs;  // input name -> delivering too few frames since
    std::set<std::string> seenFreezes;     // receiver host + when + what: already recorded
    double since = -1;                     // the first snapshot (the engine started just before)
    bool startChecked = false;             // the screens were looked over after that
    std::map<std::string, double> unwatched;  // canvas + output that a screen should show and nothing is connected to, since
    std::set<std::string> flags;           // conditions that are on now (hot GPU, screens apart, busy CPU)
};

// What an input really delivers: frames counted over the last minute, not a momentary reading.
// A box that sends 54 frames a second instead of 60 shows as stutter on every screen it is on,
// while its momentary rate swings above and below 60 and says nothing.
class InputRate {
public:
    // `from`: which receiver the count is from (it starts over when that changes); `frames`:
    // its running count. Frames a second over up to the last minute, or -1 while there are
    // under 20 seconds to go by.
    double add(const std::string& from, double t, int64_t frames);
    void reset() { points_.clear(); }

private:
    std::string from_;
    std::deque<std::pair<double, int64_t>> points_;
};

// Has a canvas stopped drawing? Its frame count, looked at every few seconds.
class DrawWatch {
public:
    // `frames`: its running count; `up`: seconds since it started (it starts over with the
    // canvas). How long it has drawn nothing, in seconds: 0 while it is drawing.
    double add(double t, uint64_t frames, double up);

private:
    uint64_t frames_ = 0;
    double up_ = -1, since_ = 0;
};

// The events between two snapshots (`prev` null: the first one). A snapshot is
//   {t, cpu: {machine, engine},
//    gpus:      [{index, name, tempC, tempMaxC, tempLimitC, tempTargetC, util, clockMHz, throttledPct, throttle: [why]}],
//    inputs:    [{name, signal, w, h, fps, dropped, moved, got, sent}],   (moved: times connected again
//                 because the source came back at another address; got: frames a second really delivered over
//                 the last minute; sent: what the source says it sends. Either may be missing.)
//    canvases:  [{id, name, up, fps, target, gpuMs, restarts, error, syncMs,
//                 outputs: [{id, name, kind: ndi|display, fps, conn, dropped, open, error}]}],
//    receivers: [{host, name, online, version, fps, hz, spreadMs, gpuTempC, gpuTempLimitC, gpuTempTargetC, gpuThrottledPct, gpuThrottle: [why], freezesTotal,
//                 freezes: [{at, cause, detail, ms}],
//                 shows: [{index, canvas, output, name, wrong, checked, reconnects, playing}]}]}
//                 (shows: what each screen should show; wrong: the output arriving there instead;
//                 checked: false from a receiver too old to say. Missing while the PC is stopped.)
// Each event is {kind, where, text} plus what belongs to it.
std::vector<nlohmann::json> deriveEvents(const nlohmann::json& prev, const nlohmann::json& cur, HistoryState& state);

class History {
public:
    explicit History(std::filesystem::path dir);
    // A snapshot, every few seconds: its events are written, and every `vitalsEvery`-th one in full.
    void sample(const nlohmann::json& snapshot, int vitalsEvery = 6);
    // An event of its own (the engine started, an update was asked for).
    void event(const std::string& kind, const std::string& where, const std::string& text, double unixTime);
    // {days: [...], day, lines: [...]}: the last `tail` lines of a day ("" = the latest one that has
    // any), newest last; `contains` keeps the lines with that text (any case).
    nlohmann::json read(const std::string& kind, const std::string& day, int tail, const std::string& contains) const;

private:
    void append(const std::string& kind, double unixTime, const nlohmann::json& line);
    void prune();
    std::filesystem::path dir_;
    mutable std::mutex m_;
    nlohmann::json prev_;
    HistoryState state_;
    int samples_ = 0;
    std::string prunedDay_;
};

// Local time as "YYYY-MM-DD HH:MM:SS".
std::string localTimeText(double unixTime);

}  // namespace mosaic
