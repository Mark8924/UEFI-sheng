// SPDX-License-Identifier: MIT
#include <Library/PlatformSecLib.h>
#include <Library/ArmSmmuDetachLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/BaseLib.h>
#include "../../Include/ShengBootGuard.h"
#include "../MemoryMapLib/ShengMemoryMap.h"

extern UINT64 gSecEntryArg0;

STATIC VOID
ShengConfigureSmmuBypass (CONST UINT16 *Streams, UINTN Count)
{
  CONST UINTN SmmuBase = 0x15000000ULL;
  UINT32 Idr0 = MmioRead32 (SmmuBase + 0x20);
  UINT32 Idr1 = MmioRead32 (SmmuBase + 0x24);
  UINT32 Idr2 = MmioRead32 (SmmuBase + 0x28);
  UINT32 SmrCount = Idr0 & 0xFFU;
  UINT32 Banks = Idr1 & 0xFFU;
  UINT32 Pages = 1U << (((Idr1 >> 28) & 7U) + 1U);

  if (!(Idr0 & (1U << 30)) || !(Idr2 & (1U << 12))) { return; }
  if ((Idr1 >> 31) || SmrCount == 0 || Pages > 128 || Banks < 2 || Banks > 128) { return; }
  if (SmrCount > 128) { SmrCount = 128; }

  UINT32 Bank = Banks - 1;
  UINTN  CbOff = (UINTN)(Pages + Bank) * 4096U;
  UINT32 Sctlr = MmioRead32 (SmmuBase + CbOff);
  if (Sctlr & 1U) { return; } /* Never disturb an active context bank */

  MmioWrite32 (SmmuBase + CbOff, 0);
  MmioWrite32 (SmmuBase + 0x1800U + 4U * Bank, 1U);       /* CBA2R.VA64 = 1 */
  MmioWrite32 (SmmuBase + 0x1000U + 4U * Bank, 0x10000U); /* CBAR.TYPE = S1_TRANS_S2_BYPASS */
  MemoryFence ();

  if (MmioRead32 (SmmuBase + CbOff) != 0 ||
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

VOID
PlatformInitialize (VOID)
{
  struct br_arbiter Arbiter = {
    (volatile uint32_t *)(UINTN)0xc400000,
    (volatile uint32_t *)(UINTN)0xc42d000, 0
  };
  struct br_found Found;
  uint8_t Before = 0xff, After = 0xff;
  INTN Mark = br_find (&Arbiter, &Found);
  if (Mark == 0 && Found.owner == Arbiter.ee) {
    Mark = br_set_bootloader ((volatile uint32_t *)(UINTN)0xc440000,
                             (volatile uint32_t *)(UINTN)0xc500000,
                             &Arbiter, Found.apid, &Before, &After);
  } else if (Mark == 0) {
    Mark = -1;
  }
  INT64 Status = ShengWatchdogCall (BR_WDT_STATUS, 0, 0);
  INT64 Set = -1, Enable = -1;
  if (Mark == 0 && Status == 0) {
    ShengWatchdogCall (BR_WDT_CONTROL, BR_WDT_DISABLE, 0);
    Set = ShengWatchdogCall (BR_WDT_SET_TIME, BR_WDT_TIMEOUT_MS, BR_WDT_TIMEOUT_MS);
    if (Set == 0) Enable = ShengWatchdogCall (BR_WDT_CONTROL, BR_WDT_ENABLE, 0);
  }
  DEBUG ((DEBUG_ERROR, "Sheng guard: mark=%d %02x->%02x status=%Ld set=%Ld enable=%Ld\n",
          Mark, Before, After, Status, Set, Enable));
  if (Mark != 0 || Status != 0 || Set != 0 || Enable != 0) {
    ShengWatchdogCall (0x84000009, 0, 0);
    for (;;) __asm__ volatile ("wfe");
  }
  ShengPrepareMemoryMap ((CONST VOID *)(UINTN)gSecEntryArg0);
  CONST UINT16 SkipStreams[] = {
    0x1C00, 0x1C01, 0x1C03, 0x1C04, 0x2801, 0x2C01, /* MDSS/MDP Display */
    0x0060                                          /* UFS Storage */
  };
  ArmSmmuDetach (SkipStreams, ARRAY_SIZE (SkipStreams));

  CONST UINT16 BypassStreams[] = {
    0x0040,                                         /* USB0 DWC3 */
    0x00A3, 0x00B6, 0x0423, 0x0436,                 /* QUP1 & QUP2 DMA */
    0x1400, 0x1401                                  /* PCIe0 WCN7850 (sm8550.dtsi iommu-map) */
    /* NOTE: ADSP SIDs 0x1001/0x1061 intentionally left free for WinQcomAudio stage-1 mapping */
  };
  ShengConfigureSmmuBypass (BypassStreams, ARRAY_SIZE (BypassStreams));
}
