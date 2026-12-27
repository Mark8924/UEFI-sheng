// SPDX-License-Identifier: MIT
// Host unit & visual verification test suite for SharkyBootMenu.h and SharkySlotCore.h.
// Compile with:
//   clang -fsanitize=address,undefined -O1 -g -Wall -Wextra -Werror \
//     -I../Include test_sharky_menu_host.c -o test_sharky_menu_host
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SharkyBootMenu.h"
#include "SharkyBootConfig.h"
#include "SharkySlotCore.h"
#include "BootResetCore.h"

static void
WritePpm (const char *Path, const SHARKY_FB *Fb)
{
  FILE *Fp = fopen (Path, "wb");
  assert (Fp != NULL);
  fprintf (Fp, "P6\n%u %u\n255\n", Fb->Width, Fb->Height);
  uint8_t *RowRgb = (uint8_t *)malloc ((size_t)Fb->Width * 3u);
  assert (RowRgb != NULL);
  for (uint32_t y = 0u; y < Fb->Height; y++) {
    const uint32_t *Src = Fb->Pixels + (size_t)y * (size_t)Fb->Stride;
    for (uint32_t x = 0u; x < Fb->Width; x++) {
      uint8_t r, g, b;
      SharkyUnpackPixel (Fb->Format, Src[x], &r, &g, &b);
      RowRgb[x * 3u + 0u] = r;
      RowRgb[x * 3u + 1u] = g;
      RowRgb[x * 3u + 2u] = b;
    }
    size_t Written = fwrite (RowRgb, 1u, (size_t)Fb->Width * 3u, Fp);
    assert (Written == (size_t)Fb->Width * 3u);
  }
  free (RowRgb);
  fclose (Fp);
}

static void
TestRenderResolution (uint32_t Width, uint32_t Height, uint32_t ExtraStride)
{
  uint32_t Stride = Width + ExtraStride;
  size_t   Count  = (size_t)Height * (size_t)Stride;
  uint32_t *BufBgr = (uint32_t *)calloc (Count, sizeof (uint32_t));
  uint32_t *BufRgb = (uint32_t *)calloc (Count, sizeof (uint32_t));
  assert (BufBgr != NULL && BufRgb != NULL);

  SHARKY_FB FbBgr = { BufBgr, Width, Height, Stride, SharkyPixelBgrx };
  SHARKY_FB FbRgb = { BufRgb, Width, Height, Stride, SharkyPixelRgbx };

  SHARKY_MENU_LAYOUT LayoutBgr, LayoutRgb;
  SharkyMenuRenderFull (&FbBgr, 0u, 800u, &LayoutBgr);
  SharkyMenuRenderFull (&FbRgb, 0u, 800u, &LayoutRgb);

  /* Verify layout invariants */
  assert (LayoutBgr.TitleRect.X >= 0 && LayoutBgr.TitleRect.X + LayoutBgr.TitleRect.W <= (int32_t)Width);
  assert (LayoutBgr.CardRect[0].X >= 0 && LayoutBgr.CardRect[0].X + LayoutBgr.CardRect[0].W <= (int32_t)Width);
  assert (LayoutBgr.CardRect[1].Y + LayoutBgr.CardRect[1].H <= (int32_t)Height);
  assert (LayoutBgr.CardRect[0].Y + LayoutBgr.CardRect[0].H < LayoutBgr.CardRect[1].Y);

  /* Verify BGRX and RGBX produce identical unpacked RGB values at every single pixel */
  uint32_t NonCanvasCount = 0u;
  for (uint32_t y = 0u; y < Height; y++) {
    for (uint32_t x = 0u; x < Width; x++) {
      uint8_t r0, g0, b0, r1, g1, b1;
      SharkyUnpackPixel (SharkyPixelBgrx, BufBgr[(size_t)y * Stride + x], &r0, &g0, &b0);
      SharkyUnpackPixel (SharkyPixelRgbx, BufRgb[(size_t)y * Stride + x], &r1, &g1, &b1);
      assert (r0 == r1 && g0 == g1 && b0 == b1);
      if (r0 != 0x0Bu || g0 != 0x0Du || b0 != 0x12u) {
        NonCanvasCount++;
      }
    }
  }
  assert (NonCanvasCount > 1000u);

  /* Verify corners are solid matte obsidian canvas (#0B0D12) */
  uint32_t ExpectedCanvasBgr = SharkyPackHex (SharkyPixelBgrx, SHARKY_COL_CANVAS);
  assert (BufBgr[0] == ExpectedCanvasBgr);
  assert (BufBgr[Width - 1u] == ExpectedCanvasBgr);
  assert (BufBgr[(size_t)(Height - 1u) * Stride] == ExpectedCanvasBgr);
  assert (BufBgr[(size_t)(Height - 1u) * Stride + (Width - 1u)] == ExpectedCanvasBgr);

  /* Verify dirty-rect card update (sel 0 -> sel 1, hairline off) matches full re-render bit-for-bit! */
  SharkyMenuRenderCards (&FbBgr, &LayoutBgr, 1u, 0u);
  uint32_t *BufRef = (uint32_t *)calloc (Count, sizeof (uint32_t));
  assert (BufRef != NULL);
  SHARKY_FB FbRef = { BufRef, Width, Height, Stride, SharkyPixelBgrx };
  SharkyMenuRenderFull (&FbRef, 1u, 0u, NULL);
  for (uint32_t y = 0u; y < Height; y++) {
    for (uint32_t x = 0u; x < Width; x++) {
      assert (BufBgr[(size_t)y * Stride + x] == BufRef[(size_t)y * Stride + x]);
    }
  }
  free (BufRef);

  /* Verify SharkyMenuClearFramebuffer zeroes 100% of Stride * Height pixels */
  SharkyMenuClearFramebuffer (&FbBgr);
  for (size_t i = 0u; i < Count; i++) {
    assert (BufBgr[i] == 0x00000000u);
  }

  free (BufBgr);
  free (BufRgb);
  printf ("[PASS] Render + BGRA/RGBX + dirty-rect + clear (%ux%u stride=%u)\n", Width, Height, Stride);
}

/* ---------- Synthetic 4K-sector UFS LUN GPT test helpers ---------- */
#define TEST_DISK_SECTORS 64u

typedef struct {
  uint8_t Sectors[TEST_DISK_SECTORS][SHARKY_GPT_SECTOR_SIZE];
} SYNTH_LUN;

static void
SetGptEntry (
  uint8_t    *Entries,
  uint32_t    Idx,
  const char *Name,
  uint64_t    StartLba,
  uint64_t    EndLba,
  uint64_t    Attr
  )
{
  uint8_t *E = Entries + (size_t)Idx * SHARKY_GPT_ENTRY_SIZE;
  memset (E, 0, SHARKY_GPT_ENTRY_SIZE);
  /* Non-zero TypeGUID + UniqueGUID */
  E[0] = 0xAAu;
  E[1] = (uint8_t)(Idx + 1u);
  E[16] = 0x55u;
  E[17] = (uint8_t)(Idx + 1u);
  SharkyWriteLe64 (E + 32u, StartLba);
  SharkyWriteLe64 (E + 40u, EndLba);
  SharkyWriteLe64 (E + 48u, Attr);
  for (uint32_t i = 0u; i < 36u && Name[i] != '\0'; i++) {
    E[56u + i * 2u]      = (uint8_t)Name[i];
    E[56u + i * 2u + 1u] = 0u;
  }
}

