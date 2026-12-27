#include <Guid/FileInfo.h>
#include <Guid/GlobalVariable.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadFile2.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/ScsiPassThruExt.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/UfsDeviceConfig.h>
#include <Protocol/UfsHostController.h>
#include <Protocol/UniXNULoader.h>
#include "ShengBootGuard.h"
#include "ShengWindowsPrep.h"
#define SHARKY_UEFI_TYPES 1
#include "SharkyBootMenu.h"
#include "SharkyBootConfig.h"
#include "SharkySlotCore.h"
#include "SharkyLinuxBoot.h"

/* 4-arg ARM SMCCC 1.1 SMC helper for Qualcomm SCM (SDI disable + TCSR dload clear) */
STATIC UINT64 __attribute__((noinline))
ShengSmcCall4 (
  IN  UINT64  Fid,
  IN  UINT64  Arg1,
  IN  UINT64  Arg2,
  IN  UINT64  Arg3,
  OUT UINT64 *OutR1 OPTIONAL
  )
{
  register UINT64 X0 __asm__("x0") = Fid;
  register UINT64 X1 __asm__("x1") = Arg1;
  register UINT64 X2 __asm__("x2") = Arg2;
  register UINT64 X3 __asm__("x3") = Arg3;
  register UINT64 X4 __asm__("x4") = 0;
  register UINT64 X5 __asm__("x5") = 0;
  register UINT64 X6 __asm__("x6") = 0;
  register UINT64 X7 __asm__("x7") = 0;
  __asm__ volatile (
    "dsb sy\n\tsmc #0"
    : "+r"(X0), "+r"(X1), "+r"(X2), "+r"(X3), "+r"(X4), "+r"(X5), "+r"(X6), "+r"(X7)
    :
    : "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory"
    );
  if (OutR1 != NULL) {
    *OutR1 = X1;
  }
  return X0;
}

/* Disable Qualcomm SM8550 SDI (System Debug Image) & clear TCSR_BOOT_MISC_DETECT (0x01FD9000)
 * download cookie before issuing a warm/watchdog reset.
 * Matches mainline Linux drivers/firmware/qcom/qcom_scm.c + sm8550.dtsi (&tcsr 0x19000 = 0x01FD9000):
 * without disabling SDI, warm reset / WDT reset on HyperOS 3 traps in SDI/ramdump black-screen hang! */
STATIC VOID
ShengClearDloadAndSdi (VOID)
{
  UINT64 R1_64 = 0, R1_32 = 0, R1 = 0;
  /* QCOM_SCM_SVC_INFO (0x06), QCOM_SCM_INFO_IS_CALL_AVAIL (0x01) -> 0x0601 */
  UINT64 R0_64 = ShengSmcCall4 (0xC2000601ULL, 1ULL, 0x02000601ULL, 0ULL, &R1_64);
  UINT64 R0_32 = ShengSmcCall4 (0x82000601ULL, 1ULL, 0x02000601ULL, 0ULL, &R1_32);
  UINT64 ScmBase;
  if (R0_64 == 0ULL && R1_64 == 1ULL) {
    ScmBase = 0xC2000000ULL;
  } else if (R0_32 == 0ULL && R1_32 == 1ULL) {
    ScmBase = 0x82000000ULL;
  } else {
    ScmBase = 0xC2000000ULL;
  }

  /* 1. QCOM_SCM_SVC_BOOT (0x01) | QCOM_SCM_BOOT_SDI_CONFIG (0x09): disable_wdog_debug=1, disable_sdi=0 */
  (VOID)ShengSmcCall4 (ScmBase | 0x0109ULL, 2ULL, 1ULL, 0ULL, &R1);
  /* 2. QCOM_SCM_SVC_IO (0x05) | QCOM_SCM_IO_WRITE (0x02): clear SM8550 TCSR_BOOT_MISC_DETECT (0x01FD9000) */
  (VOID)ShengSmcCall4 (ScmBase | 0x0502ULL, 2ULL, 0x01FD9000ULL, 0ULL, &R1);
  /* 3. Legacy QCOM_SCM_BOOT_SET_DLOAD_MODE (0x10): args[0]=0x10, args[1]=0 */
  (VOID)ShengSmcCall4 (ScmBase | 0x0110ULL, 2ULL, 0x10ULL, 0ULL, &R1);
}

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
ShengSetPmicRebootReason (IN UINT8 Reason)
{
  struct br_arbiter Arbiter = {
    (volatile uint32_t *)(UINTN)0x0C400000ULL,
    (volatile uint32_t *)(UINTN)0x0C42D000ULL,
    0
  };
  struct br_found Found;
  if (br_find (&Arbiter, &Found) == 0 && Found.owner == Arbiter.ee) {
    uint8_t Before = 0, After = 0;
    int Rc = br_set_reboot_reason (
               (volatile uint32_t *)(UINTN)0x0C440000ULL,
               (volatile uint32_t *)(UINTN)0x0C500000ULL,
               &Arbiter, Found.apid, Reason, &Before, &After
               );
    DEBUG ((DEBUG_ERROR, "[REBOOT] SDAM0 0x71:0x48 apid=%d reason=%u rc=%d (0x%02x->0x%02x)\n",
            Found.apid, (UINT32)Reason, Rc, (UINT32)Before, (UINT32)After));
  }
}

STATIC VOID
ShengBcbReboot (IN CONST CHAR8 *Command)
{
  (VOID)ShengWriteMiscBcb (Command);
  if (SharkyStrCaseEq (Command, "bootonce-bootloader")) {
    /* Hardware-verified on HyperOS 3 OS3.0.303.0: abl_a ignores misc "bootonce-bootloader"
     * and enters Fastboot cleanly in 4s via PMK8550 SDAM0 0x71:0x48 mode-bootloader (2)
     * + ClearDloadAndSdi + cold PSCI_SYSTEM_RESET (identical to Linux /bin/rebootbl). */
    ShengSetPmicRebootReason (BR_REBOOT_BOOTLOADER);
  } else {
    ShengSetPmicRebootReason (BR_REBOOT_NORMAL);
  }
  ShengClearDloadAndSdi ();
  ShengWatchdogCall (0x84000009ULL, 0, 0); /* PSCI SYSTEM_RESET */
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
}

/* Single-slot multi-OS cold-reset-proof reboot into stock HyperOS kernel in the SAME active slot:
 *   1. Write 4-byte one-shot magic ("SHKY" = 0x594B4853) to PMK8550 SDAM2 (PPID=0x085,
 *      bytes 0x70..0x73) via SPMI Arbiter v7 and verify readback.
 *      Hardware-verified 100% survival across cold PSCI_SYSTEM_RESET (zero DRAM loss,
 *      zero PSCI_SYSTEM_RESET2 warm-reset hang!).
 *   2. Clear SDAM0 0x71:0x48 reboot-reason (normal boot) and misc BCB ("").
 *   3. Disable SDI + clear TCSR_BOOT_MISC_DETECT (0x01FD9000) and issue cold PSCI_SYSTEM_RESET. */
STATIC VOID
ShengWarmRebootToHyperOs (VOID)
{
  struct br_arbiter Arbiter = {
    (volatile uint32_t *)(UINTN)0x0C400000ULL,
    (volatile uint32_t *)(UINTN)0x0C42D000ULL,
    0
  };
  struct br_found Found;
  if (br_find_ppid (&Arbiter, BR_SDAM2_PPID, &Found) == 0 && Found.owner == Arbiter.ee) {
    uint32_t After = 0;
    int Rc = br_set_dualboot_magic (
               (volatile uint32_t *)(UINTN)0x0C440000ULL,
               (volatile uint32_t *)(UINTN)0x0C500000ULL,
               &Arbiter, Found.apid, BR_DUALBOOT_MAGIC, &After
               );
    DEBUG ((DEBUG_ERROR, "[HYPEROS] SDAM2 0x85:0x70 apid=%d rc=%d magic=0x%08x\n",
            Found.apid, Rc, After));
  } else {
    DEBUG ((DEBUG_ERROR, "[HYPEROS] ERR: PMK8550 SDAM2 (PPID=0x085) not found!\n"));
  }

  ShengSetPmicRebootReason (BR_REBOOT_NORMAL);
  (VOID)ShengWriteMiscBcb ("");
  ShengClearDloadAndSdi ();
  ShengWatchdogCall (0x84000009ULL, 0, 0); /* Cold PSCI 0.2 SYSTEM_RESET */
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
 * before booting Windows/Linux or rebooting to HyperOS. */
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

  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
    gST->ConOut->SetAttribute (gST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
    gST->ConOut->ClearScreen (gST->ConOut);
  }
}

/* Flush either shadow-buffered/direct GOP framebuffer region or PixelBltOnly backing buffer to display. */
STATIC VOID
ShengPresentMenu (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  IN CONST SHARKY_FB              *Fb,
  IN UINT32                       *DirectPixels OPTIONAL,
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
  } else if (DirectPixels != NULL && DirectPixels != Fb->Pixels) {
    /* Double-buffered present: blit completed dirty rectangle from off-screen shadow RAM
     * into live GOP scanout VRAM so the DSI panel never scans a mid-redraw frame. */
    UINTN RowBytes = (UINTN)W * sizeof (UINT32);
    for (INT32 Py = Y0; Py < Y0 + H; Py++) {
      UINTN Off = (UINTN)Py * (UINTN)Fb->Stride + (UINTN)X0;
      CopyMem (DirectPixels + Off, Fb->Pixels + Off, RowBytes);
    }
    UINT8 *StartAddr = (UINT8 *)(DirectPixels + (UINTN)Y0 * (UINTN)Fb->Stride);
    UINTN  FlushBytes = (UINTN)H * (UINTN)Fb->Stride * sizeof (UINT32);
    WriteBackDataCacheRange (StartAddr, FlushBytes);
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

/* Switch ALL raw 4K UFS LUNs + UFS hardware bBootLunEn (1=A, 2=B) to TargetSlot
 * using 1:1 Qualcomm SM8550 ABL / bootctrl PartitionTypeGUID + A/B attribute semantics. */
STATIC VOID
ShengSwitchActiveSlotAllLuns (
  IN EFI_HANDLE  *Handles,
  IN UINTN        HandleCount,
  IN SHARKY_SLOT  TargetSlot
  )
{
  if (Handles == NULL || HandleCount == 0 || (TargetSlot != SharkySlotA && TargetSlot != SharkySlotB)) {
    return;
  }
  UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
  UINT8 *PrimHdr = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *BakHdr  = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *Entries = AllocateZeroPool (EntriesBufSz);
  if (PrimHdr != NULL && BakHdr != NULL && Entries != NULL) {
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

      (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries);
      (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr);
      if (BakValid) {
        (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, BakPelba, EntryBytes, Entries);
        (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, AltLba, SHARKY_GPT_SECTOR_SIZE, BakHdr);
      }
      BlkIo->FlushBlocks (BlkIo);
    }
    (VOID)ShengSetUfsBootLun (TargetSlot);
  }
  if (PrimHdr != NULL) { FreePool (PrimHdr); }
  if (BakHdr != NULL)  { FreePool (BakHdr); }
  if (Entries != NULL) { FreePool (Entries); }
}

/* Complete legacy dual-slot -> single-slot migration automatically if active slot holds
 * standalone UEFI-sheng and inactive slot has just been patched to Single-Slot Dualboot. */
