#include "core/downloads.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "util/paths.hpp"

using nlohmann::json;

namespace mosaic {

namespace {

bool idChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-'; }

double nowUnix() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

#ifdef _WIN32
std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
#endif

}  // namespace

std::string youtubeVideoId(const std::string& link) {
    std::string s = link;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(0, 1);
    for (const char* scheme : {"https://", "http://"})
        if (s.rfind(scheme, 0) == 0) s.erase(0, std::char_traits<char>::length(scheme));
    for (const char* sub : {"www.", "m.", "music."})
        if (s.rfind(sub, 0) == 0) s.erase(0, std::char_traits<char>::length(sub));
    std::string id;
    auto take = [&](size_t from) { id = from <= s.size() ? s.substr(from, 11) : ""; };
    if (s.rfind("youtu.be/", 0) == 0) {
        take(9);
    } else if (s.rfind("youtube.com/", 0) == 0 || s.rfind("youtube-nocookie.com/", 0) == 0) {
        std::string path = s.substr(s.find('/') + 1);
        for (const char* prefix : {"shorts/", "live/", "embed/", "v/"})
            if (path.rfind(prefix, 0) == 0) id = path.substr(std::char_traits<char>::length(prefix), 11);
        if (id.empty() && path.rfind("watch", 0) == 0) {
            // ...watch?v=ID or ...watch?list=...&v=ID
            for (size_t at = path.find("v="); at != std::string::npos; at = path.find("v=", at + 1))
                if (at > 0 && (path[at - 1] == '?' || path[at - 1] == '&')) {
                    id = path.substr(at + 2, 11);
                    break;
                }
        }
    }
    if (id.size() != 11 || !std::all_of(id.begin(), id.end(), idChar)) return "";
    return id;
}

std::string commandArgument(const std::string& text) {
#ifdef _WIN32
    // CreateProcess rules: in quotes, with any quote inside escaped (and the backslashes before it doubled).
    std::string out = "\"";
    size_t slashes = 0;
    for (char c : text) {
        if (c == '\\') {
            ++slashes;
        } else {
            if (c == '"') out.append(slashes + 1, '\\');
            slashes = 0;
        }
        out += c;
    }
    out.append(slashes, '\\');
    return out + "\"";
#else
    std::string out = "'";
    for (char c : text) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
#endif
}

int runCommandLines(const std::string& commandLine, const std::function<void(const std::string&)>& onLine, const std::atomic<bool>& stop) {
    std::string pending;
    auto feed = [&](const char* data, size_t n) {
        pending.append(data, n);
        for (size_t nl; (nl = pending.find_first_of("\r\n")) != std::string::npos;) {
            std::string line = pending.substr(0, nl);
            pending.erase(0, nl + 1);
            if (!line.empty()) onLine(line);
        }
    };
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = widen(commandLine);
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (!ok) {
        CloseHandle(rd);
        return -1;
    }
    std::array<char, 4096> buf{};
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr)) break;  // the program closed its end
        if (stop) {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        if (avail == 0) {
            Sleep(50);
            continue;
        }
        DWORD got = 0;
        if (!ReadFile(rd, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) || got == 0) break;
        feed(buf.data(), got);
    }
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
#else
    int fds[2];
    if (pipe(fds) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        setpgid(0, 0);  // its own group, so stopping it stops what it started too
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        execl("/bin/sh", "sh", "-c", commandLine.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    close(fds[1]);
    std::array<char, 4096> buf{};
    for (;;) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fds[0], &set);
        timeval tv{0, 100000};
        int r = select(fds[0] + 1, &set, nullptr, nullptr, &tv);
        if (stop) {
            kill(-pid, SIGTERM);
            break;
        }
        if (r <= 0) continue;
        ssize_t got = read(fds[0], buf.data(), buf.size());
        if (got <= 0) break;
        feed(buf.data(), static_cast<size_t>(got));
    }
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
#endif
    if (!pending.empty()) onLine(pending);
    return stop ? 1 : static_cast<int>(code);
}

