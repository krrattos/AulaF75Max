// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "protocol.h"
#include "live_pacing.h"
#include <hidapi/hidapi.h>
#include <ctime>
#include <chrono>
#include <cwctype>
#include <string>
#include <thread>

namespace max75 {

enum class Link { None, Wired, Wireless };

inline void pauseMs(unsigned delay) {
    if (!delay) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(delay));
}

// Timing experiment parameters, milliseconds. Default is verified v0.1.7.
struct LiveTiming {
    unsigned header = 5, page = 2, tail = 2, apply = 5, gap = 0;
};

struct Phase {
    unsigned long long first = 0, polled = 0, recovered = 0, failed = 0;
    unsigned long long pending = 0, unexpected = 0, rejected = 0, exhausted = 0;
    unsigned long long totalNs = 0, maxNs = 0;
    struct Sample {
        unsigned attempts = 0, polls = 0, rejections = 0, failures = 0;
    };
    std::array<Sample, 8> waits{};
    unsigned long long accepted() const { return first + polled + recovered; }
};

struct LiveMetrics {
    Phase header, apply;
    unsigned long long pageWrites = 0;
    unsigned failedPage = 0;
    unsigned long long maxWriteNs = 0;
    int lastWriteResult = 0;
    std::string error;
    unsigned long long writes = 0, reads = 0, ioFailures = 0;
    unsigned long long writeNs = 0, readNs = 0;
};

class HidTransport {
    // Use the native hidraw backend, not the Windows OpenRGB DLL.
    using Device = hid_device*;
    static constexpr auto enumerate = &::hid_enumerate;
    static constexpr auto freeEnumeration = &::hid_free_enumeration;
    static constexpr auto openPath = &::hid_open_path;
    static constexpr auto closeDevice = &::hid_close;
    static constexpr auto getDescriptor = &::hid_get_report_descriptor;
    static constexpr auto writeReport = &::hid_write;
    static constexpr auto readReport = &::hid_read_timeout;
    static constexpr auto setFeature = &::hid_send_feature_report;
    static constexpr auto getFeature = &::hid_get_feature_report;

    Device dev = nullptr;
    Link currentLink = Link::None;
    bool liveStarted = false;
    bool compactCapable = false;
    bool protocolRecovery = false;
    std::string lastWiredPath;
    LivePacing pacing;
    LiveTiming timing{};
    LiveMetrics metrics{};
    bool adaptive = false;
    unsigned cleanHeader = 0, cleanApply = 0;
    unsigned minHeader, minApply;

    using Clock = std::chrono::steady_clock;
    static unsigned long long elapsedNs(Clock::time_point start) {
        return static_cast<unsigned long long>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
    }
    int timedRead(WiredPacket& reply) {
        const auto start = Clock::now();
        const int n = getFeature(dev, reply.data(), reply.size());
        metrics.readNs += elapsedNs(start);
        ++metrics.reads;
        if (n < 0) {
            ++metrics.ioFailures;
            metrics.error = "feature read";
        }
        return n;
    }

    static bool wiredProduct(const wchar_t* name) {
        if (!name) return false;
        std::wstring normalized;
        for (; *name; ++name) {
            if (std::iswalnum(*name)) normalized += std::towlower(*name);
        }
        return normalized == L"aulaf75max";
    }

    std::string find(Link link, unsigned short* revision = nullptr) const {
        auto list = enumerate(link == Link::Wired ? 0x0c45 : 0x05ac,
                              link == Link::Wired ? 0x800a : 0x024f);
        std::vector<std::string> matches;
        unsigned short matchingRevision = 0;
        for (auto item = list; item; item = item->next) {
            if (!item->path || item->interface_number != 3) continue;
            if (link == Link::Wired && item->usage_page == 0xff13 && item->usage == 1 && wiredProduct(item->product_string)) {
                matches.emplace_back(item->path);
                matchingRevision = item->release_number;
            }
            if (link == Link::Wireless && item->usage_page == 0xff60 && item->usage == 0x61 &&
                item->release_number == 0x0138 && item->product_string && std::wstring(item->product_string) == L"2.4G Dongle") {
                matches.emplace_back(item->path);
            }
        }
        if (list) freeEnumeration(list);
        if (revision && matches.size() == 1) *revision = matchingRevision;
        return matches.size() == 1 ? matches[0] : std::string{};
    }

