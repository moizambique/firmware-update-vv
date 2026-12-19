// Line-based simulator: a bootloader plus simulated flash, driven over stdin/stdout.
//
//   PROVISION <hex image>          factory-install a confirmed image into slot A
//   BOOT                           select an image (like a reset into the bootloader)
//   CONFIRM                        application reports a healthy boot
//   BEGIN <hex 32-byte header>     start an update session
//   CHUNK <offset> <hex bytes>     write the next chunk of the payload
//   END                            verify and commit the update
//   STATUS                         slot states, versions and boot attempts
//   POWERCUT <n>                   interrupt the n-th flash operation from now
//   POWERON                        restore power and reset (the bootloader restarts)
//   ROT <A|B|M> <offset> <hex mask> flip bits inside a slot or the metadata area (bit rot)
//   OPS                            number of flash operations so far
//   QUIT
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "fwu/bootloader.hpp"
#include "fwu/sim_flash.hpp"

namespace {

bool from_hex(const std::string& s, std::vector<uint8_t>& out) {
    if (s.size() % 2 != 0) return false;
    out.clear();
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < s.size(); i += 2) {
        const int hi = nib(s[i]);
        const int lo = nib(s[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<uint8_t>(hi * 16 + lo));
    }
    return true;
}

bool parse_uint(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 9) return false;
    if (!std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
    out = static_cast<uint32_t>(std::strtoul(s.c_str(), nullptr, 10));
    return true;
}

void reply(fwu::UpdateError e) {
    if (e == fwu::UpdateError::Ok) {
        std::puts("OK");
    } else {
        std::printf("ERR %s\n", fwu::to_string(e));
    }
}

}  // namespace

int main() {
    fwu::SimFlash flash;
    std::unique_ptr<fwu::Bootloader> bl(new fwu::Bootloader(flash));

    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        std::vector<uint8_t> bytes;

        if (cmd == "QUIT") {
            break;
        } else if (cmd == "PROVISION") {
            std::string hex;
            in >> hex;
            if (!from_hex(hex, bytes)) std::puts("ERR BAD_HEX");
            else std::puts(bl->factory_provision(bytes) ? "OK" : "ERR PROVISION_FAILED");
        } else if (cmd == "BOOT") {
            const fwu::BootResult r = bl->boot();
            if (r.ok) {
                std::printf("BOOTED SLOT=%c VERSION=%u TENTATIVE=%d\n", r.slot == 0 ? 'A' : 'B',
                            static_cast<unsigned>(r.version), r.tentative ? 1 : 0);
            } else {
                std::puts(r.flash_failure ? "ERR FLASH_ERROR" : "ERR NO_VALID_IMAGE");
            }
        } else if (cmd == "CONFIRM") {
            std::puts(bl->confirm() ? "OK" : "ERR CONFIRM_FAILED");
        } else if (cmd == "BEGIN") {
            std::string hex;
            in >> hex;
            if (!from_hex(hex, bytes) || bytes.size() != fwu::kHeaderSize) std::puts("ERR BAD_HEADER");
            else reply(bl->begin_update(bytes.data()));
        } else if (cmd == "CHUNK") {
            std::string off_s, hex;
            in >> off_s >> hex;
            uint32_t off = 0;
            if (!parse_uint(off_s, off) || !from_hex(hex, bytes) || bytes.empty()) std::puts("ERR BAD_ARGUMENT");
            else reply(bl->write_chunk(off, bytes.data(), static_cast<uint32_t>(bytes.size())));
        } else if (cmd == "END") {
            reply(bl->finish_update());
        } else if (cmd == "STATUS") {
            for (int s = 0; s < 2; ++s) {
                const fwu::SlotInfo i = bl->slot_info(s);
                std::printf("SLOT_%c=%s:%u:%u%s", s == 0 ? 'A' : 'B', fwu::to_string(i.state),
                            static_cast<unsigned>(i.version), static_cast<unsigned>(i.attempts), s == 0 ? " " : "\n");
            }
        } else if (cmd == "POWERCUT") {
            std::string n_s;
            in >> n_s;
            uint32_t n = 0;
            if (!parse_uint(n_s, n) || n == 0) std::puts("ERR BAD_ARGUMENT");
            else {
                flash.arm_power_cut(static_cast<int64_t>(n));
                std::puts("OK");
            }
        } else if (cmd == "POWERON") {
            flash.restore_power();
            bl.reset(new fwu::Bootloader(flash));
            std::puts("OK");
        } else if (cmd == "ROT") {
            std::string slot_s, off_s, mask_s;
            in >> slot_s >> off_s >> mask_s;
            uint32_t off = 0;
            std::vector<uint8_t> mask;
            const uint32_t limit = slot_s == "M" ? fwu::kMetaSectors * fwu::kSectorSize : fwu::kSlotSize;
            if ((slot_s != "A" && slot_s != "B" && slot_s != "M") || !parse_uint(off_s, off) ||
                !from_hex(mask_s, mask) || mask.size() != 1 || off >= limit) {
                std::puts("ERR BAD_ARGUMENT");
            } else {
                const uint32_t base = slot_s == "M" ? 0 : fwu::slot_base(slot_s == "A" ? 0 : 1);
                flash.flip_bits(base + off, mask[0]);
                std::puts("OK");
            }
        } else if (cmd == "OPS") {
            std::printf("OPS=%llu\n", static_cast<unsigned long long>(flash.ops()));
        } else {
            std::puts("ERR UNKNOWN_COMMAND");
        }
        std::fflush(stdout);
    }
    return 0;
}
