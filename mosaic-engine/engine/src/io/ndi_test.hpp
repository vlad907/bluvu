// For tests only (MOSAIC_TEST_NDI_SENDER_FAILS=N): an NDI system with no network whose senders
// can't be created the first N times for each stream name, as happens for real when a stream
// being closed still holds its name. Checks that the engine keeps trying instead of giving up.
// A source named "TEST (A)" .. "TEST (Z)" is a made-up 3840x2160 UYVY stream at 60 fps in one flat
// colour per letter, so layers showing streams can be checked without a network. From "TEST (Q)"
// on, the picture is four quarters of different colours (the same for every letter).
#pragma once

#include <chrono>
#include <cstdint>
#include <vector>

#include <map>
#include <mutex>
#include <string>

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
            uint64_t seq = 1 + static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count() * 60 / 1000);
            if (seq == taken_) return false;
            taken_ = seq;
            out.data = px_.data();
            out.width = kW;
            out.height = kH;
            out.stride = kW * 2;
            out.uyvy = true;
            out.sequence = seq;
            return true;
        }
        void release(InputFrame&) override {}
        void takeAgain() override { taken_ = 0; }
        bool connected() const override { return true; }
        double inputFps() const override { return 60; }
        uint64_t framesReceived() const override { return taken_; }

    private:
        static constexpr int kW = 3840, kH = 2160;
        std::vector<uint8_t> px_;
        std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
        uint64_t taken_ = 0;
    };
    int failures_;
    std::mutex m_;
    std::map<std::string, int> tries_;
};

}  // namespace mosaic
