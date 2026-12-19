#pragma once
#include <cstdint>

namespace fwu {

// Flash geometry: 2 metadata sectors, then slot A and slot B (16 sectors each).
constexpr uint32_t kSectorSize = 4096;
constexpr uint32_t kMetaSectors = 2;
constexpr uint32_t kSlotSectors = 16;
constexpr uint32_t kSlotSize = kSlotSectors * kSectorSize;
constexpr uint32_t kFlashSize = (kMetaSectors + 2 * kSlotSectors) * kSectorSize;

constexpr uint32_t slot_base(int slot) {
    return (kMetaSectors + static_cast<uint32_t>(slot) * kSlotSectors) * kSectorSize;
}

// NOR-flash style interface: erase sets bytes to 0xFF, programming can only clear bits.
// Every call may fail (for example on power loss); callers must handle that.
class IFlash {
public:
    virtual ~IFlash() = default;
    virtual bool erase_sector(uint32_t sector) = 0;
    virtual bool program(uint32_t addr, const uint8_t* data, uint32_t len) = 0;
    virtual const uint8_t* read(uint32_t addr) const = 0;  // memory-mapped read
};

}  // namespace fwu