STATIC VOID
ShengAutoMigrateLegacyToDualbootSlot (VOID)
{
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) ||
      Handles == NULL || HandleCount == 0) {
    return;
  }

  UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
  UINT8 *PrimHdr    = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *BootHdrBuf = AllocateZeroPool (2U * SHARKY_GPT_SECTOR_SIZE);
  UINT8 *Entries    = AllocateZeroPool (EntriesBufSz);
  SHARKY_SLOT MigrateTarget = SharkySlotNone;

  if (PrimHdr != NULL && BootHdrBuf != NULL && Entries != NULL) {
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
      MigrateTarget = SharkyShouldAutoMigrateToDualbootSlot (ActiveSlot, KindA, KindB);
      break;
    }
  }

  if (PrimHdr != NULL)    { FreePool (PrimHdr); }
  if (BootHdrBuf != NULL) { FreePool (BootHdrBuf); }
  if (Entries != NULL)    { FreePool (Entries); }

  if (MigrateTarget == SharkySlotA || MigrateTarget == SharkySlotB) {
    DEBUG ((DEBUG_ERROR, "[MIGRATE] Legacy UEFI active + Single-Slot Dualboot on slot_%a -> switching active slot & rebooting!\n",
            (MigrateTarget == SharkySlotA) ? "a" : "b"));
    ShengClearScreenToBlack (NULL);
    ShengSwitchActiveSlotAllLuns (Handles, HandleCount, MigrateTarget);
    FreePool (Handles);
    ShengBcbReboot ("");
    for (;;) { gBS->Stall (1000000); }
  }
  FreePool (Handles);
}

/* Probe UFS LUN 4 boot_a / boot_b to determine active slot, image kinds, and header os_version. */
STATIC VOID
ShengProbeBootSlots (
  OUT SHARKY_SLOT            *OutActiveSlot,
  OUT SHARKY_BOOTIMG_KIND    *OutKindA,
  OUT SHARKY_BOOTIMG_KIND    *OutKindB,
  OUT UINT32                 *OutOsVerA,
  OUT UINT32                 *OutOsVerB,
  OUT SHARKY_SWITCH_DECISION *OutDecision,
  OUT UINT32                 *OutOsVersion
  )
{
  if (OutActiveSlot != NULL) { *OutActiveSlot = SharkySlotNone; }
  if (OutKindA != NULL)      { *OutKindA      = SharkyBootImgUnknown; }
  if (OutKindB != NULL)      { *OutKindB      = SharkyBootImgUnknown; }
  if (OutOsVerA != NULL)     { *OutOsVerA     = 0U; }
  if (OutOsVerB != NULL)     { *OutOsVerB     = 0U; }
  if (OutDecision != NULL)   { *OutDecision   = SharkySwitchNoAction; }
  if (OutOsVersion != NULL)  { *OutOsVersion  = 0U; }

  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) ||
      Handles == NULL || HandleCount == 0) {
    return;
  }

  UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
  UINT8 *PrimHdr    = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *BootHdrA   = AllocateZeroPool (2U * SHARKY_GPT_SECTOR_SIZE);
  UINT8 *BootHdrB   = AllocateZeroPool (2U * SHARKY_GPT_SECTOR_SIZE);
  UINT8 *Entries    = AllocateZeroPool (EntriesBufSz);

  if (PrimHdr != NULL && BootHdrA != NULL && BootHdrB != NULL && Entries != NULL) {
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
      UINT32 OsVerA = 0U, OsVerB = 0U;

      if (BootA.StartLba > 0ULL && BootA.StartLba + 1ULL <= BlkIo->Media->LastBlock &&
          !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, BootA.StartLba, 2U * SHARKY_GPT_SECTOR_SIZE, BootHdrA))) {
        KindA  = SharkyClassifyBootImage (BootHdrA, BootHdrA + SHARKY_GPT_SECTOR_SIZE);
        OsVerA = SharkyReadLe32 (BootHdrA + 16U);
      }
      if (BootB.StartLba > 0ULL && BootB.StartLba + 1ULL <= BlkIo->Media->LastBlock &&
          !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, BootB.StartLba, 2U * SHARKY_GPT_SECTOR_SIZE, BootHdrB))) {
        KindB  = SharkyClassifyBootImage (BootHdrB, BootHdrB + SHARKY_GPT_SECTOR_SIZE);
        OsVerB = SharkyReadLe32 (BootHdrB + 16U);
      }

      SHARKY_SWITCH_DECISION Dec = SharkyDecideHyperOsSlotSwitch (ActiveSlot, KindA, KindB);
      if (OutActiveSlot != NULL) { *OutActiveSlot = ActiveSlot; }
      if (OutKindA != NULL)      { *OutKindA      = KindA; }
      if (OutKindB != NULL)      { *OutKindB      = KindB; }
      if (OutOsVerA != NULL)     { *OutOsVerA     = OsVerA; }
      if (OutOsVerB != NULL)     { *OutOsVerB     = OsVerB; }
      if (OutDecision != NULL)   { *OutDecision   = Dec; }
      if (OutOsVersion != NULL) {
        if (Dec == SharkySwitchToSlotA || (ActiveSlot == SharkySlotA && (Dec == SharkySwitchWarmDualboot || Dec == SharkySwitchAlreadyHyperOs))) {
          *OutOsVersion = OsVerA;
        } else if (Dec == SharkySwitchToSlotB || (ActiveSlot == SharkySlotB && (Dec == SharkySwitchWarmDualboot || Dec == SharkySwitchAlreadyHyperOs))) {
          *OutOsVersion = OsVerB;
        }
      }
      break;
    }
  }

  if (PrimHdr != NULL)  { FreePool (PrimHdr); }
  if (BootHdrA != NULL) { FreePool (BootHdrA); }
  if (BootHdrB != NULL) { FreePool (BootHdrB); }
  if (Entries != NULL)  { FreePool (Entries); }
  FreePool (Handles);
}

/* Reliable slot-based OS boot (HyperOS / Android / Linux on Slot A or Slot B):
 *   - Same-slot BootShim.Dualboot -> PMK8550 SDAM2 "SHKY" + cold reset (ZERO GPT/UFS writes!)
 *   - Cross-slot BootShim.Dualboot -> 1:1 Qualcomm ABL GPT TypeGUID/Attr swap + UFS bBootLunEn
 *     + PMK8550 SDAM2 "SHKY" + cold reset (enters target OS directly in ONE reboot!)
 *   - Plain stock/unpatched slot -> 1:1 Qualcomm ABL slot switch + cold reset */
STATIC VOID
ShengBootSlot (IN SHARKY_SLOT TargetSlot)
{
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  BOOLEAN     UseWarmDualboot = FALSE;

  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) &&
      Handles != NULL && HandleCount > 0) {
    UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
    UINT8 *PrimHdr    = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
    UINT8 *BootHdrBuf = AllocateZeroPool (2U * SHARKY_GPT_SECTOR_SIZE);
    UINT8 *Entries    = AllocateZeroPool (EntriesBufSz);

    if (PrimHdr != NULL && BootHdrBuf != NULL && Entries != NULL) {
      SHARKY_SWITCH_DECISION Decision = SharkySwitchNoAction;
      UINT32 SetSdam2Magic = 0U;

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

        Decision = SharkyDecideTargetSlotBoot (ActiveSlot, KindA, KindB, TargetSlot, &SetSdam2Magic);
        DEBUG ((DEBUG_ERROR, "[SLOT] LUN[%u] active=%a target=%a boot_a=%u boot_b=%u decision=%u sdam2=%u\n",
                (UINT32)I,
                (ActiveSlot == SharkySlotA) ? "a" : ((ActiveSlot == SharkySlotB) ? "b" : "?"),
                (TargetSlot == SharkySlotA) ? "a" : ((TargetSlot == SharkySlotB) ? "b" : "auto"),
                (UINT32)KindA, (UINT32)KindB, (UINT32)Decision, SetSdam2Magic));
        break;
      }

      if (SetSdam2Magic != 0U) {
        UseWarmDualboot = TRUE;
      }
      if (Decision == SharkySwitchToSlotA || Decision == SharkySwitchToSlotB) {
        SHARKY_SLOT SwitchTarget = (Decision == SharkySwitchToSlotA) ? SharkySlotA : SharkySlotB;
        ShengSwitchActiveSlotAllLuns (Handles, HandleCount, SwitchTarget);
      }
    }

    if (PrimHdr != NULL)    { FreePool (PrimHdr); }
    if (BootHdrBuf != NULL) { FreePool (BootHdrBuf); }
    if (Entries != NULL)    { FreePool (Entries); }
    FreePool (Handles);
  }

  if (UseWarmDualboot) {
    ShengWarmRebootToHyperOs ();
  } else {
    ShengBcbReboot ("");
  }
  for (;;) {
    gBS->Stall (1000000);
  }
}

/* Auto-refresh active UEFI/Dualboot slot GPT attributes (tries_remaining=7, successful=1)
 * before booting Windows/Linux so ABL never marks the active slot unbootable after 7 boots. */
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
      }
      break;
    }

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

        (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries);
        (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr);
        if (BakValid) {
          (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, BakPelba, EntryBytes, Entries);
          (VOID)BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, AltLba, SHARKY_GPT_SECTOR_SIZE, BakHdr);
        }
        BlkIo->FlushBlocks (BlkIo);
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

/* ---------- Dynamic Multi-OS Discovery ---------- */

typedef enum {
  SharkyActionEfi       = 0,
  SharkyActionHyperOs   = 1,
  SharkyActionFastboot  = 2,
  SharkyActionMacOs     = 3,
  SharkyActionHarmonyOs = 4
} SHARKY_ENTRY_ACTION;

typedef struct {
  SHARKY_ENTRY_ACTION Action;
  SHARKY_SLOT         TargetSlot;
  CHAR8               Label[SHARKY_MENU_LABEL_MAX];
  EFI_HANDLE          FsHandle;
  UINT32              FsIndex;
  CHAR16              EfiPath[SHARKY_CFG_PATH_CAP];
  CHAR8               EfiPathAscii[SHARKY_CFG_PATH_CAP];
} SHARKY_MENU_ITEM;

typedef struct {
  CHAR8 Label[SHARKY_MENU_LABEL_MAX];
  CHAR8 EfiPath[SHARKY_CFG_PATH_CAP];
} SHARKY_NVRAM_HINT;

STATIC VOID
ShengUtf16ToAscii (IN CONST CHAR16 *Src, OUT CHAR8 *Dst, IN UINTN DstCap)
{
  if (Dst == NULL || DstCap == 0) { return; }
  UINTN I = 0;
  if (Src != NULL) {
    while (Src[I] != L'\0' && I + 1 < DstCap) {
      CHAR16 Ch = Src[I];
      Dst[I] = (Ch >= 0x20 && Ch <= 0x7E) ? (CHAR8)Ch : '?';
      I++;
    }
  }
  Dst[I] = '\0';
}

STATIC VOID
ShengAsciiToUtf16 (IN CONST CHAR8 *Src, OUT CHAR16 *Dst, IN UINTN DstCap)
{
  if (Dst == NULL || DstCap == 0) { return; }
  UINTN I = 0;
  if (Src != NULL) {
    while (Src[I] != '\0' && I + 1 < DstCap) {
      Dst[I] = (CHAR16)(UINT8)Src[I];
      I++;
    }
  }
  Dst[I] = L'\0';
}

STATIC BOOLEAN
ShengFileExistsOnRoot (IN EFI_FILE_PROTOCOL *Root, IN CONST CHAR16 *Path)
{
  EFI_FILE_PROTOCOL *File = NULL;
  if (Root == NULL || Path == NULL || Path[0] == L'\0') { return FALSE; }
  if (!EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0))) {
    File->Close (File);
    return TRUE;
  }
  return FALSE;
}

