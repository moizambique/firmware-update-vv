# Plan: V&V approach (IEC 62304-inspired, simplified)

Educational exercise. It is not a real medical device and makes no regulatory compliance claim.

## 1. Scope
A fail-safe firmware update mechanism for a small device: two image slots, a bootloader that
validates, selects and rolls back images, and a download session that writes only to the inactive slot.

## 2. Software safety class
Treated as Class C for rigor: a failed update can leave a therapy device with no firmware.

## 3. Verification activities
1. **Requirements** in `docs/requirements.json`, each linked to hazards in `docs/RISK.md`.
2. **Unit tests** for CRC, header format, flash model and bootloader logic (`tests/`).
3. **Fault-injection sweeps:** a power cut at every single flash operation of an update, of boot and
   confirm, and across the metadata sector rollover. After each cut the device must boot a valid image
   and still accept another update.
4. **Black-box system tests** through the simulator's text protocol, tagged `@pytest.mark.req("REQ-xxx")`.
5. **Traceability matrix** generated from the test results; the build fails on any untested requirement.
6. **Mutation spot-check:** 12 deliberate bugs injected one at a time; all must be caught.
7. **Static analysis and sanitizers** in CI (cppcheck, AddressSanitizer, UBSan).

## 4. Flash model
`SimFlash` follows NOR rules (erase sets 0xFF, programming only clears bits). An interrupted erase is
half done and an interrupted program is torn, so recovery is tested against realistic failures.

## 5. Configuration management
Source in Git, changes by pull request, CI must pass before merge.

## 6. Tools and SOUP
GCC/Clang, CMake, Ninja, Python 3, pytest, cppcheck, GitHub Actions. No third-party code in the product.
