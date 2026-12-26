#!/usr/bin/env python3
"""Host ASan/UBSan qualification suite for universal dynamic MemoryMapLib.c (8/12/16/24 GiB)."""
from __future__ import annotations

import ctypes
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
MM_DIR = REPO_ROOT / "Library" / "MemoryMapLib"
INC_DIR = REPO_ROOT / "Include"

NO_HOB, ADD_MEM, ADD_DEV, HOB_ONLY = 0, 1, 2, 3
SYS_MEM, MEM_RES, MMAP_IO = 0, 1, 2
RESERV, BS_DATA, RT_DATA, CONV, MMIO = 0, 4, 6, 7, 11

SRC_STATIC, SRC_SMEM, SRC_FDT = 0, 1, 2


def build_fdt(
    memory_ranges,
    reserved_nodes,
    memreserve=(),
    initrd=None,
    mpss_disabled=True,
    ddr_size=None,
    extra_memory_nodes=None,
    memory_node_name="memory",
) -> bytes:
    strings = bytearray()
    str_off = {}

    def add_str(s: str) -> int:
        if s not in str_off:
            str_off[s] = len(strings)
            strings.extend(s.encode("ascii") + b"\x00")
        return str_off[s]

    dt = bytearray()

    def begin_node(name: str) -> None:
        dt.extend(struct.pack(">I", 1))
        dt.extend(name.encode("ascii") + b"\x00")
        while len(dt) % 4:
            dt.append(0)

    def end_node() -> None:
        dt.extend(struct.pack(">I", 2))

    def prop(name: str, val: bytes) -> None:
        dt.extend(struct.pack(">III", 3, len(val), add_str(name)))
        dt.extend(val)
        while len(dt) % 4:
            dt.append(0)

    begin_node("")
    prop("#address-cells", struct.pack(">I", 2))
    prop("#size-cells", struct.pack(">I", 2))

    for node_name, node_ranges, node_ddr in (extra_memory_nodes or []):
        begin_node(node_name)
        prop("device_type", b"memory\x00")
        if node_ddr is not None:
            prop("ddr_size", struct.pack(">I", node_ddr))
        prop("reg", b"".join(struct.pack(">QQ", b, s) for b, s in node_ranges))
        end_node()

    begin_node(memory_node_name)
    prop("device_type", b"memory\x00")
    if ddr_size is not None:
        prop("ddr_size", struct.pack(">I", ddr_size))
    prop("reg", b"".join(struct.pack(">QQ", b, s) for b, s in memory_ranges))
    end_node()

    begin_node("chosen")
    if initrd is not None:
        prop("linux,initrd-start", struct.pack(">Q", initrd[0]))
        prop("linux,initrd-end", struct.pack(">Q", initrd[1]))
    end_node()

    begin_node("reserved-memory")
    prop("#address-cells", struct.pack(">I", 2))
    prop("#size-cells", struct.pack(">I", 2))
    for name, ranges, status in reserved_nodes:
        begin_node(name)
        if ranges:
            prop("reg", b"".join(struct.pack(">QQ", b, s) for b, s in ranges))
        if status is not None:
            prop("status", status.encode("ascii") + b"\x00")
        end_node()
    if mpss_disabled:
        begin_node("mpss_region@89800000")
        prop("reg", struct.pack(">QQ", 0x89800000, 0x10800000))
        prop("status", b"disabled\x00")
        end_node()
    end_node()

    end_node()
    dt.extend(struct.pack(">I", 9))

    rsv = b"".join(struct.pack(">QQ", b, s) for b, s in memreserve) + struct.pack(">QQ", 0, 0)
    off_rsv = 40
    off_struct = off_rsv + len(rsv)
    off_strings = off_struct + len(dt)
    total = off_strings + len(strings)
    hdr = struct.pack(
        ">IIIIIIIIII",
        0xD00DFEED, total, off_struct, off_strings, off_rsv,
        17, 16, 0, len(strings), len(dt),
    )
    return bytes(hdr + rsv + dt + strings)


