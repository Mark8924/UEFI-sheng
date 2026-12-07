#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/ScsiPassThruExt.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/UfsDeviceConfig.h>
#include <Protocol/UfsHostController.h>
#include "ShengBootGuard.h"
#define SHARKY_UEFI_TYPES 1
#include "SharkyBootMenu.h"
#include "SharkySlotCore.h"

/* Write standard Android Bootloader Control Block (BCB) to LUN 0 misc (LBA 1024).
 * Works safely on HyperOS 1, 2, and 3 without touching PMIC SDAM (which triggers
 * 9008 EDL on HyperOS 3 if written with 0x04). */
STATIC EFI_STATUS
ShengWriteMiscBcb (IN CONST CHAR8 *Command)
{
  EFI_STATUS  Status;
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status) || Handles == NULL) {
    return Status;
  }

  EFI_STATUS WriteStatus = EFI_NOT_FOUND;
  for (UINTN I = 0; I < HandleCount; I++) {
    EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
        BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent) {
      continue;
    }
    /* LUN 0 whole-disk handle: raw disk (not logical partition), 4096B blocks, >40 GiB */
    if (!BlkIo->Media->LogicalPartition &&
        BlkIo->Media->BlockSize == 4096 &&
        BlkIo->Media->LastBlock > 10000000ULL) {
      UINT8 *Buf = AllocateZeroPool (4096);
      if (Buf != NULL) {
        UINTN CmdLen = AsciiStrLen (Command);
        if (CmdLen > 31) CmdLen = 31;
        CopyMem (Buf, Command, CmdLen);
        WriteStatus = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, 1024ULL, 4096, Buf);
        if (!EFI_ERROR (WriteStatus)) {
          BlkIo->FlushBlocks (BlkIo);
        }
        FreePool (Buf);
      }
      break;
    }
  }
  FreePool (Handles);
  return WriteStatus;
}

STATIC VOID
ShengBcbReboot (IN CONST CHAR8 *Command)
{
  (VOID)ShengWriteMiscBcb (Command);
  ShengWatchdogCall (0x84000009ULL, 0, 0); /* PSCI SYSTEM_RESET */
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
}

/* Single-slot multi-OS warm reboot into stock HyperOS kernel in the SAME active slot:
 *   1. Write 256-bit magic signature to SHARKY_DUALBOOT_MAGIC_ADDR (0x9FE000000, valid
 *      Bank 1 SDRAM on ALL 8/12/16/24 GB sheng SKUs, untouched by XBL/TZ/HYP/ABL).
 *   2. Flush & invalidate CPU D-cache to PoC so BootShim.Dualboot.S reads it cleanly
 *      with MMU off after warm reset.
 *   3. Clear Android misc BCB ("") so ABL boots normal boot_<slot>.
 *   4. Issue PSCI SYSTEM_RESET2 (0xC4000012, reset_type=0 = SYSTEM_WARM_RESET) so LPDDR5X
 *      stays in self-refresh across reset; fallback to EfiResetWarm / PSCI SYSTEM_RESET. */
STATIC VOID
ShengWarmRebootToHyperOs (VOID)
{
  volatile UINT64 *Mailbox = (volatile UINT64 *)(UINTN)SHARKY_DUALBOOT_MAGIC_ADDR;
  Mailbox[0] = SHARKY_DUALBOOT_MAGIC0;
  Mailbox[1] = SHARKY_DUALBOOT_MAGIC1;
  Mailbox[2] = SHARKY_DUALBOOT_MAGIC2;
  Mailbox[3] = SHARKY_DUALBOOT_MAGIC3;
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)SHARKY_DUALBOOT_MAGIC_ADDR, 64U);
  MemoryFence ();

  (VOID)ShengWriteMiscBcb ("");
  DEBUG ((DEBUG_ERROR, "[HYPEROS] Single-slot Dualboot: magic written @ 0x%llx -> PSCI SYSTEM_RESET2 warm reset\n",
          SHARKY_DUALBOOT_MAGIC_ADDR));

  /* PSCI 1.1 SYSTEM_RESET2_AARCH64 (0xC4000012), reset_type=0 (SYSTEM_WARM_RESET) */
  ShengWatchdogCall (0xC4000012ULL, 0, 0);
  gRT->ResetSystem (EfiResetWarm, EFI_SUCCESS, 0, NULL);
  /* Fallback if platform PSCI lacks SYSTEM_RESET2 */
  ShengWatchdogCall (0x84000009ULL, 0, 0);
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
}

/* Pre-boot safety net for Windows 11 26H2 partmgr.sys pelba bug:
 * Repairs any raw 4K-sector UFS LUN whose Primary GPT Header (LBA 1) has
 * PartitionEntryLBA != 2 while the valid partition array sits at LBA 2. */
STATIC VOID
ShengRepairAllUfsGptHeaders (VOID)
{
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) ||
      Handles == NULL) {
    return;
  }
  UINT8 *Buf = AllocateZeroPool (6U * 4096U);
  if (Buf == NULL) {
    FreePool (Handles);
    return;
  }
  for (UINTN I = 0; I < HandleCount; I++) {
    EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
        BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
        BlkIo->Media->LogicalPartition || BlkIo->Media->BlockSize != 4096 ||
        BlkIo->Media->LastBlock < 32ULL) {
      continue;
    }
    if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 0ULL, 6U * 4096U, Buf))) {
      continue;
    }
    UINT8 *Hdr = Buf + 4096U;
    if (CompareMem (Hdr, "EFI PART", 8) != 0) {
      continue;
    }
    UINT32 Hsz   = *(UINT32 *)(Hdr + 12);
    UINT64 Pelba = *(UINT64 *)(Hdr + 72);
    UINT32 Npe   = *(UINT32 *)(Hdr + 80);
    UINT32 Pesz  = *(UINT32 *)(Hdr + 84);
    UINT32 Pecrc = *(UINT32 *)(Hdr + 88);
    if (Hsz != 92U || Pesz != 128U || Npe == 0U || Npe > 128U || (Npe * Pesz) > 4U * 4096U) {
      continue;
    }
    UINT32 Crc2 = 0;
    if (Pelba != 2ULL && !EFI_ERROR (gBS->CalculateCrc32 (Buf + 2U * 4096U, Npe * Pesz, &Crc2)) && Crc2 == Pecrc) {
      *(UINT64 *)(Hdr + 72) = 2ULL;
      *(UINT32 *)(Hdr + 16) = 0U;
      UINT32 NewHcrc = 0;
      if (!EFI_ERROR (gBS->CalculateCrc32 (Hdr, 92U, &NewHcrc))) {
        *(UINT32 *)(Hdr + 16) = NewHcrc;
        if (!EFI_ERROR (BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, 4096U, Hdr))) {
          BlkIo->FlushBlocks (BlkIo);
          DEBUG ((DEBUG_ERROR, "[GPT-GUARD] UEFI fixed LUN handle[%u] pelba %llu->2 hcrc=0x%08x\n",
                  (UINT32)I, Pelba, NewHcrc));
        }
      }
    }
  }
  FreePool (Buf);
  FreePool (Handles);
}

