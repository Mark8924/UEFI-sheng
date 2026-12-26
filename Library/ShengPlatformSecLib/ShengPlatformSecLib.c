// SPDX-License-Identifier: MIT
#include <Library/PlatformSecLib.h>
#include <Library/ArmSmmuDetachLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/BaseLib.h>
#include <Library/MemoryMapLib.h>
#include "../../Include/ShengBootGuard.h"
#ifndef SHARKY_UEFI_TYPES
#define SHARKY_UEFI_TYPES 1
#endif
#include "../../Include/ShengHwInfo.h"
#include "../MemoryMapLib/ShengMemoryMap.h"

extern UINT64 gSecEntryArg0;
extern VOID ShengGetMemorySummary (OUT SHENG_MEM_SUMMARY *Out);

STATIC VOID
ShengConfigureSmmuBypassEx (CONST UINT16 *Streams, UINTN Count, UINT32 BankFromTop, UINT32 TargetSctlr)
{
  CONST UINTN SmmuBase = 0x15000000ULL;
  UINT32 Idr0 = MmioRead32 (SmmuBase + 0x20);
  UINT32 Idr1 = MmioRead32 (SmmuBase + 0x24);
  UINT32 Idr2 = MmioRead32 (SmmuBase + 0x28);
  UINT32 SmrCount = Idr0 & 0xFFU;
  UINT32 Banks = Idr1 & 0xFFU;
  UINT32 Pages = 1U << (((Idr1 >> 28) & 7U) + 1U);

  if (!(Idr0 & (1U << 30)) || !(Idr2 & (1U << 12))) { return; }
  if ((Idr1 >> 31) || SmrCount == 0 || Pages > 128 || Banks < (BankFromTop + 2U) || Banks > 128) { return; }
  if (SmrCount > 128) { SmrCount = 128; }

  UINT32 Bank = Banks - 1U - BankFromTop;
  UINTN  CbOff = (UINTN)(Pages + Bank) * 4096U;
  UINT32 Sctlr = MmioRead32 (SmmuBase + CbOff);
  if (Sctlr & 1U) { return; } /* Never disturb an active context bank */

  MmioWrite32 (SmmuBase + CbOff, TargetSctlr & ~1U);
  MmioWrite32 (SmmuBase + 0x1800U + 4U * Bank, 1U);       /* CBA2R.VA64 = 1 */
  MmioWrite32 (SmmuBase + 0x1000U + 4U * Bank, 0x10000U); /* CBAR.TYPE = S1_TRANS_S2_BYPASS */
  MemoryFence ();

  if ((MmioRead32 (SmmuBase + CbOff) & 1U) != 0 ||
      MmioRead32 (SmmuBase + 0x1800U + 4U * Bank) != 1U ||
      MmioRead32 (SmmuBase + 0x1000U + 4U * Bank) != 0x10000U) {
    return;
  }

  for (UINTN K = 0; K < Count; K++) {
    UINT16 Sid = Streams[K];
    UINT32 FreeSlot = 0xFFFFFFFFU;
    BOOLEAN Matched = FALSE;
    for (UINT32 I = 0; I < SmrCount; I++) {
      UINT32 Smr = MmioRead32 (SmmuBase + 0x800U + 4U * I);
      if (!(Smr & 0x80000000U)) {
        if (FreeSlot == 0xFFFFFFFFU) { FreeSlot = I; }
        continue;
      }
      UINT32 Mask = (Smr >> 16) & 0x7FFFU;
      if (((Smr ^ Sid) & 0xFFFFU & ~Mask) == 0) {
        Matched = TRUE;
        break;
      }
    }
    if (!Matched && FreeSlot != 0xFFFFFFFFU) {
      MmioWrite32 (SmmuBase + 0xC00U + 4U * FreeSlot, Bank);
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0x800U + 4U * FreeSlot, 0x80000000U | Sid);
      MemoryFence ();
    }
  }
}