def build_smem_v12(ram_entries: list[tuple[int, int]]) -> bytes:
    """Build a synthetic 2 MiB SMEM v12 buffer with $TOC -> $PRT -> Item 402 (RAM_PTABLE v2)."""
    smem_size = 0x200000
    buf = bytearray(smem_size)

    # Item 402 RAM_PTABLE v2: 24B header + N * 72B entries
    tbl = bytearray(24 + len(ram_entries) * 72)
    struct.pack_into("<IIIII", tbl, 0, 0x9DA5E0A8, 0xAF9EC4E2, 2, 0, len(ram_entries))
    for idx, (start, length) in enumerate(ram_entries):
        off = 24 + idx * 72
        struct.pack_into("<QQ", tbl, off + 16, start, length)
        struct.pack_into("<I", tbl, off + 36, 0x0E)  # SDRAM
        struct.pack_into("<I", tbl, off + 44, 1)     # SYS_MEMORY
        struct.pack_into("<Q", tbl, off + 64, length)  # available_length

    # Place $PRT global partition at offset 0x10000, size 0x10000
    prt_off = 0x10000
    prt_sz = 0x10000
    buf[prt_off:prt_off + 4] = b"$PRT"
    # Uncached item header at prt_off + 32
    pos = 32
    item_sz = len(tbl)
    struct.pack_into("<HHIHH", buf, prt_off + pos, 0xA5A5, 402, item_sz, 0, 0)
    buf[prt_off + pos + 16:prt_off + pos + 16 + item_sz] = tbl
    lim = pos + 16 + item_sz
    struct.pack_into("<II", buf, prt_off + 12, lim, prt_sz - 64)

    # $TOC at tail 4 KiB
    pt_off = smem_size - 0x1000
    buf[pt_off:pt_off + 4] = b"$TOC"
    struct.pack_into("<I", buf, pt_off + 8, 1)  # 1 partition entry
    eo = pt_off + 32
    struct.pack_into("<II", buf, eo + 0, prt_off, prt_sz)
    struct.pack_into("<HH", buf, eo + 12, 0xFFFE, 0xFFFE)
    struct.pack_into("<I", buf, eo + 16, 32)
    return bytes(buf)


class Descriptor(ctypes.Structure):
    _fields_ = [
        ("Name", ctypes.c_char * 32),
        ("Address", ctypes.c_uint64),
        ("Length", ctypes.c_uint64),
        ("HobOption", ctypes.c_uint32),
        ("ResourceType", ctypes.c_uint32),
        ("ResourceAttribute", ctypes.c_uint32),
        ("MemoryType", ctypes.c_uint32),
        ("ArmAttributes", ctypes.c_uint32),
    ]


class MemSummary(ctypes.Structure):
    _fields_ = [
        ("Magic", ctypes.c_uint32),
        ("Version", ctypes.c_uint32),
        ("Source", ctypes.c_uint32),
        ("FdtFailCode", ctypes.c_uint32),
        ("SmemFailCode", ctypes.c_uint32),
        ("DescriptorCount", ctypes.c_uint32),
        ("TotalDramBytes", ctypes.c_uint64),
        ("UsableConvBytes", ctypes.c_uint64),
        ("HighBankTop", ctypes.c_uint64),
    ]


