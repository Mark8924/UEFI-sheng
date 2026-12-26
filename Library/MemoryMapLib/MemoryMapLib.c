// SPDX-License-Identifier: BSD-3-Clause
// Universal dynamic memory map for Xiaomi Pad 6S Pro (sheng, SM8550):
//   Tier 1: Hardened ABL FDT (/memory multi-node + sort/coalesce + /reserved-memory + /memreserve/)
//   Tier 2: Hardened Qualcomm SMEM v12 Item 402 (RAM_PTABLE @ 0x81D00000)
//   Tier 3: Conservative 8 GiB static fallback (safe across 8/12/16/24 GiB SKUs)
//
// Single universal UEFI image automatically adapts across 8 GiB, 12 GiB, 16 GiB, and 24 GiB SKUs
// without compile-time SHENG_12GB_MEMORY_MAP / SHENG_16GB_MEMORY_MAP variants.
// Reservations: ianchb/sm8550-mainline 42f3b40c702abbc37c3a04c95af008cd283aeaf3.
#include <Library/MemoryMapLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>
#include "ShengMemoryMap.h"
#ifndef SHARKY_UEFI_TYPES
#define SHARKY_UEFI_TYPES 1
#endif
#include "../../Include/ShengHwInfo.h"

/* Immutable hardware/MMIO/firmware carveout template + Tier 3 safe static fallback.
 * Note:
 *  - [0xE7CB0000, 0xF3800000) stays conservatively reserved across all SKUs (proven safe on 8/12/16 GiB).
 *  - [0x8B8700000, 0x8C0000000) is excluded across all SKUs (covers 8 GiB 0x8BB300000, 12 GiB 0x8B9D00000/0x8B8700000,
 *    and 16 GiB 0x8B8700000 hardware holes with -0x1600000 linear shift per +4 GiB).
 */
