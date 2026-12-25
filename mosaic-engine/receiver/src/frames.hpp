// Received frames and the small per-stream queue the receiver aligns from.
#pragma once

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "stream_check.hpp"

namespace mosaic::rx {

using Clock = std::chrono::steady_clock;

// One video frame from a stream. `hold` keeps the pixels alive (an NDI frame, or our own buffer).
struct RxFrame {
    uint64_t frameId = 0;  // the engine's frame id (from NDI metadata); 0 = not a mosaic stream
    int64_t timecode = 0;  // NDI timecode, 100 ns units
    int width = 0, height = 0, stride = 0;
    const uint8_t* data = nullptr;  // BGRA / BGRX, or UYVY 4:2:2 (2 bytes per pixel) when `uyvy`
    bool uyvy = false;
    std::shared_ptr<void> hold;
    Clock::time_point arrived;
    uint64_t seq = 0;            // its number in its queue (1 = the first)
    Clock::time_point onTime{};  // when it would have arrived without the network's hold-ups (see SourceClock)
};

// Straightens out when a source's frames arrive. A sender stamps each frame with its own clock
// (the NDI timecode); the smallest "arrived minus stamped" of the last ten seconds is a frame that
// came straight through, and every other is taken to have been due that long after its stamp. A
// source whose stamps make no sense (none, standing still, jumping) is taken as it arrives.
class SourceClock {
public:
    int64_t onTimeUs(int64_t arrivedUs, int64_t timecode) {
        const int64_t transit = arrivedUs - timecode / 10;
        const bool sane = timecode > last_ && (recent_.empty() || std::llabs(transit - recent_.back().second) < 1000000);
        last_ = timecode;
        if (!sane) recent_.clear();
        int64_t at = arrivedUs;
        if (timecode > 0) {
            // Smallest first: what is larger than the newest can't be the smallest again.
            while (!recent_.empty() && recent_.back().second >= transit) recent_.pop_back();
            recent_.push_back({arrivedUs, transit});
            while (arrivedUs - recent_.front().first > 10000000) recent_.pop_front();
            if (sane) at = std::min(arrivedUs, timecode / 10 + recent_.front().second);
        }
        return newest_ = std::max(newest_, at);  // never before the frame before it
    }

private:
    std::deque<std::pair<int64_t, int64_t>> recent_;  // arrived, transit; transit rising
    int64_t last_ = 0, newest_ = INT64_MIN;
};

// The last few frames of one stream, oldest first. Filled by the stream's receive thread,
// read by the render thread. Small and bounded: when full, the oldest frame goes.
class StreamQueue {
public:
    explicit StreamQueue(size_t capacity = 8) : capacity_(capacity) {}

    void push(RxFrame f) {
        std::lock_guard lock(mutex_);
        if (f.timecode) {
            // How long after the engine's clock it arrived (plus the unknown offset between the clocks).
            int64_t arrivedUs = std::chrono::duration_cast<std::chrono::microseconds>(f.arrived.time_since_epoch()).count();
            minTransitUs_ = std::min(minTransitUs_, arrivedUs - f.timecode / 10);
        }
        f.seq = received_ + 1;
        f.onTime = Clock::time_point(std::chrono::duration_cast<Clock::duration>(std::chrono::microseconds(
            clock_.onTimeUs(std::chrono::duration_cast<std::chrono::microseconds>(f.arrived.time_since_epoch()).count(), f.timecode))));
        times_.push_back(f.onTime);
        while (times_.back() - times_.front() > std::chrono::seconds(2)) times_.pop_front();
        frames_.push_back(std::move(f));
        while (frames_.size() > capacity_) frames_.pop_front();
        lastArrival_ = Clock::now();
        if (!received_) firstArrival_ = lastArrival_;
        ++received_;
    }

    // Newest frame id held (0 if empty or not a mosaic stream).
    uint64_t newestId() const {
        std::lock_guard lock(mutex_);
        return frames_.empty() ? 0 : frames_.back().frameId;
    }

