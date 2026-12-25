// Is this the stream we asked for? The engine writes each output's stream name into its frames'
// metadata; this compares it with the name the receiver connected to.
//
// Why: when the media server starts again its streams come back at other network ports, and a
// receiver that reconnects by itself can end up on a neighbour's stream (Pour House, 2026-12-24:
// screens showed another output's picture while every PC reported "ok"). Every output numbers its
// frames alike, so nothing else gives it away.
#pragma once

#include <chrono>
#include <mutex>
#include <string>
#include <string_view>

namespace mosaic::rx {

// The attribute's text as it stands in the metadata (still escaped); empty if absent.
inline std::string_view metadataAttribute(const char* metadata, std::string_view name) {
    if (!metadata) return {};
    std::string_view m(metadata);
    std::string key = " " + std::string(name) + "=\"";
    size_t at = m.find(key);
    if (at == std::string_view::npos) return {};
    at += key.size();
    size_t end = m.find('"', at);
    return end == std::string_view::npos ? std::string_view{} : m.substr(at, end - at);
}

// Escaped as the engine does (io/ndi_sdk.cpp), so names compare as they are sent.
inline std::string escapeAttribute(std::string_view s) {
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

class StreamCheck {
public:
    using Time = std::chrono::steady_clock::time_point;
    static constexpr int kFrames = 5;  // wrong frames in a row before it counts
    static constexpr int kTries = 2;   // new connections before it's left to a person

    struct State {
        std::string wrong;  // the output really arriving, when it's not the one asked for
        int reconnects = 0;
        bool gaveUp = false;
    };

    // `stream`: the full NDI name, "MACHINE (Output)". Anything else is never checked.
    explicit StreamCheck(const std::string& stream) {
        size_t open = stream.find(" (");
        if (open != std::string::npos && stream.back() == ')') expected_ = escapeAttribute(std::string_view(stream).substr(open + 2, stream.size() - open - 3));
    }

    // Each frame, with the output name it carries (empty: an engine older than this, or not
    // Mosaic: can't be checked, so never wrong). True: connect again now.
    bool frame(std::string_view sent, Time now) {
        std::lock_guard lock(mutex_);
        // The stream was away a while (the media server started again): whatever failed before
        // may work now. Not the gap our own new connection makes.
        if (last_ != Time{} && now - last_ > std::chrono::seconds(2) && now - lastTry_ > std::chrono::seconds(15)) tries_ = 0;
        last_ = now;
        if (expected_.empty() || sent.empty() || sent == expected_) {
            state_.wrong.clear();
            state_.gaveUp = false;
            wrongFrames_ = 0;
            if (rightSince_ == Time{}) rightSince_ = now;
            if (now - rightSince_ > std::chrono::seconds(60)) tries_ = 0;
            return false;
        }
        rightSince_ = {};
        if (++wrongFrames_ < kFrames) return false;
        state_.wrong = std::string(sent);
        if (tries_ > 0 && now - lastTry_ < std::chrono::seconds(3)) return false;
        if (tries_ >= kTries) {
            state_.gaveUp = true;
            return false;
        }
        ++tries_;
        ++state_.reconnects;
        lastTry_ = now;
        wrongFrames_ = 0;
        return true;
    }

    State state() const {
        std::lock_guard lock(mutex_);
        return state_;
    }

private:
    mutable std::mutex mutex_;
    std::string expected_;
    State state_;
    int wrongFrames_ = 0, tries_ = 0;
    Time last_{}, lastTry_{}, rightSince_{};
};

}  // namespace mosaic::rx
