#!/usr/bin/env python3
"""Mutation spot-check: prove the test suites actually catch bugs.

Copies the project to a temp dir, injects one deliberate bug at a time into the
bootloader, rebuilds, and runs the unit and system tests. A mutant is "killed" when
at least one test fails. Any surviving mutant means a gap in the tests.
"""
from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# (description, file, old text, new text)
B = "src/bootloader.cpp"
MUTANTS = [
    ("rollback allows one boot too many (>= becomes >)", B,
     "m.attempts[s] >= kMaxBootAttempts", "m.attempts[s] > kMaxBootAttempts"),
    ("boot skips the payload CRC check", B,
     "if (crc32(flash_.read(slot_base(slot) + kHeaderSize), h.payload_len) != h.payload_crc) return false;",
     "(void)0;"),
    ("update commit skips the payload CRC check", B,
     "!= s.header.payload_crc) {", "!= s.header.payload_crc && false) {"),
    ("same version accepted (<= becomes <)", B,
     "if (h.version <= newest_version(m)) return UpdateError::Downgrade;",
     "if (h.version < newest_version(m)) return UpdateError::Downgrade;"),
    ("confirm does not reset the attempt counter", B,
     "    m.state[booted_slot_] = SlotState::Confirmed;\n    m.attempts[booted_slot_] = 0;",
     "    m.state[booted_slot_] = SlotState::Confirmed;"),
    ("update allowed while an image is unconfirmed", B,
     "if (m.state[0] == SlotState::Pending || m.state[1] == SlotState::Pending) {", "if (false) {"),
    ("out-of-order chunks accepted", B,
     "if (offset != session_.written || len == 0", "if (len == 0"),
    ("oversize image not rejected", B,
     "    if (h.payload_len > kMaxPayload) return UpdateError::TooLarge;\n", ""),
    ("torn metadata records are trusted (CRC ignored)", B,
     "get32(rec + 12) != crc32(rec, 12)", "false"),
    ("older image preferred over newer one", B,
     "cand[1].version > cand[0].version", "cand[1].version < cand[0].version"),
    ("metadata rollover off by one", B,
     "if (idx >= kRecordsPerSector) {\n        // Current sector is full", "if (idx > kRecordsPerSector) {\n        // Current sector is full"),
    ("update may overwrite the running slot", B,
     "target = 1 - booted_slot_;", "target = booted_slot_;"),
]


def run(cmd: list[str], cwd: Path) -> int:
    return subprocess.run(cmd, cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode


def main() -> int:
    survivors = []
    with tempfile.TemporaryDirectory() as tmp:
        for index, (desc, rel, old, new) in enumerate(MUTANTS, 1):
            work = Path(tmp) / f"m{index}"
            shutil.copytree(ROOT, work, ignore=shutil.ignore_patterns("build", ".git", "__pycache__", ".pytest_cache"))
            target = work / rel
            text = target.read_text(encoding="utf-8").replace("\r\n", "\n")
            if text.count(old) != 1:
                print(f"[ERROR ] mutant {index}: pattern not found exactly once: {desc}")
                return 2
            target.write_text(text.replace(old, new), encoding="utf-8")

            build = work / "build"
            if run(["cmake", "-S", ".", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"], work) != 0:
                print("[ERROR ] cmake configure failed")
                return 2
            if run(["cmake", "--build", "build"], work) != 0:
                print(f"[ERROR ] mutant {index} failed to compile: {desc}")
                return 2
            unit = run(["ctest", "--test-dir", "build"], work)
            system = run([sys.executable, "-m", "pytest", "-q", "-x"], work)
            killed = unit != 0 or system != 0
            by = " + ".join(n for n, rc in (("unit", unit), ("system", system)) if rc != 0) or "nothing"
            print(f"[{'KILLED' if killed else 'SURVIVED'}] {desc}  (caught by: {by})")
            if not killed:
                survivors.append(desc)
            shutil.rmtree(work, ignore_errors=True)

    print(f"\n{len(MUTANTS) - len(survivors)}/{len(MUTANTS)} mutants killed")
    return 1 if survivors else 0


if __name__ == "__main__":
    sys.exit(main())