/* Locate active UEFI Graphics Output Protocol (GOP). */
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL *
ShengLocateGop (VOID)
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
  if (gST != NULL && gST->ConsoleOutHandle != NULL) {
    if (!EFI_ERROR (gBS->HandleProtocol (gST->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop)) &&
        Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL) {
      return Gop;
    }
    Gop = NULL;
  }
  if (!EFI_ERROR (gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop)) &&
      Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL) {
    return Gop;
  }
  return NULL;
}

/* Completely hide/clear the entire display to pure solid black (0x00000000)
 * before booting Windows or rebooting to HyperOS. */
STATIC VOID
ShengClearScreenToBlack (IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
  if (Gop == NULL) {
    Gop = ShengLocateGop ();
  }

  if (Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL) {
    UINT32 Width  = Gop->Mode->Info->HorizontalResolution;
    UINT32 Height = Gop->Mode->Info->VerticalResolution;
    UINT32 Stride = Gop->Mode->Info->PixelsPerScanLine;
    if (Stride < Width) {
      Stride = Width;
    }

    /* 1. Direct framebuffer zero-fill + cache writeback across entire FrameBufferSize */
    if (Gop->Mode->FrameBufferBase != 0 && Gop->Mode->FrameBufferSize > 0 &&
        Gop->Mode->Info->PixelFormat != PixelBltOnly) {
      UINTN ExpectedBytes = (UINTN)Height * (UINTN)Stride * sizeof (UINT32);
      if (Gop->Mode->FrameBufferSize >= ExpectedBytes && ExpectedBytes > 0) {
        SHARKY_FB DirectFb;
        DirectFb.Pixels = (UINT32 *)(UINTN)Gop->Mode->FrameBufferBase;
        DirectFb.Width  = Width;
        DirectFb.Height = Height;
        DirectFb.Stride = Stride;
        DirectFb.Format = SharkyPixelBgrx;
        SharkyMenuClearFramebuffer (&DirectFb);
      } else {
        ZeroMem ((VOID *)(UINTN)Gop->Mode->FrameBufferBase, (UINTN)Gop->Mode->FrameBufferSize);
      }
      WriteBackDataCacheRange ((VOID *)(UINTN)Gop->Mode->FrameBufferBase, (UINTN)Gop->Mode->FrameBufferSize);
    }

    /* 2. GOP Blt solid black video fill (also covers PixelBltOnly displays) */
    if (Width > 0 && Height > 0 && Gop->Blt != NULL) {
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL BlackPixel;
      ZeroMem (&BlackPixel, sizeof (BlackPixel));
      (VOID)Gop->Blt (
                   Gop,
                   &BlackPixel,
                   EfiBltVideoFill,
                   0,
                   0,
                   0,
                   0,
                   Width,
                   Height,
                   0
                   );
    }
  }

  /* 3. Reset UEFI text console state to black */
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
    gST->ConOut->SetAttribute (gST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
    gST->ConOut->ClearScreen (gST->ConOut);
  }
}

/* Flush either direct GOP framebuffer region or PixelBltOnly backing buffer to display. */
STATIC VOID
ShengPresentMenu (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  IN CONST SHARKY_FB              *Fb,
  IN BOOLEAN                       UseBltOnly,
  IN CONST SHARKY_RECT            *DirtyRect OPTIONAL
  )
{
  if (Gop == NULL || Fb == NULL || Fb->Pixels == NULL) {
    return;
  }
  INT32 X0 = 0;
  INT32 Y0 = 0;
  INT32 W  = (INT32)Fb->Width;
  INT32 H  = (INT32)Fb->Height;
  if (DirtyRect != NULL) {
    X0 = (DirtyRect->X < 0) ? 0 : DirtyRect->X;
    Y0 = (DirtyRect->Y < 0) ? 0 : DirtyRect->Y;
    INT32 X1 = DirtyRect->X + DirtyRect->W;
    INT32 Y1 = DirtyRect->Y + DirtyRect->H;
    if (X1 > (INT32)Fb->Width)  { X1 = (INT32)Fb->Width; }
    if (Y1 > (INT32)Fb->Height) { Y1 = (INT32)Fb->Height; }
    W = X1 - X0;
    H = Y1 - Y0;
    if (W <= 0 || H <= 0) {
      return;
    }
  }

  if (UseBltOnly) {
    if (Gop->Blt != NULL) {
      (VOID)Gop->Blt (
                   Gop,
                   (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)Fb->Pixels,
                   EfiBltBufferToVideo,
                   (UINTN)X0,
                   (UINTN)Y0,
                   (UINTN)X0,
                   (UINTN)Y0,
                   (UINTN)W,
                   (UINTN)H,
                   (UINTN)Fb->Stride * sizeof (UINT32)
                   );
    }
  } else {
    UINT8 *StartAddr = (UINT8 *)(Fb->Pixels + (UINTN)Y0 * (UINTN)Fb->Stride);
    UINTN  FlushBytes = (UINTN)H * (UINTN)Fb->Stride * sizeof (UINT32);
    WriteBackDataCacheRange (StartAddr, FlushBytes);
  }
}

/* Switch UFS hardware attribute bBootLunEn (AttrId 0x00) to Boot LU A (1 = xbl_a on LUN1)
 * or Boot LU B (2 = xbl_b on LUN2) via EFI_UFS_DEVICE_CONFIG_PROTOCOL, matching Qualcomm
 * ABL / bootctrl / qbootctl ufs_set_boot_lun() 1:1. */
