#include <memory>
#include <vector>

#include "check.hpp"
#include "fwu/bootloader.hpp"
#include "fwu/sim_flash.hpp"

using namespace fwu;

namespace {

std::vector<uint8_t> payload(size_t n, uint8_t seed) {
    std::vector<uint8_t> p(n);
    for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(seed + i * 7);
    return p;
}

// A device: flash plus a bootloader that can be "reset" (rebuilt) like a power cycle.
struct Rig {
    SimFlash flash;
    std::unique_ptr<Bootloader> bl{new Bootloader(flash)};

    void reset() {
        flash.restore_power();
        bl.reset(new Bootloader(flash));
    }
};

UpdateError run_update(Bootloader& bl, const std::vector<uint8_t>& image, uint32_t chunk = 256) {
    UpdateError e = bl.begin_update(image.data());
    if (e != UpdateError::Ok) return e;
    const uint32_t total = static_cast<uint32_t>(image.size()) - kHeaderSize;
    for (uint32_t off = 0; off < total; off += chunk) {
        const uint32_t n = (total - off < chunk) ? total - off : chunk;
        e = bl.write_chunk(off, image.data() + kHeaderSize + off, n);
        if (e != UpdateError::Ok) return e;
    }
    return bl.finish_update();
}

// Device with v1 factory-installed and confirmed, already booted once.
void make_provisioned(Rig& r) {
    CHECK(r.bl->factory_provision(build_image(1, payload(3000, 1))));
    const BootResult b = r.bl->boot();
    CHECK(b.ok && b.version == 1 && !b.tentative);
}

}  // namespace

TEST(boots_factory_image) {
    Rig r;
    CHECK(!r.bl->boot().ok);  // blank device has nothing to boot
    make_provisioned(r);
    CHECK(r.bl->slot_info(0).state == SlotState::Confirmed);
}

TEST(update_goes_to_the_other_slot_and_stays_tentative_until_confirmed) {
    Rig r;
    make_provisioned(r);
    CHECK(run_update(*r.bl, build_image(2, payload(5000, 9))) == UpdateError::Ok);
    CHECK(r.bl->slot_info(0).version == 1);  // running image untouched
    CHECK(r.bl->slot_info(1).state == SlotState::Pending);

    r.reset();
    BootResult b = r.bl->boot();
    CHECK(b.ok && b.version == 2 && b.slot == 1 && b.tentative);
    CHECK(r.bl->confirm());
    r.reset();
    b = r.bl->boot();
    CHECK(b.ok && b.version == 2 && !b.tentative);
    CHECK(r.bl->slot_info(1).attempts == 0);
}

TEST(unconfirmed_image_rolls_back_after_max_attempts) {
    Rig r;
    make_provisioned(r);
    CHECK(run_update(*r.bl, build_image(2, payload(1000, 3))) == UpdateError::Ok);
    for (uint8_t i = 1; i <= kMaxBootAttempts; ++i) {
        r.reset();
        const BootResult b = r.bl->boot();
        CHECK(b.ok && b.version == 2 && b.tentative);
        CHECK(r.bl->slot_info(1).attempts == i);
    }
    r.reset();
    const BootResult b = r.bl->boot();
    CHECK(b.ok && b.version == 1 && !b.tentative);
    CHECK(r.bl->slot_info(1).state == SlotState::Invalid);
}

TEST(downgrade_and_same_version_are_rejected) {
    Rig r;
    make_provisioned(r);
    CHECK(run_update(*r.bl, build_image(1, payload(100, 1))) == UpdateError::Downgrade);
    CHECK(run_update(*r.bl, build_image(2, payload(100, 1))) == UpdateError::Ok);
    r.reset();
    CHECK(r.bl->boot().ok);
    CHECK(r.bl->confirm());
    CHECK(run_update(*r.bl, build_image(2, payload(100, 2))) == UpdateError::Downgrade);
}