STATIC EFI_MEMORY_REGION_DESCRIPTOR gMemoryDescriptor[] = {
  {"hyp-region@80000000", 0x80000000, 0x00A00000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"cpusys-vm-region@80a00000", 0x80A00000, 0x00400000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"hyp-tags-region@80e00000", 0x80E00000, 0x003D0000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"XBL Ramdump", 0x81200000, 0x00280000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"XBL DT", 0x81A00000, 0x00040000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"AOP", 0x81C00000, 0x00060000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"aop-cmd-db-region@81c60000", 0x81C60000, 0x00020000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"aop-config-merged-region@81c800", 0x81C80000, 0x00074000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"SMEM", 0x81D00000, 0x00200000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"adsp-mhi-region@81f00000", 0x81F00000, 0x00020000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"global-sync-region@82600000", 0x82600000, 0x00100000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"tz-stat-region@82700000", 0x82700000, 0x00100000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"ipa-fw-region@9b080000", 0x9B080000, 0x00010000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"ipa-gsi-region@9b090000", 0x9B090000, 0x0000A000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"gpu-micro-code-region@9b09a000", 0x9B09A000, 0x00002000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"spss-region@9b100000", 0x9B100000, 0x00180000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"spu-tz-shared-region@9b280000", 0x9B280000, 0x00060000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"spu-modem-shared-region@9b2e000", 0x9B2E0000, 0x00020000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"camera-region@9b300000", 0x9B300000, 0x00800000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"video-region@9bb00000", 0x9BB00000, 0x00700000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"cvp-region@9c200000", 0x9C200000, 0x00700000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"cdsp-region@9c900000", 0x9C900000, 0x02000000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"q6-cdsp-dtb-region@9e900000", 0x9E900000, 0x00080000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"q6-adsp-dtb-region@9e980000", 0x9E980000, 0x00080000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"adspslpi-region@9ea00000", 0x9EA00000, 0x04680000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"rmtfs-region@ccd00000", 0xCCD00000, 0x00280000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"tz-reserved-region@d8000000", 0xD8000000, 0x00100000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"xbl-sc-region@d8100000", 0xD8100000, 0x00040000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"cpucp-fw-region@d8140000", 0xD8140000, 0x001C0000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"qtee-region@d8300000", 0xD8300000, 0x00500000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"ta-region@d8800000", 0xD8800000, 0x08A00000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"tz-tags-region@e1200000", 0xE1200000, 0x02740000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"hwfence-shbuf-region@e6440000", 0xE6440000, 0x002DD000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"llcc-lpi-region@ff800000", 0xFF800000, 0x00600000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"FD Reserved", 0xA7000000, 0x00100000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"UEFI FD", 0xA7100000, 0x00300000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"UEFI FD Reserved", 0xA7400000, 0x00200000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"Info Blk", 0xA7601000, 0x00001000, AddMem, SYS_MEM, SYS_MEM_CAP, RtData, WRITE_BACK_XN},
  {"MMU PageTables", 0xA7602000, 0x00003000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK_XN},
  {"Log Buffer", 0xA7605000, 0x00008000, AddMem, SYS_MEM, SYS_MEM_CAP, RtData, WRITE_BACK_XN},
  {"UEFI Stack", 0xA760D000, 0x00040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK_XN},
  {"SEC Heap", 0xA764D000, 0x0008C000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK_XN},
  {"Sched Heap", 0xA76D9000, 0x00400000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK_XN},
  {"FV Region", 0xA7AD9000, 0x00400000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK_XN},
  {"UEFI RESV", 0xA7ED9000, 0x00127000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK_XN},
  {"Kernel", 0xA8000000, 0x10000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK_XN},
  {"DXE Heap", 0xBAB00000, 0x0D1C0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN},
  {"DRAM gap 0xC7CC0000", 0xC7CC0000, 0x05040000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN},
  {"DRAM gap 0xCCF80000", 0xCCF80000, 0x03080000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN},
  {"ADSP DMA 0xD0000000", 0xD0000000, 0x00010000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"DRAM gap 0xD0010000", 0xD0010000, 0x04CF0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN},
  {"DRAM gap 0xE7CB0000", 0xE7CB0000, 0x0BB50000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"HyperOS3 VM Reserved 0xF3800000", 0xF3800000, 0x0C000000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  /* Conservative 8 GiB static Tier 3 fallback only; dynamic FDT & SMEM paths expose full 8/12/16/24 GiB. */
  {"DRAM bank 1 low", 0x880000000, 0x38700000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN},
  {"DRAM bank 1 high", 0x8C0000000, 0x140000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN},
  {"IMEM Base", 0x14680000, 0x0002A000, NoHob, MMAP_IO, INITIALIZED, Conv, NS_DEVICE},
  {"IMEM Cookie Base", 0x146AA000, 0x00016000, AddDev, MMAP_IO, INITIALIZED, Conv, NS_DEVICE},
  {"GCC", 0x00100000, 0x00100000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"IPC_ROUTER_TOP", 0x00400000, 0x00100000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"SECURITY CONTROL", 0x00780000, 0x00007000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"QUP", 0x00800000, 0x00300000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PRNG_CFG_PRNG", 0x010C0000, 0x0000C000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PCIE0_PARF_PHY", 0x01C00000, 0x00020000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"UFS_MEM_UFS", 0x01D80000, 0x00040000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"CRYPTO0 CRYPTO", 0x01DC0000, 0x00040000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"CORE_TOP_CSR", 0x01F00000, 0x00100000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PERIPH_SS", 0x08800000, 0x00100000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"USB", 0x0A600000, 0x00200000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"AOSS", 0x0B000000, 0x04000000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"TLMM", 0x0F000000, 0x01000000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"SMMU", 0x15000000, 0x00200000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"APSS_HM", 0x17000000, 0x02000000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PCIE0_ECAM_MEM", 0x60000000, 0x04000000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"NOMAP 811D0000", 0x811D0000, 0x00030000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"RSRV0 gap0", 0x81480000, 0x00580000, AddMem, SYS_MEM, SYS_MEM_CAP, Reserv, WRITE_BACK_XN},
  {"XBL Ramdump", 0x81A40000, 0x001C0000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"RSRV1", 0x86E00000, 0x02A00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK_XN},
  {"PIL Reserved gap0", 0x8A800000, 0x10880000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"PIL Reserved gap1", 0x9B09C000, 0x00064000, AddMem, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN},
  {"Display Demura gap0", 0xA3080000, 0x02500000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN},
  {"DBI Dump", 0xA6100000, 0x00F00000, NoHob, MMAP_IO, INITIALIZED, Conv, UNCACHED_UNBUFFERED_XN},
  {"CPU Vectors", 0xA7600000, 0x00001000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"Display Reserved", 0xB8000000, 0x02B00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN},
  {"NOMAP FFE00000", 0xFFE00000, 0x00200000, HobOnlyNoCacheSetting, MEM_RES, UNCACHEABLE, Reserv, UNCACHED_UNBUFFERED_XN}
};

#define SHENG_RANGE_LIMIT MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT
#define SHENG_WORK_LIMIT  256U
#define SHENG_PAGE_MASK   0xfffULL
#define SHENG_FDT_LIMIT   (16U * 1024U * 1024U)

/* Known 16 GiB live /proc/iomem 4 KiB reserved page (OS3.0.306.0.WNXCNXM). */
#define SHENG_16G_RSVD_BASE 0xBFCBFF000ULL
#define SHENG_16G_RSVD_END  0xBFCC00000ULL

typedef struct { UINT64 Base; UINT64 End; } SHENG_RAM_RANGE;
STATIC EFI_MEMORY_REGION_DESCRIPTOR mPrepared[SHENG_RANGE_LIMIT];
STATIC UINTN mPreparedCount;
STATIC SHENG_MEM_SUMMARY mMemSummary;

STATIC BOOLEAN
ShengEnabled (CONST VOID *Fdt, INT32 Node)
{
  INT32 Length;
  CONST CHAR8 *Status = FdtGetProp (Fdt, Node, "status", &Length);
  return Status == NULL ||
    (Length == 3 && CompareMem (Status, "ok", 3) == 0) ||
    (Length == 5 && CompareMem (Status, "okay", 5) == 0);
}

STATIC BOOLEAN
ShengRanges (CONST VOID *Fdt, INT32 Node, SHENG_RAM_RANGE *Ranges, UINTN *Count, UINTN Limit)
{
  INT32 Length;
  CONST UINT8 *Reg = FdtGetProp (Fdt, Node, "reg", &Length);
  if (Reg == NULL) { return TRUE; }
  if (Length < 0 || (Length % 16) != 0) { return FALSE; }
  for (INT32 At = 0; At < Length; At += 16) {
    UINT64 Base = Fdt64ToCpu (ReadUnaligned64 (Reg + At));
    UINT64 Size = Fdt64ToCpu (ReadUnaligned64 (Reg + At + 8));
    if (Size == 0) { continue; }
    if (Size > MAX_UINT64 - Base || *Count == Limit) { return FALSE; }
    Ranges[(*Count)++] = (SHENG_RAM_RANGE){Base, Base + Size};
  }
  return TRUE;
}

STATIC BOOLEAN
ShengTwoCells (CONST VOID *Fdt, INT32 Node, CONST CHAR8 *Name)
{
  INT32 Length;
  CONST VOID *Value = FdtGetProp (Fdt, Node, Name, &Length);
  return Value != NULL && Length == 4 && Fdt32ToCpu (ReadUnaligned32 (Value)) == 2;
}

STATIC BOOLEAN
ShengSortAndCoalesce (SHENG_RAM_RANGE *Ranges, UINTN *Count)
{
  if (*Count == 0) { return FALSE; }
  for (UINTN I = 1; I < *Count; I++) {
    SHENG_RAM_RANGE Key = Ranges[I];
    UINTN J = I;
    while (J > 0 && Ranges[J - 1].Base > Key.Base) {
      Ranges[J] = Ranges[J - 1];
      J--;
    }
    Ranges[J] = Key;
  }
  UINTN Merged = 0;
  for (UINTN I = 1; I < *Count; I++) {
    if (Ranges[I].Base < Ranges[Merged].End) { return FALSE; }
    if (Ranges[I].Base == Ranges[Merged].End) {
      Ranges[Merged].End = Ranges[I].End;
    } else {
      Ranges[++Merged] = Ranges[I];
    }
  }
  *Count = Merged + 1;
  return TRUE;
}

STATIC BOOLEAN
ShengCut (SHENG_RAM_RANGE *Ranges, UINTN *Count, SHENG_RAM_RANGE Cut, UINTN Limit)
{
  SHENG_RAM_RANGE Out[SHENG_WORK_LIMIT];
  UINTN Used = 0;
  if (Limit > SHENG_WORK_LIMIT) { return FALSE; }
  for (UINTN I = 0; I < *Count; I++) {
    SHENG_RAM_RANGE R = Ranges[I];
    if (R.End <= Cut.Base || R.Base >= Cut.End) {
      if (Used == Limit) { return FALSE; }
      Out[Used++] = R;
    } else {
      if (R.Base < Cut.Base) {
        if (Used == Limit) { return FALSE; }
        Out[Used++] = (SHENG_RAM_RANGE){R.Base, Cut.Base};
      }
      if (R.End > Cut.End) {
        if (Used == Limit) { return FALSE; }
        Out[Used++] = (SHENG_RAM_RANGE){Cut.End, R.End};
      }
    }
  }
  CopyMem (Ranges, Out, Used * sizeof (*Out));
  *Count = Used;
  return TRUE;
}

STATIC BOOLEAN
ShengCoalesceName (CONST CHAR8 *Name)
{
  return AsciiStrCmp (Name, "FDT RAM") == 0 ||
    AsciiStrCmp (Name, "SMEM RAM") == 0 ||
    AsciiStrCmp (Name, "ABL reserved") == 0 ||
    AsciiStrCmp (Name, "ABL input") == 0;
}

STATIC BOOLEAN
ShengAppend (EFI_MEMORY_REGION_DESCRIPTOR Descriptor, UINT64 Base, UINT64 End, UINTN *Count)
{
  if (End <= Base) { return TRUE; }
  if ((Base | End) & SHENG_PAGE_MASK) { return FALSE; }
  if (*Count > 0) {
    EFI_MEMORY_REGION_DESCRIPTOR *Prev = &mPrepared[*Count - 1];
    if (Prev->Address + Prev->Length == Base &&
        Prev->HobOption == Descriptor.HobOption &&
        Prev->ResourceType == Descriptor.ResourceType &&
        Prev->ResourceAttribute == Descriptor.ResourceAttribute &&
        Prev->MemoryType == Descriptor.MemoryType &&
        Prev->ArmAttributes == Descriptor.ArmAttributes &&
        ShengCoalesceName (Prev->Name) &&
        ShengCoalesceName (Descriptor.Name)) {
      Prev->Length += End - Base;
      return TRUE;
    }
  }
  if (*Count >= SHENG_RANGE_LIMIT - 1) { return FALSE; }
  Descriptor.Address = Base;
  Descriptor.Length = End - Base;
  mPrepared[(*Count)++] = Descriptor;
  return TRUE;
}

STATIC EFI_MEMORY_REGION_DESCRIPTOR
ShengFreeDescriptor (VOID)
{
  EFI_MEMORY_REGION_DESCRIPTOR Result = {
    "FDT RAM", 0, 0, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN
  };
  return Result;
}

STATIC BOOLEAN
ShengInitrd (CONST VOID *Fdt, SHENG_RAM_RANGE *Range)
{
  INT32 Chosen = FdtPathOffset (Fdt, "/chosen");
  INT32 StartLength, EndLength;
  if (Chosen < 0) { return FALSE; }
  CONST VOID *Start = FdtGetProp (Fdt, Chosen, "linux,initrd-start", &StartLength);
  CONST VOID *End = FdtGetProp (Fdt, Chosen, "linux,initrd-end", &EndLength);
  if (Start == NULL || End == NULL || (StartLength != 4 && StartLength != 8) ||
      (EndLength != 4 && EndLength != 8)) { return FALSE; }
  Range->Base = StartLength == 4 ? Fdt32ToCpu (ReadUnaligned32 (Start)) :
    Fdt64ToCpu (ReadUnaligned64 (Start));
  Range->End = EndLength == 4 ? Fdt32ToCpu (ReadUnaligned32 (End)) :
    Fdt64ToCpu (ReadUnaligned64 (End));
  return Range->Base < Range->End && Range->End <= MAX_UINT64 - SHENG_PAGE_MASK;
}

STATIC UINT64
ShengSumConvBytes (CONST EFI_MEMORY_REGION_DESCRIPTOR *Descs, UINTN Count)
{
  UINT64 Sum = 0;
  for (UINTN I = 0; I < Count; I++) {
    if (Descs[I].MemoryType == Conv && Descs[I].ResourceType == SYS_MEM) {
      Sum += Descs[I].Length;
    }
  }
  return Sum;
}

STATIC BOOLEAN
ShengHasUsableDxeHeap (CONST EFI_MEMORY_REGION_DESCRIPTOR *Descs, UINTN Count)
{
  for (UINTN I = 0; I < Count; I++) {
    if (AsciiStrCmp (Descs[I].Name, "DXE Heap") == 0 &&
        Descs[I].MemoryType == Conv &&
        Descs[I].ResourceType == SYS_MEM &&
        Descs[I].Length >= 0x01000000ULL) {
      return TRUE;
    }
  }
  return FALSE;
}

#define SHENG_SMEM_BASE              0x81D00000ULL
#define SHENG_SMEM_SIZE              0x00200000U
#define SHENG_SMEM_PTABLE_TAIL       0x00001000U
#define SHENG_SMEM_GLOBAL_HOST       0xFFFEU
#define SHENG_SMEM_PRIVATE_CANARY    0xA5A5U
#define SHENG_SMEM_ITEM_RAM_PTABLE   402U
#define SHENG_RAM_PTABLE_MAGIC1      0x9DA5E0A8U
#define SHENG_RAM_PTABLE_MAGIC2      0xAF9EC4E2U
#define SHENG_RAM_PART_SDRAM         0x0EU
#define SHENG_RAM_PART_SYS_MEMORY    1U

#ifndef SHENG_SMEM_PTR_EXPR
#define SHENG_SMEM_PTR_EXPR ((CONST UINT8 *)(UINTN)SHENG_SMEM_BASE)
#endif

STATIC BOOLEAN
ShengSmemFindItem402 (OUT CONST UINT8 **OutPtr, OUT UINT32 *OutSize)
{
  CONST UINT8 *Smem = SHENG_SMEM_PTR_EXPR;
  if (Smem == NULL) { return FALSE; }
  UINT32 PtOff = SHENG_SMEM_SIZE - SHENG_SMEM_PTABLE_TAIL;

  /* 1. Search SMEM v12 $TOC -> global $PRT partition (0xFFFE/0xFFFE or 0xFFFF/0xFFFF). */
  if (Smem[PtOff] == '$' && Smem[PtOff + 1] == 'T' && Smem[PtOff + 2] == 'O' && Smem[PtOff + 3] == 'C') {
    UINT32 PtNum = ReadUnaligned32 ((CONST UINT32 *)(Smem + PtOff + 8U));
    UINT32 MaxE  = (SHENG_SMEM_PTABLE_TAIL - 32U) / 48U;
    if (PtNum > MaxE) { PtNum = MaxE; }
    for (UINT32 I = 0; I < PtNum; I++) {
      UINT32 Eo   = PtOff + 32U + I * 48U;
      UINT32 Poff = ReadUnaligned32 ((CONST UINT32 *)(Smem + Eo + 0U));
      UINT32 Psz  = ReadUnaligned32 ((CONST UINT32 *)(Smem + Eo + 4U));
      UINT16 H0   = ReadUnaligned16 ((CONST UINT16 *)(Smem + Eo + 12U));
      UINT16 H1   = ReadUnaligned16 ((CONST UINT16 *)(Smem + Eo + 14U));
      UINT32 Cl   = ReadUnaligned32 ((CONST UINT32 *)(Smem + Eo + 16U));
      if (Poff == 0U || Psz < 64U || Poff + Psz > SHENG_SMEM_SIZE) { continue; }
      if (!((H0 == SHENG_SMEM_GLOBAL_HOST && H1 == SHENG_SMEM_GLOBAL_HOST) ||
            (H0 == 0xFFFFU && H1 == 0xFFFFU))) { continue; }
      if (Smem[Poff] != '$' || Smem[Poff + 1] != 'P' || Smem[Poff + 2] != 'R' || Smem[Poff + 3] != 'T') {
        continue;
      }
      UINT32 Lim = ReadUnaligned32 ((CONST UINT32 *)(Smem + Poff + 12U));
      if (Lim > Psz) { Lim = Psz; }
      UINT32 Pos = 32U;
      for (UINT32 C = 0; C < 512U && Pos + 16U <= Lim; C++) {
        if (ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Pos)) != SHENG_SMEM_PRIVATE_CANARY) { break; }
        UINT16 It   = ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Pos + 2U));
        UINT32 Esz  = ReadUnaligned32 ((CONST UINT32 *)(Smem + Poff + Pos + 4U));
        UINT16 PadD = ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Pos + 8U));
        UINT16 PadH = ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Pos + 10U));
        UINT32 Drel = Pos + 16U + (UINT32)PadH;
        UINT32 Next = Drel + Esz;
        if (Esz > Psz || Next <= Pos || Next > Lim) { break; }
        if (It == SHENG_SMEM_ITEM_RAM_PTABLE) {
          *OutPtr  = Smem + Poff + Drel;
          *OutSize = (Esz >= PadD) ? (Esz - PadD) : Esz;
          return TRUE;
        }
        Pos = Next;
      }
      UINT32 FreeCac = ReadUnaligned32 ((CONST UINT32 *)(Smem + Poff + 16U));
      UINT32 Cli = (Cl >= 16U && Cl <= 1024U) ? Cl : 32U;
      UINT32 Hs  = (16U + Cli - 1U) & ~(Cli - 1U);
      if (FreeCac < Psz && Psz >= Hs && FreeCac >= Lim) {
        UINT32 Cp = Psz - Hs;
        for (UINT32 C = 0; C < 512U && Cp > FreeCac; C++) {
          if (ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Cp)) != SHENG_SMEM_PRIVATE_CANARY) { break; }
          UINT16 It   = ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Cp + 2U));
          UINT32 Esz  = ReadUnaligned32 ((CONST UINT32 *)(Smem + Poff + Cp + 4U));
          UINT16 PadD = ReadUnaligned16 ((CONST UINT16 *)(Smem + Poff + Cp + 8U));
          if (Esz == 0U || Esz > Cp || Cp - Esz < FreeCac) { break; }
          UINT32 Drel = Cp - Esz;
          if (It == SHENG_SMEM_ITEM_RAM_PTABLE) {
            *OutPtr  = Smem + Poff + Drel;
            *OutSize = (Esz >= PadD) ? (Esz - PadD) : Esz;
            return TRUE;
          }
          if (Drel < Hs) { break; }
          Cp = Drel - Hs;
        }
      }
    }
  }

  /* 2. Fallback: legacy global SMEM TOC at SMEM_BASE + 0x0D0 + 402 * 16. */
  UINT32 TocOff = 0x0D0U + SHENG_SMEM_ITEM_RAM_PTABLE * 16U;
  UINT32 Alloc  = ReadUnaligned32 ((CONST UINT32 *)(Smem + TocOff + 0U));
  UINT32 Off    = ReadUnaligned32 ((CONST UINT32 *)(Smem + TocOff + 4U));
  UINT32 Sz     = ReadUnaligned32 ((CONST UINT32 *)(Smem + TocOff + 8U));
  if (Alloc != 0U && Off != 0U && Sz >= 24U && Off + Sz <= SHENG_SMEM_SIZE) {
    *OutPtr  = Smem + Off;
    *OutSize = Sz;
    return TRUE;
  }
  return FALSE;
}

