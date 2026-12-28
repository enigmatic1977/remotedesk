#pragma once
// One H.264 access unit. An empty payload is a heartbeat. Sequence numbers are contiguous:
// after a gap the viewer must wait for the next key frame.
#include <cstdint>
#include <cstring>

#pragma pack(push, 1)
struct VideoHeader { char magic[4]; uint32_t seq; uint16_t width, height, flags, reserved; };
#pragma pack(pop)
constexpr uint16_t kVideoKey = 1;
