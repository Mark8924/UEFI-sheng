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
#include <Protocol/ScsiPassThruExt.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/UfsDeviceConfig.h>
#include <Protocol/UfsHostController.h>
#include <Protocol/UniXNULoader.h>
#include "ShengBootGuard.h"
#include "ShengHwInfo.h"
#include "ShengWindowsPrep.h"
#define SHARKY_UEFI_TYPES 1
#include "SharkyBootMenu.h"
#include "SharkyBootConfig.h"
#include "SharkySlotCore.h"
#include "SharkyLinuxBoot.h"
#include "ShengWn8030Kbd.h"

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
      sharky_u32 SetSdam2Magic = 0U;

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

STATIC VOID
ShengPowerOff (VOID)
{
  ShengSetPmicRebootReason (BR_REBOOT_NORMAL);
  (VOID)ShengWriteMiscBcb ("");
  ShengClearDloadAndSdi ();
  ShengWatchdogCall (0x84000008ULL, 0, 0); /* PSCI 0.2 SYSTEM_OFF */
  gRT->ResetSystem (EfiResetShutdown, EFI_SUCCESS, 0, NULL);
  for (;;) {
    gBS->Stall (1000000);
  }
}

/* Best-effort connect of USB2 Host Controllers so USB-C keyboards work in the boot menu
 * without calling BdsConnectAll() (which would disturb UFS SMMU SID 0x60). */
STATIC VOID
ShengConnectUsbKeyboards (VOID)
{
  STATIC EFI_GUID Usb2HcGuid = {
    0x3E745226U, 0x9818U, 0x45B6U,
    { 0xA2U, 0xACU, 0xD7U, 0xCDU, 0x0EU, 0x8BU, 0xA2U, 0xBCU }
  };
  UINTN       Count = 0;
  EFI_HANDLE *Handles = NULL;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &Usb2HcGuid, NULL, &Count, &Handles)) && Handles != NULL) {
    for (UINTN I = 0; I < Count; I++) {
      (VOID)gBS->ConnectController (Handles[I], NULL, NULL, TRUE);
    }
    FreePool (Handles);
  }
}

/* Live hardware telemetry: nominal RAM SKU (8/12/16/24 GB), nominal UFS storage SKU
 * (256/512/1024 GB), and live LUN0 GPT partition sizes for win11 & userdata. */
typedef struct {
  UINT32  RamGb;
  UINT32  StorageGb;
  UINT64  Win11Bytes;
  UINT64  MacOsBytes;
  UINT64  LinuxBytes;
  UINT64  HmosBytes;
  UINT64  UserdataBytes;
  BOOLEAN MacOsHasRoot;
  BOOLEAN UserdataHasMacOsRoot;
} SHENG_HW_TELEMETRY;

STATIC BOOLEAN
ShengGptNameEqAscii (IN CONST UINT8 *EntryNameUtf16, IN CONST CHAR8 *AsciiName)
{
  UINT32 i = 0U;
  while (i < 36U && AsciiName[i] != '\0') {
    UINT16 Ch = (UINT16)EntryNameUtf16[i * 2U] | ((UINT16)EntryNameUtf16[i * 2U + 1U] << 8);
    if (Ch == 0U || Ch > 0x7FU) { return FALSE; }
    if (SharkyAsciiLower ((char)Ch) != SharkyAsciiLower (AsciiName[i])) { return FALSE; }
    i++;
  }
  if (AsciiName[i] != '\0') { return FALSE; }
  if (i < 36U) {
    UINT16 EndCh = (UINT16)EntryNameUtf16[i * 2U] | ((UINT16)EntryNameUtf16[i * 2U + 1U] << 8);
    if (EndCh != 0U) { return FALSE; }
  }
  return TRUE;
}

STATIC VOID
ShengDetectHwTelemetry (OUT SHENG_HW_TELEMETRY *Out)
{
  ZeroMem (Out, sizeof (*Out));

  /* 1. RAM SKU from SEC handoff summary at SHENG_HW_INFO_PA (fallback: UEFI MemoryMap) */
  volatile SHENG_MEM_SUMMARY *Hw = (volatile SHENG_MEM_SUMMARY *)(UINTN)SHENG_HW_INFO_PA;
  if (Hw->Magic == SHENG_HW_INFO_MAGIC && Hw->TotalDramBytes >= (4ULL << 30)) {
    Out->RamGb = ShengNominalRamGb (Hw->TotalDramBytes);
  } else {
    UINTN MapSize = 0, MapKey = 0, DescSize = 0;
    UINT32 DescVer = 0;
    if (gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescSize, &DescVer) == EFI_BUFFER_TOO_SMALL) {
      MapSize += 4096;
      EFI_MEMORY_DESCRIPTOR *Map = AllocatePool (MapSize);
      if (Map != NULL) {
        if (!EFI_ERROR (gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVer)) && DescSize > 0) {
          UINT64 TotalBytes = 0ULL;
          UINT8 *Ptr = (UINT8 *)Map;
          UINT8 *End = Ptr + MapSize;
          while (Ptr + DescSize <= End) {
            EFI_MEMORY_DESCRIPTOR *D = (EFI_MEMORY_DESCRIPTOR *)Ptr;
            if (D->Type == EfiConventionalMemory || D->Type == EfiBootServicesCode ||
                D->Type == EfiBootServicesData || D->Type == EfiRuntimeServicesCode ||
                D->Type == EfiRuntimeServicesData || D->Type == EfiLoaderCode ||
                D->Type == EfiLoaderData || D->Type == EfiACPIReclaimMemory) {
              TotalBytes += D->NumberOfPages * 4096ULL;
            }
            Ptr += DescSize;
          }
          if (TotalBytes >= (4ULL << 30)) {
            /* Add ~1.3 GiB firmware/modem carveout before SKU rounding */
            Out->RamGb = ShengNominalRamGb (TotalBytes + (1350ULL << 20));
          }
        }
        FreePool (Map);
      }
    }
  }

  /* 2. Storage SKU + live win11 & userdata partition sizes from LUN0 whole-disk GPT */
  UINTN       HandleCount = 0;
  EFI_HANDLE *Handles = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles)) ||
      Handles == NULL) {
    return;
  }
  UINTN  EntriesBufSz = (UINTN)SHARKY_GPT_MAX_ENTRIES * (UINTN)SHARKY_GPT_ENTRY_SIZE;
  UINT8 *PrimHdr = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
  UINT8 *Entries = AllocateZeroPool (EntriesBufSz);
  if (PrimHdr != NULL && Entries != NULL) {
    for (UINTN I = 0; I < HandleCount; I++) {
      EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
      if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)) ||
          BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
          BlkIo->Media->LogicalPartition || BlkIo->Media->BlockSize != SHARKY_GPT_SECTOR_SIZE ||
          BlkIo->Media->LastBlock < 10000000ULL) {
        continue;
      }
      UINT64 DiskBytes = (BlkIo->Media->LastBlock + 1ULL) * (UINT64)SHARKY_GPT_SECTOR_SIZE;
      Out->StorageGb = ShengNominalStorageGb (DiskBytes);
      if (!EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 1ULL, SHARKY_GPT_SECTOR_SIZE, PrimHdr))) {
        UINT32 Hsz = 0, Npe = 0;
        UINT64 AltLba = 0, Pelba = 0;
        if (SharkyValidateGptPrimary (PrimHdr, NULL, &Hsz, &Npe, &AltLba, &Pelba)) {
          UINT64 EntryBlocks = (((UINT64)Npe * SHARKY_GPT_ENTRY_SIZE) + (SHARKY_GPT_SECTOR_SIZE - 1ULL)) / SHARKY_GPT_SECTOR_SIZE;
          UINTN  EntryBytes  = (UINTN)(EntryBlocks * SHARKY_GPT_SECTOR_SIZE);
          if (Pelba >= 2ULL && Pelba + EntryBlocks <= BlkIo->Media->LastBlock && EntryBytes <= EntriesBufSz &&
              !EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Pelba, EntryBytes, Entries)) &&
              SharkyValidateGptPrimary (PrimHdr, Entries, &Hsz, &Npe, &AltLba, &Pelba)) {
            for (UINT32 k = 0U; k < Npe; k++) {
              const UINT8 *E = Entries + (UINTN)k * SHARKY_GPT_ENTRY_SIZE;
              UINT64 S = SharkyReadLe64 (E + 32U);
              UINT64 F = SharkyReadLe64 (E + 40U);
              if (S == 0ULL || F < S) { continue; }
              UINT64 Bytes = (F - S + 1ULL) * (UINT64)SHARKY_GPT_SECTOR_SIZE;
              if (ShengGptNameEqAscii (E + 56U, "win11") || ShengGptNameEqAscii (E + 56U, "win")) {
                Out->Win11Bytes = Bytes;
              } else if (ShengGptNameEqAscii (E + 56U, "unixnu")) {
                Out->MacOsBytes = Bytes;
                if (S <= BlkIo->Media->LastBlock) {
                  UINT8 *UdSec = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
                  if (UdSec != NULL) {
                    if (!EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, S, SHARKY_GPT_SECTOR_SIZE, UdSec)) &&
                        CompareMem (UdSec, "SHNGROOT", 8U) == 0) {
                      Out->MacOsHasRoot = TRUE;
                    }
                    FreePool (UdSec);
                  }
                }
              } else if (ShengGptNameEqAscii (E + 56U, "linux")) {
                Out->LinuxBytes = Bytes;
              } else if (ShengGptNameEqAscii (E + 56U, "hmos_data")) {
                Out->HmosBytes = Bytes;
              } else if (ShengGptNameEqAscii (E + 56U, "userdata")) {
                Out->UserdataBytes = Bytes;
                /* Probe first 4K sector of userdata for UniXNU macOS root manifest ("SHNGROOT") */
                if (S <= BlkIo->Media->LastBlock) {
                  UINT8 *UdSec = AllocateZeroPool (SHARKY_GPT_SECTOR_SIZE);
                  if (UdSec != NULL) {
                    if (!EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, S, SHARKY_GPT_SECTOR_SIZE, UdSec)) &&
                        CompareMem (UdSec, "SHNGROOT", 8U) == 0) {
                      Out->UserdataHasMacOsRoot = TRUE;
                    }
                    FreePool (UdSec);
                  }
                }
              }
            }
          }
        }
      }
      break;
    }
  }
  if (PrimHdr != NULL) { FreePool (PrimHdr); }
  if (Entries != NULL) { FreePool (Entries); }
  FreePool (Handles);
}

