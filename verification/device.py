"""Black-box access to the bootloader simulator over its text protocol."""
from __future__ import annotations

import pathlib
import struct
import subprocess
import zlib

HEADER_SIZE = 32
MAGIC = 0x4D495746
SLOT_SIZE = 16 * 4096
MAX_PAYLOAD = SLOT_SIZE - HEADER_SIZE


def make_image(version: int, size: int, seed: int = 1) -> bytes:
    """Header (32 bytes, little endian, CRC-protected) followed by a deterministic payload."""
    payload = bytes((seed + i * 7) & 0xFF for i in range(size))
    head = struct.pack("<IIIII", MAGIC, 1, version, size, zlib.crc32(payload)) + b"\0" * 8
    return head + struct.pack("<I", zlib.crc32(head)) + payload


class Sim:
    def __init__(self, exe: pathlib.Path):
        self._proc = subprocess.Popen(
            [str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1
        )

    def cmd(self, line: str) -> str:
        assert self._proc.stdin and self._proc.stdout
        self._proc.stdin.write(line + "\n")
        self._proc.stdin.flush()
        reply = self._proc.stdout.readline()
        if not reply:
            raise RuntimeError(f"simulator exited while handling: {line[:60]}")
        return reply.strip()

    def ok(self, line: str) -> str:
        reply = self.cmd(line)
        assert reply.startswith("OK"), f"{line[:60]!r} -> {reply!r}"
        return reply

    # -- helpers built from protocol commands --------------------------------

    def provision(self, version: int = 1, size: int = 3000, seed: int = 1) -> None:
        self.ok("PROVISION " + make_image(version, size, seed).hex())

    def boot(self) -> dict:
        reply = self.cmd("BOOT")
        if not reply.startswith("BOOTED"):
            return {"ok": False, "error": reply}
        fields = dict(f.split("=") for f in reply.split()[1:])
        return {
            "ok": True,
            "slot": fields["SLOT"],
            "version": int(fields["VERSION"]),
            "tentative": fields["TENTATIVE"] == "1",
        }

    def install(self, image: bytes, chunk: int = 256) -> str:
        """Run a whole update; returns 'OK' or the first error reply."""
        reply = self.cmd("BEGIN " + image[:HEADER_SIZE].hex())
        if reply != "OK":
            return reply
        payload = image[HEADER_SIZE:]
        for off in range(0, len(payload), chunk):
            reply = self.cmd(f"CHUNK {off} " + payload[off : off + chunk].hex())
            if reply != "OK":
                return reply
        return self.cmd("END")

    def status(self) -> dict:
        reply = self.cmd("STATUS")
        out = {}
        for part in reply.split():
            name, value = part.split("=")
            state, version, attempts = value.split(":")
            out[name[-1]] = {"state": state, "version": int(version), "attempts": int(attempts)}
        return out

    def power_cycle(self) -> None:
        self.ok("POWERON")

    def close(self) -> None:
        try:
            if self._proc.stdin:
                self._proc.stdin.write("QUIT\n")
                self._proc.stdin.flush()
            self._proc.wait(timeout=5)
        except Exception:
            self._proc.kill()
