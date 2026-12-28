// SPDX-License-Identifier: GPL-2.0-or-later
#include "hid_transport.h"
#include <cassert>
#include <deque>

static std::deque<int> replies;
static unsigned writes;
static unsigned char opcode;
static hid_device_info device{};
extern "C" {
hid_device_info* hid_enumerate(unsigned short vid, unsigned short pid) {
    assert(vid == 0xc45 && pid == 0x800a);
    device.path = const_cast<char*>("mock");
    device.product_string = const_cast<wchar_t*>(L"AULA F75Max");
    device.interface_number = 3;
    device.usage_page = 0xff13;
    device.usage = 1;
    device.release_number = 0x108;
    return &device;
}
void hid_free_enumeration(hid_device_info*) {}
hid_device* hid_open_path(const char*) { return reinterpret_cast<hid_device*>(&device); }
void hid_close(hid_device*) {}
int hid_get_report_descriptor(hid_device*, unsigned char* buf, size_t) {
    const unsigned char desc[] = {6,19,255,149,64,177};
    std::copy(std::begin(desc),std::end(desc),buf);
    return sizeof(desc);
}
int hid_send_feature_report(hid_device*, const unsigned char* buf, size_t size) {
    ++writes;
    opcode = buf[2];
    return size;
}
int hid_get_feature_report(hid_device*, unsigned char* buf, size_t) {
    assert(!replies.empty());
    const int status = replies.front();
    replies.pop_front();
    if (status < 0) return -1;
    buf[1] = 4;
    buf[2] = status == 256 ? 0x18 : opcode;
    buf[4] = status;
    return 65;
}
}

int main() {
    using namespace max75;
    HidTransport hid({1,1,1,1},true);
    assert(hid.connectWiredOnly());
    replies = {1,1,1,1,0,1,255,1};
    assert(hid.sendLive({}));
    assert(hid.getMetrics().header.polled == 1);
    assert(hid.getMetrics().apply.recovered == 1);
    assert(hid.currentTiming().header == 2 && hid.currentTiming().apply == 1);
    assert(hid.getMetrics().pageWrites == 6 && writes == 13);
    hid.clearMetrics();
    replies = {256,1,1};
    assert(hid.sendLive({}));
    assert(hid.getMetrics().header.unexpected == 1);
    assert(hid.getMetrics().header.pending == 0);
    for (auto sequence : {std::deque<int>{255,255}, std::deque<int>{0,0,0,0}, std::deque<int>{-1}}) {
        replies = sequence;
        hid.clearMetrics();
        assert(!hid.sendLive({}));
        assert(hid.getMetrics().header.failed == 1);
        assert(hid.getMetrics().pageWrites == 0 && !hid.getMetrics().apply.accepted());
        assert(replies.empty());
    }
    hid.clearMetrics();
    replies = {1,255,255};
    assert(!hid.sendLive({}));
    assert(hid.getMetrics().apply.failed == 1 && hid.getMetrics().apply.exhausted == 1);
    assert(hid.getMetrics().pageWrites == 6);
}
