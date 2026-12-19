#include <cstring>
#include <string>
#include <vector>

#include "check.hpp"
#include "fwu/crc32.hpp"
#include "fwu/image.hpp"
#include "fwu/sim_flash.hpp"

using namespace fwu;

TEST(crc32_matches_standard_check_value) {
    const std::string s = "123456789";
    CHECK(crc32(reinterpret_cast<const uint8_t*>(s.data()), s.size()) == 0xCBF43926u);
}

TEST(crc32_can_be_chained) {
    const std::string s = "123456789";
    const auto* p = reinterpret_cast<const uint8_t*>(s.data());
    CHECK(crc32(p + 4, 5, crc32(p, 4)) == 0xCBF43926u);
}

TEST(header_round_trip) {
    ImageHeader h;
    h.version = 7;
    h.payload_len = 123;
    h.payload_crc = 0xDEADBEEF;
    uint8_t raw[kHeaderSize];
    serialize_header(h, raw);
    ImageHeader out;
    CHECK(parse_header(raw, out));
    CHECK(out.version == 7 && out.payload_len == 123 && out.payload_crc == 0xDEADBEEFu);
}

TEST(header_rejects_every_single_bit_flip) {
    ImageHeader h;
    h.version = 3;
    h.payload_len = 64;
    h.payload_crc = 1;
    uint8_t raw[kHeaderSize];
    serialize_header(h, raw);
    for (uint32_t byte = 0; byte < kHeaderSize; ++byte) {
        for (int bit = 0; bit < 8; ++bit) {
            uint8_t copy[kHeaderSize];
            std::memcpy(copy, raw, kHeaderSize);
            copy[byte] ^= static_cast<uint8_t>(1u << bit);
            ImageHeader out;
            CHECK(!parse_header(copy, out));
        }
    }
}

TEST(header_rejects_zero_version_and_zero_length) {
    uint8_t raw[kHeaderSize];
    ImageHeader out;
    ImageHeader h;
    h.payload_len = 10;
    h.version = 0;
    serialize_header(h, raw);
    CHECK(!parse_header(raw, out));
    h.version = 1;
    h.payload_len = 0;
    serialize_header(h, raw);
    CHECK(!parse_header(raw, out));
}

TEST(flash_programming_only_clears_bits) {
    SimFlash f;
    const uint8_t a = 0xF0;
    const uint8_t b = 0x3C;
    CHECK(f.program(100, &a, 1));
    CHECK(f.program(100, &b, 1));
    CHECK(*f.read(100) == (0xF0 & 0x3C));
    CHECK(f.erase_sector(0));
    CHECK(*f.read(100) == 0xFF);
}

TEST(flash_power_cut_leaves_partial_write_and_blocks_later_ops) {
    SimFlash f;
    uint8_t data[8];
    std::memset(data, 0x00, sizeof data);
    f.arm_power_cut(2);
    CHECK(f.program(0, data, 8));    // op 1 succeeds
    CHECK(!f.program(16, data, 8));  // op 2 is interrupted
    CHECK(f.power_is_off());
    CHECK(*f.read(16) == 0x00);      // first half written
    CHECK(*f.read(23) == 0xFF);      // second half not
    CHECK(!f.program(32, data, 8));  // still off
    CHECK(*f.read(32) == 0xFF);
    f.restore_power();
    CHECK(f.program(32, data, 8));
}

TEST(flash_interrupted_erase_is_only_half_done) {
    SimFlash f;
    uint8_t zero = 0;
    CHECK(f.program(10, &zero, 1));
    CHECK(f.program(kSectorSize - 10, &zero, 1));
    f.arm_power_cut(1);
    CHECK(!f.erase_sector(0));
    CHECK(*f.read(10) == 0xFF);
    CHECK(*f.read(kSectorSize - 10) == 0x00);
}