TEST(update_refused_while_an_image_is_unconfirmed) {
    Rig r;
    make_provisioned(r);
    CHECK(run_update(*r.bl, build_image(2, payload(100, 1))) == UpdateError::Ok);
    CHECK(run_update(*r.bl, build_image(3, payload(100, 1))) == UpdateError::PendingImage);
}

TEST(bad_header_oversize_and_sequencing_errors) {
    Rig r;
    make_provisioned(r);
    uint8_t junk[kHeaderSize] = {1, 2, 3};
    CHECK(r.bl->begin_update(junk) == UpdateError::BadHeader);

    ImageHeader big;
    big.version = 5;
    big.payload_len = kMaxPayload + 1;
    uint8_t raw[kHeaderSize];
    serialize_header(big, raw);
    CHECK(r.bl->begin_update(raw) == UpdateError::TooLarge);

    const auto img = build_image(2, payload(600, 4));
    uint8_t zeros[256] = {};
    CHECK(r.bl->write_chunk(0, zeros, 256) == UpdateError::NoSession);
    CHECK(r.bl->begin_update(img.data()) == UpdateError::Ok);
    CHECK(r.bl->write_chunk(256, img.data() + kHeaderSize, 256) == UpdateError::OutOfOrder);
    CHECK(r.bl->write_chunk(0, img.data() + kHeaderSize, 256) == UpdateError::Ok);
    CHECK(r.bl->write_chunk(0, img.data() + kHeaderSize, 256) == UpdateError::OutOfOrder);
    CHECK(r.bl->finish_update() == UpdateError::Incomplete);
}

TEST(corrupted_download_is_rejected_and_never_booted) {
    Rig r;
    make_provisioned(r);
    auto img = build_image(2, payload(2000, 5));
    img[kHeaderSize + 500] ^= 0x01;  // bit error in transit
    CHECK(run_update(*r.bl, img) == UpdateError::CrcMismatch);
    r.reset();
    const BootResult b = r.bl->boot();
    CHECK(b.ok && b.version == 1);
    CHECK(r.bl->slot_info(1).state == SlotState::Empty);
}

TEST(bit_rot_in_running_image_falls_back_to_older_confirmed_image) {
    Rig r;
    make_provisioned(r);
    CHECK(run_update(*r.bl, build_image(2, payload(2000, 6))) == UpdateError::Ok);
    r.reset();
    CHECK(r.bl->boot().ok);
    CHECK(r.bl->confirm());
    CHECK(r.flash.flip_bits(slot_base(1) + kHeaderSize + 100, 0x10));
    r.reset();
    const BootResult b = r.bl->boot();
    CHECK(b.ok && b.version == 1 && b.slot == 0);
    CHECK(r.bl->slot_info(1).state == SlotState::Invalid);
}

TEST(both_images_corrupt_reports_no_bootable_image) {
    Rig r;
    make_provisioned(r);
    CHECK(r.flash.flip_bits(slot_base(0) + kHeaderSize + 1, 0x01));
    r.reset();
    CHECK(!r.bl->boot().ok);
}

TEST(metadata_survives_many_updates_and_sector_rollover) {
    Rig r;
    make_provisioned(r);
    for (uint32_t v = 2; v < 160; ++v) {
        CHECK(run_update(*r.bl, build_image(v, payload(300, static_cast<uint8_t>(v)))) == UpdateError::Ok);
        r.reset();
        const BootResult b = r.bl->boot();
        CHECK(b.ok && b.version == v && b.tentative);
        CHECK(r.bl->confirm());
    }
    r.reset();
    CHECK(r.bl->boot().version == 159);
}

// ---- power loss at every flash operation ----

namespace {

// After any interruption, a reset must still produce a running image, and the device must
// still be updatable afterwards. Returns the version that booted.
uint32_t recover_and_check(Rig& r, uint32_t next_version) {
    r.reset();
    const BootResult b = r.bl->boot();
    CHECK(b.ok);
    if (!b.ok) return 0;
    if (b.tentative) CHECK(r.bl->confirm());
    CHECK(run_update(*r.bl, build_image(next_version, payload(700, 77))) == UpdateError::Ok);
    r.reset();
    const BootResult after = r.bl->boot();
    CHECK(after.ok && after.version == next_version);
    return b.version;
}

}  // namespace

