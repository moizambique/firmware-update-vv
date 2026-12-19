# Fail-safe A/B firmware update: simulated V&V

[![CI](https://github.com/moizambique/firmware-update-vv/actions/workflows/ci.yml/badge.svg)](https://github.com/moizambique/firmware-update-vv/actions/workflows/ci.yml)

A small bootloader and update protocol for a device with two firmware slots, plus the verification
evidence you would expect around it: requirements, hazard analysis, a traceability matrix, fault
injection and mutation testing. No hardware needed. The flash is simulated.

> Educational project. It is not a real medical device and makes no regulatory compliance claim.

**The headline test:** power is cut at *every single flash operation* of an update, of boot and
confirmation, and across the metadata sector rollover. After every cut the device must still boot a
valid image and accept another update.

## What it does

| Capability | Where |
| --- | --- |
| Two slots (A/B). Updates are written only to the slot that is not running | `src/bootloader.cpp` |
| 32-byte image header with magic, version, length and CRCs. The header is written last, so a torn image has no valid header | `src/image.cpp` |
| Payload CRC-32 checked when an update is committed and again at every boot | `src/bootloader.cpp` |
| New images start *pending*; after 3 boots without `CONFIRM` they are rolled back | `src/bootloader.cpp` |
| Anti-downgrade: versions must strictly increase | `src/bootloader.cpp` |
| Metadata as an append-only CRC-protected record log in two ping-pong sectors, so a torn write never destroys the last good state | `src/bootloader.cpp` |
| NOR flash model: bits only clear on program, interrupted erase is half done, interrupted program is torn | `src/sim_flash.cpp` |

## Verification

| Evidence | Where |
| --- | --- |
| 12 requirements linked to 5 hazards | `docs/requirements.json`, `docs/RISK.md` |
| 21 C++ unit tests, including the exhaustive power-cut sweeps | `tests/` |
| 97 black-box pytest cases, each tagged with its requirement | `verification/` |
| Generated traceability matrix that fails the build on any gap | `tools/traceability.py` |
| Mutation spot-check: 12 injected bugs, all caught | `tools/mutation_check.py` |
| CI: build and test, AddressSanitizer and UBSan, cppcheck | `.github/workflows/ci.yml` |

The mutation check earned its keep: it found that the metadata CRC was not actually exercised. A
torn record always failed an earlier range check, so the CRC was never the deciding factor. That led
to a new requirement (REQ-012) and a test that flips a bit inside the newest metadata record.

## Run it

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
pip install -r requirements-dev.txt
python -m pytest
python tools/traceability.py
python tools/mutation_check.py
```

## Simulator protocol

`build/bootsim` reads one command per line, for example `PROVISION <hex>`, `BOOT`, `BEGIN <hex header>`,
`CHUNK <offset> <hex>`, `END`, `CONFIRM`, `STATUS`, `POWERCUT <n>`, `POWERON`, `ROT <A|B|M> <offset> <mask>`.
See the comment at the top of `src/bootsim_main.cpp`.

## Known limits and roadmap

- Images are integrity-checked (CRC-32) but **not signed**, so this does not protect against a malicious
  image. Residual risk H-03 notes this. Next step: Ed25519 signature verification.
- Run the bootloader as Cortex-M firmware in Renode, like the sibling
  [infusion-pump-vv](https://github.com/moizambique/infusion-pump-vv) project.
- Delta updates and resumable downloads.