def compile_host(work: Path) -> ctypes.CDLL:
    inc = work / "Library"
    inc.mkdir(parents=True)
    (inc / "MemoryMapLib.h").write_text(r"""
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef uint8_t UINT8; typedef uint16_t UINT16; typedef uint32_t UINT32; typedef uint64_t UINT64;
typedef int16_t INT16; typedef int32_t INT32; typedef int64_t INT64;
typedef size_t UINTN; typedef char CHAR8; typedef int BOOLEAN;
typedef void VOID; typedef uint64_t EFI_PHYSICAL_ADDRESS;
#define STATIC static
#define CONST const
#define IN
#define OUT
#define TRUE 1
#define FALSE 0
#define MAX_UINT64 UINT64_MAX
#define SIZE_4MB (4U * 1024U * 1024U)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT 128
#define MAX_MEMORY_REGION_NAME_LENGTH 32
typedef enum { NoHob = 0, AddMem = 1, AddDev = 2, HobOnlyNoCacheSetting = 3 } EFI_MEMORY_HOB_OPTION;
typedef enum { SYS_MEM = 0, MEM_RES = 1, MMAP_IO = 2 } EFI_RESOURCE_TYPE;
typedef uint32_t EFI_RESOURCE_ATTRIBUTE_TYPE;
typedef enum { Reserv = 0, BsData = 4, RtData = 6, Conv = 7, MmIO = 11 } EFI_MEMORY_TYPE;
typedef uint32_t ARM_MEMORY_REGION_ATTRIBUTES;
#define SYS_MEM_CAP 1U
#define UNCACHEABLE 2U
#define INITIALIZED 4U
#define WRITE_BACK 1U
#define WRITE_BACK_XN 2U
#define WRITE_THROUGH_XN 3U
#define UNCACHED_UNBUFFERED_XN 4U
#define NS_DEVICE 5U
typedef struct {
  CHAR8 Name[MAX_MEMORY_REGION_NAME_LENGTH];
  EFI_PHYSICAL_ADDRESS Address;
  UINT64 Length;
  EFI_MEMORY_HOB_OPTION HobOption;
  EFI_RESOURCE_TYPE ResourceType;
  EFI_RESOURCE_ATTRIBUTE_TYPE ResourceAttribute;
  EFI_MEMORY_TYPE MemoryType;
  ARM_MEMORY_REGION_ATTRIBUTES ArmAttributes;
} EFI_MEMORY_REGION_DESCRIPTOR;
VOID GetMemoryMap(OUT EFI_MEMORY_REGION_DESCRIPTOR **MemoryDescriptor, OUT UINT8 *MemoryDescriptorCount);
""")
    (inc / "BaseLib.h").write_text(r"""
#pragma once
#include <string.h>
static inline int AsciiStrCmp(const char *a, const char *b) { return strcmp(a, b); }
static inline uint16_t ReadUnaligned16(const void *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline uint32_t ReadUnaligned32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint64_t ReadUnaligned64(const void *p) { uint64_t v; memcpy(&v, p, 8); return v; }
""")
    (inc / "BaseMemoryLib.h").write_text(r"""
#pragma once
#include <string.h>
static inline void *CopyMem(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
static inline void *ZeroMem(void *d, size_t n) { return memset(d, 0, n); }
static inline int CompareMem(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
""")
    (inc / "FdtLib.h").write_text(r"""
#pragma once
#include <stdint.h>
#include <string.h>
static inline uint32_t Fdt32ToCpu(uint32_t v) { return __builtin_bswap32(v); }
static inline uint64_t Fdt64ToCpu(uint64_t v) { return __builtin_bswap64(v); }
static inline uint32_t fdt_u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline int32_t FdtCheckHeader(const void *fdt) {
  const uint8_t *b = (const uint8_t *)fdt;
  return (fdt && fdt_u32(b) == 0xD00DFEED && fdt_u32(b + 4) >= 40) ? 0 : -1;
}
static inline uint32_t FdtTotalSize(const void *fdt) { return fdt_u32((const uint8_t *)fdt + 4); }
static inline int32_t FdtNextNode(const void *fdt, int32_t off, int32_t *depth) {
  const uint8_t *b = (const uint8_t *)fdt;
  uint32_t so = fdt_u32(b + 8), ss = fdt_u32(b + 36);
  const uint8_t *st = b + so;
  uint32_t pos = (uint32_t)off;
  if (pos >= ss) return -1;
  uint32_t tok = fdt_u32(st + pos);
  if (tok == 1) {
    pos += 4;
    while (pos < ss && st[pos] != 0) pos++;
    pos = (pos + 4) & ~3U;
  }
  while (pos + 4 <= ss) {
    tok = fdt_u32(st + pos);
    if (tok == 1) { if (depth) (*depth)++; return (int32_t)pos; }
    if (tok == 2) { if (depth) (*depth)--; pos += 4; continue; }
    if (tok == 3) { uint32_t len = fdt_u32(st + pos + 4); pos += 12 + ((len + 3) & ~3U); continue; }
    if (tok == 4) { pos += 4; continue; }
    break;
  }
  return -1;
}
static inline int32_t FdtFirstSubnode(const void *fdt, int32_t off) {
  int32_t d = 0;
  int32_t n = FdtNextNode(fdt, off, &d);
  return (n >= 0 && d == 1) ? n : -1;
}
static inline int32_t FdtNextSubnode(const void *fdt, int32_t off) {
  int32_t d = 1;
  int32_t n = off;
  while ((n = FdtNextNode(fdt, n, &d)) >= 0) {
    if (d == 1) return n;
    if (d < 1) return -1;
  }
  return -1;
}
static inline const char *FdtGetName(const void *fdt, int32_t off) {
  const uint8_t *b = (const uint8_t *)fdt;
  return (const char *)(b + fdt_u32(b + 8) + off + 4);
}
static inline int32_t FdtPathOffset(const void *fdt, const char *path) {
  if (strcmp(path, "/") == 0) return 0;
  if (path[0] != '/') return -1;
  int32_t cur = 0;
  const char *p = path + 1;
  while (*p) {
    const char *slash = strchr(p, '/');
    size_t len = slash ? (size_t)(slash - p) : strlen(p);
    int32_t sub = FdtFirstSubnode(fdt, cur);
    int32_t found = -1;
    while (sub >= 0) {
      const char *nm = FdtGetName(fdt, sub);
      if (strlen(nm) == len && memcmp(nm, p, len) == 0) { found = sub; break; }
      sub = FdtNextSubnode(fdt, sub);
    }
    if (found < 0) return -1;
    cur = found;
    p = slash ? slash + 1 : p + len;
  }
  return cur;
}
static inline const void *FdtGetProp(const void *fdt, int32_t off, const char *name, int32_t *len_out) {
  const uint8_t *b = (const uint8_t *)fdt;
  uint32_t so = fdt_u32(b + 8), stro = fdt_u32(b + 12), ss = fdt_u32(b + 36);
  const uint8_t *st = b + so;
  uint32_t pos = (uint32_t)off;
  if (pos >= ss || fdt_u32(st + pos) != 1) return NULL;
  pos += 4;
  while (pos < ss && st[pos] != 0) pos++;
  pos = (pos + 4) & ~3U;
  while (pos + 4 <= ss) {
    uint32_t tok = fdt_u32(st + pos);
    if (tok == 4) { pos += 4; continue; }
    if (tok != 3) break;
    uint32_t len = fdt_u32(st + pos + 4);
    uint32_t nameoff = fdt_u32(st + pos + 8);
    const char *pn = (const char *)(b + stro + nameoff);
    if (strcmp(pn, name) == 0) {
      if (len_out) *len_out = (int32_t)len;
      return st + pos + 12;
    }
    pos += 12 + ((len + 3) & ~3U);
  }
  if (len_out) *len_out = -1;
  return NULL;
}
""")
    (work / "ShengMemoryMap.h").write_text("#pragma once\nVOID ShengPrepareMemoryMap (IN CONST VOID *Fdt);\n")

    harness = work / "harness.c"
    harness.write_text(r"""
#include <sys/mman.h>
#include <stdint.h>
#include <string.h>

static const uint8_t *g_host_smem = NULL;
#define SHENG_SMEM_PTR_EXPR g_host_smem
#include "MemoryMapLib.c"

int run_prepare_case(
    uint64_t fdt_addr, const void *fdt_bytes, size_t fdt_len,
    const void *smem_bytes,
    EFI_MEMORY_REGION_DESCRIPTOR *out_desc, uint8_t *out_count,
    SHENG_MEM_SUMMARY *out_summary)
{
  g_host_smem = (const uint8_t *)smem_bytes;
  void *buf = NULL;
  size_t map_len = 0;
  if (fdt_bytes && fdt_len > 0) {
    map_len = (fdt_len + 0xfffULL) & ~0xfffULL;
    buf = mmap((void *)(uintptr_t)fdt_addr, map_len, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    if (buf == MAP_FAILED) return -1;
    memcpy(buf, fdt_bytes, fdt_len);
  }
  ShengPrepareMemoryMap(buf);
  EFI_MEMORY_REGION_DESCRIPTOR *descs = NULL;
  uint8_t cnt = 0;
  GetMemoryMap(&descs, &cnt);
  *out_count = cnt;
  memcpy(out_desc, descs, cnt * sizeof(*out_desc));
  ShengGetMemorySummary(out_summary);
  if (buf) munmap(buf, map_len);
  return 0;
}

uint32_t host_nominal_ram_gb(uint64_t bytes) { return ShengNominalRamGb(bytes); }
uint32_t host_nominal_storage_gb(uint64_t bytes) { return ShengNominalStorageGb(bytes); }
""")
    ext = "dylib" if sys.platform == "darwin" else "so"
    lib_path = work / f"mm.{ext}"
    subprocess.run(
        [
            "clang", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=undefined", "-fsanitize-trap=undefined",
            "-shared", "-fPIC",
            "-I", str(work),
            "-I", str(MM_DIR),
            "-I", str(INC_DIR),
            str(harness), "-o", str(lib_path),
        ],
        check=True,
    )
    lib = ctypes.CDLL(str(lib_path))
    lib.host_nominal_ram_gb.argtypes = [ctypes.c_uint64]
    lib.host_nominal_ram_gb.restype = ctypes.c_uint32
    lib.host_nominal_storage_gb.argtypes = [ctypes.c_uint64]
    lib.host_nominal_storage_gb.restype = ctypes.c_uint32
    return lib


