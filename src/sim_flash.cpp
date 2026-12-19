#include "fwu/sim_flash.hpp"

namespace fwu {

bool SimFlash::begin_op() {
    cut_now_ = false;
    if (off_) return false;
    ++ops_;
    if (cut_in_ > 0 && --cut_in_ == 0) {
        off_ = true;
        cut_now_ = true;
    }
    return true;
}

bool SimFlash::erase_sector(uint32_t sector) {
    if (sector >= kFlashSize / kSectorSize) return false;
    if (!begin_op()) return false;
    const uint32_t base = sector * kSectorSize;
    // An interrupted erase leaves only the first half erased.
    const uint32_t count = cut_now_ ? kSectorSize / 2 : kSectorSize;
    for (uint32_t i = 0; i < count; ++i) mem_[base + i] = 0xFF;
    return !cut_now_;
}

bool SimFlash::program(uint32_t addr, const uint8_t* data, uint32_t len) {
    if (len == 0 || addr > kFlashSize || len > kFlashSize - addr) return false;
    if (!begin_op()) return false;
    // An interrupted program writes about half the bytes and tears the next one.
    const uint32_t full = cut_now_ ? len / 2 : len;
    for (uint32_t i = 0; i < full; ++i) mem_[addr + i] &= data[i];
    if (cut_now_ && full < len) mem_[addr + full] &= static_cast<uint8_t>(data[full] | 0x0F);
    return !cut_now_;
}

bool SimFlash::flip_bits(uint32_t addr, uint8_t mask) {
    if (addr >= kFlashSize) return false;
    mem_[addr] ^= mask;
    return true;
}

}  // namespace fwu