STATIC UINTN
ShengReadSmallFile (IN EFI_FILE_PROTOCOL *Root, IN CONST CHAR16 *Path, OUT UINT8 *Buf, IN UINTN MaxBytes)
{
  EFI_FILE_PROTOCOL *File = NULL;
  if (Root == NULL || Path == NULL || Buf == NULL || MaxBytes == 0) { return 0; }
  if (EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0))) {
    return 0;
  }
  UINTN ReadSz = MaxBytes;
  EFI_STATUS St = File->Read (File, &ReadSz, Buf);
  File->Close (File);
  return EFI_ERROR (St) ? 0 : ReadSz;
}

/* Read UEFI NVRAM BootOrder + Boot#### descriptions & file paths as dynamic label hints. */
STATIC UINT32
ShengLoadNvramBootHints (OUT SHARKY_NVRAM_HINT *Hints, IN UINT32 MaxHints)
{
  if (Hints == NULL || MaxHints == 0 || gRT == NULL) { return 0U; }
  UINT16 BootOrder[32];
  UINTN  OrderSz = sizeof (BootOrder);
  if (EFI_ERROR (gRT->GetVariable (L"BootOrder", &gEfiGlobalVariableGuid, NULL, &OrderSz, BootOrder))) {
    return 0U;
  }
  UINTN OrderCount = OrderSz / sizeof (UINT16);
  UINT32 Found = 0U;
  UINT8 *OptBuf = AllocatePool (2048);
  if (OptBuf == NULL) { return 0U; }

  for (UINTN I = 0; I < OrderCount && Found < MaxHints; I++) {
    CHAR16 VarName[16];
    UnicodeSPrint (VarName, sizeof (VarName), L"Boot%04X", BootOrder[I]);
    UINTN OptSz = 2048;
    if (EFI_ERROR (gRT->GetVariable (VarName, &gEfiGlobalVariableGuid, NULL, &OptSz, OptBuf)) || OptSz < 10) {
      continue;
    }
    UINT16 FpLen = *(UINT16 *)(OptBuf + 4);
    CONST CHAR16 *Desc = (CONST CHAR16 *)(OptBuf + 6);
    UINTN DescChars = 0;
    while ((6 + (DescChars + 1) * 2) <= OptSz && Desc[DescChars] != L'\0') {
      DescChars++;
    }
    UINTN DpOff = 6 + (DescChars + 1) * 2;
    if (DescChars == 0 || DpOff + FpLen > OptSz) {
      continue;
    }
    /* Walk EFI_DEVICE_PATH nodes looking for MEDIA_FILEPATH_DP (Type=4, SubType=4) */
    UINTN Pos = DpOff;
    UINTN End = DpOff + FpLen;
    while (Pos + 4 <= End) {
      UINT8  Type = OptBuf[Pos + 0];
      UINT8  Sub  = OptBuf[Pos + 1];
      UINT16 Len  = *(UINT16 *)(OptBuf + Pos + 2);
      if (Len < 4 || Pos + Len > End || Type == 0x7F) {
        break;
      }
      if (Type == 4 && Sub == 4 && Len > 6) {
        ShengUtf16ToAscii (Desc, Hints[Found].Label, sizeof (Hints[Found].Label));
        ShengUtf16ToAscii ((CONST CHAR16 *)(OptBuf + Pos + 4), Hints[Found].EfiPath, sizeof (Hints[Found].EfiPath));
        if (Hints[Found].Label[0] != '\0' && Hints[Found].EfiPath[0] != '\0') {
          Found++;
        }
        break;
      }
      Pos += Len;
    }
  }
  FreePool (OptBuf);
  return Found;
}

STATIC CONST CHAR8 *
ShengFindNvramLabelForPath (IN CONST SHARKY_NVRAM_HINT *Hints, IN UINT32 HintCount, IN CONST CHAR8 *EfiPath)
{
  for (UINT32 I = 0; I < HintCount; I++) {
    CONST CHAR8 *Hp = Hints[I].EfiPath;
    CONST CHAR8 *Ep = EfiPath;
    if (Hp[0] == '\\') { Hp++; }
    if (Ep[0] == '\\') { Ep++; }
    if (SharkyStrCaseEq (Hp, Ep)) {
      return Hints[I].Label;
    }
  }
  return NULL;
}

STATIC BOOLEAN
ShengHasEfiPathAlready (IN CONST SHARKY_MENU_ITEM *Items, IN UINT32 Count, IN CONST CHAR8 *EfiPath)
{
  CONST CHAR8 *Ep = (EfiPath[0] == '\\') ? (EfiPath + 1) : EfiPath;
  for (UINT32 I = 0; I < Count; I++) {
    if (Items[I].Action != SharkyActionEfi) { continue; }
    CONST CHAR8 *Ip = (Items[I].EfiPathAscii[0] == '\\') ? (Items[I].EfiPathAscii + 1) : Items[I].EfiPathAscii;
    if (SharkyStrCaseEq (Ip, Ep)) {
      return TRUE;
    }
  }
  return FALSE;
}

STATIC VOID
ShengAddEfiEntry (
  IN OUT SHARKY_MENU_ITEM *Items,
  IN OUT UINT32           *Count,
  IN     UINT32            MaxItems,
  IN     EFI_HANDLE        FsHandle,
  IN     UINT32            FsIndex,
  IN     CONST CHAR8      *Label,
  IN     CONST CHAR8      *EfiPathAscii
  )
{
  if (*Count >= MaxItems || Label == NULL || Label[0] == '\0' || EfiPathAscii == NULL || EfiPathAscii[0] == '\0') {
    return;
  }
  if (ShengHasEfiPathAlready (Items, *Count, EfiPathAscii)) {
    return;
  }
  SHARKY_MENU_ITEM *It = &Items[*Count];
  ZeroMem (It, sizeof (*It));
  It->Action   = SharkyActionEfi;
  It->FsHandle = FsHandle;
  It->FsIndex  = FsIndex;
  SharkyCopyLabel (It->Label, sizeof (It->Label), Label);
  SharkyStrCopy (It->EfiPathAscii, sizeof (It->EfiPathAscii), EfiPathAscii);
  ShengAsciiToUtf16 (EfiPathAscii, It->EfiPath, SHARKY_CFG_PATH_CAP);
  (*Count)++;
}

/* Score candidate .efi binary names inside \EFI\<Vendor>\ (higher = better primary bootloader). */
STATIC UINT32
ShengScoreEfiBinary (IN CONST CHAR8 *Name)
{
  if (!SharkyStrEndsWithCase (Name, ".efi")) { return 0U; }
  /* Skip helper/fallback/memory-test utilities */
  if (SharkyStrCaseEq (Name, "fbaa64.efi") || SharkyStrCaseEq (Name, "mmaa64.efi") ||
      SharkyStrCaseContains (Name, "memtest") || SharkyStrCaseContains (Name, "bootmgr")) {
    return 0U;
  }
  if (SharkyStrCaseEq (Name, "bootmgfw.efi"))         { return 100U; }
  if (SharkyStrCaseEq (Name, "shimaa64.efi"))         { return 90U; }
  if (SharkyStrCaseEq (Name, "grubaa64.efi"))         { return 85U; }
  if (SharkyStrCaseEq (Name, "systemd-bootaa64.efi")) { return 80U; }
  if (SharkyStrCaseEq (Name, "refind_aa64.efi"))      { return 75U; }
  if (SharkyStrCaseEq (Name, "bootaa64.efi"))         { return 70U; }
  if (SharkyStrCaseContains (Name, "grub"))           { return 60U; }
  if (SharkyStrCaseContains (Name, "shim"))           { return 55U; }
  return 20U;
}

/* Find the best primary .efi file inside an open directory handle. */
STATIC BOOLEAN
ShengFindBestEfiInDir (IN EFI_FILE_PROTOCOL *Dir, OUT CHAR8 *OutFileName, IN UINT32 Cap)
{
  if (Dir == NULL || OutFileName == NULL || Cap == 0) { return FALSE; }
  OutFileName[0] = '\0';
  UINT32 BestScore = 0U;
  UINTN  InfoCap = 512;
  UINT8 *InfoBuf = AllocatePool (InfoCap);
  if (InfoBuf == NULL) { return FALSE; }

  for (UINT32 Guard = 0; Guard < 64U; Guard++) {
    UINTN Sz = InfoCap;
    EFI_STATUS St = Dir->Read (Dir, &Sz, InfoBuf);
    if (EFI_ERROR (St) || Sz == 0) { break; }
    EFI_FILE_INFO *Info = (EFI_FILE_INFO *)InfoBuf;
    if ((Info->Attribute & EFI_FILE_DIRECTORY) != 0) { continue; }
    CHAR8 Name[64];
    ShengUtf16ToAscii (Info->FileName, Name, sizeof (Name));
    UINT32 Score = ShengScoreEfiBinary (Name);
    if (Score > BestScore) {
      BestScore = Score;
      SharkyStrCopy (OutFileName, Cap, Name);
    }
  }
  FreePool (InfoBuf);
  return (BestScore > 0U);
}

/* Full-screen GOP Sharky Boot Menu using dynamic Inter ASCII labels. */
STATIC UINT32
ShengShowDynamicBootMenu (
  IN CONST SHARKY_MENU_ITEM *Items,
  IN UINT32                  ItemCount,
  IN UINT32                  DefaultIndex,
  IN UINT32                  TimeoutSec,
  IN BOOLEAN                 AutoBootImmediate
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = ShengLocateGop ();
  if (ItemCount == 0U) {
    ShengClearScreenToBlack (Gop);
    return 0U;
  }
  if (DefaultIndex >= ItemCount) {
    DefaultIndex = 0U;
  }
  if (AutoBootImmediate) {
    ShengClearScreenToBlack (Gop);
    return DefaultIndex;
  }

  CONST CHAR8 *LabelPtrs[SHARKY_MENU_MAX_ITEMS];
  for (UINT32 I = 0U; I < ItemCount && I < SHARKY_MENU_MAX_ITEMS; I++) {
    LabelPtrs[I] = Items[I].Label;
  }

  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
  }

  for (UINTN Drain = 0; Drain < 16; Drain++) {
    EFI_INPUT_KEY Junk;
    if (!ShengPollKey (&Junk)) { break; }
  }

  SHARKY_FB Fb;
  ZeroMem (&Fb, sizeof (Fb));
  BOOLEAN UseGop = FALSE;
  BOOLEAN UseBltOnly = FALSE;
  UINT32 *BltBuf = NULL;
  UINT32 *DirectPixels = NULL;

  if (Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL &&
      Gop->Mode->Info->HorizontalResolution > 0 && Gop->Mode->Info->VerticalResolution > 0) {
    UINT32 Width  = Gop->Mode->Info->HorizontalResolution;
    UINT32 Height = Gop->Mode->Info->VerticalResolution;
    UINT32 Stride = Gop->Mode->Info->PixelsPerScanLine;
    if (Stride < Width) { Stride = Width; }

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
      DirectPixels = (UINT32 *)(UINTN)Gop->Mode->FrameBufferBase;
      /* Prefer an off-screen RAM shadow buffer so redraws never tear/flicker on live scanout VRAM. */
      BltBuf    = AllocatePool ((UINTN)Height * (UINTN)Stride * sizeof (UINT32));
      Fb.Pixels = (BltBuf != NULL) ? BltBuf : DirectPixels;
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

  UINT32  Selected = DefaultIndex;
  BOOLEAN Countdown = (TimeoutSec > 0U);
  UINT32  ElapsedSlices = 0U;
  UINT32  TotalSlices = TimeoutSec * 20U; /* 50ms per slice */
  SHARKY_MENU_LAYOUT Layout;
  ZeroMem (&Layout, sizeof (Layout));

  if (UseGop) {
    SharkyMenuRenderDynamic (&Fb, ItemCount, LabelPtrs, Selected, Countdown ? 1000U : 0U, &Layout);
    ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, NULL);
  } else if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    Print (L"\r\n  Sharky Boot Menu\r\n\r\n");
    for (UINT32 I = 0U; I < ItemCount; I++) {
      Print (L"  %s %a\r\n", (I == Selected) ? L">" : L" ", Items[I].Label);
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
          ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, &Layout.CardsBounds);
        } else if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
          Print (L"\r\n  Sharky Boot Menu\r\n\r\n");
          for (UINT32 I = 0U; I < ItemCount; I++) {
            Print (L"  %s %a\r\n", (I == Selected) ? L">" : L" ", Items[I].Label);
          }
        }
      }
    }

    gBS->Stall (50000);

    if (Countdown) {
      ElapsedSlices++;
      if (ElapsedSlices >= TotalSlices) {
        goto chosen;
      }
      if (UseGop && ((ElapsedSlices & 1U) == 0U)) {
        UINT32 ProgPermille = ((TotalSlices - ElapsedSlices) * 1000U) / TotalSlices;
        SHARKY_RECT HairDirty;
        SharkyMenuUpdateHairline (&Fb, &Layout, Selected, ProgPermille, &HairDirty);
        ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, &HairDirty);
      }
    }
  }

