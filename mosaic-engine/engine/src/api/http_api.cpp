#include "api/http_api.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include <httplib.h>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>  // GetComputerNameA (after httplib, which sets up winsock first)
#else
#include <unistd.h>
#endif

#include "audio/audio_device.hpp"
#include "core/canvases.hpp"
#include "io/capture.hpp"
#include "render/effects.hpp"
#include "io/video_file.hpp"
#include "core/downloads.hpp"
#include "core/engine.hpp"
#include "core/history.hpp"
#include "core/layout_store.hpp"
#include "io/video_io.hpp"
#include "util/gpu_health.hpp"
#include "util/net_usage.hpp"
#include "util/cpu_usage.hpp"
#include "util/image.hpp"
#include "util/paths.hpp"

using nlohmann::json;

namespace mosaic {

namespace {

void sendJson(httplib::Response& res, const json& j, int status = 200) {
    res.status = status;
    res.set_header("Cache-Control", "no-store");
    res.set_content(j.dump(), "application/json");
}

void sendError(httplib::Response& res, int status, const std::string& msg) { sendJson(res, {{"error", msg}}, status); }

json parseBody(const httplib::Request& req) {
    if (req.body.empty()) return json::object();
    return json::parse(req.body);  // throws on bad JSON -> 400
}

json withProblems(json j, const std::vector<std::string>& problems) {
    if (!problems.empty()) j["warnings"] = problems;
    return j;
}

std::string uniqueId(const Layout& l, const std::string& prefix, bool output) {
    for (int n = 1;; ++n) {
        std::string id = prefix + std::to_string(n);
        if (output ? !l.findOutput(id) : !l.findSource(id)) return id;
    }
}

// This PC's name as NDI puts it in front of stream names: "MEDIASERVER (Mosaic_Output_01)".
std::string machineName() {
#ifdef _WIN32
    char buf[256];
    DWORD len = sizeof buf;
    if (GetComputerNameA(buf, &len)) return hostKey(std::string(buf, len));
#else
    char buf[256] = {};
    if (gethostname(buf, sizeof buf - 1) == 0) return hostKey(buf);
#endif
    return "LOCALHOST";
}

double nowSeconds() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// ---- updates ----

// The git checkout this engine was built from: the first folder above the executable that has
// .git and update.ps1 (the repository root), or empty.
std::filesystem::path findAppDir(std::filesystem::path dir) {
    std::error_code ec;
    dir = std::filesystem::absolute(dir, ec);
    for (int i = 0; i < 6 && !dir.empty(); ++i, dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / ".git", ec) && std::filesystem::exists(dir / "update.ps1", ec)) return dir;
        if (dir == dir.parent_path()) break;
    }
    return {};
}

std::string readFirstLine(const std::filesystem::path& p) {
    std::ifstream f(p);
    std::string line;
    std::getline(f, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

// The checked-out commit, short (as `git log` shows it), read from .git without running git.
std::string gitVersion(const std::filesystem::path& appDir) {
    if (appDir.empty()) return "";
    auto git = appDir / ".git";
    std::string head = readFirstLine(git / "HEAD");
    std::string hash = head;
    if (head.rfind("ref: ", 0) == 0) {
        std::string ref = head.substr(5);
        hash = readFirstLine(git / ref);
        if (hash.empty()) {
            std::ifstream packed(git / "packed-refs");
            for (std::string line; std::getline(packed, line);)
                if (line.size() > ref.size() + 41 && line.compare(line.size() - ref.size(), ref.size(), ref) == 0) hash = line.substr(0, 40);
        }
    }
    return hash.size() >= 7 ? hash.substr(0, 7) : "";
}

// The outcome of the last update of this PC: the end of logs/update.log (update.ps1 -Unattended).
json lastUpdateResult(const std::filesystem::path& appDir) {
    auto log = appDir / "logs" / "update.log";
    std::error_code ec;
    if (appDir.empty() || !std::filesystem::exists(log, ec)) return nullptr;
    auto when = std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::last_write_time(log, ec) - std::filesystem::file_time_type::clock::now() +
                                                                 std::chrono::system_clock::now().time_since_epoch())
                    .count();
    std::ifstream f(log);
    std::string line, result;
    bool ok = false;
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.find("Up to date:") != std::string::npos) result = l, ok = true;
        else if (l.find("failed") != std::string::npos || l.find("errors") != std::string::npos) result = l, ok = false;
    }
    if (result.empty()) result = "no result in logs\\update.log (still running, or stopped early)";
    return {{"time", when}, {"ok", ok}, {"result", result}};
}

// The last `tail` lines of a text file as UTF-8 (Windows PowerShell writes some logs as UTF-16).
json tailOfTextFile(const std::filesystem::path& file, int tail) {
    std::ifstream f(file, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.size() >= 2 && static_cast<unsigned char>(data[0]) == 0xFF && static_cast<unsigned char>(data[1]) == 0xFE) {
        std::string narrow;  // UTF-16LE: these logs are plain text, so the low bytes are it
        for (size_t i = 2; i + 1 < data.size(); i += 2) narrow += data[i + 1] == 0 ? data[i] : '?';
        data = narrow;
    } else if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF && static_cast<unsigned char>(data[1]) == 0xBB) {
        data.erase(0, 3);
    }
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= data.size()) {
        size_t end = data.find('\n', start);
        std::string line = data.substr(start, end == std::string::npos ? std::string::npos : end - start);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        lines.push_back(line);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    json out = json::array();
    size_t keep = static_cast<size_t>(std::clamp(tail, 1, 20000));
    // A log may hold bytes that aren't UTF-8 (PowerShell writes the PC's own code page): those
    // become U+FFFD, so the reply is always valid JSON.
    for (size_t i = lines.size() > keep ? lines.size() - keep : 0; i < lines.size(); ++i)
        out.push_back(json::parse(json(lines[i]).dump(-1, ' ', false, json::error_handler_t::replace)));
    return out;
}

#ifdef _WIN32
// Runs a command without a window; its exit code, or -1.
int runHidden(std::wstring cmd, DWORD flags = 0, bool wait = true) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | flags, nullptr, nullptr, &si, &pi)) return -1;
    DWORD code = 0;
    if (wait) {
        WaitForSingleObject(pi.hProcess, 15000);
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}
#endif

// Starts update.ps1 on this PC, outside the engine: it stops the engine to rebuild it. Through
// the "MosaicUpdate" scheduled task (install-engine / update registers it), else a detached
// PowerShell that breaks away from the engine's task.
bool startServerUpdate(const std::filesystem::path& appDir, std::string& error) {
    if (appDir.empty()) return error = "can't find the video-wall-control folder (with .git and update.ps1) above the engine", false;
#ifdef _WIN32
    if (runHidden(L"schtasks.exe /Run /TN MosaicUpdate") == 0) return true;
    std::wstring cmd = L"powershell.exe -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File \"" + (appDir / "update.ps1").wstring() + L"\" -Unattended";
    if (runHidden(cmd, CREATE_NEW_PROCESS_GROUP | CREATE_BREAKAWAY_FROM_JOB, false) == 0) return true;
    if (runHidden(cmd, CREATE_NEW_PROCESS_GROUP, false) == 0) return true;
    return error = "couldn't start update.ps1", false;
#else
    return error = "updating the media server from the editor works on Windows; here run git pull and rebuild", false;
#endif
}

constexpr double kEndpointOnlineSeconds = 20;

// A media file name we accept: letters, digits, "-", "_", "." and an image or video extension.
std::string mediaName(const std::string& raw) {
    std::string name;
    for (char c : raw) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.') name += c;
        else if (c == ' ') name += '-';
    }
    if (name.empty() || name[0] == '.' || name.find("..") != std::string::npos) return "";
    auto dot = name.rfind('.');
    std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext != "png" && ext != "jpg" && ext != "jpeg" && ext != "bmp" && ext != "gif" && ext != "mp4" && ext != "mov" && ext != "m4v") return "";
    return name.substr(0, dot + 1) + ext;
}

// "image" or "video" by the extension, "" if it's neither. Any other characters are fine
// (files copied into the folder by hand often have spaces, brackets and so on).
std::string mediaKind(const std::string& name) {
    auto dot = name.rfind('.');
    if (dot == std::string::npos) return "";
    std::string ext = name.substr(dot + 1);
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp" || ext == "gif") return "image";
    if (ext == "mp4" || ext == "mov" || ext == "m4v") return "video";
    return "";
}

// A file in the media folder named in a request: a plain name (no folders), of a media kind.
bool safeMediaName(const std::string& name) {
    return !name.empty() && name.find_first_of("/\\") == std::string::npos && name.find("..") == std::string::npos && !mediaKind(name).empty();
}

// A playlist's name: a folder inside the media folder (no path separators, no "..").
bool safeFolderName(const std::string& name) {
    return !name.empty() && name.size() <= 80 && name[0] != '.' && name.find_first_of("/\\:*?\"<>|") == std::string::npos && name.find("..") == std::string::npos;
}

// What a request wants a slot or the background to play: {"ndiName": ...}, {"playlist": ...}
// or {"video": ...} (the first one given wins), or just a string, an NDI stream's name.
// Nothing given = empty. Returns why not, or "".
std::string slotContentFrom(const json& j, SlotContent& c) {
    c = {};
    if (j.is_string()) return c.ndiName = j.get<std::string>(), "";
    if (!j.is_object()) return j.is_null() ? "" : "a slot is an NDI stream name or {ndiName | playlist | video | effect}";
    auto text = [&](const char* key) { return j.contains(key) && j.at(key).is_string() ? j.at(key).get<std::string>() : std::string(); };
    if (!text("ndiName").empty()) c.ndiName = text("ndiName");
    else if (!text("playlist").empty()) {
        if (!safeFolderName(text("playlist"))) return "bad playlist name";
        c.playlist = text("playlist");
    } else if (!text("video").empty()) {
        if (!safeMediaName(text("video")) || mediaKind(text("video")) != "video") return "video must be a video file in the media folder";
        c.video = text("video");
    } else if (j.contains("effect") && !j.at("effect").is_null()) {
        const json& e = j.at("effect");
        if (!e.is_string() && !e.is_object()) return "effect is an animated background's id, or {id, colors, speed, brightness, cycle, everyMinutes}";
        try {
            from_json(e, c.effect);
        } catch (const std::exception& ex) {
            return std::string("effect: ") + ex.what();
        }
        if (c.effect.id.empty() && !c.effect.cycle.empty()) c.effect.id = c.effect.cycle.front();
        if (!c.effect.id.empty() && !effects::find(c.effect.id)) return "there's no animated background called '" + c.effect.id + "' (GET /api/effects lists them)";
    }
    return "";
}

json slotContentJson(const SlotContent& c) {
    json j = {{"ndiName", c.ndiName}, {"playlist", c.playlist}, {"video", c.video}};
    if (!c.effect.id.empty()) j["effect"] = c.effect;  // only then: older control systems know the three above
    return j;
}

bool isVideoName(const std::string& name) { return name.ends_with(".mp4") || name.ends_with(".mov") || name.ends_with(".m4v"); }

const char* mediaType(const std::string& name) {
    if (name.ends_with(".mp4") || name.ends_with(".m4v")) return "video/mp4";
    if (name.ends_with(".mov")) return "video/quicktime";
    if (name.ends_with(".png")) return "image/png";
    if (name.ends_with(".bmp")) return "image/bmp";
    if (name.ends_with(".gif")) return "image/gif";
    return "image/jpeg";
}  // endpoints check in every 5 s

// Base64 to bytes; anything that isn't base64 is skipped (what is left then fails as a picture).
std::string decodeBase64(const std::string& s) {
    std::string out;
    uint32_t bits = 0;
    int have = 0;
    for (char c : s) {
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) continue;
        bits = (bits << 6) | static_cast<uint32_t>(v);
        if ((have += 6) >= 8) out.push_back(static_cast<char>((bits >> (have -= 8)) & 0xFF));
    }
    return out;
}

}  // namespace

// The canvas a request is about (LayoutStore::setRequestCanvas) and its engine, held for the
// request so a canvas stopped meanwhile finishes it safely. Set in the pre-routing handler.
thread_local std::shared_ptr<CanvasRun> tlRun;

struct HttpApi::Impl {
    Canvases& canvases;
    LayoutStore& store;
    // This request's canvas's engine.
    Engine& eng() {
        if (!tlRun) tlRun = canvases.current();
        if (!tlRun || !tlRun->engine) throw std::runtime_error("this canvas isn't running" + (tlRun ? ": " + tlRun->error : std::string()));
        return *tlRun->engine;
    }
    httplib::Server server;
    std::atomic<bool> running{true};
    const std::string machine = machineName();

    // Optional access keys (data/security.json). When either is set, requests that change
    // something need one of them in an X-Api-Key header (or ?key=). Reading stays open.
    std::mutex securityMutex;
    std::string editorPin, apiKey;

    std::filesystem::path securityFile() const { return canvases.mediaDir().parent_path() / "security.json"; }

    void loadSecurity() {
        try {
            std::ifstream in(securityFile());
            if (!in) return;
            json j = json::parse(in);
            std::lock_guard lock(securityMutex);
            editorPin = j.value("editorPin", "");
            apiKey = j.value("apiKey", "");
        } catch (const std::exception& e) {
            std::cerr << "[http] cannot read " << securityFile() << ": " << e.what() << "\n";
        }
    }