STATIC BOOLEAN
ShengSaveBootCfg (IN EFI_HANDLE FsHandle, IN CONST SHARKY_BOOT_CFG *Cfg)
{
  if (FsHandle == NULL || Cfg == NULL) {
    return FALSE;
  }
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
  EFI_FILE_PROTOCOL               *Root = NULL;
  if (EFI_ERROR (gBS->HandleProtocol (FsHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
      Fs == NULL || EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) {
    return FALSE;
  }
  CHAR8 Buf[2048];
  UINTN Len = (UINTN)SharkyFormatBootCfg (Cfg, Buf, sizeof (Buf));
  if (Len == 0) {
    Root->Close (Root);
    return FALSE;
  }
  /* Delete existing file first so shorter updates never leave trailing garbage on FAT32 */
  EFI_FILE_PROTOCOL *OldFile = NULL;
  if (!EFI_ERROR (Root->Open (Root, &OldFile, L"\\sharky-boot.cfg", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0)) && OldFile != NULL) {
    (VOID)OldFile->Delete (OldFile);
  }
  EFI_FILE_PROTOCOL *NewFile = NULL;
  BOOLEAN Ok = FALSE;
  if (!EFI_ERROR (Root->Open (Root, &NewFile, L"\\sharky-boot.cfg",
                  EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0)) && NewFile != NULL) {
    UINTN WLen = Len;
    if (!EFI_ERROR (NewFile->Write (NewFile, &WLen, Buf)) && WLen == Len) {
      (VOID)NewFile->Flush (NewFile);
      Ok = TRUE;
    }
    NewFile->Close (NewFile);
  }
  Root->Close (Root);
  return Ok;
}

STATIC UINT32
ShengWn8030MmioRead32 (IN VOID *Ctx, IN UINT64 PhysAddr)
{
  (VOID)Ctx;
  UINT32 Val = *(volatile UINT32 *)(UINTN)PhysAddr;
  __asm__ volatile ("dsb sy" ::: "memory");
  return Val;
}

STATIC VOID
ShengWn8030MmioWrite32 (IN VOID *Ctx, IN UINT64 PhysAddr, IN UINT32 Value)
{
  (VOID)Ctx;
  __asm__ volatile ("dsb sy" ::: "memory");
  *(volatile UINT32 *)(UINTN)PhysAddr = Value;
  __asm__ volatile ("dsb sy" ::: "memory");
}

STATIC VOID
ShengWn8030StallUsCb (IN VOID *Ctx, IN UINT32 Microseconds)
{
  (VOID)Ctx;
  gBS->Stall ((UINTN)Microseconds);
}

STATIC BOOLEAN
ShengReadWn8030FromFs (
  IN  EFI_HANDLE    FsHandle,
  OUT UINT8       **OutBuf,
  OUT UINT32       *OutSize,
  OUT CONST CHAR8 **OutPathTag
  )
{
  STATIC CONST CHAR16 *CONST kPaths[2] = {
    L"\\EFI\\SharkyWoA\\wn8030_mcu.bin",
    L"\\EFI\\UniXNU\\wn8030_mcu.bin"
  };
  STATIC CONST CHAR8 *CONST kTags[2] = {
    "\\EFI\\SharkyWoA\\wn8030_mcu.bin",
    "\\EFI\\UniXNU\\wn8030_mcu.bin"
  };
  if (FsHandle == NULL) {
    return FALSE;
  }
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs   = NULL;
  EFI_FILE_PROTOCOL               *Root = NULL;
  if (EFI_ERROR (gBS->HandleProtocol (FsHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
      Fs == NULL || EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) {
    return FALSE;
  }
  BOOLEAN Found = FALSE;
  for (UINTN P = 0; P < 2U && !Found; P++) {
    EFI_FILE_PROTOCOL *File = NULL;
    if (EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)kPaths[P], EFI_FILE_MODE_READ, 0)) || File == NULL) {
      continue;
    }
    UINTN InfoSz = 0;
    EFI_FILE_INFO *Info = NULL;
    if (File->GetInfo (File, &gEfiFileInfoGuid, &InfoSz, NULL) == EFI_BUFFER_TOO_SMALL && InfoSz > 0) {
      Info = AllocatePool (InfoSz);
      if (Info != NULL && !EFI_ERROR (File->GetInfo (File, &gEfiFileInfoGuid, &InfoSz, Info)) &&
          (Info->Attribute & EFI_FILE_DIRECTORY) == 0 &&
          Info->FileSize >= SHENG_WN8030_IMAGE_MIN &&
          Info->FileSize <= SHENG_WN8030_IMAGE_MAX) {
        UINTN FileSz = (UINTN)Info->FileSize;
        UINT8 *Buf = AllocatePool (FileSz);
        if (Buf != NULL) {
          UINTN ReadSz = FileSz;
          if (!EFI_ERROR (File->Read (File, &ReadSz, Buf)) && ReadSz == FileSz) {
            *OutBuf     = Buf;
            *OutSize    = (UINT32)FileSz;
            *OutPathTag = kTags[P];
            Found       = TRUE;
          } else {
            FreePool (Buf);
          }
        }
      }
      if (Info != NULL) { FreePool (Info); }
    }
    File->Close (File);
  }
  Root->Close (Root);
  return Found;
}

/* Dynamically load WN8030 RAM image from ESP (\EFI\SharkyWoA\wn8030_mcu.bin, fallback
 * \EFI\UniXNU\wn8030_mcu.bin). Returns FALSE immediately (0 ms delay) if absent. */
STATIC BOOLEAN
ShengLoadWn8030Firmware (
  IN  EFI_HANDLE    CfgFsHandle,
  OUT UINT8       **OutBuf,
  OUT UINT32       *OutSize,
  OUT CONST CHAR8 **OutPathTag
  )
{
  *OutBuf     = NULL;
  *OutSize    = 0U;
  *OutPathTag = "";
  if (CfgFsHandle != NULL && ShengReadWn8030FromFs (CfgFsHandle, OutBuf, OutSize, OutPathTag)) {
    return TRUE;
  }
  UINTN       HandleCount = 0;
  EFI_HANDLE *Handles     = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles)) ||
      Handles == NULL) {
    return FALSE;
  }
  BOOLEAN Found = FALSE;
  for (UINTN I = 0; I < HandleCount && !Found; I++) {
    if (Handles[I] == CfgFsHandle) { continue; }
    Found = ShengReadWn8030FromFs (Handles[I], OutBuf, OutSize, OutPathTag);
  }
  FreePool (Handles);
  return Found;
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

STATIC BOOLEAN
ShengPollKeyEx (IN OUT SHENG_WN8030_CTX *Wn8030 OPTIONAL, OUT EFI_INPUT_KEY *Key)
{
  if (ShengPollKey (Key)) {
    return TRUE;
  }
  if (Wn8030 != NULL && Wn8030->Active) {
    SHENG_WN8030_KEY WKey;
    if (!ShengWn8030PopKey (Wn8030, &WKey)) {
      ShengWn8030Service (Wn8030, 0U);
      if (!ShengWn8030PopKey (Wn8030, &WKey)) {
        return FALSE;
      }
    }
    Key->ScanCode    = WKey.ScanCode;
    Key->UnicodeChar = WKey.UnicodeChar;
    return TRUE;
  }
  return FALSE;
}

/* ---------- Dynamic Multi-OS Discovery ---------- */

typedef enum {
  SharkyActionEfi           = 0,
  SharkyActionHyperOs       = 1,
  SharkyActionFastboot      = 2,
  SharkyActionToggleDefault = 3,
  SharkyActionPowerOff      = 4,
  SharkyActionMacOs         = 5,
  SharkyActionHarmonyOs     = 6
} SHARKY_ENTRY_ACTION;