    bool checkDescriptor(Link link) const {
        std::array<Byte, 512> bytes{};
        int count = getDescriptor(dev, bytes.data(), bytes.size());
        if (count <= 0) return false;
        if (link == Link::Wireless) {
            constexpr std::array<Byte,34> expected{{0x06,0x60,0xff,0x09,0x61,0xa1,0x01,
                0x09,0x62,0x15,0x00,0x26,0xff,0x00,0x75,0x08,0x95,0x20,0x81,0x02,
                0x09,0x63,0x15,0x00,0x26,0xff,0x00,0x75,0x08,0x95,0x20,0x91,0x02,0xc0}};
            return count == static_cast<int>(expected.size()) && std::equal(expected.begin(), expected.end(), bytes.begin());
        }
        // The cable command interface declares a 64-byte feature report with no ID.
        // Require the exact usage page and a 64-byte feature report in the descriptor.
        constexpr std::array<Byte, 3> page{{0x06,0x13,0xff}};
        constexpr std::array<Byte, 2> size{{0x95,0x40}};
        return std::equal(page.begin(), page.end(), bytes.begin()) &&
            std::search(bytes.begin(), bytes.begin() + count, size.begin(), size.end()) != bytes.begin() + count &&
            std::find(bytes.begin(), bytes.begin() + count, Byte(0xb1)) != bytes.begin() + count;
    }

    bool feature(const WiredPacket& p, unsigned delay, bool drain) {
        const auto start = Clock::now();
        const int n = setFeature(dev, p.data(), p.size());
        const auto duration = elapsedNs(start);
        metrics.writeNs += duration;
        metrics.maxWriteNs = std::max(metrics.maxWriteNs, duration);
        ++metrics.writes;
        if (n != static_cast<int>(p.size())) {
            ++metrics.ioFailures;
            metrics.lastWriteResult = n;
            metrics.error = "feature write";
            return false;
        }
        pauseMs(delay);
        if (drain) {
            WiredPacket reply{};
            // Live lighting replies are not configuration ACKs.
            if (timedRead(reply) < 0) return false;
        }
        return true;
    }

    // A successful HID write only confirms transport. A live command can still
    // be pending or rejected in the firmware. Poll a pending reply; never send
    // a frame's data pages after an unacknowledged header.
    bool liveCommand(Byte opcode, Byte pages, unsigned delay) {
        const bool header = opcode == 0x20;
        auto& phase = header ? metrics.header : metrics.apply;
        const auto start = Clock::now();
        auto& sample = phase.waits.at(delay);
        ++sample.attempts;
        const auto previous = phase.pending;
        const auto rejected = phase.rejected;
        const bool ok = pollCommand(opcode, pages, delay, phase);
        sample.polls += phase.pending - previous;
        sample.rejections += phase.rejected - rejected;
        if (!ok) ++sample.failures;
        const auto duration = elapsedNs(start);
        phase.totalNs += duration;
        phase.maxNs = std::max(phase.maxNs, duration);
        if (!ok) ++phase.failed;
        return ok;
    }

    bool pollCommand(Byte opcode, Byte pages, unsigned delay, Phase& phase) {
        const auto p = command(opcode, pages);
        for (unsigned sendAttempt = 0; sendAttempt < 2; ++sendAttempt) {
            if (!feature(p, sendAttempt ? std::max(7u, delay) : delay, false)) return false;
            bool rejected = false;
            for (unsigned poll = 0; poll < 4; ++poll) {
                WiredPacket reply{};
                const int n = timedRead(reply);
                if (n < 0) return false;
                if (n >= 5 && reply[0] == 0 && reply[1] == 0x04 && reply[2] == opcode) {
                    if (reply[4] == 1) {
                        if (sendAttempt) ++phase.recovered;
                        else if (poll) ++phase.polled;
                        else ++phase.first;
                        if (adaptive) {
                            auto& wait = opcode == 0x20 ? timing.header : timing.apply;
                            auto& streak = opcode == 0x20 ? cleanHeader : cleanApply;
                            auto& minimum = opcode == 0x20 ? minHeader : minApply;
                            if (sendAttempt || poll) {
                                streak = 0;
                                if (poll) wait = std::min(5u, wait + 1);
                            } else if (++streak >= 120) {
                                streak = 0;
                                if (wait > 1) --wait;
                                minimum = std::min(minimum, wait);
                            }
                        }
                        pacing.acknowledged(opcode == 0x20, sendAttempt == 0 && poll == 0, usingCompactFrames());
                        return true;
                    }
                    if (reply[4] == 0xff) { ++phase.rejected; rejected = true; break; }
                    ++phase.pending;
                } else {
                    ++phase.unexpected;
                }
                if (poll < 3) pauseMs(2);
            }
            // The OEM also repeats a command once after an explicit FF
            // rejection. Pending-but-unacknowledged commands are not resent.
            if (!rejected || sendAttempt != 0) break;
            if (usingCompactFrames()) {
                pauseMs(pacing.rejected(opcode == 0x20));
            } else {
                pauseMs(5);
            }
        }
        ++phase.exhausted;
        protocolRecovery = true;
        pacing.failed(opcode == 0x20, usingCompactFrames());
        return false;
    }