STATIC UINT32
ShengPrepareMemoryMapFromSmem (VOID)
{
  CONST UINT8 *Tbl = NULL;
  UINT32 TblSz = 0;
  SHENG_RAM_RANGE Free[SHENG_WORK_LIMIT];
  UINTN FreeCount = 0, Count = 0;
  BOOLEAN HasHighBank = FALSE;
  UINT64 TotalDram = 0;
  UINT64 HighBankTop = 0;

  if (!ShengSmemFindItem402 (&Tbl, &TblSz) || Tbl == NULL || TblSz < 24U) { return 1U; }
  UINT32 Magic1   = ReadUnaligned32 ((CONST UINT32 *)(Tbl + 0U));
  UINT32 Magic2   = ReadUnaligned32 ((CONST UINT32 *)(Tbl + 4U));
  UINT32 Version  = ReadUnaligned32 ((CONST UINT32 *)(Tbl + 8U));
  UINT32 NumParts = ReadUnaligned32 ((CONST UINT32 *)(Tbl + 16U));
  if (Magic1 != SHENG_RAM_PTABLE_MAGIC1 || Magic2 != SHENG_RAM_PTABLE_MAGIC2 ||
      (Version != 1U && Version != 2U) || NumParts == 0U || NumParts > 32U) { return 2U; }

  UINT32 EntrySz = (Version == 2U) ? 72U : 64U;
  if (24U + NumParts * EntrySz > TblSz) { return 3U; }

  for (UINT32 I = 0; I < NumParts; I++) {
    CONST UINT8 *E = Tbl + 24U + I * EntrySz;
    UINT64 Start    = ReadUnaligned64 ((CONST UINT64 *)(E + 16U));
    UINT64 Size     = ReadUnaligned64 ((CONST UINT64 *)(E + 24U));
    UINT32 Category = ReadUnaligned32 ((CONST UINT32 *)(E + 36U));
    UINT32 Type     = ReadUnaligned32 ((CONST UINT32 *)(E + 44U));
    UINT64 UseLen   = Size;
    if (Version == 2U) {
      UINT64 AvailLen = ReadUnaligned64 ((CONST UINT64 *)(E + 64U));
      if (AvailLen != 0ULL && AvailLen <= Size) { UseLen = AvailLen; }
    }
    if (Category != SHENG_RAM_PART_SDRAM || Type != SHENG_RAM_PART_SYS_MEMORY || UseLen == 0ULL) {
      continue;
    }
    if (UseLen > MAX_UINT64 - Start) { return 4U; }
    UINT64 Base = (Start + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
    UINT64 End  = (Start + UseLen) & ~SHENG_PAGE_MASK;
    if (Base >= End) { continue; }
    if (!((Base >= 0x80000000ULL && End <= 0x100000000ULL) ||
          (Base >= 0x880000000ULL && End <= 0x1000000000ULL))) { return 5U; }
    if (FreeCount == SHENG_WORK_LIMIT) { return 6U; }
    Free[FreeCount++] = (SHENG_RAM_RANGE){Base, End};
  }
  if (!ShengSortAndCoalesce (Free, &FreeCount)) { return 7U; }
  for (UINTN I = 0; I < FreeCount; I++) {
    UINT64 Base = Free[I].Base;
    UINT64 End  = Free[I].End;
    if (Base <= 0x8C0000000ULL && End >= 0xA00000000ULL) { HasHighBank = TRUE; }
    if (Base >= 0x880000000ULL && End > HighBankTop) { HighBankTop = End; }
    TotalDram += End - Base;
  }
  if (!HasHighBank || TotalDram < 0x180000000ULL || TotalDram > 0x800000000ULL) { return 8U; }

  /* Keep all firmware/ADSP/TZ/Display/UEFI regions (<0xBAB00000) and verified hardware-locked
   * carveouts strictly out of Free[] across 8/12/16/24 GiB SKUs. */
  if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0x80000000ULL, 0xBAB00000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xD0000000ULL, 0xD0010000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xD4D00000ULL, 0xD8000000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xE7CB0000ULL, 0x100000000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0x8B8700000ULL, 0x8C0000000ULL}, SHENG_WORK_LIMIT)) {
    return 9U;
  }
  if (HighBankTop > SHENG_16G_RSVD_BASE) {
    if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){SHENG_16G_RSVD_BASE, SHENG_16G_RSVD_END}, SHENG_WORK_LIMIT)) {
      return 10U;
    }
  }
  for (UINTN I = 0; I < ARRAY_SIZE (gMemoryDescriptor); I++) {
    EFI_MEMORY_REGION_DESCRIPTOR D = gMemoryDescriptor[I];
    BOOLEAN ExistingFree = D.MemoryType == Conv && D.ResourceType == SYS_MEM;
    if (!ExistingFree && D.Length != 0 && D.Length <= MAX_UINT64 - D.Address) {
      if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){D.Address, D.Address + D.Length}, SHENG_WORK_LIMIT)) {
        return 11U;
      }
    }
  }

  for (UINTN I = 0; I < ARRAY_SIZE (gMemoryDescriptor); I++) {
    EFI_MEMORY_REGION_DESCRIPTOR D = gMemoryDescriptor[I];
    BOOLEAN ExistingFree = D.MemoryType == Conv && D.ResourceType == SYS_MEM;
    if (!ExistingFree) {
      if (!ShengAppend (D, D.Address, D.Address + D.Length, &Count)) { return 12U; }
      continue;
    }
    if (AsciiStrCmp (D.Name, "DXE Heap") != 0) {
      continue;
    }
    for (UINTN J = 0; J < FreeCount; J++) {
      UINT64 Base = MAX (D.Address, Free[J].Base);
      UINT64 End  = MIN (D.Address + D.Length, Free[J].End);
      Base = (Base + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
      End &= ~SHENG_PAGE_MASK;
      if (Base >= End) { continue; }
      if (!ShengAppend (D, Base, End, &Count)) { return 13U; }
    }
  }
  if (!ShengHasUsableDxeHeap (mPrepared, Count)) { return 14U; }

  for (UINTN I = 0; I < Count; I++) {
    if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){mPrepared[I].Address,
        mPrepared[I].Address + mPrepared[I].Length}, SHENG_WORK_LIMIT)) { return 15U; }
  }
  EFI_MEMORY_REGION_DESCRIPTOR SmemRamDesc = {
    "SMEM RAM", 0, 0, AddMem, SYS_MEM, SYS_MEM_CAP, Conv, WRITE_BACK_XN
  };
  for (UINTN I = 0; I < FreeCount; I++) {
    UINT64 Base = (Free[I].Base + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
    UINT64 End  = Free[I].End & ~SHENG_PAGE_MASK;
    if (!ShengAppend (SmemRamDesc, Base, End, &Count)) { return 16U; }
  }

  mPreparedCount              = Count;
  mMemSummary.Source          = ShengMemSrcSmem;
  mMemSummary.TotalDramBytes  = TotalDram;
  mMemSummary.UsableConvBytes = ShengSumConvBytes (mPrepared, Count);
  mMemSummary.HighBankTop     = HighBankTop;
  mMemSummary.DescriptorCount = (UINT32)Count;
  return 0U;
}

