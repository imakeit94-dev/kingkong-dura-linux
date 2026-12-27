#!/usr/bin/env python3
"""Pack lk-compatible Android Boot Image v4 set for Slot B (CUBOT KINGKONG Dura).

Matches stock vendor_boot_a / boot_a / init_boot_a / dtbo_a binary layouts:
  - boot_b:        v4 boot image, kernel ONLY (ramdisk_size = 0)
  - init_boot_b:   v4 boot image, ramdisk ONLY (kernel_size = 0)
  - vendor_boot_b: v4 vendor_boot with dt_table-wrapped DTB (0xd7b7ab1e) + empty vendor ramdisk?
                   Wait: keep minimal valid empty gzip cpio or 0? We match stock header fields.
  - dtbo_b:        valid dt_table containing an empty overlay DTBO with id=0x610000.
"""
import gzip
import io
import os
import struct
import subprocess
import sys

PAGE_SIZE = 4096

def pad(data: bytes, align: int = PAGE_SIZE) -> bytes:
    rem = len(data) % align
    return data if rem == 0 else data + b"\x00" * (align - rem)

def wrap_dt_table(blob: bytes, dt_id: int = 0, dt_rev: int = 0, page_size: int = 2048) -> bytes:
    hdr_sz = 32
    ent_sz = 32
    ent_off = 32
    dt_off = hdr_sz + ent_sz
    total_sz = dt_off + len(blob)
    hdr = struct.pack(">IIIIIIII", 0xd7b7ab1e, total_sz, hdr_sz, ent_sz, 1, ent_off, page_size, 0)
    ent = struct.pack(">IIIIIIII", len(blob), dt_off, dt_id, dt_rev, 0, 0, 0, 0)
    return hdr + ent + blob

def pack_boot_or_init_boot_v4(kernel: bytes, ramdisk: bytes, out_path: str, cmdline: str = "") -> None:
    cmd_bytes = cmdline.encode("ascii")[:1535].ljust(1536, b"\x00")
    hdr = struct.pack(
        "<8sIIII16sI1536sI",
        b"ANDROID!",
        len(kernel),
        len(ramdisk),
        0,
        1584,
        b"\x00" * 16,
        4,
        cmd_bytes,
        0,
    )
    assert len(hdr) == 1584
    parts = [pad(hdr)]
    if kernel:
        parts.append(pad(kernel))
    if ramdisk:
        parts.append(pad(ramdisk))
    blob = b"".join(parts)
    open(out_path, "wb").write(blob)
    print(f"Wrote {out_path}: {len(blob)} bytes (kernel={len(kernel)}, ramdisk={len(ramdisk)})")

def pack_vendor_boot_v4(dtb: bytes, out_path: str, cmdline: str, bootconfig: bytes = b"") -> None:
    wrapped_dtb = wrap_dt_table(dtb, dt_id=0, dt_rev=0)
    # Match stock: 1 empty vendor ramdisk entry (gzip-compressed empty stream is safest if lk expects non-zero)
    vram = b""
    vrt = b""
    vrt_num = 0
    if False:
        buf = io.BytesIO()
        with gzip.GzipFile(fileobj=buf, mode="wb") as gf:
            gf.write(b"")
        vram = buf.getvalue()
        vrt_num = 1
        vrt = struct.pack("<III16s", len(vram), 0, 1, b"").ljust(108, b"\x00")
    cmd_bytes = cmdline.encode("ascii")[:2047].ljust(2048, b"\x00")
    hdr = struct.pack(
        "<8sIIIII2048sI16sIIQIIII",
        b"VNDRBOOT",
        4,
        PAGE_SIZE,
        0x00008000,
        0x05400000,
        len(vram),
        cmd_bytes,
        0x00000100,
        b"\x00" * 16,
        2128,
        len(wrapped_dtb),
        0x01f00000,
        len(vrt),
        vrt_num,
        108,
        len(bootconfig),
    )
    assert len(hdr) == 2128
    parts = [pad(hdr)]
    if vram:
        parts.append(pad(vram))
    parts.append(pad(wrapped_dtb))
    if vrt:
        parts.append(pad(vrt))
    if bootconfig:
        parts.append(pad(bootconfig))
    blob = b"".join(parts)
    open(out_path, "wb").write(blob)
    print(f"Wrote {out_path}: {len(blob)} bytes (wrapped_dtb={len(wrapped_dtb)}, bootconfig={len(bootconfig)})")

def make_empty_dtbo(out_path: str, dt_id: int = 0x610000) -> None:
    dts = "/dts-v1/;\n/plugin/;\n/ {\n};\n"
    tmp_dtbo = out_path + ".raw"
    subprocess.run(["dtc", "-@", "-I", "dts", "-O", "dtb", "-o", tmp_dtbo, "-"], input=dts.encode(), check=True)
    raw = open(tmp_dtbo, "rb").read()
    os.remove(tmp_dtbo)
    wrapped = wrap_dt_table(raw, dt_id=dt_id, dt_rev=0)
    open(out_path, "wb").write(wrapped)
    print(f"Wrote {out_path}: {len(wrapped)} bytes (empty overlay dt_id={hex(dt_id)}, raw={len(raw)})")

if __name__ == "__main__":
    if len(sys.argv) != 5:
        print("Usage: pack_slot_b_v4.py <Image> <initramfs.cpio.gz> <board.dtb> <out_dir>")
        sys.exit(1)
    img_p, rd_p, dtb_p, out_dir = sys.argv[1:5]
    os.makedirs(out_dir, exist_ok=True)
    kernel = open(img_p, "rb").read()
    ramdisk = open(rd_p, "rb").read()
    dtb = open(dtb_p, "rb").read()
    cmdline = "console=tty0 console=ttyS1,921600n8 earlycon=sprd_serial,0x200b0000 loglevel=7 ignore_loglevel rw"
    bootconfig = b"androidboot.hardware=ums9230_g2510tuf_v1_2gf_cq_g051_lc_b\n"
    pack_boot_or_init_boot_v4(kernel, b"", os.path.join(out_dir, "boot_b.img"))
    pack_boot_or_init_boot_v4(b"", ramdisk, os.path.join(out_dir, "init_boot_b.img"))
    pack_vendor_boot_v4(dtb, os.path.join(out_dir, "vendor_boot_b.img"), cmdline, bootconfig)
    make_empty_dtbo(os.path.join(out_dir, "dtbo_b.img"), dt_id=0x610000)
