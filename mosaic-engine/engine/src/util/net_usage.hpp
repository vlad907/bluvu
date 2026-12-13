// What the network adapters carry: how much comes in and goes out, how much of what comes in is
// multicast or broadcast (traffic sent to everyone, not to this PC), and what the adapter threw
// away. Answers "is something flooding the network" from the media server itself.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace mosaic {

// One adapter's counters since it came up (they only grow, and may wrap).
struct NetCounters {
    std::string name;
    double linkMbps = 0;
    uint64_t inBytes = 0, outBytes = 0;
    uint64_t inMulticastBytes = 0, inBroadcastBytes = 0;  // of inBytes (bytesByKind)
    uint64_t inNonUnicastPackets = 0;                     // multicast and broadcast packets in
    uint64_t discards = 0, errors = 0;                    // both directions
    bool bytesByKind = false;                             // the system counts multicast and broadcast bytes apart
};

// The physical adapters that are up (no loopback, no virtual layers). Empty where it can't be read.
std::vector<NetCounters> readNetCounters();

// Rates between two readings `seconds` apart, for the adapter that carried the most:
// {adapter, linkMbps, inMbps, outMbps, mcastMbps, bcastMbps, nonUnicastPps, discards, errors}
// (discards and errors: how many in that time; mcastMbps and bcastMbps absent where the system
// doesn't count them). null when there is nothing to compare.
nlohmann::json netRates(const std::vector<NetCounters>& before, const std::vector<NetCounters>& now, double seconds);

int netSelfTest();

}  // namespace mosaic