static void
BuildSynthGpt (SYNTH_LUN *Lun, const uint8_t *Entries, uint32_t Npe)
{
  uint32_t EntryBlocks = ((Npe * SHARKY_GPT_ENTRY_SIZE) + (SHARKY_GPT_SECTOR_SIZE - 1u)) / SHARKY_GPT_SECTOR_SIZE;
  uint64_t AltLba   = TEST_DISK_SECTORS - 1u;
  uint64_t BakPelba = AltLba - EntryBlocks;

  memcpy (Lun->Sectors[2], Entries, (size_t)EntryBlocks * SHARKY_GPT_SECTOR_SIZE);
  memcpy (Lun->Sectors[BakPelba], Entries, (size_t)EntryBlocks * SHARKY_GPT_SECTOR_SIZE);

  uint32_t Pecrc = SharkyCrc32 (Entries, (size_t)Npe * SHARKY_GPT_ENTRY_SIZE);

  /* Primary GPT Header at LBA 1 */
  uint8_t *P = Lun->Sectors[1];
  memset (P, 0, SHARKY_GPT_SECTOR_SIZE);
  memcpy (P, "EFI PART", 8u);
  SharkyWriteLe32 (P + 8u,  0x00010000u);
  SharkyWriteLe32 (P + 12u, 92u);
  SharkyWriteLe64 (P + 24u, 1ULL);
  SharkyWriteLe64 (P + 32u, AltLba);
  SharkyWriteLe64 (P + 40u, 2ULL + EntryBlocks);
  SharkyWriteLe64 (P + 48u, BakPelba - 1ULL);
  SharkyWriteLe64 (P + 72u, 2ULL);
  SharkyWriteLe32 (P + 80u, Npe);
  SharkyWriteLe32 (P + 84u, SHARKY_GPT_ENTRY_SIZE);
  SharkyWriteLe32 (P + 88u, Pecrc);
  SharkyWriteLe32 (P + 16u, SharkyCrc32 (P, 92u));

  /* Backup GPT Header at AltLba */
  uint8_t *B = Lun->Sectors[AltLba];
  memset (B, 0, SHARKY_GPT_SECTOR_SIZE);
  memcpy (B, "EFI PART", 8u);
  SharkyWriteLe32 (B + 8u,  0x00010000u);
  SharkyWriteLe32 (B + 12u, 92u);
  SharkyWriteLe64 (B + 24u, AltLba);
  SharkyWriteLe64 (B + 32u, 1ULL);
  SharkyWriteLe64 (B + 40u, 2ULL + EntryBlocks);
  SharkyWriteLe64 (B + 48u, BakPelba - 1ULL);
  SharkyWriteLe64 (B + 72u, BakPelba);
  SharkyWriteLe32 (B + 80u, Npe);
  SharkyWriteLe32 (B + 84u, SHARKY_GPT_ENTRY_SIZE);
  SharkyWriteLe32 (B + 88u, Pecrc);
  SharkyWriteLe32 (B + 16u, SharkyCrc32 (B, 92u));
}

static void
WriteAndroidV4Header (uint8_t *Sector, uint32_t KernelSize, uint32_t RamdiskSize)
{
  memset (Sector, 0, SHARKY_GPT_SECTOR_SIZE);
  memcpy (Sector, "ANDROID!", 8u);
  SharkyWriteLe32 (Sector + 8u,  KernelSize);
  SharkyWriteLe32 (Sector + 12u, RamdiskSize);
  SharkyWriteLe32 (Sector + 20u, 1584u);
  SharkyWriteLe32 (Sector + 40u, 4u);
}