STATIC EFI_STATUS
ShengSetUfsBootLun (IN SHARKY_SLOT TargetSlot)
{
  EFI_STATUS  Status;
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  UINT32      TargetVal = (TargetSlot == SharkySlotA) ? 1U : 2U;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiUfsDeviceConfigProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status) || Handles == NULL || HandleCount == 0) {
    DEBUG ((DEBUG_ERROR, "[HYPEROS] UfsDeviceConfigProtocol not found (%r); cannot switch bBootLunEn\n", Status));
    return EFI_NOT_FOUND;
  }

  EFI_STATUS Result = EFI_NOT_FOUND;
  for (UINTN I = 0; I < HandleCount; I++) {
    EFI_UFS_DEVICE_CONFIG_PROTOCOL *UfsCfg = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiUfsDeviceConfigProtocolGuid, (VOID **)&UfsCfg)) ||
        UfsCfg == NULL || UfsCfg->RwUfsAttribute == NULL) {
      continue;
    }
    UINT32 CurVal = 0U;
    UINT32 Sz = sizeof (UINT32);
    EFI_STATUS RdSt = UfsCfg->RwUfsAttribute (UfsCfg, TRUE, 0x00, 0, 0, (UINT8 *)&CurVal, &Sz);

    UINT32 WrVal = TargetVal;
    Sz = sizeof (UINT32);
    EFI_STATUS WrSt = UfsCfg->RwUfsAttribute (UfsCfg, FALSE, 0x00, 0, 0, (UINT8 *)&WrVal, &Sz);

    UINT32 VerifyVal = 0U;
    Sz = sizeof (UINT32);
    EFI_STATUS VfSt = UfsCfg->RwUfsAttribute (UfsCfg, TRUE, 0x00, 0, 0, (UINT8 *)&VerifyVal, &Sz);

    DEBUG ((DEBUG_ERROR, "[HYPEROS] UFS bBootLunEn: %u(%r) -> %u(%r) verify=%u(%r)\n",
            CurVal, RdSt, TargetVal, WrSt, VerifyVal, VfSt));
    Result = (!EFI_ERROR (WrSt) && (!EFI_ERROR (VfSt) ? (VerifyVal == TargetVal) : TRUE))
               ? EFI_SUCCESS
               : (EFI_ERROR (WrSt) ? WrSt : EFI_DEVICE_ERROR);
    break;
  }

  FreePool (Handles);
  return Result;
}

/* Reliable HyperOS boot (1:1 Qualcomm SM8550 bootctrl / fastboot set_active):
 * 1. Inspect raw 4K-sector UFS LUN GPTs to locate LUN containing boot_a & boot_b.
 * 2. Read first 4096 bytes of boot_a & boot_b to classify UEFI-sheng vs stock HyperOS.
 * 3. If active slot is UEFI-sheng and inactive slot is stock HyperOS:
 *    a) Swap PartitionTypeGUIDs (77036cd4-... <-> real active GUIDs) and update
 *       *_a / *_b GPT attributes across all 4K UFS LUNs (Primary + Backup GPTs + CRC32s).
 *    b) Update UFS hardware attribute bBootLunEn (1 = Boot LU A / xbl_a, 2 = Boot LU B / xbl_b).
 *    If active slot is already stock HyperOS (`fastboot boot UEFI-sheng.img`), leave GPT & UFS untouched.
 * 4. Clear misc BCB ("") on LUN 0 LBA 1024 and issue PSCI SYSTEM_RESET + EfiResetCold. */