STATIC VOID
ShengConfigureSmmuS1Identity (CONST UINT16 *Streams, UINTN Count, UINT32 BankFromTop, UINT64 L1TablePa)
{
  CONST UINTN SmmuBase = 0x15000000ULL;
  UINT32 Idr0 = MmioRead32 (SmmuBase + 0x20);
  UINT32 Idr1 = MmioRead32 (SmmuBase + 0x24);
  UINT32 Idr2 = MmioRead32 (SmmuBase + 0x28);
  UINT32 SmrCount = Idr0 & 0xFFU;
  UINT32 Banks = Idr1 & 0xFFU;
  UINT32 Pages = 1U << (((Idr1 >> 28) & 7U) + 1U);

  if (!(Idr0 & (1U << 30)) || !(Idr2 & (1U << 12))) {
    DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 S1 abort: idr0=0x%08x idr2=0x%08x\n", Idr0, Idr2));
    return;
  }
  if ((Idr1 >> 31) || SmrCount == 0 || Pages > 128 || Banks < (BankFromTop + 2U) || Banks > 128) {
    DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 S1 abort: idr1=0x%08x smr=%u banks=%u pages=%u\n", Idr1, SmrCount, Banks, Pages));
    return;
  }
  if (SmrCount > 128) { SmrCount = 128; }

  /* Scan downward from Banks - 1 - BankFromTop to find the first FREE context bank (SCTLR.M == 0).
   * Never touch CB 127 (BypassStreams) or any already-active context bank (e.g. TZ/Display/UFS). */
  UINT32 Bank = 0xFFFFFFFFU;
  UINTN  CbOff = 0;
  for (INT32 Cand = (INT32)(Banks - 1U - BankFromTop); Cand >= 16; Cand--) {
    UINTN Off = (UINTN)(Pages + (UINT32)Cand) * 4096U;
    UINT32 Sctlr = MmioRead32 (SmmuBase + Off);
    if ((Sctlr & 1U) == 0U) {
      Bank = (UINT32)Cand;
      CbOff = Off;
      break;
    }
  }
  if (Bank == 0xFFFFFFFFU) {
    DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 S1 abort: no free CB found (banks=%u)\n", Banks));
    return;
  }

  /* Build 4 KiB-aligned 512-entry AArch64 L1 1 GiB identity table in permanent RtData DRAM:
   *   0..2 GiB (MMIO incl. GIC MBI 0x17110040 & PCIe 0x60000000) -> AttrIdx 1 = Device-nGnRnE (nG=1, NO GIC deadlock!)
   *   2..512 GiB (ALL DDR RAM, 8/12/16 GB SKUs)                  -> AttrIdx 0 = Normal WB-RWA Inner-Shareable (nG=1)! */
  volatile UINT64 *L1 = (volatile UINT64 *)(UINTN)L1TablePa;
  for (UINTN I = 0; I < 512U; I++) {
    UINT64 Attr = (I < 2U) ? 0x0060000000000C45ULL : 0x0060000000000F41ULL;
    L1[I] = ((UINT64)I << 30) | Attr;
  }
  for (UINTN Off = 0; Off < 4096U; Off += 64U) {
    UINTN Addr = (UINTN)(L1TablePa + Off);
    __asm__ volatile ("dc civac, %0" :: "r" (Addr) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");

  UINT32 Oas = (Idr2 >> 4) & 7U;
  if (Oas == 0U) { Oas = 2U; }
  /* CBAR = 0x0001F300 | VMID:
   *   TYPE    = 0b01 (Stage-1 translate, Stage-2 bypass)
   *   MEMATTR = 0xF  (Normal WB-RWA in S2 bypass, so S1 attributes win for both MMIO Device & DDR Normal!)
   *   BPSHCFG = 0b11 (Use incoming S1 shareability: ISH for DDR, NSH for Device!) */
  UINT32 CbarVal = 0x0001F300U | (Bank & 0xFFU);
  MmioWrite32 (SmmuBase + CbOff + 0x000U, 0U);
  MmioWrite32 (SmmuBase + CbOff + 0x004U, 0x00000301U);              /* ACTLR: QCOM cacheable walk/coherence (proven in hw.c!) */
  MmioWrite32 (SmmuBase + 0x1800U + 4U * Bank, 1U);                  /* CBA2R.VA64 = 1 */
  MmioWrite32 (SmmuBase + 0x1000U + 4U * Bank, CbarVal);             /* CBAR: S1_TRANS_S2_BYPASS + WB-RWA + Use-S1-SH */
  MmioWrite32 (SmmuBase + CbOff + 0x010U, 0x00038010U | Oas);        /* TCR2: SEP=7, AS=1, PA=OAS */
  MmioWrite32 (SmmuBase + CbOff + 0x030U, 0x80803519U);              /* TCR: EAE=1, EPD1=1, SH0=ISH, WB-RWA, T0SZ=25 (39b) */
  MmioWrite64 (SmmuBase + CbOff + 0x020U, L1TablePa | ((UINT64)Bank << 48)); /* TTBR0 */
  MmioWrite64 (SmmuBase + CbOff + 0x028U, ((UINT64)Bank << 48));     /* TTBR1 */
  MmioWrite32 (SmmuBase + CbOff + 0x038U, 0x000000FFU);              /* MAIR0: [0]=0xFF WB-RWA, [1]=0x00 Device-nGnRnE */
  MmioWrite32 (SmmuBase + CbOff + 0x03CU, 0U);                       /* MAIR1 */
  MmioWrite32 (SmmuBase + CbOff + 0x058U, MmioRead32 (SmmuBase + CbOff + 0x058U) & 0xC00001FEU);
  MemoryFence ();
  MmioWrite32 (SmmuBase + CbOff + 0x618U, 0U);                       /* TLBIALL */
  MmioWrite32 (SmmuBase + CbOff + 0x7F0U, 0xFFFFFFFFU);              /* TLBSYNC */
  for (UINT32 T = 0; T < 10000U; T++) {
    if ((MmioRead32 (SmmuBase + CbOff + 0x7F4U) & 1U) == 0U) { break; }
  }
  MmioWrite32 (SmmuBase + CbOff + 0x000U, 0x0000014FU);              /* SCTLR: M|TRE|AFE|AFFD|CFRE|HUPCF, CFCFG=0 (no bus stall!) */
  MemoryFence ();

  UINT32 SctlrAfter = MmioRead32 (SmmuBase + CbOff + 0x000U);
  UINT32 CbarAfter  = MmioRead32 (SmmuBase + 0x1000U + 4U * Bank);
  if ((SctlrAfter & 1U) == 0U) {
    DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 S1 failed enable CB%u sctlr=0x%08x cbar=0x%08x\n", Bank, SctlrAfter, CbarAfter));
    return;
  }

  UINT32 Bound = 0U;
  for (UINTN K = 0; K < Count; K++) {
    UINT16 Sid = Streams[K];
    UINT32 FreeSlot = 0xFFFFFFFFU;
    BOOLEAN Matched = FALSE;
    for (UINT32 I = 0; I < SmrCount; I++) {
      UINT32 Smr = MmioRead32 (SmmuBase + 0x800U + 4U * I);
      if (!(Smr & 0x80000000U)) {
        if (FreeSlot == 0xFFFFFFFFU) { FreeSlot = I; }
        continue;
      }
      UINT32 Mask = (Smr >> 16) & 0x7FFFU;
      if (((Smr ^ Sid) & 0xFFFFU & ~Mask) == 0) {
        Matched = TRUE;
        if (Mask == 0U) {
          MmioWrite32 (SmmuBase + 0xC00U + 4U * I, Bank);
          MemoryFence ();
          Bound++;
        }
        break;
      }
    }
    if (!Matched && FreeSlot != 0xFFFFFFFFU) {
      MmioWrite32 (SmmuBase + 0xC00U + 4U * FreeSlot, Bank);
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0x800U + 4U * FreeSlot, 0x80000000U | Sid);
      MemoryFence ();
      Bound++;
    }
  }
  DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 S1 OK: CB%u/%u cbar=0x%08x sctlr=0x%08x bound=%u/%u l1=0x%llx\n",
          Bank, Banks, CbarAfter, SctlrAfter, Bound, (UINT32)Count, L1TablePa));
}