    bool radioAck(const RadioPacket& p, bool battery) {
        std::array<Byte, 64> reply{};
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (writeReport(dev, p.data(), p.size()) != static_cast<int>(p.size())) return false;
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(240);
            while (std::chrono::steady_clock::now() < end) {
                int n = readReport(dev, reply.data(), reply.size(), 40);
                if (n < 0) return false;
                if (n == 32 && reply[0] == p[1] && reply[1] == p[2] && reply[2] == p[3]) {
                    if (battery && (reply[3] > 100 || Byte(std::accumulate(reply.begin(), reply.begin() + 31, 0)) != reply[31])) continue;
                    return true;
                }
            }
        }
        return false;
    }

    bool open(Link link) {
        unsigned short revision = 0;
        const auto path = find(link, &revision);
        if (path.empty()) return false;
        dev = openPath(path.c_str());
        if (!dev) return false;
        if (!checkDescriptor(link)) { reset(); return false; }
        if (link == Link::Wireless && !radioAck(batteryQuery(), true)) { reset(); return false; }
        if (link == Link::Wired) {
            compactCapable = revision == 0x0108;
            if (path != lastWiredPath) {
                lastWiredPath = path;
                pacing = LivePacing{};
            }
        }
        currentLink = link;
        return true;
    }

public:
    HidTransport() : HidTransport(LiveTiming{}) {}
    // Used only by the isolated benchmark. No wireless command path is used.
    explicit HidTransport(LiveTiming t, bool tune = false) : timing(t), adaptive(tune), minHeader(t.header), minApply(t.apply) {}
    LiveTiming currentTiming() const { return timing; }
    unsigned headerMinimum() const { return minHeader; }
    unsigned applyMinimum() const { return minApply; }
    unsigned effectiveTail() const { return timing.tail + pacing.tailDelay - 2; }
    unsigned gap() const { return timing.gap + pacing.betweenFrames; }
    const LiveMetrics& getMetrics() const { return metrics; }
    void clearMetrics() { metrics = {}; }
    bool connectWiredOnly() {
        reset();
        return available() && open(Link::Wired);
    }
    ~HidTransport() { reset(); }
    // A missing dependency prevents the shared object from loading.
    bool available() const { return true; }
    Link link() const { return currentLink; }
    bool usingCompactFrames() const { return compactCapable && !pacing.fallback; }
    bool needsProtocolRecovery() const { return protocolRecovery; }
    bool wiredPresent() const { return available() && !find(Link::Wired).empty(); }
    bool connect() {
        reset();
        return available() && (open(Link::Wired) || open(Link::Wireless));
    }
    void reset() {
        if (dev) closeDevice(dev);
        dev = nullptr;
        currentLink = Link::None;
        liveStarted = false;
        compactCapable = false;
        pacing.interrupt();
    }

    bool sendLive(const Frame& colors) {
        protocolRecovery = false;
        if (currentLink != Link::Wired) return false;
        if (!liveStarted) {
            // This is the documented initialization used by the OEM music stream.
            const std::time_t now = std::time(nullptr);
            std::tm time{};
            if (!localtime_r(&now, &time)) return false;
            WiredPacket clock{};
            const std::array<Byte, 11> data{{0,1,0x5a,Byte(time.tm_year - 100),Byte(time.tm_mon + 1),
                Byte(time.tm_mday),Byte(time.tm_hour),Byte(time.tm_min),Byte(time.tm_sec),0,Byte(time.tm_wday)}};
            std::copy(data.begin(), data.end(), clock.begin() + 1);
            clock[63] = 0xaa;
            clock[64] = 0x55;
            if (!feature(command(0x18), 10, true) || !feature(command(0x28, 1), 10, true) ||
                !feature(clock, 10, true) || !feature(command(0x02), 10, true)) return false;
            pauseMs(200);
            liveStarted = true;
        }
        // Six pages retain every key and reserved record, and leave out only
        // all-zero padding. 5/2/2 ms delays passed the strict hardware test.
        // Other revisions or firmware rejection use the original eight pages.
        const bool compact = usingCompactFrames();
        const auto count = compact ? compactLivePages : compatibilityLivePages;
        const unsigned headerDelay = compact ? timing.header : 7;
        const unsigned applyDelay = compact ? timing.apply : 7;
        const unsigned pageDelay = compact ? (timing.page) : 3;
        const unsigned tailDelay = compact ? effectiveTail() : 6;
        pacing.beginFrame();
        if (!liveCommand(0x20, Byte(count), headerDelay)) return false;
        const auto pages = livePages(colors);
        for (std::size_t i = 0; i < count; ++i) {
            if (!feature(pages[i], pageDelay, false)) {
                metrics.failedPage = i + 1;
                return false;
            }
            ++metrics.pageWrites;
        }
        pauseMs(tailDelay);
        if (!liveCommand(0x02, 0, applyDelay)) return false;
        // The firmware needs time to hand off an applied frame to its LED
        // renderer. This gap is distinct from the command acknowledgement.
        pauseMs(compact ? gap() : 4);
        if (pacing.completed(compact)) liveStarted = false;
        return true;
    }

    bool sendWirelessStatic(const Frame& colors) {
        if (currentLink != Link::Wireless || !radioAck(batteryQuery(), true)) return false;
        for (const auto& packet : wirelessStatic(colors)) {
            if (!radioAck(packet, false)) return false;
            pauseMs(35);
        }
        return true;
    }
};

} // namespace max75
