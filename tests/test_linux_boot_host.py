#!/usr/bin/env python3
"""Host ASan/UBSan unit tests for Include/SharkyLinuxBoot.h."""
from __future__ import annotations

import struct
import subprocess
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
BOOT_HMOS = Path("/Users/mark/AntigravityProject/mipad6spro/AnyHarmonyOSNext/build_130_5os/out/boot_hmos.img")

FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE = 1
FDT_END_NODE = 2
FDT_PROP = 3
FDT_NOP = 4
FDT_END = 9


def align4(b: bytes) -> bytes:
    rem = len(b) & 3
    return b + (b"\x00" * (4 - rem) if rem else b"")


def build_fdt(
    initrd_start: bytes | None,
    initrd_end: bytes | None,
    include_nop: bool = False,
    sibling_node: bool = True,
) -> bytes:
    strings = bytearray()

    def add_str(s: str) -> int:
        raw = s.encode("ascii") + b"\x00"
        idx = strings.find(raw)
        if idx >= 0:
            return idx
        off = len(strings)
        strings.extend(raw)
        return off

    def prop(name: str, val: bytes) -> bytes:
        return struct.pack(">III", FDT_PROP, len(val), add_str(name)) + align4(val)

    def begin_node(name: str) -> bytes:
        return struct.pack(">I", FDT_BEGIN_NODE) + align4(name.encode("ascii") + b"\x00")

    def end_node() -> bytes:
        return struct.pack(">I", FDT_END_NODE)

    st = bytearray()
    st.extend(begin_node(""))
    st.extend(prop("compatible", b"qcom,sheng\x00"))
    if include_nop:
        st.extend(struct.pack(">I", FDT_NOP))
    if sibling_node:
        # Ensure a nested sibling node with same property names is NOT patched
        st.extend(begin_node("decoy"))
        st.extend(prop("linux,initrd-start", struct.pack(">Q", 0x1111111122222222)))
        st.extend(prop("linux,initrd-end", struct.pack(">Q", 0x3333333344444444)))
        st.extend(end_node())
    st.extend(begin_node("chosen"))
    st.extend(prop("bootargs", b"console=tty0\x00"))
    if include_nop:
        st.extend(struct.pack(">I", FDT_NOP))
    if initrd_start is not None:
        st.extend(prop("linux,initrd-start", initrd_start))
    if initrd_end is not None:
        st.extend(prop("linux,initrd-end", initrd_end))
    # Ensure a child node inside /chosen does NOT overwrite /chosen's own properties
    st.extend(begin_node("subnode"))
    st.extend(prop("linux,initrd-start", struct.pack(">Q", 0xAAAABBBBCCCCDDDD)))
    st.extend(end_node())
    st.extend(end_node())
    st.extend(end_node())
    st.extend(struct.pack(">I", FDT_END))

    off_mem_rsvmap = 40
    rsvmap = b"\x00" * 16
    off_struct = off_mem_rsvmap + len(rsvmap)
    off_strings = off_struct + len(st)
    totalsize = off_strings + len(strings)
    hdr = struct.pack(
        ">IIIIIIIIII",
        FDT_MAGIC,
        totalsize,
        off_struct,
        off_strings,
        off_mem_rsvmap,
        17,
        16,
        0,
        len(strings),
        len(st),
    )
    return hdr + rsvmap + bytes(st) + bytes(strings)


HARNESS_C = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SharkyLinuxBoot.h"

static uint8_t *read_file(const char *path, size_t *out_len) {
  FILE *f = fopen(path, "rb");
  assert(f != NULL);
  assert(fseek(f, 0, SEEK_END) == 0);
  long sz = ftell(f);
  assert(sz > 0);
  assert(fseek(f, 0, SEEK_SET) == 0);
  uint8_t *buf = (uint8_t *)malloc((size_t)sz);
  assert(buf != NULL);
  assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
  fclose(f);
  *out_len = (size_t)sz;
  return buf;
}

static uint64_t read_be64_at(const uint8_t *p) {
  return ((uint64_t)SharkyLinReadBe32(p) << 32) | (uint64_t)SharkyLinReadBe32(p + 4);
}