VOID
PlatformInitialize (VOID)
{
  /* Never write PMIC SDAM 0x7148 = 0x04 here: on HyperOS 3 (OS3.x) XBL treats
   * SDAM 0x04 as EDL (9008) instead of Fastboot! Test builds use Android misc
   * BCB ("bootonce-bootloader") in ShengAutoBoot.c instead, which works safely
   * across HyperOS 1, 2, and 3 without ever entering 9008. */
  DEBUG ((DEBUG_ERROR, "Sheng boot: SDAM 0x04 latch disabled (HyperOS 1/2/3 safe), WDT untouched\n"));
  ShengPrepareMemoryMap ((CONST VOID *)(UINTN)gSecEntryArg0);
  {
    SHENG_MEM_SUMMARY Summary;
    ShengGetMemorySummary (&Summary);
    volatile UINT8 *HwDst = (volatile UINT8 *)(UINTN)SHENG_HW_INFO_PA;
    CONST UINT8    *HwSrc = (CONST UINT8 *)&Summary;
    for (UINTN B = 0; B < sizeof (Summary); B++) {
      HwDst[B] = HwSrc[B];
    }
    for (UINTN Off = 0; Off < sizeof (Summary); Off += 64U) {
      UINTN Addr = (UINTN)(SHENG_HW_INFO_PA + Off);
      __asm__ volatile ("dc cvac, %0" :: "r" (Addr) : "memory");
    }
    __asm__ volatile ("dsb sy" ::: "memory");

    EFI_MEMORY_REGION_DESCRIPTOR *Desc = NULL;
    UINT8 DescCnt = 0;
    UINT64 ConvBytes = 0;
    GetMemoryMap (&Desc, &DescCnt);
    for (UINT8 I = 0; I < DescCnt; I++) {
      if (Desc[I].MemoryType == Conv && Desc[I].ResourceType == SYS_MEM) {
        ConvBytes += Desc[I].Length;
      }
    }
    CONST CHAR8 *SrcName = (Summary.Source == ShengMemSrcFdt) ? "FDT" :
                           ((Summary.Source == ShengMemSrcSmem) ? "SMEM" : "STATIC");
    DEBUG ((DEBUG_ERROR, "[MEMMAP] src=%a fdtRc=%u smemRc=%u sku=%uGB entries=%u convMiB=%Lu top=0x%Lx\n",
            SrcName, Summary.FdtFailCode, Summary.SmemFailCode,
            ShengNominalRamGb (Summary.TotalDramBytes),
            (UINT32)DescCnt, ConvBytes >> 20, Summary.HighBankTop));
    for (UINT8 I = 0; I < DescCnt; I++) {
      if (Desc[I].MemoryType == Conv && Desc[I].ResourceType == SYS_MEM) {
        DEBUG ((DEBUG_ERROR, "[MEMMAP]   Conv[%u]: 0x%Lx - 0x%Lx (%Lu MiB) %a\n",
                (UINT32)I, Desc[I].Address, Desc[I].Address + Desc[I].Length - 1ULL,
                Desc[I].Length >> 20, Desc[I].Name));
      }
    }
  }
  CONST UINT16 SkipStreams[] = {
    0x1C00, 0x1C01, 0x1C03, 0x1C04, 0x2801, 0x2C01, /* MDSS/MDP Display */
    0x0060                                          /* UFS Storage (detached pre-EBS on macOS path) */
  };
  ArmSmmuDetach (SkipStreams, ARRAY_SIZE (SkipStreams));

  /* Windows-only SMMU routes (USB0 0x0040, QUP1/QUP2 0x00A3/0x00B6/0x0423/0x0436,
   * PCIe0 0x1400/0x1401, ADSP/CAMSS) are intentionally deferred to
   * SHENG_WINDOWS_PREP_PROTOCOL->PrepareForWindows() inside ShengPcie0Dxe so that
   * selecting macOS 27.3 leaves apps_smmu 100% clean for Sm8550AppsSmmu/Ath12kWifi/QcomDwc3. */
  (VOID)ShengConfigureSmmuBypassEx;
  (VOID)ShengConfigureSmmuS1Identity;
}