typedef struct {
  SHARKY_ENTRY_ACTION Action;
  SHARKY_SLOT         TargetSlot;
  SHARKY_ICON_KIND    Icon;
  SHARKY_ITEM_ROLE    Role;
  CHAR8               Label[SHARKY_MENU_LABEL_MAX];
  CHAR8               Subtitle[SHARKY_MENU_SUB_MAX];
  CHAR8               ConfigKey[SHARKY_MENU_LABEL_MAX]; /* Canonical ASCII key for default= */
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
  It->Role     = SharkyRolePrimary;
  It->Icon     = SharkyStrCaseContains (EfiPathAscii, "Microsoft") ? SharkyIconWindows : SharkyIconLinux;
  It->FsHandle = FsHandle;
  It->FsIndex  = FsIndex;
  SharkyCopyLabel (It->Label, sizeof (It->Label), Label);
  SharkyStrCopy (It->ConfigKey, sizeof (It->ConfigKey), Label);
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

STATIC VOID
ShengFormatCountdownStatus (
  IN  BOOLEAN      LangEn,
  IN  BOOLEAN      Countdown,
  IN  UINT32       RemSec,
  IN  CONST CHAR8 *TargetLabel,
  OUT CHAR8       *OutBuf,
  IN  UINTN        OutCap
  )
{
  if (Countdown) {
    if (LangEn) {
      AsciiSPrint (OutBuf, OutCap, "%u sec until %a | Press any key to cancel", RemSec, TargetLabel);
    } else {
      AsciiSPrint (OutBuf, OutCap, "%u 秒后自动启动 %a | 按任意键取消", RemSec, TargetLabel);
    }
  } else {
    if (LangEn) {
      AsciiSPrint (OutBuf, OutCap, "Countdown paused  ·  Select an OS to boot");
    } else {
      AsciiSPrint (OutBuf, OutCap, "已暂停倒计时  ·  请选择要进入的系统");
    }
  }
}

/* Read live HH:MM wall-clock time from UEFI RTC if initialized (blank if RTC is unset). */
STATIC VOID
ShengFormatClockText (
  IN  BOOLEAN  LangEn,
  OUT CHAR8   *OutBuf,
  IN  UINTN    OutCap
  )
{
  if (OutBuf == NULL || OutCap < 6) {
    return;
  }
  OutBuf[0] = '\0';
  if (gRT == NULL || gRT->GetTime == NULL) {
    return;
  }
  EFI_TIME Now;
  ZeroMem (&Now, sizeof (Now));
  if (EFI_ERROR (gRT->GetTime (&Now, NULL))) {
    return;
  }
  if (Now.Year < 2024 || Now.Year > 2099 || Now.Hour >= 24 || Now.Minute >= 60) {
    return;
  }
  UINT32 Hour = (UINT32)Now.Hour;
  if (!LangEn && Now.TimeZone == EFI_UNSPECIFIED_TIMEZONE) {
    /* Qualcomm PMIC RTC runs UTC on HyperOS/Android; map to China Standard Time (UTC+8) in zh UI */
    Hour = (Hour + 8U) % 24U;
  }
  AsciiSPrint (OutBuf, OutCap, "%02u:%02u", Hour, (UINT32)Now.Minute);
}

/* Full-screen GOP Sharky Boot Menu with Hero OS Cards, live RAM/Storage badges,
 * bilingual zh/en UI, in-menu default-OS persistence, and zero-flicker countdown. */
STATIC UINT32
ShengShowDynamicBootMenu (
  IN     CONST SHARKY_MENU_ITEM *Items,
  IN     UINT32                  ItemCount,
  IN OUT UINT32                 *DefaultIndexIo,
  IN OUT SHARKY_BOOT_CFG        *Cfg,
  IN     EFI_HANDLE              CfgFsHandle,
  IN     CONST SHENG_HW_TELEMETRY *Hw,
  IN     BOOLEAN                 AutoBootImmediate
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = ShengLocateGop ();
  UINT32 DefaultIndex = (DefaultIndexIo != NULL) ? *DefaultIndexIo : 0U;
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

  ShengConnectUsbKeyboards ();

  BOOLEAN LangEn = (Cfg != NULL && Cfg->Lang == SHARKY_LANG_EN);
  UINT32  TimeoutSec = (Cfg != NULL) ? Cfg->TimeoutSec : 5U;

  SHARKY_MENU_SPEC *SpecPtr = AllocateZeroPool (sizeof (SHARKY_MENU_SPEC));
  SHARKY_MENU_LAYOUT *LayoutPtr = AllocateZeroPool (sizeof (SHARKY_MENU_LAYOUT));
  if (SpecPtr == NULL || LayoutPtr == NULL) {
    if (SpecPtr != NULL)   { FreePool (SpecPtr); }
    if (LayoutPtr != NULL) { FreePool (LayoutPtr); }
    ShengClearScreenToBlack (Gop);
    return DefaultIndex;
  }

  SharkyInitMenuSpec (SpecPtr, LangEn ? 1U : 0U);
  SHENG_WN8030_CTX *Wn8030 = NULL;

  ShengFormatClockText (LangEn, SpecPtr->ClockText, sizeof (SpecPtr->ClockText));
  if (Cfg != NULL && Cfg->Title[0] != '\0') {
    SharkyCopyUtf8 (SpecPtr->Title, sizeof (SpecPtr->Title), Cfg->Title);
  }
  /* Populate live hardware telemetry pill string */
  if (Hw != NULL && (Hw->RamGb > 0U || Hw->StorageGb > 0U)) {
    CHAR8 StorStr[24];
    if (Hw->StorageGb >= 1024U && (Hw->StorageGb % 1024U) == 0U) {
      AsciiSPrint (StorStr, sizeof (StorStr), "%u TB", Hw->StorageGb / 1024U);
    } else if (Hw->StorageGb > 0U) {
      AsciiSPrint (StorStr, sizeof (StorStr), "%u GB", Hw->StorageGb);
    } else {
      AsciiSPrint (StorStr, sizeof (StorStr), "UFS 4.0");
    }
    if (Hw->RamGb > 0U) {
      if (LangEn) {
        AsciiSPrint (SpecPtr->HwInfo, sizeof (SpecPtr->HwInfo), "Xiaomi Pad 6S Pro  ·  %u GB RAM  ·  %a Storage  ·  SM8550", Hw->RamGb, StorStr);
      } else {
        AsciiSPrint (SpecPtr->HwInfo, sizeof (SpecPtr->HwInfo), "小米平板 6S Pro  ·  %u GB 内存  ·  %a 存储  ·  SM8550", Hw->RamGb, StorStr);
      }
    } else {
      if (LangEn) {
        AsciiSPrint (SpecPtr->HwInfo, sizeof (SpecPtr->HwInfo), "Xiaomi Pad 6S Pro  ·  %a Storage  ·  SM8550", StorStr);
      } else {
        AsciiSPrint (SpecPtr->HwInfo, sizeof (SpecPtr->HwInfo), "小米平板 6S Pro  ·  %a 存储  ·  SM8550", StorStr);
      }
    }
  }

  SpecPtr->ItemCount = (ItemCount > SHARKY_MENU_MAX_ITEMS) ? SHARKY_MENU_MAX_ITEMS : ItemCount;
  UINT32 PrimaryNum = 0U;
  for (UINT32 I = 0U; I < SpecPtr->ItemCount; I++) {
    SharkyCopyUtf8 (SpecPtr->Items[I].Label, sizeof (SpecPtr->Items[I].Label), Items[I].Label);
    SharkyCopyUtf8 (SpecPtr->Items[I].Subtitle, sizeof (SpecPtr->Items[I].Subtitle), Items[I].Subtitle);
    SpecPtr->Items[I].Icon = Items[I].Icon;
    SpecPtr->Items[I].Role = Items[I].Role;
    if (Items[I].Role == SharkyRolePrimary && PrimaryNum < 6U) {
      PrimaryNum++;
      SpecPtr->Items[I].Shortcut = (sharky_u8)('0' + PrimaryNum);
    }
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
  UINT32  LastRemSec = TimeoutSec;
  CHAR8   StatusBuf[SHARKY_MENU_TEXT_MAX];
  UINT32  StatusCol = Countdown ? SHARKY_COL_STATUS_TX : SHARKY_COL_STATUS_MUTED;
  ShengFormatCountdownStatus (LangEn, Countdown, LastRemSec, Items[Selected].Label, StatusBuf, sizeof (StatusBuf));

  DEBUG ((DEBUG_ERROR, "[MENU] Entering menu: items=%u def=%u gop=%p useGop=%u %ux%u stride=%u\n",
          ItemCount, DefaultIndex, Gop, UseGop ? 1U : 0U, Fb.Width, Fb.Height, Fb.Stride));
  if (UseGop) {
    SharkyMenuRenderRich (&Fb, SpecPtr, Selected, DefaultIndex, Countdown ? 1000U : 0U, StatusBuf, StatusCol, LayoutPtr);
    DEBUG ((DEBUG_ERROR, "[MENU] RenderRich done, presenting...\n"));
    ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, NULL);
  } else if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    Print (L"\r\n  Xiaomi Pad 6S Pro Boot Manager\r\n\r\n");
    for (UINT32 I = 0U; I < ItemCount; I++) {
      Print (L"  %s %a%s\r\n", (I == Selected) ? L">" : L" ", Items[I].Label, (I == DefaultIndex) ? L" [DEFAULT]" : L"");
    }
  }

  /* Bring up optional magnetic keyboard cover (Nanosic WN8030 on I2C9 / QUP2 SE1)
   * AFTER the boot menu is already visible on screen so display presentation is never
   * blocked by I2C/RPMh bring-up, and ALWAYS tear down to cold reset at `chosen:`! */
  Wn8030 = AllocateZeroPool (sizeof (SHENG_WN8030_CTX));
  if (Wn8030 != NULL) {
    UINT8       *FwBuf  = NULL;
    UINT32       FwSize = 0U;
    CONST CHAR8 *FwPath = "";
    if (ShengLoadWn8030Firmware (CfgFsHandle, &FwBuf, &FwSize, &FwPath) && FwBuf != NULL) {
      SHENG_WN8030_OPS WnOps;
      WnOps.Read32  = ShengWn8030MmioRead32;
      WnOps.Write32 = ShengWn8030MmioWrite32;
      WnOps.StallUs = ShengWn8030StallUsCb;
      WnOps.Ctx     = NULL;
      int Ok = ShengWn8030Init (Wn8030, &WnOps, FwBuf, FwSize, SHENG_WN8030_DEFAULT_KHZ);
      FreePool (FwBuf);
      FwBuf = NULL;
      DEBUG ((DEBUG_ERROR, "[WN8030] init=%d stage=%d detail=0x%x rom=0x%02x attach=%u hall=%u gpio56=%u fw=%a (%uB)\n",
              Ok, Wn8030->FailStage, (UINT32)Wn8030->FailDetail, (UINT32)Wn8030->RomId,
              (UINT32)Wn8030->CoverAttached, (UINT32)Wn8030->HallGated, (UINT32)Wn8030->StatusPinLevel,
              FwPath, FwSize));
      if (Ok) {
        for (UINTN Drain = 0; Drain < 16; Drain++) {
          SHENG_WN8030_KEY JunkWn;
          if (!ShengWn8030PopKey (Wn8030, &JunkWn)) { break; }
        }
        SpecPtr->KeyboardReady = 1U;
        if (UseGop) {
          SharkyMenuRenderRich (&Fb, SpecPtr, Selected, DefaultIndex, Countdown ? 1000U : 0U, StatusBuf, StatusCol, LayoutPtr);
          ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, NULL);
        }
      }
    } else {
      DEBUG ((DEBUG_ERROR, "[WN8030] firmware not found on ESP; using Volume/Power/USB keys\n"));
    }
  }

  for (;;) {
    EFI_INPUT_KEY Key;
    if (ShengPollKeyEx (Wn8030, &Key)) {
      BOOLEAN NeedRedraw = FALSE;
      BOOLEAN CustomToast = FALSE;
      if (Countdown) {
        Countdown  = FALSE;
        NeedRedraw = TRUE;
      }

      if (Key.ScanCode == SCAN_UP || Key.ScanCode == SCAN_LEFT) {
        Selected   = (Selected == 0U) ? (ItemCount - 1U) : (Selected - 1U);
        NeedRedraw = TRUE;
      } else if (Key.ScanCode == SCAN_DOWN || Key.ScanCode == SCAN_RIGHT) {
        Selected   = (Selected + 1U) % ItemCount;
        NeedRedraw = TRUE;
      } else if (Key.ScanCode == SCAN_ESC) {
        NeedRedraw = TRUE;
      } else if (Key.UnicodeChar >= L'1' && Key.UnicodeChar <= L'6') {
        UINT32 TargetNum = (UINT32)(Key.UnicodeChar - L'0');
        UINT32 Seen = 0U;
        for (UINT32 I = 0U; I < ItemCount; I++) {
          if (Items[I].Role == SharkyRolePrimary) {
            Seen++;
            if (Seen == TargetNum) {
              Selected = I;
              NeedRedraw = TRUE;
              break;
            }
          }
        }
      } else if (Key.UnicodeChar == L'd' || Key.UnicodeChar == L'D') {
        if (Items[Selected].Role == SharkyRolePrimary && Cfg != NULL) {
          DefaultIndex = Selected;
          SharkyStrCopy (Cfg->DefaultMatch, sizeof (Cfg->DefaultMatch), Items[DefaultIndex].ConfigKey);
          BOOLEAN Saved = ShengSaveBootCfg (CfgFsHandle, Cfg);
          if (Saved) {
            if (LangEn) {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "Default OS saved: %a", Items[DefaultIndex].Label);
            } else {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "已将 %a 设为默认启动项", Items[DefaultIndex].Label);
            }
            StatusCol = SHARKY_COL_STATUS_OK;
          } else {
            if (LangEn) {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "Could not save default (EFI volume not writable)");
            } else {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "保存默认配置失败 · 未找到 EFI 分区");
            }
            StatusCol = SHARKY_COL_STATUS_WARN;
          }
          CustomToast = TRUE;
          NeedRedraw  = TRUE;
        }
      } else if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN || Key.UnicodeChar == L'\n' || Key.UnicodeChar == L' ') {
        if (Items[Selected].Action == SharkyActionToggleDefault && Cfg != NULL) {
          /* Cycle DefaultIndex to the next primary OS card and persist to \sharky-boot.cfg */
          UINT32 NextDef = DefaultIndex;
          for (UINT32 Step = 1U; Step <= ItemCount; Step++) {
            UINT32 Cand = (DefaultIndex + Step) % ItemCount;
            if (Items[Cand].Role == SharkyRolePrimary) {
              NextDef = Cand;
              break;
            }
          }
          DefaultIndex = NextDef;
          SharkyStrCopy (Cfg->DefaultMatch, sizeof (Cfg->DefaultMatch), Items[DefaultIndex].ConfigKey);
          BOOLEAN Saved = ShengSaveBootCfg (CfgFsHandle, Cfg);
          if (Saved) {
            if (LangEn) {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "Default OS saved: %a", Items[DefaultIndex].Label);
            } else {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "已将 %a 设为默认启动项", Items[DefaultIndex].Label);
            }
            StatusCol = SHARKY_COL_STATUS_OK;
          } else {
            if (LangEn) {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "Could not save default (EFI volume not writable)");
            } else {
              AsciiSPrint (StatusBuf, sizeof (StatusBuf), "保存默认配置失败 · 未找到 EFI 分区");
            }
            StatusCol = SHARKY_COL_STATUS_WARN;
          }
          CustomToast = TRUE;
          NeedRedraw  = TRUE;
        } else {
          goto chosen;
        }
      }

      if (NeedRedraw) {
        if (!CustomToast) {
          StatusCol = SHARKY_COL_STATUS_MUTED;
          ShengFormatCountdownStatus (LangEn, FALSE, 0U, Items[Selected].Label, StatusBuf, sizeof (StatusBuf));
        }
        if (UseGop) {
          SHARKY_RECT Dirty;
          SharkyMenuRenderInteractive (&Fb, LayoutPtr, Selected, DefaultIndex, 0U, StatusBuf, StatusCol, &Dirty);
          ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, &Dirty);
        } else if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
          Print (L"\r\n  Xiaomi Pad 6S Pro Boot Manager\r\n\r\n");
          for (UINT32 I = 0U; I < ItemCount; I++) {
            Print (L"  %s %a%s\r\n", (I == Selected) ? L">" : L" ", Items[I].Label, (I == DefaultIndex) ? L" [DEFAULT]" : L"");
          }
        }
      }
    }

    if (Wn8030 != NULL && Wn8030->Active) {
      /* 5 x 10 ms sub-slices give <10 ms WN8030 key latency while preserving 50 ms countdown cadence */
      for (UINT32 Sub = 0U; Sub < 5U; Sub++) {
        gBS->Stall (10000);
        ShengWn8030Service (Wn8030, 10U);
        if (Wn8030->QueueCount > 0U) {
          break;
        }
      }
      if (Wn8030->QueueCount > 0U) {
        continue;
      }
    } else {
      gBS->Stall (50000);
    }

    if (Countdown) {
      ElapsedSlices++;
      if (ElapsedSlices >= TotalSlices) {
        goto chosen;
      }
      if (UseGop && ((ElapsedSlices & 1U) == 0U)) {
        UINT32 ProgPermille = ((TotalSlices - ElapsedSlices) * 1000U) / TotalSlices;
        UINT32 RemSec = ((TotalSlices - ElapsedSlices) + 19U) / 20U;
        if (RemSec != LastRemSec) {
          LastRemSec = RemSec;
          ShengFormatCountdownStatus (LangEn, TRUE, RemSec, Items[Selected].Label, StatusBuf, sizeof (StatusBuf));
        }
        SHARKY_RECT RingDirty;
        SharkyMenuUpdateCountdown (&Fb, LayoutPtr, ProgPermille, StatusBuf, SHARKY_COL_STATUS_TX, &RingDirty);
        ShengPresentMenu (Gop, &Fb, DirectPixels, UseBltOnly, &RingDirty);
      }
    }
  }

