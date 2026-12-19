#pragma once
#include <cstdint>
#include <vector>

#include "fwu/flash.hpp"

namespace fwu {

// Simulated NOR flash with power-loss and bit-rot fault injection.
class SimFlash : public IFlash {
public:
    SimFlash() : mem_(kFlashSize, 0xFF) {}

    bool erase_sector(uint32_t sector) override;
    bool program(uint32_t addr, const uint8_t* data, uint32_t len) override;
    const uint8_t* read(uint32_t addr) const override { return mem_.data() + addr; }

    // The n-th flash operation from now (1 = the very next one) is interrupted by a power cut.
    // The interrupted operation is left half done, and every later operation fails until
    // restore_power() is called.
    void arm_power_cut(int64_t n) { cut_in_ = n; }
    void restore_power() {
        off_ = false;
        cut_in_ = -1;
    }
    bool power_is_off() const { return off_; }
    uint64_t ops() const { return ops_; }

    // Bit rot: flip bits regardless of NOR rules.
    bool flip_bits(uint32_t addr, uint8_t mask);

private:
    bool begin_op();  // false if power is already off; sets cut_now_ when this op is interrupted

    std::vector<uint8_t> mem_;
    uint64_t ops_ = 0;
    int64_t cut_in_ = -1;
    bool off_ = false;
    bool cut_now_ = false;
};

}  // namespace fwu