STATIC VOID
ShengBootHyperOs (VOID)
{
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  BOOLEAN     UseWarmDualboot = FALSE;

  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) &&
      Handles != NULL && HandleCount > 0) {
    UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
    UINT8 *PrimHdr    = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
    UINT8 *BakHdr     = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
    UINT8 *BootHdrBuf = AllocateZeroPool (2U * SHARKY_GPT_SECTOR_SIZE);
    UINT8 *Entries    = AllocateZeroPool (EntriesBufSz);

    if (PrimHdr != NULL && BakHdr != NULL && BootHdrBuf != NULL && Entries != NULL) {
      SHARKY_SWITCH_DECISION Decision = SharkySwitchNoAction;

      /* Pass 1: Locate the LUN holding boot_a and boot_b and classify both slots (Page 0 + Page 1) */
      for (UINTN I = 0; I < HandleCount; I++) {
        EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
            BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
            BlkIo->Media->LogicalPartition || BlkIo->Media->BlockSize != SHARKY_GPT_SECTOR_SIZE ||
            BlkIo->Media->LastBlock < 32ULL) {
          continue;
        }
        if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr))) {
          continue;
        }
        UINT32 Hsz = 0, Npe = 0;
        UINT64 AltLba = 0, Pelba = 0;
        if (!SharkyValidateGptPrimary (PrimHdr, NULL, &Hsz, &Npe, &AltLba, &Pelba)) {
          continue;
        }
        UINT64 EntryBlocks = (((UINT64)Npe * SHARKY_GPT_ENTRY_SIZE) + (SHARKY_GPT_SECTOR_SIZE - 1ULL)) / SHARKY_GPT_SECTOR_SIZE;
        if (Pelba < 2ULL || Pelba + EntryBlocks > BlkIo->Media->LastBlock ||
            EntryBlocks * SHARKY_GPT_SECTOR_SIZE > EntriesBufSz) {
          continue;
        }
        if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, (UINTN)(EntryBlocks * SHARKY_GPT_SECTOR_SIZE), Entries))) {
          continue;
        }
        if (!SharkyValidateGptPrimary (PrimHdr, Entries, &Hsz, &Npe, &AltLba, &Pelba)) {
          continue;
        }
        SHARKY_GPT_BOOT_INFO BootA, BootB;
        if (!SharkyFindBootAbEntries (Entries, Npe, &BootA, &BootB)) {
          continue;
        }
        SHARKY_SLOT ActiveSlot = SharkyDetectActiveSlot (BootA.Attributes, BootB.Attributes);
        SHARKY_BOOTIMG_KIND KindA = SharkyBootImgUnknown;
        SHARKY_BOOTIMG_KIND KindB = SharkyBootImgUnknown;

        if (BootA.StartLba > 0ULL && BootA.StartLba + 1ULL <= BlkIo->Media->LastBlock &&
            !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, BootA.StartLba, 2U * SHARKY_GPT_SECTOR_SIZE, BootHdrBuf))) {
          KindA = SharkyClassifyBootImage (BootHdrBuf, BootHdrBuf + SHARKY_GPT_SECTOR_SIZE);
        }
        if (BootB.StartLba > 0ULL && BootB.StartLba + 1ULL <= BlkIo->Media->LastBlock &&
            !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, BootB.StartLba, 2U * SHARKY_GPT_SECTOR_SIZE, BootHdrBuf))) {
          KindB = SharkyClassifyBootImage (BootHdrBuf, BootHdrBuf + SHARKY_GPT_SECTOR_SIZE);
        }

        Decision = SharkyDecideHyperOsSlotSwitch (ActiveSlot, KindA, KindB);
        DEBUG ((DEBUG_ERROR, "[HYPEROS] LUN[%u] active=%a boot_a=%u boot_b=%u decision=%u\n",
                (UINT32)I, (ActiveSlot == SharkySlotA) ? "a" : "b", (UINT32)KindA, (UINT32)KindB, (UINT32)Decision));
        break;
      }

      if (Decision == SharkySwitchWarmDualboot) {
        UseWarmDualboot = TRUE;
      } else if (Decision == SharkySwitchToSlotA || Decision == SharkySwitchToSlotB) {
        /* Legacy dual-slot fallback: switch *_a / *_b slot flags across ALL raw 4K UFS LUNs */
        SHARKY_SLOT TargetSlot = (Decision == SharkySwitchToSlotA) ? SharkySlotA : SharkySlotB;
        for (UINTN I = 0; I < HandleCount; I++) {
          EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
          if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
              BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
              BlkIo->Media->LogicalPartition || BlkIo->Media->BlockSize != SHARKY_GPT_SECTOR_SIZE ||
              BlkIo->Media->LastBlock < 32ULL) {
            continue;
          }
          if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr))) {
            continue;
          }
          UINT32 Hsz = 0, Npe = 0;
          UINT64 AltLba = 0, Pelba = 0;
          if (!SharkyValidateGptPrimary (PrimHdr, NULL, &Hsz, &Npe, &AltLba, &Pelba)) {
            continue;
          }
          UINT64 EntryBlocks = (((UINT64)Npe * SHARKY_GPT_ENTRY_SIZE) + (SHARKY_GPT_SECTOR_SIZE - 1ULL)) / SHARKY_GPT_SECTOR_SIZE;
          UINTN  EntryBytes  = (UINTN)(EntryBlocks * SHARKY_GPT_SECTOR_SIZE);
          if (Pelba < 2ULL || Pelba + EntryBlocks > BlkIo->Media->LastBlock || EntryBytes > EntriesBufSz) {
            continue;
          }
          if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries))) {
            continue;
          }
          if (!SharkyValidateGptPrimary (PrimHdr, Entries, &Hsz, &Npe, &AltLba, &Pelba)) {
            continue;
          }

          BOOLEAN BakValid = FALSE;
          UINT64  BakPelba = 0ULL;
          if (AltLba > Pelba + EntryBlocks && AltLba <= BlkIo->Media->LastBlock &&
              !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, AltLba, SHARKY_GPT_SECTOR_SIZE, BakHdr))) {
            if (SharkyValidateGptBackup (BakHdr, AltLba, Pelba, EntryBlocks, Npe, &BakPelba)) {
              BakValid = TRUE;
            }
          }

          UINT32 Modified = SharkySwitchGptLunSlotInPlace (
                              PrimHdr,
                              Entries,
                              Npe,
                              BakValid ? BakHdr : NULL,
                              TargetSlot
                              );
          if (Modified == 0U) {
            continue;
          }

          EFI_STATUS St1 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries);
          EFI_STATUS St2 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr);
          EFI_STATUS St3 = EFI_SUCCESS;
          EFI_STATUS St4 = EFI_SUCCESS;
          if (BakValid) {
            St3 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, BakPelba, EntryBytes, Entries);
            St4 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, AltLba, SHARKY_GPT_SECTOR_SIZE, BakHdr);
          }
          BlkIo->FlushBlocks (BlkIo);
          DEBUG ((DEBUG_ERROR, "[HYPEROS] LUN[%u] switched %u entries (TypeGUID+Attr) -> slot %a (w=%r/%r/%r/%r)\n",
                  (UINT32)I, Modified, (TargetSlot == SharkySlotA) ? "a" : "b", St1, St2, St3, St4));
          (VOID)St1;
          (VOID)St2;
          (VOID)St3;
          (VOID)St4;
        }
        /* Switch UFS hardware bBootLunEn (1 = xbl_a on LUN1, 2 = xbl_b on LUN2) */
        (VOID)ShengSetUfsBootLun (TargetSlot);
      }
    }

    if (PrimHdr != NULL)    { FreePool (PrimHdr); }
    if (BakHdr != NULL)     { FreePool (BakHdr); }
    if (BootHdrBuf != NULL) { FreePool (BootHdrBuf); }
    if (Entries != NULL)    { FreePool (Entries); }
    FreePool (Handles);
  }

  if (UseWarmDualboot) {
    /* Single-slot multi-OS: write warm-reboot magic & warm-reset into HyperOS in the SAME slot */
    ShengWarmRebootToHyperOs ();
  } else {
    /* Legacy dual-slot or fastboot boot: clear misc BCB ("") and perform cold PSCI reset */
    ShengBcbReboot ("");
  }
  for (;;) {
    gBS->Stall (1000000);
  }
}

/* Auto-refresh active Windows boot_a GPT attributes (tries_remaining=7, successful=1)
 * ONLY when slot A is active, boot_a holds UEFI-sheng, and we are about to boot Windows.
 * Prevents Qualcomm ABL from marking boot_a unbootable after 7 Windows reboots.
 * Steady-state boots perform zero UFS writes; NEVER modifies slot B or PMIC SDAM. */
