#pragma once
#include <cstddef>
#include <cstdint>

namespace fwu {

// Standard CRC-32 (IEEE 802.3, same as zlib). Pass the previous result as `prev` to chain calls.
uint32_t crc32(const uint8_t* data, size_t len, uint32_t prev = 0);

}  // namespace fwu
