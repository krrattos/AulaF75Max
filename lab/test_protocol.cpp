// SPDX-License-Identifier: GPL-2.0-or-later
#include "protocol.h"
#include <cassert>

int main() {
    using namespace max75;
    Frame colors{};
    for (std::size_t i=0; i<colors.size(); ++i)
        colors[i] = static_cast<std::uint32_t>((i * 0x130507u) & 0xffffffu);
    const auto pages = livePages(colors);
    const auto frame = liveFrame(colors);
    for (std::size_t p=0; p<pages.size(); ++p) {
        assert(pages[p][0] == 0);
        assert(std::equal(pages[p].begin()+1, pages[p].end(), frame.begin()+p*64));
    }
    for (std::size_t i=0; i<keys.size(); ++i) {
        const auto offset = (i + (i >= keys.size()-3 ? 2 : 0)) * 4;
        assert(frame[offset] == keys[i].index);
        assert(frame[offset+1] == Byte(colors[i]));
        assert(frame[offset+2] == Byte(colors[i] >> 8));
        assert(frame[offset+3] == Byte(colors[i] >> 16));
    }
    assert(frame[77*4] == 97 && frame[78*4] == 98);
    for (std::size_t i=82*4; i<frame.size(); ++i) assert(frame[i] == 0);
    const auto packets = wirelessStatic(colors);
    assert(packets.size() == 22);
    std::vector<Byte> table;
    for (std::size_t i=0; i<packets.size(); ++i) {
        const auto& p = packets[i];
        assert(p[0] == 0);
        assert(p.back() == Byte(std::accumulate(p.begin()+1,p.end()-1,0)));
        if (i == 0) { assert(p[1] == 5 && p[2] == 0x10); continue; }
        assert(p[1] == 0x14 && p[2] <= 28 && p[3] == i-1);
        table.insert(table.end(),p.begin()+4,p.begin()+4+p[2]);
    }
    assert(table.size() == 576 && table[574] == 0xaa && table[575] == 0x55);
    for (std::size_t i=0; i<keys.size(); ++i) {
        const auto offset = keys[i].index * 4;
        assert(table[offset] == keys[i].index);
        assert(table[offset+1] == Byte(colors[i]));
        assert(table[offset+2] == Byte(colors[i] >> 8));
        assert(table[offset+3] == Byte(colors[i] >> 16));
    }
    Frame mock{}; mock[0] = 0x0000ff; mock[79] = 0x00ff00;
    const auto out = liveFrame(mock);
    assert(out[0] == 1 && out[1] == 255 && out[2] == 0 && out[3] == 0);
    assert(out[324] == 102 && out[325] == 0 && out[326] == 255 && out[327] == 0);
}