chosen:
  /* Mandatory cold-reset teardown of WN8030 & QUP2 SE1 on EVERY exit path before OS handoff! */
  if (Wn8030 != NULL) {
    DEBUG ((DEBUG_ERROR, "[WN8030] shutdown: active=%u frames=%u keys=%u err=%u\n",
            (UINT32)Wn8030->Active, Wn8030->FramesRead, Wn8030->KeysQueued, Wn8030->I2cErrors));
    ShengWn8030Shutdown (Wn8030);
    FreePool (Wn8030);
    Wn8030 = NULL;
  }
  if (DefaultIndexIo != NULL) {
    *DefaultIndexIo = DefaultIndex;
  }
  FreePool (LayoutPtr);
  FreePool (SpecPtr);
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

/* Read an entire file from an open FAT root into a <4 GiB EfiBootServicesData buffer
 * (keeps large initrd like scratch-data.img out of the 0x8C0000000+ XNU high-bank window). */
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
  UINTN              InfoSz = 0;
  UINTN              FileSz = 0;
  UINTN              Pages  = 0;
  VOID               *Buf   = NULL;

  *OutBuf   = NULL;
  *OutSize  = 0;
  *OutPages = 0;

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
  if (!EFI_ERROR (Status) && Actual != FileSz) {
    Status = EFI_DEVICE_ERROR;
  }

Done:
  if (Info != NULL) { FreePool (Info); }
  if (File != NULL) { File->Close (File); }
  if (EFI_ERROR (Status)) {
    if (Buf != NULL) {
      if (Pages != 0) {
        gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)Buf, Pages);
      } else {
        FreePool (Buf);
      }
    }
    return Status;
  }
  *OutBuf   = Buf;
  *OutSize  = FileSz;
  *OutPages = Pages;
  return EFI_SUCCESS;
}

/* Direct macOS 27.3 handoff via DarwinBoot (gUniXNULoaderProtocolGuid):
 *   - ZERO second boot menu (stays inside 幻梦OuO starry-night boot manager)
 *   - NEVER invokes ShengWindowsPrep (apps_smmu, PCIe0, WCN7850, USB3 stay clean)
 *   - NEVER signals ReadyToBoot (KernelErrataPatcherLib stays completely dormant)
 *   - DarwinBoot quiesces UFSHCI, detaches UFS SID 0x0060, and arms uefi-watchdog=1 pre-EBS */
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
  UINTN                            InitrdSz = 0;
  UINTN                            InitrdPages = 0;
  CHAR16                           *KernelW = NULL;
  CHAR16                           *ArgsW   = NULL;

  if (FsHandle == NULL || Entry == NULL || !Entry->Valid || Entry->KernelPath[0] == '\0') {
    DEBUG ((DEBUG_ERROR, "[MACOS] ERR: Invalid UniXNU entry\n"));
    return;
  }

  ShengRefreshActiveSlotABootAttrs ();

  Status = gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Loader);
  if (EFI_ERROR (Status) || Loader == NULL || Loader->Boot == NULL) {
    DEBUG ((DEBUG_ERROR, "[MACOS] ERR: DarwinBoot (gUniXNULoaderProtocolGuid) not installed: %r\n", Status));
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
  if (KernelW == NULL || ArgsW == NULL) {
    DEBUG ((DEBUG_ERROR, "[MACOS] ERR: Out of memory for kernel/args strings\n"));
    goto Fail;
  }
  ShengAsciiToUtf16 (Entry->KernelPath, KernelW, SHARKY_CFG_PATH_CAP);
  ShengAsciiToUtf16 (Entry->Args, ArgsW, SHARKY_UNIXNU_ARGS_CAP);

  if (Entry->InitrdPath[0] != '\0') {
    CHAR16 InitrdW[SHARKY_CFG_PATH_CAP];
    ShengAsciiToUtf16 (Entry->InitrdPath, InitrdW, SHARKY_CFG_PATH_CAP);
    DEBUG ((DEBUG_ERROR, "[MACOS] Loading initrd %s into low RAM...\n", InitrdW));
    Status = ShengReadFileLowRam (Root, InitrdW, SIZE_128MB, &Initrd, &InitrdSz, &InitrdPages);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[MACOS] ERR: Failed reading initrd %s: %r\n", InitrdW, Status));
      goto Fail;
    }
    DEBUG ((DEBUG_ERROR, "[MACOS] Initrd loaded: %u bytes @ 0x%lx (lowPages=%u)\n",
            (UINT32)InitrdSz, (UINT64)(UINTN)Initrd, (UINT32)InitrdPages));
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
  Request.Volume         = FsHandle;
  Request.KernelPath     = KernelW;
  Request.BootArgs       = (ArgsW[0] != L'\0') ? ArgsW : NULL;
  Request.DeviceTree     = NULL;
  Request.DeviceTreeSize = 0;
  Request.Ramdisk        = Initrd;
  Request.RamdiskSize    = InitrdSz;
  Request.Kexts          = NULL;
  Request.KextCount      = 0;

  DEBUG ((DEBUG_ERROR, "[MACOS] Invoking DarwinBoot->Boot(%s) directly (no KEP, no Windows prep)...\n", KernelW));
  Status = Loader->Boot (Loader, &Request);
  DEBUG ((DEBUG_ERROR, "[MACOS] ERR: DarwinBoot->Boot returned %r\n", Status));

Fail:
  if (Root != NULL) { Root->Close (Root); }
  if (Initrd != NULL) {
    if (InitrdPages != 0) {
      gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)Initrd, InitrdPages);
    } else {
      FreePool (Initrd);
    }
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

