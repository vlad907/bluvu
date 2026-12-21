// For tests only (MOSAIC_TEST_NDI_SENDER_FAILS=N): an NDI system with no network whose senders
// can't be created the first N times for each stream name, as happens for real when a stream
// being closed still holds its name. Checks that the engine keeps trying instead of giving up.
// A source named "TEST (A)" .. "TEST (Z)" is a made-up 3840x2160 UYVY stream at 60 fps in one flat
// colour per letter, so layers showing streams can be checked without a network. From "TEST (Q)"
// on, the picture is four quarters of different colours (the same for every letter). From "TEST (X)"
// on, the frames arrive unevenly, each up to two frames' time late and never out of order (at
// MOSAIC_TEST_NDI_UNEVEN_FPS frames a second, 60 unless set): a canvas taking the newest frame each
// time then shows about one in four twice, whenever it draws, so the pacing of frames can be checked.
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include <map>
#include <mutex>
#include <string>

#include "io/frame_pacer.hpp"
#include "io/video_io.hpp"

namespace mosaic {

class TestNdiSystem final : public NdiSystem {
public:
    explicit TestNdiSystem(int failures) : failures_(failures) {}
    std::string version() const override { return "test (no network)"; }
    std::vector<std::string> discoveredSources() override { return {}; }
    std::unique_ptr<VideoSink> createSender(const std::string& name) override {
        std::lock_guard l(m_);
        if (tries_[name]++ < failures_) return nullptr;
        return std::make_unique<Sink>();
    }
    std::unique_ptr<NdiReceiver> createReceiver(const std::string& name) override {
        if (name.size() != 8 || name.rfind("TEST (", 0) != 0 || name[6] < 'A' || name[6] > 'Z') return nullptr;
        return std::make_unique<Stream>(name[6]);
    }
    std::unique_ptr<NdiAudioInput> createAudioReceiver(const std::string&, std::shared_ptr<AudioRing>) override { return nullptr; }

private:
    class Sink final : public VideoSink {
    public:
        std::string kind() const override { return "ndi"; }
        void send(const VideoFrameView&) override {}
        int connections() const override { return 0; }
    };
    class Stream final : public NdiReceiver {
    public:
        // Luma by letter (A = 60, B = 100, C = 140, ...), no colour: grey levels a check can tell apart.
        explicit Stream(char letter) : px_(size_t(kW) * kH * 2) {
            const uint8_t y = static_cast<uint8_t>(60 + (letter - 'A') % 5 * 40);
            for (size_t i = 0; i < px_.size(); i += 2) px_[i] = 128, px_[i + 1] = y;
            if (letter >= 'X') {
                uneven_ = true;
                if (const char* fps = std::getenv("MOSAIC_TEST_NDI_UNEVEN_FPS"); fps && std::atof(fps) > 0) fps_ = std::atof(fps);
            }
            if (letter < 'Q') return;
            static const uint8_t quarter[4][3] = {{200, 90, 160}, {120, 170, 100}, {60, 128, 128}, {180, 128, 200}};  // Y, U, V
            for (int row = 0; row < kH; ++row)
                for (int x = 0; x < kW; x += 2) {
                    const uint8_t* q = quarter[(row >= kH / 2 ? 2 : 0) + (x >= kW / 2 ? 1 : 0)];
                    uint8_t* p = &px_[(size_t(row) * kW + x) * 2];
                    p[0] = q[1], p[1] = q[0], p[2] = q[2], p[3] = q[0];
                }
        }
        bool acquireLatest(InputFrame& out) override {
            const uint64_t newest = arrived();
            const uint64_t oldest = newest > FramePacer::kHeld ? newest - FramePacer::kHeld + 1 : (newest ? 1 : 0);
            const uint64_t seq = pacer_.pick(oldest, newest, fps_, canvasFps_);
            if (!seq || (seq == taken_ && !again_)) return false;
            taken_ = seq;
            again_ = false;
            out.data = px_.data();
            out.width = kW;
            out.height = kH;
            out.stride = kW * 2;
            out.uyvy = true;
            out.sequence = seq;
            return true;
        }
        void release(InputFrame&) override {}
        void takeAgain() override { again_ = true; }
        void pace(double canvasFps) override { canvasFps_ = canvasFps; }
        Pacing pacing() const override { return {pacer_.step(), pacer_.spare(), pacer_.late(), pacer_.hurried(), pacer_.lost()}; }
        bool connected() const override { return true; }
        double inputFps() const override { return fps_; }
        uint64_t framesReceived() const override { return arrived(); }

    private:
        static constexpr int kW = 3840, kH = 2160;
        std::vector<uint8_t> px_;
        // Frames that have arrived by now. Even: frame n at (n - 1) / fps. Uneven: n is due at
        // n / fps and is up to two frames' time late, by a hash of n; a frame doesn't arrive before
        // the one ahead of it, so a late one holds back those behind and they come in a clump.
        uint64_t arrived() const {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count() * fps_;
            if (!uneven_) return 1 + static_cast<uint64_t>(t);
            const auto here = [&](uint64_t n) { return static_cast<double>(n) + static_cast<double>((n * 2654435761ULL >> 7) % 2000) / 1000.0 <= t; };
            // Of those due, the last is here when it and the one before have come, the one before
            // when it has come, and those before that whatever their lateness.
            const uint64_t due = static_cast<uint64_t>(t);
            if (due < 3) return 0;
            return here(due - 1) ? (here(due) ? due : due - 1) : due - 2;
        }

        std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
        FramePacer pacer_;
        double fps_ = 60, canvasFps_ = 0;
        bool uneven_ = false, again_ = false;
        uint64_t taken_ = 0;
    };
    int failures_;
    std::mutex m_;
    std::map<std::string, int> tries_;
};

}  // namespace mosaic