STATIC VOID
ShengRefreshActiveSlotABootAttrs (VOID)
{
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) ||
      Handles == NULL || HandleCount == 0) {
    return;
  }

  UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
  UINT8 *PrimHdr    = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *BakHdr     = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *BootHdrBuf = AllocateZeroPool (2U * SHARKY_GPT_SECTOR_SIZE);
  UINT8 *Entries    = AllocateZeroPool (EntriesBufSz);

  if (PrimHdr != NULL && BakHdr != NULL && BootHdrBuf != NULL && Entries != NULL) {
    BOOLEAN NeedRefresh = FALSE;
    SHARKY_SLOT RefreshSlot = SharkySlotNone;

    /* Pass 1: Confirm active slot (A or B) holds UEFI-sheng and needs tries/successful refresh */
    for (UINTN I = 0; I < HandleCount; I++) {
      EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
      if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
          BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
          BlkIo->Media->LogicalPartition || BlkIo->Media->BlockSize != SHARKY_GPT_SECTOR_SIZE ||
          BlkIo->Media->LastBlock < 32ULL) {
        continue;
      }
      if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr))) {
        continue;
      }
      UINT32 Hsz = 0, Npe = 0;
      UINT64 AltLba = 0, Pelba = 0;
      if (!SharkyValidateGptPrimary (PrimHdr, NULL, &Hsz, &Npe, &AltLba, &Pelba)) {
        continue;
      }
      UINT64 EntryBlocks = (((UINT64)Npe * SHARKY_GPT_ENTRY_SIZE) + (SHARKY_GPT_SECTOR_SIZE - 1ULL)) / SHARKY_GPT_SECTOR_SIZE;
      UINTN  EntryBytes  = (UINTN)(EntryBlocks * SHARKY_GPT_SECTOR_SIZE);
      if (Pelba < 2ULL || Pelba + EntryBlocks > BlkIo->Media->LastBlock || EntryBytes > EntriesBufSz) {
        continue;
      }
      if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries))) {
        continue;
      }
      if (!SharkyValidateGptPrimary (PrimHdr, Entries, &Hsz, &Npe, &AltLba, &Pelba)) {
        continue;
      }
      SHARKY_GPT_BOOT_INFO BootA, BootB;
      if (!SharkyFindBootAbEntries (Entries, Npe, &BootA, &BootB)) {
        continue;
      }
      SHARKY_SLOT ActiveSlot = SharkyDetectActiveSlot (BootA.Attributes, BootB.Attributes);
      SHARKY_GPT_BOOT_INFO *ActiveBoot = (ActiveSlot == SharkySlotB) ? &BootB : &BootA;
      SHARKY_BOOTIMG_KIND ActiveKind = SharkyBootImgUnknown;
      if (ActiveBoot->StartLba > 0ULL && ActiveBoot->StartLba + 1ULL <= BlkIo->Media->LastBlock &&
          !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, ActiveBoot->StartLba, 2U * SHARKY_GPT_SECTOR_SIZE, BootHdrBuf))) {
        ActiveKind = SharkyClassifyBootImage (BootHdrBuf, BootHdrBuf + SHARKY_GPT_SECTOR_SIZE);
      }
      if (SharkyShouldRefreshActiveUefiSlot (ActiveSlot, ActiveBoot->Attributes, ActiveKind)) {
        NeedRefresh = TRUE;
        RefreshSlot = ActiveSlot;
        DEBUG ((DEBUG_ERROR, "[SLOT-GUARD] boot_%a attr=0x%016llx -> refreshing active slot (tries=7, ok=1)\n",
                (ActiveSlot == SharkySlotB) ? "b" : "a", ActiveBoot->Attributes));
      }
      break;
    }

    /* Pass 2: Refresh ONLY active UEFI slot entries across 4K UFS LUNs (Primary + Backup GPT) */
    if (NeedRefresh && (RefreshSlot == SharkySlotA || RefreshSlot == SharkySlotB)) {
      for (UINTN I = 0; I < HandleCount; I++) {
        EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
            BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
            BlkIo->Media->LogicalPartition || BlkIo->Media->BlockSize != SHARKY_GPT_SECTOR_SIZE ||
            BlkIo->Media->LastBlock < 32ULL) {
          continue;
        }
        if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr))) {
          continue;
        }
        UINT32 Hsz = 0, Npe = 0;
        UINT64 AltLba = 0, Pelba = 0;
        if (!SharkyValidateGptPrimary (PrimHdr, NULL, &Hsz, &Npe, &AltLba, &Pelba)) {
          continue;
        }
        UINT64 EntryBlocks = (((UINT64)Npe * SHARKY_GPT_ENTRY_SIZE) + (SHARKY_GPT_SECTOR_SIZE - 1ULL)) / SHARKY_GPT_SECTOR_SIZE;
        UINTN  EntryBytes  = (UINTN)(EntryBlocks * SHARKY_GPT_SECTOR_SIZE);
        if (Pelba < 2ULL || Pelba + EntryBlocks > BlkIo->Media->LastBlock || EntryBytes > EntriesBufSz) {
          continue;
        }
        if (EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries))) {
          continue;
        }
        if (!SharkyValidateGptPrimary (PrimHdr, Entries, &Hsz, &Npe, &AltLba, &Pelba)) {
          continue;
        }

        BOOLEAN BakValid = FALSE;
        UINT64  BakPelba = 0ULL;
        if (AltLba > Pelba + EntryBlocks && AltLba <= BlkIo->Media->LastBlock &&
            !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, AltLba, SHARKY_GPT_SECTOR_SIZE, BakHdr))) {
          if (SharkyValidateGptBackup (BakHdr, AltLba, Pelba, EntryBlocks, Npe, &BakPelba)) {
            BakValid = TRUE;
          }
        }

        UINT32 Modified = SharkyRefreshSlotGptLunInPlace (
                            PrimHdr,
                            Entries,
                            Npe,
                            BakValid ? BakHdr : NULL,
                            RefreshSlot
                            );
        if (Modified == 0U) {
          continue;
        }

        EFI_STATUS St1 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries);
        EFI_STATUS St2 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr);
        EFI_STATUS St3 = EFI_SUCCESS;
        EFI_STATUS St4 = EFI_SUCCESS;
        if (BakValid) {
          St3 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, BakPelba, EntryBytes, Entries);
          St4 = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, AltLba, SHARKY_GPT_SECTOR_SIZE, BakHdr);
        }
        BlkIo->FlushBlocks (BlkIo);
        DEBUG ((DEBUG_ERROR, "[SLOT-GUARD] LUN[%u] refreshed %u slot_%a entries (w=%r/%r/%r/%r)\n",
                (UINT32)I, Modified, (RefreshSlot == SharkySlotB) ? "b" : "a", St1, St2, St3, St4));
        (VOID)St1; (VOID)St2; (VOID)St3; (VOID)St4;
      }
    }
  }

  if (PrimHdr != NULL)    { FreePool (PrimHdr); }
  if (BakHdr != NULL)     { FreePool (BakHdr); }
  if (BootHdrBuf != NULL) { FreePool (BootHdrBuf); }
  if (Entries != NULL)    { FreePool (Entries); }
  FreePool (Handles);
}