def run_case(lib, fdt_addr: int, fdt_blob: bytes | None, smem_blob: bytes | None = None):
    out = (Descriptor * 128)()
    cnt = ctypes.c_uint8(0)
    summary = MemSummary()
    rc = lib.run_prepare_case(
        ctypes.c_uint64(fdt_addr),
        fdt_blob,
        len(fdt_blob) if fdt_blob else 0,
        smem_blob,
        out,
        ctypes.byref(cnt),
        ctypes.byref(summary),
    )
    assert rc == 0, f"mmap harness failed rc={rc}"
    return [out[i] for i in range(cnt.value)], summary


def assert_invariants(descs: list[Descriptor], summary: MemSummary, label: str):
    assert len(descs) < 128, f"{label}: descriptor overflow ({len(descs)})"
    assert summary.Magic == 0x314D4853, f"{label}: bad magic"
    assert summary.DescriptorCount == len(descs)

    ram_descs = sorted([d for d in descs if d.Address >= 0x80000000], key=lambda d: d.Address)
    for i, d in enumerate(ram_descs):
        assert d.Address % 0x1000 == 0 and d.Length % 0x1000 == 0, f"{label}: unaligned {d.Name}"
        if i > 0:
            prev_end = ram_descs[i - 1].Address + ram_descs[i - 1].Length
            assert prev_end <= d.Address, (
                f"{label}: overlap {ram_descs[i-1].Name} {hex(ram_descs[i-1].Address)}..{hex(prev_end)} "
                f"vs {d.Name} {hex(d.Address)}"
            )

    conv_descs = [d for d in ram_descs if d.MemoryType == CONV and d.ResourceType == SYS_MEM]
    dxe_heaps = [d for d in conv_descs if d.Name.decode() == "DXE Heap"]
    assert any(d.Length >= 0x01000000 for d in dxe_heaps), f"{label}: missing >=16MiB DXE Heap"

    # Must NEVER expose critical hardware holes as Conv
    forbidden = [
        (0xA8000000, 0xB8000000, "ABL/Kernel"),
        (0xD0000000, 0xD0010000, "ADSP DMA"),
        (0xE7CB0000, 0x100000000, "LowBank/HyperOS3 VM"),
        (0x8B8700000, 0x8C0000000, "Bank1 low 8/12/16G hole"),
    ]
    if summary.HighBankTop > 0xBFCBFF000:
        forbidden.append((0xBFCBFF000, 0xBFCC00000, "16G 0xBFCBFF000 reserved page"))

    for lo, hi, why in forbidden:
        for d in conv_descs:
            d_end = d.Address + d.Length
            assert not (d.Address < hi and d_end > lo), (
                f"{label}: forbidden {why} ({hex(lo)}..{hex(hi)}) exposed in Conv {d.Name.decode()} "
                f"{hex(d.Address)}..{hex(d_end)}"
            )


