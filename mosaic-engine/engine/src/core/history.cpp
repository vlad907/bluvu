#include "core/history.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>

using nlohmann::json;

namespace mosaic {

namespace {

constexpr int kKeepEventDays = 60, kKeepVitalsDays = 14;

std::tm localTm(double unixTime) {
    std::time_t t = static_cast<std::time_t>(unixTime);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

std::string dayOf(double unixTime) {
    std::tm tm = localTm(unixTime);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return buf;
}

std::string num(double v, int decimals = 0) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// A snapshot's list (an empty one if it isn't there), by reference: byKey() points into it.
const json& listOf(const json& j, const char* key) {
    static const json none = json::array();
    return j.is_object() && j.contains(key) && j[key].is_array() ? j[key] : none;
}

// A list's items by a key ("id", "host", "name"). The list must outlive the result.
std::map<std::string, const json*> byKey(const json& list, const char* key) {
    std::map<std::string, const json*> out;
    if (list.is_array())
        for (auto& x : list)
            if (x.is_object()) out[x.value(key, "")] = &x;
    return out;
}

// A condition that is on or off: an event when it turns on, and one when it turns off again.
// On above `on`, off again below `off` (apart, so a value hovering at the line isn't a stream of events).
void flag(std::vector<json>& out, HistoryState& st, const std::string& key, double value, double on, double off, const std::string& kind,
          const std::string& where, const std::string& onText, const std::string& offText) {
    bool was = st.flags.count(key) > 0;
    if (!was && value >= on) {
        st.flags.insert(key);
        out.push_back({{"kind", kind}, {"where", where}, {"text", onText}});
    } else if (was && value < off) {
        st.flags.erase(key);
        out.push_back({{"kind", kind}, {"where", where}, {"text", offText}});
    }
}

}  // namespace

std::string localTimeText(double unixTime) {
    std::tm tm = localTm(unixTime);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    return buf;
}

double InputRate::add(const std::string& from, double t, int64_t frames) {
    if (from != from_ || (!points_.empty() && (frames < points_.back().second || t <= points_.back().first))) points_.clear();
    from_ = from;
    points_.push_back({t, frames});
    while (points_.size() > 1 && t - points_[1].first >= 60) points_.pop_front();
    double span = t - points_.front().first;
    if (span < 20) return -1;
    return double(frames - points_.front().second) / span;
}

double DrawWatch::add(double t, uint64_t frames, double up) {
    if (up_ < 0 || frames != frames_ || up < up_) since_ = t;
    frames_ = frames;
    up_ = up;
    return t - since_;
}

std::vector<json> deriveEvents(const json& prev, const json& cur, HistoryState& st) {
    std::vector<json> out;
    const double now = cur.value("t", 0.0);
    auto add = [&](const char* kind, const std::string& where, const std::string& text) { out.push_back({{"kind", kind}, {"where", where}, {"text", text}}); };

    // ---- the media server's CPU ----
    if (cur.contains("cpu")) {
        double machine = cur["cpu"].value("machine", 0.0);
        flag(out, st, "cpu", machine, 90, 80, "server", "media server", "the media server's CPU is at " + num(machine) + " %", "the media server's CPU is back to " + num(machine) + " %");
    }

    // ---- the network adapters: the media server's here, each receiving PC's below ----
    auto network = [&](const json& holder, const std::string& key, const std::string& who) {
        if (!holder.contains("net") || !holder["net"].is_object()) return;
        const json& n = holder["net"];
        // Traffic sent to everyone (multicast, broadcast) arriving here: a few megabits is normal
        // (discovery, announcements); tens of megabits is something flooding the network.
        if (n.contains("mcastMbps")) {
            double m = n.value("mcastMbps", 0.0), b = n.value("bcastMbps", 0.0);
            flag(out, st, "flood:" + key, m + b, 20, 8, "network", who,
                 who + " is being sent " + num(m + b) + " Mbit of traffic meant for everyone (multicast " + num(m) + ", broadcast " + num(b) + ")",
                 who + ": traffic meant for everyone is back down to " + num(m + b) + " Mbit");
        }
        double lost = n.value("discards", 0.0) + n.value("errors", 0.0);
        flag(out, st, "netloss:" + key, lost, 20, 1, "network", who,
             who + "'s network adapter discarded " + num(n.value("discards", 0.0)) + " packets and received " + num(n.value("errors", 0.0)) + " damaged since the last reading",
             who + "'s network adapter is no longer discarding packets");
    };
    network(cur, "server", "the media server");

    // ---- graphics cards: too close to their limit, or slowed down to protect themselves ----
    // `limit`: the most the card may run at, as the card itself says (0: it doesn't; then 85 °C,
    // which suits most cards). Cards differ: one built to sit at 86 °C isn't overheating there.
    auto hot = [&](const std::string& key, const char* kind, const std::string& who, const std::string& card, double tempC, double limit) {
        double on = limit > 0 ? limit - 3 : 85, off = limit > 0 ? limit - 7 : 78;
        flag(out, st, "hot:" + key, tempC, on, off, kind, who, card + " is at " + num(tempC) + " °C" + (limit > 0 ? ", close to its limit of " + num(limit) + " °C" : ""),
             card + " is back down to " + num(tempC) + " °C");
    };
    // `pct`: the share of the last ten minutes it was slowed in. A card holding its target
    // temperature is nudged now and then, which is how it is meant to work: an event from 5 %,
    // or at once when the card's own hardware stepped in. Over below 1 %.
    auto slowed = [&](const std::string& key, const std::string& who, const std::string& card, const json& why, double pct, double tempC, double target) {
        std::string reasons;
        bool hardware = false;
        if (why.is_array())
            for (auto& w : why) {
                if (!w.is_string()) continue;
                std::string r = w.get<std::string>();
                reasons += (reasons.empty() ? "" : ", ") + r;
                if (r == "thermal (hardware)" || r == "hardware slowdown") hardware = true;
            }
        flag(out, st, "throttle:" + key, hardware && pct > 0 ? 100.0 : pct, 5, 1, "heat", who,
             card + " was slowed down for " + num(pct, 1) + " % of the last ten minutes (" + (reasons.empty() ? "no reason given" : reasons) + "), at " + num(tempC) + " °C" +
                 (target > 0 ? " (it aims to hold " + num(target) + " °C)" : ""),
             card + " is no longer being slowed down");
    };
    for (auto& g : listOf(cur, "gpus")) {
        std::string card = "the media server's " + g.value("name", "graphics card") + " (card " + num(g.value("index", 0)) + ")";
        std::string key = "server:" + num(g.value("index", 0));
        slowed(key, "media server", card, g.value("throttle", json::array()), g.value("throttledPct", 0.0), g.value("tempC", 0.0), g.value("tempTargetC", 0.0));
        hot(key, "heat", "media server", card, g.value("tempC", 0.0), g.value("tempLimitC", 0.0));
    }

    // ---- inputs ----
    auto was = byKey(listOf(prev, "inputs"), "name");
    for (auto& in : listOf(cur, "inputs")) {
        std::string name = in.value("name", "");
        auto p = was.find(name);
        if (p == was.end()) continue;  // new this time: nothing to compare with
        const json& before = *p->second;
        std::string sig = in.value("signal", ""), sigBefore = before.value("signal", "");
        if (sig != sigBefore && (sig == "lost" || sigBefore == "lost")) add("input", name, sig == "lost" ? name + " lost its signal" : name + " has its signal back");
        int w = in.value("w", 0), h = in.value("h", 0), w0 = before.value("w", 0), h0 = before.value("h", 0);
        if (w > 0 && h > 0 && w0 > 0 && h0 > 0 && (w != w0 || h != h0))
            add("input", name, name + " changed from " + std::to_string(w0) + "x" + std::to_string(h0) + " to " + std::to_string(w) + "x" + std::to_string(h));
        int64_t dropped = in.value("dropped", int64_t{0}) - before.value("dropped", int64_t{0});
        if (dropped > 0) add("input", name, name + ": " + std::to_string(dropped) + " frame" + (dropped == 1 ? "" : "s") + " dropped on the way in");

        // Delivering fewer frames than it says it sends: one event when it starts (under 96 %),
        // one when it's over (98.5 % again), with how long and how low. Not while its signal is lost.
        auto shortOf = st.shortInputs.find(name);
        double got = in.value("got", -1.0), sent = in.value("sent", 0.0);
        if (sig == "lost" || got < 0 || sent <= 0) {
            if (sig == "lost" && shortOf != st.shortInputs.end()) st.shortInputs.erase(shortOf);
        } else if (got < sent * 0.96) {
            if (shortOf == st.shortInputs.end()) {
                st.shortInputs[name] = {now, got};
                add("input", name, name + " is delivering " + num(got, 1) + " of " + num(sent) + " frames a second");
            } else {
                shortOf->second.lowest = std::min(shortOf->second.lowest, got);
            }
        } else if (shortOf != st.shortInputs.end() && got >= sent * 0.985) {
            double secs = now - shortOf->second.since;
            add("input", name, name + " is back to delivering " + num(got, 1) + " frames a second after " + (secs >= 120 ? num(secs / 60) + " min" : num(secs) + " s") + " (lowest " +
                                   num(shortOf->second.lowest, 1) + ")");
            st.shortInputs.erase(shortOf);
        }
    }

    // ---- canvases ----
    auto canvasesBefore = byKey(listOf(prev, "canvases"), "id");
    for (auto& c : listOf(cur, "canvases")) {
        std::string id = c.value("id", ""), name = c.value("name", id);
        auto p = canvasesBefore.find(id);
        const json* before = p == canvasesBefore.end() ? nullptr : p->second;
        std::string error = c.value("error", "");
        if (!error.empty() && (!before || before->value("error", "") != error)) add("canvas", name, name + ": " + error);
        if (before && c.value("restarts", 0) > before->value("restarts", 0))
            add("canvas", name, name + " started again after failing (" + std::to_string(c.value("restarts", 0)) + " time" + (c.value("restarts", 0) == 1 ? "" : "s") + " now)");
        else if (before && c.value("up", 0.0) + 5 < before->value("up", 0.0))
            add("canvas", name, name + " started again");

        // Behind its frame rate: one event when it starts, one when it's over (how long, how low).
        double fps = c.value("fps", 0.0), target = c.value("target", 0.0);
        auto slow = st.slow.find(id);
        // Idle (nobody watching: a few frames a second on purpose) or just out of it: not "behind".
        const bool idling = c.value("idle", false) || (before && before->value("idle", false));
        if (idling) {
            if (slow != st.slow.end()) st.slow.erase(slow);
        } else if (target > 0 && c.value("up", 0.0) > 30 && fps < target * 0.9) {
            if (slow == st.slow.end()) {
                st.slow[id] = {now, fps};
                add("canvas", name, name + " is rendering " + num(fps, 1) + " of " + num(target) + " fps");
            } else {
                slow->second.lowest = std::min(slow->second.lowest, fps);
            }
        } else if (slow != st.slow.end() && fps >= target * 0.95) {
            add("canvas", name, name + " is back at " + num(fps, 1) + " fps after " + num(now - slow->second.since) + " s (lowest " + num(slow->second.lowest, 1) + ")");
            st.slow.erase(slow);
        }

        // How far apart its receiving PCs show the same frame.
        if (c.contains("syncMs")) {
            double ms = c.value("syncMs", 0.0);
            flag(out, st, "sync:" + id, ms, 12, 6, "sync", name, name + ": its receiving PCs show the same frame " + num(ms, 1) + " ms apart",
                 name + ": its receiving PCs are back within " + num(ms, 1) + " ms of each other");
        }

        auto outsBefore = byKey(before ? listOf(*before, "outputs") : listOf(json(), "outputs"), "id");
        int64_t droppedTotal = 0;
        std::vector<std::string> droppedOn, lostOn, gainedOn;
        for (auto& o : listOf(c, "outputs")) {
            auto q = outsBefore.find(o.value("id", ""));
            if (q == outsBefore.end()) continue;
            const json& ob = *q->second;
            std::string oname = o.value("name", o.value("id", ""));
            if (o.value("kind", "") == "display") {
                bool open = o.value("open", false), openBefore = ob.value("open", false);
                if (open != openBefore) add("display", name, open ? name + ": the screen " + oname + " opened" : name + ": the screen " + oname + " closed: " + o.value("error", ""));
                continue;
            }
            int64_t d = o.value("dropped", int64_t{0}) - ob.value("dropped", int64_t{0});
            if (d > 0) {
                droppedTotal += d;
                droppedOn.push_back(oname);
            }
            int conn = o.value("conn", -1), connBefore = ob.value("conn", -1);
            if (conn >= 0 && connBefore >= 0 && conn < connBefore) lostOn.push_back(oname);
            if (conn >= 0 && connBefore >= 0 && conn > connBefore) gainedOn.push_back(oname);
        }
        auto names = [](const std::vector<std::string>& v) {
            std::string s;
            for (size_t i = 0; i < v.size() && i < 4; ++i) s += (i ? ", " : "") + v[i];
            if (v.size() > 4) s += " and " + std::to_string(v.size() - 4) + " more";
            return s;
        };
        if (droppedTotal > 0) add("output", name, name + ": " + std::to_string(droppedTotal) + " frame" + (droppedTotal == 1 ? "" : "s") + " not sent (" + names(droppedOn) + ")");
        if (!lostOn.empty()) add("output", name, name + ": a receiver stopped taking " + names(lostOn));
        if (!gainedOn.empty()) add("output", name, name + ": a receiver started taking " + names(gainedOn));
    }

    // ---- does every screen show its own stream? ----
    // The streams come back at other network ports when the media server starts again, and a
    // receiver can end up on a neighbour's (Pour House, 2026-12-24). The PC itself notices when
    // the name in the frames isn't the one it asked for, and connects again; it's said here. An
    // output nobody is connected to though a screen should show it is the same thing seen from
    // this side, also with a receiver too old to notice (but two swapped streams look fine here).
    {
        const double now = cur.value("t", 0.0);
        if (st.since < 0) st.since = now;
        std::map<std::string, int> conns;
        std::map<std::string, std::string> canvasNames;
        for (auto& c : listOf(cur, "canvases")) {
            canvasNames[c.value("id", "")] = c.value("name", c.value("id", ""));
            for (auto& o : listOf(c, "outputs"))
                if (o.contains("conn")) conns[c.value("id", "") + "|" + o.value("id", "")] = o.value("conn", -1);
        }
        std::map<std::string, std::pair<std::string, std::string>> idle;  // output nobody takes -> its name, the PC that should
        std::vector<std::string> bad, away;
        std::set<std::string> wrongNow;
        int screens = 0, unchecked = 0;
        bool waiting = false;
        auto was = byKey(listOf(prev, "receivers"), "host");
        for (auto& r : listOf(cur, "receivers")) {
            const std::string host = r.value("host", ""), pc = r.value("name", host);
            if (!r.value("online", false)) {
                away.push_back(pc);
                for (auto& f : st.flags)
                    if (f.rfind("wrong:" + host + ":", 0) == 0) wrongNow.insert(f);  // unknown while it's away: neither over nor new
                continue;
            }
            std::map<int, int> before;
            if (auto p = was.find(host); p != was.end()) {
                bool tookThem = false, takesThem = false;
                std::string note;
                for (auto& d : listOf(*p->second, "shows")) before[d.value("index", 0)] = d.value("reconnects", 0), tookThem |= d.value("direct", false);
                for (auto& d : listOf(r, "shows")) {
                    takesThem |= d.value("direct", false);
                    if (note.empty()) note = d.value("directNote", "");
                }
                if (!listOf(*p->second, "shows").empty() && !listOf(r, "shows").empty() && p->second->value("online", false) && takesThem != tookThem)
                    add("receiver", pc, takesThem ? pc + " takes its inputs straight from the network now" : pc + " shows the media server's picture again" + (note.empty() ? "" : ": " + note));
            }
            for (auto& d : listOf(r, "shows")) {
                ++screens;
                const std::string name = d.value("name", ""), wrong = d.value("wrong", ""), out1 = d.value("canvas", "") + "|" + d.value("output", "");
                const int index = d.value("index", 0);
                const std::string key = "wrong:" + host + ":" + std::to_string(index);
                if (!d.value("checked", false)) ++unchecked;
                if (!d.value("playing", false) && wrong.empty()) waiting = true;
                if (auto b = before.find(index); b != before.end() && d.value("reconnects", 0) > b->second)
                    add("check", pc, pc + ": " + name + " was getting another screen's stream; it connected again");
                if (!wrong.empty()) {
                    wrongNow.insert(key);
                    if (st.flags.insert(key).second) add("check", pc, pc + ": " + name + " is showing " + wrong + " instead of its own stream");
                    bad.push_back(name + " (" + pc + ")");
                }
                if (auto c = conns.find(out1); c != conns.end() && c->second == 0 && !d.value("direct", false)) {  // direct: it takes the inputs instead
                    idle[out1] = {name, pc};
                    if (wrong.empty()) bad.push_back(name + " (" + pc + ")");
                }
            }
        }
        for (auto f = st.flags.begin(); f != st.flags.end();) {
            if (f->rfind("wrong:", 0) != 0 || wrongNow.count(*f)) {
                ++f;
                continue;
            }
            const std::string host = f->substr(6, f->rfind(':') - 6);
            add("check", host, host + ": display " + f->substr(f->rfind(':') + 1) + " is no longer showing another screen's stream");
            f = st.flags.erase(f);
        }
        // Nothing connected for 20 s (a receiver starting takes a few), said once.
        for (auto u = st.unwatched.begin(); u != st.unwatched.end();) u = idle.count(u->first) ? std::next(u) : st.unwatched.erase(u);
        for (auto f = st.flags.begin(); f != st.flags.end();) f = f->rfind("unwatched:", 0) == 0 && !idle.count(f->substr(10)) ? st.flags.erase(f) : std::next(f);
        for (auto& [key, who] : idle) {
            double since = st.unwatched.emplace(key, now).first->second;
            if (now - since >= 20 && st.flags.insert("unwatched:" + key).second)
                add("check", canvasNames[key.substr(0, key.find('|'))], "nothing is connected to " + who.first + ", though " + who.second + " should be showing it: that screen may show another picture");
        }
        // Once after the engine started, when the PCs have had time to come back: all right, or which not.
        const double up = now - st.since;
        if (!st.startChecked && up >= 45 && (up >= 120 || (away.empty() && !waiting && bad.empty()))) {
            st.startChecked = true;
            auto list = [](std::vector<std::string> v) {
                std::sort(v.begin(), v.end());
                v.erase(std::unique(v.begin(), v.end()), v.end());
                std::string s;
                for (auto& x : v) s += (s.empty() ? "" : ", ") + x;
                return s;
            };
            if (screens || !away.empty()) {
                std::string text;
                if (!bad.empty()) text = "after the start, these screens are not on their own stream: " + list(bad);
                else if (waiting) text = "after the start, some screens still aren't playing";
                else if (screens && !unchecked) text = "after the start, all " + std::to_string(screens) + " screens are on their own stream";
                else if (screens) text = "after the start, every output is connected, but " + std::to_string(unchecked) + " of " + std::to_string(screens) + " screens can't say which stream they show (older receiver)";
                if (!away.empty()) text += std::string(text.empty() ? "after the start, " : "; ") + "not back yet: " + list(away);
                add("check", "media server", text);
            }
        }
    }

    // ---- receiving PCs ----
    auto pcsBefore = byKey(listOf(prev, "receivers"), "host");
    for (auto& r : listOf(cur, "receivers")) {
        std::string host = r.value("host", ""), name = r.value("name", host);
        auto p = pcsBefore.find(host);
        const json* before = p == pcsBefore.end() ? nullptr : p->second;
        if (before && r.value("online", false) != before->value("online", false)) add("receiver", name, r.value("online", false) ? name + " is back online" : name + " went offline");
        if (before && !r.value("version", "").empty() && !before->value("version", "").empty() && r.value("version", "") != before->value("version", ""))
            add("receiver", name, name + " went from version " + before->value("version", "") + " to " + r.value("version", ""));
        if (!r.value("online", false)) continue;
        network(r, host, name);
        hot(host, "receiver", name, name + "'s GPU", r.value("gpuTempC", 0.0), r.value("gpuTempLimitC", 0.0));
        if (r.contains("gpuThrottledPct")) slowed(host, name, name + "'s graphics card", r.value("gpuThrottle", json::array()), r.value("gpuThrottledPct", 0.0), r.value("gpuTempC", 0.0), r.value("gpuTempTargetC", 0.0));
        double spread = r.value("spreadMs", 0.0);
        flag(out, st, "spread:" + host, spread, 8, 4, "sync", name, name + "'s screens show the same frame " + num(spread, 1) + " ms apart",
             name + "'s screens are back within " + num(spread, 1) + " ms of each other");
        // Its freezes, oldest first. It reports its last few each time: the ones not seen before.
        json freezes = r.value("freezes", json::array());
        for (auto it = freezes.rbegin(); it != freezes.rend(); ++it) {
            std::string at = it->value("at", ""), detail = it->value("detail", "");
            if (!st.seenFreezes.insert(host + "|" + at + "|" + detail).second) continue;
            out.push_back({{"kind", "freeze"}, {"where", name}, {"text", name + ": " + detail}, {"cause", it->value("cause", "")}, {"ms", it->value("ms", 0.0)},
                           {"host", host}, {"seenAt", at}, {"detail", detail}});
        }
    }
    return out;
}

History::History(std::filesystem::path dir) : dir_(std::move(dir)) {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    // The freezes already written (the last days' files): a receiver reports its last few again
    // after the engine starts, and those are not new.
    std::vector<std::filesystem::path> files;
    for (auto& e : std::filesystem::directory_iterator(dir_, ec))
        if (e.path().filename().string().rfind("events-", 0) == 0) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (size_t i = files.size() > 3 ? files.size() - 3 : 0; i < files.size(); ++i) {
        std::ifstream f(files[i]);
        std::string line;
        while (std::getline(f, line)) {
            json j = json::parse(line, nullptr, false);
            if (j.is_object() && j.value("kind", "") == "freeze" && j.contains("host")) state_.seenFreezes.insert(j.value("host", "") + "|" + j.value("seenAt", "") + "|" + j.value("detail", ""));
        }
    }
}

void History::append(const std::string& kind, double unixTime, const json& line) {
    std::ofstream f(dir_ / (kind + "-" + dayOf(unixTime) + ".jsonl"), std::ios::app);
    f << line.dump(-1, ' ', false, json::error_handler_t::replace) << "\n";
}

void History::prune() {
    std::error_code ec;
    auto now = std::filesystem::file_time_type::clock::now();
    for (auto& e : std::filesystem::directory_iterator(dir_, ec)) {
        std::string name = e.path().filename().string();
        int keep = name.rfind("events-", 0) == 0 ? kKeepEventDays : name.rfind("vitals-", 0) == 0 ? kKeepVitalsDays : 0;
        if (keep && now - e.last_write_time(ec) > std::chrono::hours(24 * keep)) std::filesystem::remove(e.path(), ec);
    }
}

void History::sample(const json& snapshot, int vitalsEvery) {
    std::lock_guard l(m_);
    double t = snapshot.value("t", 0.0);
    for (auto& e : deriveEvents(prev_, snapshot, state_)) {
        json line = {{"t", std::round(t)}, {"at", localTimeText(t)}};
        line.update(e);
        append("events", t, line);
    }
    if (samples_++ % std::max(1, vitalsEvery) == 0) {
        json vitals = snapshot;
        vitals["at"] = localTimeText(t);
        if (vitals.contains("receivers"))
            for (auto& r : vitals["receivers"]) r.erase("freezes");  // they're events
        append("vitals", t, vitals);
    }
    prev_ = snapshot;
    if (std::string day = dayOf(t); day != prunedDay_) {
        prunedDay_ = day;
        prune();
    }
}

void History::event(const std::string& kind, const std::string& where, const std::string& text, double unixTime) {
    std::lock_guard l(m_);
    append("events", unixTime, {{"t", std::round(unixTime)}, {"at", localTimeText(unixTime)}, {"kind", kind}, {"where", where}, {"text", text}});
}

json History::read(const std::string& kind, const std::string& day, int tail, const std::string& contains) const {
    std::lock_guard l(m_);
    const std::string prefix = (kind == "vitals" ? "vitals" : "events") + std::string("-");
    std::vector<std::string> days;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(dir_, ec)) {
        std::string name = e.path().filename().string();
        if (name.rfind(prefix, 0) == 0 && name.size() == prefix.size() + 16) days.push_back(name.substr(prefix.size(), 10));
    }
    std::sort(days.begin(), days.end());
    std::string want = day.empty() ? (days.empty() ? "" : days.back()) : day;
    json lines = json::array();
    if (std::find(days.begin(), days.end(), want) != days.end()) {  // only a day that's listed: never a path from the request
        std::ifstream f(dir_ / (prefix + want + ".jsonl"));
        std::deque<json> last;
        std::string line, needle = lower(contains);
        size_t keep = static_cast<size_t>(std::clamp(tail, 1, 20000));
        while (std::getline(f, line)) {
            if (!needle.empty() && lower(line).find(needle) == std::string::npos) continue;
            json j = json::parse(line, nullptr, false);
            if (!j.is_object()) continue;
            last.push_back(std::move(j));
            if (last.size() > keep) last.pop_front();
        }
        for (auto& j : last) lines.push_back(std::move(j));
    }
    return {{"kind", kind == "vitals" ? "vitals" : "events"}, {"days", days}, {"day", want}, {"lines", lines}};
}

}  // namespace mosaic