STATIC BOOLEAN
ShengPollKey (OUT EFI_INPUT_KEY *Key)
{
  UINTN HandleCount = 0;
  EFI_HANDLE *Handles = NULL;
  if (gST->ConIn != NULL && !EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, Key))) {
    return TRUE;
  }
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextInProtocolGuid, NULL, &HandleCount, &Handles))) {
    BOOLEAN Got = FALSE;
    for (UINTN I = 0; I < HandleCount && !Got; I++) {
      EFI_SIMPLE_TEXT_INPUT_PROTOCOL *In = NULL;
      if (!EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleTextInProtocolGuid, (VOID **)&In))) {
        if (!EFI_ERROR (In->ReadKeyStroke (In, Key))) {
          Got = TRUE;
        }
      }
    }
    FreePool (Handles);
    return Got;
  }
  return FALSE;
}

STATIC CONST CHAR16 *
ShengEntryLabel (IN SHARKY_MENU_ENTRY_ID Entry)
{
  switch (Entry) {
    case SharkyEntryWindows:  return L"Windows";
    case SharkyEntryHyperOs:  return L"HyperOS";
    case SharkyEntryLinux:    return L"Linux";
    case SharkyEntryFastboot: return L"Fastboot";
    default:                  return L"Windows";
  }
}

/* Full-screen GOP 5-second Single-Slot Multi-OS Sharky Boot Menu:
 *   Dynamic entries:
 *     - Windows  (when Windows/WinPE EFI loader is present)
 *     - HyperOS  (always present; warm-reboots in the SAME slot under BootShim.Dualboot)
 *     - Linux    (auto-detected when any ARM64 Linux EFI loader exists on FAT32 ESP)
 *     - Fastboot (always present; safe Android misc BCB "bootonce-bootloader")
 *   Vol+/Up & Vol-/Down cycle entries, Power/Enter confirms.
 *   Completely clears the entire framebuffer to pure black before booting. */
STATIC SHARKY_MENU_ENTRY_ID
ShengShowBootMenu (
  IN BOOLEAN HasWin11,
  IN BOOLEAN HasWinPe,
  IN BOOLEAN HasLinux
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = ShengLocateGop ();

  /* In automated WinPE-only staging (no Windows 11 or Linux installed yet), boot WinPE immediately */
  if (!HasWin11 && HasWinPe && !HasLinux) {
    ShengClearScreenToBlack (Gop);
    return SharkyEntryWindows;
  }

  SHARKY_MENU_ENTRY_ID Entries[SHARKY_MENU_MAX_ITEMS];
  UINT32 ItemCount = 0U;
  if (HasWin11 || HasWinPe) {
    Entries[ItemCount++] = SharkyEntryWindows;
  }
  Entries[ItemCount++] = SharkyEntryHyperOs;
  if (HasLinux) {
    Entries[ItemCount++] = SharkyEntryLinux;
  }
  Entries[ItemCount++] = SharkyEntryFastboot;

  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
  }

  /* Drain any stale keystrokes buffered during early firmware init */
  for (UINTN Drain = 0; Drain < 16; Drain++) {
    EFI_INPUT_KEY Junk;
    if (!ShengPollKey (&Junk)) {
      break;
    }
  }

  SHARKY_FB Fb;
  ZeroMem (&Fb, sizeof (Fb));
  BOOLEAN UseGop = FALSE;
  BOOLEAN UseBltOnly = FALSE;
  UINT32 *BltBuf = NULL;

  if (Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL &&
      Gop->Mode->Info->HorizontalResolution > 0 && Gop->Mode->Info->VerticalResolution > 0) {
    UINT32 Width  = Gop->Mode->Info->HorizontalResolution;
    UINT32 Height = Gop->Mode->Info->VerticalResolution;
    UINT32 Stride = Gop->Mode->Info->PixelsPerScanLine;
    if (Stride < Width) {
      Stride = Width;
    }

    BOOLEAN DirectOk = FALSE;
    SHARKY_PIXEL_FORMAT PixFmt = SharkyPixelBgrx;
    if (Gop->Mode->FrameBufferBase != 0 &&
        Gop->Mode->FrameBufferSize >= (UINTN)Height * (UINTN)Stride * sizeof (UINT32)) {
      if (Gop->Mode->Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
        PixFmt   = SharkyPixelBgrx;
        DirectOk = TRUE;
      } else if (Gop->Mode->Info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
        PixFmt   = SharkyPixelRgbx;
        DirectOk = TRUE;
      } else if (Gop->Mode->Info->PixelFormat == PixelBitMask) {
        if (Gop->Mode->Info->PixelInformation.RedMask == 0x000000FFU &&
            Gop->Mode->Info->PixelInformation.GreenMask == 0x0000FF00U &&
            Gop->Mode->Info->PixelInformation.BlueMask == 0x00FF0000U) {
          PixFmt   = SharkyPixelRgbx;
          DirectOk = TRUE;
        } else if (Gop->Mode->Info->PixelInformation.BlueMask == 0x000000FFU &&
                   Gop->Mode->Info->PixelInformation.GreenMask == 0x0000FF00U &&
                   Gop->Mode->Info->PixelInformation.RedMask == 0x00FF0000U) {
          PixFmt   = SharkyPixelBgrx;
          DirectOk = TRUE;
        }
      }
    }

    if (DirectOk) {
      Fb.Pixels = (UINT32 *)(UINTN)Gop->Mode->FrameBufferBase;
      Fb.Width  = Width;
      Fb.Height = Height;
      Fb.Stride = Stride;
      Fb.Format = PixFmt;
      UseGop    = TRUE;
    } else if (Gop->Blt != NULL) {
      BltBuf = AllocatePool ((UINTN)Width * (UINTN)Height * sizeof (UINT32));
      if (BltBuf != NULL) {
        Fb.Pixels  = BltBuf;
        Fb.Width   = Width;
        Fb.Height  = Height;
        Fb.Stride  = Width;
        Fb.Format  = SharkyPixelBgrx;
        UseGop     = TRUE;
        UseBltOnly = TRUE;
      }
    }
  }

  UINT32  Selected = 0U;          /* Default = entry 0 (Windows if present, else HyperOS) */
  BOOLEAN Countdown = TRUE;
  UINT32  ElapsedSlices = 0U;     /* 100 slices * 50ms = 5.0 seconds */
  CONST UINT32 TotalSlices = 100U;
  SHARKY_MENU_LAYOUT Layout;
  ZeroMem (&Layout, sizeof (Layout));

  if (UseGop) {
    SharkyMenuRenderFullEx (&Fb, ItemCount, Entries, Selected, 1000U, &Layout);
    ShengPresentMenu (Gop, &Fb, UseBltOnly, NULL);
  } else if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    Print (L"\r\n  Sharky Boot Menu\r\n\r\n");
    for (UINT32 I = 0U; I < ItemCount; I++) {
      Print (L"  %s %s\r\n", (I == Selected) ? L">" : L" ", ShengEntryLabel (Entries[I]));
    }
  }

  for (;;) {
    EFI_INPUT_KEY Key;
    if (ShengPollKey (&Key)) {
      BOOLEAN NeedRedraw = FALSE;
      if (Countdown) {
        Countdown  = FALSE;
        NeedRedraw = TRUE;
      }
      if (Key.ScanCode == SCAN_UP) {
        Selected   = (Selected == 0U) ? (ItemCount - 1U) : (Selected - 1U);
        NeedRedraw = TRUE;
      } else if (Key.ScanCode == SCAN_DOWN) {
        Selected   = (Selected + 1U) % ItemCount;
        NeedRedraw = TRUE;
      } else if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN || Key.UnicodeChar == L'\n') {
        goto chosen;
      }

      if (NeedRedraw) {
        if (UseGop) {
          SharkyMenuRenderCards (&Fb, &Layout, Selected, 0U);
          ShengPresentMenu (Gop, &Fb, UseBltOnly, &Layout.CardsBounds);
        } else if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
          Print (L"\r\n  Sharky Boot Menu\r\n\r\n");
          for (UINT32 I = 0U; I < ItemCount; I++) {
            Print (L"  %s %s\r\n", (I == Selected) ? L">" : L" ", ShengEntryLabel (Entries[I]));
          }
        }
      }
    }

    gBS->Stall (50000); /* 50ms poll slice */

    if (Countdown) {
      ElapsedSlices++;
      if (ElapsedSlices >= TotalSlices) {
        goto chosen;
      }
      /* Smoothly update the thin 3px bottom progress hairline every 100ms */
      if (UseGop && ((ElapsedSlices & 1U) == 0U)) {
        UINT32 ProgPermille = ((TotalSlices - ElapsedSlices) * 1000U) / TotalSlices;
        SharkyMenuRenderCards (&Fb, &Layout, Selected, ProgPermille);
        ShengPresentMenu (Gop, &Fb, UseBltOnly, &Layout.CardsBounds);
      }
    }
  }

