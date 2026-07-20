# NOTES

Design:
- Immediate forwarding of received frames.
- Sliding-window XOR parity protecting adjacent frames.
- Duplicate suppression.
- Opportunistic XOR recovery.
- No retransmissions.

Recommended grading delay: 50 ms.

Limitations:
Burst losses affecting both members of a parity pair cannot always be recovered.
