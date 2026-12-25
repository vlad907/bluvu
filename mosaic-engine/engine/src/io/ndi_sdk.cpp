// NDI implementation of the video I/O interfaces (NDI SDK 5/6).
//
// STATUS: written against the documented NDI SDK C API, but NOT compiled or
// tested here because the SDK was not installed on the development machine.
// It is only built when CMake finds the SDK. See docs/NDI.md.
//
// Sending: NDIlib_send_send_video_async_v2 with BGRA frames that point straight
// at the GPU readback buffer. NDI keeps using that buffer until the *next*
// async call returns, which is why VideoSink::retainsUntilNext() is true and
// the output channel holds one slot back. NDI copies/encodes on its own
// threads; there is no API for submitting GPU textures directly.
//
// Receiving: a thread per source (shared by every canvas showing it) captures frames as
// BGRX/BGRA and keeps only the newest one; each canvas uploads it once, the last one frees it.
#include <Processing.NDI.Lib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio/audio_ring.hpp"
#include "core/metrics.hpp"
#include "io/frame_pacer.hpp"
#include "io/source_watch.hpp"
#include "io/video_io.hpp"
#include "util/cpu_usage.hpp"

namespace mosaic {

namespace {

// For an XML attribute (the receiver compares it as sent: receiver/src/stream_check.hpp).
std::string escapeAttribute(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

class NdiSender final : public VideoSink {
public:
    NdiSender(NDIlib_send_instance_t inst, const std::string& name) : inst_(inst), name_(escapeAttribute(name)) {}
    ~NdiSender() override {
        flush();
        NDIlib_send_destroy(inst_);
    }

    std::string kind() const override { return "ndi"; }
    bool retainsUntilNext() const override { return true; }

    void send(const VideoFrameView& f) override {
        // Metadata carries the engine frame id so receivers/tools can verify
        // that every output came from the same rendered frame, and which output it
        // is, so a receiver notices it was connected to another one. It must stay
        // valid as long as the frame, hence two alternating strings.
        std::string& meta = meta_[next_ ^= 1];
        meta = "<mosaic frame_id=\"" + std::to_string(f.frameId) + "\" output=\"" + name_ + "\"/>";

        NDIlib_video_frame_v2_t v;
        v.xres = f.width;
        v.yres = f.height;
        v.FourCC = f.format == FrameFormat::UYVY ? NDIlib_FourCC_video_type_UYVY : NDIlib_FourCC_video_type_BGRA;
        v.frame_rate_N = static_cast<int>(std::lround(f.fps * 1000.0));
        v.frame_rate_D = 1000;
        v.picture_aspect_ratio = static_cast<float>(f.width) / static_cast<float>(f.height);
        v.frame_format_type = NDIlib_frame_format_type_progressive;
        v.timecode = f.timecode;  // same value on every output of a frame
        v.p_data = const_cast<uint8_t*>(f.data);
        v.line_stride_in_bytes = f.stride;
        v.p_metadata = meta.c_str();
        NDIlib_send_send_video_async_v2(inst_, &v);
    }

    void flush() override {
        // A null frame waits until NDI has released the last buffer.
        NDIlib_send_send_video_async_v2(inst_, nullptr);
    }

    int connections() const override { return NDIlib_send_get_no_connections(inst_, 0); }

private:
    NDIlib_send_instance_t inst_;
    std::string name_;
    std::string meta_[2];
    int next_ = 0;
};

// NDI discovery: which streams there are, and at which addresses. Shared by everything that receives.
class Directory {
public:
    Directory() {
        NDIlib_find_create_t desc;
        desc.show_local_sources = true;
        find_ = NDIlib_find_create_v2(&desc);
    }
    ~Directory() {
        if (find_) NDIlib_find_destroy(find_);
    }
    Directory(const Directory&) = delete;
    Directory& operator=(const Directory&) = delete;

    std::vector<std::string> names() {
        std::vector<std::string> out;
        each([&](const NDIlib_source_t& s) { out.emplace_back(s.p_ndi_name); });
        return out;
    }
    SourceWatch::Addresses addresses(const std::string& name) {
        SourceWatch::Addresses out;
        each([&](const NDIlib_source_t& s) {
            if (name == s.p_ndi_name && s.p_url_address) out.emplace_back(s.p_url_address);
        });
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

private:
    template <class F>
    void each(F f) {
        if (!find_) return;
        std::lock_guard l(m_);  // the list is only good until the next call
        uint32_t n = 0;
        const NDIlib_source_t* list = NDIlib_find_get_current_sources(find_, &n);
        for (uint32_t i = 0; i < n; ++i)
            if (list[i].p_ndi_name) f(list[i]);
    }
    NDIlib_find_instance_t find_ = nullptr;
    std::mutex m_;
};

// Looks after one connection for the thread that receives on it: when to make it again
// (io/source_watch.hpp), looked at ten times a second.
class Keeper {
public:
    Keeper(std::string name, const char* what, std::shared_ptr<Directory> dir) : name_(std::move(name)), what_(what), dir_(std::move(dir)) {}
    // Before a connection is made, so that an address that changes meanwhile is noticed.
    void making() { watch_.made(dir_->addresses(name_), Clock::now()); }
    void arrived() { arrived_ = true; }
    // True: make the connection again now.
    bool again(NDIlib_recv_instance_t recv) {
        const auto now = Clock::now();
        if (now - looked_ < std::chrono::milliseconds(100)) return false;
        looked_ = now;
        const auto act = watch_.step(NDIlib_recv_get_no_connections(recv), arrived_, dir_->addresses(name_), now);
        arrived_ = false;
        if (act == SourceWatch::Act::None) return false;
        if (act == SourceWatch::Act::Moved) ++moved_;
        std::cerr << "[ndi] " << name_ << what_
                  << (act == SourceWatch::Act::Dropped ? ": the signal dropped" : act == SourceWatch::Act::Moved ? ": it is at another address now" : ": connected, but nothing arrives")
                  << "; connecting again by name\n";
        return true;
    }
    uint64_t moved() const { return moved_; }

private:
    std::string name_;
    const char* what_;
    std::shared_ptr<Directory> dir_;
    SourceWatch watch_;
    bool arrived_ = false;
    Clock::time_point looked_{};
    std::atomic<uint64_t> moved_{0};
};

// One NDI connection per source, shared by every canvas showing it: the source is received
// (and, for NDI|HX, decoded) once, however many canvases use it.
class NdiShared {
public:
    // Owns the receiver instance; frames hold it too, so it outlives the last frame in use.
    struct Handle {
        NDIlib_recv_instance_t recv = nullptr;
        ~Handle() {
            if (recv) NDIlib_recv_destroy(recv);
        }
    };
    struct Frame {
        std::shared_ptr<Handle> h;
        NDIlib_video_frame_v2_t v{};
        ~Frame() { NDIlib_recv_free_video_v2(h->recv, &v); }
    };

    NdiShared(const std::string& sourceName, bool gpuDecode, std::shared_ptr<Directory> dir)
        : name_(sourceName), gpuDecode_(gpuDecode), keeper_(sourceName, "", std::move(dir)), h_(connect()) {
        if (h_->recv) thread_ = std::thread([this] { run(); });
    }
    std::shared_ptr<Handle> connect() {
        keeper_.making();
        auto h = std::make_shared<Handle>();
        NDIlib_source_t src;
        src.p_ndi_name = name_.c_str();
        NDIlib_recv_create_v3_t desc;
        desc.source_to_connect_to = src;
        // UYVY, as decoded: converted to RGB on the GPU. Asking NDI for BGRA converts every pixel on
        // the CPU, which can't keep up with several 1080p60 NDI|HX sources (they arrived at ~40 fps).
        // Sources with alpha still come as BGRA.
        desc.color_format = NDIlib_recv_color_format_UYVY_BGRA;
        desc.bandwidth = NDIlib_recv_bandwidth_highest;
        desc.allow_video_fields = false;
        desc.p_ndi_recv_name = "Mosaic Engine";
        h->recv = NDIlib_recv_create_v3(&desc);
        if (gpuDecode_) sendGpuDecode(h->recv, true);
        return h;
    }
    ~NdiShared() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        std::lock_guard l(m_);
        held_.clear();
    }

    bool ok() const { return ok_; }
    // Asks the NDI library to decode this source's compressed video (NDI|HX) on the GPU's video
    // decoder, or back on the CPU. Both spellings are in use (the SDK manual's and the one in its
    // examples); the library ignores what it doesn't know, and full NDI isn't affected.
    void askGpuDecode(bool on) {
        gpuDecode_ = on;  // for the connections made after this
        std::shared_ptr<Handle> h;
        {
            std::lock_guard l(m_);
            h = h_;
        }
        sendGpuDecode(h->recv, on);
    }
    static void sendGpuDecode(NDIlib_recv_instance_t recv, bool on) {
        if (!recv) return;
        for (const char* ask : {on ? "<ndi_video_codec type=\"hardware\"/>" : "<ndi_video_codec type=\"software\"/>",
                                on ? "<ndi_hwaccel enabled=\"true\"/>" : "<ndi_hwaccel enabled=\"false\"/>"}) {
            NDIlib_metadata_frame_t m;
            m.p_data = const_cast<char*>(ask);
            NDIlib_recv_send_metadata(recv, &m);
        }
    }
    // The frame a canvas shows on this frame of its own, and its number (nullptr = none yet): the
    // one its pacer picks from those held, which is the newest when `canvasFps` is 0.
    std::shared_ptr<Frame> pick(FramePacer& pacer, double canvasFps, uint64_t& seq) {
        if (canvasFps > 0) pacedAt_ = Clock::now();
        const double fps = rate_.rate();
        std::lock_guard l(m_);
        seq = 0;
        if (held_.empty()) return nullptr;
        const uint64_t oldest = seq_ - held_.size() + 1;
        seq = pacer.pick(oldest, seq_, fps, canvasFps);
        keep_ = std::max(keep_, static_cast<size_t>(pacer.held()));  // the most any of its canvases needs
        if (seq < oldest || seq > seq_) seq = seq_;  // not one that is held: the newest
        return held_[static_cast<size_t>(seq - oldest)];
    }
    bool connected() const { return Clock::now() - lastFrame_.load() < std::chrono::seconds(1); }
    double inputFps() const { return rate_.rate(); }
    uint64_t framesReceived() const { return received_; }
    double sentFps() const { return sentFps_; }
    // Frames the NDI library dropped because they weren't taken in time (we're too slow), and all frames.
    uint64_t dropped() const { return dropped_; }
    uint64_t moved() const { return keeper_.moved(); }

private:
    // Drops the connection and makes a new one by name. The last frame stays on show meanwhile, and
    // the old connection is closed here once no canvas uses a frame of it: closing one takes a
    // while, which would hold up a canvas if the last of its frames were let go there.
    void again() {
        auto next = connect();
        if (!next->recv) return;  // keep the one there is; asked again if it doesn't come back
        std::lock_guard l(m_);
        old_.push_back(std::move(h_));
        h_ = std::move(next);
        droppedBefore_ = dropped_;
    }
    void closeOld() {
        std::vector<std::shared_ptr<Handle>> done;  // closed after the lock is let go
        std::lock_guard l(m_);
        for (auto it = old_.begin(); it != old_.end();) {
            if (it->use_count() > 1) {
                ++it;
                continue;
            }
            done.push_back(std::move(*it));
            it = old_.erase(it);
        }
    }

    void run() {
        nameThread("ndi in " + name_);
        auto lastPerf = Clock::now();
        while (!stop_) {
            NDIlib_video_frame_v2_t v;
            if (NDIlib_recv_capture_v3(h_->recv, &v, nullptr, nullptr, 100) == NDIlib_frame_type_video) {
                if (v.FourCC != NDIlib_FourCC_video_type_UYVY && v.FourCC != NDIlib_FourCC_video_type_BGRA &&
                    v.FourCC != NDIlib_FourCC_video_type_BGRX) {  // not with UYVY_BGRA requested
                    NDIlib_recv_free_video_v2(h_->recv, &v);
                    continue;
                }
                received_++;
                keeper_.arrived();
                rate_.tick();
                lastFrame_ = Clock::now();
                if (v.frame_rate_D > 0) sentFps_ = double(v.frame_rate_N) / v.frame_rate_D;
                auto f = std::make_shared<Frame>();
                f->h = h_;
                f->v = v;
                // The last few are kept while a canvas shows them one after another (FramePacer),
                // just the newest otherwise. Older ones are freed, unless a canvas is copying one.
                const bool paced = Clock::now() - pacedAt_.load() < std::chrono::seconds(2);
                std::lock_guard l(m_);
                const size_t keep = paced ? keep_ : 1;
                held_.push_back(std::move(f));
                ++seq_;
                while (held_.size() > keep) held_.pop_front();
            }
            if (Clock::now() - lastPerf > std::chrono::seconds(1)) {
                lastPerf = Clock::now();
                NDIlib_recv_performance_t total{}, dropped{};
                NDIlib_recv_get_performance(h_->recv, &total, &dropped);
                dropped_ = droppedBefore_ + static_cast<uint64_t>(dropped.video_frames);
            }
            if (keeper_.again(h_->recv)) again();
            closeOld();
        }
    }

    std::string name_;
    std::atomic<bool> gpuDecode_;
    Keeper keeper_;
    std::shared_ptr<Handle> h_;  // replaced by the thread only, under m_
    const bool ok_ = h_->recv != nullptr;
    std::vector<std::shared_ptr<Handle>> old_;  // replaced, with frames a canvas may still be using
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::mutex m_;
    std::deque<std::shared_ptr<Frame>> held_;  // the newest frames, oldest first
    uint64_t seq_ = 0;                         // the number of the newest
    size_t keep_ = FramePacer::kHeld;          // how many are held while a canvas is paced
    std::atomic<Clock::time_point> pacedAt_{Clock::time_point{}};  // when a canvas last asked for frames in order
    std::atomic<uint64_t> received_{0}, dropped_{0};
    uint64_t droppedBefore_ = 0;  // by the connections before this one
    std::atomic<double> sentFps_{0};
    std::atomic<Clock::time_point> lastFrame_{Clock::time_point{}};
    RateMeter rate_;
};

// A canvas's view of a shared source: takes each frame once, in the order its pacer gives.
class NdiInput final : public NdiReceiver {
public:
    explicit NdiInput(std::shared_ptr<NdiShared> shared) : s_(std::move(shared)) {}

    bool acquireLatest(InputFrame& out) override {
        uint64_t seq = 0;
        auto f = s_->pick(pacer_, canvasFps_, seq);
        if (!f || (seq == taken_ && !again_)) return false;
        taken_ = seq;
        again_ = false;
        auto* held = new std::shared_ptr<NdiShared::Frame>(std::move(f));
        const auto& v = (*held)->v;
        out.data = v.p_data;
        out.width = v.xres;
        out.height = v.yres;
        out.stride = v.line_stride_in_bytes;
        out.uyvy = v.FourCC == NDIlib_FourCC_video_type_UYVY;
        out.sequence = seq;
        out.opaque = held;
        return true;
    }

    void release(InputFrame& f) override {
        delete static_cast<std::shared_ptr<NdiShared::Frame>*>(f.opaque);
        f.opaque = nullptr;
    }

    void takeAgain() override { again_ = true; }
    void pace(double canvasFps) override { canvasFps_ = canvasFps; }
    Pacing pacing() const override { return {pacer_.step(), pacer_.spare(), pacer_.late(), pacer_.hurried(), pacer_.lost()}; }

    bool connected() const override { return s_->connected(); }
    double inputFps() const override { return s_->inputFps(); }
    uint64_t framesReceived() const override { return s_->framesReceived(); }
    double sentFps() const override { return s_->sentFps(); }
    uint64_t framesDropped() const override { return s_->dropped(); }
    uint64_t moved() const override { return s_->moved(); }

private:
    std::shared_ptr<NdiShared> s_;
    FramePacer pacer_;
    double canvasFps_ = 0;
    uint64_t taken_ = 0;
    bool again_ = false;
};

// Audio only: the source's audio, as float, into the ring with its arrival time.
class NdiAudio final : public NdiAudioInput {
public:
    NdiAudio(const std::string& sourceName, std::shared_ptr<AudioRing> ring, std::shared_ptr<Directory> dir)
        : name_(sourceName), ring_(std::move(ring)), keeper_(sourceName, " (sound)", std::move(dir)), recv_(connect()) {
        if (recv_) thread_ = std::thread([this] { run(); });
    }
    NDIlib_recv_instance_t connect() {
        keeper_.making();
        NDIlib_source_t src;
        src.p_ndi_name = name_.c_str();
        NDIlib_recv_create_v3_t desc;
        desc.source_to_connect_to = src;
        desc.bandwidth = NDIlib_recv_bandwidth_audio_only;
        desc.p_ndi_recv_name = "Mosaic Engine audio";
        return NDIlib_recv_create_v3(&desc);
    }
    ~NdiAudio() override {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        if (recv_) NDIlib_recv_destroy(recv_);
    }
    bool ok() const { return recv_ != nullptr; }
    bool connected() const override { return Clock::now() - last_.load() < std::chrono::seconds(1); }
    int channels() const override { return channels_; }

private:
    void run() {
        while (!stop_) {
            if (keeper_.again(recv_)) {
                if (NDIlib_recv_instance_t next = connect()) {
                    NDIlib_recv_destroy(recv_);
                    recv_ = next;
                }
            }
            NDIlib_audio_frame_v3_t a;
            if (NDIlib_recv_capture_v3(recv_, nullptr, &a, nullptr, 100) != NDIlib_frame_type_audio) continue;
            double arrived = steadySeconds();
            last_ = Clock::now();
            keeper_.arrived();
            channels_ = a.no_channels;
            if (a.FourCC == NDIlib_FourCC_audio_type_FLTP && a.no_channels > 0 && a.no_samples > 0) {
                const auto* left = reinterpret_cast<const float*>(a.p_data);
                const auto* right = a.no_channels > 1 ? reinterpret_cast<const float*>(a.p_data + a.channel_stride_in_bytes) : left;
                ring_->push(left, right, a.no_samples, a.sample_rate, arrived);
            }
            NDIlib_recv_free_audio_v3(recv_, &a);
        }
    }

    std::string name_;
    std::shared_ptr<AudioRing> ring_;
    Keeper keeper_;
    NDIlib_recv_instance_t recv_ = nullptr;  // replaced by the thread only
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<Clock::time_point> last_{Clock::time_point{}};
    std::atomic<int> channels_{0};
};

class NdiSystemImpl final : public NdiSystem {
public:
    ~NdiSystemImpl() override {
        dir_.reset();
        NDIlib_destroy();
    }

    std::string version() const override { return NDIlib_version(); }

    std::vector<std::string> discoveredSources() override {
        return dir_->names();
    }

    std::unique_ptr<VideoSink> createSender(const std::string& streamName) override {
        NDIlib_send_create_t desc;
        desc.p_ndi_name = streamName.c_str();
        desc.clock_video = false;  // the engine paces frames itself
        desc.clock_audio = false;
        NDIlib_send_instance_t inst = NDIlib_send_create(&desc);
        if (!inst) return nullptr;
        return std::make_unique<NdiSender>(inst, streamName);
    }

    std::unique_ptr<NdiReceiver> createReceiver(const std::string& sourceName) override {
        std::lock_guard l(sharedMutex_);
        auto shared = shared_[sourceName].lock();
        if (!shared) {
            shared = std::make_shared<NdiShared>(sourceName, gpuDecode_, dir_);
            if (!shared->ok()) return nullptr;
            shared_[sourceName] = shared;
        }
        return std::make_unique<NdiInput>(shared);
    }

    void setGpuDecode(bool on) override {
        std::lock_guard l(sharedMutex_);
        if (gpuDecode_ == on) return;
        gpuDecode_ = on;
        for (auto& entry : shared_)
            if (auto shared = entry.second.lock()) shared->askGpuDecode(on);
    }
    bool gpuDecode() const override { return gpuDecode_; }

    std::unique_ptr<NdiAudioInput> createAudioReceiver(const std::string& sourceName, std::shared_ptr<AudioRing> ring) override {
        auto rx = std::make_unique<NdiAudio>(sourceName, std::move(ring), dir_);
        if (!rx->ok()) return nullptr;
        return rx;
    }

private:
    std::shared_ptr<Directory> dir_ = std::make_shared<Directory>();
    std::atomic<bool> gpuDecode_{false};
    std::mutex sharedMutex_;
    std::map<std::string, std::weak_ptr<NdiShared>> shared_;  // by source name
};

}  // namespace

std::unique_ptr<NdiSystem> createNdiSystem(std::string& whyNot) {
    if (!NDIlib_initialize()) {
        whyNot = "NDIlib_initialize failed (unsupported CPU or NDI runtime missing)";
        return nullptr;
    }
    return std::make_unique<NdiSystemImpl>();
}

}  // namespace mosaic
