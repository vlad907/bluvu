// Videos fetched into the media folder from a YouTube link (the editor's video options: paste a
// link, the media server downloads it). The work is done by yt-dlp, a program that has to be
// installed on the media server (with ffmpeg, which joins the picture and the sound into one file).
//
// One download runs at a time; the others wait their turn. Only the video's id from the link ever
// reaches the command that is run, never the text that was pasted.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace mosaic {

// The 11-character video id in a YouTube link (youtube.com/watch?v=, /shorts/, /live/, /embed/,
// youtu.be/), or "" if the text isn't one.
std::string youtubeVideoId(const std::string& link);

// Runs a command line and gives each line it prints (standard output and error) to `onLine`.
// `stop` set: the program is ended. Its exit code, or -1 if it couldn't be started.
int runCommandLines(const std::string& commandLine, const std::function<void(const std::string&)>& onLine, const std::atomic<bool>& stop);
// `text` as one argument of a command line (quoted for the platform's shell rules).
std::string commandArgument(const std::string& text);

class Downloads {
public:
    // `finished`: called (from the download thread) with each job when it ends, done or failed.
    Downloads(std::filesystem::path mediaDir, std::function<void(const nlohmann::json&)> finished = {});
    ~Downloads();
    // Queues a download. `quality`: "best" (the highest resolution there is: 4K is AV1 or VP9) or
    // "compatible" (H.264, at most 1080p: every GPU decodes it). `folder`: a playlist folder in
    // the media folder, "" = the media folder itself. The job's id, or 0 with `error` set.
    int start(const std::string& link, const std::string& quality, const std::string& folder, std::string& error);
    // {available, tool, why, jobs: [{id, url, quality, folder, state: queued | downloading | done |
    // failed, percent, title, file, error, startedAt}]}, newest first (the last 20).
    nlohmann::json status() const;
    bool cancel(int id);

private:
    struct Job {
        int id = 0;
        std::string videoId, quality, folder, state = "queued", title, file, error, lastLine;
        double percent = 0, startedAt = 0;
        std::atomic<bool> stop{false};
    };
    void work();
    void run(Job& job);
    std::string tool(std::string* why = nullptr) const;
    static nlohmann::json view(const Job& j);

    std::filesystem::path mediaDir_;
    std::function<void(const nlohmann::json&)> finished_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<Job>> jobs_;  // oldest first
    int nextId_ = 1;
    bool quit_ = false;
    std::thread worker_;
};

}  // namespace mosaic
