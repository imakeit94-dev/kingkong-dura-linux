#!/usr/bin/env python3
"""Pack Android Boot Image v4 (boot + vendor_boot) for CUBOT KINGKONG Dura Linux Stage 1."""
import os
import struct
import sys

PAGE_SIZE = 4096

def pad(data: bytes, align: int = PAGE_SIZE) -> bytes:
    rem = len(data) % align
    return data if rem == 0 else data + b"\x00" * (align - rem)

def pack_boot_v4(kernel_path: str, ramdisk_path: str, out_path: str, cmdline: str = "") -> None:
    kernel = open(kernel_path, "rb").read()
    ramdisk = open(ramdisk_path, "rb").read() if ramdisk_path else b""
    cmd_bytes = cmdline.encode("ascii")[:1535].ljust(1536, b"\x00")
    hdr = struct.pack(
        "<8sIIII16sI1536sI",
        b"ANDROID!",
        len(kernel),
        len(ramdisk),
        0,          # os_version
        1584,       # header_size for v4
        b"\x00" * 16,  # reserved
        4,          # header_version = 4
        cmd_bytes,
        0,          # signature_size
    )
    assert len(hdr) == 1584, len(hdr)
    blob = pad(hdr) + pad(kernel) + (pad(ramdisk) if ramdisk else b"")
    open(out_path, "wb").write(blob)
    print(f"Wrote {out_path}: {len(blob)} bytes (kernel={len(kernel)}, ramdisk={len(ramdisk)})")

def pack_vendor_boot_v4(dtb_path: str, out_path: str, cmdline: str) -> None:
    dtb = open(dtb_path, "rb").read()
    cmd_bytes = cmdline.encode("ascii")[:2047].ljust(2048, b"\x00")
    name_bytes = b"\x00" * 16
    hdr = struct.pack(
        "<8sIIIII2048sI16sIIQIIII",
        b"VNDRBOOT",
        4,              # header_version
        PAGE_SIZE,
        0x00008000,     # kernel_addr (matches stock vendor_boot_a)
        0x05400000,     # ramdisk_addr (matches stock vendor_boot_a)
        0,              # vendor_ramdisk_size
        cmd_bytes,
        0x00000100,     # tags_addr (matches stock vendor_boot_a)
        name_bytes,
        2128,           # header_size for v4
        len(dtb),
        0x01f00000,     # dtb_addr (matches stock vendor_boot_a)
        0,              # vendor_ramdisk_table_size
        0,              # vendor_ramdisk_table_entry_num
        108,            # vendor_ramdisk_table_entry_size
        0,              # bootconfig_size
    )
    assert len(hdr) == 2128, len(hdr)
    blob = pad(hdr) + pad(dtb)
    open(out_path, "wb").write(blob)
    print(f"Wrote {out_path}: {len(blob)} bytes (dtb={len(dtb)})")

if __name__ == "__main__":
    if len(sys.argv) != 5:
        print("Usage: pack_bootimg_v4.py <Image> <initramfs.cpio.gz> <board.dtb> <out_dir>")
        sys.exit(1)
    img, rd, dtb, out_dir = sys.argv[1:5]
    os.makedirs(out_dir, exist_ok=True)
    cmdline = "console=tty0 console=ttyS1,921600n8 earlycon=sprd_serial,0x200b0000 loglevel=7 ignore_loglevel rw"
    pack_boot_v4(img, rd, os.path.join(out_dir, "boot_linux_stage1.img"), "")
    pack_vendor_boot_v4(dtb, os.path.join(out_dir, "vendor_boot_linux_stage1.img"), cmdline)
