#pragma once
// Viewer side record of every USB/IP message in both directions, one line each.
// Data is shown as length, CRC32 and the first 16 bytes, which is enough to compare what left this PC
// with what the host wrote to the phone. Not thread safe: the caller holds one lock.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "UsbIpProtocol.h"

namespace UsbTraceFmt {
inline uint32_t Crc32(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; ++i) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

inline std::string Data(const uint8_t* p, size_t n) {
    if (!n) return "len=0";
    char head[48];
    snprintf(head, sizeof(head), "len=%zu crc=%08X data=", n, Crc32(p, n));
    std::string s = head;
    for (size_t i = 0; i < n && i < 16; ++i) {
        char b[4];
        snprintf(b, sizeof(b), "%02X ", p[i]);
        s += b;
    }
    if (n > 16) s += "...";
    return s;
}
} // namespace UsbTraceFmt

struct UsbTrace {
    std::vector<uint8_t> buf[2];                                   // 0: from driver, 1: from host
    std::map<uint32_t, std::pair<unsigned long long, bool>> sent;  // seqnum -> time, is OUT
    unsigned lines = 0;
    static constexpr unsigned kMaxLines = 100000;

    template <class Emit>
    void Feed(bool fromDriver, const uint8_t* p, size_t n, unsigned long long nowMs, Emit emit) {
        using namespace UsbIpProto;
        std::vector<uint8_t>& b = buf[fromDriver ? 0 : 1];
        b.insert(b.end(), p, p + n);
        size_t off = 0;
        while (b.size() - off >= sizeof(OpHeader)) {
            const uint8_t* m = b.data() + off;
            const size_t have = b.size() - off;
            size_t len = 0;
            if (m[0] == 0x01 && m[1] == 0x11) {
                len = fromDriver ? sizeof(OpReqImport) : sizeof(OpRepImport);
                if (have < len) break;
                off += len;
                continue;
            }
            if (have < sizeof(UsbIpHeader)) break;
            UsbIpHeader h{};
            memcpy(&h, m, sizeof(h));
            len = sizeof(h);
            const uint32_t cmd = ntohl(h.base.command), seq = ntohl(h.base.seqnum);
            const uint32_t ep = ntohl(h.base.ep), dir = ntohl(h.base.direction);
            char line[220];
            std::string data;
            if (cmd == CMD_SUBMIT) {
                const uint32_t xfer = ntohl(static_cast<uint32_t>(h.u.cmd_submit.transfer_buffer_length));
                if (xfer > 16u * 1024 * 1024) { off = b.size(); break; }
                if (dir == 0) len += xfer;
                if (have < len) break;
                sent[seq] = { nowMs, dir == 0 };
                if (sent.size() > 4096) sent.erase(sent.begin());
                int used = snprintf(line, sizeof(line), "DRV>  seq=%u ep%u %s req=%u flags=%X", seq, ep, dir ? "IN " : "OUT",
                                    xfer, ntohl(h.u.cmd_submit.transfer_flags));
                if (ep == 0) {
                    const uint8_t* s = h.u.cmd_submit.setup;
                    snprintf(line + used, sizeof(line) - used, " setup=%02X %02X %02X %02X %02X %02X %02X %02X",
                             s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]);
                }
                data = line;
                if (dir == 0 && xfer) data += " " + UsbTraceFmt::Data(m + sizeof(h), xfer);
            } else if (cmd == RET_SUBMIT) {
                const uint32_t actual = ntohl(static_cast<uint32_t>(h.u.ret_submit.actual_length));
                const bool in = dir == 1;
                if (in) {
                    if (actual > 16u * 1024 * 1024) { off = b.size(); break; }
                    len += actual;
                }
                if (have < len) break;
                long long rtt = -1;
                auto it = sent.find(seq);
                if (it != sent.end()) { rtt = static_cast<long long>(nowMs - it->second.first); sent.erase(it); }
                snprintf(line, sizeof(line), "<HOST seq=%u ep%u %s status=%d actual=%u rtt=%lldms", seq, ep, in ? "IN " : "OUT",
                         static_cast<int>(ntohl(static_cast<uint32_t>(h.u.ret_submit.status))), actual, rtt);
                data = line;
                if (in && actual) data += " " + UsbTraceFmt::Data(m + sizeof(h), actual);
            } else {
                if (have < len) break;
                if (cmd == CMD_UNLINK) snprintf(line, sizeof(line), "DRV>  seq=%u CANCEL seq=%u", seq, ntohl(h.u.cmd_unlink.seqnum));
                else if (cmd == RET_UNLINK) snprintf(line, sizeof(line), "<HOST seq=%u cancel confirmed", seq);
                else snprintf(line, sizeof(line), "unknown message cmd=%u from %s", cmd, fromDriver ? "driver" : "host");
                data = line;
            }
            if (lines < kMaxLines) { ++lines; emit(data); }
            off += len;
        }
        b.erase(b.begin(), b.begin() + off);
    }
};