static int find_prop_in_node(const uint8_t *fdt, size_t fdt_sz, const char *target_node, const char *target_prop, size_t *out_off, uint32_t *out_len) {
  uint32_t total = 0;
  assert(SharkyCheckFdtHeader(fdt, fdt_sz, &total) == 1u);
  uint32_t off_st = SharkyLinReadBe32(fdt + 8);
  uint32_t off_str = SharkyLinReadBe32(fdt + 12);
  uint32_t sz_str = SharkyLinReadBe32(fdt + 32);
  uint32_t sz_st = SharkyLinReadBe32(fdt + 36);
  size_t pos = off_st, end = (size_t)off_st + sz_st;
  int depth = 0, match = 0;
  while (pos + 4 <= end) {
    uint32_t tok = SharkyLinReadBe32(fdt + pos);
    pos += 4;
    if (tok == SHARKY_FDT_BEGIN_NODE) {
      const char *nm = (const char *)(fdt + pos);
      while (pos < end && fdt[pos] != 0) pos++;
      pos = (pos + 4) & ~(size_t)3;
      depth++;
      if (depth == 2) match = (strcmp(nm, target_node) == 0);
    } else if (tok == SHARKY_FDT_END_NODE) {
      if (depth == 2) match = 0;
      depth--;
    } else if (tok == SHARKY_FDT_PROP) {
      uint32_t plen = SharkyLinReadBe32(fdt + pos);
      uint32_t noff = SharkyLinReadBe32(fdt + pos + 4);
      pos += 8;
      if (match && depth == 2 && noff < sz_str && strcmp((const char *)(fdt + off_str + noff), target_prop) == 0) {
        *out_off = pos;
        *out_len = plen;
        return 1;
      }
      pos += (plen + 3) & ~(size_t)3;
    } else if (tok == SHARKY_FDT_NOP) {
      continue;
    } else if (tok == SHARKY_FDT_END) {
      break;
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  assert(argc == 6);

  /* 1. Validate real ARM64 Image header from boot_hmos.img */
  size_t hlen = 0;
  uint8_t *hdr = read_file(argv[1], &hlen);
  SHARKY_ARM64_IMAGE_INFO info;
  assert(hlen == 4096);
  assert(SharkyValidateArm64Image(hdr, 47376896u, &info) == 1u);
  assert(info.TextOffset == 0ULL);
  assert(info.ImageSize == 0x2dd0000ULL);
  assert(info.AllocSize == 0x2e00000ULL);
  /* Invalid magic */
  hdr[0x38] = 'X';
  assert(SharkyValidateArm64Image(hdr, 47376896u, &info) == 0u);
  /* Valid magic but excessive text_offset */
  hdr[0x38] = 'A';
  hdr[0x0B] = 0x20;
  assert(SharkyValidateArm64Image(hdr, 47376896u, &info) == 0u);
  free(hdr);

  /* Oversized alloc */
  uint8_t bad[64];
  memset(bad, 0, sizeof(bad));
  bad[0x38] = 'A'; bad[0x39] = 'R'; bad[0x3A] = 'M'; bad[0x3B] = 0x64;
  bad[0x13] = 0x20; /* 512 MiB */
  assert(SharkyValidateArm64Image(bad, 64, &info) == 0u);
  assert(SharkyValidateArm64Image(bad, 32, &info) == 0u);

  /* 2. Patch 8-byte initrd properties in-place + verify sibling/child untouched */
  size_t f8_len = 0;
  uint8_t *f8 = read_file(argv[2], &f8_len);
  assert(SharkyPatchFdtInitrdInPlace(f8, f8_len, 0x0000000090000000ULL, 0x0000000093801234ULL) == 3u);
  size_t off = 0; uint32_t plen = 0;
  assert(find_prop_in_node(f8, f8_len, "chosen", "linux,initrd-start", &off, &plen) && plen == 8);
  assert(read_be64_at(f8 + off) == 0x0000000090000000ULL);
  assert(find_prop_in_node(f8, f8_len, "chosen", "linux,initrd-end", &off, &plen) && plen == 8);
  assert(read_be64_at(f8 + off) == 0x0000000093801234ULL);
  assert(find_prop_in_node(f8, f8_len, "decoy", "linux,initrd-start", &off, &plen) && plen == 8);
  assert(read_be64_at(f8 + off) == 0x1111111122222222ULL);
  /* High >4GiB 64-bit address works for 8-byte props */
  assert(SharkyPatchFdtInitrdInPlace(f8, f8_len, 0x0000000180000000ULL, 0x0000000184000000ULL) == 3u);
  assert(find_prop_in_node(f8, f8_len, "chosen", "linux,initrd-start", &off, &plen));
  assert(read_be64_at(f8 + off) == 0x0000000180000000ULL);
  free(f8);

  /* 3. Patch 4-byte initrd properties in-place + reject >4GiB */
  size_t f4_len = 0;
  uint8_t *f4 = read_file(argv[3], &f4_len);
  assert(SharkyPatchFdtInitrdInPlace(f4, f4_len, 0x88000000ULL, 0x8B800000ULL) == 3u);
  assert(find_prop_in_node(f4, f4_len, "chosen", "linux,initrd-start", &off, &plen) && plen == 4);
  assert(SharkyLinReadBe32(f4 + off) == 0x88000000U);
  assert(find_prop_in_node(f4, f4_len, "chosen", "linux,initrd-end", &off, &plen) && plen == 4);
  assert(SharkyLinReadBe32(f4 + off) == 0x8B800000U);
  assert(SharkyPatchFdtInitrdInPlace(f4, f4_len, 0x100000000ULL, 0x101000000ULL) == 0u);
  free(f4);

  /* 4. Missing end property returns mask=1 (not 3) */
  size_t fm_len = 0;
  uint8_t *fm = read_file(argv[4], &fm_len);
  assert(SharkyPatchFdtInitrdInPlace(fm, fm_len, 0x88000000ULL, 0x89000000ULL) == 1u);
  free(fm);

  /* 5. Missing both properties returns mask=0 */
  size_t fn_len = 0;
  uint8_t *fn = read_file(argv[5], &fn_len);
  assert(SharkyPatchFdtInitrdInPlace(fn, fn_len, 0x88000000ULL, 0x89000000ULL) == 0u);
  /* Truncated buffer fails cleanly */
  assert(SharkyPatchFdtInitrdInPlace(fn, fn_len - 1, 0x88000000ULL, 0x89000000ULL) == 0u);
  free(fn);

  printf("[PASS] test_linux_boot_host: ARM64 Image + FDT v17 8B/4B/negative checks OK\n");
  return 0;
}
"""


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="sharky_linux_test_") as td:
        d = Path(td)
        hdr_path = d / "hmos_hdr.bin"
        if BOOT_HMOS.is_file():
            with BOOT_HMOS.open("rb") as f:
                f.seek(4096)
                hdr_path.write_bytes(f.read(4096))
        else:
            synth = bytearray(4096)
            synth[0x38:0x3C] = b"ARM\x64"
            struct.pack_into("<QQ", synth, 0x08, 0, 0x2DD0000)
            hdr_path.write_bytes(synth)

        f8 = d / "fdt8.dtb"
        f4 = d / "fdt4.dtb"
        fm = d / "fdt_missing_end.dtb"
        fn = d / "fdt_missing_both.dtb"
        f8.write_bytes(build_fdt(b"\x00" * 8, b"\x00" * 8, include_nop=True, sibling_node=True))
        f4.write_bytes(build_fdt(b"\x00" * 4, b"\x00" * 4, include_nop=True, sibling_node=False))
        fm.write_bytes(build_fdt(b"\x00" * 8, None, include_nop=False, sibling_node=False))
        fn.write_bytes(build_fdt(None, None, include_nop=False, sibling_node=True))

        src = d / "harness.c"
        exe = d / "harness"
        src.write_text(HARNESS_C, encoding="utf-8")

        subprocess.run(
            [
                "cc",
                "-O2",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-fsanitize=address,undefined",
                f"-I{REPO_ROOT / 'Include'}",
                str(src),
                "-o",
                str(exe),
            ],
            check=True,
        )
        subprocess.run([str(exe), str(hdr_path), str(f8), str(f4), str(fm), str(fn)], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
