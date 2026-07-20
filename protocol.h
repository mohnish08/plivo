// protocol.h — wire format between OUR sender and OUR receiver.
// Harness format (47010 in, 47020 out) is untouched: 4B BE seq + 160B payload.
// This header governs 47001/47002/47003/47004 (our design).
//
// Design: sliding-window (window=2) convolutional XOR FEC.
//   parity(i) = payload(i) XOR payload(i+1)
// Every data frame is covered by TWO independent parity packets (its own
// and its predecessor's), giving burst-2 loss tolerance at ~1x extra
// bandwidth — stronger than block-interleaved XOR at similar cost.
//
// Wire packets are all PKT_LEN (164B) — same size as the harness leg, no
// separate type byte. The MSB of the 4B seq-field distinguishes DATA (0)
// from PARITY (1); the low 31 bits carry the sequence / base index.
#pragma once
#include <cstdint>
#include <cstring>
#include <arpa/inet.h>

static constexpr int PAYLOAD_BYTES = 160;
static constexpr int PKT_LEN = 4 + PAYLOAD_BYTES;   // 164, matches harness leg size

static constexpr uint32_t PARITY_FLAG = 0x80000000u;
static constexpr uint32_t SEQ_MASK    = 0x7FFFFFFFu;

// Send parity for 9 out of every 10 base indices (skip when base_seq % PARITY_SKIP == PARITY_SKIP-1).
// Keeps measured overhead safely under the 2.0x cap while covering ~90% with
// double redundancy and 100% with at least single coverage most of the time.
static constexpr uint32_t PARITY_SKIP = 10;

// How many recent seqs the receiver keeps around for XOR recovery / dedup.
// Must comfortably exceed any realistic reorder/jitter span at the delay
// budgets we grade at (each unit = 20ms of source data).
static constexpr uint32_t RECOVERY_HORIZON = 128;

// ---- serialize helpers ----

inline void put_u32(uint8_t* buf, uint32_t v) {
    uint32_t n = htonl(v);
    memcpy(buf, &n, 4);
}
inline uint32_t get_u32(const uint8_t* buf) {
    uint32_t n;
    memcpy(&n, buf, 4);
    return ntohl(n);
}

inline bool is_parity_field(uint32_t field) { return (field & PARITY_FLAG) != 0; }
inline uint32_t seq_of_field(uint32_t field) { return field & SEQ_MASK; }
inline uint32_t make_data_field(uint32_t seq) { return seq & SEQ_MASK; }
inline uint32_t make_parity_field(uint32_t base_seq) { return (base_seq & SEQ_MASK) | PARITY_FLAG; }

inline int build_data_pkt(uint8_t* out, uint32_t seq, const uint8_t* payload) {
    put_u32(out, make_data_field(seq));
    memcpy(out + 4, payload, PAYLOAD_BYTES);
    return PKT_LEN;
}

inline int build_parity_pkt(uint8_t* out, uint32_t base_seq, const uint8_t* xor_payload) {
    put_u32(out, make_parity_field(base_seq));
    memcpy(out + 4, xor_payload, PAYLOAD_BYTES);
    return PKT_LEN;
}

inline void xor_payload(uint8_t* dst, const uint8_t* src) {
    for (int i = 0; i < PAYLOAD_BYTES; i++) dst[i] ^= src[i];
}

inline bool should_send_parity(uint32_t base_seq) {
    return (base_seq % PARITY_SKIP) != (PARITY_SKIP - 1);
}
