#!/usr/bin/env python3
"""Patch the dump of the X201 Tablet status bar panel firmware (ATmega48): five extra LED outputs.

    python3 x201t_panel_patch.py flash.hex          # or flash.bin
    -> x201t_panel_leds.hex (and .bin) next to it

The original firmware is not part of this repository: read it from your own panel first
(see README.md) and keep it. Only that exact firmware is accepted (SHA-256 below): the patch
moves the checksum marker, and its XOR fix byte only fits this code.
"""
import hashlib
import os
import sys

ORIG_SHA256 = "932e052f573d08e5d3af5aed0459166007104c8e4763e55415bb32d075768d7d"  # 3186 bytes
RESULT_SHA256 = "76112e839b2d49c76ce9d7abb95f9bda8f21d2294d497d381a7c22404095fcf1"  # 3224 bytes

# 0x99E: "in r23,PIND; sts 0x014A,r23" -> "rcall 0xC68; nop; nop"
HOOK_ADDR, HOOK_OLD, HOOK_NEW = 0x99E, "79b170934a01", "64d100000000"
# 0xC68: ext.S (assembled with avr-as), then XOR fix byte 0xAE, 0x00 and the marker "CHKSUK"
EXT_ADDR = 0xC68
EXT_NEW = ("70918401747f64eb76277b602bb1271709f07bb964ef2ab1261709f06ab979b1746f70934a010895"
           "ae00" + b"CHKSUK".hex())


def read_dump(path):
    data = open(path, "rb").read()
    if not data.lstrip().startswith(b":"):
        return data
    mem, base = {}, 0
    for line in data.decode("ascii").split():
        rec = bytes.fromhex(line[1:])
        if sum(rec) & 0xFF:
            sys.exit(f"{path}: checksum error in {line}")
        n, addr, kind, body = rec[0], (rec[1] << 8) | rec[2], rec[3], rec[4:4 + rec[0]]
        if kind == 0:
            for i, b in enumerate(body):
                mem[base + addr + i] = b
        elif kind == 1:
            break
        elif kind == 2:
            base = int.from_bytes(body, "big") << 4
        elif kind == 4:
            base = int.from_bytes(body, "big") << 16
    size = max(mem) + 1 if mem else 0
    return bytes(mem.get(i, 0xFF) for i in range(size))


def write_hex(path, data):
    with open(path, "w") as f:
        for a in range(0, len(data), 16):
            chunk = data[a:a + 16]
            rec = bytes([len(chunk), a >> 8, a & 0xFF, 0]) + chunk
            f.write(":" + rec.hex().upper() + f"{(-sum(rec)) & 0xFF:02X}\n")
        f.write(":00000001FF\n")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    orig = read_dump(sys.argv[1]).rstrip(b"\xff")
    if hashlib.sha256(orig).hexdigest() != ORIG_SHA256:
        sys.exit(f"{sys.argv[1]}: not the known panel firmware ({len(orig)} bytes, SHA-256 "
                 f"{hashlib.sha256(orig).hexdigest()}); expected 3186 bytes, {ORIG_SHA256}")
    hook = HOOK_ADDR + len(bytes.fromhex(HOOK_OLD))
    assert orig[HOOK_ADDR:hook].hex() == HOOK_OLD
    out = orig[:HOOK_ADDR] + bytes.fromhex(HOOK_NEW) + orig[hook:EXT_ADDR] + bytes.fromhex(EXT_NEW)
    assert hashlib.sha256(out).hexdigest() == RESULT_SHA256
    base = os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), "x201t_panel_leds")
    write_hex(base + ".hex", out)
    open(base + ".bin", "wb").write(out)
    print(f"{base}.hex / .bin: {len(out)} bytes, SHA-256 {RESULT_SHA256}")


if __name__ == "__main__":
    main()