chosen:
  if (BltBuf != NULL) {
    FreePool (BltBuf);
    BltBuf = NULL;
  }

  /* Completely wipe entire display to pure black BEFORE booting OS or rebooting */
  ShengClearScreenToBlack (Gop);

  SHARKY_MENU_ENTRY_ID ChosenEntry = Entries[Selected];
  if (ChosenEntry == SharkyEntryHyperOs) {
    ShengBootHyperOs ();
  } else if (ChosenEntry == SharkyEntryFastboot) {
    ShengBcbReboot ("bootonce-bootloader");
    for (;;) {
      gBS->Stall (1000000);
    }
  }
  return ChosenEntry;
}

STATIC UINTN
ShengCountProtocol (IN EFI_GUID *Guid)
{
  UINTN       Count = 0;
  EFI_HANDLE  *Handles = NULL;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, Guid, NULL, &Count, &Handles))) {
    if (Handles != NULL) {
      FreePool (Handles);
    }
    return Count;
  }
  return 0;
}

STATIC VOID
ShengFlushLogs (IN EFI_FILE_PROTOCOL *Root, IN UINT32 FsIdx, IN CONST CHAR16 *BootPath, IN UINTN UfsCount, IN UINTN BlkCount)
{
  EFI_FILE_PROTOCOL *LogFile = NULL;
  if (!EFI_ERROR (Root->Open (Root, &LogFile, L"\\uefi_boot.log",
      EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0))) {
    CHAR8 Msg[192];
    UINTN Len = AsciiSPrint (Msg, sizeof (Msg),
      "ShengUEFI: FS=%u Boot=%s UFS=%u BLK=%u\r\n",
      FsIdx, BootPath, (UINT32)UfsCount, (UINT32)BlkCount);
    LogFile->Write (LogFile, &Len, Msg);
    LogFile->Flush (LogFile);
    LogFile->Close (LogFile);
  }
  volatile UINT32 *LogHdr = (volatile UINT32 *)(UINTN)0xA7605000ULL;
  if (LogHdr[0] == 0x474C4853U && LogHdr[1] > 0U) {
    UINT32 Total = LogHdr[1];
    UINT8 *LogRing = (UINT8 *)(UINTN)0xA7605010ULL;
    UINTN DumpLen = (Total > 0x6FF0U) ? 0x6FF0U : (UINTN)Total;
    UINT8 *Flat = AllocatePool (DumpLen);
    if (Flat != NULL) {
      UINT32 Start = (Total > 0x6FF0U) ? (Total % 0x6FF0U) : 0U;
      for (UINTN k = 0; k < DumpLen; k++) {
        Flat[k] = LogRing[(Start + k) % 0x6FF0U];
      }
      EFI_FILE_PROTOCOL *RingFile = NULL;
      if (!EFI_ERROR (Root->Open (Root, &RingFile, L"\\uefi_ring.log",
          EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0))) {
        UINTN WLen = DumpLen;
        RingFile->Write (RingFile, &WLen, Flat);
        RingFile->Flush (RingFile);
        RingFile->Close (RingFile);
      }
      FreePool (Flat);
    }
  }
}

