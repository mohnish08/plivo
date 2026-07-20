// SENDER — forwards each frame from the harness source to the relay the
// instant it arrives (zero added delay). Maintains a 1-frame lookahead to
// compute sliding-window parity: parity(i) = payload(i) XOR payload(i+1),
// sent right after frame i+1 arrives. Every data frame therefore ends up
// covered by two independent parities (its own and its predecessor's).
// See protocol.h for wire format / skip schedule. No feedback path used.
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#include "protocol.h"

int main() {
    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in in_addr{};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47010);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (sockaddr*)&in_addr, sizeof in_addr) < 0) {
        perror("bind 47010");
        return 1;
    }

    int out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in relay{};
    relay.sin_family = AF_INET;
    relay.sin_port = htons(47001);
    relay.sin_addr.s_addr = inet_addr("127.0.0.1");

    uint8_t  prev_payload[PAYLOAD_BYTES];
    uint32_t prev_seq = 0;
    bool     have_prev = false;

    uint8_t inbuf[2048];
    uint8_t outbuf[PKT_LEN];

    for (;;) {
        ssize_t n = recvfrom(in_fd, inbuf, sizeof inbuf, 0, nullptr, nullptr);
        if (n < 4 + PAYLOAD_BYTES) continue;   // malformed/short, ignore

        uint32_t seq = get_u32(inbuf);
        const uint8_t* payload = inbuf + 4;

        // 1) Forward the data frame immediately — this is the only thing
        //    that determines latency, so it never waits on FEC bookkeeping.
        int len = build_data_pkt(outbuf, seq, payload);
        sendto(out_fd, outbuf, len, 0, (sockaddr*)&relay, sizeof relay);

        // 2) Sliding-window parity: now that frame `seq` has arrived, we
        //    can emit parity(prev_seq) = prev_payload XOR payload, covering
        //    the pair (prev_seq, seq). Adds a 1-frame (~20ms) lookahead but
        //    never delays the data path above.
        if (have_prev && seq == prev_seq + 1 && should_send_parity(prev_seq)) {
            uint8_t xor_buf[PAYLOAD_BYTES];
            memcpy(xor_buf, prev_payload, PAYLOAD_BYTES);
            xor_payload(xor_buf, payload);
            int plen = build_parity_pkt(outbuf, prev_seq, xor_buf);
            sendto(out_fd, outbuf, plen, 0, (sockaddr*)&relay, sizeof relay);
        }

        memcpy(prev_payload, payload, PAYLOAD_BYTES);
        prev_seq = seq;
        have_prev = true;
    }
    return 0;
}