chosen:
  if (BltBuf != NULL) {
    FreePool (BltBuf);
    BltBuf = NULL;
  }

  ShengClearScreenToBlack (Gop);
  return Selected;
}

STATIC UINTN
ShengCountProtocol (IN EFI_GUID *Guid)
{
  UINTN       Count = 0;
  EFI_HANDLE  *Handles = NULL;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, Guid, NULL, &Count, &Handles))) {
    if (Handles != NULL) { FreePool (Handles); }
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
ShengInvokeWindowsPrep (VOID)
{
  EFI_GUID                    PrepGuid = SHENG_WINDOWS_PREP_PROTOCOL_GUID;
  SHENG_WINDOWS_PREP_PROTOCOL *WinPrep = NULL;
  EFI_STATUS                  Status;
  Status = gBS->LocateProtocol (&PrepGuid, NULL, (VOID **)&WinPrep);
  if (!EFI_ERROR (Status) && WinPrep != NULL && WinPrep->PrepareForWindows != NULL) {
    Status = WinPrep->PrepareForWindows (WinPrep);
    DEBUG ((DEBUG_ERROR, "[WIN] Deferred ShengWindowsPrep -> %r\n", Status));
  } else {
    DEBUG ((DEBUG_ERROR, "[WIN] WARN: ShengWindowsPrep protocol not found (%r)\n", Status));
  }
}

STATIC EFI_STATUS
ShengReadFileLowRam (
  IN  EFI_FILE_PROTOCOL  *Root,
  IN  CONST CHAR16       *Path,
  IN  UINTN               Limit,
  OUT VOID              **OutBuf,
  OUT UINTN              *OutSize,
  OUT UINTN              *OutPages
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *File = NULL;
  EFI_FILE_INFO      *Info = NULL;
  UINTN              InfoSz = 0, FileSz = 0, Pages = 0;
  VOID               *Buf   = NULL;

  *OutBuf = NULL; *OutSize = 0; *OutPages = 0;
  Status = Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) { return Status; }
  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSz, NULL);
  if (Status != EFI_BUFFER_TOO_SMALL) { goto Done; }
  Info = AllocatePool (InfoSz);
  if (Info == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSz, Info);
  if (EFI_ERROR (Status)) { goto Done; }
  if ((Info->Attribute & EFI_FILE_DIRECTORY) != 0 || Info->FileSize == 0 || Info->FileSize > Limit) {
    Status = EFI_BAD_BUFFER_SIZE;
    goto Done;
  }
  FileSz = (UINTN)Info->FileSize;
  Pages  = EFI_SIZE_TO_PAGES (FileSz);
  EFI_PHYSICAL_ADDRESS LowAddr = 0xFFFFFFFFULL;
  if (!EFI_ERROR (gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesData, Pages, &LowAddr))) {
    Buf = (VOID *)(UINTN)LowAddr;
  } else {
    Pages = 0;
    Buf = AllocatePool (FileSz);
    if (Buf == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  }
  UINTN Actual = FileSz;
  Status = File->Read (File, &Actual, Buf);
  if (!EFI_ERROR (Status) && Actual != FileSz) { Status = EFI_DEVICE_ERROR; }
Done:
  if (Info != NULL) { FreePool (Info); }
  if (File != NULL) { File->Close (File); }
  if (EFI_ERROR (Status)) {
    if (Buf != NULL) {
      if (Pages != 0) { gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)Buf, Pages); }
      else { FreePool (Buf); }
    }
    return Status;
  }
  *OutBuf = Buf; *OutSize = FileSz; *OutPages = Pages;
  return EFI_SUCCESS;
}

STATIC VOID
ShengBootMacOs (
  IN EFI_HANDLE                 FsHandle,
  IN UINT32                     FsIndex,
  IN CONST SHARKY_UNIXNU_ENTRY *Entry,
  IN UINTN                      UfsCount,
  IN UINTN                      BlkCount
  )
{
  EFI_STATUS                       Status;
  UNIXNU_LOADER_PROTOCOL           *Loader = NULL;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs     = NULL;
  EFI_FILE_PROTOCOL                *Root   = NULL;
  VOID                             *Initrd = NULL;
  UINTN                            InitrdSz = 0, InitrdPages = 0;
  CHAR16                           *KernelW = NULL;
  CHAR16                           *ArgsW   = NULL;

  if (FsHandle == NULL || Entry == NULL || !Entry->Valid || Entry->KernelPath[0] == '\0') {
    DEBUG ((DEBUG_ERROR, "[MACOS] ERR: Invalid UniXNU entry\n"));
    return;
  }
  ShengRefreshActiveSlotABootAttrs ();
  Status = gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Loader);
  if (EFI_ERROR (Status) || Loader == NULL || Loader->Boot == NULL) {
    DEBUG ((DEBUG_ERROR, "[MACOS] ERR: DarwinBoot not installed: %r\n", Status));
    gBS->Stall (15000000);
    return;
  }
  Status = gBS->HandleProtocol (FsHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status) || Fs == NULL || EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) {
    DEBUG ((DEBUG_ERROR, "[MACOS] ERR: OpenVolume failed: %r\n", Status));
    gBS->Stall (15000000);
    return;
  }
  KernelW = AllocateZeroPool (SHARKY_CFG_PATH_CAP * sizeof (CHAR16));
  ArgsW   = AllocateZeroPool (SHARKY_UNIXNU_ARGS_CAP * sizeof (CHAR16));
  if (KernelW == NULL || ArgsW == NULL) { goto Fail; }
  ShengAsciiToUtf16 (Entry->KernelPath, KernelW, SHARKY_CFG_PATH_CAP);
  ShengAsciiToUtf16 (Entry->Args, ArgsW, SHARKY_UNIXNU_ARGS_CAP);
  if (Entry->InitrdPath[0] != '\0') {
    CHAR16 InitrdW[SHARKY_CFG_PATH_CAP];
    ShengAsciiToUtf16 (Entry->InitrdPath, InitrdW, SHARKY_CFG_PATH_CAP);
    Status = ShengReadFileLowRam (Root, InitrdW, SIZE_128MB, &Initrd, &InitrdSz, &InitrdPages);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[MACOS] ERR: Failed reading initrd %s: %r\n", InitrdW, Status));
      goto Fail;
    }
  }
#if defined(SHENG_FASTBOOT_TEST_BUILD)
  (VOID)ShengWriteMiscBcb ("bootonce-bootloader");
#endif
  ShengFlushLogs (Root, FsIndex, KernelW, UfsCount, BlkCount);
  Root->Close (Root);
  Root = NULL;
  ShengClearScreenToBlack (NULL);
  UNIXNU_LOADER_BOOT_REQUEST Request;
  ZeroMem (&Request, sizeof (Request));
  Request.Volume     = FsHandle;
  Request.KernelPath = KernelW;
  Request.BootArgs   = (ArgsW[0] != L'\0') ? ArgsW : NULL;
  Request.Ramdisk    = Initrd;
  Request.RamdiskSize = InitrdSz;
  DEBUG ((DEBUG_ERROR, "[MACOS] Invoking DarwinBoot->Boot(%s)...\n", KernelW));
  Status = Loader->Boot (Loader, &Request);
  DEBUG ((DEBUG_ERROR, "[MACOS] ERR: DarwinBoot->Boot returned %r\n", Status));
Fail:
  if (Root != NULL) { Root->Close (Root); }
  if (Initrd != NULL) {
    if (InitrdPages != 0) { gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)Initrd, InitrdPages); }
    else { FreePool (Initrd); }
  }
  if (KernelW != NULL) { FreePool (KernelW); }
  if (ArgsW != NULL)   { FreePool (ArgsW); }
#if defined(SHENG_FASTBOOT_TEST_BUILD)
  ShengBcbReboot ("bootonce-bootloader");
#endif
  gBS->Stall (15000000);
}

STATIC inline UINT32
ShengLinMmioRead32 (IN UINTN Addr)
{
  UINT32 Val = *(volatile UINT32 *)Addr;
  __asm__ volatile ("dsb sy" ::: "memory");
  return Val;
}

STATIC inline VOID
ShengLinMmioWrite32 (IN UINTN Addr, IN UINT32 Val)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  *(volatile UINT32 *)Addr = Val;
  __asm__ volatile ("dsb sy" ::: "memory");
}

/* Pre-ExitBootServices SM8550/sheng handoff for direct ARM64 Linux / HarmonyOS boot
 * (matches DarwinShengPreEbsHandoff in DarwinBoot.c 1:1):
 *   1. Drain and stop UFSHCI transfer/task rings while keeping HCE=1 so the
 *      UniPro/M-PHY link stays alive for Linux ufshcd.
 *   2. Detach UFS stream ID 0x0060 from apps_smmu while strictly preserving
 *      MDSS display streams so Linux claims UFS SMMU cleanly with zero conflict. */
