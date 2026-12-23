#pragma once
// Write-behind for bulk OUT URBs on the viewer side.
// Over the relay a round trip takes ~100 ms or more, longer than the write timeout DFT Pro uses on
// the diag port (ERROR_SEM_TIMEOUT / 121). The URB is completed locally at once and still executed
// by the host, in order. The host's later answer is swallowed here.
// Both directions are re-framed into whole USB/IP messages, so a local reply can never land in the
// middle of a split host reply. Not thread safe: the caller holds one lock around every call.
#include <cstring>
#include <set>
#include <vector>
#include "UsbIpProtocol.h"

struct UsbEarlyAck {
    std::vector<uint8_t> fromDriver, fromHost;
    std::set<uint32_t> acked;   // seqnums (wire order) completed locally, host answer still due

    static constexpr size_t kMax = 16 * 1024 * 1024;

    // Bytes read from the virtual host controller. toHost / toDriver receive whole messages.
    void FromDriver(const uint8_t* p, size_t n, std::vector<uint8_t>& toHost, std::vector<uint8_t>& toDriver) {
        using namespace UsbIpProto;
        fromDriver.insert(fromDriver.end(), p, p + n);
        size_t off = 0;
        while (fromDriver.size() - off >= sizeof(OpHeader)) {
            const uint8_t* m = fromDriver.data() + off;
            const size_t have = fromDriver.size() - off;
            size_t len = 0;
            if (m[0] == 0x01 && m[1] == 0x11) {
                len = sizeof(OpReqImport);
                if (have < len) break;
                Copy(toHost, m, len);
            } else {
                if (have < sizeof(UsbIpHeader)) break;
                UsbIpHeader h{};
                memcpy(&h, m, sizeof(h));
                const uint32_t cmd = ntohl(h.base.command);
                len = sizeof(h);
                if (cmd == CMD_SUBMIT) {
                    const bool out = h.base.direction == 0;
                    const uint32_t xfer = ntohl(static_cast<uint32_t>(h.u.cmd_submit.transfer_buffer_length));
                    const int32_t packets = static_cast<int32_t>(ntohl(static_cast<uint32_t>(h.u.cmd_submit.number_of_packets)));
                    if (xfer > kMax) { Copy(toHost, m, have); off += have; break; } // let the host resync
                    if (out) len += xfer;
                    if (packets > 0 && packets <= 4096) len += static_cast<size_t>(packets) * 16;
                    if (have < len) break;
                    Copy(toHost, m, len);
                    // bulk OUT only (never EP0, never isochronous)
                    if (out && h.base.ep != 0 && packets <= 0) {
                        acked.insert(h.base.seqnum);
                        UsbIpHeader r{};
                        r.base = h.base;
                        r.base.command = htonl(RET_SUBMIT);
                        r.u.ret_submit.actual_length = static_cast<int32_t>(htonl(xfer));
                        Copy(toDriver, reinterpret_cast<const uint8_t*>(&r), sizeof(r));
                    }
                } else if (cmd == CMD_UNLINK && acked.count(h.u.cmd_unlink.seqnum)) {
                    // Already reported as done: the host must NOT cancel the write
                    UsbIpHeader r{};
                    r.base = h.base;
                    r.base.command = htonl(RET_UNLINK);
                    Copy(toDriver, reinterpret_cast<const uint8_t*>(&r), sizeof(r));
                } else {
                    Copy(toHost, m, len);
                }
            }
            off += len;
        }
        fromDriver.erase(fromDriver.begin(), fromDriver.begin() + off);
    }

    // Bytes received from the host. Returns the number of early-acked writes that failed there.
    int FromHost(const uint8_t* p, size_t n, std::vector<uint8_t>& toDriver) {
        using namespace UsbIpProto;
        fromHost.insert(fromHost.end(), p, p + n);
        size_t off = 0;
        int failed = 0;
        while (fromHost.size() - off >= sizeof(OpHeader)) {
            const uint8_t* m = fromHost.data() + off;
            const size_t have = fromHost.size() - off;
            size_t len = 0;
            if (m[0] == 0x01 && m[1] == 0x11) {
                len = sizeof(OpRepImport);
                if (have < len) break;
                Copy(toDriver, m, len);
            } else {
                if (have < sizeof(UsbIpHeader)) break;
                UsbIpHeader h{};
                memcpy(&h, m, sizeof(h));
                len = sizeof(h);
                const bool submit = ntohl(h.base.command) == RET_SUBMIT;
                if (submit && ntohl(h.base.direction) == 1) {
                    const uint32_t got = ntohl(static_cast<uint32_t>(h.u.ret_submit.actual_length));
                    if (got > kMax) { Copy(toDriver, m, have); off += have; break; }
                    len += got;
                }
                if (have < len) break;
                if (submit && acked.erase(h.base.seqnum)) {
                    if (h.u.ret_submit.status != 0) ++failed;
                } else {
                    Copy(toDriver, m, len);
                }
            }
            off += len;
        }
        fromHost.erase(fromHost.begin(), fromHost.begin() + off);
        return failed;
    }

private:
    static void Copy(std::vector<uint8_t>& to, const uint8_t* p, size_t n) { to.insert(to.end(), p, p + n); }
};