    // Frames kept before the oldest goes (the buffer needs room for its delay's worth).
    void setCapacity(size_t n) {
        std::lock_guard lock(mutex_);
        capacity_ = std::max<size_t>(n, 2);
    }

    // The smallest arrival-minus-timecode (us) since the last call, INT64_MAX if none: the
    // receiver's estimate of the engine's clock, a frame that came straight through.
    int64_t takeMinTransitUs() {
        std::lock_guard lock(mutex_);
        return std::exchange(minTransitUs_, INT64_MAX);
    }

    // The id of the newest frame with a timecode <= `timecode` (0 if none).
    uint64_t newestIdAtOrBefore(int64_t timecode) const {
        std::lock_guard lock(mutex_);
        uint64_t id = 0;
        for (auto& f : frames_)
            if (f.timecode <= timecode) id = f.frameId;
        return id;
    }

    // Frames held (the buffer's depth).
    size_t size() const {
        std::lock_guard lock(mutex_);
        return frames_.size();
    }

    // The newest frame whose id is <= `id` (with id 0: the newest frame). Frames older than the
    // one returned are dropped: they will never be shown.
    std::optional<RxFrame> takeUpTo(uint64_t id) {
        std::lock_guard lock(mutex_);
        std::optional<RxFrame> pick;
        size_t keepFrom = 0;
        for (size_t i = 0; i < frames_.size(); ++i)
            if (id == 0 || frames_[i].frameId <= id) {
                pick = frames_[i];
                keepFrom = i;
            }
        if (pick) frames_.erase(frames_.begin(), frames_.begin() + static_cast<std::ptrdiff_t>(keepFrom));
        return pick;
    }

    // For a source shown by itself, not by engine frame ids: the numbers of the oldest frame held
    // and of the newest that was due at `cutoff` ({0, 0} when there is none).
    std::pair<uint64_t, uint64_t> dueAt(Clock::time_point cutoff) const {
        std::lock_guard lock(mutex_);
        uint64_t due = 0;
        for (auto& f : frames_)
            if (f.onTime <= cutoff) due = f.seq;
        return due ? std::pair{frames_.front().seq, due} : std::pair<uint64_t, uint64_t>{0, 0};
    }

    // Frame number `seq` (the newest before it if it's gone); older ones are dropped.
    std::optional<RxFrame> takeSeq(uint64_t seq) {
        std::lock_guard lock(mutex_);
        while (frames_.size() > 1 && frames_[1].seq <= seq) frames_.pop_front();
        if (frames_.empty()) return std::nullopt;
        return frames_.front();
    }

    bool empty() const {
        std::lock_guard lock(mutex_);
        return frames_.empty();
    }
    // Frames per second over the last two seconds (0 = not known yet).
    double rate() const {
        std::lock_guard lock(mutex_);
        if (times_.size() < 10) return 0;
        double span = std::chrono::duration<double>(times_.back() - times_.front()).count();
        return span > 0.4 ? static_cast<double>(times_.size() - 1) / span : 0;
    }
    Clock::time_point firstArrival() const {
        std::lock_guard lock(mutex_);
        return firstArrival_;
    }
    Clock::time_point lastArrival() const {
        std::lock_guard lock(mutex_);
        return lastArrival_;
    }
    uint64_t received() const {
        std::lock_guard lock(mutex_);
        return received_;
    }
    void clear() {
        std::lock_guard lock(mutex_);
        frames_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::deque<RxFrame> frames_;
    size_t capacity_;
    Clock::time_point firstArrival_{}, lastArrival_{};
    std::deque<Clock::time_point> times_;  // when the last two seconds' frames were due to arrive
    uint64_t received_ = 0;
    int64_t minTransitUs_ = INT64_MAX;
    SourceClock clock_;
};

// A source of frames for one stream: NDI, or a synthetic generator for tests.
class FrameInput {
public:
    virtual ~FrameInput() = default;
    virtual StreamQueue& queue() = 0;
    virtual std::string status() const = 0;  // "ok", "waiting for source", "wrong stream", "NDI unavailable", …
    virtual StreamCheck::State check() const { return {}; }  // whether it's the stream asked for
};

}  // namespace mosaic::rx