STATIC VOID
ShengPaintDiagSquare (
  IN UINT64  FbBase,
  IN UINT32  FbW,
  IN UINT32  FbH,
  IN UINT32  FbStride,
  IN UINT32  Slot,
  IN UINT32  Bgra,
  IN BOOLEAN FlushCache
  )
{
  if (FbBase == 0 || FbW < 256U || FbH < 96U || FbStride < FbW || Slot >= 4U) {
    return;
  }
  UINT32 X0 = FbW - 220U + Slot * 48U;
  UINT32 Y0 = FbH - 64U;
  volatile UINT32 *Px = (volatile UINT32 *)(UINTN)FbBase;
  for (UINT32 Y = 0U; Y < 32U; Y++) {
    volatile UINT32 *Row = Px + (UINTN)(Y0 + Y) * (UINTN)FbStride + (UINTN)X0;
    for (UINT32 X = 0U; X < 32U; X++) {
      Row[X] = Bgra;
    }
    if (FlushCache) {
      WriteBackDataCacheRange ((VOID *)(UINTN)Row, 32U * sizeof (UINT32));
    }
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

/* Disable interrupts, arch timers, GICv3 group1 IRQ, I-cache/D-cache/MMU/align check,
 * invalidate TLB, optionally paint Slot 3 GREEN square directly to uncached VRAM,
 * and branch to ARM64 Linux Image with x0=FdtPa, x1=x2=x3=0. */
STATIC VOID __attribute__((noinline, noreturn))
ShengEnterArm64Linux (
  IN UINT64 FdtPa,
  IN UINT64 KernelEntryPa,
  IN UINT64 FbSquareAddr,
  IN UINT64 FbRowBytes
  )
{
  register UINT64 R0 __asm__("x0") = FdtPa;
  register UINT64 R4 __asm__("x4") = KernelEntryPa;
  register UINT64 R6 __asm__("x6") = FbSquareAddr;
  register UINT64 R7 __asm__("x7") = FbRowBytes;
  __asm__ volatile (
    "msr daifset, #15\n\t"
    "msr cntp_ctl_el0, xzr\n\t"
    "msr cntv_ctl_el0, xzr\n\t"
    "msr S3_0_C12_C12_7, xzr\n\t"
    "dsb sy\n\t"
    "ic iallu\n\t"
    "dsb sy\n\t"
    "isb\n\t"
    "mrs x5, sctlr_el1\n\t"
    "bic x5, x5, #0xF\n\t"
    "bic x5, x5, #0x1000\n\t"
    "msr sctlr_el1, x5\n\t"
    "isb\n\t"
    "tlbi vmalle1\n\t"
    "dsb sy\n\t"
    "isb\n\t"
    "cbz x6, 3f\n\t"
    "mov x8, x6\n\t"
    "mov w11, #0xFF00\n\t"
    "movk w11, #0xFF00, lsl #16\n\t"
    "mov x9, #32\n\t"
    "1:\n\t"
    "mov x10, #128\n\t"
    "2:\n\t"
    "subs x10, x10, #4\n\t"
    "str w11, [x8, x10]\n\t"
    "b.ne 2b\n\t"
    "add x8, x8, x7\n\t"
    "subs x9, x9, #1\n\t"
    "b.ne 1b\n\t"
    "dsb sy\n\t"
    "3:\n\t"
    "mov x1, xzr\n\t"
    "mov x2, xzr\n\t"
    "mov x3, xzr\n\t"
    "br  x4\n\t"
    :
    : "r"(R0), "r"(R4), "r"(R6), "r"(R7)
    : "x1", "x2", "x3", "x5", "x8", "x9", "x10", "x11", "memory"
    );
  for (;;) {}
}

STATIC EFI_STATUS
ShengAllocLowAligned2Mb (
  IN  UINTN                 Size,
  OUT EFI_PHYSICAL_ADDRESS *OutRawAddr,
  OUT UINTN                *OutRawPages,
  OUT UINT64               *OutAlignedBase
  )
{
  if (Size == 0 || OutRawAddr == NULL || OutRawPages == NULL || OutAlignedBase == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  UINTN TotalBytes = Size + (UINTN)SHARKY_ARM64_ALIGN_2MB;
  UINTN Pages = EFI_SIZE_TO_PAGES (TotalBytes);
  EFI_PHYSICAL_ADDRESS Raw = 0xFFFFFFFFULL;
  EFI_STATUS St = gBS->AllocatePages (AllocateMaxAddress, EfiLoaderData, Pages, &Raw);
  if (EFI_ERROR (St)) {
    St = gBS->AllocatePages (AllocateAnyPages, EfiLoaderData, Pages, &Raw);
    if (EFI_ERROR (St)) {
      return St;
    }
  }
  UINT64 Aligned = ((UINT64)Raw + (SHARKY_ARM64_ALIGN_2MB - 1ULL)) & ~(SHARKY_ARM64_ALIGN_2MB - 1ULL);
  *OutRawAddr     = Raw;
  *OutRawPages    = Pages;
  *OutAlignedBase = Aligned;
  return EFI_SUCCESS;
}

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

/* Direct pure Slot-A boot of HarmonyOS 7 (GKI 5.15.178 ARM64 Image + initrd.img + hmos.dtb)
 * from ESP \EFI\HarmonyOS\, leaving Slot B completely free for Debian 14!
 *   - NEVER invokes ShengWindowsPrep
 *   - NEVER signals ReadyToBoot (KEP stays dormant) */
STATIC VOID
ShengBootHarmonyOs (
  IN EFI_HANDLE FsHandle,
  IN UINT32     FsIndex,
  IN UINTN      UfsCount,
  IN UINTN      BlkCount
  )
{
  EFI_STATUS                       Status;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs          = NULL;
  EFI_FILE_PROTOCOL               *Root        = NULL;
  EFI_FILE_PROTOCOL               *ImgFile     = NULL;
  EFI_FILE_PROTOCOL               *DtbFile     = NULL;
  EFI_FILE_PROTOCOL               *RdFile      = NULL;
  EFI_PHYSICAL_ADDRESS             KernRaw     = 0;
  UINTN                            KernPages   = 0;
  UINT64                           KernBase    = 0;
  UINT64                           KernAllocSz = 0;
  UINT64                           KernEntry   = 0;
  EFI_PHYSICAL_ADDRESS             FdtRaw      = 0;
  UINTN                            FdtPages    = 0;
  UINT64                           FdtBase     = 0;
  UINTN                            FdtSz       = 0;
  EFI_PHYSICAL_ADDRESS             RdRaw       = 0;
  UINTN                            RdPages     = 0;
  UINT64                           RdBase      = 0;
  UINTN                            RdSz        = 0;
  UINTN                            MapCap      = 64U * 1024U;
  EFI_MEMORY_DESCRIPTOR           *Map         = NULL;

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

  /* 1. Validate & load \EFI\HarmonyOS\Image into 2 MiB-aligned <4 GiB RAM */
  UINTN ImgSz = 0;
  Status = ShengReadFileHandleSize (Root, L"\\EFI\\HarmonyOS\\Image", 96U * 1024U * 1024U, &ImgFile, &ImgSz);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Open Image failed: %r\n", Status));
    goto Fail;
  }
  UINT8 HdrBuf[64];
  UINTN HdrRead = sizeof (HdrBuf);
  Status = ImgFile->Read (ImgFile, &HdrRead, HdrBuf);
  SHARKY_ARM64_IMAGE_INFO ImgInfo;
  if (EFI_ERROR (Status) || HdrRead != sizeof (HdrBuf) ||
      !SharkyValidateArm64Image (HdrBuf, ImgSz, &ImgInfo)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Invalid ARM64 Image header (sz=%u)\n", (UINT32)ImgSz));
    goto Fail;
  }
  Status = ImgFile->SetPosition (ImgFile, 0);
  if (EFI_ERROR (Status)) {
    goto Fail;
  }
  UINT64 Needed = ImgInfo.TextOffset + (UINT64)ImgSz;
  if (Needed > ImgInfo.AllocSize) {
    ImgInfo.AllocSize = (Needed + (SHARKY_ARM64_ALIGN_2MB - 1ULL)) & ~(SHARKY_ARM64_ALIGN_2MB - 1ULL);
  }
  if (ImgInfo.AllocSize > SHARKY_ARM64_MAX_ALLOC_SIZE) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Image AllocSize too large: 0x%lx\n", ImgInfo.AllocSize));
    goto Fail;
  }
  KernAllocSz = ImgInfo.AllocSize;
  Status = ShengAllocLowAligned2Mb ((UINTN)KernAllocSz, &KernRaw, &KernPages, &KernBase);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Allocate kernel pages failed: %r\n", Status));
    goto Fail;
  }
  ZeroMem ((VOID *)(UINTN)KernBase, (UINTN)KernAllocSz);
  KernEntry = KernBase + ImgInfo.TextOffset;
  UINTN ImgActual = ImgSz;
  Status = ImgFile->Read (ImgFile, &ImgActual, (VOID *)(UINTN)KernEntry);
  ImgFile->Close (ImgFile);
  ImgFile = NULL;
  if (EFI_ERROR (Status) || ImgActual != ImgSz) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Read Image failed: %r (%u/%u)\n", Status, (UINT32)ImgActual, (UINT32)ImgSz));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] Image loaded @ 0x%lx (entry=0x%lx sz=%u alloc=0x%lx)\n",
          KernBase, KernEntry, (UINT32)ImgSz, KernAllocSz));

  /* 2. Load \EFI\HarmonyOS\hmos.dtb (<= 2 MiB) into 2 MiB-aligned <4 GiB RAM */
  Status = ShengReadFileHandleSize (Root, L"\\EFI\\HarmonyOS\\hmos.dtb", (UINTN)SHARKY_ARM64_ALIGN_2MB, &DtbFile, &FdtSz);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Open hmos.dtb failed: %r\n", Status));
    goto Fail;
  }
  Status = ShengAllocLowAligned2Mb ((UINTN)SHARKY_ARM64_ALIGN_2MB, &FdtRaw, &FdtPages, &FdtBase);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Allocate DTB pages failed: %r\n", Status));
    goto Fail;
  }
  ZeroMem ((VOID *)(UINTN)FdtBase, (UINTN)SHARKY_ARM64_ALIGN_2MB);
  UINTN DtbActual = FdtSz;
  Status = DtbFile->Read (DtbFile, &DtbActual, (VOID *)(UINTN)FdtBase);
  DtbFile->Close (DtbFile);
  DtbFile = NULL;
  sharky_u32 FdtTotal = 0U;
  if (EFI_ERROR (Status) || DtbActual != FdtSz ||
      !SharkyCheckFdtHeader ((CONST sharky_u8 *)(UINTN)FdtBase, FdtSz, &FdtTotal)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Invalid hmos.dtb (st=%r sz=%u total=%u)\n", Status, (UINT32)FdtSz, FdtTotal));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] DTB loaded @ 0x%lx (sz=%u total=%u)\n", FdtBase, (UINT32)FdtSz, FdtTotal));

  /* 3. Load \EFI\HarmonyOS\initrd.img (<= 192 MiB) into <4 GiB RAM */
  Status = ShengReadFileHandleSize (Root, L"\\EFI\\HarmonyOS\\initrd.img", 192U * 1024U * 1024U, &RdFile, &RdSz);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Open initrd.img failed: %r\n", Status));
    goto Fail;
  }
  RdPages = EFI_SIZE_TO_PAGES (RdSz);
  RdRaw = 0xFFFFFFFFULL;
  Status = gBS->AllocatePages (AllocateMaxAddress, EfiLoaderData, RdPages, &RdRaw);
  if (EFI_ERROR (Status)) {
    Status = gBS->AllocatePages (AllocateAnyPages, EfiLoaderData, RdPages, &RdRaw);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Allocate initrd pages failed: %r\n", Status));
      goto Fail;
    }
  }
  RdBase = (UINT64)RdRaw;
  UINTN RdActual = RdSz;
  Status = RdFile->Read (RdFile, &RdActual, (VOID *)(UINTN)RdBase);
  RdFile->Close (RdFile);
  RdFile = NULL;
  if (EFI_ERROR (Status) || RdActual != RdSz) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Read initrd.img failed: %r (%u/%u)\n", Status, (UINT32)RdActual, (UINT32)RdSz));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] Initrd loaded @ 0x%lx (sz=%u)\n", RdBase, (UINT32)RdSz));

  /* 4. Patch /chosen/linux,initrd-{start,end} in-place */
  sharky_u32 PatchMask = SharkyPatchFdtInitrdInPlace (
                           (sharky_u8 *)(UINTN)FdtBase,
                           FdtSz,
                           RdBase,
                           RdBase + (UINT64)RdSz
                           );
  if (PatchMask != 3U) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: FDT initrd patch failed (mask=0x%x)\n", PatchMask));
    goto Fail;
  }
  DEBUG ((DEBUG_ERROR, "[HMOS] Patched FDT initrd=[0x%lx, 0x%lx)\n", RdBase, RdBase + (UINT64)RdSz));

  Map = AllocatePool (MapCap);
  if (Map == NULL) {
    DEBUG ((DEBUG_ERROR, "[HMOS] ERR: Out of memory for MemoryMap\n"));
    goto Fail;
  }