TEST(power_cut_at_every_operation_of_an_update_never_bricks_the_device) {
    const auto image = build_image(2, payload(9000, 11));
    uint64_t total_ops = 0;
    {
        Rig r;
        make_provisioned(r);
        const uint64_t before = r.flash.ops();
        CHECK(run_update(*r.bl, image) == UpdateError::Ok);
        total_ops = r.flash.ops() - before;
    }
    CHECK(total_ops > 10);
    bool saw_old = false;
    bool saw_new = false;
    // k = total_ops + 1 never fires: the update commits and the new image must win.
    for (uint64_t k = 1; k <= total_ops + 1; ++k) {
        Rig r;
        make_provisioned(r);
        r.flash.arm_power_cut(static_cast<int64_t>(k));
        run_update(*r.bl, image);
        const uint32_t booted = recover_and_check(r, 3);
        if (booted == 1) saw_old = true;
        if (booted == 2) saw_new = true;
        CHECK(booted == 1 || booted == 2);
    }
    CHECK(saw_old && saw_new);  // any interrupted update keeps v1; only a completed one switches to v2
}

TEST(power_cut_at_every_operation_of_boot_and_confirm_never_bricks_the_device) {
    auto setup = [](Rig& r) {
        make_provisioned(r);
        CHECK(run_update(*r.bl, build_image(2, payload(2500, 21))) == UpdateError::Ok);
        r.reset();
    };
    uint64_t total_ops = 0;
    {
        Rig r;
        setup(r);
        const uint64_t before = r.flash.ops();
        CHECK(r.bl->boot().ok);
        CHECK(r.bl->confirm());
        total_ops = r.flash.ops() - before;
    }
    CHECK(total_ops >= 2);
    for (uint64_t k = 1; k <= total_ops; ++k) {
        Rig r;
        setup(r);
        r.flash.arm_power_cut(static_cast<int64_t>(k));
        r.bl->boot();
        r.bl->confirm();
        const uint32_t booted = recover_and_check(r, 3);
        CHECK(booted == 1 || booted == 2);
    }
}

TEST(power_cut_sweep_across_the_metadata_sector_rollover) {
    for (uint32_t prime = 60; prime <= 80; ++prime) {
        // Prime the metadata log close to a full sector, then sweep one more update cycle.
        auto setup = [prime](Rig& r) {
            make_provisioned(r);
            for (uint32_t v = 2; v < 2 + prime; ++v) {
                CHECK(run_update(*r.bl, build_image(v, payload(100, 1))) == UpdateError::Ok);
                r.reset();
                CHECK(r.bl->boot().ok);
                CHECK(r.bl->confirm());
            }
        };
        const uint32_t next = 2 + prime;
        const auto image = build_image(next, payload(100, 2));
        uint64_t total_ops = 0;
        {
            Rig r;
            setup(r);
            const uint64_t before = r.flash.ops();
            CHECK(run_update(*r.bl, image) == UpdateError::Ok);
            r.reset();
            CHECK(r.bl->boot().ok);
            CHECK(r.bl->confirm());
            total_ops = r.flash.ops() - before;
        }
        for (uint64_t k = 1; k <= total_ops; ++k) {
            Rig r;
            setup(r);
            r.flash.arm_power_cut(static_cast<int64_t>(k));
            run_update(*r.bl, image);
            r.reset();
            r.flash.arm_power_cut(static_cast<int64_t>(k > 4 ? k - 4 : 1));
            r.bl->boot();
            r.bl->confirm();
            const uint32_t booted = recover_and_check(r, next + 10);
            CHECK(booted == next - 1 || booted == next);
        }
    }
}