def main():
    with tempfile.TemporaryDirectory() as td:
        lib = compile_host(Path(td))
        base_reserved = [
            ("hyp_region@80000000", [(0x80000000, 0x011D0000)], "okay"),
            ("cdsp_secure_heap@82800000", [(0x82800000, 0x04600000)], "okay"),
            ("splash_region@b8000000", [(0xB8000000, 0x02B00000)], "okay"),
            ("tz_region@d8000000", [(0xD8000000, 0x0B940000)], "okay"),
        ]

        # 1. 8 GiB FDT (no initrd)
        mem_8g = [(0x80000000, 0x80000000), (0x880000000, 0x3B300000), (0x8C0000000, 0x140000000)]
        d8, s8 = run_case(lib, 0x8F0000000, build_fdt(mem_8g, base_reserved, ddr_size=8))
        assert_invariants(d8, s8, "8G-FDT")
        assert s8.Source == SRC_FDT and lib.host_nominal_ram_gb(s8.TotalDramBytes) == 8
        assert 6.0 <= s8.UsableConvBytes / (1 << 30) <= 7.5
        print(f"[PASS] 8G FDT: src={s8.Source} descs={len(d8)} usable={s8.UsableConvBytes/(1<<30):.2f} GiB")

        # 2. 12 GiB FDT with split high bank + multi-node memory + OS3.0.305.0 layout
        mem_12g_a = [(0x80000000, 0x80000000), (0x880000000, 0x39D00000), (0x8B9F00000, 0x01E00000)]
        mem_12g_b = [(0x8C0000000, 0x100000000), (0x9C0000000, 0x140000000)]
        fdt_12g = build_fdt(
            mem_12g_a, base_reserved, ddr_size=12,
            extra_memory_nodes=[("memory@8c0000000", mem_12g_b, None)],
        )
        d12, s12 = run_case(lib, 0x8F0000000, fdt_12g)
        assert_invariants(d12, s12, "12G-FDT")
        assert s12.Source == SRC_FDT and lib.host_nominal_ram_gb(s12.TotalDramBytes) == 12
        assert s12.HighBankTop == 0xB00000000
        assert 10.0 <= s12.UsableConvBytes / (1 << 30) <= 11.5
        print(f"[PASS] 12G FDT (split multi-node): src={s12.Source} descs={len(d12)} usable={s12.UsableConvBytes/(1<<30):.2f} GiB")

        # 3. 16 GiB FDT matching real PR #2 hardware /proc/iomem (OS3.0.306.0.WNXCNXM)
        #    Test WITHOUT explicit FDT reservation for 0xBFCBFF000 to verify built-in 16G hole guard!
        mem_16g = [
            (0x80000000, 0x80000000),
            (0x880000000, 0x38700000),
            (0x8B8900000, 0x01E00000),
            (0x8C0000000, 0x340000000),
        ]
        # Add 20 extra fragmented reserved-memory nodes to stress descriptor coalescing (<128)
        frag_reserved = list(base_reserved) + [
            (f"frag_{i}@8c{i:02x}00000", [(0x8C0000000 + i * 0x02000000, 0x10000)], "okay")
            for i in range(1, 21)
        ]
        d16, s16 = run_case(lib, 0x8F0000000, build_fdt(mem_16g, frag_reserved, ddr_size=16))
        assert_invariants(d16, s16, "16G-FDT-frag")
        assert s16.Source == SRC_FDT and lib.host_nominal_ram_gb(s16.TotalDramBytes) == 16
        assert s16.HighBankTop == 0xC00000000
        assert 14.0 <= s16.UsableConvBytes / (1 << 30) <= 15.5
        print(f"[PASS] 16G FDT (20 frag nodes + 0xBFCBFF000 guard): src={s16.Source} descs={len(d16)} usable={s16.UsableConvBytes/(1<<30):.2f} GiB")

        # 4. Tier 2 SMEM Item 402 fallback (FDT = NULL) for 8 GB, 12 GB, 16 GB
        for sku_gb, high_sz, exp_top in [
            (8,  0x140000000, 0xA00000000),
            (12, 0x240000000, 0xB00000000),
            (16, 0x340000000, 0xC00000000),
        ]:
            smem = build_smem_v12([
                (0x80000000, 0x80000000),
                (0x880000000, 0x40000000),
                (0x8C0000000, high_sz),
            ])
            ds, ss = run_case(lib, 0, None, smem)
            assert_invariants(ds, ss, f"{sku_gb}G-SMEM")
            assert ss.Source == SRC_SMEM and ss.FdtFailCode == 1
            assert lib.host_nominal_ram_gb(ss.TotalDramBytes) == sku_gb
            assert ss.HighBankTop == exp_top
            print(f"[PASS] {sku_gb}G SMEM v12 fallback: src={ss.Source} descs={len(ds)} usable={ss.UsableConvBytes/(1<<30):.2f} GiB")

        # 5. Tier 3 Static safe fallback (NULL FDT + zeroed SMEM)
        dst, sst = run_case(lib, 0, None, bytes(0x200000))
        assert_invariants(dst, sst, "STATIC-FALLBACK")
        assert sst.Source == SRC_STATIC and sst.FdtFailCode == 1 and sst.SmemFailCode == 1
        assert lib.host_nominal_ram_gb(sst.TotalDramBytes) == 8
        print(f"[PASS] Tier 3 Static fallback: src={sst.Source} descs={len(dst)} usable={sst.UsableConvBytes/(1<<30):.2f} GiB")

        # 6. Storage SKU rounding check
        assert lib.host_nominal_storage_gb(256 * 1000**3) == 256
        assert lib.host_nominal_storage_gb(512 * 1000**3) == 512
        assert lib.host_nominal_storage_gb(1000 * 1000**3) == 1024
        print("[PASS] Nominal RAM & UFS SKU rounding helpers")
        print("ALL_MEMORY_MAP_TESTS_PASS")


if __name__ == "__main__":
    main()