#if defined(SHENG_FASTBOOT_TEST_BUILD)
  (VOID)ShengWriteMiscBcb ("bootonce-bootloader");
#endif
  ShengFlushLogs (Root, FsIndex, L"\\EFI\\HarmonyOS\\Image", UfsCount, BlkCount);
  Root->Close (Root);
  Root = NULL;

  UINT64 FbBase   = 0;
  UINT32 FbW      = 0;
  UINT32 FbH      = 0;
  UINT32 FbStride = 0;
  {
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = ShengLocateGop ();
    if (Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL &&
        Gop->Mode->FrameBufferBase != 0 &&
        Gop->Mode->Info->PixelFormat != PixelBltOnly) {
      FbBase   = (UINT64)Gop->Mode->FrameBufferBase;
      FbW      = Gop->Mode->Info->HorizontalResolution;
      FbH      = Gop->Mode->Info->VerticalResolution;
      FbStride = Gop->Mode->Info->PixelsPerScanLine;
      if (FbStride < FbW) { FbStride = FbW; }
    }
  }

  ShengClearScreenToBlack (NULL);
  ShengLinuxPreEbsHandoff ();

  {
    UINT64 CurEl = 0, Sctlr = 0;
    __asm__ volatile ("mrs %0, CurrentEL" : "=r"(CurEl));
    __asm__ volatile ("mrs %0, sctlr_el1" : "=r"(Sctlr));
    DEBUG ((DEBUG_ERROR, "[HMOS] EL=%lu SCTLR=0x%lx K=0x%lx DTB=0x%lx RD=0x%lx\n",
            CurEl >> 2, Sctlr, KernEntry, FdtBase, RdBase));
  }

  /* Slot 0: YELLOW = pre-ExitBootServices */
  ShengPaintDiagSquare (FbBase, FbW, FbH, FbStride, 0U, 0xFFFFFF00U, TRUE);

  UINTN      LastAtt = 0U;
  EFI_STATUS LastEbs = EFI_ABORTED;
  for (UINTN Attempt = 0U; Attempt < 4U; Attempt++) {
    UINTN  MapSize = MapCap;
    UINTN  MapKey  = 0;
    UINTN  DescSz  = 0;
    UINT32 DescVer = 0;
    LastAtt = Attempt;
    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSz, &DescVer);
    if (EFI_ERROR (Status)) {
      LastEbs = Status;
      if (Attempt == 0U) { goto Fail; }
      break;
    }
    Status = gBS->ExitBootServices (gImageHandle, MapKey);
    LastEbs = Status;
    if (!EFI_ERROR (Status)) {
      /* Slot 1: CYAN = ExitBootServices OK */
      ShengPaintDiagSquare (FbBase, FbW, FbH, FbStride, 1U, 0xFF00FFFFU, TRUE);
      WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)KernBase, (UINTN)KernAllocSz);
      WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)FdtBase, FdtSz);
      WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)RdBase, RdSz);
      /* Slot 2: MAGENTA = cache flushed */
      ShengPaintDiagSquare (FbBase, FbW, FbH, FbStride, 2U, 0xFFFF00FFU, TRUE);
      /* Slot 3: GREEN painted inside ShengEnterArm64Linux after MMU off, 1 instr before br x4 */
      UINT64 GreenAddr = (FbBase != 0 && FbW >= 256U && FbH >= 96U)
                           ? (FbBase + ((UINT64)(FbH - 64U) * (UINT64)FbStride + (UINT64)(FbW - 220U + 3U * 48U)) * 4ULL)
                           : 0ULL;
      ShengEnterArm64Linux (FdtBase, KernEntry, GreenAddr, (UINT64)FbStride * 4ULL);
    }
    if (Status != EFI_INVALID_PARAMETER) {
      break;
    }
  }
  /* Slot 1: RED = ExitBootServices / GetMemoryMap failed */
  ShengPaintDiagSquare (FbBase, FbW, FbH, FbStride, 1U, 0xFFFF0000U, TRUE);
  DEBUG ((DEBUG_ERROR, "[HMOS] EBS FAIL att=%u st=%r\n", (UINT32)LastAtt, LastEbs));
#if defined(SHENG_FASTBOOT_TEST_BUILD)
  ShengBcbReboot ("bootonce-bootloader");
#endif
  gBS->Stall (15000000);
  return;

