// RECEIVER — forwards every data frame to the harness player the instant
// it arrives (dedup by seq). Keeps a bounded horizon of recent payloads
// and parities; on a gap, tries both recovery routes for sliding-window
// parity(i)=payload(i)^payload(i+1): recover i from (i-1,parity(i-1)) or
// from (i+1,parity(i)), whichever becomes available first. No feedback.
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include "protocol.h"

struct Slot {
    bool has_data = false;
    bool has_parity = false;   // parity(seq) = payload(seq) ^ payload(seq+1)
    uint8_t data[PAYLOAD_BYTES];
    uint8_t parity[PAYLOAD_BYTES];
};

static int out_fd;
static sockaddr_in player;
static std::unordered_set<uint32_t> forwarded;
static std::unordered_map<uint32_t, Slot> slots;
static uint32_t max_seq_seen = 0;
static bool any_seq_seen = false;

static void forward(uint32_t seq, const uint8_t* payload) {
    if (!forwarded.insert(seq).second) return;
    uint8_t pkt[4 + PAYLOAD_BYTES];
    put_u32(pkt, seq);
    memcpy(pkt + 4, payload, PAYLOAD_BYTES);
    sendto(out_fd, pkt, sizeof pkt, 0, (sockaddr*)&player, sizeof player);
}

// Try to recover `seq` from either neighbor route; forward + store if recovered.
static void try_recover(uint32_t seq) {
    if (forwarded.count(seq)) return;
    auto it = slots.find(seq);
    if (it != slots.end() && it->second.has_data) return;

    uint8_t recovered[PAYLOAD_BYTES];
    bool ok = false;

    if (seq > 0) {
        auto p = slots.find(seq - 1);
        if (p != slots.end() && p->second.has_parity) {
            auto d = slots.find(seq - 1);
            if (d != slots.end() && d->second.has_data) {
                memcpy(recovered, p->second.parity, PAYLOAD_BYTES);
                xor_payload(recovered, d->second.data);
                ok = true;
            }
        }
    }
    if (!ok) {
        auto p = slots.find(seq);
        auto d = slots.find(seq + 1);
        if (p != slots.end() && p->second.has_parity &&
            d != slots.end() && d->second.has_data) {
            memcpy(recovered, p->second.parity, PAYLOAD_BYTES);
            xor_payload(recovered, d->second.data);
            ok = true;
        }
    }
    if (!ok) return;

    forward(seq, recovered);
    Slot& s = slots[seq];
    memcpy(s.data, recovered, PAYLOAD_BYTES);
    s.has_data = true;
}

static void evict_old() {
    if (!any_seq_seen || max_seq_seen < RECOVERY_HORIZON) return;
    uint32_t floor_seq = max_seq_seen - RECOVERY_HORIZON;
    for (auto it = slots.begin(); it != slots.end(); ) {
        if (it->first < floor_seq) it = slots.erase(it);
        else ++it;
    }
}

int main() {
    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in in_addr{};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47002);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (sockaddr*)&in_addr, sizeof in_addr) < 0) {
        perror("bind 47002");
        return 1;
    }

    out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    player = sockaddr_in{};
    player.sin_family = AF_INET;
    player.sin_port = htons(47020);
    player.sin_addr.s_addr = inet_addr("127.0.0.1");

    uint8_t buf[2048];
    for (;;) {
        ssize_t n = recvfrom(in_fd, buf, sizeof buf, 0, nullptr, nullptr);
        if (n < PKT_LEN) continue;

        uint32_t field = get_u32(buf);
        const uint8_t* payload = buf + 4;

        if (!is_parity_field(field)) {
            uint32_t seq = seq_of_field(field);
            forward(seq, payload);

            Slot& s = slots[seq];
            if (!s.has_data) {
                memcpy(s.data, payload, PAYLOAD_BYTES);
                s.has_data = true;
            }
            if (!any_seq_seen || seq > max_seq_seen) { max_seq_seen = seq; any_seq_seen = true; }

            // This frame may complete a recovery for its neighbors.
            if (seq > 0) try_recover(seq - 1);
            try_recover(seq + 1);
        } else {
            uint32_t base = seq_of_field(field);
            Slot& s = slots[base];
            if (!s.has_parity) {
                memcpy(s.parity, payload, PAYLOAD_BYTES);
                s.has_parity = true;
            }
            try_recover(base);
            try_recover(base + 1);
        }

        evict_old();
    }
    return 0;
}