Downloads::Downloads(std::filesystem::path mediaDir, std::function<void(const json&)> finished)
    : mediaDir_(std::move(mediaDir)), finished_(std::move(finished)), worker_([this] { work(); }) {}

Downloads::~Downloads() {
    {
        std::lock_guard l(m_);
        quit_ = true;
        for (auto& j : jobs_) j->stop = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

// The yt-dlp to run, as the start of a command line: MOSAIC_YTDLP (a whole command, for tests),
// one put in <data>/tools, one on the PATH, or where winget puts it (the engine's PATH is the one
// from when Windows was logged on, so a program installed since isn't on it yet).
std::string Downloads::tool(std::string* why) const {
    if (const char* env = std::getenv("MOSAIC_YTDLP"); env && *env) return env;
#ifdef _WIN32
    const char* exe = "yt-dlp.exe";
#else
    const char* exe = "yt-dlp";
#endif
    std::vector<std::filesystem::path> places = {mediaDir_.parent_path() / "tools" / exe};
    if (const char* path = std::getenv("PATH")) {
        std::string p = path;
#ifdef _WIN32
        const char sep = ';';
#else
        const char sep = ':';
#endif
        for (size_t at = 0; at <= p.size();) {
            size_t end = p.find(sep, at);
            if (end == std::string::npos) end = p.size();
            if (end > at) places.push_back(pathFromUtf8(p.substr(at, end - at)) / exe);
            at = end + 1;
        }
    }
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA")) places.push_back(pathFromUtf8(local) / "Microsoft" / "WinGet" / "Links" / exe);
#else
    for (const char* dir : {"/opt/homebrew/bin", "/usr/local/bin"}) places.push_back(std::filesystem::path(dir) / exe);
#endif
    std::error_code ec;
    for (auto& p : places)
        if (std::filesystem::is_regular_file(p, ec)) return commandArgument(utf8(p));
    if (why)
#ifdef _WIN32
        *why = "yt-dlp isn't installed on the media server. In PowerShell there: winget install yt-dlp.yt-dlp  and  winget install Gyan.FFmpeg";
#else
        *why = "yt-dlp isn't installed on this computer (and ffmpeg, which it needs): brew install yt-dlp ffmpeg";
#endif
    return "";
}

json Downloads::view(const Job& j) {
    return {{"id", j.id},       {"url", "https://www.youtube.com/watch?v=" + j.videoId}, {"quality", j.quality}, {"folder", j.folder}, {"state", j.state},
            {"percent", j.percent}, {"title", j.title},                                       {"file", j.file},       {"error", j.error},   {"startedAt", j.startedAt}};
}

int Downloads::start(const std::string& link, const std::string& quality, const std::string& folder, std::string& error) {
    std::string id = youtubeVideoId(link);
    if (id.empty()) return error = "that isn't a YouTube video link (youtube.com/watch?v=..., youtu.be/...)", 0;
    if (tool(&error).empty()) return 0;
    auto job = std::make_shared<Job>();
    job->videoId = id;
    job->quality = quality == "compatible" ? "compatible" : "best";
    job->folder = folder;
    job->startedAt = nowUnix();
    {
        std::lock_guard l(m_);
        for (auto& j : jobs_)
            if (j->videoId == id && j->folder == folder && (j->state == "queued" || j->state == "downloading")) return error = "that video is already being downloaded", 0;
        job->id = nextId_++;
        jobs_.push_back(job);
        while (jobs_.size() > 20 && jobs_.front()->state != "queued" && jobs_.front()->state != "downloading") jobs_.pop_front();
    }
    cv_.notify_all();
    return job->id;
}

json Downloads::status() const {
    std::string why;
    std::string t = tool(&why);
    json list = json::array();
    {
        std::lock_guard l(m_);
        for (auto it = jobs_.rbegin(); it != jobs_.rend(); ++it) list.push_back(view(**it));
    }
    return {{"available", !t.empty()}, {"tool", t}, {"why", why}, {"jobs", list}};
}

bool Downloads::cancel(int id) {
    std::lock_guard l(m_);
    for (auto& j : jobs_)
        if (j->id == id && (j->state == "queued" || j->state == "downloading")) {
            j->stop = true;
            if (j->state == "queued") j->state = "failed", j->error = "cancelled";
            return true;
        }
    return false;
}

void Downloads::work() {
    for (;;) {
        std::shared_ptr<Job> job;
        {
            std::unique_lock l(m_);
            cv_.wait(l, [&] {
                if (quit_) return true;
                for (auto& j : jobs_)
                    if (j->state == "queued") return true;
                return false;
            });
            if (quit_) return;
            for (auto& j : jobs_)
                if (j->state == "queued") {
                    job = j;
                    break;
                }
            job->state = "downloading";
        }
        run(*job);
        json done;
        {
            std::lock_guard l(m_);
            done = view(*job);
        }
        if (finished_) finished_(done);
    }
}

void Downloads::run(Job& job) {
    std::filesystem::path dir = job.folder.empty() ? mediaDir_ : mediaDir_ / pathFromUtf8(job.folder);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    // "best": the highest resolution, whatever it is coded in (the picture and sound are joined
    // into an .mp4). "compatible": H.264 with AAC, which stops at 1080p on YouTube.
    const std::string format = job.quality == "compatible" ? "bv*[vcodec^=avc1]+ba[ext=m4a]/b[vcodec^=avc1]/b[ext=mp4]" : "bv*+ba/b";
    std::string cmd = tool();
    for (const std::string& a : std::vector<std::string>{"--no-playlist", "--newline", "--no-colors", "--encoding", "utf-8", "--windows-filenames", "--no-overwrites", "--merge-output-format", "mp4",
                                                         "-f", format, "-P", utf8(dir), "-o", "%(title)s [%(id)s].%(ext)s", "--print", "before_dl:TITLE %(title)s",
                                                         "--print", "after_move:FILE %(filepath)s", "--no-simulate", "--progress", "https://www.youtube.com/watch?v=" + job.videoId})
        cmd += " " + commandArgument(a);
#ifdef _WIN32
    // ffmpeg from winget sits next to yt-dlp there; say so, since it isn't on the engine's PATH either.
    if (const char* local = std::getenv("LOCALAPPDATA")) {
        auto links = pathFromUtf8(local) / "Microsoft" / "WinGet" / "Links";
        if (std::filesystem::is_regular_file(links / "ffmpeg.exe", ec)) cmd += " --ffmpeg-location " + commandArgument(utf8(links));
    }
#endif
    std::string file, error;
    int code = runCommandLines(
        cmd,
        [&](const std::string& line) {
            std::lock_guard l(m_);
            job.lastLine = line;
            if (line.rfind("TITLE ", 0) == 0) job.title = line.substr(6);
            else if (line.rfind("FILE ", 0) == 0) file = line.substr(5);
            else if (line.rfind("ERROR:", 0) == 0) error = line.substr(6);
            else if (line.rfind("[download]", 0) == 0) {
                // "[download]  12.3% of ..." (picture, then sound: each runs to 100)
                size_t pct = line.find('%');
                if (pct != std::string::npos) {
                    size_t from = line.find_last_of(' ', pct);
                    try {
                        job.percent = std::clamp(std::stod(line.substr(from + 1, pct - from - 1)), 0.0, 100.0);
                    } catch (const std::exception&) {
                    }
                }
            }
        },
        job.stop);
    std::lock_guard l(m_);
    while (!error.empty() && error.front() == ' ') error.erase(0, 1);
    if (job.stop) {
        job.state = "failed";
        job.error = "cancelled";
    } else if (code == 0 && !file.empty()) {
        job.state = "done";
        job.percent = 100;
        job.file = utf8(pathFromUtf8(file).filename());
    } else {
        job.state = "failed";
        job.error = !error.empty() ? error : code == -1 ? "yt-dlp couldn't be started" : code == 0 ? "yt-dlp finished without a file" : !job.lastLine.empty() ? job.lastLine : "yt-dlp failed";
    }
}

}  // namespace mosaic
