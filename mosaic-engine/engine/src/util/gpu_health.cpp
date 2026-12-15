#include "util/gpu_health.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <set>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using nlohmann::json;

namespace mosaic {

std::vector<std::string> throttleReasons(uint64_t bits) {
    // nvml.h, nvmlClocksThrottleReason*: 0x1 idle, 0x2 application clocks and 0x10 sync boost
    // are not a card being held back.
    static const std::pair<uint64_t, const char*> kReasons[] = {{0x4, "power cap"},           {0x8, "hardware slowdown"}, {0x20, "thermal (driver)"},
                                                                {0x40, "thermal (hardware)"}, {0x80, "power brake"},      {0x100, "display clock"}};
    std::vector<std::string> out;
    for (auto& [bit, name] : kReasons)
        if (bits & bit) out.push_back(name);
    return out;
}

void GpuWindow::add(const GpuReading& r, size_t keep) {
    readings.push_back(r);
    while (readings.size() > keep) readings.pop_front();
}

json GpuWindow::summary(int index) const {
    json j = {{"index", index}, {"name", name}};
    if (limitC > 0) j["tempLimitC"] = limitC;
    if (targetC > 0) j["tempTargetC"] = targetC;
    if (readings.empty()) return j;
    const GpuReading& now = readings.back();
    double hottest = 0;
    size_t slowed = 0;
    uint64_t all = 0;
    for (auto& r : readings) {
        hottest = std::max(hottest, r.tempC);
        if (!throttleReasons(r.throttleBits).empty()) ++slowed;
        all |= r.throttleBits;
    }
    j["tempC"] = now.tempC;
    j["tempMaxC"] = hottest;
    j["util"] = now.util;
    j["clockMHz"] = now.clockMHz;
    // To a tenth of a percent, but never rounded down to nothing: once in ten minutes still shows.
    double pct = 100.0 * static_cast<double>(slowed) / static_cast<double>(readings.size());
    j["throttledPct"] = slowed ? std::max(0.1, std::round(pct * 10) / 10) : 0.0;
    j["throttle"] = throttleReasons(all);
    return j;
}

GpuHealth::~GpuHealth() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    if (thread_.joinable()) thread_.join();
}

void GpuHealth::start() {
    if (thread_.joinable()) return;
    thread_ = std::thread([this] { run(); });
}

json GpuHealth::summary() {
    std::lock_guard lock(mutex_);
    json list = json::array();
    for (size_t i = 0; i < cards_.size(); ++i)
        if (!cards_[i].readings.empty()) list.push_back(cards_[i].summary(static_cast<int>(i)));
    return list;
}

std::string GpuHealth::error() {
    std::lock_guard lock(mutex_);
    return error_;
}

#ifdef _WIN32

namespace {

// The few calls needed from nvml.dll, found by name: the engine doesn't link against it, so it
// starts the same on a machine with no NVIDIA driver.
struct Nvml {
    HMODULE dll = nullptr;
    int (*init)() = nullptr;
    int (*count)(unsigned int*) = nullptr;
    int (*handle)(unsigned int, void**) = nullptr;
    int (*name)(void*, char*, unsigned int) = nullptr;
    int (*temperature)(void*, int, unsigned int*) = nullptr;
    int (*utilization)(void*, void*) = nullptr;
    int (*clock)(void*, int, unsigned int*) = nullptr;
    int (*throttle)(void*, unsigned long long*) = nullptr;
    int (*threshold)(void*, int, unsigned int*) = nullptr;  // not in every driver: optional

    // One of the card's temperature limits (nvmlTemperatureThresholds_t), or 0.
    double limit(void* card, int kind) const {
        unsigned int v = 0;
        return threshold && threshold(card, kind, &v) == 0 && v >= 30 && v <= 130 ? static_cast<double>(v) : 0.0;
    }

    template <class F>
    bool find(F& f, const char* symbol) {
        f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(dll, symbol)));
        return f != nullptr;
    }

    std::string open() {
        wchar_t system[MAX_PATH] = {};
        GetSystemDirectoryW(system, MAX_PATH);
        dll = LoadLibraryW((std::wstring(system) + L"\\nvml.dll").c_str());
        if (!dll) {
            wchar_t files[MAX_PATH] = {};
            if (GetEnvironmentVariableW(L"ProgramFiles", files, MAX_PATH)) dll = LoadLibraryW((std::wstring(files) + L"\\NVIDIA Corporation\\NVSMI\\nvml.dll").c_str());
        }
        if (!dll) return "no NVIDIA driver (nvml.dll) found";
        if (!find(init, "nvmlInit_v2") || !find(count, "nvmlDeviceGetCount_v2") || !find(handle, "nvmlDeviceGetHandleByIndex_v2") || !find(name, "nvmlDeviceGetName") ||
            !find(temperature, "nvmlDeviceGetTemperature") || !find(utilization, "nvmlDeviceGetUtilizationRates") || !find(clock, "nvmlDeviceGetClockInfo") ||
            !find(throttle, "nvmlDeviceGetCurrentClocksThrottleReasons"))
            return "this NVIDIA driver's nvml.dll lacks a call the engine needs";
        find(threshold, "nvmlDeviceGetTemperatureThreshold");
        if (int rc = init(); rc != 0) return "NVIDIA's management library didn't start (code " + std::to_string(rc) + ")";
        return "";
    }
};

}  // namespace

