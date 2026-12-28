// SPDX-License-Identifier: GPL-2.0-or-later
// Bounded AULA F75 Max wired RGB timing benchmark.
#include "hid_transport.h"
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace max75;
using Clock = std::chrono::steady_clock;
volatile std::sig_atomic_t interrupted = 0;
void onSignal(int) { interrupted = 1; }

struct Result {
    bool passed = false;
    bool connected = false;
    bool fatal = false;
    double fps = 0;
};
static Frame rainbow(unsigned long long frame) {
    Frame colors{};
    constexpr unsigned top = 140; // moderate LED intensity
    for (std::size_t i = 0; i < colors.size(); ++i) {
        const unsigned h = static_cast<unsigned>((frame*11 + i*19) % 1536);
        const unsigned section = h / 256, step = (h % 256) * top / 255;
        unsigned r=0, g=0, b=0;
        switch (section) {
            case 0: r=top; g=step; break;
            case 1: r=top-step; g=top; break;
            case 2: g=top; b=step; break;
            case 3: g=top-step; b=top; break;
            case 4: r=step; b=top; break;
            default: r=top; b=top-step; break;
        }
        colors[i] = r | (g << 8) | (b << 16);
    }
    return colors;
}
static void showTiming(const LiveTiming& t) {
    std::cout << "header=" << t.header << " page=" << t.page
              << " tail=" << t.tail << " apply=" << t.apply << " gap=" << t.gap << " ms";
}
static double avgMs(unsigned long long ns, unsigned long long count) {
    return count ? static_cast<double>(ns) / count / 1e6 : 0;
}
static void showPhase(const char* name, const Phase& p) {
    std::cout << "  " << name << " ACKs=" << p.accepted() << " first=" << p.first
              << " polled=" << p.polled << " recovered=" << p.recovered
              << " failed=" << p.failed << " exhausted=" << p.exhausted
              << " pending=" << p.pending << " unexpected=" << p.unexpected
              << " FF=" << p.rejected << " mean=" << avgMs(p.totalNs,p.accepted()+p.failed)
              << " ms max=" << p.maxNs / 1e6 << " ms\n";
    for (unsigned wait = 1; wait < p.waits.size(); ++wait) {
        const auto& sample = p.waits[wait];
        if (!sample.attempts) continue;
        std::cout << "    " << wait << " ms: commands=" << sample.attempts
                  << " pending=" << sample.polls << " FF=" << sample.rejections
                  << " failed=" << sample.failures << "\n";
    }
}
static void showMetrics(const LiveMetrics& m) {
    if (m.ioFailures) {
        std::cout << "  " << m.error;
        if (m.failedPage) std::cout << " page=" << m.failedPage;
        if (m.error == "feature write") std::cout << " result=" << m.lastWriteResult;
        std::cout << "\n";
    }
    showPhase("header",m.header);
    showPhase("apply ",m.apply);
    std::cout << "  pages=" << m.pageWrites << " HID errors=" << m.ioFailures
              << " writes=" << m.writes << " avg write=" << avgMs(m.writeNs,m.writes)
              << " ms max write=" << m.maxWriteNs/1e6 << " ms; reads=" << m.reads << " avg read=" << avgMs(m.readNs,m.reads) << " ms\n";
}
static Result runCase(const LiveTiming& t, unsigned seconds, bool adaptive=false) {
    Result result{};
    std::cout << std::fixed << std::setprecision(3);
    std::cout << "\nTEST "; showTiming(t);
    std::cout << " | " << seconds << " s target\n" << std::flush;
    HidTransport hid(t,adaptive);
    if (!hid.connectWiredOnly()) {
        std::cout << "STOP: cannot open the exact wired keyboard interface. Check permissions/USB.\n";
        return result;
    }
    if (!hid.usingCompactFrames()) {
        std::cout << "STOP: the wired revision is not the verified compact-capable 0108.\n";
        return result;
    }
    result.connected = true;

    const bool warmup = hid.sendLive(rainbow(0));
    const auto warmStats = hid.getMetrics();
    if (!warmup || warmStats.ioFailures || warmStats.header.first != 1 || warmStats.apply.first != 1) {
        std::cout << "Warmup (excluded from rate)\n";
        showMetrics(warmStats);
        if (!warmup || warmStats.ioFailures || warmStats.header.unexpected || warmStats.apply.unexpected) {
            result.fatal = true;
            return result;
        }
    }
    hid.clearMetrics();
    std::vector<double> durations;
    const auto start = Clock::now();
    const auto end = start + std::chrono::seconds(seconds);
    unsigned long long frames = 0;
    bool failed = false;
    while (!interrupted && Clock::now() < end) {
        const auto frameStart = Clock::now();
        if (!hid.sendLive(rainbow(frames+1))) {
            failed = true;
            break;
        }
        ++frames;
        durations.push_back(std::chrono::duration<double,std::milli>(Clock::now()-frameStart).count());
    }
    const auto elapsed = std::chrono::duration<double>(Clock::now()-start).count();
    result.fps = elapsed > 0 ? frames / elapsed : 0;
    const auto& m = hid.getMetrics();
    const auto retries = m.header.recovered + m.apply.recovered;
    const auto delayed = m.header.polled + m.apply.polled;
    result.fatal = failed || m.ioFailures || m.header.unexpected || m.apply.unexpected;
    result.passed = !interrupted && !result.fatal && frames > 0 && elapsed >= seconds &&
                   m.header.accepted() == frames && m.apply.accepted() == frames &&
                   m.pageWrites == 6*frames && m.writes == 8*frames + retries &&
                   retries*200 <= frames && delayed*100 <= frames;
    std::cout << "  Retry rate=" << 100.0*retries/std::max(1ULL,frames)
              << "%; poll-only rate=" << 100.0*delayed/std::max(1ULL,frames) << "%\n";
    std::cout << "  Final "; showTiming(hid.currentTiming());
    std::cout << " | min header/apply=" << hid.headerMinimum() << "/" << hid.applyMinimum()
              << " ms; effective tail=" << hid.effectiveTail() << " ms; gap=" << hid.gap() << " ms\n";
    double p95 = 0, worst = 0;
    if (!durations.empty()) {
        std::sort(durations.begin(), durations.end());
        p95 = durations[(durations.size()-1)*95/100];
        worst = durations.back();
    }
    std::cout << std::fixed << std::setprecision(2)
              << (interrupted ? "INTERRUPTED" : result.passed ? "PASS" : "REJECTED")
              << ": " << result.fps << " acknowledged FPS, " << frames << " frames in "
              << elapsed << " s; p95=" << p95 << " ms, max=" << worst << " ms\n";
    showMetrics(m);
    return result;
}
static unsigned number(const char* s, unsigned min, unsigned max) {
    std::string input(s);
    std::size_t pos=0;
    auto n=std::stoul(input,&pos);
    if (pos != input.size() || n<min || n>max)
        throw std::runtime_error("Argument out of permitted range");
    return static_cast<unsigned>(n);
}
static void restorePause() { if (!interrupted) std::this_thread::sleep_for(std::chrono::milliseconds(700)); }

