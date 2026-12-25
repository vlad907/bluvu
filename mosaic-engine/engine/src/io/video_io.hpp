// Video I/O interfaces. The engine only talks to these; NDI is one
// implementation, compiled in when the NDI SDK is available.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mosaic {

enum class FrameFormat { BGRA, UYVY };

// One rendered output frame, pointing straight at GPU readback memory.
struct VideoFrameView {
    const uint8_t* data = nullptr;  // top row first
    int stride = 0;                 // bytes per row
    int width = 0, height = 0;      // picture size in pixels
    FrameFormat format = FrameFormat::BGRA;  // UYVY: 2 bytes per pixel (U Y0 V Y1)
    double fps = 60.0;
    uint64_t frameId = 0;           // engine frame the pixels were rendered in
    int64_t timecode = 0;           // 100 ns units; identical for every output of a frame
};

class VideoSink {
public:
    virtual ~VideoSink() = default;
    virtual std::string kind() const = 0;
    // Submits a frame. If retainsUntilNext() is true the memory must stay
    // valid until the next send() or flush() returns (NDI async semantics).
    virtual void send(const VideoFrameView& frame) = 0;
    virtual bool retainsUntilNext() const { return false; }
    // Blocks until the sink no longer references any submitted memory.
    virtual void flush() {}
    // Number of receivers connected, or -1 if unknown.
    virtual int connections() const { return -1; }
};

// Measures throughput without sending anywhere (used when NDI is unavailable).
std::unique_ptr<VideoSink> createNullSink();

// A received NDI frame. Valid until NdiReceiver::release().
struct InputFrame {
    const uint8_t* data = nullptr;  // BGRA/BGRX, or UYVY when `uyvy` (2 bytes a pixel)
    int width = 0, height = 0, stride = 0;
    bool uyvy = false;
    uint64_t sequence = 0;
    void* opaque = nullptr;
};

class NdiReceiver {
public:
    virtual ~NdiReceiver() = default;
    // Render thread: takes the newest frame received since the last call.
    // Older frames are discarded by the receiver (bounded, latest-wins).
    virtual bool acquireLatest(InputFrame& out) = 0;
    virtual void release(InputFrame& frame) = 0;
    // The frame on show is handed out once more by the next acquireLatest(), though it was taken before.
    virtual void takeAgain() {}
    // Before each acquireLatest(): the canvas draws `canvasFps` frames a second and wants this
    // stream's frames one after another, a frame or so behind the newest (io/frame_pacer.hpp),
    // rather than the newest each time. 0 = the newest each time.
    virtual void pace(double /*canvasFps*/) {}
    // How it is being paced: stream frames per canvas frame (0 = not paced), frames that have
    // arrived beyond the one on show, and the times the wanted frame wasn't there yet, a frame
    // was passed over to catch up, and the canvas was so far behind that its frame was gone.
    struct Pacing {
        double step = 0;
        int behind = 0;
        uint64_t late = 0, hurried = 0, lost = 0;
    };
    virtual Pacing pacing() const { return {}; }
    virtual bool connected() const = 0;      // a frame arrived in the last second
    virtual double inputFps() const = 0;
    virtual uint64_t framesReceived() const = 0;
    virtual double sentFps() const { return 0; }          // the frame rate the source says it sends (0 = unknown)
    virtual uint64_t framesDropped() const { return 0; }  // frames dropped here because they weren't taken in time
    virtual uint64_t moved() const { return 0; }  // times it was found at another address and connected again (io/source_watch.hpp)
};

class AudioRing;

// Audio from an NDI source (an audio-only connection: very little bandwidth), into a ring.
class NdiAudioInput {
public:
    virtual ~NdiAudioInput() = default;
    virtual bool connected() const = 0;  // audio arrived in the last second
    virtual int channels() const = 0;    // of the source (0 = none yet)
};

class NdiSystem {
public:
    virtual ~NdiSystem() = default;
    virtual std::string version() const = 0;
    virtual std::vector<std::string> discoveredSources() = 0;
    virtual std::unique_ptr<VideoSink> createSender(const std::string& streamName) = 0;
    virtual std::unique_ptr<NdiReceiver> createReceiver(const std::string& sourceName) = 0;
    virtual std::unique_ptr<NdiAudioInput> createAudioReceiver(const std::string& sourceName, std::shared_ptr<AudioRing> ring) = 0;
    // NDI|HX sources (H.264 / H.265, from encoder boxes) are decoded by the NDI library: on the CPU,
    // or, when asked, on the GPU's video decoder. Applies to the sources connected now and later.
    virtual void setGpuDecode(bool) {}
    virtual bool gpuDecode() const { return false; }
    // Canvases show a stream's frames one after another (NdiReceiver::pace) or, off, the newest
    // each time they draw, as they did before. For every canvas, at once.
    void setEvenFrames(bool on) { evenFrames_ = on; }
    bool evenFrames() const { return evenFrames_; }

private:
    std::atomic<bool> evenFrames_{true};
};

// Returns nullptr (with a reason) when built without the SDK or the runtime is missing.
std::unique_ptr<NdiSystem> createNdiSystem(std::string& whyNot);

}  // namespace mosaic