void GpuHealth::run() {
    Nvml nvml;
    std::string failed = nvml.open();
    std::vector<void*> handles;
    if (failed.empty()) {
        unsigned int n = 0;
        if (nvml.count(&n) != 0 || n == 0) failed = "NVIDIA's management library found no card";
        std::vector<GpuWindow> cards;
        for (unsigned int i = 0; i < n; ++i) {
            void* h = nullptr;
            char label[96] = {};
            if (nvml.handle(i, &h) != 0 || !h) continue;
            nvml.name(h, label, sizeof label - 1);
            handles.push_back(h);
            GpuWindow card{label, {}};
            card.limitC = nvml.limit(h, 3) > 0 ? nvml.limit(h, 3) : nvml.limit(h, 1);  // GPU max, else slowdown
            card.targetC = nvml.limit(h, 5);
            cards.push_back(std::move(card));
        }
        std::lock_guard lock(mutex_);
        cards_ = std::move(cards);
    }
    {
        std::lock_guard lock(mutex_);
        error_ = failed;
    }
    if (handles.empty()) return;
    struct Utilization {
        unsigned int gpu = 0, memory = 0;
    };
    for (;;) {
        for (size_t i = 0; i < handles.size(); ++i) {
            Utilization u;
            unsigned int temp = 0, mhz = 0;
            unsigned long long bits = 0;
            // A driver update can pull the library away: a reading that fails is left out.
            if (nvml.temperature(handles[i], 0, &temp) != 0) continue;
            nvml.utilization(handles[i], &u);
            nvml.clock(handles[i], 0, &mhz);
            nvml.throttle(handles[i], &bits);
            std::lock_guard lock(mutex_);
            cards_[i].add(GpuReading{static_cast<double>(temp), static_cast<double>(u.gpu), static_cast<double>(mhz), bits});
        }
        for (int i = 0; i < 10; ++i) {
            {
                std::lock_guard lock(mutex_);
                if (stop_) return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

#else

void GpuHealth::run() {
    std::lock_guard lock(mutex_);
    error_ = "NVIDIA cards are only read on Windows";
}

#endif

int gpuHealthSelfTest() {
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
        if (!ok) ++failed;
    };
    check(throttleReasons(0).empty() && throttleReasons(0x1 | 0x2 | 0x10).empty(), "idle and chosen clocks aren't a card being slowed down");
    check(throttleReasons(0x20) == std::vector<std::string>{"thermal (driver)"} && throttleReasons(0x40 | 0x4) == std::vector<std::string>({"power cap", "thermal (hardware)"}),
          "heat and a power cap are named");
    GpuWindow cool{"Card A", {}};
    for (int i = 0; i < 600; ++i) cool.add(GpuReading{60.0 + (i == 300 ? 9 : 0), 40, 1800, 0x1});
    json c = cool.summary(0);
    check(c.value("throttledPct", -1.0) == 0 && c["throttle"].empty() && c.value("tempC", 0.0) == 60 && c.value("tempMaxC", 0.0) == 69, "a card that keeps cool: not slowed, and its hottest is kept");
    GpuWindow hot{"Card B", {}};
    for (int i = 0; i < 600; ++i) hot.add(GpuReading{86, 45, i == 10 || i == 400 ? 1500.0 : 1800.0, i == 10 || i == 400 ? 0x20ull : 0ull});
    json h = hot.summary(1);
    hot.limitC = 94, hot.targetC = 86;
    h = hot.summary(1);
    check(h.value("tempLimitC", 0.0) == 94 && h.value("tempTargetC", 0.0) == 86 && !c.contains("tempLimitC"), "a card's own limits are passed on where it gives them");
    check(h.value("throttledPct", 0.0) == 0.3 && h["throttle"] == json::array({"thermal (driver)"}) && h.value("index", 0) == 1, "slowed in 2 of 600 readings is 0.3 %, with its reason");
    GpuWindow once{"Card C", {}};
    for (int i = 0; i < 2500; ++i) once.add(GpuReading{80, 40, 1800, i == 2000 ? 0x40ull : 0ull}, 2400);
    check(once.readings.size() == 2400 && once.summary(0).value("throttledPct", 0.0) == 0.1, "only the last readings are kept, and once among many still shows");
    for (int i = 0; i < 2400; ++i) once.add(GpuReading{70, 40, 1800, 0}, 2400);
    check(once.summary(0).value("throttledPct", 1.0) == 0 && once.summary(0)["throttle"].empty(), "and it clears when the slowing is over");
    // This machine's own cards, where there is an NVIDIA driver.
    GpuHealth live;
    live.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    json cards = live.summary();
    std::cout << "      this machine: " << cards.size() << " NVIDIA card(s)" << (live.error().empty() ? "" : " (" + live.error() + ")") << " " << cards.dump() << "\n";
    check(cards.is_array() && (!cards.empty() || !live.error().empty()), "this machine's cards are read, or it says why not");
    std::cout << (failed ? "GPU HEALTH SELF-TEST FAILED\n" : "gpu health self-test: all passed\n");
    return failed ? 1 : 0;
}

}  // namespace mosaic