    void saveSecurity() {
        auto path = securityFile();
        auto tmp = path;
        tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::trunc);
            out << json{{"editorPin", editorPin}, {"apiKey", apiKey}}.dump(2) << "\n";
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
    }

    // Settings of this PC's engine, the same for every canvas (data/engine.json).
    std::mutex engineSettingsMutex;
    bool ndiGpuDecode = false;  // NDI|HX inputs decoded on the GPU's video decoder instead of the CPU
    bool ndiEvenFrames = true;  // canvases show a stream's frames one after another, not the newest each time

    std::filesystem::path engineSettingsFile() const { return canvases.mediaDir().parent_path() / "engine.json"; }

    void loadEngineSettings() {
        try {
            std::ifstream in(engineSettingsFile());
            if (in) {
                const json saved = json::parse(in);
                ndiGpuDecode = saved.value("ndiGpuDecode", false);
                ndiEvenFrames = saved.value("ndiEvenFrames", true);
            }
        } catch (const std::exception& e) {
            std::cerr << "[http] cannot read " << engineSettingsFile() << ": " << e.what() << "\n";
        }
        if (NdiSystem* ndi = canvases.ndi()) ndi->setGpuDecode(ndiGpuDecode), ndi->setEvenFrames(ndiEvenFrames);
    }

    void saveEngineSettings() {
        auto path = engineSettingsFile();
        auto tmp = path;
        tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::trunc);
            out << json{{"ndiGpuDecode", ndiGpuDecode}, {"ndiEvenFrames", ndiEvenFrames}}.dump(2) << "\n";
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
    }

    static bool sameKey(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        unsigned char diff = 0;  // no early exit, so timing doesn't reveal how much matched
        for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
        return diff == 0;
    }

    // The celebration playing on every canvas, or the last one (see /api/celebrate).
    std::mutex celebrationMutex;
    std::shared_ptr<const Celebration> celebration;

    static json statusOf(const Celebration* c) {
        const auto now = Clock::now();
        if (!c || c->over(now)) return {{"active", false}, {"startsInMs", 0}, {"endsInMs", 0}};
        const double t = c->at(now);
        return {{"active", true}, {"word", c->request.word}, {"name", c->request.name},
                {"startsInMs", static_cast<int>(std::max(0.0, -t) * 1000)}, {"endsInMs", static_cast<int>((c->request.seconds - t) * 1000)}};
    }
    json celebrationStatus() {
        std::lock_guard lock(celebrationMutex);
        return statusOf(celebration.get());
    }

    // The media server itself may start and stop a celebration without the key: Live Odds runs
    // there and sees the touchdowns, and shouldn't have to be told the editor's PIN.
    static bool celebrationFromHere(const httplib::Request& req) {
        return req.path == "/api/celebrate" && (req.remote_addr == "127.0.0.1" || req.remote_addr == "::1");
    }

    // True if the request may change things.
    bool allowed(const httplib::Request& req) {
        std::lock_guard lock(securityMutex);
        if (editorPin.empty() && apiKey.empty()) return true;
        std::string key = req.has_header("X-Api-Key") ? req.get_header_value("X-Api-Key") : req.get_param_value("key");
        if (key.empty()) return false;
        return (!editorPin.empty() && sameKey(key, editorPin)) || (!apiKey.empty() && sameKey(key, apiKey));
    }

    // Last check-in of each receiving PC, by hostKey (not saved; they check in every few seconds).
    // ---- stream previews: a small picture of any NDI stream, by name, for control panels ----
    // A stream is received only while somebody asks for its picture. One already on a wall shares
    // that connection; any other is connected for the preview and dropped a few seconds after the
    // last request.
    struct StreamPreview {
        std::unique_ptr<NdiReceiver> rx;
        std::mutex m;
        std::string jpeg;
        double made = 0;   // when the picture was made
        double asked = 0;  // when it was last asked for
    };
    std::mutex streamPreviewMutex;
    std::map<std::string, std::shared_ptr<StreamPreview>> streamPreviews;
    static constexpr size_t kMaxStreamPreviews = 8;

    // 0 = no NDI, 1 = no picture yet (try again shortly), 2 = jpeg filled in.
    int streamPreviewJpeg(const std::string& name, std::string& jpeg, bool& signal) {
        NdiSystem* ndi = canvases.ndi();
        if (!ndi) return 0;
        double now = nowSeconds();
        std::shared_ptr<StreamPreview> p;
        {
            std::lock_guard l(streamPreviewMutex);
            for (auto it = streamPreviews.begin(); it != streamPreviews.end();)
                it = (it->first != name && now - it->second->asked > 6.0) ? streamPreviews.erase(it) : std::next(it);
            auto it = streamPreviews.find(name);
            if (it == streamPreviews.end()) {
                if (streamPreviews.size() >= kMaxStreamPreviews) throw std::runtime_error("too many stream previews at once");
                p = std::make_shared<StreamPreview>();
                p->rx = ndi->createReceiver(name);
                if (!p->rx) return 0;
                streamPreviews[name] = p;
            } else {
                p = it->second;
            }
            p->asked = now;
        }
        std::lock_guard l(p->m);
        if (now - p->made > 0.15) {  // at most ~6 new pictures a second, however many panels ask
            InputFrame f;
            if (p->rx->acquireLatest(f)) {
                std::vector<uint8_t> bgra;
                int w = 0, h = 0;
                shrinkToBgra(f.data, f.width, f.height, f.stride, f.uyvy, 640, bgra, w, h);
                p->rx->release(f);
                std::string made = encodeJpegBGRA(bgra.data(), w, h, w * 4, 70);
                if (!made.empty()) {
                    p->jpeg = std::move(made);
                    p->made = now;
                }
            }
        }
        signal = p->rx->connected();
        if (p->jpeg.empty()) return 1;
        jpeg = p->jpeg;
        return 2;
    }

    std::mutex checkinMutex;
    std::map<std::string, json> checkins;
    // Identify: until when (nowSeconds) each PC's screens show their numbers instead of their
    // streams, by hostKey. Not saved, and it ends by itself, so a wall is never left showing numbers.
    std::map<std::string, double> identifyUntil;
    // Seconds of identify left for a PC (0 = off).
    double identifyLeft(const std::string& host) {
        std::lock_guard lock(checkinMutex);
        auto it = identifyUntil.find(hostKey(host));
        return it == identifyUntil.end() ? 0.0 : std::max(0.0, it->second - nowSeconds());
    }

    // Paused for remote support: until when (nowSeconds) each PC keeps its player closed, by
    // hostKey. Saved (data/paused.json), so restarting the engine doesn't put the player back over
    // the desktop someone is working on. It ends by itself, so a wall is never left dark for good.
    std::map<std::string, double> pausedUntil;
    // Asked to start again before the PC said its player was closed: it starts again once it has
    // been. PCs only ask every few seconds, so a stop and start within that used to do nothing
    // (Pour House, 2026-12-24: a player that needed the restart never got it).
    std::set<std::string> startOnceStopped;
    double pausedLeft(const std::string& host) {
        std::lock_guard lock(checkinMutex);
        auto it = pausedUntil.find(hostKey(host));
        return it == pausedUntil.end() ? 0.0 : std::max(0.0, it->second - nowSeconds());
    }
    std::filesystem::path pausedFile() const { return canvases.mediaDir().parent_path() / "paused.json"; }
    void loadPaused() {
        std::ifstream f(pausedFile());
        json j = json::parse(f, nullptr, false);
        if (!j.is_object()) return;
        for (auto& [host, until] : j.items())
            if (until.is_number() && until.get<double>() > nowSeconds()) pausedUntil[host] = until.get<double>();
    }
    // With checkinMutex held.
    void savePaused() {
        json j = json::object();
        for (auto& [host, until] : pausedUntil)
            if (until > nowSeconds()) j[host] = until;
        std::error_code ec;
        std::filesystem::create_directories(pausedFile().parent_path(), ec);
        std::ofstream(pausedFile()) << j.dump(2);
    }

    // Full NDI name of one of our outputs, as receivers see it on the network.
    std::string fullStreamName(const std::string& ndiName, const std::vector<std::string>& discovered) const {
        std::string suffix = " (" + ndiName + ")";
        std::string any;
        for (auto& n : discovered)
            if (n.size() > suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) {
                if (hostKey(n.substr(0, n.size() - suffix.size())) == machine) return n;
                if (any.empty()) any = n;
            }
        return any.empty() ? machine + suffix : any;
    }

    // What each display slot of an endpoint should show.
    json endpointDisplays(const Layout& l, const Endpoint& e, const std::vector<std::string>& discovered) const {
        json out = json::array();
        int index = 0;
        for (auto& d : e.displays) {
            ++index;
            json j = {{"index", index}, {"screen", d.screen}, {"output", d.output}};
            if (const OutputConfig* o = l.findOutput(d.output)) {
                j["label"] = o->name;
                j["ndiName"] = o->ndiName;
                j["stream"] = fullStreamName(o->ndiName, discovered);
                j["width"] = o->width;
                j["height"] = o->height;
                j["enabled"] = o->enabled;
                if (d.part > 0) {
                    // The cell of the picture this screen shows, as fractions of it (for the receiver).
                    int col = (d.part - 1) % d.partCols, row = (d.part - 1) / d.partCols;
                    // Bezel correction: the gaps between the cells are cut out of the picture, so
                    // each cell is a little smaller. At least half the picture stays on the screens.
                    int gapX = std::min(d.partGapX, o->width / 2 / std::max(1, d.partCols - 1));
                    int gapY = std::min(d.partGapY, o->height / 2 / std::max(1, d.partRows - 1));
                    double cellW = double(o->width - (d.partCols - 1) * gapX) / d.partCols;
                    double cellH = double(o->height - (d.partRows - 1) * gapY) / d.partRows;
                    j["part"] = {{"cols", d.partCols}, {"rows", d.partRows}, {"index", d.part}, {"gapX", gapX}, {"gapY", gapY}};
                    j["crop"] = {{"x", col * (cellW + gapX) / o->width}, {"y", row * (cellH + gapY) / o->height},
                                 {"w", cellW / o->width}, {"h", cellH / o->height}};
                    j["width"] = int(cellW);
                    j["height"] = int(cellH);
                    j["label"] = o->name + " (part " + std::to_string(d.part) + " of " + std::to_string(d.partCols) + "x" + std::to_string(d.partRows) + ")";
                    if (e.player != "mosaic") j["error"] = "showing part of a stream needs the Mosaic Receiver as the player";
                }
            } else {
                j["error"] = d.output.empty() ? "no output assigned" : "no such output '" + d.output + "'";
            }
            if (d.hold >= 0) j["hold"] = d.hold;
            if (d.blank) {
                // Switched off: the receiver shows black there instead of the stream.
                j["blank"] = true;
                if (e.player == "mosaic") j["stream"] = "blank";
                else j["error"] = "switching a screen off needs the Mosaic Receiver as the player";
            }
            out.push_back(j);
        }
        return out;
    }

    // Config plus live status (from its last check-in) of one endpoint.
    // Source ids whose NDI stream has sent nothing for a while.
    std::set<std::string> lostSources() {
        std::set<std::string> lost;
        for (auto& st : eng().sourceStatus())
            if (st.value("signal", "") == "lost") lost.insert(st.value("id", ""));
        return lost;
    }

    // A group as control systems see its arrangement: whether it shows content of its own, how
    // its area is divided, what each slot plays, and the arrangements it can switch to.
    json groupControl(const Layout& l, const WallConfig& w, const std::set<std::string>* lostIn = nullptr) {
        std::set<std::string> own;
        if (!lostIn) own = lostSources();
        const std::set<std::string>& lost = lostIn ? *lostIn : own;
        auto all = groupArrangements(l, w);
        json arrangements = json::array(), slots = json::array();
        for (auto& a : all) {
            arrangements.push_back({{"id", a.id}, {"name", a.name}, {"slots", a.slots.size()}});
            if (a.id != w.arrangement) continue;
            auto content = groupSlots(l, w);
            for (size_t i = 0; i < a.slots.size(); ++i) {
                json j = slotContentJson(content[i]);
                j["slot"] = i + 1;
                j["name"] = a.slots[i].name;
                j["rect"] = a.slots[i].rect;
                std::string signal = content[i].empty() ? "empty" : "ok";
                for (auto& src : l.sources)
                    if (src.group == w.id && src.slot == static_cast<int>(i + 1) && lost.count(src.id)) signal = "lost";
                j["signal"] = signal;
                slots.push_back(j);
            }
        }
        bool on = std::any_of(l.sources.begin(), l.sources.end(), [&](auto& s) { return s.group == w.id; });
        Rect b = wallBounds(w);
        json out = {{"group", w.id},     {"on", on},           {"canRestore", !on && !w.parked.empty()}, {"arrangement", on ? w.arrangement : ""},
                    {"slots", on ? slots : json::array()},     {"arrangements", arrangements},           {"width", b.w}, {"height", b.h}};
        // A group made from one output (POST /api/outputs/{id}/group): which, and how a stream of
        // another shape goes on its screen.
        if (!w.output.empty()) out["output"] = w.output, out["fit"] = w.fit == ScaleMode::Fit ? "fit" : w.fit == ScaleMode::Fill ? "fill" : "stretch";
        return out;
    }

    json backgroundControl(const Layout& l, const std::set<std::string>* lostIn = nullptr) {
        const SourceConfig* bg = backgroundSource(l);
        json j = slotContentJson(bg ? contentOf(*bg) : SlotContent{});
        j["on"] = bg && bg->enabled;
        j["chosen"] = bg != nullptr;
        std::set<std::string> lost = lostIn ? *lostIn : lostSources();
        j["signal"] = !bg ? "empty" : lost.count(bg->id) ? "lost" : "ok";
        return j;
    }

    // The playlists (folders of videos in the media folder), by name.
    json playlists(bool withFiles) {
        json out = json::array();
        std::error_code ec;
        for (auto& d : std::filesystem::directory_iterator(canvases.mediaDir(), ec)) {
            std::string name = utf8(d.path().filename());
            if (!d.is_directory(ec) || !safeFolderName(name)) continue;
            json files = json::array();
            std::error_code ec2;
            for (auto& e : std::filesystem::directory_iterator(d.path(), ec2)) {
                std::string file = utf8(e.path().filename());
                if (e.is_regular_file(ec2) && mediaKind(file) == "video") files.push_back({{"name", file}, {"bytes", e.file_size(ec2)}});
            }
            std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a["name"] < b["name"]; });
            json p = {{"id", name}, {"name", name}, {"videos", files.size()}};
            if (withFiles) p["files"] = files;
            out.push_back(p);
        }
        std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a["name"] < b["name"]; });
        return out;
    }

    json endpointView(const Layout& l, const Endpoint& e, const std::vector<std::string>& discovered) {
        json j = e;
        json displays = endpointDisplays(l, e, discovered);
        json last = json::object();  // empty until the PC has checked in
        {
            std::lock_guard lock(checkinMutex);
            auto it = checkins.find(hostKey(e.host));
            if (it != checkins.end()) last = it->second;
        }
        double ago = last.contains("time") ? nowSeconds() - last.value("time", 0.0) : -1;
        j["online"] = ago >= 0 && ago < kEndpointOnlineSeconds;
        j["identifySecondsLeft"] = std::round(identifyLeft(e.host));
        j["pausedSecondsLeft"] = std::ceil(pausedLeft(e.host));
        j["playerStopped"] = last.value("paused", false);  // the PC says its player is closed for the pause
        j["canPause"] = last.value("canPause", false);     // false: its dashboard is older than this
        j["lastSeenSecondsAgo"] = ago < 0 ? json(nullptr) : json(std::round(ago));
        j["address"] = last.value("address", "");
        j["dashboardPort"] = last.value("dashboardPort", 8080);  // the editor links to the PC's own dashboard
        j["receiverVersion"] = last.value("receiverVersion", "");
        j["receiverUpdate"] = last.value("receiverUpdate", "");
        // How the PC's own NDI settings receive, and what its receiver was started with ({pcMode, receiverMode, error}).
        if (last.contains("ndi") && last["ndi"].is_object()) j["ndi"] = last["ndi"];
        j["version"] = last.value("version", "");
        j["appVersion"] = last.value("appVersion", "");
        j["screens"] = last.value("screens", json::array());
        j["diagnostics"] = last.value("diagnostics", json::object());  // GPU load, display-driver events, screen changes
        // With the Mosaic Receiver, how far apart its displays were (frames) and how often in step.
        json rx = last.value("receiver", json::object());
        if (!rx.empty())
            j["receiver"] = {{"spreadMax10s", rx.value("spreadMax10s", 0)},
                             {"alignedRatio", rx.value("alignedRatio", 1.0)},
                             {"refreshHz", rx.value("refreshHz", 0.0)},
                             {"presentFps", rx.value("presentFps", 0.0)},
                             {"timing", rx.value("timing", "")},
                             {"screenSpreadMs", rx.value("screenSpreadMs", 0.0)},
                             {"screenSpreadMaxMs", rx.value("screenSpreadMaxMs", 0.0)},
                             {"screenSpreadNowMs", rx.value("screenSpreadNowMs", 0.0)},
                             {"compensate", rx.value("compensate", true)},
                             {"uploadMs", rx.value("uploadMs", 0.0)},
                             {"bufferMs", rx.value("bufferMs", 0)},
                             {"bufferReady", rx.value("bufferReady", false)},
                             {"heldMs", rx.value("heldMs", 0.0)},
                             {"gapsAbsorbed", rx.value("gapsAbsorbed", 0)},
                             {"freezesLastMinute", rx.value("freezesLastMinute", 0)},
                             {"freezesTotal", rx.value("freezesTotal", 0)},
                             {"freezes", rx.value("freezes", json::array())},
                             {"presenter", rx.value("presenter", "")},
                             {"error", rx.value("error", "")}};
        json rxDisplays = rx.value("displays", json::array());
        json panels = last.value("panels", json::array());
        for (auto& d : displays) {
            // The dashboard numbers its panels like the display slots.
            for (auto& p : panels)
                if (p.value("index", 0) == d["index"]) {
                    d["reachable"] = p.value("reachable", false);
                    d["playing"] = p.value("playing", "");
                    d["onScreen"] = p.value("screen", "");
                }
            for (auto& r : rxDisplays)
                if (r.value("index", 0) == d["index"]) {
                    d["shownFrameId"] = r.value("shownFrameId", 0);
                    d["late"] = r.value("late", 0);
                    d["fps"] = r.value("fps", 0.0);
                    d["offsetMs"] = r.value("offsetMs", 0.0);
                    d["offsetMaxMs"] = r.value("offsetMaxMs", 0.0);
                    d["missedRefreshes"] = r.value("missedRefreshes", 0);
                    d["windowsLateMs"] = r.value("windowsLateMs", 0.0);
                    d["heldRefreshes"] = r.value("heldRefreshes", 0);
                    if (r.contains("timed")) d["timed"] = r["timed"];  // absent: a receiver older than this
                    if (r.contains("wrongStream")) {
                        d["wrongStream"] = r.value("wrongStream", "");
                        d["reconnects"] = r.value("reconnects", 0);
                        d["gaveUp"] = r.value("gaveUp", false);
                    }
                }
            d["ok"] = j["online"].get<bool>() && d.value("reachable", false) && d.contains("stream") &&
                      d.value("playing", "") == d.value("stream", "");
        }
        j["displays"] = displays;
        return j;
    }

    Impl(Canvases& c, LayoutStore& s)
        : canvases(c), store(s), history(c.mediaDir().parent_path() / "history"), downloads(c.mediaDir(), [this](const json& job) {
              bool ok = job.value("state", "") == "done";
              history.event("media", "media server", ok ? "downloaded \"" + job.value("file", "") + "\" from YouTube" : "a YouTube download failed: " + job.value("error", ""), nowSeconds());
          }) {}
    ~Impl() {
        running = false;
        if (historyThread.joinable()) historyThread.join();
    }

    // ---- what happened, kept on disk (core/history.hpp) ----
    History history;
    std::thread historyThread;
    // Videos fetched into the media folder from a YouTube link (core/downloads.hpp).
    Downloads downloads;

    // Everything's vitals now, as History::sample() takes them. `syncOf`: how far apart a
    // layout's receiving PCs show the same frame (ms), or -1.
    std::vector<NetCounters> netBefore;
    double netBeforeAt = 0;
    std::map<std::string, InputRate> inputRates;  // by input name (history thread only)
    // Canvases that stopped drawing while the engine itself goes on answering (a call into
    // Windows that never returned, as when a monitor was switched off on 2026-12-16 and every
    // canvas stood still for eight hours). /api/health then says so, and the watchdog
    // (run-engine.ps1) starts the engine again.
    std::map<std::string, DrawWatch> drawWatch;  // by canvas (history thread only)
    std::mutex stalledMutex;
    std::string stalled;  // "" or what stands still, for /api/health
    double stallSeconds = 30;
    // This machine's NVIDIA cards: heat, and whether one is being slowed down (util/gpu_health.hpp).
    GpuHealth gpuHealth;

    json vitalsNow(const std::function<double(const Layout&)>& syncOf) {
        json snap = {{"t", nowSeconds()}};
        CpuUsage u = measureCpu(300);
        snap["cpu"] = {{"machine", std::round(u.machinePercent)}, {"engine", std::round(u.enginePercent)}};
        // The network adapter since the last snapshot (history thread only).
        {
            auto net = readNetCounters();
            double at = nowSeconds();
            if (json rates = netRates(netBefore, net, at - netBeforeAt); rates.is_object()) snap["net"] = rates;
            netBefore = std::move(net);
            netBeforeAt = at;
        }
        if (json cards = gpuHealth.summary(); !cards.empty()) snap["gpus"] = cards;
        std::map<std::string, json> inputs;  // by name: every canvas receives each input itself
        std::string still;
        std::set<std::string> drawing;
        json canvasList = json::array(), receivers = json::array();
        std::set<std::string> seenHosts;
        for (auto& [id, run] : canvases.all()) {
            auto l = store.snapshot(id);
            if (!l) continue;
            json c = {{"id", id}, {"name", l->name.empty() ? l->id : l->name}, {"restarts", run ? run->restarts : 0}};
            c["error"] = !run ? "" : run->engine && run->engine->failed() ? run->engine->failure() : run->error;
            if (run && run->engine) {
                json m = run->engine->metrics();
                const json& e = m["engine"];
                c["up"] = std::round(e.value("uptimeSec", 0.0));
                c["fps"] = std::round(e.value("renderFps", 0.0) * 10) / 10;
                c["target"] = e.value("targetFps", 0.0);
                if (e.value("idle", false)) c["idle"] = true;
                else if (!e.value("awake", "").empty()) c["awake"] = e.value("awake", "");
                c["gpuMs"] = std::round(e.value("gpuMs", 0.0) * 10) / 10;
                c["late"] = e.value("lateFrames", 0);
                drawing.insert(id);
                double quiet = drawWatch[id].add(snap.value("t", 0.0), e.value("frameId", uint64_t{0}), e.value("uptimeSec", 0.0));
                if (quiet >= stallSeconds && !run->engine->failed()) {
                    c["stalledS"] = std::round(quiet);
                    c["stage"] = e.value("stage", "");
                    still += (still.empty() ? "" : "; ") + c.value("name", id) + " has drawn nothing for " + std::to_string(static_cast<int>(quiet)) + " s (it was " + e.value("stage", "?") + ")";
                }
                json outs = json::array();
                for (auto& o : m.value("outputs", json::array())) {
                    if (!o.value("enabled", true)) continue;
                    json j = {{"id", o.value("id", "")}, {"name", o.value("name", "")}, {"fps", std::round(o.value("fps", 0.0) * 10) / 10}};
                    if (o.value("sink", "") == "display") {
                        j["kind"] = "display";
                        j["open"] = o.value("open", false);
                        j["error"] = o.value("error", "");
                    } else {
                        j["kind"] = "ndi";
                        j["conn"] = o.value("connections", -1);
                        j["dropped"] = o.value("droppedNoBuffer", int64_t{0}) + o.value("droppedQueue", int64_t{0});
                    }
                    outs.push_back(j);
                }
                c["outputs"] = outs;
                for (auto& s : m.value("sources", json::array())) {
                    std::string type = s.value("type", "");
                    if (type != "ndi" && type != "capture") continue;
                    std::string name = s.value("id", "");
                    for (auto& cfg : l->sources)
                        if (cfg.id == name) name = !cfg.ndiName.empty() ? cfg.ndiName : !cfg.name.empty() ? cfg.name : cfg.id;
                    json& in = inputs[name];
                    if (in.is_null()) in = {{"name", name}, {"signal", "ok"}, {"w", 0}, {"h", 0}, {"fps", 0.0}, {"dropped", 0}};
                    if (s.value("signal", "") == "lost") in["signal"] = "lost";
                    if (in.value("w", 0) == 0 && s.value("width", 0) > 0) in["w"] = s.value("width", 0), in["h"] = s.value("height", 0);
                    in["fps"] = std::max(in.value("fps", 0.0), std::round(s.value("inputFps", 0.0) * 10) / 10);
                    in["dropped"] = in.value("dropped", int64_t{0}) + s.value("framesDropped", int64_t{0});
                    in["moved"] = std::max(in.value("moved", int64_t{0}), s.value("moved", int64_t{0}));
                    // The count its rate is worked out from: one canvas's own receiver (the first that
                    // isn't idling), since each canvas counts from when it started.
                    if (!in.contains("from") && !e.value("idle", false) && s.contains("framesReceived")) {
                        in["from"] = id + ":" + s.value("id", "");
                        in["frames"] = s.value("framesReceived", int64_t{0});
                        if (s.value("sentFps", 0.0) > 0) in["sent"] = std::round(s.value("sentFps", 0.0) * 100) / 100;
                    }
                    // How evenly each canvas that draws it gets its frames: drawn, shown again for
                    // want of a new one, and passed over (counts since that canvas started).
                    if (s.value("framesDrawn", int64_t{0}) > 0)
                        in["pace"].push_back({{"canvas", id}, {"drawn", s.value("framesDrawn", int64_t{0})}, {"again", s.value("framesRepeated", int64_t{0})},
                                              {"skipped", s.value("framesSkipped", int64_t{0})}});
                }
            }
            if (double sync = syncOf(*l); sync >= 0) c["syncMs"] = sync;
            canvasList.push_back(c);
            for (auto& e : l->endpoints) {
                if (!seenHosts.insert(hostKey(e.host)).second) continue;
                json last = json::object();
                {
                    std::lock_guard lock(checkinMutex);
                    auto it = checkins.find(hostKey(e.host));
                    if (it != checkins.end()) last = it->second;
                }
                bool online = last.contains("time") && nowSeconds() - last.value("time", 0.0) < kEndpointOnlineSeconds;
                json rx = last.value("receiver", json::object());
                json gpu = last.value("diagnostics", json::object()).value("gpu", json::object());
                json r = {{"host", hostKey(e.host)}, {"name", e.name.empty() ? e.host : e.name}, {"online", online}, {"version", last.value("appVersion", "")}};
                if (online && rx.is_object() && !rx.empty()) {
                    r["fps"] = std::round(rx.value("presentFps", 0.0) * 10) / 10;
                    r["hz"] = rx.value("refreshHz", 0.0);
                    r["spreadMs"] = rx.value("screenSpreadNowMs", 0.0);
                    r["freezesTotal"] = rx.value("freezesTotal", 0);
                    r["gapsAbsorbed"] = rx.value("gapsAbsorbed", 0);
                    r["freezes"] = rx.value("freezes", json::array());
                }
                // What each screen should show and whether it does (history.cpp: the self-checks).
                // Not while the PC is stopped for remote support or its screens show their numbers.
                if (e.player == "mosaic" && pausedLeft(e.host) <= 0 && identifyLeft(e.host) <= 0) {
                    json view = endpointView(*l, e, {});
                    json shows = json::array();
                    for (auto& d : view["displays"]) {
                        if (!d.contains("ndiName") || d.value("blank", false) || !d.value("enabled", true)) continue;
                        shows.push_back({{"index", d["index"]}, {"canvas", id}, {"output", d["output"]}, {"name", d.value("label", "")}, {"wrong", d.value("wrongStream", "")},
                                         {"checked", d.contains("wrongStream")}, {"reconnects", d.value("reconnects", 0)}, {"playing", !d.value("playing", "").empty()}});
                    }
                    r["shows"] = shows;
                }
                if (online && gpu.is_object() && gpu.contains("tempC") && gpu["tempC"].is_number()) {
                    r["gpuTempC"] = gpu.value("tempC", 0.0);
                    if (gpu.contains("util") && gpu["util"].is_number()) r["gpuUtil"] = gpu.value("util", 0.0);
                    // Slowed down to protect itself (heat, a power cap): why, and for how much of
                    // the last ten minutes. An older dashboard only says why, over the last minute.
                    json why = gpu.contains("throttle600") ? gpu["throttle600"] : gpu.value("throttle60", json::array());
                    if (why.is_array()) {
                        r["gpuThrottle"] = why;
                        r["gpuThrottledPct"] = gpu.contains("throttledPct600") && gpu["throttledPct600"].is_number() ? gpu.value("throttledPct600", 0.0) : (why.empty() ? 0.0 : 0.1);
                    }
                    if (gpu.contains("clockMHz") && gpu["clockMHz"].is_number()) r["gpuClockMHz"] = gpu.value("clockMHz", 0.0);
                    // The card's own limits: the most it may run at (else where it is cut hard), and what it aims to hold.
                    double limit = gpu.contains("tempMaxC") && gpu["tempMaxC"].is_number() ? gpu.value("tempMaxC", 0.0) : 0.0;
                    if (limit <= 0 && gpu.contains("tempSlowdownC") && gpu["tempSlowdownC"].is_number()) limit = gpu.value("tempSlowdownC", 0.0);
                    if (limit > 0) r["gpuTempLimitC"] = limit;
                    if (gpu.contains("tempTargetC") && gpu["tempTargetC"].is_number()) r["gpuTempTargetC"] = gpu.value("tempTargetC", 0.0);
                }
                if (online && last.contains("net") && last["net"].is_object()) r["net"] = last["net"];
                receivers.push_back(r);
            }
        }
        for (auto it = drawWatch.begin(); it != drawWatch.end();) it = drawing.count(it->first) ? std::next(it) : drawWatch.erase(it);
        {
            std::lock_guard l(stalledMutex);
            if (!still.empty() && stalled.empty()) {
                std::cerr << "[engine] " << still << "; saying so to the watchdog, which starts the engine again\n";
                history.event("server", "media server", still + "; the watchdog starts the engine again", nowSeconds());
            }
            stalled = still;
        }
        json inputList = json::array();
        for (auto& [name, in] : inputs) {
            // What it really delivered over the last minute.
            if (in.contains("from") && in.value("signal", "") != "lost") {
                double got = inputRates[name].add(in.value("from", ""), snap.value("t", nowSeconds()), in.value("frames", int64_t{0}));
                if (got >= 0) in["got"] = std::round(got * 10) / 10;
            } else {
                inputRates[name].reset();
            }
            in.erase("from");
            in.erase("frames");
            inputList.push_back(in);
        }
        snap["inputs"] = inputList;
        snap["canvases"] = canvasList;
        snap["receivers"] = receivers;
        return snap;
    }

    // ---- the Mosaic Receiver, handed out to receiving PCs (their dashboards update themselves) ----
    std::filesystem::path binDir;

    // ---- "Update everything": the request (data/update.json) receiving PCs pick up at check-in ----
    std::filesystem::path appDir;
    std::mutex updateMutex;
    json updateRequest = json::object();  // {id, requestedAt, target: all | receivers | server, serverError}
    std::filesystem::path updateFile() const { return canvases.mediaDir().parent_path() / "update.json"; }
    void loadUpdateRequest() {
        std::ifstream f(updateFile());
        json j = json::parse(f, nullptr, false);
        if (j.is_object()) updateRequest = j;
    }
    void saveUpdateRequest() {
        std::error_code ec;
        std::filesystem::create_directories(updateFile().parent_path(), ec);
        std::ofstream(updateFile()) << updateRequest.dump(2);
    }
    // Added to every check-in reply when receiving PCs should update.
    json updateForEndpoints() {
        std::lock_guard lock(updateMutex);
        if (updateRequest.value("id", 0) <= 0 || updateRequest.value("target", "all") == "server") return nullptr;
        return {{"id", updateRequest.value("id", 0)}};
    }

    static const std::vector<std::string>& receiverFileNames() {
#ifdef _WIN32
        static const std::vector<std::string> names = {"mosaic_receiver.exe", "Processing.NDI.Lib.x64.dll"};
#else
        static const std::vector<std::string> names = {"mosaic_receiver"};
#endif
        return names;
    }

    // The files that exist, and a version: size and modification time of each, so a rebuild
    // changes it. Receiving PCs compare it with what they installed.
    json receiverPackage() const {
        json files = json::array();
        std::string version;
        for (auto& name : receiverFileNames()) {
            std::error_code ec;
            auto p = binDir / name;
            auto size = std::filesystem::file_size(p, ec);
            if (ec) continue;
            long long mtime = static_cast<long long>(std::filesystem::last_write_time(p, ec).time_since_epoch().count());
            files.push_back({{"name", name}, {"bytes", size}});
            version += name + ":" + std::to_string(size) + ":" + std::to_string(mtime) + ";";
        }
        bool ok = !files.empty() && files[0]["name"] == receiverFileNames()[0];
        // Short and stable: FNV-1a of the description.
        uint64_t h = 1469598103934665603ull;
        for (unsigned char c : version) h = (h ^ c) * 1099511628211ull;
        char buf[17];
        std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
        return {{"available", ok}, {"version", ok ? std::string(buf) : ""}, {"files", files}};
    }

    // A new receiver goes to one PC at a time (Windows refused a rebuilt one on 2026-12-23 and
    // twelve screens went black together). The next PC gets it once the one before has run it for
    // a minute; if it couldn't, nobody else gets it. Until then a PC is told there is none, and
    // keeps what it has. A PC with no receiver at all gets it straight away.
    std::mutex rolloutMutex;
    std::string rolloutVersion, rolloutHost;
    double rolloutGoodSince = 0;
    // How long a PC runs the new one before the next gets it (shorter in the tests).
    const double rolloutProofSeconds = std::getenv("MOSAIC_ROLLOUT_PROOF_S") ? std::atof(std::getenv("MOSAIC_ROLLOUT_PROOF_S")) : 60;
    json receiverPackageFor(const std::string& host, const json& body) {
        json package = receiverPackage();
        const std::string version = package.value("version", ""), has = body.value("receiverVersion", "");
        if (!package.value("available", false) || has.empty()) return package;
        std::lock_guard lock(rolloutMutex);
        const double now = nowSeconds();
        if (rolloutVersion != version) rolloutVersion = version, rolloutHost.clear(), rolloutGoodSince = 0;
        if (rolloutHost == host) {
            const json rx = body.value("receiver", json::object());
            const bool good = has == version && rx.is_object() && rx.contains("displays") && rx.value("error", "").empty();
            if (!good) rolloutGoodSince = 0;
            else if (rolloutGoodSince <= 0) rolloutGoodSince = now;
            else if (now - rolloutGoodSince >= rolloutProofSeconds) rolloutHost.clear(), rolloutGoodSince = 0;
        }
        if (has == version) return package;
        if (rolloutHost.empty() && body.value("keepsOldReceiver", false)) {
            rolloutHost = host;
            rolloutGoodSince = 0;
            std::cerr << "[receivers] handing the new receiver to " << host << " first\n";
        }
        if (rolloutHost == host) return package;
        return {{"available", false}, {"version", ""}, {"files", json::array()}, {"waitingFor", rolloutHost}};
    }

    // Wraps a handler so malformed JSON and unexpected errors become 400/500 replies.
    template <class F>
    auto guard(F f) {
        return [f](const httplib::Request& req, httplib::Response& res) {
            try {
                f(req, res);
            } catch (const json::exception& e) {
                sendError(res, 400, std::string("bad request: ") + e.what());
            } catch (const std::exception& e) {
                sendError(res, 500, e.what());
            }
        };
    }

    void routes() {
        auto& s = server;

        // Is the engine well? The watchdog (run-engine.ps1) asks every 5 s and starts the engine
        // again after six failed answers: no answer at all, or 503 because a canvas stands still.
        s.Get("/api/health", [this](const httplib::Request&, httplib::Response& res) {
            std::string why;
            {
                std::lock_guard l(stalledMutex);
                why = stalled;
            }
            if (why.empty()) return sendJson(res, {{"ok", true}});
            sendJson(res, {{"ok", false}, {"stalled", why}}, 503);
        });

        // ---- access: optional editor PIN and API key ----
        loadSecurity();
        loadEngineSettings();
        s.set_pre_routing_handler([this](const httplib::Request& req, httplib::Response& res) {
            // Which canvas this request is about: the editor sends X-Mosaic-Canvas (?canvas= for
            // event streams, which can't set headers). None = the primary canvas.
            std::string canvas = req.has_header("X-Mosaic-Canvas") ? req.get_header_value("X-Mosaic-Canvas") : req.get_param_value("canvas");
            LayoutStore::setRequestCanvas(canvas);
            tlRun.reset();
            bool changes = req.method != "GET" && req.method != "HEAD" && req.method != "OPTIONS";
            if (changes && !canvas.empty() && !store.snapshot(canvas) && req.path.rfind("/api/", 0) == 0) {
                // Never let a change meant for a stopped canvas land on the primary one.
                sendError(res, 409, "canvas '" + canvas + "' isn't running any more: reload the editor");
                return httplib::Server::HandlerResponse::Handled;
            }
            // Receiving PCs check in without a key; that only reports their status and reads their assignment.
            if (!changes || req.path.rfind("/api/", 0) != 0 || req.path == "/api/endpoints/checkin" || celebrationFromHere(req) || allowed(req))
                return httplib::Server::HandlerResponse::Unhandled;
            sendError(res, 401, "a PIN or API key is needed to change things (X-Api-Key header)");
            return httplib::Server::HandlerResponse::Handled;
        });
        s.Get("/api/security", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::lock_guard lock(securityMutex);
            bool locked = !editorPin.empty() || !apiKey.empty();
            sendJson(res, {{"pinSet", !editorPin.empty()}, {"apiKeySet", !apiKey.empty()}, {"locked", locked}});
        }));
        // {"editorPin": "...", "apiKey": "..."}: "" removes one. Needs the current PIN or key once one is set.
        s.Put("/api/security", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            {
                std::lock_guard lock(securityMutex);
                if (body.contains("editorPin")) editorPin = body.at("editorPin").get<std::string>();
                if (body.contains("apiKey")) apiKey = body.at("apiKey").get<std::string>();
                saveSecurity();
            }
            sendJson(res, {{"pinSet", !editorPin.empty()}, {"apiKeySet", !apiKey.empty()}});
        }));
        // Lets the editor check a PIN without changing anything.
        s.Post("/api/security/check", guard([](const httplib::Request&, httplib::Response& res) { sendJson(res, {{"ok", true}}); }));

        // ---- sources ----
        s.Get("/api/sources", guard([this](const httplib::Request&, httplib::Response& res) {
            auto layout = store.active();
            json status = eng().sourceStatus();
            json configured = json::array();
            for (auto& src : layout->sources) {
                json j = src;
                for (auto& st : status)
                    if (st["id"] == src.id) j["status"] = st;
                configured.push_back(j);
            }
            sendJson(res, {{"sources", configured},
                           {"ndi", {{"available", eng().ndiAvailable()}, {"discovered", eng().discoveredNdiSources()}}}});
        }));
        s.Post("/api/sources", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            SourceConfig created;
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    SourceConfig src;
                    src.rect = {0, 0, l.canvas.width, l.canvas.height};
                    from_json(body, src);
                    if (src.id.empty() || l.findSource(sanitizeId(src.id))) src.id = uniqueId(l, "source-", false);
                    l.sources.push_back(src);
                    return true;
                },
                &problems);
            created = store.active()->sources.back();
            sendJson(res, withProblems(created, problems), 201);
        }));
        s.Patch(R"(/api/sources/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            std::vector<std::string> problems;
            bool ok = store.mutateActive(
                [&](Layout& l) {
                    for (auto& src : l.sources)
                        if (src.id == id) {
                            from_json(body, src);
                            src.id = id;
                            return true;
                        }
                    return false;
                },
                &problems);
            if (!ok) return sendError(res, 404, "no such source");
            sendJson(res, withProblems(*store.active()->findSource(id), problems));
        }));
        // A video source from its first frame again.
        s.Post(R"(/api/sources/([A-Za-z0-9_\-]+)/restart)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            const SourceConfig* src = store.active()->findSource(id);
            if (!src) return sendError(res, 404, "no such source");
            if (src->type != SourceType::Video) return sendError(res, 400, "not a video source");
            eng().restartVideo(id);
            sendJson(res, {{"restarted", id}});
        }));
        s.Delete(R"(/api/sources/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            bool ok = store.mutateActive([&](Layout& l) {
                auto n = l.sources.size();
                std::erase_if(l.sources, [&](auto& x) { return x.id == id; });
                for (auto& o : l.outputs)
                    if (o.source == id) o.source = "canvas";
                return l.sources.size() != n;
            });
            if (!ok) return sendError(res, 404, "no such source");
            sendJson(res, {{"deleted", id}});
        }));

        // ---- outputs ----
        s.Get("/api/outputs", guard([this](const httplib::Request&, httplib::Response& res) {
            sendJson(res, {{"outputs", store.active()->outputs}});
        }));
        s.Post("/api/outputs", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string newId;
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    OutputConfig o;
                    o.crop = {0, 0, std::min(1920, l.canvas.width), std::min(1080, l.canvas.height)};
                    from_json(body, o);
                    o.id = sanitizeId(o.id);
                    if (o.id.empty() || l.findOutput(o.id)) o.id = uniqueId(l, "out-", true);
                    newId = o.id;
                    l.outputs.push_back(o);
                    return true;
                },
                &problems);
            sendJson(res, withProblems(*store.active()->findOutput(newId), problems), 201);
        }));
        s.Patch(R"(/api/outputs/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            std::vector<std::string> problems;
            bool ok = store.mutateActive(
                [&](Layout& l) {
                    OutputConfig* o = l.findOutput(id);
                    if (!o) return false;
                    patchOutput(*o, body);
                    return true;
                },
                &problems);
            if (!ok) return sendError(res, 404, "no such output");
            sendJson(res, withProblems(*store.active()->findOutput(id), problems));
        }));
        s.Delete(R"(/api/outputs/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            bool ok = store.mutateActive([&](Layout& l) {
                auto n = l.outputs.size();
                std::erase_if(l.outputs, [&](auto& o) { return o.id == id; });
                return l.outputs.size() != n;
            });
            if (!ok) return sendError(res, 404, "no such output");
            sendJson(res, {{"deleted", id}});
        }));
        // Makes a group of this one output, so its screen can be given streams like any group's:
        // {name, id} (both optional; the output's by default). The output keeps its id, NDI
        // name, size, rotation, tilt, colours, display and place on a receiving PC. Deleting the
        // group (DELETE /api/walls/{id}) makes it a standalone output again.
        s.Post(R"(/api/outputs/([A-Za-z0-9_\-]+)/group)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1], group, error;
            json body = parseBody(req);
            if (!store.active()->findOutput(id)) return sendError(res, 404, "no such output");
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    group = makeOutputGroup(l, id, body.value("id", ""), body.value("name", ""), error);
                    return !group.empty();
                },
                &problems);
            if (group.empty()) return sendError(res, 409, error);
            auto l = store.active();
            json out = {{"group", *l->findWall(group)}, {"output", *l->findOutput(id)}, {"control", groupControl(*l, *l->findWall(group))}};
            sendJson(res, out, 201);
        }));
        s.Get(R"(/api/outputs/([A-Za-z0-9_\-]+)/snapshot\.jpg)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string jpeg;
            uint64_t frameId = 0;
            if (!eng().snapshotJpeg(req.matches[1], jpeg, frameId))
                return sendError(res, 503, "no frame (output missing, disabled or not sending)");
            res.set_header("X-Frame-Id", std::to_string(frameId));
            res.set_header("Cache-Control", "no-store");
            res.set_content(jpeg, "image/jpeg");
        }));

        s.Get(R"(/api/outputs/([A-Za-z0-9_\-]+)/frame\.bgra)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::vector<uint8_t> bgra;
            int w = 0, h = 0;
            uint64_t frameId = 0;
            if (!eng().snapshotBgra(req.matches[1], bgra, w, h, frameId))
                return sendError(res, 503, "no frame (output missing, disabled or not sending)");
            res.set_header("X-Width", std::to_string(w));
            res.set_header("X-Height", std::to_string(h));
            res.set_header("X-Frame-Id", std::to_string(frameId));
            res.set_header("Cache-Control", "no-store");
            res.set_content(std::string(bgra.begin(), bgra.end()), "application/octet-stream");
        }));

        // ---- previews (low-res, ~10 fps while requested) ----
        s.Get(R"(/api/preview/([A-Za-z0-9_\-]+)\.jpg)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string jpeg;
            if (!eng().previewJpeg(req.matches[1], jpeg)) {
                res.status = 202;  // first request starts the preview; try again shortly
                return;
            }
            res.set_header("Cache-Control", "no-store");
            res.set_content(jpeg, "image/jpeg");
        }));

        // A small live picture of any NDI stream: /api/streams/preview.jpg?name=MACHINE (Stream).
        // 202 until the first frame arrives (ask again shortly); X-Signal says whether it still sends.
        s.Get("/api/streams/preview.jpg", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string name = req.get_param_value("name");
            if (name.empty()) return sendError(res, 400, "name is required: the stream's full NDI name");
            std::string jpeg;
            bool signal = false;
            int got = streamPreviewJpeg(name, jpeg, signal);
            if (got == 0) return sendError(res, 503, "NDI isn't available on this media server");
            res.set_header("Cache-Control", "no-store");
            res.set_header("X-Signal", signal ? "ok" : "lost");
            if (got == 1) {
                res.status = 202;
                return;
            }
            res.set_content(jpeg, "image/jpeg");
        }));

        // ---- wall groups: grids of panels with bezel gaps (1 x 1 for a single display) ----
        s.Get("/api/walls", guard([this](const httplib::Request&, httplib::Response& res) {
            sendJson(res, {{"walls", store.active()->walls}});
        }));
        // Creates a group; its id comes from the body's id or name and is made unique.
        s.Post("/api/walls", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::vector<std::string> problems;
            std::string newId;
            store.mutateActive(
                [&](Layout& l) {
                    WallConfig w;
                    w.id.clear();
                    w.fitCanvas = false;
                    from_json(body, w);
                    std::string base = w.id.empty() ? idFromName(w.name) : sanitizeId(w.id);
                    if (base.empty()) base = "group";
                    newId = base;
                    for (int k = 2; l.findWall(newId); ++k) newId = base + "-" + std::to_string(k);
                    w.id = newId;
                    applyWall(l, w);
                    return true;
                },
                &problems);
            sendJson(res, withProblems(*store.active(), problems), 201);
        }));
        // Creates or regenerates a group (its outputs keep their NDI names).
        s.Put(R"(/api/walls/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    const WallConfig* cur = l.findWall(id);
                    WallConfig w = cur ? *cur : WallConfig{};
                    from_json(body, w);
                    w.id = id;
                    applyWall(l, w);
                    return true;
                },
                &problems);
            sendJson(res, withProblems(*store.active(), problems));
        }));
        // Changes a group's name, fallback image or `fit` without regenerating its outputs.
        s.Patch(R"(/api/walls/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            bool ok = store.mutateActive([&](Layout& l) {
                for (auto& w : l.walls)
                    if (w.id == id) {
                        w.name = body.value("name", w.name);
                        w.fallbackImage = body.value("fallbackImage", w.fallbackImage);
                        // How streams go into its slots when their shapes differ: stretch, fit or fill.
                        if (body.contains("fit") && body["fit"].is_string()) {
                            std::string fit = body["fit"].get<std::string>();
                            w.fit = fit == "fit" ? ScaleMode::Fit : fit == "fill" ? ScaleMode::Fill : ScaleMode::Stretch;
                            for (auto& src : l.sources)
                                if (src.group == w.id && src.slot > 0) src.fit = w.fit;
                        }
                        return true;
                    }
                return false;
            });
            if (!ok) return sendError(res, 404, "no such wall group");
            sendJson(res, *store.active()->findWall(id));
        }));
        // Moves a whole group without regenerating it: {x, y}.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/move)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            if (const WallConfig* w = store.active()->findWall(id); w && !w->output.empty())
                return sendError(res, 409, "the group '" + id + "' is the output '" + w->output + "': it is where that output's crop is (PATCH /api/outputs/" + w->output + ")");
            bool ok = store.mutateActive([&](Layout& l) {
                const WallConfig* w = l.findWall(id);
                return w && moveWall(l, id, body.value("x", w->x), body.value("y", w->y));
            });
            if (!ok) return sendError(res, 404, "no such wall group");
            sendJson(res, *store.active());
        }));
        // Forgets a group. ?outputs=delete also removes its outputs; by default they stay as standalone outputs.
        s.Delete(R"(/api/walls/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            bool drop = req.get_param_value("outputs") == "delete";
            bool ok = store.mutateActive([&](Layout& l) { return removeWall(l, id, drop); });
            if (!ok) return sendError(res, 404, "no such wall group");
            sendJson(res, {{"deleted", id}});
        }));
        // ---- group content: presets per wall group, or one NDI stream on a group ----
        s.Get(R"(/api/walls/([A-Za-z0-9_\-]+)/presets)", guard([this](const httplib::Request& req, httplib::Response& res) {
            auto l = store.active();
            const WallConfig* w = l->findWall(req.matches[1]);
            if (!w) return sendError(res, 404, "no such wall group");
            sendJson(res, {{"group", w->id}, {"activePreset", w->activePreset}, {"presets", w->presets}});
        }));
        // Saves what the group shows now as a preset {name}; the same name overwrites it.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/presets)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            std::string pid;
            store.mutateActive([&](Layout& l) {
                pid = saveGroupPreset(l, id, body.value("name", ""));
                return !pid.empty();
            });
            if (pid.empty()) return sendError(res, 404, "no such wall group");
            for (auto& p : store.active()->findWall(id)->presets)
                if (p.id == pid) return sendJson(res, p, 201);
            sendError(res, 500, "preset not saved");
        }));
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/presets/([A-Za-z0-9_\-]+)/recall)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1], pid = req.matches[2];
            json body = parseBody(req);
            auto l = store.active();
            const WallConfig* w = l->findWall(id);
            if (!w) return sendError(res, 404, "no such wall group");
            if (std::none_of(w->presets.begin(), w->presets.end(), [&](auto& p) { return p.id == pid; }))
                return sendError(res, 404, "no such preset in group '" + id + "'");
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms, wallBounds(*w));
            std::vector<std::string> problems;
            store.mutateActive([&](Layout& lay) { return recallGroupPreset(lay, id, pid); }, &problems);
            sendJson(res, withProblems({{"group", id}, {"recalled", pid}, {"transitionMs", ms}}, problems));
        }));
        s.Delete(R"(/api/walls/([A-Za-z0-9_\-]+)/presets/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1], pid = req.matches[2];
            bool ok = store.mutateActive([&](Layout& l) { return deleteGroupPreset(l, id, pid); });
            if (!ok) return sendError(res, 404, "no such wall group or preset");
            sendJson(res, {{"deleted", pid}});
        }));
        // Fills the group with one NDI stream: {"ndiName": "PC (Camera 1)", "transitionMs": 500}.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/show)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            std::string ndiName = body.value("ndiName", "");
            if (ndiName.empty()) return sendError(res, 400, "ndiName is required (use /clear to blank a group)");
            const WallConfig* w = store.active()->findWall(id);
            if (!w) return sendError(res, 404, "no such wall group");
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms, wallBounds(*w));
            store.mutateActive([&](Layout& l) { return showOnGroup(l, id, ndiName); });
            sendJson(res, {{"group", id}, {"showing", ndiName}, {"transitionMs", ms}});
        }));
        // Restarts every video the group shows, together, from the first frame.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/restart)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            auto l = store.active();
            if (!l->findWall(id)) return sendError(res, 404, "no such wall group");
            json restarted = json::array();
            for (auto& src : l->sources)
                if (src.group == id && src.type == SourceType::Video) eng().restartVideo(src.id), restarted.push_back(src.id);
            sendJson(res, {{"group", id}, {"restarted", restarted}});
        }));
        // Removes the group's content (it then shows whatever lies under it, usually the background).
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/clear)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            const WallConfig* w = store.active()->findWall(id);
            if (!w) return sendError(res, 404, "no such wall group");
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms, wallBounds(*w));
            store.mutateActive([&](Layout& l) { return showOnGroup(l, id, ""); });
            sendJson(res, {{"group", id}, {"cleared", true}, {"transitionMs", ms}});
        }));

        // ---- Mosaic Receiver distribution ----
        s.Get("/api/receiver/package", guard([this](const httplib::Request&, httplib::Response& res) { sendJson(res, receiverPackage()); }));
        s.Get(R"(/api/receiver/files/([A-Za-z0-9_.\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string name = req.matches[1];
            auto& names = receiverFileNames();
            if (std::find(names.begin(), names.end(), name) == names.end()) return sendError(res, 404, "not a receiver file");
            auto path = binDir / name;
            std::error_code ec;
            auto size = std::filesystem::file_size(path, ec);
            if (ec) return sendError(res, 404, "the receiver isn't built on this machine");
            auto in = std::make_shared<std::ifstream>(path, std::ios::binary);
            res.set_content_provider(static_cast<size_t>(size), "application/octet-stream", [in](size_t offset, size_t length, httplib::DataSink& sink) {
                std::vector<char> buf(std::min<size_t>(length, 1 << 20));
                in->seekg(static_cast<std::streamoff>(offset));
                in->read(buf.data(), static_cast<std::streamsize>(buf.size()));
                return sink.write(buf.data(), static_cast<size_t>(in->gcount()));
            });
        }));

        // ---- media: image files for image sources (data/media) ----
        s.Get("/api/media", guard([this](const httplib::Request&, httplib::Response& res) {
            json files = json::array();
            std::error_code ec;
            for (auto& e : std::filesystem::directory_iterator(canvases.mediaDir(), ec)) {
                std::string name = utf8(e.path().filename());
                if (e.is_regular_file(ec) && !mediaKind(name).empty())
                    files.push_back({{"name", name}, {"bytes", e.file_size(ec)}, {"kind", mediaKind(name)}});
            }
            std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a["name"] < b["name"]; });
            sendJson(res, {{"files", files}, {"folder", utf8(std::filesystem::absolute(canvases.mediaDir()))}});
        }));
        // Upload: the raw file as the body, ?name=clip.mp4. Written to disk as it arrives, so
        // multi-gigabyte (8K) videos don't need the memory. The same name replaces the file.
        s.Post("/api/media", [this](const httplib::Request& req, httplib::Response& res, const httplib::ContentReader& content) {
            std::string name = mediaName(req.get_param_value("name"));
            if (name.empty()) return sendError(res, 400, "name must be an image (.png .jpg .bmp .gif) or video (.mp4 .mov .m4v) file name");
            // ?playlist=<folder>: into that playlist (videos only); the folder is made if it's new.
            std::string folder = req.get_param_value("playlist");
            if (!folder.empty() && (!safeFolderName(folder) || !isVideoName(name))) return sendError(res, 400, "a playlist takes videos (.mp4 .mov .m4v), and its name has no / \\ : * ? \" < > |");
            std::error_code dirEc;
            if (!folder.empty()) std::filesystem::create_directories(canvases.mediaDir() / pathFromUtf8(folder), dirEc);
            auto path = folder.empty() ? canvases.mediaDir() / name : canvases.mediaDir() / pathFromUtf8(folder) / name;
            auto tmp = path;
            tmp += ".part";
            uint64_t bytes = 0;
            const uint64_t limit = isVideoName(name) ? UINT64_MAX : 64ull * 1024 * 1024;
            bool ok = true;
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                if (!out) return sendError(res, 500, "cannot write to the media folder");
                ok = content([&](const char* data, size_t len) {
                    bytes += len;
                    if (bytes > limit) return false;
                    out.write(data, static_cast<std::streamsize>(len));
                    return static_cast<bool>(out);
                });
                ok = ok && static_cast<bool>(out);
            }
            std::error_code ec;
            if (!ok || bytes == 0) {
                std::filesystem::remove(tmp, ec);
                return sendError(res, bytes > limit ? 413 : 400, bytes > limit ? "images can be at most 64 MB" : "the upload was cut off or empty");
            }
            std::filesystem::rename(tmp, path, ec);
            if (ec) return sendError(res, 500, ec.message());
            sendJson(res, {{"name", name}, {"bytes", bytes}, {"kind", isVideoName(name) ? "video" : "image"}}, 201);
        });
        // A video from a YouTube link, downloaded into the media folder by the media server itself
        // (yt-dlp, which has to be installed there). POST {url, quality: best | compatible,
        // playlist: a playlist folder, optional} queues it: 202 with the job. GET lists the jobs
        // with their progress, and says whether yt-dlp is there. DELETE /{id} cancels one.
        s.Get("/api/media/downloads", guard([this](const httplib::Request&, httplib::Response& res) { sendJson(res, downloads.status()); }));
        s.Post("/api/media/downloads", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string folder = body.value("playlist", ""), error;
            if (!folder.empty() && !safeFolderName(folder)) return sendError(res, 400, "a playlist's name has no / \\ : * ? \" < > |");
            int id = downloads.start(body.value("url", ""), body.value("quality", "best"), folder, error);
            if (!id) return sendError(res, error.rfind("yt-dlp isn't", 0) == 0 ? 409 : 400, error);
            json status = downloads.status();
            for (auto& j : status["jobs"])
                if (j.value("id", 0) == id) return sendJson(res, j, 202);
            sendError(res, 500, "the download wasn't queued");
        }));
        s.Delete(R"(/api/media/downloads/(\d+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            if (!downloads.cancel(std::stoi(req.matches[1]))) return sendError(res, 404, "no such download running");
            sendJson(res, {{"cancelled", std::stoi(req.matches[1])}});
        }));
        // The file itself, streamed from disk (videos can be gigabytes).
        s.Get(R"(/api/media/([^/]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string name = req.matches[1];
            if (!safeMediaName(name)) return sendError(res, 404, "no such file");
            auto path = canvases.mediaDir() / pathFromUtf8(name);
            std::error_code ec;
            auto size = std::filesystem::file_size(path, ec);
            if (name.empty() || ec) return sendError(res, 404, "no such file");
            auto in = std::make_shared<std::ifstream>(path, std::ios::binary);
            res.set_content_provider(static_cast<size_t>(size), mediaType(name), [in](size_t offset, size_t length, httplib::DataSink& sink) {
                std::vector<char> buf(std::min<size_t>(length, 1 << 20));
                in->seekg(static_cast<std::streamoff>(offset));
                in->read(buf.data(), static_cast<std::streamsize>(buf.size()));
                return sink.write(buf.data(), static_cast<size_t>(in->gcount()));
            });
        }));
        s.Delete(R"(/api/media/([^/]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string name = req.matches[1];
            std::error_code ec;
            if (!safeMediaName(name) || !std::filesystem::remove(canvases.mediaDir() / pathFromUtf8(name), ec)) return sendError(res, 404, "no such file");
            sendJson(res, {{"deleted", name}});
        }));

        // ---- endpoints: receiving PCs and which output goes on each of their screens ----
        // How far apart this canvas's receiving PCs show the same frames: each Mosaic Receiver
        // reports when recent frames appeared on its first display, on its estimate of the
        // engine's clock (so the PCs' own clocks don't matter, within the network's fastest
        // transit). Median and worst spread over the frames every PC reported, and how far each
        // PC is from the group's average (positive = later).
        auto groupSync = [this](const Layout& l) {
            std::vector<std::pair<std::string, std::map<uint64_t, int64_t>>> pcs;
            {
                std::lock_guard lock(checkinMutex);
                double now = nowSeconds();
                for (auto& e : l.endpoints) {
                    auto it = checkins.find(hostKey(e.host));
                    if (it == checkins.end() || now - it->second.value("time", 0.0) > kEndpointOnlineSeconds) continue;
                    std::map<uint64_t, int64_t> shown;
                    for (auto& p : it->second.value("receiver", json::object()).value("shownAtEngine", json::array()))
                        if (p.is_array() && p.size() == 2) shown[p[0].get<uint64_t>()] = p[1].get<int64_t>();
                    if (!shown.empty()) pcs.emplace_back(e.name.empty() ? e.host : e.name, std::move(shown));
                }
            }
            json out = {{"pcs", pcs.size()}};
            if (pcs.size() < 2) return out;
            std::vector<double> spreads;
            std::vector<double> offsetSum(pcs.size(), 0);
            for (auto& [fid, t0] : pcs[0].second) {
                std::vector<int64_t> ts{t0};
                for (size_t k = 1; k < pcs.size(); ++k) {
                    auto f = pcs[k].second.find(fid);
                    if (f == pcs[k].second.end()) break;
                    ts.push_back(f->second);
                }
                if (ts.size() != pcs.size()) continue;
                auto [lo, hi] = std::minmax_element(ts.begin(), ts.end());
                spreads.push_back((*hi - *lo) / 1000.0);
                double mean = 0;
                for (auto t : ts) mean += double(t);
                mean /= double(ts.size());
                for (size_t k = 0; k < ts.size(); ++k) offsetSum[k] += (double(ts[k]) - mean) / 1000.0;
            }
            out["frames"] = spreads.size();
            if (spreads.empty()) return out;
            json per = json::array();
            for (size_t k = 0; k < pcs.size(); ++k) per.push_back({{"name", pcs[k].first}, {"offsetMs", std::round(offsetSum[k] / double(spreads.size()) * 10) / 10}});
            std::vector<double> sorted = spreads;
            std::sort(sorted.begin(), sorted.end());
            out["spreadMs"] = std::round(sorted[sorted.size() / 2] * 10) / 10;
            out["maxMs"] = std::round(sorted.back() * 10) / 10;
            out["perPc"] = per;
            return out;
        };
        s.Get("/api/endpoints", guard([this, groupSync](const httplib::Request&, httplib::Response& res) {
            auto l = store.active();
            auto discovered = eng().discoveredNdiSources();
            json list = json::array(), unassigned = json::array();
            std::set<std::string> known;
            for (auto& e : l->endpoints) {
                list.push_back(endpointView(*l, e, discovered));
                known.insert(hostKey(e.host));
            }
            // PCs set up on other canvases: theirs, so not offered here as new.
            json elsewhere = json::array();
            for (auto& other : store.running()) {
                if (other->id == l->id) continue;
                for (auto& e : other->endpoints)
                    if (known.insert(hostKey(e.host)).second) elsewhere.push_back({{"host", e.host}, {"name", e.name}, {"layout", other->name.empty() ? other->id : other->name}});
            }
            {
                // PCs that checked in recently but aren't set up as endpoints yet.
                std::lock_guard lock(checkinMutex);
                double now = nowSeconds();
                for (auto& [key, c] : checkins)
                    if (!known.count(key) && now - c.value("time", 0.0) < 600)
                        unassigned.push_back({{"host", c.value("host", key)},
                                              {"address", c.value("address", "")},
                                              {"dashboardPort", c.value("dashboardPort", 8080)},
                                              {"screens", c.value("screens", json::array())},
                                              {"online", now - c.value("time", 0.0) < kEndpointOnlineSeconds}});
            }
            sendJson(res, {{"endpoints", list}, {"unassigned", unassigned}, {"elsewhere", elsewhere}, {"groupSync", groupSync(*l)}, {"engineHost", machine},
                           {"receiverVersion", receiverPackage()["version"]}});
        }));
        s.Post("/api/endpoints", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string newId;
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    Endpoint e;
                    from_json(body, e);
                    std::string base = idFromName(e.name.empty() ? e.host : e.name);
                    if (base.empty()) base = "endpoint";
                    newId = base;
                    for (int k = 2; std::any_of(l.endpoints.begin(), l.endpoints.end(), [&](auto& x) { return x.id == newId; }); ++k)
                        newId = base + "-" + std::to_string(k);
                    e.id = newId;
                    l.endpoints.push_back(e);
                    return true;
                },
                &problems);
            auto l = store.active();
            for (auto& e : l->endpoints)
                if (e.id == newId) return sendJson(res, withProblems(endpointView(*l, e, eng().discoveredNdiSources()), problems), 201);
            sendError(res, 500, "endpoint not saved");
        }));
        // Partial update: {name, host, displays}.
        s.Put(R"(/api/endpoints/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            bool ok = store.mutateActive([&](Layout& l) {
                for (auto& e : l.endpoints)
                    if (e.id == id) {
                        from_json(body, e);
                        e.id = id;
                        return true;
                    }
                return false;
            });
            if (!ok) return sendError(res, 404, "no such endpoint");
            auto l = store.active();
            for (auto& e : l->endpoints)
                if (e.id == id) return sendJson(res, endpointView(*l, e, eng().discoveredNdiSources()));
            sendError(res, 404, "no such endpoint");
        }));
        // Identify: {on: true, minutes: 10} makes every screen of the PC show its number (Windows
        // screen name, and the display it's set up as) instead of its stream; {on: false} ends it.
        // It ends by itself after `minutes` (1-60, 10 by default). Mosaic Receiver only.
        s.Post(R"(/api/endpoints/([A-Za-z0-9_\-]+)/identify)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            auto l = store.active();
            for (auto& e : l->endpoints)
                if (e.id == id) {
                    bool on = body.value("on", true);
                    if (on && e.player != "mosaic") return sendError(res, 400, "identify needs the Mosaic Receiver as the player");
                    {
                        std::lock_guard lock(checkinMutex);
                        if (on) identifyUntil[hostKey(e.host)] = nowSeconds() + 60.0 * std::clamp(body.value("minutes", 10.0), 1.0, 60.0);
                        else identifyUntil.erase(hostKey(e.host));
                    }
                    return sendJson(res, endpointView(*l, e, eng().discoveredNdiSources()));
                }
            sendError(res, 404, "no such endpoint");
        }));
        // Pause for remote support: {on: true, minutes: 30} closes the player on the PC and keeps it
        // closed, so its desktop can be worked on; its dashboard keeps checking in, and {on: false}
        // starts the player again. It ends by itself after `minutes` (1-240, 30 by default).
        s.Post(R"(/api/endpoints/([A-Za-z0-9_\-]+)/pause)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            bool on = body.value("on", true);
            double minutes = std::clamp(body.value("minutes", 30.0), 1.0, 240.0);
            auto l = store.active();
            for (auto& e : l->endpoints)
                if (e.id == id) {
                    std::string name = e.name.empty() ? e.host : e.name;
                    {
                        std::lock_guard lock(checkinMutex);
                        auto it = checkins.find(hostKey(e.host));
                        if (on && (it == checkins.end() || !it->second.value("canPause", false)))
                            return sendError(res, 409, name + (it == checkins.end() ? " hasn't checked in since the engine started, so it can't be stopped from here" : " can't be stopped from here yet: update that PC first"));
                        const std::string key = hostKey(e.host);
                        startOnceStopped.erase(key);
                        auto p = pausedUntil.find(key);
                        const bool stopping = p != pausedUntil.end() && p->second > nowSeconds() && it != checkins.end() && !it->second.value("paused", false) &&
                                              nowSeconds() - it->second.value("time", 0.0) < kEndpointOnlineSeconds;
                        if (on) pausedUntil[key] = nowSeconds() + 60.0 * minutes;
                        else if (stopping) p->second = std::min(p->second, nowSeconds() + 20), startOnceStopped.insert(key);
                        else pausedUntil.erase(key);
                        savePaused();
                    }
                    history.event("receiver", name, on ? name + " stopped for remote support, for " + std::to_string(static_cast<int>(std::round(minutes))) + " min at most" : name + " started again after remote support", nowSeconds());
                    return sendJson(res, endpointView(*l, e, eng().discoveredNdiSources()));
                }
            sendError(res, 404, "no such endpoint");
        }));
        // Blank: {on: true} switches a PC's screens off (they show black; the PC, its other screens
        // and the streams carry on), {on: false} back on. With "display": N (1 = its first screen)
        // only that screen; without it, all of them. For a monitor that can't be powered down by
        // itself. It stays as set through restarts. Mosaic Receiver only.
        auto blankScreens = [this](const std::string& id, int display, const json& body, httplib::Response& res) {
            bool on = body.value("on", true);
            std::string problem;
            bool ok = store.mutateActive([&](Layout& l) {
                for (auto& e : l.endpoints) {
                    if (e.id != id) continue;
                    if (on && e.player != "mosaic") return problem = "switching a screen off needs the Mosaic Receiver as the player", false;
                    if (display > static_cast<int>(e.displays.size()))
                        return problem = e.name + " has " + std::to_string(e.displays.size()) + " screen(s): no screen " + std::to_string(display), false;
                    for (int i = 0; i < static_cast<int>(e.displays.size()); ++i)
                        if (display <= 0 || i == display - 1) e.displays[static_cast<size_t>(i)].blank = on;
                    return true;
                }
                problem = "no such endpoint";
                return false;
            });
            if (!ok) return sendError(res, problem == "no such endpoint" ? 404 : 400, problem.empty() ? "no such endpoint" : problem);
            auto l = store.active();
            for (auto& e : l->endpoints)
                if (e.id == id) return sendJson(res, endpointView(*l, e, eng().discoveredNdiSources()));
            sendError(res, 404, "no such endpoint");
        };
        s.Post(R"(/api/endpoints/([A-Za-z0-9_\-]+)/blank)", guard([blankScreens](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            blankScreens(req.matches[1], body.value("display", 0), body, res);
        }));
        s.Post(R"(/api/endpoints/([A-Za-z0-9_\-]+)/displays/([0-9]{1,3})/blank)", guard([blankScreens](const httplib::Request& req, httplib::Response& res) {
            int n = std::stoi(req.matches[2]);
            if (n < 1) return sendError(res, 400, "screens are numbered from 1");
            blankScreens(req.matches[1], n, parseBody(req), res);
        }));
        s.Delete(R"(/api/endpoints/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            bool ok = store.mutateActive([&](Layout& l) {
                auto n = l.endpoints.size();
                std::erase_if(l.endpoints, [&](auto& e) { return e.id == id; });
                return l.endpoints.size() != n;
            });
            if (!ok) return sendError(res, 404, "no such endpoint");
            sendJson(res, {{"deleted", id}});
        }));
        // A receiving PC's dashboard calls this every few seconds with its screens and what each
        // panel plays: {host, version, screens: [...], panels: [{index, screen, playing, reachable}]}.
        // The reply is its assignment (endpoint null = not set up; it then leaves its panels alone).
        s.Post("/api/endpoints/checkin", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string host = body.value("host", "");
            if (host.empty()) return sendError(res, 400, "host is required");
            body["time"] = nowSeconds();
            body["address"] = req.remote_addr;
            {
                std::lock_guard lock(checkinMutex);
                checkins[hostKey(host)] = body;
                if (body.value("paused", false) && startOnceStopped.erase(hostKey(host))) {
                    pausedUntil.erase(hostKey(host));
                    savePaused();
                }
            }
            const json package = receiverPackageFor(hostKey(host), body);
            // The PC belongs to the first canvas whose layout lists it (receiver groups per canvas).
            auto running = store.running();
            for (auto& l : running)
                for (auto& e : l->endpoints)
                    if (hostKey(e.host) == hostKey(host))
                        return sendJson(res, {{"endpoint", {{"id", e.id}, {"name", e.name}, {"player", e.player}, {"flashTest", e.flashTest}, {"plainScaling", e.plainScaling}, {"compensate", e.compensate}, {"ndiReceive", e.ndiReceive}, {"bufferMs", l->receiverBufferMs}, {"identify", identifyLeft(e.host) > 0}, {"pausedSeconds", pausedLeft(e.host)}}},
                                              {"layout", l->id},
                                              {"engineHost", machine},
                                              {"receiverPackage", package},
                                              {"update", updateForEndpoints()},
                                              {"displays", endpointDisplays(*l, e, eng().discoveredNdiSources())}});
            sendJson(res, {{"endpoint", nullptr}, {"layout", running.front()->id}, {"engineHost", machine}, {"displays", json::array()},
                           {"receiverPackage", package}, {"update", updateForEndpoints()}});
        }));

        // ---- updates: the media server (git pull + rebuild, update.ps1) and every receiving PC ----
        // GET: versions and the last update's outcome. POST {target: all | receivers | server}:
        // receiving PCs get the request at their next check-in (git pull, restart; the receiver
        // follows from the engine), and ~15 s later, once they have it, the media server updates
        // itself: the engine and editor stop for a minute or two while they rebuild.
        s.Get("/api/system/update", guard([this](const httplib::Request&, httplib::Response& res) {
            json request;
            {
                std::lock_guard lock(updateMutex);
                request = updateRequest;
            }
            json pcs = json::array();
            std::map<std::string, std::string> names;
            for (auto& l : store.running())
                for (auto& e : l->endpoints) names.emplace(hostKey(e.host), e.name);
            {
                std::lock_guard lock(checkinMutex);
                double now = nowSeconds();
                for (auto& [key, c] : checkins) {
                    if (now - c.value("time", 0.0) > 3600) continue;
                    pcs.push_back({{"host", c.value("host", key)},
                                   {"name", names.count(key) ? names[key] : c.value("host", key)},
                                   {"online", now - c.value("time", 0.0) < kEndpointOnlineSeconds},
                                   {"version", c.value("appVersion", "")},
                                   {"receiverVersion", c.value("receiverVersion", "")},
                                   {"update", c.value("update", json::object())}});
                }
            }
            sendJson(res, {{"server", {{"host", machine}, {"version", gitVersion(appDir)}, {"lastUpdate", lastUpdateResult(appDir)}, {"canUpdate", !appDir.empty()}}},
                           {"receiverVersion", receiverPackage()["version"]},
                           {"request", request},
                           {"endpoints", pcs},
                           {"now", nowSeconds()}});
        }));
        s.Post("/api/system/update", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string target = body.value("target", "all");
            if (target != "all" && target != "receivers" && target != "server") return sendError(res, 400, "target is all, receivers or server");
            bool server = target != "receivers";
            if (server && appDir.empty()) return sendError(res, 409, "can't update the media server: the engine isn't running from the video-wall-control folder");
            json reply;
            {
                std::lock_guard lock(updateMutex);
                updateRequest = {{"id", updateRequest.value("id", 0) + 1}, {"requestedAt", nowSeconds()}, {"target", target}};
                saveUpdateRequest();
                reply = updateRequest;
            }
            if (server) {
                int delay = target == "all" ? 15 : 1;
                reply["serverStartsIn"] = delay;
                std::thread([this, delay] {
                    std::this_thread::sleep_for(std::chrono::seconds(delay));
                    std::string error;
                    if (!startServerUpdate(appDir, error)) {
                        std::cerr << "[update] " << error << "\n";
                        std::lock_guard lock(updateMutex);
                        updateRequest["serverError"] = error;
                        saveUpdateRequest();
                    } else {
                        std::cerr << "[update] update.ps1 started; the engine stops for the rebuild\n";
                    }
                }).detach();
            }
            sendJson(res, reply, 202);
        }));

        // ---- one-call summary for control systems ----
        // ---- arrangements: a group's area divided into slots, one stream each ----
        // {"arrangement": "quad", "streams": ["PC (Cam 1)", ...]} or "slots": [{"ndiName" | "playlist" | "video"}, ...]
        // in slot order. Without streams / slots, the slots keep what they played.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/arrange)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            const WallConfig* w = store.active()->findWall(id);
            if (!w) return sendError(res, 404, "no such wall group");
            std::string arrangement = body.value("arrangement", "");
            if (arrangement.empty()) return sendError(res, 400, "arrangement is required (GET /api/control lists each group's)");
            std::vector<SlotContent> content;
            const char* key = body.contains("slots") ? "slots" : body.contains("streams") ? "streams" : nullptr;
            if (key) {
                if (!body.at(key).is_array()) return sendError(res, 400, std::string(key) + " must be a list");
                for (auto& item : body.at(key)) {
                    SlotContent c;
                    if (std::string why = slotContentFrom(item, c); !why.empty()) return sendError(res, 400, why);
                    content.push_back(c);
                }
            }
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms, wallBounds(*w));
            std::string error;
            bool ok = store.mutateActive([&](Layout& l) { return arrangeGroup(l, id, arrangement, key ? &content : nullptr, error); });
            if (!ok) return sendError(res, 400, error);
            sendJson(res, groupControl(*store.active(), *store.active()->findWall(id)));
        }));
        // One slot (1..N) of the group's arrangement: {"ndiName" | "playlist" | "video"}; {} empties it.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/slots/([0-9]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            int slot = std::stoi(std::string(req.matches[2]).substr(0, 4));
            json body = parseBody(req);
            const WallConfig* w = store.active()->findWall(id);
            if (!w) return sendError(res, 404, "no such wall group");
            SlotContent c;
            if (std::string why = slotContentFrom(body, c); !why.empty()) return sendError(res, 400, why);
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms, wallBounds(*w));
            std::string error;
            bool ok = store.mutateActive([&](Layout& l) { return setGroupSlot(l, id, slot, c, error); });
            if (!ok) return sendError(res, 400, error);
            sendJson(res, groupControl(*store.active(), *store.active()->findWall(id)));
        }));
        // {"on": false}: the group's content is put aside and it shows what's under it (the rest
        // of the mosaic, the background). {"on": true}: its content comes back.
        s.Post(R"(/api/walls/([A-Za-z0-9_\-]+)/content)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            const WallConfig* w = store.active()->findWall(id);
            if (!w) return sendError(res, 404, "no such wall group");
            if (!body.contains("on") || !body.at("on").is_boolean()) return sendError(res, 400, "on (true or false) is required");
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms, wallBounds(*w));
            std::string error;
            bool ok = store.mutateActive([&](Layout& l) { return setGroupContentOn(l, id, body.at("on").get<bool>(), error); });
            if (!ok) return sendError(res, 400, error);
            sendJson(res, groupControl(*store.active(), *store.active()->findWall(id)));
        }));
        // ---- background: one stream under the whole canvas ----
        s.Get("/api/background", guard([this](const httplib::Request&, httplib::Response& res) { sendJson(res, backgroundControl(*store.active())); }));
        // {"on": true, "ndiName" | "playlist" | "video" | "effect": ...}: what it plays (optional: without
        // it, only switched on or off, keeping the stream chosen before).
        s.Post("/api/background", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            SlotContent c;
            if (std::string why = slotContentFrom(body, c); !why.empty()) return sendError(res, 400, why);
            bool on = body.value("on", true);
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms);
            std::string error;
            bool ok = store.mutateActive([&](Layout& l) { return setBackground(l, on, c.empty() ? nullptr : &c, error); });
            if (!ok) return sendError(res, 400, error);
            sendJson(res, backgroundControl(*store.active()));
        }));
        // ---- celebration: a touchdown across every screen of every canvas ----
        s.Get("/api/celebrate", guard([this](const httplib::Request&, httplib::Response& res) { sendJson(res, celebrationStatus()); }));
        // {"word", "name", "color": "#e31837", "logo": base64 PNG or JPEG, "ball", "direction": "left"|"right",
        //  "seconds", "startInMs", "canvases": ["canvas-1"]}, all optional. One already playing carries
        //  on (a second press is not a second touchdown). "at" (checks): stands still at that second.
        s.Post("/api/celebrate", guard([this](const httplib::Request& req, httplib::Response& res) {
            const json body = parseBody(req);
            CelebrationRequest q;
            auto text = [&](const char* key, const std::string& fallback, size_t most) {
                std::string v = body.value(key, fallback);
                size_t cut = v.size();
                for (size_t i = 0, n = 0; i < v.size(); ++i)
                    if ((static_cast<unsigned char>(v[i]) & 0xC0) != 0x80 && ++n > most) {
                        cut = i;
                        break;
                    }
                return v.substr(0, cut);
            };
            q.word = text("word", "TOUCHDOWN", 16);
            q.name = text("name", "", 32);
            if (q.word.empty()) return sendError(res, 400, "word can't be empty");
            if (std::string c = body.value("color", ""); !c.empty()) {
                if (c.size() != 7 || c[0] != '#' || c.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return sendError(res, 400, "color is #rrggbb");
                for (int k = 0; k < 3; ++k) q.color[k] = std::stoi(c.substr(1 + 2 * k, 2), nullptr, 16) / 255.f;
            }
            q.ball = body.value("ball", true);
            q.toRight = body.value("direction", "right") != "left";
            q.seconds = std::clamp(body.value("seconds", q.seconds), 4.0, 20.0);
            q.holdAt = body.value("at", -1.0);
            if (std::string b64 = body.value("logo", ""); !b64.empty()) {
                if (b64.size() > 3'000'000) return sendError(res, 413, "the logo is larger than 2 MB");
                q.logo = decodeBase64(b64);
            }
            const int wait = std::clamp(body.value("startInMs", 0), 0, 60000);
            std::set<std::string> only;
            if (body.contains("canvases"))
                for (auto& c : body.at("canvases")) only.insert(c.get<std::string>());

            const auto now = Clock::now();
            std::lock_guard lock(celebrationMutex);
            if (celebration && !celebration->over(now) && q.holdAt < 0) {
                json st = statusOf(celebration.get());
                st["started"] = false;
                return sendJson(res, st);
            }
            std::string error;
            // A moment ahead, so that every canvas has most of the pictures and they begin on the same tick.
            auto next = makeCelebration(q, now, error);
            if (!next) return sendError(res, 400, "logo: " + error);
            const auto start = std::max(now + std::chrono::milliseconds(wait), Clock::now() + std::chrono::milliseconds(300));
            std::const_pointer_cast<Celebration>(next)->start = start;
            int screens = 0, playing = 0;
            for (auto& [id, run] : canvases.all()) {
                if (!run || !run->engine || run->engine->failed() || (!only.empty() && !only.count(id))) continue;
                run->engine->celebrate(next);
                ++playing;
                if (auto l = store.snapshot(id)) screens += static_cast<int>(celebrationScreens(*l).size());
            }
            celebration = next;
            json st = statusOf(next.get());
            st.update({{"started", true}, {"canvases", playing}, {"screens", screens}});
            sendJson(res, st);
        }));
        s.Delete("/api/celebrate", guard([this](const httplib::Request&, httplib::Response& res) {
            std::lock_guard lock(celebrationMutex);
            celebration.reset();
            for (auto& [id, run] : canvases.all())
                if (run && run->engine) run->engine->celebrate(nullptr);
            sendJson(res, statusOf(nullptr));
        }));
        // The animated backgrounds, and their code, which the editor draws its previews with (WebGL).
        s.Get("/api/effects", guard([](const httplib::Request&, httplib::Response& res) {
            json list = json::array();
            for (auto& e : effects::all()) {
                EffectLook own;
                own.colors.assign(e.colors.begin(), e.colors.end());
                json look = own;
                list.push_back({{"id", e.id}, {"name", e.name}, {"about", e.about}, {"colors", look["colors"]}, {"code", e.code}});
            }
            sendJson(res, {{"effects", list}, {"prelude", std::string(effects::kGlslPrelude) + effects::kCommon}, {"entry", effects::kGlslEntry}});
        }));
        // ---- playlists: folders of videos inside the media folder ----
        s.Get("/api/playlists", guard([this](const httplib::Request&, httplib::Response& res) {
            sendJson(res, {{"playlists", playlists(true)}, {"folder", utf8(std::filesystem::absolute(canvases.mediaDir()))}});
        }));
        // {"name": "Game day"}: makes the (empty) folder. Videos go in by upload
        // (POST /api/media?name=clip.mp4&playlist=Game day) or by copying files into the folder.
        s.Post("/api/playlists", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string name = parseBody(req).value("name", "");
            if (!safeFolderName(name)) return sendError(res, 400, "name is required, without / \\ : * ? \" < > |");
            std::error_code ec;
            std::filesystem::create_directories(canvases.mediaDir() / pathFromUtf8(name), ec);
            if (ec) return sendError(res, 500, ec.message());
            sendJson(res, {{"id", name}, {"name", name}, {"videos", 0}, {"files", json::array()}}, 201);
        }));
        // A video of a playlist, or with no file name the whole playlist (the folder and its videos).
        s.Delete(R"(/api/playlists/([^/]+)(?:/([^/]+))?)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string name = req.matches[1], file = req.matches[2];
            if (!safeFolderName(name) || (!file.empty() && !safeMediaName(file))) return sendError(res, 404, "no such playlist or video");
            auto dir = canvases.mediaDir() / pathFromUtf8(name);
            std::error_code ec;
            if (!std::filesystem::is_directory(dir, ec)) return sendError(res, 404, "no such playlist");
            if (!file.empty()) {
                if (!std::filesystem::remove(dir / pathFromUtf8(file), ec)) return sendError(res, 404, "no such video in the playlist");
                return sendJson(res, {{"deleted", file}});
            }
            for (auto& e : std::filesystem::directory_iterator(dir, ec))
                if (!mediaKind(utf8(e.path().filename())).empty() || e.path().extension() == ".part") std::filesystem::remove(e.path(), ec);
            std::filesystem::remove(dir, ec);  // only if nothing else is in it
            sendJson(res, {{"deleted", name}});
        }));

        s.Get("/api/control", guard([this](const httplib::Request&, httplib::Response& res) {
            auto l = store.active();
            std::set<std::string> lost;  // source ids whose NDI stream has no signal
            for (auto& st : eng().sourceStatus())
                if (st.value("signal", "") == "lost") lost.insert(st.value("id", ""));
            json groups = json::array();
            for (auto& w : l->walls) {
                json presets = json::array(), showing = json::array(), noSignal = json::array();
                for (auto& p : w.presets) presets.push_back({{"id", p.id}, {"name", p.name}});
                for (auto& src : l->sources)
                    if (src.group == w.id) {
                        showing.push_back({{"name", src.name}, {"type", toString(src.type)}, {"ndiName", src.ndiName}, {"signal", lost.count(src.id) ? "lost" : "ok"}});
                        if (lost.count(src.id)) noSignal.push_back(src.name);
                    }
                json g = {{"id", w.id},
                          {"name", w.name},
                          {"displays", w.cols * w.rows},
                          {"activePreset", w.activePreset},
                          {"presets", presets},
                          {"showing", showing},
                          {"noSignal", noSignal}};
                g.update(groupControl(*l, w, &lost));
                groups.push_back(g);
            }
            json scenes = json::array(), layouts = json::array();
            for (auto& sc : l->scenes) scenes.push_back({{"id", sc.id}, {"name", sc.name}});
            for (auto& x : store.list()) layouts.push_back({{"id", x.id}, {"name", x.name}, {"active", x.active}});
            json endpoints = json::array();
            auto discovered = eng().discoveredNdiSources();
            for (auto& e : l->endpoints) {
                json v = endpointView(*l, e, discovered);
                int ok = 0;
                for (auto& d : v["displays"]) ok += d.value("ok", false) ? 1 : 0;
                json ep = {{"id", e.id}, {"name", e.name}, {"player", e.player}, {"online", v["online"]}, {"displays", e.displays.size()}, {"displaysOk", ok}};
                // Each screen and whether it's switched off (POST /api/endpoints/:id/displays/:n/blank).
                json screens = json::array();
                int blanked = 0;
                for (auto& d : v["displays"]) {
                    bool blank = d.value("blank", false);
                    blanked += blank ? 1 : 0;
                    screens.push_back({{"display", d.value("index", 0)}, {"name", d.value("label", "")}, {"output", d.value("output", "")}, {"blank", blank}, {"ok", d.value("ok", false)}});
                }
                ep["screens"] = screens;
                ep["displaysBlank"] = blanked;
                ep["paused"] = v["pausedSecondsLeft"].get<double>() > 0;  // stopped for remote support
                ep["blank"] = !e.displays.empty() && blanked == static_cast<int>(e.displays.size());
                if (v.contains("receiver")) {
                    ep["syncSpreadFrames"] = v["receiver"]["spreadMax10s"];
                    ep["screenSpreadMaxMs"] = v["receiver"]["screenSpreadMaxMs"];
                }
                endpoints.push_back(ep);
            }
            sendJson(res, {{"layout", {{"id", l->id}, {"name", l->name}}},
                           {"groups", groups},
                           {"endpoints", endpoints},
                           {"scenes", scenes},
                           {"layouts", layouts},
                           {"background", backgroundControl(*l, &lost)},
                           {"celebration", celebrationStatus()},
                           {"playlists", playlists(false)},
                           {"ndi", {{"available", eng().ndiAvailable()}, {"streams", eng().discoveredNdiSources()}}}});
        }));

        // The single-wall API from before groups: the group "wall".
        s.Get("/api/wall", guard([this](const httplib::Request&, httplib::Response& res) {
            auto l = store.active();
            const WallConfig* w = l->findWall("wall");
            sendJson(res, w ? json(*w) : json(nullptr));
        }));
        s.Put("/api/wall", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    const WallConfig* cur = l.findWall("wall");
                    WallConfig w = cur ? *cur : WallConfig{};
                    from_json(body, w);
                    w.id = "wall";
                    applyWall(l, w);
                    return true;
                },
                &problems);
            sendJson(res, withProblems(*store.active(), problems));
        }));
        s.Delete("/api/wall", guard([this](const httplib::Request&, httplib::Response& res) {
            store.mutateActive([&](Layout& l) { return removeWall(l, "wall", false); });
            sendJson(res, {{"deleted", "wall"}});
        }));

        // ---- scenes: saved source arrangements, recalled with an optional crossfade ----
        s.Get("/api/scenes", guard([this](const httplib::Request&, httplib::Response& res) {
            sendJson(res, {{"scenes", store.active()->scenes}});
        }));
        s.Post("/api/scenes", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string id;
            store.mutateActive([&](Layout& l) {
                id = saveScene(l, body.value("name", ""));
                return true;
            });
            for (auto& sc : store.active()->scenes)
                if (sc.id == id) return sendJson(res, sc, 201);
            sendError(res, 500, "scene not saved");
        }));
        s.Post(R"(/api/scenes/([A-Za-z0-9_\-]+)/recall)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            json body = parseBody(req);
            auto l = store.active();
            if (std::none_of(l->scenes.begin(), l->scenes.end(), [&](auto& sc) { return sc.id == id; }))
                return sendError(res, 404, "no such scene");
            int ms = body.value("transitionMs", 0);
            if (ms > 0) eng().captureForTransition(ms);
            std::vector<std::string> problems;
            store.mutateActive([&](Layout& lay) { return recallScene(lay, id); }, &problems);
            sendJson(res, withProblems({{"recalled", id}, {"transitionMs", ms}}, problems));
        }));
        s.Delete(R"(/api/scenes/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            bool ok = store.mutateActive([&](Layout& l) {
                auto n = l.scenes.size();
                std::erase_if(l.scenes, [&](auto& sc) { return sc.id == id; });
                return l.scenes.size() != n;
            });
            if (!ok) return sendError(res, 404, "no such scene");
            sendJson(res, {{"deleted", id}});
        }));

        // ---- active layout as a whole ----
        s.Get("/api/layout", guard([this](const httplib::Request&, httplib::Response& res) { sendJson(res, *store.active()); }));
        s.Put("/api/layout", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::vector<std::string> problems;
            store.mutateActive(
                [&](Layout& l) {
                    std::string id = l.id;
                    from_json(body, l);
                    l.id = id;
                    return true;
                },
                &problems);
            sendJson(res, withProblems(*store.active(), problems));
        }));

        // ---- canvases: layouts running at once, each on its own render thread ----
        // GET: every canvas (primary first) with its layout, GPU and frame rate, and which one this
        // request is about. POST {name}: a new canvas with a new, empty layout (its own NDI names),
        // or {layout}: run a saved layout as another canvas. DELETE: stop a canvas (its layout stays).
        s.Get("/api/canvases", guard([this](const httplib::Request&, httplib::Response& res) {
            json list = json::array();
            std::string current = store.currentCanvas();
            bool first = true;
            for (auto& [id, run] : canvases.all()) {
                auto l = store.snapshot(id);
                if (!l) continue;
                json c = {{"id", id}, {"layout", l->id}, {"name", l->name}, {"primary", first}, {"current", id == current},
                          {"outputs", l->outputs.size()}, {"endpoints", l->endpoints.size()}, {"frameRate", l->frameRate},
                          {"canvas", {{"width", l->canvas.width}, {"height", l->canvas.height}}}};
                c["running"] = run && run->engine;
                c["gpu"] = run && run->renderer ? run->renderer->deviceName() : "";
                c["gpuIndex"] = run ? run->gpu.load() : -1;
                c["gpuWanted"] = l->gpu;
                c["error"] = !run ? "starting" : run->engine && run->engine->failed() ? run->engine->failure() + " (starting again)" : run->error;
                c["restarts"] = run ? run->restarts : 0;
                if (run && run->engine) c["renderFps"] = run->engine->metrics()["engine"].value("renderFps", 0.0);
                list.push_back(c);
                first = false;
            }
            sendJson(res, {{"canvases", list}, {"current", current}, {"problems", canvases.problems()}});
        }));
        // Video decoders Windows has, per codec, and which are hardware (GPU). Finds out why a
        // video decodes in software (e.g. the AV1 / HEVC Video Extension missing or GPU-less).
        // How NDI|HX inputs (H.264 / H.265 from encoder boxes) are decoded: {"gpuDecode": bool}.
        // And {"evenFrames": bool}: canvases show a stream's frames one after another, a frame or
        // so behind the newest, instead of the newest each time they draw (io/frame_pacer.hpp).
        // "available" is false on an engine without NDI.
        s.Get("/api/system/ndi", guard([this](const httplib::Request&, httplib::Response& res) {
            std::lock_guard lock(engineSettingsMutex);
            sendJson(res, {{"gpuDecode", ndiGpuDecode}, {"evenFrames", ndiEvenFrames}, {"available", canvases.ndi() != nullptr}});
        }));
        s.Put("/api/system/ndi", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::lock_guard lock(engineSettingsMutex);
            ndiGpuDecode = body.value("gpuDecode", ndiGpuDecode);
            ndiEvenFrames = body.value("evenFrames", ndiEvenFrames);
            saveEngineSettings();
            if (NdiSystem* ndi = canvases.ndi()) ndi->setGpuDecode(ndiGpuDecode), ndi->setEvenFrames(ndiEvenFrames);
            sendJson(res, {{"gpuDecode", ndiGpuDecode}, {"evenFrames", ndiEvenFrames}, {"available", canvases.ndi() != nullptr}});
        }));
        // Where the engine's CPU time goes: {cores, machinePercent, enginePercent, threads: [{name,
        // threads, percent}]}, busiest first; "percent" is of one core. Measures for ?ms= (default
        // 1000, 200..5000) before answering. Unnamed threads are grouped by the DLL they started in.
        s.Get("/api/system/cpu", guard([](const httplib::Request& req, httplib::Response& res) {
            int ms = 1000;
            try {
                if (req.has_param("ms")) ms = std::stoi(req.get_param_value("ms"));
            } catch (const std::exception&) {
            }
            CpuUsage u = measureCpu(std::clamp(ms, 200, 5000));
            json threads = json::array();
            for (auto& g : u.groups)
                if (g.percent >= 0.05) threads.push_back({{"name", g.name}, {"threads", g.threads}, {"percent", std::round(g.percent * 10.0) / 10.0}});
            sendJson(res, {{"cores", u.cores},
                           {"machinePercent", u.machinePercent < 0 ? json(nullptr) : json(std::round(u.machinePercent * 10.0) / 10.0)},
                           {"enginePercent", std::round(u.enginePercent * 10.0) / 10.0},
                           {"threads", threads}});
        }));
        // What happened, from the history kept on disk (core/history.hpp). ?kind=events (default) or
        // vitals, ?day=YYYY-MM-DD (default: the latest), ?tail= lines (default 500), ?q= text to
        // look for. {kind, days, day, lines}.
        s.Get("/api/system/history", guard([this](const httplib::Request& req, httplib::Response& res) {
            int tail = 500;
            try {
                if (req.has_param("tail")) tail = std::stoi(req.get_param_value("tail"));
            } catch (const std::exception&) {
            }
            sendJson(res, history.read(req.get_param_value("kind"), req.get_param_value("day"), tail, req.get_param_value("q")));
        }));
        // This PC's log files, to read from anywhere: ?name= one of the listed logs, ?tail= lines
        // (default 400). {logs: [{name, file, bytes, modified}], name, lines}.
        s.Get("/api/system/logs", guard([this](const httplib::Request& req, httplib::Response& res) {
            static const std::vector<std::pair<std::string, std::string>> kLogs = {
                {"engine", "mosaic-engine.log"},          {"engine-earlier", "mosaic-engine-history.log"}, {"watchdog", "mosaic-engine-watchdog.log"},
                {"watchdog-earlier", "mosaic-engine-watchdog.log.1"}, {"update", "update.log"},            {"update-earlier", "update-history.log"},
                {"engine-out", "mosaic-engine.log.out"}};
            json logs = json::array();
            std::string name = req.get_param_value("name");
            std::filesystem::path chosen;
            if (!appDir.empty())
                for (auto& [n, file] : kLogs) {
                    auto p = appDir / "logs" / file;
                    std::error_code ec;
                    if (!std::filesystem::exists(p, ec)) continue;
                    auto when = std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::last_write_time(p, ec) - std::filesystem::file_time_type::clock::now() +
                                                                                 std::chrono::system_clock::now().time_since_epoch())
                                    .count();
                    logs.push_back({{"name", n}, {"file", file}, {"bytes", std::filesystem::file_size(p, ec)}, {"modified", localTimeText(static_cast<double>(when))}});
                    if (n == name) chosen = p;
                }
            int tail = 400;
            try {
                if (req.has_param("tail")) tail = std::stoi(req.get_param_value("tail"));
            } catch (const std::exception&) {
            }
            if (!name.empty() && chosen.empty()) return sendError(res, 404, "no log called '" + name + "' on this PC");
            sendJson(res, {{"logs", logs}, {"name", name}, {"lines", chosen.empty() ? json::array() : tailOfTextFile(chosen, tail)}});
        }));
        s.Get("/api/system/decoders", guard([](const httplib::Request&, httplib::Response& res) {
            json list = json::array();
            for (auto& d : listVideoDecoders()) list.push_back({{"codec", d.codec}, {"name", d.name}, {"hardware", d.hardware}});
            sendJson(res, {{"decoders", list}});
        }));
        // Capture devices (capture cards) on this PC, and the ones open now (shared by every canvas
        // showing them). A source {"type": "capture", "device": name} shows one.
        s.Get("/api/capture", guard([](const httplib::Request&, httplib::Response& res) {
            std::string error;
            json devices = json::array(), open = json::array();
            for (auto& d : listCaptureDevices(error)) devices.push_back({{"name", d.name}, {"kind", d.kind}});
            for (auto& c : captureStatus())
                open.push_back({{"name", c.name}, {"width", c.width}, {"height", c.height}, {"fps", c.fps}, {"viewers", c.viewers}, {"error", c.error}});
            sendJson(res, {{"devices", devices}, {"open", open}, {"error", error}});
        }));
        // This PC's GPUs and the monitors on each (for a canvas's GPU and its display outputs).
        s.Get("/api/gpus", guard([this](const httplib::Request&, httplib::Response& res) {
            json list = json::array();
            for (auto& g : canvases.gpus()) {
                json outs = json::array();
                for (auto& o : g.outputs) {
                    json modes = json::array();
                    for (auto& m : o.modes) modes.push_back({{"width", m.w}, {"height", m.h}, {"refreshHz", m.hz}});
                    outs.push_back({{"name", o.name}, {"id", o.id}, {"label", o.label}, {"x", o.x}, {"y", o.y}, {"width", o.w}, {"height", o.h}, {"refreshHz", o.refreshHz}, {"primary", o.primary},
                                    {"modes", modes}});
                }
                json canvasesOn = json::array();
                for (auto& [id, run] : canvases.all())
                    if (run && (run->gpuLuid && g.luid ? run->gpuLuid == g.luid : run->gpu == g.index)) canvasesOn.push_back(id);
                list.push_back({{"index", g.index}, {"name", g.name}, {"memoryMB", g.memoryMB}, {"outputs", outs}, {"canvases", canvasesOn}});
            }
            sendJson(res, {{"gpus", list}});
        }));
        s.Post("/api/canvases", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            std::string layoutId = body.value("layout", "");
            if (layoutId.empty()) {
                std::string name = body.value("name", "");
                if (name.empty()) return sendError(res, 400, "a new canvas needs a name (or the layout to run)");
                Layout l;
                l.name = name;
                std::string base = idFromName(name);
                if (base.empty()) base = "canvas";
                l.id = base;
                for (int k = 2; store.get(l.id); ++k) l.id = base + "-" + std::to_string(k);
                // Its own NDI names: "Mosaic 2" sends Mosaic_2_01, Mosaic_2_02, ...
                l.ndiPrefix = name;
                auto cur = store.active();
                l.frameRate = cur->frameRate;
                l.canvas = cur->canvas;
                SourceConfig pattern;
                pattern.id = "pattern";
                pattern.name = "Test pattern";
                pattern.rect = {0, 0, l.canvas.width, l.canvas.height};
                l.sources.push_back(pattern);
                store.save(l);
                layoutId = l.id;
            } else if (!store.get(layoutId)) {
                return sendError(res, 404, "no such layout");
            }
            std::string id = store.startCanvas(layoutId);
            if (id.empty()) return sendError(res, 409, "that layout is already on a canvas");
            canvases.sync();
            sendJson(res, {{"id", id}, {"layout", layoutId}, {"problems", canvases.problems()}}, 201);
        }));
        // Tests: the canvas's render thread fails as if its GPU device was lost; it starts again.
        s.Post(R"(/api/canvases/([A-Za-z0-9_\-]+)/simulate-gpu-loss)", guard([this](const httplib::Request& req, httplib::Response& res) {
            auto run = canvases.get(req.matches[1]);
            if (!run || !run->engine) return sendError(res, 404, "no such running canvas");
            run->engine->simulateFailure();
            sendJson(res, {{"simulated", std::string(req.matches[1])}});
        }));
        // Tests: the canvas's render thread stands still for ?seconds= (default 20), as if stuck in Windows.
        s.Post(R"(/api/canvases/([A-Za-z0-9_\-]+)/simulate-hang)", guard([this](const httplib::Request& req, httplib::Response& res) {
            auto run = canvases.get(req.matches[1]);
            if (!run || !run->engine) return sendError(res, 404, "no such running canvas");
            double seconds = 20;
            try {
                if (req.has_param("seconds")) seconds = std::clamp(std::stod(req.get_param_value("seconds")), 1.0, 120.0);
            } catch (...) {}
            run->engine->simulateHang(seconds);
            sendJson(res, {{"held", std::string(req.matches[1])}, {"seconds", seconds}});
        }));
        s.Delete(R"(/api/canvases/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::string id = req.matches[1];
            if (!store.snapshot(id)) return sendError(res, 404, "no such canvas");
            if (!store.stopCanvas(id)) return sendError(res, 409, "the last canvas can't be stopped");
            tlRun.reset();
            canvases.sync();
            sendJson(res, {{"stopped", id}});
        }));

        // ---- saved layouts ----
        s.Get("/api/layouts", guard([this](const httplib::Request&, httplib::Response& res) {
            json list = json::array();
            for (auto& l : store.list())
                list.push_back({{"id", l.id}, {"name", l.name}, {"outputs", l.outputs}, {"active", l.active}, {"running", l.running}});
            sendJson(res, {{"layouts", list}});
        }));
        // ?download=1 sends it as a file (export); POST /api/layouts with the file imports it.
        s.Get(R"(/api/layouts/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            auto l = store.get(req.matches[1]);
            if (!l) return sendError(res, 404, "no such layout");
            sendJson(res, *l);
            if (req.has_param("download"))
                res.set_header("Content-Disposition", "attachment; filename=\"" + l->id + ".json\"");
        }));
        s.Get(R"(/api/layouts/([A-Za-z0-9_\-]+)/history)", guard([this](const httplib::Request& req, httplib::Response& res) {
            json list = json::array();
            for (auto& v : store.history(req.matches[1]))
                list.push_back({{"version", v.version}, {"time", v.time}, {"name", v.name}, {"outputs", v.outputs}});
            sendJson(res, {{"layout", std::string(req.matches[1])}, {"history", list}});
        }));
        s.Post(R"(/api/layouts/([A-Za-z0-9_\-]+)/history/([A-Za-z0-9_\-]+)/restore)", guard([this](const httplib::Request& req, httplib::Response& res) {
            std::vector<std::string> problems;
            if (!store.restore(req.matches[1], req.matches[2], &problems)) return sendError(res, 404, "no such layout version");
            sendJson(res, withProblems({{"restored", std::string(req.matches[2])}, {"layout", std::string(req.matches[1])}}, problems));
        }));
        // Body: a full layout, or {"id","name","fromActive":true} to save a copy of the active one.
        s.Post("/api/layouts", guard([this](const httplib::Request& req, httplib::Response& res) {
            json body = parseBody(req);
            Layout l;
            if (body.value("fromActive", false)) {
                l = *store.active();
                l.id = body.value("id", "");
                l.name = body.value("name", "");
                if (l.id.empty()) l.id = l.name;
            } else {
                l = body.get<Layout>();
            }
            if (sanitizeId(l.id.empty() ? l.name : l.id).empty()) return sendError(res, 400, "layout needs an id or name");
            auto problems = store.save(l);
            normalize(l);
            sendJson(res, withProblems(*store.get(l.id), problems), 201);
        }));
        // Optional body {"transitionMs": N} crossfades (only when the canvas size stays the same).
        s.Post(R"(/api/layouts/([A-Za-z0-9_\-]+)/activate)", guard([this](const httplib::Request& req, httplib::Response& res) {
            if (!store.get(req.matches[1])) return sendError(res, 404, "no such layout");
            int ms = parseBody(req).value("transitionMs", 0);
            bool elsewhere = false;
            for (auto& x : store.list())
                if (x.id == std::string(req.matches[1]) && x.running && !x.active) elsewhere = true;
            if (elsewhere) return sendError(res, 409, "that layout is on another canvas: switch to that canvas instead");
            if (ms > 0) eng().captureForTransition(ms);
            if (!store.activate(req.matches[1], &elsewhere)) return sendError(res, elsewhere ? 409 : 404, elsewhere ? "that layout is on another canvas" : "no such layout");
            sendJson(res, {{"active", std::string(req.matches[1])}});
        }));
        s.Delete(R"(/api/layouts/([A-Za-z0-9_\-]+))", guard([this](const httplib::Request& req, httplib::Response& res) {
            if (!store.remove(req.matches[1])) return sendError(res, 409, "layout not found or currently active");
            sendJson(res, {{"deleted", std::string(req.matches[1])}});
        }));

        // ---- metrics ----
        s.Get("/api/metrics", guard([this](const httplib::Request&, httplib::Response& res) { sendJson(res, eng().metrics()); }));
        // Sound outputs: the PC's sound devices, and each output's level, delay and problems.
        // The outputs themselves are the layout's `audioOutputs` (PUT /api/layout).
        s.Get("/api/audio", guard([this](const httplib::Request&, httplib::Response& res) {
            std::string error;
            json devices = json::array();
            for (auto& d : listAudioDevices(error))
                devices.push_back({{"id", d.id}, {"name", d.name}, {"channels", d.channels}, {"rate", d.rate}, {"default", d.isDefault}});
            json out = eng().audioStatus();
            out["devices"] = devices;
            out["devicesError"] = error;
            // Sound inputs (a capture card's audio, a line in): an output plays one as source "input:<id>".
            std::string inError;
            json inputs = json::array();
            for (auto& d : listAudioInputs(inError)) inputs.push_back({{"id", d.id}, {"name", d.name}, {"channels", d.channels}, {"rate", d.rate}});
            out["inputs"] = inputs;
            out["inputsError"] = inError;
            out["ndiSources"] = eng().discoveredNdiSources();
            // The other canvases' sound outputs: every canvas plays its own, into the same sound
            // devices, so one left on elsewhere is heard mixed in with this canvas's.
            json elsewhere = json::array();
            std::string current = store.currentCanvas();
            for (auto& [id, run] : canvases.all()) {
                auto l = store.snapshot(id);
                if (id == current || !l || l->audioOutputs.empty()) continue;
                elsewhere.push_back({{"canvas", id}, {"name", l->name.empty() ? l->id : l->name}, {"audioOutputs", l->audioOutputs}});
            }
            out["elsewhere"] = elsewhere;
            sendJson(res, out);
        }));

        // Server-sent events: metrics + layout version every 500 ms.
        s.Get("/api/events", [this](const httplib::Request&, httplib::Response& res) {
            res.set_header("Cache-Control", "no-store");
            std::string canvas = store.currentCanvas();
            res.set_chunked_content_provider("text/event-stream", [this, canvas](size_t, httplib::DataSink& sink) {
                while (running && sink.is_writable()) {
                    auto run = canvases.get(canvas);
                    json ev = {{"metrics", run && run->engine ? run->engine->metrics() : json::object()}, {"layoutVersion", store.version()}, {"canvas", canvas}};
                    std::string msg = "data: " + ev.dump() + "\n\n";
                    if (!sink.write(msg.data(), msg.size())) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                }
                sink.done();
                return true;
            });
        });

        // The history: a snapshot of everything every 5 s (its events are written as they happen,
        // the vitals in full every half minute).
        history.event("server", "media server", "the engine started (version " + gitVersion(appDir) + ")", nowSeconds());
        gpuHealth.start();
        if (const char* env = std::getenv("MOSAIC_STALL_SECONDS"); env && std::atof(env) >= 1) stallSeconds = std::atof(env);
        historyThread = std::thread([this, groupSync] {
            nameThread("history");
            auto syncOf = [&](const Layout& l) {
                json g = groupSync(l);
                return g.contains("spreadMs") ? g.value("spreadMs", 0.0) : -1.0;
            };
            for (int tick = 0; running; ++tick) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (tick % 50 != 49) continue;
                try {
                    history.sample(vitalsNow(syncOf));
                } catch (const std::exception& e) {
                    std::cerr << "[history] " << e.what() << "\n";
                }
            }
        });
    }
};

HttpApi::HttpApi(Canvases& canvases, LayoutStore& store, std::filesystem::path uiDir, std::filesystem::path binDir)
    : impl_(std::make_unique<Impl>(canvases, store)) {
    impl_->binDir = std::move(binDir);
    impl_->appDir = findAppDir(impl_->binDir.empty() ? std::filesystem::current_path() : impl_->binDir);
    impl_->loadUpdateRequest();
    impl_->loadPaused();
    impl_->server.new_task_queue = [] { return new httplib::ThreadPool(24); };
    impl_->routes();
    if (std::filesystem::is_directory(uiDir)) impl_->server.set_mount_point("/", uiDir.string());
}

HttpApi::~HttpApi() = default;

bool HttpApi::listen(const std::string& host, int port) { return impl_->server.listen(host, port); }

void HttpApi::stop() {
    impl_->running = false;
    impl_->server.stop();
}

}  // namespace mosaic
