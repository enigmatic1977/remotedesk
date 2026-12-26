#pragma once
// Input over UDP without losing clicks: every packet repeats all unacknowledged button / key events
// in order; the receiver applies each sequence number once. Mouse moves are sent only once.
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>
#include "RemoteInput.h"

namespace InputLink {
#pragma pack(push, 1)
struct Item { uint32_t seq; RemoteInputEvent ev; };
struct Header { char magic[4]; uint32_t epoch; };
#pragma pack(pop)

class Sender {
public:
    explicit Sender(uint32_t epoch) : m_epoch(epoch) {}
    // Packet for this event (ev == nullptr: repeat what is still unacknowledged; empty if nothing)
    std::vector<uint8_t> Packet(const RemoteInputEvent* ev) {
        std::vector<Item> items(m_pending.begin(), m_pending.end());
        if (ev) {
            const Item item{ ++m_seq, *ev };
            items.push_back(item);
            if (static_cast<RemoteInputType>(ev->type) != RemoteInputType::MouseMove) {
                m_pending.push_back(item);
                if (m_pending.size() > 64) m_pending.pop_front();
            }
        }
        if (items.empty()) return {};
        Header h{ { 'I', 'N', 'P', '2' }, m_epoch };
        std::vector<uint8_t> out(sizeof(h) + items.size() * sizeof(Item));
        memcpy(out.data(), &h, sizeof(h));
        memcpy(out.data() + sizeof(h), items.data(), items.size() * sizeof(Item));
        return out;
    }
    void Ack(uint32_t epoch, uint32_t seq) {
        if (epoch != m_epoch) return;
        while (!m_pending.empty() && m_pending.front().seq <= seq) m_pending.pop_front();
    }
    bool Waiting() const { return !m_pending.empty(); }
    void Clear() { m_pending.clear(); }
private:
    uint32_t m_epoch, m_seq = 0;
    std::deque<Item> m_pending;
};

class Receiver {
public:
    // Calls apply() for events not seen yet; returns false for a foreign packet
    template <class Fn>
    bool Read(const uint8_t* p, size_t n, uint32_t& epoch, uint32_t& ack, Fn apply) {
        Header h;
        if (n < sizeof(h) + sizeof(Item) || (n - sizeof(h)) % sizeof(Item) != 0) return false;
        memcpy(&h, p, sizeof(h));
        if (memcmp(h.magic, "INP2", 4) != 0) return false;
        if (h.epoch != m_epoch) { m_epoch = h.epoch; m_last = 0; }
        for (size_t off = sizeof(h); off < n; off += sizeof(Item)) {
            Item item;
            memcpy(&item, p + off, sizeof(item));
            if (item.seq <= m_last) continue;
            m_last = item.seq;
            apply(item.ev);
        }
        epoch = m_epoch;
        ack = m_last;
        return true;
    }
private:
    uint32_t m_epoch = 0, m_last = 0;
};
} // namespace InputLink