static void
TestSlotSwitching (void)
{
  /* 1. Standard IEEE CRC32 check vector */
  const uint8_t Vec[9] = { '1','2','3','4','5','6','7','8','9' };
  assert (SharkyCrc32 (Vec, 9u) == 0xCBF43926u);

  /* 2. Build synthetic LUN 0 (non-slotted) and LUN 4 (A/B slotted) */
  SYNTH_LUN Lun0, Lun4;
  memset (&Lun0, 0, sizeof (Lun0));
  memset (&Lun4, 0, sizeof (Lun4));

  uint8_t E0[4 * SHARKY_GPT_SECTOR_SIZE];
  uint8_t E4[4 * SHARKY_GPT_SECTOR_SIZE];
  memset (E0, 0, sizeof (E0));
  memset (E4, 0, sizeof (E4));

  const uint32_t Npe = 64u; /* 64 * 128 = 8192B = 2 sectors */
  SetGptEntry (E0, 0u, "misc",     10u, 11u, 0x0000000000000001ULL);
  SetGptEntry (E0, 1u, "userdata", 12u, 20u, 0x0000000000000000ULL);
  SetGptEntry (E0, 2u, "WINESP",   21u, 25u, 0x0000000000000000ULL);
  SetGptEntry (E0, 3u, "WIN11",    26u, 50u, 0x0000000000000000ULL);
  BuildSynthGpt (&Lun0, E0, Npe);

  /* Scenario A: slot A active (UEFI-sheng), slot B inactive (Stock HyperOS) */
  uint64_t LowBits = 0x0000123400000001ULL; /* Verify non-A/B attribute bits are preserved */
  SetGptEntry (E4, 0u, "boot_a",        16u, 19u, SHARKY_GPT_ATTR_TARGET_SLOT | LowBits);
  SetGptEntry (E4, 1u, "boot_b",        20u, 23u, SHARKY_GPT_ATTR_OLD_SLOT | LowBits);
  SetGptEntry (E4, 2u, "init_boot_a",   24u, 25u, SHARKY_GPT_ATTR_TARGET_SLOT);
  SetGptEntry (E4, 3u, "init_boot_b",   26u, 27u, SHARKY_GPT_ATTR_OLD_SLOT);
  SetGptEntry (E4, 4u, "vendor_boot_a", 28u, 29u, SHARKY_GPT_ATTR_TARGET_SLOT);
  SetGptEntry (E4, 5u, "vendor_boot_b", 30u, 31u, SHARKY_GPT_ATTR_OLD_SLOT);
  SetGptEntry (E4, 6u, "abl_a",         32u, 33u, SHARKY_GPT_ATTR_TARGET_SLOT);
  SetGptEntry (E4, 7u, "abl_b",         34u, 35u, SHARKY_GPT_ATTR_OLD_SLOT);
  SetGptEntry (E4, 8u, "persist",       36u, 39u, 0x00AA000000000005ULL);
  BuildSynthGpt (&Lun4, E4, Npe);

  /* boot_a = UEFI-sheng (~1.7 MiB kernel, 0 ramdisk), boot_b = Stock HyperOS (48 MiB kernel, 0 ramdisk) */
  WriteAndroidV4Header (Lun4.Sectors[16], 1750000u, 0u);
  WriteAndroidV4Header (Lun4.Sectors[20], 48u * 1024u * 1024u, 0u);

  /* Validate initial GPTs */
  uint32_t Hsz = 0, OutNpe = 0;
  uint64_t AltLba = 0, Pelba = 0, BakPelba = 0;
  assert (SharkyValidateGptPrimary (Lun4.Sectors[1], Lun4.Sectors[2], &Hsz, &OutNpe, &AltLba, &Pelba));
  assert (OutNpe == Npe && AltLba == TEST_DISK_SECTORS - 1u && Pelba == 2ULL);
  assert (SharkyValidateGptBackup (Lun4.Sectors[AltLba], AltLba, Pelba, 2ULL, Npe, &BakPelba));
  assert (BakPelba == AltLba - 2ULL);

  SHARKY_GPT_BOOT_INFO BootA, BootB;
  assert (SharkyFindBootAbEntries (Lun4.Sectors[2], Npe, &BootA, &BootB));
  assert (BootA.StartLba == 16ULL && BootB.StartLba == 20ULL);

  SHARKY_SLOT Active = SharkyDetectActiveSlot (BootA.Attributes, BootB.Attributes);
  assert (Active == SharkySlotA);

  SHARKY_BOOTIMG_KIND KindA = SharkyClassifyBootHeader (Lun4.Sectors[BootA.StartLba]);
  SHARKY_BOOTIMG_KIND KindB = SharkyClassifyBootHeader (Lun4.Sectors[BootB.StartLba]);
  assert (KindA == SharkyBootImgUefi);
  assert (KindB == SharkyBootImgHyperOs);

  SHARKY_SWITCH_DECISION Dec = SharkyDecideHyperOsSlotSwitch (Active, KindA, KindB);
  assert (Dec == SharkySwitchToSlotB);

  /* Switch LUN 0 -> must report 0 modified entries and leave bytes 100% untouched */
  SYNTH_LUN Lun0Copy = Lun0;
  uint32_t Mod0 = SharkySwitchGptLunSlotInPlace (Lun0.Sectors[1], Lun0.Sectors[2], Npe, Lun0.Sectors[AltLba], SharkySlotB);
  assert (Mod0 == 0u);
  assert (memcmp (&Lun0, &Lun0Copy, sizeof (Lun0)) == 0);

  /* Switch LUN 4 -> must update all 8 _a/_b entries, leave persist untouched, and keep valid Primary + Backup GPTs */
  uint32_t Mod4 = SharkySwitchGptLunSlotInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba], SharkySlotB);
  assert (Mod4 == 8u);
  /* Mirror updated entry array to Backup PELBA as ShengBootHyperOs does */
  memcpy (Lun4.Sectors[BakPelba], Lun4.Sectors[2], 2u * SHARKY_GPT_SECTOR_SIZE);

  /* Verify Primary & Backup GPT CRC32s are 100% valid after switch */
  assert (SharkyValidateGptPrimary (Lun4.Sectors[1], Lun4.Sectors[2], &Hsz, &OutNpe, &AltLba, &Pelba));
  assert (SharkyValidateGptBackup (Lun4.Sectors[AltLba], AltLba, Pelba, 2ULL, Npe, &BakPelba));
  assert (SharkyReadLe32 (Lun4.Sectors[1] + 88u) == SharkyReadLe32 (Lun4.Sectors[AltLba] + 88u));
  assert (SharkyCrc32 (Lun4.Sectors[BakPelba], (size_t)Npe * SHARKY_GPT_ENTRY_SIZE) ==
          SharkyReadLe32 (Lun4.Sectors[AltLba] + 88u));

  /* Verify exact updated attributes on boot_a, boot_b, and untouched persist */
  assert (SharkyFindBootAbEntries (Lun4.Sectors[2], Npe, &BootA, &BootB));
  assert (BootA.Attributes == (SHARKY_GPT_ATTR_OLD_SLOT | LowBits));
  assert (BootB.Attributes == (SHARKY_GPT_ATTR_TARGET_SLOT | LowBits));
  assert (SharkyDetectActiveSlot (BootA.Attributes, BootB.Attributes) == SharkySlotB);
  assert (SharkyReadLe64 (Lun4.Sectors[2] + 8u * SHARKY_GPT_ENTRY_SIZE + 48u) == 0x00AA000000000005ULL);

  /* Scenario B: Active slot is ALREADY Stock HyperOS (`fastboot boot UEFI-sheng.img`) -> GPT untouched! */
  SYNTH_LUN Lun4Before = Lun4;
  SHARKY_SLOT ActiveNow = SharkyDetectActiveSlot (BootA.Attributes, BootB.Attributes);
  assert (ActiveNow == SharkySlotB);
  SHARKY_SWITCH_DECISION DecFastboot = SharkyDecideHyperOsSlotSwitch (ActiveNow, KindA, KindB);
  assert (DecFastboot == SharkySwitchAlreadyHyperOs);
  /* Confirm caller skips modification -> disk untouched */
  assert (memcmp (&Lun4, &Lun4Before, sizeof (Lun4)) == 0);

  /* Scenario C: Reverse (boot_b active = UEFI, boot_a inactive = HyperOS with ramdisk > 0) -> Switch to Slot A */
  WriteAndroidV4Header (Lun4.Sectors[16], 4u * 1024u * 1024u, 2u * 1024u * 1024u); /* ramdisk > 0 -> HyperOS */
  WriteAndroidV4Header (Lun4.Sectors[20], 1900000u, 0u);                            /* <8MB, ramdisk=0 -> UEFI */
  KindA = SharkyClassifyBootHeader (Lun4.Sectors[16]);
  KindB = SharkyClassifyBootHeader (Lun4.Sectors[20]);
  assert (KindA == SharkyBootImgHyperOs && KindB == SharkyBootImgUefi);
  assert (SharkyDecideHyperOsSlotSwitch (SharkySlotB, KindA, KindB) == SharkySwitchToSlotA);
  Mod4 = SharkySwitchGptLunSlotInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba], SharkySlotA);
  assert (Mod4 == 8u);
  memcpy (Lun4.Sectors[BakPelba], Lun4.Sectors[2], 2u * SHARKY_GPT_SECTOR_SIZE);
  assert (SharkyValidateGptPrimary (Lun4.Sectors[1], Lun4.Sectors[2], NULL, NULL, NULL, NULL));
  assert (SharkyValidateGptBackup (Lun4.Sectors[AltLba], AltLba, Pelba, 2ULL, Npe, NULL));
  assert (SharkyFindBootAbEntries (Lun4.Sectors[2], Npe, &BootA, &BootB));
  assert (SharkyDetectActiveSlot (BootA.Attributes, BootB.Attributes) == SharkySlotA);

  printf ("[PASS] A/B GPT slot switcher (UEFI->HyperOS, fastboot-boot no-op, reverse B->A, Primary+Backup CRC32)\n");

  /* Scenario D: Active boot_a retry-count auto-refresh (tries=2, successful=0 -> tries=7, successful=1) */
  uint64_t LowTriesAttr = 0x0017000000000000ULL | LowBits; /* prio=3, active=1, tries=2, successful=0 */
  uint64_t SlotBOrigAttr = 0x007A000000000000ULL | LowBits;
  SetGptEntry (E4, 0u, "boot_a",        16u, 19u, LowTriesAttr);
  SetGptEntry (E4, 1u, "boot_b",        20u, 23u, SlotBOrigAttr);
  SetGptEntry (E4, 2u, "init_boot_a",   24u, 25u, 0x003F000000000000ULL); /* tries=7, ok=0 */
  SetGptEntry (E4, 3u, "init_boot_b",   26u, 27u, SHARKY_GPT_ATTR_OLD_SLOT);
  SetGptEntry (E4, 4u, "vendor_boot_a", 28u, 29u, SHARKY_GPT_ATTR_TARGET_SLOT); /* already clean */
  SetGptEntry (E4, 5u, "vendor_boot_b", 30u, 31u, SHARKY_GPT_ATTR_OLD_SLOT);
  SetGptEntry (E4, 6u, "abl_a",         32u, 33u, SHARKY_GPT_ATTR_TARGET_SLOT);
  SetGptEntry (E4, 7u, "abl_b",         34u, 35u, SHARKY_GPT_ATTR_OLD_SLOT);
  SetGptEntry (E4, 8u, "persist",       36u, 39u, 0x00AA000000000005ULL);
  BuildSynthGpt (&Lun4, E4, Npe);
  WriteAndroidV4Header (Lun4.Sectors[16], 1750000u, 0u);             /* boot_a = UEFI */
  WriteAndroidV4Header (Lun4.Sectors[20], 48u * 1024u * 1024u, 0u);  /* boot_b = HyperOS */

  /* Must NOT refresh if active slot is B or if boot_a is HyperOS */
  assert (SharkyShouldRefreshActiveSlotA (SharkySlotB, LowTriesAttr, SharkyBootImgUefi) == 0u);
  assert (SharkyShouldRefreshActiveSlotA (SharkySlotA, LowTriesAttr, SharkyBootImgHyperOs) == 0u);
  assert (SharkyShouldRefreshActiveSlotA (SharkySlotA, SHARKY_GPT_ATTR_TARGET_SLOT | LowBits, SharkyBootImgUefi) == 0u);
  /* Must refresh when slot A is active, boot_a is UEFI, and tries<7 or ok==0 */
  assert (SharkyShouldRefreshActiveSlotA (SharkySlotA, LowTriesAttr, SharkyBootImgUefi) == 1u);

  Mod4 = SharkyRefreshSlotAGptLunInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba]);
  assert (Mod4 == 2u); /* ONLY boot_a and init_boot_a needed refresh; boot_b untouched! */
  memcpy (Lun4.Sectors[BakPelba], Lun4.Sectors[2], 2u * SHARKY_GPT_SECTOR_SIZE);
  assert (SharkyValidateGptPrimary (Lun4.Sectors[1], Lun4.Sectors[2], NULL, NULL, NULL, NULL));
  assert (SharkyValidateGptBackup (Lun4.Sectors[AltLba], AltLba, Pelba, 2ULL, Npe, NULL));
  assert (SharkyFindBootAbEntries (Lun4.Sectors[2], Npe, &BootA, &BootB));
  assert (BootA.Attributes == (SHARKY_GPT_ATTR_TARGET_SLOT | LowBits));
  assert (BootB.Attributes == SlotBOrigAttr); /* boot_b 100% untouched */
  /* Steady-state second call -> 0 modified, zero writes */
  assert (SharkyShouldRefreshActiveSlotA (SharkySlotA, BootA.Attributes, SharkyBootImgUefi) == 0u);
  assert (SharkyRefreshSlotAGptLunInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba]) == 0u);
  printf ("[PASS] boot_a retry-count auto-refresh (tries/ok refresh, boot_b untouched, steady-state zero-write)\n");

  /* Scenario E: 1:1 Qualcomm SM8550 LUN4 PartitionTypeGUID swap (77036cd4-... <-> real active GUID)
   * Reproduces exact HyperOS 4.0.2.0 / fastboot set_active b state -> switch back to Slot A -> idempotency -> round-trip B */
  static const uint8_t kInactiveGuid[16] = {
    0xd4, 0x6c, 0x03, 0x77, 0xd5, 0x03, 0xbb, 0x42,
    0x8e, 0xd1, 0x37, 0xe5, 0xa8, 0x8b, 0xaa, 0x34
  };
  static const uint8_t kBootGuid[16] = {
    0x86, 0x7f, 0x11, 0x20, 0x85, 0xe9, 0x57, 0x43,
    0xb9, 0xee, 0x37, 0x4b, 0xc1, 0xd8, 0x48, 0x7d
  };
  static const uint8_t kAblGuid[16] = {
    0xa1, 0x28, 0x69, 0xbd, 0xe0, 0x4c, 0x38, 0xa0,
    0x4f, 0x3a, 0x14, 0x95, 0xe3, 0xed, 0xdf, 0xfb
  };
  static const uint8_t kUefiActGuid[16] = {
    0xcd, 0xfd, 0x0f, 0x40, 0xe0, 0x22, 0xe7, 0x47,
    0x9a, 0x23, 0xf1, 0x6e, 0xd9, 0x38, 0x23, 0x88
  };
  static const uint8_t kUefiInactGuid[16] = {
    0x5b, 0x4b, 0x23, 0x9f, 0xfb, 0x0e, 0x13, 0x43,
    0x8e, 0x4c, 0x0a, 0xf1, 0xf6, 0x05, 0x53, 0x6b
  };
  static const uint8_t kInitBootGuid[16] = {
    0xf7, 0xf3, 0xb0, 0xe5, 0x06, 0x66, 0xda, 0x43,
    0xbc, 0xe1, 0x84, 0xdc, 0x0a, 0x23, 0x9d, 0xdd
  };

  memset (E4, 0, sizeof (E4));
  /* Simulate post-`fastboot set_active b`: *_b has active GUIDs + 0x7F; *_a has 77036cd4-... + inactive attr */
  SetGptEntry (E4, 0u, "uefi_a",      10u, 11u, 0x1000000000000000ULL);
  SetGptEntry (E4, 1u, "abl_a",       12u, 13u, 0x1000000000000000ULL);
  SetGptEntry (E4, 2u, "boot_a",      16u, 19u, 0x003a000000000000ULL);
  SetGptEntry (E4, 3u, "init_boot_a", 20u, 21u, 0x0000000000000000ULL);
  SetGptEntry (E4, 4u, "uefi_b",      22u, 23u, 0x107f000000000000ULL);
  SetGptEntry (E4, 5u, "abl_b",       24u, 25u, 0x107f000000000000ULL);
  SetGptEntry (E4, 6u, "boot_b",      26u, 29u, 0x007f000000000000ULL);
  SetGptEntry (E4, 7u, "init_boot_b", 30u, 31u, 0x007f000000000000ULL);
  memcpy (E4 + 0u * 128u, kUefiInactGuid, 16u);
  memcpy (E4 + 1u * 128u, kInactiveGuid,  16u);
  memcpy (E4 + 2u * 128u, kInactiveGuid,  16u);
  memcpy (E4 + 3u * 128u, kInitBootGuid,  16u);
  memcpy (E4 + 4u * 128u, kUefiActGuid,   16u);
  memcpy (E4 + 5u * 128u, kAblGuid,       16u);
  memcpy (E4 + 6u * 128u, kBootGuid,      16u);
  memcpy (E4 + 7u * 128u, kInitBootGuid,  16u);
  BuildSynthGpt (&Lun4, E4, Npe);

  /* Switch Slot B -> Slot A: ALL real TypeGUIDs must move onto *_a, inactive GUIDs onto *_b! */
  Mod4 = SharkySwitchGptLunSlotInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba], SharkySlotA);
  assert (Mod4 == 8u);
  memcpy (Lun4.Sectors[BakPelba], Lun4.Sectors[2], 2u * SHARKY_GPT_SECTOR_SIZE);
  assert (SharkyValidateGptPrimary (Lun4.Sectors[1], Lun4.Sectors[2], NULL, NULL, NULL, NULL));
  assert (SharkyValidateGptBackup (Lun4.Sectors[AltLba], AltLba, Pelba, 2ULL, Npe, NULL));
  assert (memcmp (Lun4.Sectors[2] + 0u * 128u, kUefiActGuid,   16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 1u * 128u, kAblGuid,       16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 2u * 128u, kBootGuid,      16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 3u * 128u, kInitBootGuid,  16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 4u * 128u, kUefiInactGuid, 16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 5u * 128u, kInactiveGuid,  16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 6u * 128u, kInactiveGuid,  16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 7u * 128u, kInitBootGuid,  16u) == 0);
  assert (SharkyReadLe64 (Lun4.Sectors[2] + 0u * 128u + 48u) == 0x107f000000000000ULL);
  assert (SharkyReadLe64 (Lun4.Sectors[2] + 2u * 128u + 48u) == 0x007f000000000000ULL);
  assert (SharkyReadLe64 (Lun4.Sectors[2] + 6u * 128u + 48u) == 0x007a000000000000ULL);

  /* Idempotency check: calling switch-to-A a second time MUST NOT un-swap TypeGUIDs! */
  Mod4 = SharkySwitchGptLunSlotInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba], SharkySlotA);
  assert (Mod4 == 8u);
  assert (memcmp (Lun4.Sectors[2] + 2u * 128u, kBootGuid,     16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 6u * 128u, kInactiveGuid, 16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 0u * 128u, kUefiActGuid,  16u) == 0);

  /* Round-trip Slot A -> Slot B: TypeGUIDs swap cleanly back to *_b! */
  Mod4 = SharkySwitchGptLunSlotInPlace (Lun4.Sectors[1], Lun4.Sectors[2], Npe, Lun4.Sectors[AltLba], SharkySlotB);
  assert (Mod4 == 8u);
  assert (memcmp (Lun4.Sectors[2] + 0u * 128u, kUefiInactGuid, 16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 1u * 128u, kInactiveGuid,  16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 2u * 128u, kInactiveGuid,  16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 4u * 128u, kUefiActGuid,   16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 5u * 128u, kAblGuid,       16u) == 0);
  assert (memcmp (Lun4.Sectors[2] + 6u * 128u, kBootGuid,      16u) == 0);
  printf ("[PASS] Qualcomm SM8550 77036cd4 PartitionTypeGUID swap + idempotency + B->A->B round-trip\n");
}