STATIC VOID
ShengLinuxPreEbsHandoff (VOID)
{
  CONST UINTN UfsBase  = 0x01D84000ULL;
  CONST UINTN SmmuBase = 0x15000000ULL;
  UINT32      Hce;
  UINT32      Wait;
  UINT32      Is;
  UINT32      Idr0;
  UINT32      Idr1;
  UINT32      SmrCount;
  UINT32      Banks;
  UINT32      Detached = 0U;

  Hce = ShengLinMmioRead32 (UfsBase + 0x34U);
  if ((Hce & 1U) != 0U) {
    for (Wait = 0U; Wait < 500U; Wait++) {
      if ((ShengLinMmioRead32 (UfsBase + 0x58U) == 0U) &&
          (ShengLinMmioRead32 (UfsBase + 0x78U) == 0U)) {
        break;
      }
      gBS->Stall (100);
    }
    ShengLinMmioWrite32 (UfsBase + 0x24U, 0U); /* IE = 0 */
    ShengLinMmioWrite32 (UfsBase + 0x60U, 0U); /* UTRLRSR = 0 */
    ShengLinMmioWrite32 (UfsBase + 0x80U, 0U); /* UTMRLRSR = 0 */
    for (Wait = 0U; Wait < 200U; Wait++) {
      if (((ShengLinMmioRead32 (UfsBase + 0x60U) & 1U) == 0U) &&
          ((ShengLinMmioRead32 (UfsBase + 0x80U) & 1U) == 0U)) {
        break;
      }
      gBS->Stall (50);
    }
    Is = ShengLinMmioRead32 (UfsBase + 0x20U);
    if (Is != 0U) {
      ShengLinMmioWrite32 (UfsBase + 0x20U, Is);
    }
  }

  Idr0 = ShengLinMmioRead32 (SmmuBase + 0x20U);
  Idr1 = ShengLinMmioRead32 (SmmuBase + 0x24U);
  SmrCount = Idr0 & 0xFFU;
  Banks = Idr1 & 0xFFU;
  if (((Idr0 & (1U << 30)) != 0U) && (SmrCount > 0U) && (SmrCount <= 128U) && (Banks > 0U) && (Banks <= 128U)) {
    STATIC CONST UINT16 MdpStreams[] = { 0x1C00U, 0x1C01U, 0x1C03U, 0x1C04U, 0x2801U, 0x2C01U };
    for (UINT32 Index = 0U; Index < SmrCount; Index++) {
      UINT32 Smr = ShengLinMmioRead32 (SmmuBase + 0x800U + 4U * Index);
      if ((Smr & 0x80000000U) == 0U) { continue; }
      UINT32 Mask = (Smr >> 16) & 0x7FFFU;
      UINT32 Id   = Smr & 0x7FFFU;
      if (((Id ^ 0x0060U) & ~Mask) != 0U) { continue; }

      BOOLEAN HitsMdp = FALSE;
      for (UINTN M = 0U; M < sizeof (MdpStreams) / sizeof (MdpStreams[0]); M++) {
        if (((Id ^ MdpStreams[M]) & ~Mask) == 0U) {
          HitsMdp = TRUE;
          break;
        }
      }
      if (HitsMdp) { continue; }

      ShengLinMmioWrite32 (SmmuBase + 0xC00U + 4U * Index, 0x00020000U); /* S2CR = FAULT */
      ShengLinMmioWrite32 (SmmuBase + 0x800U + 4U * Index, 0U);          /* SMR = invalid */
      Detached++;
    }
    if (Detached > 0U) {
      ShengLinMmioWrite32 (SmmuBase + 0x68U, 0U); /* TLBIALLNSNH */
      ShengLinMmioWrite32 (SmmuBase + 0x70U, 0U); /* TLBGSYNC */
      for (Wait = 0U; Wait < 100000U; Wait++) {
        if ((ShengLinMmioRead32 (SmmuBase + 0x74U) & 1U) == 0U) { break; }
      }
    }
  }

  DEBUG ((DEBUG_ERROR, "[HMOS] pre-EBS handoff hce=0x%x ufs_smmu_detached=%u\n", Hce, Detached));
}

STATIC CONST EFI_GUID mHmosFdtTableGuid = {
  0xb1b621d5, 0xf19c, 0x41a5, { 0x83, 0x0b, 0xd9, 0x15, 0x2c, 0x69, 0xaa, 0xe0 }
};
STATIC CONST EFI_GUID mHmosLoadFile2Guid = {
  0x4006c0c1, 0xfcb3, 0x403e, { 0x99, 0x6d, 0x4a, 0x6c, 0x87, 0x24, 0xe0, 0x6d }
};
STATIC CONST EFI_GUID mHmosDevicePathGuid = {
  0x09576e91, 0x6d3f, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
STATIC CONST EFI_GUID mHmosLoadedImageGuid = {
  0x5b1b31a1, 0x9562, 0x11d2, { 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH       Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} SHENG_INITRD_DEVICE_PATH;
#pragma pack()

STATIC SHENG_INITRD_DEVICE_PATH mHmosInitrdDp = {
  {
    { MEDIA_DEVICE_PATH, MEDIA_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 } },
    /* LINUX_EFI_INITRD_MEDIA_GUID */
    { 0x5568e427, 0x68fc, 0x4f3d, { 0xac, 0x74, 0xca, 0x55, 0x52, 0x31, 0xcc, 0x68 } }
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};

STATIC VOID  *mHmosInitrdBuf  = NULL;
STATIC UINTN  mHmosInitrdSize = 0;

STATIC EFI_STATUS EFIAPI
ShengHmosInitrdLoadFile (
  IN     EFI_LOAD_FILE2_PROTOCOL  *This,
  IN     EFI_DEVICE_PATH_PROTOCOL *FilePath,
  IN     BOOLEAN                   BootPolicy,
  IN OUT UINTN                    *BufferSize,
  IN     VOID                     *Buffer OPTIONAL
  )
{
  (VOID)This;
  (VOID)FilePath;
  if (BootPolicy) {
    return EFI_UNSUPPORTED;
  }
  if (BufferSize == NULL || mHmosInitrdBuf == NULL || mHmosInitrdSize == 0) {
    return EFI_INVALID_PARAMETER;
  }
  if (Buffer == NULL || *BufferSize < mHmosInitrdSize) {
    *BufferSize = mHmosInitrdSize;
    return EFI_BUFFER_TOO_SMALL;
  }
  CopyMem (Buffer, mHmosInitrdBuf, mHmosInitrdSize);
  *BufferSize = mHmosInitrdSize;
  return EFI_SUCCESS;
}

STATIC EFI_LOAD_FILE2_PROTOCOL mHmosInitrdLf2 = {
  ShengHmosInitrdLoadFile
};

STATIC EFI_STATUS
ShengReadFileHandleSize (
  IN  EFI_FILE_PROTOCOL *Root,
  IN  CONST CHAR16      *Path,
  IN  UINTN              MaxBytes,
  OUT EFI_FILE_PROTOCOL **OutFile,
  OUT UINTN             *OutSize
  )
{
  *OutFile = NULL;
  *OutSize = 0;
  EFI_FILE_PROTOCOL *File = NULL;
  EFI_STATUS St = Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (St) || File == NULL) {
    return EFI_ERROR (St) ? St : EFI_NOT_FOUND;
  }
  UINTN InfoSz = 0;
  St = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSz, NULL);
  if (St != EFI_BUFFER_TOO_SMALL || InfoSz == 0) {
    File->Close (File);
    return EFI_LOAD_ERROR;
  }
  EFI_FILE_INFO *Info = AllocatePool (InfoSz);
  if (Info == NULL) {
    File->Close (File);
    return EFI_OUT_OF_RESOURCES;
  }
  St = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSz, Info);
  if (EFI_ERROR (St) || (Info->Attribute & EFI_FILE_DIRECTORY) != 0 ||
      Info->FileSize == 0 || Info->FileSize > MaxBytes) {
    FreePool (Info);
    File->Close (File);
    return EFI_BAD_BUFFER_SIZE;
  }
  *OutFile = File;
  *OutSize = (UINTN)Info->FileSize;
  FreePool (Info);
  return EFI_SUCCESS;
}

STATIC VOID
ShengConsumeOnceInBootCfg (IN EFI_HANDLE CfgFsHandle)
{
  if (CfgFsHandle == NULL) {
    return;
  }
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs   = NULL;
  EFI_FILE_PROTOCOL               *Root = NULL;
  if (EFI_ERROR (gBS->HandleProtocol (CfgFsHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
      Fs == NULL || EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) {
    return;
  }
  UINT8 *InBuf  = AllocatePool (4096);
  UINT8 *OutBuf = AllocatePool (4096);
  if (InBuf != NULL && OutBuf != NULL) {
    UINTN InSz = ShengReadSmallFile (Root, L"\\sharky-boot.cfg", InBuf, 4096);
    if (InSz > 0) {
      UINTN OutPos = 0;
      UINTN Pos    = 0;
      BOOLEAN Removed = FALSE;
      while (Pos < InSz) {
        UINTN LineStart = Pos;
        while (Pos < InSz && InBuf[Pos] != '\n') { Pos++; }
        UINTN LineEnd = Pos;
        UINTN NextPos = (Pos < InSz && InBuf[Pos] == '\n') ? (Pos + 1U) : Pos;

        UINTN TrimStart = LineStart;
        while (TrimStart < LineEnd && (InBuf[TrimStart] == ' ' || InBuf[TrimStart] == '\t')) { TrimStart++; }
        UINTN Eq = TrimStart;
        while (Eq < LineEnd && InBuf[Eq] != '=') { Eq++; }
        BOOLEAN IsOnce = FALSE;
        if (TrimStart < LineEnd && InBuf[TrimStart] != '#' && InBuf[TrimStart] != ';' && Eq < LineEnd) {
          CHAR8 Key[32];
          SharkyTrimSlice ((CONST CHAR8 *)InBuf, TrimStart, Eq, Key, sizeof (Key));
          if (SharkyStrCaseEq (Key, "once")) {
            IsOnce  = TRUE;
            Removed = TRUE;
          }
        }
        if (!IsOnce) {
          UINTN CopyLen = NextPos - LineStart;
          if (OutPos + CopyLen <= 4096U) {
            CopyMem (OutBuf + OutPos, InBuf + LineStart, CopyLen);
            OutPos += CopyLen;
          }
        }
        Pos = NextPos;
      }
      if (Removed) {
        EFI_FILE_PROTOCOL *OldFile = NULL;
        if (!EFI_ERROR (Root->Open (Root, &OldFile, L"\\sharky-boot.cfg", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0)) && OldFile != NULL) {
          (VOID)OldFile->Delete (OldFile);
        }
        EFI_FILE_PROTOCOL *NewFile = NULL;
        if (!EFI_ERROR (Root->Open (Root, &NewFile, L"\\sharky-boot.cfg",
                        EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0)) && NewFile != NULL) {
          UINTN WLen = OutPos;
          (VOID)NewFile->Write (NewFile, &WLen, OutBuf);
          (VOID)NewFile->Flush (NewFile);
          NewFile->Close (NewFile);
        }
      }
    }
  }
  if (InBuf != NULL)  { FreePool (InBuf); }
  if (OutBuf != NULL) { FreePool (OutBuf); }
  Root->Close (Root);
}

/* Direct pure Slot-A boot of HarmonyOS 7 (GKI 5.15.178 ARM64 PE/COFF CONFIG_EFI_STUB)
 * from ESP \EFI\HarmonyOS\, leaving Slot B completely free for Debian 14!
 *   - Buffers Image, hmos.dtb, and initrd.img into RAM before closing ESP
 *   - Exposes DTB via gFdtTableGuid and initrd via LINUX_EFI_INITRD_MEDIA_GUID LoadFile2
 *   - Preserves /chosen/bootargs from hmos.dtb (LoadOptions cleared)
 *   - NEVER invokes ShengWindowsPrep or signals ReadyToBoot */
STATIC VOID
ShengBootHarmonyOs (
  IN EFI_HANDLE FsHandle,
  IN UINT32     FsIndex,
  IN UINTN      UfsCount,
  IN UINTN      BlkCount
  )
{
  EFI_STATUS                       Status;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs           = NULL;
  EFI_FILE_PROTOCOL               *Root         = NULL;
  EFI_FILE_PROTOCOL               *ImgFile      = NULL;
  EFI_FILE_PROTOCOL               *DtbFile      = NULL;
  EFI_FILE_PROTOCOL               *RdFile       = NULL;
  EFI_PHYSICAL_ADDRESS             ImgRaw       = 0;
  UINTN                            ImgPages     = 0;
  UINTN                            ImgSz        = 0;
  EFI_PHYSICAL_ADDRESS             FdtRaw       = 0;
  UINTN                            FdtPages     = 0;
  UINTN                            FdtSz        = 0;
  EFI_PHYSICAL_ADDRESS             RdRaw        = 0;
  UINTN                            RdPages      = 0;
  UINTN                            RdSz         = 0;
  EFI_HANDLE                       InitrdHandle = NULL;
  EFI_HANDLE                       ChildHandle  = NULL;
  EFI_DEVICE_PATH_PROTOCOL        *ImgDp        = NULL;

  ShengRefreshActiveSlotABootAttrs ();

  if (FsHandle == NULL) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Null FsHandle\n"));
    goto Fail;
  }
  Status = gBS->HandleProtocol (FsHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status) || Fs == NULL || EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: OpenVolume failed: %r\n", Status));
    goto Fail;
  }

  /* 1. Read & validate \EFI\HarmonyOS\Image (PE/COFF EFI stub) into RAM */
  Status = ShengReadFileHandleSize (Root, L"\\EFI\\HarmonyOS\\Image", 96U * 1024U * 1024U, &ImgFile, &ImgSz);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Open Image failed: %r\n", Status));
    goto Fail;
  }
  ImgPages = EFI_SIZE_TO_PAGES (ImgSz);
  Status = gBS->AllocatePages (AllocateAnyPages, EfiLoaderData, ImgPages, &ImgRaw);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Allocate Image pages failed: %r\n", Status));
    goto Fail;
  }
  UINTN ImgActual = ImgSz;
  Status = ImgFile->Read (ImgFile, &ImgActual, (VOID *)(UINTN)ImgRaw);
  ImgFile->Close (ImgFile);
  ImgFile = NULL;
  SHARKY_ARM64_IMAGE_INFO ImgInfo;
  if (EFI_ERROR (Status) || ImgActual != ImgSz ||
      !SharkyValidateArm64Image ((CONST UINT8 *)(UINTN)ImgRaw, ImgSz, &ImgInfo)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Read/validate Image failed: %r (%u/%u)\n", Status, (UINT32)ImgActual, (UINT32)ImgSz));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] Image buffered @ 0x%lx (sz=%u)\n", (UINT64)ImgRaw, (UINT32)ImgSz));

  /* 2. Read & validate \EFI\HarmonyOS\hmos.dtb (<= 2 MiB) into RAM */
  Status = ShengReadFileHandleSize (Root, L"\\EFI\\HarmonyOS\\hmos.dtb", (UINTN)SHARKY_ARM64_ALIGN_2MB, &DtbFile, &FdtSz);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Open hmos.dtb failed: %r\n", Status));
    goto Fail;
  }
  FdtPages = EFI_SIZE_TO_PAGES (FdtSz);
  Status = gBS->AllocatePages (AllocateAnyPages, EfiACPIReclaimMemory, FdtPages, &FdtRaw);
  if (EFI_ERROR (Status)) {
    Status = gBS->AllocatePages (AllocateAnyPages, EfiLoaderData, FdtPages, &FdtRaw);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Allocate DTB pages failed: %r\n", Status));
      goto Fail;
    }
  }
  UINTN DtbActual = FdtSz;
  Status = DtbFile->Read (DtbFile, &DtbActual, (VOID *)(UINTN)FdtRaw);
  DtbFile->Close (DtbFile);
  DtbFile = NULL;
  sharky_u32 FdtTotal = 0U;
  if (EFI_ERROR (Status) || DtbActual != FdtSz ||
      !SharkyCheckFdtHeader ((CONST sharky_u8 *)(UINTN)FdtRaw, FdtSz, &FdtTotal)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Invalid hmos.dtb (st=%r sz=%u total=%u)\n", Status, (UINT32)FdtSz, FdtTotal));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] DTB buffered @ 0x%lx (sz=%u total=%u)\n", (UINT64)FdtRaw, (UINT32)FdtSz, FdtTotal));

  /* 3. Read \EFI\HarmonyOS\initrd.img (<= 192 MiB) into RAM */
  Status = ShengReadFileHandleSize (Root, L"\\EFI\\HarmonyOS\\initrd.img", 192U * 1024U * 1024U, &RdFile, &RdSz);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Open initrd.img failed: %r\n", Status));
    goto Fail;
  }
  RdPages = EFI_SIZE_TO_PAGES (RdSz);
  Status = gBS->AllocatePages (AllocateAnyPages, EfiLoaderData, RdPages, &RdRaw);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Allocate initrd pages failed: %r\n", Status));
    goto Fail;
  }
  UINTN RdActual = RdSz;
  Status = RdFile->Read (RdFile, &RdActual, (VOID *)(UINTN)RdRaw);
  RdFile->Close (RdFile);
  RdFile = NULL;
  if (EFI_ERROR (Status) || RdActual != RdSz) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Read initrd.img failed: %r (%u/%u)\n", Status, (UINT32)RdActual, (UINT32)RdSz));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] Initrd buffered @ 0x%lx (sz=%u)\n", (UINT64)RdRaw, (UINT32)RdSz));

