// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "layout.h"
#include <algorithm>
#include <array>
#include <numeric>
#include <vector>

namespace max75 {

using Byte = std::uint8_t;
using WiredPacket = std::array<Byte, 65>;   // 0 report ID + 64 data bytes
using RadioPacket = std::array<Byte, 33>;   // 0 report ID + 32 data bytes

// The F75 Max's 80 keys plus two reserved records need only 328 data bytes.
// Firmware 0108 accepts the complete frame in six 64-byte pages.
inline constexpr std::size_t compactLivePages = (4 * (keys.size() + 2) + 63) / 64;
inline constexpr std::size_t compatibilityLivePages = 8;
static_assert(compactLivePages == 6);

inline WiredPacket command(Byte opcode, Byte pages = 0) {
    WiredPacket p{};
    p[1] = 0x04;
    p[2] = opcode;
    p[9] = pages;
    return p;
}

inline void record(Byte* destination, Byte index, std::uint32_t color) {
    // OpenRGB's RGBColor has red in its least significant byte.
    destination[0] = index;
    destination[1] = Byte(color);
    destination[2] = Byte(color >> 8);
    destination[3] = Byte(color >> 16);
}

// The live data follows OEM key order (not the sparse persistent table).
inline std::array<Byte, 64 * compatibilityLivePages> liveFrame(const Frame& colors) {
    std::array<Byte, 64 * compatibilityLivePages> data{};
    size_t next = 0;
    for (size_t i = 0; i < keys.size() - 3; ++i) {
        record(data.data() + next, keys[i].index, colors[i]);
        next += 4;
    }
    // These slots are included in the manufacturer's stream but have no key.
    for (Byte index : {Byte(97), Byte(98)}) {
        record(data.data() + next, index, 0);
        next += 4;
    }
    for (size_t i = keys.size() - 3; i < keys.size(); ++i) {
        record(data.data() + next, keys[i].index, colors[i]);
        next += 4;
    }
    return data;
}

inline std::array<WiredPacket, compatibilityLivePages> livePages(const Frame& colors) {
    const auto data = liveFrame(colors);
    std::array<WiredPacket, compatibilityLivePages> pages{};
    for (size_t i = 0; i < pages.size(); ++i) {
        std::copy_n(data.begin() + i * 64, 64, pages[i].begin() + 1);
    }
    return pages;
}

inline void checksum(RadioPacket& p) {
    p.back() = Byte(std::accumulate(p.begin() + 1, p.end() - 1, 0));
}

inline RadioPacket batteryQuery() {
    RadioPacket p{};
    p[1] = 0x20;
    p[2] = 0x01;
    checksum(p);
    return p;
}

// This table is the receiver's configuration command, used only on an explicit
// static apply. The keyboard may retain the table across power cycles.
inline std::vector<RadioPacket> wirelessStatic(const Frame& colors) {
    std::array<Byte, 576> table{};
    for (size_t i = 0; i < keys.size(); ++i) {
        record(table.data() + keys[i].index * 4, keys[i].index, colors[i]);
    }
    for (Byte index : {Byte(97), Byte(98)}) {
        record(table.data() + index * 4, index, 0);
    }
    table[574] = 0xaa;
    table[575] = 0x55;

    RadioPacket mode{};
    mode[1] = 0x05;
    mode[2] = 0x10;
    mode[4] = 0x80;
    mode[13] = 5;
    mode[18] = 0xaa;
    mode[19] = 0x55;
    checksum(mode);

    std::vector<RadioPacket> result{mode};
    for (size_t offset = 0; offset < table.size(); offset += 28) {
        RadioPacket p{};
        auto len = std::min<size_t>(28, table.size() - offset);
        p[1] = 0x14;
        p[2] = Byte(len);
        p[3] = Byte(offset / 28);
        std::copy_n(table.begin() + offset, len, p.begin() + 4);
        checksum(p);
        result.push_back(p);
    }
    return result;
}

} // namespace max75