static void
TestSingleSlotDualbootAndMultiOs (void)
{
  /* 1. Single-slot Dualboot Boot Image classification (Page 0 v4 header + Page 1 BootShim.Dualboot) */
  uint8_t Page0[SHARKY_GPT_SECTOR_SIZE];
  uint8_t Page1[SHARKY_GPT_SECTOR_SIZE];
  memset (Page0, 0, sizeof (Page0));
  memset (Page1, 0, sizeof (Page1));
  memcpy (Page0, "ANDROID!", 8u);
  SharkyWriteLe32 (Page0 + 8u,  47577600u + 0x00300000u); /* Stock HyperOS kernel + 3 MiB UEFI FD */
  SharkyWriteLe32 (Page0 + 12u, 0u);
  SharkyWriteLe32 (Page0 + 20u, 1584u);
  SharkyWriteLe32 (Page0 + 40u, 4u); /* header_version = 4 */

  /* Plain stock HyperOS kernel page 1 (real sheng boot_b layout: MZ + b + ARMd + PE\0\0) */
  Page1[0] = 0x4Du; Page1[1] = 0x5Au; Page1[2] = 0x40u; Page1[3] = 0xFAu;
  SharkyWriteLe32 (Page1 + 4u, 0x14A1FFFFu);
  memcpy (Page1 + 0x38u, "ARM\x64", 4u);
  memcpy (Page1 + 0x40u, "PE\0\0", 4u);
  assert (SharkyClassifyBootImage (Page0, Page1) == SharkyBootImgHyperOs);

  /* Patched BootShim.Dualboot page 1 ("ARM\x64" at +0x38, "EDK2-MSM" at +0x40) */
  memcpy (Page1 + 0x40u, "EDK2-MSM", 8u);
  memcpy (Page1 + 0x60u, "SHKYDB01", 8u);
  assert (SharkyClassifyBootImage (Page0, Page1) == SharkyBootImgDualboot);

  /* Qualcomm UNCOMPRESSED_IMG wrapper variant (+0x14 shift) */
  uint8_t Page1Unc[SHARKY_GPT_SECTOR_SIZE];
  memset (Page1Unc, 0, sizeof (Page1Unc));
  memcpy (Page1Unc, "UNCOMPRESSED_IMG", 16u);
  memcpy (Page1Unc + 0x14u + 0x38u, "ARM\x64", 4u);
  memcpy (Page1Unc + 0x14u + 0x40u, "EDK2-MSM", 8u);
  assert (SharkyClassifyBootImage (Page0, Page1Unc) == SharkyBootImgDualboot);

  /* Standalone UEFI-only image (<8 MiB, no EDK2-MSM) */
  SharkyWriteLe32 (Page0 + 8u, 787440u);
  memset (Page1, 0, sizeof (Page1));
  assert (SharkyClassifyBootImage (Page0, Page1) == SharkyBootImgUefi);

  /* 2. Decision matrix: Single-slot Dualboot ALWAYS uses warm reboot in SAME slot (ZERO GPT/UFS writes!) */
  assert (SharkyDecideHyperOsSlotSwitch (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgHyperOs) == SharkySwitchWarmDualboot);
  assert (SharkyDecideHyperOsSlotSwitch (SharkySlotB, SharkyBootImgHyperOs, SharkyBootImgDualboot) == SharkySwitchWarmDualboot);
  assert (SharkyDecideHyperOsSlotSwitch (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgUnknown) == SharkySwitchWarmDualboot);
  /* Legacy dual-slot fallback still works seamlessly */
  assert (SharkyDecideHyperOsSlotSwitch (SharkySlotA, SharkyBootImgUefi, SharkyBootImgHyperOs) == SharkySwitchToSlotB);
  assert (SharkyDecideHyperOsSlotSwitch (SharkySlotB, SharkyBootImgHyperOs, SharkyBootImgUefi) == SharkySwitchToSlotA);

  /* Legacy dual-slot -> single-slot auto-migration handoff */
  assert (SharkyShouldAutoMigrateToDualbootSlot (SharkySlotA, SharkyBootImgUefi, SharkyBootImgDualboot) == SharkySlotB);
  assert (SharkyShouldAutoMigrateToDualbootSlot (SharkySlotB, SharkyBootImgDualboot, SharkyBootImgUefi) == SharkySlotA);
  assert (SharkyShouldAutoMigrateToDualbootSlot (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgHyperOs) == SharkySlotNone);
  assert (SharkyShouldAutoMigrateToDualbootSlot (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgDualboot) == SharkySlotNone);
  assert (SharkyShouldAutoMigrateToDualbootSlot (SharkySlotA, SharkyBootImgUefi, SharkyBootImgHyperOs) == SharkySlotNone);

  /* 2b. Triple-boot multi-slot visibility & target-slot decision matrix */
  assert (SharkyShouldShowBothBootSlots (SharkyBootImgDualboot, SharkyBootImgDualboot, 0u, 0u) == 1u);
  assert (SharkyShouldShowBothBootSlots (SharkyBootImgDualboot, SharkyBootImgHyperOs, 0u, 0u) == 0u);
  assert (SharkyShouldShowBothBootSlots (SharkyBootImgDualboot, SharkyBootImgHyperOs, 0u, 1u) == 1u);
  assert (SharkyShouldShowBothBootSlots (SharkyBootImgHyperOs, SharkyBootImgDualboot, 1u, 0u) == 1u);
  assert (SharkyShouldShowBothBootSlots (SharkyBootImgDualboot, SharkyBootImgUefi, 1u, 1u) == 0u);
  assert (SharkyShouldShowBothBootSlots (SharkyBootImgDualboot, SharkyBootImgUnknown, 1u, 1u) == 0u);

  uint32_t Sdam2 = 99u;
  /* Both slots Dualboot: same-slot warm (zero GPT writes), cross-slot switch + SDAM2 one-shot! */
  assert (SharkyDecideTargetSlotBoot (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgDualboot, SharkySlotA, &Sdam2) == SharkySwitchWarmDualboot && Sdam2 == 1u);
  assert (SharkyDecideTargetSlotBoot (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgDualboot, SharkySlotB, &Sdam2) == SharkySwitchToSlotB && Sdam2 == 1u);
  assert (SharkyDecideTargetSlotBoot (SharkySlotB, SharkyBootImgDualboot, SharkyBootImgDualboot, SharkySlotB, &Sdam2) == SharkySwitchWarmDualboot && Sdam2 == 1u);
  assert (SharkyDecideTargetSlotBoot (SharkySlotB, SharkyBootImgDualboot, SharkyBootImgDualboot, SharkySlotA, &Sdam2) == SharkySwitchToSlotA && Sdam2 == 1u);
  /* Mixed Dualboot (A) + plain Linux/HyperOS (B): switch to B without setting SDAM2 */
  assert (SharkyDecideTargetSlotBoot (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgHyperOs, SharkySlotB, &Sdam2) == SharkySwitchToSlotB && Sdam2 == 0u);
  /* Legacy SharkySlotNone fallback matches SharkyDecideHyperOsSlotSwitch 1:1 */
  assert (SharkyDecideTargetSlotBoot (SharkySlotA, SharkyBootImgDualboot, SharkyBootImgHyperOs, SharkySlotNone, &Sdam2) == SharkySwitchWarmDualboot && Sdam2 == 1u);
  assert (SharkyDecideTargetSlotBoot (SharkySlotA, SharkyBootImgUefi, SharkyBootImgHyperOs, SharkySlotNone, &Sdam2) == SharkySwitchToSlotB && Sdam2 == 0u);
  assert (SharkyDecideTargetSlotBoot (SharkySlotB, SharkyBootImgUefi, SharkyBootImgHyperOs, SharkySlotB, &Sdam2) == SharkySwitchAlreadyHyperOs && Sdam2 == 0u);

  /* 3. Active slot tries_remaining refresh guard covers BOTH Dualboot and legacy UEFI */
  assert (SharkyShouldRefreshActiveUefiSlot (SharkySlotA, 0x001F000000000000ULL, SharkyBootImgDualboot) == 1u);
  assert (SharkyShouldRefreshActiveUefiSlot (SharkySlotB, 0x0037000000000000ULL, SharkyBootImgDualboot) == 1u);
  assert (SharkyShouldRefreshActiveUefiSlot (SharkySlotA, SHARKY_GPT_ATTR_TARGET_SLOT, SharkyBootImgDualboot) == 0u);
  assert (SharkyShouldRefreshActiveUefiSlot (SharkySlotA, 0x001F000000000000ULL, SharkyBootImgHyperOs) == 0u);

  /* 4. SPMI Arbiter v7 PMK8550 SDAM0 (Fastboot) & SDAM2 (Single-Slot Dualboot) verification */
  assert (SHARKY_DUALBOOT_SDAM_PPID == BR_SDAM2_PPID);
  assert (SHARKY_DUALBOOT_SDAM_CELL == BR_DUALBOOT_CELL);
  assert (SHARKY_DUALBOOT_SDAM_MAGIC == BR_DUALBOOT_MAGIC);
  {
    uint32_t Core[0x3000 / 4];
    uint32_t Cnfg[0x4000 / 4];
    uint32_t *Obs = (uint32_t *)calloc (0x10000 / 4, sizeof (uint32_t));
    uint32_t *Chn = (uint32_t *)calloc (0x240000 / 4, sizeof (uint32_t));
    assert (Obs != NULL && Chn != NULL);
    memset (Core, 0, sizeof (Core));
    memset (Cnfg, 0, sizeof (Cnfg));
    Core[0] = 0x70000001u; /* SM8550 SPMI v7 */
    Core[BR_FEATURES / 4] = 768u;
    Core[(BR_APID_MAP + 4u * 565u) / 4] = (BR_SDAM_PPID << 8) | (1u << 24);
    Cnfg[565] = 0u; /* EE 0 */
    Core[(BR_APID_MAP + 4u * 568u) / 4] = (BR_SDAM2_PPID << 8) | (1u << 24);
    Cnfg[568] = 0u; /* EE 0 */
    struct br_arbiter Arb = { Core, Cnfg, 0 };
    struct br_found F0, F2;
    assert (br_find (&Arb, &F0) == 0 && F0.apid == 565 && F0.owner == 0);
    assert (br_find_ppid (&Arb, BR_SDAM2_PPID, &F2) == 0 && F2.apid == 568 && F2.owner == 0);

    /* Simulate immediate DONE status on observer & write channels for APID 565 & 568 */
    Obs[(BR_OBS_APID_STRIDE * 565u + BR_STATUS) / 4] = BR_STATUS_DONE;
    Obs[(BR_OBS_APID_STRIDE * 565u + BR_RDATA0) / 4] = 0x05u; /* bit0=1, old reason=2 */
    Chn[(BR_CHNL_APID_STRIDE * 565u + BR_STATUS) / 4] = BR_STATUS_DONE;
    uint8_t Before = 0, After = 0;
    assert (br_set_bootloader (Obs, Chn, &Arb, 565, &Before, &After) == 0);
    assert (Before == 0x05u && After == 0x05u);
    assert (Chn[(BR_CHNL_APID_STRIDE * 565u + BR_WDATA0) / 4] == 0x05u);

    Obs[(BR_OBS_APID_STRIDE * 568u + BR_STATUS) / 4] = BR_STATUS_DONE;
    Obs[(BR_OBS_APID_STRIDE * 568u + BR_RDATA0) / 4] = BR_DUALBOOT_MAGIC;
    Chn[(BR_CHNL_APID_STRIDE * 568u + BR_STATUS) / 4] = BR_STATUS_DONE;
    uint32_t AfterMagic = 0;
    assert (br_set_dualboot_magic (Obs, Chn, &Arb, 568, BR_DUALBOOT_MAGIC, &AfterMagic) == 0);
    assert (AfterMagic == BR_DUALBOOT_MAGIC);
    assert (Chn[(BR_CHNL_APID_STRIDE * 568u + BR_WDATA0) / 4] == BR_DUALBOOT_MAGIC);
    assert (Chn[(BR_CHNL_APID_STRIDE * 568u + BR_CMD) / 4] == 0x00000703u);
    assert (Obs[(BR_OBS_APID_STRIDE * 568u + BR_CMD) / 4] == 0x08000703u);
    free (Obs);
    free (Chn);
  }

  /* 5. Dynamic BootConfig / BCD / BLS / Android os_version / Vendor label parsers */
  SHARKY_BOOT_CFG Cfg;
  SharkyInitBootCfg (&Cfg);
  const char *SampleCfg =
    "# Sharky Boot Menu config\n"
    "timeout = 8\n"
    "default = Arch\n"
    "windows_label = Windows 11 Pro\n"
    "android_label = HyperOS 3\n"
    "slot_a_label = PixelOS 17\n"
    "slot_b_label = Debian\n"
    "entry = Fedora Workstation | /EFI/fedora/grubaa64.efi\n";
  SharkyParseBootCfg (SampleCfg, strlen (SampleCfg), &Cfg);
  assert (Cfg.HasTimeout == 1u && Cfg.TimeoutSec == 8u);
  assert (strcmp (Cfg.DefaultMatch, "Arch") == 0);
  assert (strcmp (Cfg.WindowsLabel, "Windows 11 Pro") == 0);
  assert (strcmp (Cfg.AndroidLabel, "HyperOS 3") == 0);
  assert (strcmp (Cfg.SlotALabel, "PixelOS 17") == 0);
  assert (strcmp (Cfg.SlotBLabel, "Debian") == 0);
  assert (Cfg.CustomCount == 1u);
  assert (strcmp (Cfg.Custom[0].Label, "Fedora Workstation") == 0);
  assert (strcmp (Cfg.Custom[0].EfiPath, "\\EFI\\fedora\\grubaa64.efi") == 0);

  const char *SampleBls = "title   Arch Linux (6.12 LTS)\nefi     /EFI/Linux/arch-linux.efi\n";
  char BlsTitle[SHARKY_CFG_LABEL_CAP], BlsEfi[SHARKY_CFG_PATH_CAP];
  SharkyParseBlsEntryConf (SampleBls, strlen (SampleBls), BlsTitle, sizeof (BlsTitle), BlsEfi, sizeof (BlsEfi));
  assert (strcmp (BlsTitle, "Arch Linux (6.12 LTS)") == 0);
  assert (strcmp (BlsEfi, "\\EFI\\Linux\\arch-linux.efi") == 0);

  /* Synthetic Windows BCD regf hive containing both "Windows Boot Manager" (ignored) and "Windows 11" */
  uint8_t SynthBcd[8192];
  memset (SynthBcd, 0, sizeof (SynthBcd));
  memcpy (SynthBcd, "regf", 4u);
  const char *MgrStr = "Windows Boot Manager";
  const char *Win11Str = "Windows 11";
  for (size_t k = 0; k <= strlen (MgrStr); k++) { SynthBcd[4100 + k * 2] = (uint8_t)MgrStr[k]; }
  for (size_t k = 0; k <= strlen (Win11Str); k++) { SynthBcd[4300 + k * 2] = (uint8_t)Win11Str[k]; }
  char BcdLbl[SHARKY_CFG_LABEL_CAP];
  assert (SharkyExtractBcdWindowsLabel (SynthBcd, sizeof (SynthBcd), BcdLbl, sizeof (BcdLbl)) == 1u);
  assert (strcmp (BcdLbl, "Windows 11") == 0);

  char AndLbl[SHARKY_CFG_LABEL_CAP];
  assert (SharkyFormatAndroidOsVersion (0u, AndLbl, sizeof (AndLbl)) == 0u);
  assert (SharkyFormatAndroidOsVersion ((14u << 25), AndLbl, sizeof (AndLbl)) == 1u);
  assert (strcmp (AndLbl, "Android 14") == 0);
  assert (SharkyFormatAndroidOsVersion ((13u << 25) | (1u << 18), AndLbl, sizeof (AndLbl)) == 1u);
  assert (strcmp (AndLbl, "Android 13.1") == 0);

  char VendLbl[SHARKY_CFG_LABEL_CAP];
  SharkyFormatVendorLabel ("ubuntu", VendLbl, sizeof (VendLbl));
  assert (strcmp (VendLbl, "Ubuntu") == 0);
  SharkyFormatVendorLabel ("arch", VendLbl, sizeof (VendLbl));
  assert (strcmp (VendLbl, "Arch Linux") == 0);
  SharkyFormatVendorLabel ("cachy_os", VendLbl, sizeof (VendLbl));
  assert (strcmp (VendLbl, "Cachy Os") == 0);

  /* 6. Multi-OS dynamic Inter ASCII menu rendering (3, 4, and 6 items incl. truncation + dirty-rect parity) */
  static const char *const Labels3[3] = { "Windows 11", "HyperOS", "Fastboot" };
  static const char *const Labels4[4] = { "Windows 11", "Arch Linux", "HyperOS", "Fastboot" };
  static const char *const Labels6[6] = {
    "Windows 11",
    "Ubuntu 24.04 LTS (ARM64 Kernel 6.12)",
    "Fedora Workstation",
    "Arch Linux",
    "HyperOS",
    "Fastboot"
  };
  const uint32_t TestDims[3][2] = { { 3048u, 2032u }, { 2032u, 3048u }, { 800u, 600u } };
  for (uint32_t d = 0u; d < 3u; d++) {
    uint32_t W = TestDims[d][0], H = TestDims[d][1];
    uint32_t *Buf = (uint32_t *)calloc ((size_t)W * (size_t)H, sizeof (uint32_t));
    uint32_t *Ref = (uint32_t *)calloc ((size_t)W * (size_t)H, sizeof (uint32_t));
    assert (Buf != NULL && Ref != NULL);
    SHARKY_FB Fb = { Buf, W, H, W, SharkyPixelBgrx };
    SHARKY_FB FbRef = { Ref, W, H, W, SharkyPixelBgrx };
    SHARKY_MENU_LAYOUT L3, L4, L6;

    SharkyMenuRenderDynamic (&Fb, 3u, Labels3, 0u, 500u, &L3);
    assert (L3.ItemCount == 3u);
    assert (L3.CardRect[0].Y + L3.CardRect[0].H < L3.CardRect[1].Y);
    assert (L3.CardRect[1].Y + L3.CardRect[1].H < L3.CardRect[2].Y);
    assert (L3.CardRect[2].Y + L3.CardRect[2].H <= (int32_t)H);
    SharkyMenuRenderCards (&Fb, &L3, 2u, 0u);
    SharkyMenuRenderDynamic (&FbRef, 3u, Labels3, 2u, 0u, NULL);
    assert (memcmp (Buf, Ref, (size_t)W * (size_t)H * sizeof (uint32_t)) == 0);

    SharkyMenuRenderDynamic (&Fb, 4u, Labels4, 0u, 1000u, &L4);
    assert (L4.ItemCount == 4u);
    for (uint32_t i = 0u; i < 3u; i++) {
      assert (L4.CardRect[i].Y + L4.CardRect[i].H < L4.CardRect[i + 1u].Y);
    }
    assert (L4.CardRect[3].Y + L4.CardRect[3].H <= (int32_t)H);
    SharkyMenuRenderCards (&Fb, &L4, 3u, 0u);
    SharkyMenuRenderDynamic (&FbRef, 4u, Labels4, 3u, 0u, NULL);
    assert (memcmp (Buf, Ref, (size_t)W * (size_t)H * sizeof (uint32_t)) == 0);

    SharkyMenuRenderDynamic (&Fb, 6u, Labels6, 1u, 600u, &L6);
    assert (L6.ItemCount == 6u);
    for (uint32_t i = 0u; i < 5u; i++) {
      assert (L6.CardRect[i].Y + L6.CardRect[i].H < L6.CardRect[i + 1u].Y);
    }
    assert (L6.CardRect[5].Y + L6.CardRect[5].H <= (int32_t)H);
    SharkyMenuRenderCards (&Fb, &L6, 4u, 0u);
    SharkyMenuRenderDynamic (&FbRef, 6u, Labels6, 4u, 0u, NULL);
    assert (memcmp (Buf, Ref, (size_t)W * (size_t)H * sizeof (uint32_t)) == 0);

    free (Buf);
    free (Ref);
  }
  printf ("[PASS] Dual-bank Hamming cookies + BootConfig/BCD/BLS parsers + dynamic Inter 3/4/6-item menu\n");
}