STATIC UINT32
ShengPrepareMemoryMapFromFdt (IN CONST VOID *Fdt)
{
  SHENG_RAM_RANGE Free[SHENG_WORK_LIMIT];
  SHENG_RAM_RANGE Reserved[SHENG_WORK_LIMIT];
  SHENG_RAM_RANGE Inputs[2];
  UINTN FreeCount = 0, ReservedCount = 0, Count = 0;
  INT32 Root, Res, Length, Mpss;
  CONST VOID *Value;
  BOOLEAN MpssDisabled;

  mPreparedCount = 0;
  if (Fdt == NULL || ((UINTN)Fdt & 3) || FdtCheckHeader (Fdt) != 0) { return 1U; }
  Root = FdtPathOffset (Fdt, "/");
  Res = FdtPathOffset (Fdt, "/reserved-memory");
  if (Root < 0 || Res < 0 ||
      !ShengTwoCells (Fdt, Root, "#address-cells") || !ShengTwoCells (Fdt, Root, "#size-cells") ||
      !ShengTwoCells (Fdt, Res, "#address-cells") || !ShengTwoCells (Fdt, Res, "#size-cells")) { return 2U; }

  /* Collect ALL enabled root device_type="memory" nodes (handles /memory, /memory@80000000, multi-node FDTs). */
  BOOLEAN FoundMemory = FALSE;
  UINT32 DdrSize = 0;
  for (INT32 Node = FdtFirstSubnode (Fdt, Root); Node >= 0; Node = FdtNextSubnode (Fdt, Node)) {
    CONST CHAR8 *Type = FdtGetProp (Fdt, Node, "device_type", &Length);
    if (Type == NULL || Length != 7 || CompareMem (Type, "memory", 7) != 0) { continue; }
    if (!ShengEnabled (Fdt, Node)) { continue; }
    FoundMemory = TRUE;
    if (!ShengRanges (Fdt, Node, Free, &FreeCount, SHENG_WORK_LIMIT)) { return 3U; }
    if (DdrSize == 0) {
      Value = FdtGetProp (Fdt, Node, "ddr_size", &Length);
      if (Value != NULL && Length == 4) {
        DdrSize = Fdt32ToCpu (ReadUnaligned32 (Value));
      }
    }
  }
  if (!FoundMemory || FreeCount == 0 || (DdrSize != 0 && (DdrSize < 4 || DdrSize > 32))) { return 4U; }

  for (UINTN I = 0; I < FreeCount; I++) {
    UINT64 Base = Free[I].Base;
    UINT64 End  = Free[I].End;
    if (!((Base >= 0x80000000ULL && End <= 0x100000000ULL) ||
          (Base >= 0x880000000ULL && End <= 0x1000000000ULL))) { return 5U; }
  }
  if (!ShengSortAndCoalesce (Free, &FreeCount)) { return 6U; }

  BOOLEAN HasHighBank = FALSE;
  UINT64 HighBankTop = 0;
  UINT64 TotalDram = 0;
  for (UINTN I = 0; I < FreeCount; I++) {
    UINT64 Base = Free[I].Base;
    UINT64 End  = Free[I].End;
    if (Base <= 0x8C0000000ULL && End >= 0xA00000000ULL) { HasHighBank = TRUE; }
    if (Base >= 0x880000000ULL && End > HighBankTop) { HighBankTop = End; }
    TotalDram += End - Base;
  }
  if (!HasHighBank || TotalDram < 0x180000000ULL || TotalDram > 0x800000000ULL) { return 7U; }

  Inputs[0] = (SHENG_RAM_RANGE){0, 0};
  BOOLEAN HasInitrd = ShengInitrd (Fdt, &Inputs[0]);

  for (INT32 Node = FdtFirstSubnode (Fdt, Res); Node >= 0; Node = FdtNextSubnode (Fdt, Node)) {
    if (ShengEnabled (Fdt, Node) && !ShengRanges (Fdt, Node, Reserved, &ReservedCount, SHENG_WORK_LIMIT)) {
      return 8U;
    }
  }
  /* Preserve the FDT memreserve block, including entries outside /reserved-memory. */
  UINT32 Total  = FdtTotalSize (Fdt);
  UINT32 Offset = Fdt32ToCpu (ReadUnaligned32 ((CONST UINT8 *)Fdt + 16));
  BOOLEAN Terminated = FALSE;
  if (Total < 40 || Total > SHENG_FDT_LIMIT || Offset < 40 || (Offset & 3)) { return 9U; }
  while (Offset <= Total && Total - Offset >= 16) {
    UINT64 Base = Fdt64ToCpu (ReadUnaligned64 ((CONST UINT8 *)Fdt + Offset));
    UINT64 Size = Fdt64ToCpu (ReadUnaligned64 ((CONST UINT8 *)Fdt + Offset + 8));
    Offset += 16;
    if (Base == 0 && Size == 0) { Terminated = TRUE; break; }
    if (Size > MAX_UINT64 - Base || ReservedCount == SHENG_WORK_LIMIT) { return 10U; }
    Reserved[ReservedCount++] = (SHENG_RAM_RANGE){Base, Base + Size};
  }
  if (!Terminated) { return 11U; }

  for (UINTN I = 0; I < ReservedCount; I++) {
    SHENG_RAM_RANGE Cut = Reserved[I];
    if (Cut.End > MAX_UINT64 - SHENG_PAGE_MASK) { return 12U; }
    Cut.Base &= ~SHENG_PAGE_MASK;
    Cut.End   = (Cut.End + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
    if (!ShengCut (Free, &FreeCount, Cut, SHENG_WORK_LIMIT)) { return 12U; }
  }

  /* Universal SM8550/sheng hardware-locked carveouts across 8/12/16/24 GiB SKUs. */
  if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xA8000000ULL, 0xB8000000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xD0000000ULL, 0xD0010000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xD4D00000ULL, 0xD8000000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0xE7CB0000ULL, 0x100000000ULL}, SHENG_WORK_LIMIT) ||
      !ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){0x8B8700000ULL, 0x8C0000000ULL}, SHENG_WORK_LIMIT) ||
      (UINT64)(UINTN)Fdt > MAX_UINT64 - Total - SHENG_PAGE_MASK) {
    return 13U;
  }
  if (HighBankTop > SHENG_16G_RSVD_BASE) {
    if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){SHENG_16G_RSVD_BASE, SHENG_16G_RSVD_END}, SHENG_WORK_LIMIT)) {
      return 13U;
    }
  }

  Inputs[1] = (SHENG_RAM_RANGE){(UINT64)(UINTN)Fdt, (UINT64)(UINTN)Fdt + Total};
  for (UINTN I = 0; I < ARRAY_SIZE (Inputs); I++) {
    if (I == 0 && !HasInitrd) { continue; }
    if (!((Inputs[I].Base >= 0x80000000ULL && Inputs[I].End <= 0x100000000ULL) ||
          (Inputs[I].Base >= 0x880000000ULL && Inputs[I].End <= 0x1000000000ULL))) { return 14U; }
    Inputs[I].Base &= ~SHENG_PAGE_MASK;
    Inputs[I].End   = (Inputs[I].End + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
    if (!ShengCut (Free, &FreeCount, Inputs[I], SHENG_WORK_LIMIT)) { return 14U; }
  }

  Mpss = FdtPathOffset (Fdt, "/reserved-memory/mpss_region@89800000");
  Value = Mpss < 0 ? NULL : FdtGetProp (Fdt, Mpss, "status", &Length);
  MpssDisabled = Value != NULL && Length == 9 && CompareMem (Value, "disabled", 9) == 0;

  for (UINTN I = 0; I < ARRAY_SIZE (gMemoryDescriptor); I++) {
    EFI_MEMORY_REGION_DESCRIPTOR D = gMemoryDescriptor[I];
    BOOLEAN Reclaim = AsciiStrCmp (D.Name, "NOMAP 811D0000") == 0 ||
      AsciiStrCmp (D.Name, "RSRV0 gap0") == 0 ||
      (D.Address == 0x81a40000 && AsciiStrCmp (D.Name, "XBL Ramdump") == 0) ||
      AsciiStrCmp (D.Name, "RSRV1") == 0 || AsciiStrCmp (D.Name, "PIL Reserved gap1") == 0 ||
      AsciiStrCmp (D.Name, "NOMAP FFE00000") == 0 ||
      (MpssDisabled && AsciiStrCmp (D.Name, "PIL Reserved gap0") == 0);
    BOOLEAN ExistingFree = D.MemoryType == Conv && D.ResourceType == SYS_MEM;
    if (!Reclaim && !ExistingFree) {
      if (!ShengAppend (D, D.Address, D.Address + D.Length, &Count)) { return 15U; }
      continue;
    }
    /* Non-"DXE Heap" static free placeholders are superseded by the live FDT Free[] list emitted below,
     * avoiding redundant hole-splitting descriptors on fragmented 12/16 GiB device trees. */
    if (ExistingFree && AsciiStrCmp (D.Name, "DXE Heap") != 0) {
      continue;
    }
    SHENG_RAM_RANGE Keep[SHENG_WORK_LIMIT] = {{D.Address, D.Address + D.Length}};
    UINTN KeepCount = 1;
    for (UINTN J = 0; J < FreeCount; J++) {
      UINT64 Base = MAX (D.Address, Free[J].Base);
      UINT64 End  = MIN (D.Address + D.Length, Free[J].End);
      Base = (Base + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
      End &= ~SHENG_PAGE_MASK;
      if (Base >= End) { continue; }
      EFI_MEMORY_REGION_DESCRIPTOR Available = ExistingFree ? D : ShengFreeDescriptor ();
      if (!ShengAppend (Available, Base, End, &Count) ||
          !ShengCut (Keep, &KeepCount, (SHENG_RAM_RANGE){Base, End}, SHENG_WORK_LIMIT)) { return 16U; }
    }
    for (UINTN J = 0; J < KeepCount; J++) {
      EFI_MEMORY_REGION_DESCRIPTOR Held = D;
      if (ExistingFree) {
        Held.ResourceType = MEM_RES;
        Held.MemoryType   = Reserv;
        Held.HobOption    = HobOnlyNoCacheSetting;
        CopyMem (Held.Name, "ABL reserved", sizeof ("ABL reserved"));
        for (UINTN K = 0; K < ARRAY_SIZE (Inputs); K++) {
          if (K == 0 && !HasInitrd) { continue; }
          if (Inputs[K].Base < Keep[J].End && Inputs[K].End > Keep[J].Base) {
            Held.HobOption = AddMem;
            break;
          }
        }
      }
      if (!ShengAppend (Held, Keep[J].Base, Keep[J].End, &Count)) { return 17U; }
    }
  }

  /* Map handoff inputs that lie in gaps in the original firmware map. */
  for (UINTN I = 0; I < ARRAY_SIZE (Inputs); I++) {
    if (I == 0 && !HasInitrd) { continue; }
    SHENG_RAM_RANGE Missing[SHENG_WORK_LIMIT] = {Inputs[I]};
    UINTN MissingCount = 1;
    for (UINTN J = 0; J < Count; J++) {
      if (!ShengCut (Missing, &MissingCount, (SHENG_RAM_RANGE){mPrepared[J].Address,
          mPrepared[J].Address + mPrepared[J].Length}, SHENG_WORK_LIMIT)) { return 18U; }
    }
    EFI_MEMORY_REGION_DESCRIPTOR Held = {
      "ABL input", 0, 0, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK_XN
    };
    for (UINTN J = 0; J < MissingCount; J++) {
      if (!ShengAppend (Held, Missing[J].Base, Missing[J].End, &Count)) { return 18U; }
    }
  }

  /* Emit remaining bank fragments omitted by the static map (including 12/16/24 GiB high-bank extension). */
  for (UINTN I = 0; I < Count; I++) {
    if (!ShengCut (Free, &FreeCount, (SHENG_RAM_RANGE){mPrepared[I].Address,
        mPrepared[I].Address + mPrepared[I].Length}, SHENG_WORK_LIMIT)) { return 19U; }
  }
  for (UINTN I = 0; I < FreeCount; I++) {
    UINT64 Base = (Free[I].Base + SHENG_PAGE_MASK) & ~SHENG_PAGE_MASK;
    UINT64 End  = Free[I].End & ~SHENG_PAGE_MASK;
    if (!ShengAppend (ShengFreeDescriptor (), Base, End, &Count)) { return 19U; }
  }
  if (!ShengHasUsableDxeHeap (mPrepared, Count)) { return 20U; }

  mPreparedCount              = Count;
  mMemSummary.Source          = ShengMemSrcFdt;
  mMemSummary.TotalDramBytes  = TotalDram;
  mMemSummary.UsableConvBytes = ShengSumConvBytes (mPrepared, Count);
  mMemSummary.HighBankTop     = HighBankTop;
  mMemSummary.DescriptorCount = (UINT32)Count;
  return 0U;
}

VOID
ShengPrepareMemoryMap (IN CONST VOID *Fdt)
{
  mPreparedCount = 0;
  ZeroMem (&mMemSummary, sizeof (mMemSummary));
  mMemSummary.Magic   = SHENG_HW_INFO_MAGIC;
  mMemSummary.Version = SHENG_HW_INFO_VERSION;

  UINT32 FdtRc = ShengPrepareMemoryMapFromFdt (Fdt);
  mMemSummary.FdtFailCode = FdtRc;
  if (mPreparedCount == 0) {
    UINT32 SmemRc = ShengPrepareMemoryMapFromSmem ();
    mMemSummary.SmemFailCode = SmemRc;
    if (mPreparedCount == 0) {
      mMemSummary.Source          = ShengMemSrcStatic;
      mMemSummary.TotalDramBytes  = 8ULL << 30;
      mMemSummary.UsableConvBytes = ShengSumConvBytes (gMemoryDescriptor, ARRAY_SIZE (gMemoryDescriptor));
      mMemSummary.HighBankTop     = 0xA00000000ULL;
      mMemSummary.DescriptorCount = (UINT32)ARRAY_SIZE (gMemoryDescriptor);
    }
  }
}

VOID
ShengGetMemorySummary (OUT SHENG_MEM_SUMMARY *Out)
{
  if (Out != NULL) {
    CopyMem (Out, &mMemSummary, sizeof (mMemSummary));
  }
}

VOID
GetMemoryMap (
  OUT EFI_MEMORY_REGION_DESCRIPTOR **MemoryDescriptor,
  OUT UINT8                         *MemoryDescriptorCount)
{
  *MemoryDescriptor      = mPreparedCount ? mPrepared : gMemoryDescriptor;
  *MemoryDescriptorCount = mPreparedCount ? (UINT8)mPreparedCount : ARRAY_SIZE (gMemoryDescriptor);
}
