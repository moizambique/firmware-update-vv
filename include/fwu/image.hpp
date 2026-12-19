#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "fwu/flash.hpp"

namespace fwu {

constexpr uint32_t kImageMagic = 0x4D495746;  // "FWIM" little-endian
constexpr uint32_t kHeaderSize = 32;
constexpr uint32_t kMaxPayload = kSlotSize - kHeaderSize;

// 32-byte little-endian header stored at the start of a slot.
//   0 magic | 4 header_version | 8 version | 12 payload_len | 16 payload_crc
//   20 flags | 24 reserved | 28 header_crc (CRC-32 of bytes 0..27)
struct ImageHeader {
    uint32_t header_version = 1;
    uint32_t version = 0;
    uint32_t payload_len = 0;
    uint32_t payload_crc = 0;
};

void serialize_header(const ImageHeader& h, uint8_t out[kHeaderSize]);

// True if magic, header version, header CRC and a non-zero version and length are valid.
// The length is not range-checked here: callers compare it with kMaxPayload.
bool parse_header(const uint8_t in[kHeaderSize], ImageHeader& out);

// Build header + payload as one contiguous image (used by tools and tests).
std::vector<uint8_t> build_image(uint32_t version, const std::vector<uint8_t>& payload);

}  // namespace fwu