int
main (int argc, char **argv)
{
  const char *OutDir = (argc >= 2) ? argv[1] : ".";

  /* 1. Multi-resolution + BGRA/RGBX + dirty-rect + full clear checks */
  TestRenderResolution (3048u, 2032u, 0u);
  TestRenderResolution (3048u, 2032u, 24u);
  TestRenderResolution (2032u, 3048u, 0u);
  TestRenderResolution (1920u, 1080u, 16u);

  /* 2. Synthetic LUN 0 + LUN 4 A/B GPT slot-switch verification */
  TestSlotSwitching ();

  /* 3. Single-slot Dualboot & Multi-OS menu verification */
  TestSingleSlotDualbootAndMultiOs ();

  /* 3. Render 3048x2032 reference PPMs for visual inspection & PNG export */
  const uint32_t W = 3048u, H = 2032u;
  uint32_t *Pixels = (uint32_t *)calloc ((size_t)W * (size_t)H, sizeof (uint32_t));
  assert (Pixels != NULL);
  SHARKY_FB Fb = { Pixels, W, H, W, SharkyPixelBgrx };

  char PathBuf[1024];

  /* sel0: Dynamic 4-item Inter menu (Windows 11 selected, ~72% countdown hairline) */
  static const char *const PreviewLabels[4] = { "Windows 11", "Arch Linux", "HyperOS", "Fastboot" };
  SharkyMenuRenderDynamic (&Fb, 4u, PreviewLabels, 0u, 720u, NULL);
  snprintf (PathBuf, sizeof (PathBuf), "%s/sharky_menu_sel0.ppm", OutDir);
  WritePpm (PathBuf, &Fb);

  /* sel1: HyperOS selected (after keypress, countdown cancelled -> no hairline) */
  SharkyMenuRenderFull (&Fb, 1u, 0u, NULL);
  snprintf (PathBuf, sizeof (PathBuf), "%s/sharky_menu_sel1.ppm", OutDir);
  WritePpm (PathBuf, &Fb);

  /* cleared: post-clear 100% pure black (0x00000000) */
  SharkyMenuClearFramebuffer (&Fb);
  for (size_t i = 0u; i < (size_t)W * (size_t)H; i++) {
    assert (Pixels[i] == 0x00000000u);
  }
  snprintf (PathBuf, sizeof (PathBuf), "%s/sharky_menu_cleared.ppm", OutDir);
  WritePpm (PathBuf, &Fb);

  free (Pixels);
  printf ("[PASS] Rendered 3048x2032 PPMs to %s\n", OutDir);

  /* Verify SharkyMenuUpdateHairline() matches full card render byte-for-byte across
   * countdown progress values while modifying ZERO pixels outside its tiny dirty rect. */
  {
    const uint32_t TW = 1524u, TH = 1016u;
    size_t N = (size_t)TW * (size_t)TH;
    uint32_t *Inc = (uint32_t *)calloc (N, sizeof (uint32_t));
    uint32_t *Ref = (uint32_t *)calloc (N, sizeof (uint32_t));
    uint32_t *Pre = (uint32_t *)calloc (N, sizeof (uint32_t));
    assert (Inc != NULL && Ref != NULL && Pre != NULL);
    SHARKY_FB FbInc = { Inc, TW, TH, TW, SharkyPixelBgrx };
    SHARKY_FB FbRef = { Ref, TW, TH, TW, SharkyPixelBgrx };
    SHARKY_MENU_LAYOUT L;
    SharkyMenuRenderFull (&FbInc, 0u, 1000u, &L);
    static const uint32_t Progs[4] = { 750u, 500u, 120u, 0u };
    for (size_t pi = 0u; pi < 4u; pi++) {
      memcpy (Pre, Inc, N * sizeof (uint32_t));
      SHARKY_RECT Dirty;
      SharkyMenuUpdateHairline (&FbInc, &L, 0u, Progs[pi], &Dirty);
      assert (Dirty.W > 0 && Dirty.H > 0 && Dirty.H <= 16);
      SharkyMenuRenderFull (&FbRef, 0u, Progs[pi], NULL);
      for (uint32_t y = 0u; y < TH; y++) {
        for (uint32_t x = 0u; x < TW; x++) {
          size_t idx = (size_t)y * TW + x;
          assert (Inc[idx] == Ref[idx]);
          int inside = ((int32_t)x >= Dirty.X && (int32_t)x < Dirty.X + Dirty.W &&
                        (int32_t)y >= Dirty.Y && (int32_t)y < Dirty.Y + Dirty.H);
          if (!inside) {
            assert (Inc[idx] == Pre[idx]);
          }
        }
      }
    }
    free (Inc);
    free (Ref);
    free (Pre);
    printf ("[PASS] SharkyMenuUpdateHairline() pixel-exact & zero out-of-rect writes\n");
  }

  /* Verify HarmonyOS 7 config keys (harmonyos_label=, once=) and classic 6-card layout */
  {
    SHARKY_BOOT_CFG Cfg;
    SharkyInitBootCfg (&Cfg);
    const char *CfgTxt =
      "timeout = 5\n"
      "default = Windows 11\n"
      "windows_label = Windows 11\n"
      "macos_label = macOS 27.3\n"
      "harmonyos_label = HarmonyOS 7\n"
      "slot_a_label = PixelOS 17\n"
      "slot_b_label = Debian 14\n"
      "fastboot_label = Fastboot\n"
      "once = harmonyos\n";
    SharkyParseBootCfg (CfgTxt, strlen (CfgTxt), &Cfg);
    assert (strcmp (Cfg.HarmonyOsLabel, "HarmonyOS 7") == 0);
    assert (strcmp (Cfg.OnceMatch, "harmonyos") == 0);

    static const char *const SixLabels[6] = {
      "Windows 11", "macOS 27.3", "HarmonyOS 7", "PixelOS 17", "Debian 14", "Fastboot"
    };
    const uint32_t W6 = 1524u, H6 = 1016u;
    uint32_t *Buf6 = (uint32_t *)calloc ((size_t)W6 * (size_t)H6, sizeof (uint32_t));
    assert (Buf6 != NULL);
    SHARKY_FB Fb6 = { Buf6, W6, H6, W6, SharkyPixelBgrx };
    SHARKY_MENU_LAYOUT L6;
    SharkyMenuRenderDynamic (&Fb6, 6u, SixLabels, 2u, 600u, &L6);
    assert (L6.ItemCount == 6u);
    assert (L6.CardRect[0].Y > L6.TitleRect.Y + L6.TitleRect.H);
    assert (L6.CardRect[5].Y + L6.CardRect[5].H <= (int32_t)H6);
    for (uint32_t i = 0u; i < 5u; i++) {
      assert (L6.CardRect[i].Y + L6.CardRect[i].H < L6.CardRect[i + 1u].Y);
    }
    free (Buf6);
    printf ("[PASS] Classic 6-card layout + harmonyos_label/once= config parsing\n");
  }
  return 0;
}
