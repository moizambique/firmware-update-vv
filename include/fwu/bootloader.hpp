#pragma once
#include <cstdint>
#include <vector>

#include "fwu/flash.hpp"
#include "fwu/image.hpp"

namespace fwu {

constexpr uint8_t kMaxBootAttempts = 3;

enum class SlotState : uint8_t {
    Empty = 0,      // nothing usable (also: update in progress)
    Pending = 1,    // new image installed, not yet confirmed by the application
    Confirmed = 2,  // application confirmed it works
    Invalid = 3,    // failed validation or exhausted its boot attempts
};

enum class UpdateError {
    Ok,
    BadHeader,
    TooLarge,
    Downgrade,
    PendingImage,
    NoSession,
    OutOfOrder,
    Incomplete,
    CrcMismatch,
    FlashError,
};

const char* to_string(UpdateError e);
const char* to_string(SlotState s);

struct BootResult {
    bool ok = false;      // false: no bootable image, or a flash failure
    int slot = -1;        // 0 = A, 1 = B
    uint32_t version = 0;
    bool tentative = false;  // true: image is pending and must call confirm()
    bool flash_failure = false;
};

struct SlotInfo {
    SlotState state = SlotState::Empty;
    uint8_t attempts = 0;
    uint32_t version = 0;  // 0 if the slot holds no valid image
};

class Bootloader {
public:
    explicit Bootloader(IFlash& flash) : flash_(flash) {}

    // Selects the image to run. Pending images get a limited number of attempts and are
    // rolled back if the application never confirms them.
    BootResult boot();

    // Called by the running application after its self-test passes.
    bool confirm();

    // Update session: header first, then sequential payload chunks, then finish.
    UpdateError begin_update(const uint8_t header[kHeaderSize]);
    UpdateError write_chunk(uint32_t offset, const uint8_t* data, uint32_t len);
    UpdateError finish_update();

    // Factory programming: installs a confirmed image into slot A (no downgrade check).
    bool factory_provision(const std::vector<uint8_t>& image);

    SlotInfo slot_info(int slot) const;

private:
    struct Meta {
        uint32_t seq = 0;
        SlotState state[2] = {SlotState::Empty, SlotState::Empty};
        uint8_t attempts[2] = {0, 0};
    };
    struct MetaScan {
        Meta meta;
        int best_sector = -1;
        uint32_t first_free[kMetaSectors] = {0, 0};
    };
    struct Session {
        bool active = false;
        int slot = 0;
        ImageHeader header;
        uint32_t written = 0;
    };

    MetaScan scan_meta() const;
    bool store_meta(Meta m);
    bool image_valid(int slot, ImageHeader& out) const;
    bool read_header(int slot, ImageHeader& out) const;
    bool erase_slot_sectors(int slot, uint32_t bytes);
    uint32_t newest_version(const Meta& m) const;

    IFlash& flash_;
    Session session_;
    int booted_slot_ = -1;
};

}  // namespace fwu
