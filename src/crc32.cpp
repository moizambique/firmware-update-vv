#include "fwu/crc32.hpp"

namespace fwu {

uint32_t crc32(const uint8_t* data, size_t len, uint32_t prev) {
    uint32_t crc = ~prev;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320u & (~(crc & 1u) + 1u));
        }
    }
    return ~crc;
}

}  // namespace fwu