int main(int argc, char** argv) {
    std::signal(SIGINT,onSignal);
    std::signal(SIGTERM,onSignal);
    unsigned seconds=5, confirm=10;
    bool single=false, adaptive=false;
    LiveTiming requested{};
    try {
        for (int i=1; i<argc; ++i) {
            const std::string flag=argv[i];
            if (flag=="--adaptive") adaptive=true;
            else if (flag=="--gap" && i+1<argc) requested.gap=number(argv[++i],0,6);
            else if (flag=="--seconds" && i+1<argc) seconds=number(argv[++i],1,180);
            else if (flag=="--confirm" && i+1<argc) confirm=number(argv[++i],10,180);
            else if (flag=="--timing" && i+4<argc) {
                single=true;
                requested.header=number(argv[++i],1,5);
                requested.page=number(argv[++i],1,2);
                requested.tail=number(argv[++i],1,6);
                requested.apply=number(argv[++i],1,5);
            } else {
                throw std::runtime_error("Usage: ./benchmark [--adaptive] [--gap 0] [--seconds 5] [--confirm 10] [--timing HEADER PAGE TAIL APPLY]");
            }
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 2;
    }

    std::cout << "F75 Max Linux timing lab — USB-C, revision 0108, six pages only.\n"
              << "Close OpenRGB and other keyboard control software first. No persistent lighting writes.\n"
              << "Rainbow should be visible; Ctrl+C stops testing.\n" << std::flush;
    if (single || adaptive) {
        const auto r=runCase(requested,seconds,adaptive);
        return interrupted ? 130 : r.passed ? 0 : 1;
    }

    LiveTiming best=requested;
    const auto baseline = runCase(best,seconds);
    if (!baseline.passed) {
        std::cout << "Baseline did not pass; stop before faster settings.\n";
        return interrupted ? 130 : 1;
    }
    double bestFps=baseline.fps;
    // One field at a time; never skip over a rejected value. If a timing
    // fails, restore the last tested clean candidate before another trial.
    for (auto field : {&LiveTiming::header, &LiveTiming::apply, &LiveTiming::page, &LiveTiming::tail}) {
        while (!interrupted && best.*field > 1) {
            auto trial=best;
            --(trial.*field);
            restorePause();
            const auto r=runCase(trial,seconds);
            if (interrupted) break;
            if (!r.connected || r.fatal) return 1;
            if (!r.passed) {
                std::cout << "Keeping previous candidate; not testing lower values for this field.\n";
                // Confirm last passing profile recovers before further tests.
                restorePause();
                const auto restored=runCase(best,seconds);
                if (!restored.passed) {
                    std::cout << "Previous timing failed. Stop; return to v0.1.7.\n";
                    return interrupted ? 130 : 1;
                }
                bestFps=restored.fps;
                break;
            }
            if (r.fps + 0.5 < bestFps) {
                std::cout << "Passed but slower; retaining previous timing.\n";
                break;
            }
            best=trial;
            bestFps=r.fps;
        }
    }
    if (interrupted) return 130;
    std::cout << "\nBASELINE: " << baseline.fps << " FPS\n"
              << "CANDIDATE: "; showTiming(best);
    std::cout << " | " << bestFps << " FPS\n"
              << "Starting longer confirmation.\n" << std::flush;
    restorePause();
    const auto longRun=runCase(best,confirm);
    if (!longRun.passed) {
        std::cout << "Final confirmation did NOT pass. Do not adopt the experimental timing.\n";
        return interrupted ? 130 : 1;
    }
    std::cout << "\nCONFIRMED CANDIDATE: "; showTiming(best);
    std::cout << " | " << longRun.fps << " acknowledged FPS over " << confirm << " s\n"
              << "Check visible RGB smoothness too. Nothing was installed or saved to keyboard memory.\n";
    return 0;
}