#if defined(SHENG_FASTBOOT_TEST_BUILD)
  (VOID)ShengWriteMiscBcb ("bootonce-bootloader");
#endif
  ShengFlushLogs (Root, FsIndex, L"\\EFI\\HarmonyOS\\Image", UfsCount, BlkCount);
  Root->Close (Root);
  Root = NULL;

  /* 4. Install DTB into EFI Configuration Table & expose initrd via LINUX_EFI_INITRD_MEDIA_GUID */
  Status = gBS->InstallConfigurationTable ((EFI_GUID *)&mHmosFdtTableGuid, (VOID *)(UINTN)FdtRaw);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: InstallConfigurationTable(FDT) failed: %r\n", Status));
    goto Fail;
  }
  mHmosInitrdBuf  = (VOID *)(UINTN)RdRaw;
  mHmosInitrdSize = RdSz;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &InitrdHandle,
                  (EFI_GUID *)&mHmosDevicePathGuid,
                  &mHmosInitrdDp,
                  (EFI_GUID *)&mHmosLoadFile2Guid,
                  &mHmosInitrdLf2,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Install initrd LoadFile2 failed: %r\n", Status));
    goto Fail;
  }

  /* 5. Load PE/COFF Linux EFI stub straight from RAM buffer */
  ImgDp = FileDevicePath (FsHandle, L"\\EFI\\HarmonyOS\\Image");
  Status = gBS->LoadImage (FALSE, gImageHandle, ImgDp, (VOID *)(UINTN)ImgRaw, ImgSz, &ChildHandle);
  if (ImgDp != NULL) {
    FreePool (ImgDp);
    ImgDp = NULL;
  }
  if (EFI_ERROR (Status) || ChildHandle == NULL) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: LoadImage(EFI_STUB) failed: %r\n", Status));
    goto Fail;
  }

  /* Clear LoadOptions so Linux EFI stub uses /chosen/bootargs from hmos.dtb */
  EFI_LOADED_IMAGE_PROTOCOL *Loaded = NULL;
  if (!EFI_ERROR (gBS->HandleProtocol (ChildHandle, (EFI_GUID *)&mHmosLoadedImageGuid, (VOID **)&Loaded)) &&
      Loaded != NULL) {
    Loaded->LoadOptions     = NULL;
    Loaded->LoadOptionsSize = 0;
  }

  ShengClearScreenToBlack (NULL);
  /* All files are already in RAM; drain UFS rings & detach SID 0x60 before stub calls ExitBootServices. */
  ShengLinuxPreEbsHandoff ();

  DEBUG ((DEBUG_ERROR, "[HMOS] EFI_STUB StartImage (img=%u dtb=%u rd=%u)\n",
          (UINT32)ImgSz, (UINT32)FdtSz, (UINT32)RdSz));
  Status = gBS->StartImage (ChildHandle, NULL, NULL);
  DEBUG ((DEBUG_ERROR, "[HMOS] ERR: StartImage returned: %r\n", Status));

Fail:
  if (InitrdHandle != NULL) {
    (VOID)gBS->UninstallMultipleProtocolInterfaces (
                 InitrdHandle,
                 (EFI_GUID *)&mHmosDevicePathGuid,
                 &mHmosInitrdDp,
                 (EFI_GUID *)&mHmosLoadFile2Guid,
                 &mHmosInitrdLf2,
                 NULL
                 );
  }
  mHmosInitrdBuf  = NULL;
  mHmosInitrdSize = 0;
  if (ImgDp != NULL)   { FreePool (ImgDp); }
  if (ImgFile != NULL) { ImgFile->Close (ImgFile); }
  if (DtbFile != NULL) { DtbFile->Close (DtbFile); }
  if (RdFile != NULL)  { RdFile->Close (RdFile); }
  if (Root != NULL)    { Root->Close (Root); }
  if (ImgRaw != 0)     { gBS->FreePages (ImgRaw, ImgPages); }
  if (FdtRaw != 0)     { gBS->FreePages (FdtRaw, FdtPages); }
  if (RdRaw != 0)      { gBS->FreePages (RdRaw, RdPages); }
#if defined(SHENG_FASTBOOT_TEST_BUILD)
  ShengBcbReboot ("bootonce-bootloader");
#endif
  gBS->Stall (15000000);
}

