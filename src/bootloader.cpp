#include "fwu/bootloader.hpp"

#include <cstring>

#include "fwu/crc32.hpp"

namespace fwu {
namespace {

constexpr uint32_t kMetaMagic = 0x4D455441;  // "META"
constexpr uint32_t kRecordSize = 16;
constexpr uint32_t kRecordsPerSector = kSectorSize / kRecordSize;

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

bool all_ff(const uint8_t* p, uint32_t len) {
    for (uint32_t i = 0; i < len; ++i) {
        if (p[i] != 0xFF) return false;
    }
    return true;
}

bool live(SlotState s) { return s == SlotState::Pending || s == SlotState::Confirmed; }

}  // namespace

const char* to_string(UpdateError e) {
    switch (e) {
        case UpdateError::Ok: return "OK";
        case UpdateError::BadHeader: return "BAD_HEADER";
        case UpdateError::TooLarge: return "TOO_LARGE";
        case UpdateError::Downgrade: return "DOWNGRADE";
        case UpdateError::PendingImage: return "PENDING_IMAGE";
        case UpdateError::NoSession: return "NO_SESSION";
        case UpdateError::OutOfOrder: return "OUT_OF_ORDER";
        case UpdateError::Incomplete: return "INCOMPLETE";
        case UpdateError::CrcMismatch: return "CRC_MISMATCH";
        case UpdateError::FlashError: return "FLASH_ERROR";
    }
    return "UNKNOWN";
}

const char* to_string(SlotState s) {
    switch (s) {
        case SlotState::Empty: return "EMPTY";
        case SlotState::Pending: return "PENDING";
        case SlotState::Confirmed: return "CONFIRMED";
        case SlotState::Invalid: return "INVALID";
    }
    return "UNKNOWN";
}

// ---- metadata: append-only records in two ping-pong sectors, each protected by a CRC ----

Bootloader::MetaScan Bootloader::scan_meta() const {
    MetaScan sc;
    bool found = false;
    for (uint32_t sector = 0; sector < kMetaSectors; ++sector) {
        bool free_set = false;
        sc.first_free[sector] = kRecordsPerSector;
        for (uint32_t idx = 0; idx < kRecordsPerSector; ++idx) {
            const uint8_t* rec = flash_.read(sector * kSectorSize + idx * kRecordSize);
            if (all_ff(rec, kRecordSize)) {
                if (!free_set) {
                    sc.first_free[sector] = idx;
                    free_set = true;
                }
                continue;
            }
            if (get32(rec) != kMetaMagic || get32(rec + 12) != crc32(rec, 12)) continue;  // torn
            if (rec[8] > 3 || rec[9] > 3) continue;
            const uint32_t seq = get32(rec + 4);
            if (!found || seq > sc.meta.seq) {
                found = true;
                sc.best_sector = static_cast<int>(sector);
                sc.meta.seq = seq;
                sc.meta.state[0] = static_cast<SlotState>(rec[8]);
                sc.meta.state[1] = static_cast<SlotState>(rec[9]);
                sc.meta.attempts[0] = rec[10];
                sc.meta.attempts[1] = rec[11];
            }
        }
    }
    return sc;
}

bool Bootloader::store_meta(Meta m) {
    const MetaScan sc = scan_meta();
    m.seq = sc.meta.seq + 1;
    uint32_t sector = sc.best_sector < 0 ? 0u : static_cast<uint32_t>(sc.best_sector);
    uint32_t idx = sc.first_free[sector];
    if (idx >= kRecordsPerSector) {
        // Current sector is full: erase the other one (the current one stays valid meanwhile).
        sector = 1 - sector;
        if (!flash_.erase_sector(sector)) return false;
        idx = 0;
    }
    uint8_t rec[kRecordSize] = {};
    put32(rec, kMetaMagic);
    put32(rec + 4, m.seq);
    rec[8] = static_cast<uint8_t>(m.state[0]);
    rec[9] = static_cast<uint8_t>(m.state[1]);
    rec[10] = m.attempts[0];
    rec[11] = m.attempts[1];
    put32(rec + 12, crc32(rec, 12));
    return flash_.program(sector * kSectorSize + idx * kRecordSize, rec, kRecordSize);
}

// ---- image helpers ----

bool Bootloader::read_header(int slot, ImageHeader& out) const {
    ImageHeader h;
    if (!parse_header(flash_.read(slot_base(slot)), h)) return false;
    if (h.payload_len > kMaxPayload) return false;
    out = h;
    return true;
}

bool Bootloader::image_valid(int slot, ImageHeader& out) const {
    ImageHeader h;
    if (!read_header(slot, h)) return false;
    if (crc32(flash_.read(slot_base(slot) + kHeaderSize), h.payload_len) != h.payload_crc) return false;
    out = h;
    return true;
}

bool Bootloader::erase_slot_sectors(int slot, uint32_t bytes) {
    const uint32_t first = slot_base(slot) / kSectorSize;
    const uint32_t count = (bytes + kSectorSize - 1) / kSectorSize;
    for (uint32_t i = 0; i < count; ++i) {
        if (!flash_.erase_sector(first + i)) return false;
    }
    return true;
}

uint32_t Bootloader::newest_version(const Meta& m) const {
    uint32_t newest = 0;
    for (int s = 0; s < 2; ++s) {
        ImageHeader h;
        if (live(m.state[s]) && read_header(s, h) && h.version > newest) newest = h.version;
    }
    return newest;
}

SlotInfo Bootloader::slot_info(int slot) const {
    SlotInfo info;
    const Meta m = scan_meta().meta;
    info.state = m.state[slot];
    info.attempts = m.attempts[slot];
    ImageHeader h;
    if (live(info.state) && read_header(slot, h)) info.version = h.version;
    return info;
}

// ---- boot and confirm ----

BootResult Bootloader::boot() {
    BootResult r;
    booted_slot_ = -1;
    session_.active = false;
    Meta m = scan_meta().meta;
    bool dirty = false;

    struct Candidate {
        int slot;
        uint32_t version;
    };
    Candidate cand[2];
    int n = 0;
    for (int s = 0; s < 2; ++s) {
        if (!live(m.state[s])) continue;
        ImageHeader h;
        if (read_header(s, h)) {
            cand[n++] = {s, h.version};
        } else {
            m.state[s] = SlotState::Invalid;
            dirty = true;
        }
    }
    if (n == 2 && cand[1].version > cand[0].version) {
        const Candidate t = cand[0];
        cand[0] = cand[1];
        cand[1] = t;
    }

    for (int i = 0; i < n; ++i) {
        const int s = cand[i].slot;
        ImageHeader h;
        if (!image_valid(s, h)) {
            m.state[s] = SlotState::Invalid;
            dirty = true;
            continue;
        }
        bool tentative = false;
        if (m.state[s] == SlotState::Pending) {
            if (m.attempts[s] >= kMaxBootAttempts) {
                m.state[s] = SlotState::Invalid;  // never confirmed: roll back
                dirty = true;
                continue;
            }
            ++m.attempts[s];  // recorded before running, so a crash during the app counts
            dirty = true;
            tentative = true;
        }
        if (dirty && !store_meta(m)) {
            r.flash_failure = true;
            return r;
        }
        booted_slot_ = s;
        r.ok = true;
        r.slot = s;
        r.version = h.version;
        r.tentative = tentative;
        return r;
    }
    if (dirty && !store_meta(m)) r.flash_failure = true;
    return r;
}

bool Bootloader::confirm() {
    if (booted_slot_ < 0) return false;
    Meta m = scan_meta().meta;
    if (m.state[booted_slot_] == SlotState::Confirmed) return true;
    if (m.state[booted_slot_] != SlotState::Pending) return false;
    m.state[booted_slot_] = SlotState::Confirmed;
    m.attempts[booted_slot_] = 0;
    return store_meta(m);
}

// ---- update session ----

UpdateError Bootloader::begin_update(const uint8_t header[kHeaderSize]) {
    session_ = Session{};
    ImageHeader h;
    if (!parse_header(header, h)) return UpdateError::BadHeader;
    if (h.payload_len > kMaxPayload) return UpdateError::TooLarge;

    const MetaScan sc = scan_meta();
    Meta m = sc.meta;
    if (m.state[0] == SlotState::Pending || m.state[1] == SlotState::Pending) {
        return UpdateError::PendingImage;  // never overwrite the fallback of an unconfirmed image
    }
    if (h.version <= newest_version(m)) return UpdateError::Downgrade;

    // Target the slot we are not running; otherwise the one with the older image.
    int target = 0;
    if (booted_slot_ >= 0) {
        target = 1 - booted_slot_;
    } else {
        ImageHeader h0, h1;
        const uint32_t v0 = (live(m.state[0]) && read_header(0, h0)) ? h0.version : 0;
        const uint32_t v1 = (live(m.state[1]) && read_header(1, h1)) ? h1.version : 0;
        target = (v1 < v0) ? 1 : 0;
    }

    // Invalidate the target first so a torn update can never be booted.
    m.state[target] = SlotState::Empty;
    m.attempts[target] = 0;
    if (!store_meta(m)) return UpdateError::FlashError;
    if (!erase_slot_sectors(target, kHeaderSize + h.payload_len)) return UpdateError::FlashError;

    session_.active = true;
    session_.slot = target;
    session_.header = h;
    session_.written = 0;
    return UpdateError::Ok;
}

UpdateError Bootloader::write_chunk(uint32_t offset, const uint8_t* data, uint32_t len) {
    if (!session_.active) return UpdateError::NoSession;
    if (offset != session_.written || len == 0 || len > session_.header.payload_len - offset) {
        return UpdateError::OutOfOrder;
    }
    if (!flash_.program(slot_base(session_.slot) + kHeaderSize + offset, data, len)) {
        session_.active = false;
        return UpdateError::FlashError;
    }
    session_.written += len;
    return UpdateError::Ok;
}

UpdateError Bootloader::finish_update() {
    if (!session_.active) return UpdateError::NoSession;
    const Session s = session_;
    session_.active = false;
    if (s.written != s.header.payload_len) return UpdateError::Incomplete;
    if (crc32(flash_.read(slot_base(s.slot) + kHeaderSize), s.header.payload_len) != s.header.payload_crc) {
        return UpdateError::CrcMismatch;
    }
    // The header goes in last: until it is complete the slot has no valid image.
    uint8_t hdr[kHeaderSize];
    serialize_header(s.header, hdr);
    if (!flash_.program(slot_base(s.slot), hdr, kHeaderSize)) return UpdateError::FlashError;

    Meta m = scan_meta().meta;
    m.state[s.slot] = SlotState::Pending;
    m.attempts[s.slot] = 0;
    return store_meta(m) ? UpdateError::Ok : UpdateError::FlashError;
}

bool Bootloader::factory_provision(const std::vector<uint8_t>& image) {
    ImageHeader h;
    if (image.size() < kHeaderSize || !parse_header(image.data(), h)) return false;
    if (h.payload_len > kMaxPayload || image.size() != kHeaderSize + h.payload_len) return false;
    if (crc32(image.data() + kHeaderSize, h.payload_len) != h.payload_crc) return false;
    if (!erase_slot_sectors(0, static_cast<uint32_t>(image.size()))) return false;
    if (!flash_.program(slot_base(0) + kHeaderSize, image.data() + kHeaderSize, h.payload_len)) return false;
    if (!flash_.program(slot_base(0), image.data(), kHeaderSize)) return false;
    Meta m;
    m.state[0] = SlotState::Confirmed;
    m.state[1] = SlotState::Empty;
    return store_meta(m);
}

}  // namespace fwu
