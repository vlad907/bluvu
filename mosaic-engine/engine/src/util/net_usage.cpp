#include "util/net_usage.hpp"

#include <cmath>
#include <iostream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#elif defined(__APPLE__)
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <sys/socket.h>
#endif

using nlohmann::json;

namespace mosaic {

std::vector<NetCounters> readNetCounters() {
    std::vector<NetCounters> out;
#ifdef _WIN32
    MIB_IF_TABLE2* table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR || !table) return out;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2& r = table->Table[i];
        // The adapter itself: Windows also lists each filter and miniport layered on it.
        if (r.OperStatus != IfOperStatusUp || !r.InterfaceAndOperStatusFlags.HardwareInterface || r.Type == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        NetCounters c;
        char name[512] = "";
        WideCharToMultiByte(CP_UTF8, 0, r.Alias, -1, name, sizeof name - 1, nullptr, nullptr);
        c.name = name;
        c.linkMbps = static_cast<double>(r.ReceiveLinkSpeed) / 1e6;
        c.inBytes = r.InOctets;
        c.outBytes = r.OutOctets;
        c.inMulticastBytes = r.InMulticastOctets;
        c.inBroadcastBytes = r.InBroadcastOctets;
        c.inNonUnicastPackets = r.InNUcastPkts;
        c.discards = r.InDiscards + r.OutDiscards;
        c.errors = r.InErrors + r.OutErrors;
        c.bytesByKind = true;
        out.push_back(std::move(c));
    }
    FreeMibTable(table);
#elif defined(__APPLE__)
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    for (ifaddrs* a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_LINK || !a->ifa_data) continue;
        if (!(a->ifa_flags & IFF_UP) || !(a->ifa_flags & IFF_RUNNING) || (a->ifa_flags & IFF_LOOPBACK)) continue;
        std::string name = a->ifa_name;
        if (name.rfind("en", 0) != 0) continue;  // Ethernet and Wi-Fi; not tunnels, bridges or the rest
        const if_data* d = static_cast<const if_data*>(a->ifa_data);
        NetCounters c;
        c.name = name;
        c.linkMbps = static_cast<double>(d->ifi_baudrate) / 1e6;
        c.inBytes = d->ifi_ibytes;  // 32-bit here: netRates allows for the wrap
        c.outBytes = d->ifi_obytes;
        c.inNonUnicastPackets = d->ifi_imcasts;
        c.discards = d->ifi_iqdrops;
        c.errors = static_cast<uint64_t>(d->ifi_ierrors) + d->ifi_oerrors;
        out.push_back(std::move(c));
    }
    freeifaddrs(list);
#endif
    return out;
}

// now - before for a counter that only grows; one that went back wrapped at 32 bits (or the
// adapter started again: then the difference is nonsense, and 0 is the honest answer).
static uint64_t grew(uint64_t before, uint64_t now) {
    if (now >= before) return now - before;
    if (before <= UINT32_MAX) return (uint64_t{UINT32_MAX} + 1 - before) + now;
    return 0;
}

json netRates(const std::vector<NetCounters>& before, const std::vector<NetCounters>& now, double seconds) {
    if (seconds <= 0) return nullptr;
    const NetCounters* best = nullptr;
    const NetCounters* bestBefore = nullptr;
    uint64_t most = 0;
    for (auto& n : now)
        for (auto& b : before) {
            if (b.name != n.name) continue;
            uint64_t moved = grew(b.inBytes, n.inBytes) + grew(b.outBytes, n.outBytes);
            if (!best || moved > most) best = &n, bestBefore = &b, most = moved;
        }
    if (!best) return nullptr;
    auto mbps = [&](uint64_t b, uint64_t n) { return std::round(static_cast<double>(grew(b, n)) * 8 / seconds / 1e6 * 10) / 10; };
    json j = {{"adapter", best->name},
              {"linkMbps", std::round(best->linkMbps)},
              {"inMbps", mbps(bestBefore->inBytes, best->inBytes)},
              {"outMbps", mbps(bestBefore->outBytes, best->outBytes)},
              {"nonUnicastPps", std::round(static_cast<double>(grew(bestBefore->inNonUnicastPackets, best->inNonUnicastPackets)) / seconds)},
              {"discards", grew(bestBefore->discards, best->discards)},
              {"errors", grew(bestBefore->errors, best->errors)}};
    if (best->bytesByKind) {
        j["mcastMbps"] = mbps(bestBefore->inMulticastBytes, best->inMulticastBytes);
        j["bcastMbps"] = mbps(bestBefore->inBroadcastBytes, best->inBroadcastBytes);
    }
    return j;
}

int netSelfTest() {
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
        if (!ok) ++failed;
    };
    NetCounters idle{"Ethernet 2", 1000, 5000, 5000, 0, 0, 10, 0, 0, true};
    NetCounters a{"Ethernet", 10000, 1'000'000'000, 2'000'000'000, 50'000'000, 1'000'000, 1000, 3, 0, true};
    NetCounters b = a;
    b.inBytes += 125'000'000;           // 100 Mbit for 10 s
    b.outBytes += 1'250'000'000;        // 1000 Mbit
    b.inMulticastBytes += 72'500'000;   // 58 Mbit
    b.inBroadcastBytes += 2'500'000;    // 2 Mbit
    b.inNonUnicastPackets += 60'000;    // 6000 a second
    b.discards += 40;
    json r = netRates({idle, a}, {idle, b}, 10);
    check(r.is_object() && r.value("adapter", "") == "Ethernet", "the adapter that carried the most is the one reported");
    check(r.value("inMbps", 0.0) == 100 && r.value("outMbps", 0.0) == 1000, "bytes in and out become megabits a second");
    check(r.value("mcastMbps", 0.0) == 58 && r.value("bcastMbps", 0.0) == 2 && r.value("nonUnicastPps", 0.0) == 6000, "multicast and broadcast are counted apart from the rest");
    check(r.value("discards", 0) == 40 && r.value("errors", 99) == 0, "discards and errors are how many in that time");
    NetCounters w0{"en0", 1000, 4'294'967'000ull, 0, 0, 0, 0, 0, 0, false}, w1 = w0;
    w1.inBytes = 1'250'000 - 296;  // wrapped at 32 bits after 1,250,000 more bytes
    json w = netRates({w0}, {w1}, 1);
    check(w.value("inMbps", 0.0) == 10 && !w.contains("mcastMbps"), "a counter that wrapped is still right, and what the system doesn't count is left out");
    check(netRates({a}, {idle}, 10).is_null() && netRates({a}, {b}, 0).is_null(), "nothing to compare gives nothing");
    // This machine's own adapters: they can be read, twice, and compared.
    auto first = readNetCounters();
    auto second = readNetCounters();
    json live = netRates(first, second, 1);
    std::cout << "      this machine: " << first.size() << " adapter(s)";
    for (auto& c : first) std::cout << " [" << c.name << " " << c.linkMbps << " Mbit, in " << c.inBytes << " bytes" << (c.bytesByKind ? ", of them multicast " + std::to_string(c.inMulticastBytes) : "") << "]";
    std::cout << "\n";
#if defined(_WIN32) || defined(__APPLE__)
    check(!first.empty() && live.is_object() && !live.value("adapter", "").empty(), "this machine's adapters can be read");
#endif
#ifdef _WIN32
    check(first[0].bytesByKind && first[0].inBytes > 0, "Windows counts multicast and broadcast bytes apart");
#endif
    std::cout << (failed ? "FAILED\n" : "all passed\n");
    return failed ? 1 : 0;
}

}  // namespace mosaic