Fail:
  if (ImgFile != NULL) { ImgFile->Close (ImgFile); }
  if (DtbFile != NULL) { DtbFile->Close (DtbFile); }
  if (RdFile != NULL)  { RdFile->Close (RdFile); }
  if (Root != NULL)    { Root->Close (Root); }
  if (Map != NULL)     { FreePool (Map); }
  if (KernRaw != 0)    { gBS->FreePages (KernRaw, KernPages); }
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

  DEBUG ((DEBUG_ERROR, "[BOOT] 3. GPT repair + dualboot slot migration check...\n"));
  ShengRepairAllUfsGptHeaders ();
  ShengAutoMigrateLegacyToDualbootSlot ();

  /* Dynamic OS discovery across all mounted FAT32 volumes + NVRAM + UFS boot slots */
  SHARKY_BOOT_CFG Cfg;
  SharkyInitBootCfg (&Cfg);

  SHENG_HW_TELEMETRY Hw;
  ShengDetectHwTelemetry (&Hw);
  DEBUG ((DEBUG_ERROR, "[BOOT] 4. HW: ram=%uGB stor=%uGB winMiB=%Lu macMiB=%Lu lnxMiB=%Lu udMiB=%Lu macRoot=%u udMac=%u\n",
          Hw.RamGb, Hw.StorageGb, Hw.Win11Bytes >> 20, Hw.MacOsBytes >> 20, Hw.LinuxBytes >> 20,
          Hw.UserdataBytes >> 20, Hw.MacOsHasRoot ? 1U : 0U, Hw.UserdataHasMacOsRoot ? 1U : 0U));

  SHARKY_NVRAM_HINT NvHints[16];
  UINT32 NvHintCount = ShengLoadNvramBootHints (NvHints, 16U);

  SHARKY_MENU_ITEM Items[SHARKY_MENU_MAX_ITEMS];
  UINT32 ItemCount = 0U;
  /* Reserve slots at the end for Slot A/B OSes + Utility pills (Toggle Default, Fastboot, Power Off) */
  SHARKY_SLOT ActiveSlot = SharkySlotNone;
  SHARKY_BOOTIMG_KIND KindA = SharkyBootImgUnknown;
  SHARKY_BOOTIMG_KIND KindB = SharkyBootImgUnknown;
  UINT32 OsVerA = 0U, OsVerB = 0U;
  SHARKY_SWITCH_DECISION AndroidDec = SharkySwitchNoAction;
  UINT32 AndroidOsVer = 0U;
  ShengProbeBootSlots (&ActiveSlot, &KindA, &KindB, &OsVerA, &OsVerB, &AndroidDec, &AndroidOsVer);
  DEBUG ((DEBUG_ERROR, "[BOOT] 5. active=%a kindA=%u kindB=%u AndroidDec=%u OsVer=0x%x NvHints=%u\n",
          (ActiveSlot == SharkySlotA) ? "a" : ((ActiveSlot == SharkySlotB) ? "b" : "?"),
          (UINT32)KindA, (UINT32)KindB, (UINT32)AndroidDec, AndroidOsVer, NvHintCount));
  BOOLEAN HasAndroid = (AndroidDec != SharkySwitchNoAction);
  UINT32  MaxEfiItems = SHARKY_MENU_MAX_ITEMS - (HasAndroid ? 5U : 3U);

  BOOLEAN HasWin11 = FALSE;
  BOOLEAN HasMacOs = FALSE;
  BOOLEAN HasHarmonyOs = FALSE;
  BOOLEAN HasWinPe = FALSE;
  BOOLEAN HasOtherEfi = FALSE;
  EFI_HANDLE CfgFsHandle = NULL;
  EFI_HANDLE WinEspHandle = NULL;
  EFI_HANDLE WinPeHandle = NULL;
  UINT32     WinPeFsIdx  = 0U;
  SHARKY_UNIXNU_ENTRY *MacOsEntry = NULL;
  CHAR8      BlsSystemdTitle[SHARKY_MENU_LABEL_MAX];
  BlsSystemdTitle[0] = '\0';

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);
  if (!EFI_ERROR (Status) && Handles != NULL && HandleCount > 0) {
    /* Pass A: Read optional \sharky-boot.cfg + \loader\entries\*.conf across volumes */
    UINT8 *Scratch = AllocatePool (65536);
    if (Scratch != NULL) {
      for (UINTN I = 0; I < HandleCount; I++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) { continue; }
        if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) { continue; }

        UINTN CfgSz = ShengReadSmallFile (Root, L"\\sharky-boot.cfg", Scratch, 4096);
        if (CfgSz > 0) {
          SharkyParseBootCfg ((CONST CHAR8 *)Scratch, CfgSz, &Cfg);
          if (CfgFsHandle == NULL) {
            CfgFsHandle = Handles[I];
          }
        }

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
          if (WinEspHandle == NULL) {
            WinEspHandle = Handles[I];
          }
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
                SharkyStrCopy (WinLbl, sizeof (WinLbl), "Windows 11");
              }
            }
          }
          UINT32 BeforeCount = ItemCount;
          ShengAddEfiEntry (Items, &ItemCount, MaxEfiItems, Handles[I], (UINT32)I, WinLbl, "\\EFI\\Microsoft\\Boot\\bootmgfw.efi");
          if (ItemCount > BeforeCount) {
            SHARKY_MENU_ITEM *WIt = &Items[ItemCount - 1U];
            WIt->Icon = SharkyIconWindows;
            SharkyStrCopy (WIt->ConfigKey, sizeof (WIt->ConfigKey), "Windows 11");
            UINT32 WinGib = ShengBytesToGiBRounded (Hw.Win11Bytes);
            if (WinGib > 0U) {
              if (Cfg.Lang == SHARKY_LANG_EN) {
                AsciiSPrint (WIt->Subtitle, sizeof (WIt->Subtitle), "ARM64 Desktop · %u GB NTFS", WinGib);
              } else {
                AsciiSPrint (WIt->Subtitle, sizeof (WIt->Subtitle), "ARM64 桌面系统 · %u GB NTFS", WinGib);
              }
            } else {
              SharkyCopyUtf8 (WIt->Subtitle, sizeof (WIt->Subtitle),
                (Cfg.Lang == SHARKY_LANG_EN) ? "ARM64 Desktop" : "ARM64 桌面系统");
            }
          }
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
                  if (CfgFsHandle == NULL) {
                    CfgFsHandle = Handles[I];
                  }
                  SHARKY_MENU_ITEM *MIt = &Items[ItemCount++];
                  ZeroMem (MIt, sizeof (*MIt));
                  MIt->Action   = SharkyActionMacOs;
                  MIt->Icon     = SharkyIconMacOs;
                  MIt->Role     = SharkyRolePrimary;
                  MIt->FsHandle = Handles[I];
                  MIt->FsIndex  = (UINT32)I;
                  SharkyStrCopy (MIt->ConfigKey, sizeof (MIt->ConfigKey), "macOS");
                  if (Cfg.MacOsLabel[0] != '\0') {
                    SharkyCopyLabel (MIt->Label, sizeof (MIt->Label), Cfg.MacOsLabel);
                  } else if (Cand->Title[0] != '\0' &&
                             !SharkyStrCaseEq (Cand->Title, "Boot") &&
                             !SharkyStrCaseEq (Cand->Title, "UniXNU")) {
                    SharkyCopyLabel (MIt->Label, sizeof (MIt->Label), Cand->Title);
                  } else {
                    SharkyCopyLabel (MIt->Label, sizeof (MIt->Label), "macOS 27.3");
                  }
                  UINT32 MacGib = ShengBytesToGiBRounded ((Hw.MacOsBytes > 0U) ? Hw.MacOsBytes : Hw.UserdataBytes);
                  if (MacGib > 0U) {
                    if (Cfg.Lang == SHARKY_LANG_EN) {
                      AsciiSPrint (MIt->Subtitle, sizeof (MIt->Subtitle), "Apple Silicon · %u GB APFS", MacGib);
                    } else {
                      AsciiSPrint (MIt->Subtitle, sizeof (MIt->Subtitle), "苹果桌面系统 · %u GB APFS", MacGib);
                    }
                  } else {
                    SharkyCopyUtf8 (MIt->Subtitle, sizeof (MIt->Subtitle),
                      (Cfg.Lang == SHARKY_LANG_EN) ? "Apple Silicon · APFS" : "苹果桌面系统 · APFS");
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
            ShengFileExistsOnRoot (Root, L"\\EFI\\HarmonyOS\\initrd.img") &&
            ShengFileExistsOnRoot (Root, L"\\EFI\\HarmonyOS\\hmos.dtb")) {
          HasHarmonyOs = TRUE;
          if (CfgFsHandle == NULL) {
            CfgFsHandle = Handles[I];
          }
          SHARKY_MENU_ITEM *HIt = &Items[ItemCount++];
          ZeroMem (HIt, sizeof (*HIt));
          HIt->Action   = SharkyActionHarmonyOs;
          HIt->Icon     = SharkyIconHarmonyOs;
          HIt->Role     = SharkyRolePrimary;
          HIt->FsHandle = Handles[I];
          HIt->FsIndex  = (UINT32)I;
          SharkyStrCopy (HIt->ConfigKey, sizeof (HIt->ConfigKey), "HarmonyOS");
          SharkyCopyLabel (HIt->Label, sizeof (HIt->Label),
                           (Cfg.HarmonyOsLabel[0] != '\0') ? Cfg.HarmonyOsLabel : "HarmonyOS 7");
          UINT32 HmosGib = ShengBytesToGiBRounded (Hw.HmosBytes);
          if (HmosGib > 0U) {
            if (Cfg.Lang == SHARKY_LANG_EN) {
              AsciiSPrint (HIt->Subtitle, sizeof (HIt->Subtitle), "HarmonyOS Desktop · %u GB", HmosGib);
            } else {
              AsciiSPrint (HIt->Subtitle, sizeof (HIt->Subtitle), "鸿蒙桌面系统 · %u GB", HmosGib);
            }
          } else {
            SharkyCopyUtf8 (HIt->Subtitle, sizeof (HIt->Subtitle),
              (Cfg.Lang == SHARKY_LANG_EN) ? "HarmonyOS Desktop" : "鸿蒙桌面系统");
          }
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

  if (CfgFsHandle == NULL) {
    CfgFsHandle = WinEspHandle;
  }

  /* Suppress dead Android/HyperOS card only when userdata itself holds macOS SHNGROOT
   * (NOT when macOS lives in a dedicated 'unixnu' partition!) or standalone non-dualboot slot. */
  if (Hw.UserdataHasMacOsRoot || (HasMacOs && AndroidDec != SharkySwitchWarmDualboot)) {
    HasAndroid = FALSE;
  }

  BOOLEAN ShowBothSlots = HasAndroid &&
                          (SharkyShouldShowBothBootSlots (
                             KindA, KindB,
                             Cfg.SlotALabel[0] != '\0' ? 1U : 0U,
                             Cfg.SlotBLabel[0] != '\0' ? 1U : 0U) != 0U);

  if (ShowBothSlots) {
    /* Dual-slot Quad-Boot cards: Slot A (e.g. PixelOS 17) + Slot B (e.g. Debian) */
    if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
      SHARKY_MENU_ITEM *It = &Items[ItemCount++];
      ZeroMem (It, sizeof (*It));
      It->Action     = SharkyActionHyperOs;
      It->TargetSlot = SharkySlotA;
      It->Icon       = SharkyIconHyperOs;
      It->Role       = SharkyRolePrimary;
      SharkyStrCopy (It->ConfigKey, sizeof (It->ConfigKey),
                     (Cfg.SlotALabel[0] != '\0') ? Cfg.SlotALabel : "PixelOS 17");
      SharkyCopyLabel (It->Label, sizeof (It->Label),
                       (Cfg.SlotALabel[0] != '\0') ? Cfg.SlotALabel :
                       ((Cfg.AndroidLabel[0] != '\0') ? Cfg.AndroidLabel : "PixelOS 17"));
      UINT32 UdGib = ShengBytesToGiBRounded (Hw.UserdataBytes);
      if (UdGib > 0U) {
        if (Cfg.Lang == SHARKY_LANG_EN) {
          AsciiSPrint (It->Subtitle, sizeof (It->Subtitle), "Android Tablet OS · %u GB", UdGib);
        } else {
          AsciiSPrint (It->Subtitle, sizeof (It->Subtitle), "原厂平板系统 · %u GB", UdGib);
        }
      } else {
        SharkyCopyUtf8 (It->Subtitle, sizeof (It->Subtitle),
          (Cfg.Lang == SHARKY_LANG_EN) ? "Android Tablet OS" : "原厂平板系统");
      }
    }
    if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
      SHARKY_MENU_ITEM *It = &Items[ItemCount++];
      ZeroMem (It, sizeof (*It));
      It->Action     = SharkyActionHyperOs;
      It->TargetSlot = SharkySlotB;
      It->Icon       = SharkyIconLinux;
      It->Role       = SharkyRolePrimary;
      SharkyStrCopy (It->ConfigKey, sizeof (It->ConfigKey),
                     (Cfg.SlotBLabel[0] != '\0') ? Cfg.SlotBLabel : "Debian");
      SharkyCopyLabel (It->Label, sizeof (It->Label),
                       (Cfg.SlotBLabel[0] != '\0') ? Cfg.SlotBLabel : "Debian");
      UINT32 LnxGib = ShengBytesToGiBRounded (Hw.LinuxBytes);
      if (LnxGib > 0U) {
        if (Cfg.Lang == SHARKY_LANG_EN) {
          AsciiSPrint (It->Subtitle, sizeof (It->Subtitle), "Linux Desktop · %u GB", LnxGib);
        } else {
          AsciiSPrint (It->Subtitle, sizeof (It->Subtitle), "Linux 桌面系统 · %u GB", LnxGib);
        }
      } else {
        SharkyCopyUtf8 (It->Subtitle, sizeof (It->Subtitle),
          (Cfg.Lang == SHARKY_LANG_EN) ? "Linux Desktop" : "Linux 桌面系统");
      }
    }
  } else if (HasAndroid && ItemCount < SHARKY_MENU_MAX_ITEMS) {
    /* Add dynamically-detected Android/HyperOS primary OS card */
    SHARKY_MENU_ITEM *It = &Items[ItemCount++];
    ZeroMem (It, sizeof (*It));
    It->Action     = SharkyActionHyperOs;
    It->TargetSlot = SharkySlotNone;
    It->Icon       = SharkyIconHyperOs;
    It->Role       = SharkyRolePrimary;
    SharkyStrCopy (It->ConfigKey, sizeof (It->ConfigKey), "HyperOS");
    if (Cfg.AndroidLabel[0] != '\0') {
      SharkyCopyLabel (It->Label, sizeof (It->Label), Cfg.AndroidLabel);
    } else if (Cfg.Lang == SHARKY_LANG_EN) {
      SharkyCopyLabel (It->Label, sizeof (It->Label), "HyperOS");
    } else {
      SharkyCopyLabel (It->Label, sizeof (It->Label), "小米澎湃 OS");
    }
    UINT32 UdGib = ShengBytesToGiBRounded (Hw.UserdataBytes);
    CHAR8 AndVer[32];
    AndVer[0] = '\0';
    (VOID)SharkyFormatAndroidOsVersion (AndroidOsVer, AndVer, sizeof (AndVer));
    if (UdGib > 0U) {
      if (Cfg.Lang == SHARKY_LANG_EN) {
        AsciiSPrint (It->Subtitle, sizeof (It->Subtitle), "%a · %u GB",
                     (AndVer[0] != '\0') ? AndVer : "Xiaomi Tablet OS", UdGib);
      } else {
        AsciiSPrint (It->Subtitle, sizeof (It->Subtitle), "原厂平板系统 · %u GB", UdGib);
      }
    } else {
      SharkyCopyUtf8 (It->Subtitle, sizeof (It->Subtitle),
        (Cfg.Lang == SHARKY_LANG_EN) ? ((AndVer[0] != '\0') ? AndVer : "Xiaomi Tablet OS") : "原厂平板系统");
    }
  }

  /* Add Utility Row pills: Toggle Default (when >=2 primary OSes), Fastboot, Power Off */
  UINT32 PrimaryCount = 0U;
  for (UINT32 I = 0U; I < ItemCount; I++) {
    if (Items[I].Role == SharkyRolePrimary) { PrimaryCount++; }
  }
  if (PrimaryCount >= 2U && ItemCount < SHARKY_MENU_MAX_ITEMS) {
    SHARKY_MENU_ITEM *It = &Items[ItemCount++];
    ZeroMem (It, sizeof (*It));
    It->Action = SharkyActionToggleDefault;
    It->Icon   = SharkyIconDefault;
    It->Role   = SharkyRoleUtility;
    SharkyCopyLabel (It->Label, sizeof (It->Label),
                     (Cfg.Lang == SHARKY_LANG_EN) ? "Toggle Default" : "切换默认系统");
  }
  if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
    SHARKY_MENU_ITEM *It = &Items[ItemCount++];
    ZeroMem (It, sizeof (*It));
    It->Action = SharkyActionFastboot;
    It->Icon   = SharkyIconFastboot;
    It->Role   = SharkyRoleUtility;
    SharkyStrCopy (It->ConfigKey, sizeof (It->ConfigKey), "Fastboot");
    if (Cfg.FastbootLabel[0] != '\0') {
      SharkyCopyLabel (It->Label, sizeof (It->Label), Cfg.FastbootLabel);
    } else {
      SharkyCopyLabel (It->Label, sizeof (It->Label),
                       (Cfg.Lang == SHARKY_LANG_EN) ? "Fastboot" : "Fastboot 线刷");
    }
  }
  if (ItemCount < SHARKY_MENU_MAX_ITEMS) {
    SHARKY_MENU_ITEM *It = &Items[ItemCount++];
    ZeroMem (It, sizeof (*It));
    It->Action = SharkyActionPowerOff;
    It->Icon   = SharkyIconPower;
    It->Role   = SharkyRoleUtility;
    SharkyCopyLabel (It->Label, sizeof (It->Label),
                     (Cfg.Lang == SHARKY_LANG_EN) ? "Power Off" : "关机");
  }

  /* Resolve optional default= selection from \sharky-boot.cfg */
  UINT32 DefaultIdx = 0U;
  if (Cfg.DefaultMatch[0] != '\0') {
    for (UINT32 I = 0U; I < ItemCount; I++) {
      if (Items[I].Role != SharkyRolePrimary) { continue; }
      if (SharkyStrCaseContains (Items[I].Label, Cfg.DefaultMatch) ||
          SharkyStrCaseContains (Items[I].ConfigKey, Cfg.DefaultMatch) ||
          (Items[I].Action == SharkyActionHyperOs && Items[I].TargetSlot != SharkySlotB &&
           (SharkyStrCaseContains (Cfg.DefaultMatch, "hyper") || SharkyStrCaseContains (Cfg.DefaultMatch, "android") || SharkyStrCaseContains (Cfg.DefaultMatch, "pixel"))) ||
          (Items[I].Icon == SharkyIconLinux &&
           (SharkyStrCaseContains (Cfg.DefaultMatch, "debian") || SharkyStrCaseContains (Cfg.DefaultMatch, "linux"))) ||
          (Items[I].Action == SharkyActionMacOs &&
           (SharkyStrCaseContains (Cfg.DefaultMatch, "mac") || SharkyStrCaseContains (Cfg.DefaultMatch, "darwin") || SharkyStrCaseContains (Cfg.DefaultMatch, "xnu"))) ||
          (Items[I].Action == SharkyActionHarmonyOs &&
           (SharkyStrCaseContains (Cfg.DefaultMatch, "harmony") || SharkyStrCaseContains (Cfg.DefaultMatch, "hmos"))) ||
          (Items[I].Icon == SharkyIconWindows && SharkyStrCaseContains (Cfg.DefaultMatch, "win"))) {
        DefaultIdx = I;
        break;
      }
    }
  }

  /* Preserve unattended WinPE staging fast-path when ONLY WinPE is staged (no Win11/macOS/HarmonyOS/Linux) */
  BOOLEAN AutoWinPeFast = (!HasWin11 && !HasMacOs && !HasHarmonyOs && HasWinPe && !HasOtherEfi && ItemCount > 0 && Items[0].Action == SharkyActionEfi);

  /* One-shot boot override (once=macos / once=hyperos / once=windows in \sharky-boot.cfg) */
  UINT32 ChosenIdx = DefaultIdx;
  BOOLEAN OnceMatched = FALSE;
  if (!AutoWinPeFast && Cfg.OnceMatch[0] != '\0') {
    for (UINT32 I = 0U; I < ItemCount; I++) {
      if (SharkyStrCaseContains (Items[I].Label, Cfg.OnceMatch) ||
          SharkyStrCaseContains (Items[I].ConfigKey, Cfg.OnceMatch) ||
          (Items[I].Action == SharkyActionHyperOs && Items[I].TargetSlot != SharkySlotB &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "hyper") || SharkyStrCaseContains (Cfg.OnceMatch, "android") || SharkyStrCaseContains (Cfg.OnceMatch, "pixel"))) ||
          (Items[I].Icon == SharkyIconLinux &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "debian") || SharkyStrCaseContains (Cfg.OnceMatch, "linux"))) ||
          (Items[I].Action == SharkyActionMacOs &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "mac") || SharkyStrCaseContains (Cfg.OnceMatch, "darwin") || SharkyStrCaseContains (Cfg.OnceMatch, "xnu"))) ||
          (Items[I].Action == SharkyActionHarmonyOs &&
           (SharkyStrCaseContains (Cfg.OnceMatch, "harmony") || SharkyStrCaseContains (Cfg.OnceMatch, "hmos"))) ||
          (Items[I].Icon == SharkyIconWindows && SharkyStrCaseContains (Cfg.OnceMatch, "win")) ||
          (Items[I].Action == SharkyActionFastboot && SharkyStrCaseContains (Cfg.OnceMatch, "fastboot"))) {
        ChosenIdx = I;
        OnceMatched = TRUE;
        break;
      }
    }
    /* Always consume once= immediately before booting so it never boot-loops */
    Cfg.OnceMatch[0] = '\0';
    (VOID)ShengSaveBootCfg (CfgFsHandle, &Cfg);
    if (OnceMatched) {
      DEBUG ((DEBUG_ERROR, "[BOOT] Consumed once= override -> booting '%a' immediately\n", Items[ChosenIdx].Label));
      ShengClearScreenToBlack (NULL);
    }
  }

  DEBUG ((DEBUG_ERROR, "[BOOT] 6. Summary: items=%u def=%u win=%u mac=%u hmos=%u and=%u autoPe=%u once=%u\n",
          ItemCount, DefaultIdx, HasWin11 ? 1U : 0U, HasMacOs ? 1U : 0U, HasHarmonyOs ? 1U : 0U,
          HasAndroid ? 1U : 0U, AutoWinPeFast ? 1U : 0U, OnceMatched ? 1U : 0U));
  if (!OnceMatched) {
    ChosenIdx = ShengShowDynamicBootMenu (Items, ItemCount, &DefaultIdx, &Cfg, CfgFsHandle, &Hw, AutoWinPeFast);
  }
  SHARKY_MENU_ITEM *Chosen = &Items[ChosenIdx];

  /* Optional remember_last=1 persistence */
  if (!OnceMatched && Cfg.RememberLast && Chosen->Role == SharkyRolePrimary && Chosen->ConfigKey[0] != '\0' &&
      !SharkyStrCaseEq (Cfg.DefaultMatch, Chosen->ConfigKey)) {
    SharkyStrCopy (Cfg.DefaultMatch, sizeof (Cfg.DefaultMatch), Chosen->ConfigKey);
    (VOID)ShengSaveBootCfg (CfgFsHandle, &Cfg);
  }

  if (Chosen->Action == SharkyActionPowerOff) {
    if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
    if (Handles != NULL) { FreePool (Handles); }
    ShengPowerOff ();
    return;
  }
  if (Chosen->Action == SharkyActionHyperOs) {
    SHARKY_SLOT Target = Chosen->TargetSlot;
    if (MacOsEntry != NULL) { FreePool (MacOsEntry); }
    if (Handles != NULL) { FreePool (Handles); }
    ShengBootSlot (Target);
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

  /* Run deferred Windows hardware bring-up (USB0/QUP SMMU, WCN7850 rails, USB3, PCIe0 ECAM,
   * coherent SMMU CBs) ONLY after Windows / EFI OS is chosen — never on macOS! */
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
