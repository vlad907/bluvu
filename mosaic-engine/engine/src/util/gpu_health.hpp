// How hot this machine's NVIDIA cards run, and whether the driver or the card itself is slowing
// one down to protect it (thermal throttling, a power cap). Read once a second from NVIDIA's
// management library, which ships with the driver; the history gets a summary of the last ten
// minutes. Answers "is a card throttling" from the media server itself. (The receiving PCs'
// dashboards read theirs the same way and send it with each check-in.)
#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace mosaic {

// The reasons in NVML's clock-throttle bits that mean a card was slowed down (running idle or
// at clocks an app asked for doesn't count), in words.
std::vector<std::string> throttleReasons(uint64_t bits);

// One reading of one card.
struct GpuReading {
    double tempC = 0, util = 0, clockMHz = 0;
    uint64_t throttleBits = 0;
};

// A card's last readings (600: ten minutes at one a second).
struct GpuWindow {
    std::string name;
    std::deque<GpuReading> readings;
    // The card's own limits, 0 where it doesn't say: the most it may run at (or, failing that,
    // where its clocks are cut hard), and what its fan and driver aim to hold. They differ by
    // model: a card built to sit at 86 °C isn't overheating there.
    double limitC = 0, targetC = 0;
    void add(const GpuReading& r, size_t keep = 600);
    // {index, name, tempC, tempMaxC, tempLimitC, tempTargetC, util, clockMHz, throttledPct, throttle: [reasons]}: now,
    // the hottest it was, the share of the readings it was slowed down in, and why.
    nlohmann::json summary(int index) const;
};

// Reads every NVIDIA card once a second on its own thread. Nothing to report where there is no
// NVIDIA driver (summary() is then an empty list, and error() says why).
class GpuHealth {
public:
    GpuHealth() = default;
    ~GpuHealth();
    GpuHealth(const GpuHealth&) = delete;
    GpuHealth& operator=(const GpuHealth&) = delete;
    void start();
    nlohmann::json summary();
    std::string error();

private:
    void run();
    std::mutex mutex_;
    std::vector<GpuWindow> cards_;
    std::string error_;
    std::thread thread_;
    bool stop_ = false;
};

int gpuHealthSelfTest();

}  // namespace mosaic