STATIC VOID
ShengTryBootFromAllFs (VOID)
{
  EFI_STATUS  Status;
  UINTN       UfsHandleCount = 0;
  EFI_HANDLE  *UfsHandles = NULL;
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;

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
  ShengAutoMigrateLegacyToDualbootSlot ();

  /* Dynamic OS discovery across all mounted FAT32 volumes + NVRAM + UFS boot slots */
  SHARKY_BOOT_CFG Cfg;
  SharkyInitBootCfg (&Cfg);

  SHARKY_NVRAM_HINT NvHints[16];
  UINT32 NvHintCount = ShengLoadNvramBootHints (NvHints, 16U);

  SHARKY_MENU_ITEM Items[SHARKY_MENU_MAX_ITEMS];
  UINT32 ItemCount = 0U;
  SHARKY_SLOT            SlotActive = SharkySlotNone;
  SHARKY_BOOTIMG_KIND    SlotKindA  = SharkyBootImgUnknown;
  SHARKY_BOOTIMG_KIND    SlotKindB  = SharkyBootImgUnknown;
  UINT32                 SlotOsVerA = 0U;
  UINT32                 SlotOsVerB = 0U;
  SHARKY_SWITCH_DECISION AndroidDec = SharkySwitchNoAction;
  UINT32                 AndroidOsVer = 0U;
  ShengProbeBootSlots (&SlotActive, &SlotKindA, &SlotKindB, &SlotOsVerA, &SlotOsVerB, &AndroidDec, &AndroidOsVer);
  (VOID)SlotActive;

  BOOLEAN HasWin11 = FALSE;
  BOOLEAN HasMacOs = FALSE;
  BOOLEAN HasHarmonyOs = FALSE;
  SHARKY_UNIXNU_ENTRY *MacOsEntry = NULL;
  EFI_HANDLE CfgFsHandle = NULL;
  BOOLEAN HasWinPe = FALSE;
  BOOLEAN HasOtherEfi = FALSE;
  EFI_HANDLE WinPeHandle = NULL;
  UINT32     WinPeFsIdx  = 0U;
  CHAR8      BlsSystemdTitle[SHARKY_MENU_LABEL_MAX];
  BlsSystemdTitle[0] = '\0';

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);

  /* Pass A0: Read optional \sharky-boot.cfg first so slot_a_label/slot_b_label affect slot reservation */
  if (!EFI_ERROR (Status) && Handles != NULL && HandleCount > 0) {
    UINT8 *CfgBuf = AllocatePool (4096);
    if (CfgBuf != NULL) {
      for (UINTN I = 0; I < HandleCount; I++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) { continue; }
        if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) { continue; }
        UINTN CfgSz = ShengReadSmallFile (Root, L"\\sharky-boot.cfg", CfgBuf, 4096);
        if (CfgSz > 0) {
          SharkyParseBootCfg ((CONST CHAR8 *)CfgBuf, CfgSz, &Cfg);
          if (CfgFsHandle == NULL) {
            CfgFsHandle = Handles[I];
          }
        }
        Root->Close (Root);
      }
      FreePool (CfgBuf);
    }
  }

  BOOLEAN ShowBothSlots = (SharkyShouldShowBothBootSlots (
                             SlotKindA,
                             SlotKindB,
                             (Cfg.SlotALabel[0] != '\0') ? 1U : 0U,
                             (Cfg.SlotBLabel[0] != '\0') ? 1U : 0U
                             ) != 0U);
  BOOLEAN HasAndroid = ShowBothSlots || (AndroidDec != SharkySwitchNoAction);
  UINT32  ReservedSlots = ShowBothSlots ? 3U : (HasAndroid ? 2U : 1U);
  UINT32  MaxEfiItems = (SHARKY_MENU_MAX_ITEMS > ReservedSlots) ? (SHARKY_MENU_MAX_ITEMS - ReservedSlots) : 0U;

  if (!EFI_ERROR (Status) && Handles != NULL && HandleCount > 0) {
    /* Pass A: Read \loader\entries\*.conf across volumes */
    UINT8 *Scratch = AllocatePool (65536);
    if (Scratch != NULL) {
      for (UINTN I = 0; I < HandleCount; I++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) { continue; }
        if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) { continue; }

        /* Scan Boot Loader Specification \loader\entries\*.conf */
        EFI_FILE_PROTOCOL *EntDir = NULL;
        if (!EFI_ERROR (Root->Open (Root, &EntDir, L"\\loader\\entries", EFI_FILE_MODE_READ, 0))) {
          UINT8 *InfoBuf = AllocatePool (512);
          if (InfoBuf != NULL) {
            for (UINT32 G = 0; G < 32U; G++) {
              UINTN Sz = 512;
              if (EFI_ERROR (EntDir->Read (EntDir, &Sz, InfoBuf)) || Sz == 0) { break; }
              EFI_FILE_INFO *Info = (EFI_FILE_INFO *)InfoBuf;
              if ((Info->Attribute & EFI_FILE_DIRECTORY) != 0) { continue; }
              CHAR8 FName[64];
              ShengUtf16ToAscii (Info->FileName, FName, sizeof (FName));
              if (!SharkyStrEndsWithCase (FName, ".conf")) { continue; }
              CHAR16 ConfPath[128];
              UnicodeSPrint (ConfPath, sizeof (ConfPath), L"\\loader\\entries\\%s", Info->FileName);
              UINTN ConfSz = ShengReadSmallFile (Root, ConfPath, Scratch, 4096);
              if (ConfSz > 0) {
                CHAR8 Title[SHARKY_MENU_LABEL_MAX];
                CHAR8 EfiP[SHARKY_CFG_PATH_CAP];
                SharkyParseBlsEntryConf ((CONST CHAR8 *)Scratch, ConfSz, Title, sizeof (Title), EfiP, sizeof (EfiP));
                if (Title[0] != '\0' && EfiP[0] != '\0') {
                  CHAR16 EfiW[SHARKY_CFG_PATH_CAP];
                  ShengAsciiToUtf16 (EfiP, EfiW, SHARKY_CFG_PATH_CAP);
                  if (ShengFileExistsOnRoot (Root, EfiW)) {
                    ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, Handles[I], (UINT32)I, Title, EfiP);
                    HasOtherEfi = TRUE;
                  }
                } else if (Title[0] != '\0' && BlsSystemdTitle[0] == '\0') {
                  SharkyStrCopy (BlsSystemdTitle, sizeof (BlsSystemdTitle), Title);
                }
              }
            }
            FreePool (InfoBuf);
          }
          EntDir->Close (EntDir);
        }
        Root->Close (Root);
      }

      /* Pass B: Add verified custom entries from \sharky-boot.cfg */
      for (UINT32 C = 0; C < Cfg.CustomCount && ItemCount < MaxEfiItems; C++) {
        CHAR16 CustomW[SHARKY_CFG_PATH_CAP];
        ShengAsciiToUtf16 (Cfg.Custom[C].EfiPath, CustomW, SHARKY_CFG_PATH_CAP);
        for (UINTN I = 0; I < HandleCount; I++) {
          EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
          EFI_FILE_PROTOCOL *Root = NULL;
          if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) { continue; }
          if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) { continue; }
          BOOLEAN Exists = ShengFileExistsOnRoot (Root, CustomW);
          Root->Close (Root);
          if (Exists) {
            ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, Handles[I], (UINT32)I, Cfg.Custom[C].Label, Cfg.Custom[C].EfiPath);
            HasOtherEfi = TRUE;
            break;
          }
        }
      }

      /* Pass C: Dynamically enumerate \EFI\<Vendor>\ on every mounted FAT32 volume
       * (Windows first so default index 0 stays natural, then every other OS vendor dynamically) */
      for (UINTN I = 0; I < HandleCount; I++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) { continue; }
        if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) { continue; }

        if (ShengFileExistsOnRoot (Root, L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi")) {
          HasWin11 = TRUE;
          CHAR8 WinLbl[SHARKY_MENU_LABEL_MAX];
          WinLbl[0] = '\0';
          if (Cfg.WindowsLabel[0] != '\0') {
            SharkyStrCopy (WinLbl, sizeof (WinLbl), Cfg.WindowsLabel);
          } else {
            CONST CHAR8 *Nv = ShengFindNvramLabelForPath (NvHints, NvHintCount, "\\EFI\\Microsoft\\Boot\\bootmgfw.efi");
            if (Nv != NULL && Nv[0] != '\0') {
              SharkyStrCopy (WinLbl, sizeof (WinLbl), Nv);
            } else {
              UINTN BcdSz = ShengReadSmallFile (Root, L"\\EFI\\Microsoft\\Boot\\BCD", Scratch, 65536);
              if (BcdSz == 0 || !SharkyExtractBcdWindowsLabel (Scratch, BcdSz, WinLbl, sizeof (WinLbl))) {
                SharkyStrCopy (WinLbl, sizeof (WinLbl), "Windows");
              }
            }
          }
          ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, Handles[I], (UINT32)I, WinLbl, "\\EFI\\Microsoft\\Boot\\bootmgfw.efi");
        }

        if (!HasMacOs && ItemCount < MaxEfiItems) {
          UINTN TomlSz = ShengReadSmallFile (Root, L"\\EFI\\UniXNU\\unixnu.toml", Scratch, 16384);
          if (TomlSz > 0) {
            SHARKY_UNIXNU_ENTRY *Cand = AllocateZeroPool (sizeof (SHARKY_UNIXNU_ENTRY));
            if (Cand != NULL) {
              if (SharkyParseUniXnuToml ((CONST CHAR8 *)Scratch, TomlSz, Cand) && Cand->Valid) {
                CHAR16 KernW[SHARKY_CFG_PATH_CAP];
                ShengAsciiToUtf16 (Cand->KernelPath, KernW, SHARKY_CFG_PATH_CAP);
                if (ShengFileExistsOnRoot (Root, KernW)) {
                  HasMacOs = TRUE;
                  MacOsEntry = Cand;
                  SHARKY_MENU_ITEM *MIt = &Items[ItemCount++];
                  ZeroMem (MIt, sizeof (*MIt));
                  MIt->Action     = SharkyActionMacOs;
                  MIt->TargetSlot = SharkySlotNone;
                  MIt->FsHandle   = Handles[I];
                  MIt->FsIndex    = (UINT32)I;
                  if (Cfg.MacOsLabel[0] != '\0') {
                    SharkyCopyLabel (MIt->Label, sizeof (MIt->Label), Cfg.MacOsLabel);
                  } else if (Cand->Title[0] != '\0' &&
                             !SharkyStrCaseEq (Cand->Title, "Boot") &&
                             !SharkyStrCaseEq (Cand->Title, "UniXNU")) {
                    SharkyCopyLabel (MIt->Label, sizeof (MIt->Label), Cand->Title);
                  } else {
                    SharkyCopyLabel (MIt->Label, sizeof (MIt->Label), "macOS 27.3");
                  }
                  DEBUG ((DEBUG_ERROR, "[MACOS] Discovered '%a' kernel=%a initrd=%a on FS[%u]\n",
                          MIt->Label, Cand->KernelPath, Cand->InitrdPath, (UINT32)I));
                } else {
                  FreePool (Cand);
                }
              } else {
                FreePool (Cand);
              }
            }
          }
        }

        if (!HasHarmonyOs && ItemCount < MaxEfiItems &&
            ShengFileExistsOnRoot (Root, L"\\EFI\\HarmonyOS\\Image") &&
            ShengFileExistsOnRoot (Root, L"\\EFI\\HarmonyOS\\hmos.dtb") &&
            ShengFileExistsOnRoot (Root, L"\\EFI\\HarmonyOS\\initrd.img")) {
          HasHarmonyOs = TRUE;
          SHARKY_MENU_ITEM *HIt = &Items[ItemCount++];
          ZeroMem (HIt, sizeof (*HIt));
          HIt->Action     = SharkyActionHarmonyOs;
          HIt->TargetSlot = SharkySlotNone;
          HIt->FsHandle   = Handles[I];
          HIt->FsIndex    = (UINT32)I;
          SharkyCopyLabel (HIt->Label, sizeof (HIt->Label),
                           (Cfg.HarmonyOsLabel[0] != '\0') ? Cfg.HarmonyOsLabel : "HarmonyOS 7");
          DEBUG ((DEBUG_ERROR, "[HMOS] Discovered '%a' on FS[%u]\n", HIt->Label, (UINT32)I));
        }

        if (!HasWinPe && ShengFileExistsOnRoot (Root, L"\\EFI\\Boot\\bootaa64.efi")) {
          HasWinPe    = TRUE;
          WinPeHandle = Handles[I];
          WinPeFsIdx  = (UINT32)I;
        }
        Root->Close (Root);
      }

      /* Pass D: Dynamically scan ALL remaining \EFI\<DirName>\ subdirectories */
      for (UINTN I = 0; I < HandleCount && ItemCount < MaxEfiItems; I++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        EFI_FILE_PROTOCOL *EfiDir = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) { continue; }
        if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) { continue; }
        if (!EFI_ERROR (Root->Open (Root, &EfiDir, L"\\EFI", EFI_FILE_MODE_READ, 0))) {
          UINT8 *InfoBuf = AllocatePool (512);
          if (InfoBuf != NULL) {
            for (UINT32 G = 0; G < 64U && ItemCount < MaxEfiItems; G++) {
              UINTN Sz = 512;
              if (EFI_ERROR (EfiDir->Read (EfiDir, &Sz, InfoBuf)) || Sz == 0) { break; }
              EFI_FILE_INFO *Info = (EFI_FILE_INFO *)InfoBuf;
              if ((Info->Attribute & EFI_FILE_DIRECTORY) == 0) { continue; }
              CHAR8 DirName[48];
              ShengUtf16ToAscii (Info->FileName, DirName, sizeof (DirName));
              if (DirName[0] == '.' || SharkyStrCaseEq (DirName, "Microsoft") ||
                  SharkyStrCaseEq (DirName, "Boot") || SharkyStrCaseEq (DirName, "UniXNU") ||
                  SharkyStrCaseEq (DirName, "HarmonyOS")) {
                continue;
              }
              CHAR16 SubPathW[96];
              UnicodeSPrint (SubPathW, sizeof (SubPathW), L"\\EFI\\%s", Info->FileName);
              EFI_FILE_PROTOCOL *SubDir = NULL;
              if (!EFI_ERROR (Root->Open (Root, &SubDir, SubPathW, EFI_FILE_MODE_READ, 0))) {
                CHAR8 BinName[64];
                if (ShengFindBestEfiInDir (SubDir, BinName, sizeof (BinName))) {
                  CHAR8 FullPathA[SHARKY_CFG_PATH_CAP];
                  AsciiSPrint (FullPathA, sizeof (FullPathA), "\\EFI\\%a\\%a", DirName, BinName);
                  CHAR8 Lbl[SHARKY_MENU_LABEL_MAX];
                  CONST CHAR8 *Nv = ShengFindNvramLabelForPath (NvHints, NvHintCount, FullPathA);
                  if (Nv != NULL && Nv[0] != '\0') {
                    SharkyStrCopy (Lbl, sizeof (Lbl), Nv);
                  } else if (SharkyStrCaseEq (DirName, "systemd") && BlsSystemdTitle[0] != '\0') {
                    SharkyStrCopy (Lbl, sizeof (Lbl), BlsSystemdTitle);
                  } else {
                    SharkyFormatVendorLabel (DirName, Lbl, sizeof (Lbl));
                  }
                  ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, Handles[I], (UINT32)I, Lbl, FullPathA);
                  HasOtherEfi = TRUE;
                }
                SubDir->Close (SubDir);
              }
            }
            FreePool (InfoBuf);
          }
          EfiDir->Close (EfiDir);
        }
        /* Standalone GRUB inside \EFI\Boot\grubaa64.efi if not already covered */
        if (ItemCount < MaxEfiItems && ShengFileExistsOnRoot (Root, L"\\EFI\\Boot\\grubaa64.efi")) {
          CONST CHAR8 *Nv = ShengFindNvramLabelForPath (NvHints, NvHintCount, "\\EFI\\Boot\\grubaa64.efi");
          ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, Handles[I], (UINT32)I, (Nv != NULL) ? Nv : "Linux", "\\EFI\\Boot\\grubaa64.efi");
          HasOtherEfi = TRUE;
        }
        Root->Close (Root);
      }

      /* Pass E: If no Windows 11 loader exists but WinPE / EFI fallback exists, add it */
      if (!HasWin11 && HasWinPe && WinPeHandle != NULL && ItemCount < MaxEfiItems) {
        CHAR8 FallbackLbl[SHARKY_MENU_LABEL_MAX];
        SharkyStrCopy (FallbackLbl, sizeof (FallbackLbl), "Windows PE");
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        if (!EFI_ERROR (gBS->HandleProtocol (WinPeHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) &&
            !EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
          if (!ShengFileExistsOnRoot (Root, L"\\sources\\boot.wim")) {
            SharkyStrCopy (FallbackLbl, sizeof (FallbackLbl), "EFI Fallback");
          }
          Root->Close (Root);
        }
        ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, WinPeHandle, WinPeFsIdx, FallbackLbl, "\\EFI\\Boot\\bootaa64.efi");
      }

      FreePool (Scratch);
    }
  }

  /* Add dynamically-detected Android/Linux boot-slot entries (dual-slot triple-boot or single-slot) */
  if (ShowBothSlots) {
    if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
      SHARKY_MENU_ITEM *ItA = &Items[ItemCount++];
      ZeroMem (ItA, sizeof (*ItA));
      ItA->Action     = SharkyActionHyperOs;
      ItA->TargetSlot = SharkySlotA;
      if (Cfg.SlotALabel[0] != '\0') {
        SharkyCopyLabel (ItA->Label, sizeof (ItA->Label), Cfg.SlotALabel);
      } else if (!SharkyFormatAndroidOsVersion (SlotOsVerA, ItA->Label, sizeof (ItA->Label))) {
        SharkyCopyLabel (ItA->Label, sizeof (ItA->Label), "Slot A");
      }
    }
    if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
      SHARKY_MENU_ITEM *ItB = &Items[ItemCount++];
      ZeroMem (ItB, sizeof (*ItB));
      ItB->Action     = SharkyActionHyperOs;
      ItB->TargetSlot = SharkySlotB;
      if (Cfg.SlotBLabel[0] != '\0') {
        SharkyCopyLabel (ItB->Label, sizeof (ItB->Label), Cfg.SlotBLabel);
      } else if (!SharkyFormatAndroidOsVersion (SlotOsVerB, ItB->Label, sizeof (ItB->Label))) {
        SharkyCopyLabel (ItB->Label, sizeof (ItB->Label), "Slot B");
      }
    }
  } else if (HasAndroid && ItemCount < SHARKY_MENU_MAX_ITEMS) {
    SHARKY_MENU_ITEM *It = &Items[ItemCount++];
    ZeroMem (It, sizeof (*It));
    It->Action     = SharkyActionHyperOs;
    It->TargetSlot = SharkySlotNone;
    if (Cfg.AndroidLabel[0] != '\0') {
      SharkyCopyLabel (It->Label, sizeof (It->Label), Cfg.AndroidLabel);
    } else if (!SharkyFormatAndroidOsVersion (AndroidOsVer, It->Label, sizeof (It->Label))) {
      SharkyCopyLabel (It->Label, sizeof (It->Label), "HyperOS");
    }
  }

  /* Always provide safe Fastboot entry (misc BCB "bootonce-bootloader") */
  if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
    SHARKY_MENU_ITEM *It = &Items[ItemCount++];
    ZeroMem (It, sizeof (*It));
    It->Action = SharkyActionFastboot;
    SharkyCopyLabel (It->Label, sizeof (It->Label), (Cfg.FastbootLabel[0] != '\0') ? Cfg.FastbootLabel : "Fastboot");
  }

  /* Resolve optional default= selection from \sharky-boot.cfg */
  UINT32 DefaultIdx = 0U;
  if (Cfg.DefaultMatch[0] != '\0') {
    for (UINT32 I = 0U; I < ItemCount; I++) {
      if (SharkyStrCaseContains (Items[I].Label, Cfg.DefaultMatch)) {
        DefaultIdx = I;
        break;
      }
    }
  }

  /* Preserve unattended WinPE staging fast-path when ONLY WinPE is staged (no Win11/macOS/HarmonyOS/Linux) */
  BOOLEAN AutoWinPeFast = (!HasWin11 && !HasMacOs && !HasHarmonyOs && HasWinPe && !HasOtherEfi && ItemCount > 0 && Items[0].Action == SharkyActionEfi);

  UINT32 ChosenIdx = DefaultIdx;
  BOOLEAN OnceMatched = FALSE;
  if (!AutoWinPeFast && Cfg.OnceMatch[0] != '\0') {
    for (UINT32 I = 0U; I < ItemCount; I++) {
      if (SharkyStrCaseContains (Items[I].Label, Cfg.OnceMatch) ||
          (Items[I].Action == SharkyActionHarmonyOs &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "harmony") || SharkyStrCaseContains (Cfg.OnceMatch, "hmos"))) ||
          (Items[I].Action == SharkyActionMacOs &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "mac") || SharkyStrCaseContains (Cfg.OnceMatch, "darwin") || SharkyStrCaseContains (Cfg.OnceMatch, "xnu"))) ||
          (Items[I].Action == SharkyActionHyperOs && Items[I].TargetSlot != SharkySlotB &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "hyper") || SharkyStrCaseContains (Cfg.OnceMatch, "android") || SharkyStrCaseContains (Cfg.OnceMatch, "pixel"))) ||
          (Items[I].Action == SharkyActionHyperOs && Items[I].TargetSlot == SharkySlotB &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "debian") || SharkyStrCaseContains (Cfg.OnceMatch, "linux"))) ||
          (Items[I].Action == SharkyActionEfi && SharkyStrCaseContains (Items[I].Label, "win") &&
           SharkyStrCaseContains (Cfg.OnceMatch, "win")) ||
          (Items[I].Action == SharkyActionFastboot && SharkyStrCaseContains (Cfg.OnceMatch, "fastboot"))) {
        ChosenIdx   = I;
        OnceMatched = TRUE;
        break;
      }
    }
    ShengConsumeOnceInBootCfg (CfgFsHandle);
    if (OnceMatched) {
      DEBUG ((DEBUG_ERROR, "[BOOT] Consumed once= override -> booting '%a' immediately\n", Items[ChosenIdx].Label));
      ShengClearScreenToBlack (NULL);
    }
  }
  if (!OnceMatched) {
    ChosenIdx = ShengShowDynamicBootMenu (Items, ItemCount, DefaultIdx, Cfg.TimeoutSec, AutoWinPeFast);
  }
  SHARKY_MENU_ITEM *Chosen = &Items[ChosenIdx];

  if (Chosen->Action == SharkyActionHyperOs) {
    SHARKY_SLOT ChosenSlot = Chosen->TargetSlot;
    if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
    if (Handles != NULL) { FreePool (Handles); }
    ShengBootSlot (ChosenSlot);
    return;
  }
  if (Chosen->Action == SharkyActionFastboot) {
    if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
    if (Handles != NULL) { FreePool (Handles); }
    ShengBcbReboot ("bootonce-bootloader");
    for (;;) { gBS->Stall (1000000); }
  }
  if (Chosen->Action == SharkyActionMacOs) {
    ShengBootMacOs (Chosen->FsHandle, Chosen->FsIndex, MacOsEntry, UfsCount, BlkCount);
    if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
    if (Handles != NULL) { FreePool (Handles); }
    return;
  }
  if (Chosen->Action == SharkyActionHarmonyOs) {
    EFI_HANDLE HmosFs = Chosen->FsHandle;
    UINT32     HmosIdx = Chosen->FsIndex;
    if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
    if (Handles != NULL) { FreePool (Handles); }
    ShengBootHarmonyOs (HmosFs, HmosIdx, UfsCount, BlkCount);
    return;
  }

  /* Run deferred Windows hardware bring-up (USB0/QUP SMMU, WCN7850 rails, USB3, PCIe0 ECAM)
   * ONLY after Windows / EFI OS is chosen — never on macOS! */
  ShengInvokeWindowsPrep ();

  /* Refresh active UEFI/Dualboot slot tries_remaining=7 & successful=1 before chainloading EFI OS */
  ShengRefreshActiveSlotABootAttrs ();

  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
  EFI_FILE_PROTOCOL *Root = NULL;
  if (Chosen->FsHandle != NULL &&
      !EFI_ERROR (gBS->HandleProtocol (Chosen->FsHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) &&
      !EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
#if defined(SHENG_FASTBOOT_TEST_BUILD)
    {
      EFI_STATUS BcbSt = ShengWriteMiscBcb ("bootonce-bootloader");
      DEBUG ((DEBUG_ERROR, "[WIN] Test build: wrote misc BCB 'bootonce-bootloader' -> %r\n", BcbSt));
    }
#endif
    ShengFlushLogs (Root, Chosen->FsIndex, Chosen->EfiPath, UfsCount, BlkCount);
    Root->Close (Root);
    EFI_DEVICE_PATH_PROTOCOL *DevPath = FileDevicePath (Chosen->FsHandle, Chosen->EfiPath);
    EFI_HANDLE ImageHandle = NULL;
    DEBUG ((DEBUG_ERROR, "[WIN] 3. Booting '%a' (%s) on FS[%u], ReadyToBoot & LoadImage...\n",
            Chosen->Label, Chosen->EfiPath, Chosen->FsIndex));
    EfiSignalEventReadyToBoot ();
    Status = gBS->LoadImage (TRUE, gImageHandle, DevPath, NULL, 0, &ImageHandle);
    DEBUG ((DEBUG_ERROR, "[WIN] 4. LoadImage -> %r\n", Status));
    if (!EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[WIN] 5. Calling StartImage...\n"));
      Status = gBS->StartImage (ImageHandle, NULL, NULL);
      DEBUG ((DEBUG_ERROR, "[WIN] 6. StartImage returned -> %r\n", Status));
#if defined(SHENG_FASTBOOT_TEST_BUILD)
      ShengBcbReboot ("bootonce-bootloader");
#endif
      gBS->Stall (15000000);
    } else {
      gBS->Stall (15000000);
    }
    if (DevPath != NULL) { FreePool (DevPath); }
  } else {
    DEBUG ((DEBUG_ERROR, "[WIN] ERR: Could not open chosen EFI volume; pausing 15s...\n"));
#if defined(SHENG_FASTBOOT_TEST_BUILD)
    ShengBcbReboot ("bootonce-bootloader");
#endif
    gBS->Stall (15000000);
  }
  if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
  if (Handles != NULL) { FreePool (Handles); }
}
