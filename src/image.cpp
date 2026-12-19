#include "fwu/image.hpp"

#include <cstring>

#include "fwu/crc32.hpp"

namespace fwu {
namespace {

void put32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

void serialize_header(const ImageHeader& h, uint8_t out[kHeaderSize]) {
    std::memset(out, 0, kHeaderSize);
    put32(out + 0, kImageMagic);
    put32(out + 4, h.header_version);
    put32(out + 8, h.version);
    put32(out + 12, h.payload_len);
    put32(out + 16, h.payload_crc);
    put32(out + 28, crc32(out, 28));
}

bool parse_header(const uint8_t in[kHeaderSize], ImageHeader& out) {
    if (get32(in + 0) != kImageMagic) return false;
    if (get32(in + 28) != crc32(in, 28)) return false;
    ImageHeader h;
    h.header_version = get32(in + 4);
    h.version = get32(in + 8);
    h.payload_len = get32(in + 12);
    h.payload_crc = get32(in + 16);
    if (h.header_version != 1 || h.version == 0 || h.payload_len == 0) {
        return false;
    }
    out = h;
    return true;
}

std::vector<uint8_t> build_image(uint32_t version, const std::vector<uint8_t>& payload) {
    ImageHeader h;
    h.version = version;
    h.payload_len = static_cast<uint32_t>(payload.size());
    h.payload_crc = crc32(payload.data(), payload.size());
    std::vector<uint8_t> img(kHeaderSize + payload.size());
    serialize_header(h, img.data());
    if (!payload.empty()) std::memcpy(img.data() + kHeaderSize, payload.data(), payload.size());
    return img;
}

}  // namespace fwu