STATIC VOID
ShengTryBootFromAllFs (VOID)
{
  EFI_STATUS  Status;
  UINTN       UfsHandleCount = 0;
  EFI_HANDLE  *UfsHandles = NULL;
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  CONST CHAR16 *WinPaths[] = {
    L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi",
    L"\\EFI\\Boot\\bootaa64.efi"
  };
  CONST CHAR16 *LinuxPaths[] = {
    L"\\EFI\\Linux\\grubaa64.efi",
    L"\\EFI\\ubuntu\\grubaa64.efi",
    L"\\EFI\\debian\\grubaa64.efi",
    L"\\EFI\\fedora\\grubaa64.efi",
    L"\\EFI\\arch\\grubaa64.efi",
    L"\\EFI\\systemd\\systemd-bootaa64.efi",
    L"\\EFI\\Boot\\grubaa64.efi"
  };

  DEBUG ((DEBUG_ERROR, "[WIN] 1. Connecting UFS controller handle only (SID 0x60 preserved)...\n"));
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEdkiiUfsHostControllerProtocolGuid, NULL, &UfsHandleCount, &UfsHandles))) {
    for (UINTN I = 0; I < UfsHandleCount; I++) {
      Status = gBS->ConnectController (UfsHandles[I], NULL, NULL, TRUE);
      DEBUG ((DEBUG_ERROR, "[WIN] 1b. ConnectController(UFS[%u]) -> %r\n", (UINT32)I, Status));
    }
    FreePool (UfsHandles);
  }

  UINTN UfsCount  = ShengCountProtocol (&gEdkiiUfsHostControllerProtocolGuid);
  UINTN ScsiCount = ShengCountProtocol (&gEfiExtScsiPassThruProtocolGuid);
  UINTN BlkCount  = ShengCountProtocol (&gEfiBlockIoProtocolGuid);
  UINTN FsCount   = ShengCountProtocol (&gEfiSimpleFileSystemProtocolGuid);

  DEBUG ((DEBUG_ERROR, "[WIN] 2. UFS=%u SCSI=%u BLK=%u FS=%u\n",
          (UINT32)UfsCount, (UINT32)ScsiCount, (UINT32)BlkCount, (UINT32)FsCount));

  ShengRepairAllUfsGptHeaders ();

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status) || HandleCount == 0) {
    DEBUG ((DEBUG_ERROR, "[WIN] No FAT32 SimpleFS mounted (Status=%r); presenting HyperOS/Fastboot menu...\n", Status));
    (VOID)ShengShowBootMenu (FALSE, FALSE, FALSE);
    return;
  }

  BOOLEAN HasWin11 = FALSE;
  BOOLEAN HasWinPe = FALSE;
  BOOLEAN HasLinux = FALSE;
  for (UINTN I = 0; I < HandleCount; I++) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
    EFI_FILE_PROTOCOL *Root = NULL, *File = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) continue;
    if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) continue;
    if (!EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)WinPaths[0], EFI_FILE_MODE_READ, 0))) { HasWin11 = TRUE; File->Close (File); }
    if (!EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)WinPaths[1], EFI_FILE_MODE_READ, 0))) { HasWinPe = TRUE; File->Close (File); }
    for (UINTN L = 0; L < ARRAY_SIZE (LinuxPaths) && !HasLinux; L++) {
      if (!EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)LinuxPaths[L], EFI_FILE_MODE_READ, 0))) {
        HasLinux = TRUE;
        File->Close (File);
      }
    }
    Root->Close (Root);
  }

  SHARKY_MENU_ENTRY_ID Chosen = ShengShowBootMenu (HasWin11, HasWinPe, HasLinux);
  /* Refresh active UEFI/Dualboot slot tries_remaining=7 & successful=1 before chainloading OS */
  ShengRefreshActiveSlotABootAttrs ();

  CONST CHAR16 **TargetPaths = (Chosen == SharkyEntryLinux) ? LinuxPaths : WinPaths;
  UINTN TargetCount = (Chosen == SharkyEntryLinux) ? ARRAY_SIZE (LinuxPaths) : ARRAY_SIZE (WinPaths);

  for (UINTN P = 0; P < TargetCount; P++) {
    for (UINTN I = 0; I < HandleCount; I++) {
      EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
      EFI_FILE_PROTOCOL               *Root = NULL;
      EFI_FILE_PROTOCOL               *File = NULL;
      if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) {
        continue;
      }
      if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
        continue;
      }
      Status = Root->Open (Root, &File, (CHAR16 *)TargetPaths[P], EFI_FILE_MODE_READ, 0);
      if (!EFI_ERROR (Status)) {
        File->Close (File);
#if defined(SHENG_FASTBOOT_TEST_BUILD)
        {
          EFI_STATUS BcbSt = ShengWriteMiscBcb ("bootonce-bootloader");
          DEBUG ((DEBUG_ERROR, "[WIN] Test build: wrote misc BCB 'bootonce-bootloader' -> %r\n", BcbSt));
        }
#endif
        ShengFlushLogs (Root, (UINT32)I, TargetPaths[P], UfsCount, BlkCount);
        Root->Close (Root);
        EFI_DEVICE_PATH_PROTOCOL *DevPath = FileDevicePath (Handles[I], TargetPaths[P]);
        EFI_HANDLE ImageHandle = NULL;
        DEBUG ((DEBUG_ERROR, "[WIN] 3. Found %s on FS[%u], signaling ReadyToBoot (KEP) & LoadImage...\n", TargetPaths[P], (UINT32)I));
        EfiSignalEventReadyToBoot ();
        Status = gBS->LoadImage (TRUE, gImageHandle, DevPath, NULL, 0, &ImageHandle);
        DEBUG ((DEBUG_ERROR, "[WIN] 4. LoadImage -> %r\n", Status));
        if (!EFI_ERROR (Status)) {
          DEBUG ((DEBUG_ERROR, "[WIN] 5. Calling StartImage...\n"));
          Status = gBS->StartImage (ImageHandle, NULL, NULL);
          DEBUG ((DEBUG_ERROR, "[WIN] 6. StartImage returned -> %r\n", Status));
#if defined(SHENG_FASTBOOT_TEST_BUILD)
          DEBUG ((DEBUG_ERROR, "[WIN] Test build: StartImage returned -> immediate reboot to Fastboot!\n"));
          ShengBcbReboot ("bootonce-bootloader");
#endif
          gBS->Stall (15000000);
        } else {
          gBS->Stall (15000000);
        }
        if (DevPath != NULL) {
          FreePool (DevPath);
        }
      } else {
        Root->Close (Root);
      }
    }
  }
  DEBUG ((DEBUG_ERROR, "[WIN] ERR: Checked %u FS volumes, no matching EFI loader found! Pausing 15s...\n", (UINT32)HandleCount));
#if defined(SHENG_FASTBOOT_TEST_BUILD)
  ShengBcbReboot ("bootonce-bootloader");
#endif
  gBS->Stall (15000000);
  FreePool (Handles);
}
