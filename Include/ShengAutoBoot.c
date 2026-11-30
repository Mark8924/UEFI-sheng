#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/ScsiPassThruExt.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/UfsHostController.h>
#include "ShengBootGuard.h"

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

/* Interactive 5-second Boot Menu: Vol+/Vol- to select, Power to confirm.
 * Returns 0 = Windows 11, 1 = WinPE Installer (if present), or handles Fastboot/Recovery/PowerOff directly. */
STATIC UINTN
ShengShowBootMenu (IN BOOLEAN HasWin11, IN BOOLEAN HasWinPe)
{
  /* In automated WinPE-only staging (no Windows 11 installed yet), boot WinPE immediately */
  if (!HasWin11 && HasWinPe) {
    return 1;
  }
  CONST CHAR16 *Items[4] = {
    L"Windows 11 ARM64 (Default)",
    L"Fastboot Mode (Bootloader)",
    L"Recovery Mode (Android / HyperOS)",
    L"Power Off"
  };
  UINTN Selected = 0;
  INTN  TimeoutSec = 5;
  BOOLEAN Countdown = TRUE;

  if (gST->ConOut != NULL) {
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
  }

  for (;;) {
    if (gST->ConOut != NULL) {
      gST->ConOut->ClearScreen (gST->ConOut);
      Print (L"\r\n");
      Print (L"  =====================================================\r\n");
      Print (L"    WinSheng Boot Manager - Xiaomi Pad 6S Pro (SM8550)\r\n");
      Print (L"  =====================================================\r\n\r\n");
      for (UINTN I = 0; I < 4; I++) {
        if (I == Selected) {
          gST->ConOut->SetAttribute (gST->ConOut, EFI_BLACK | EFI_BACKGROUND_LIGHTGRAY);
          Print (L"   > %s   \r\n", Items[I]);
          gST->ConOut->SetAttribute (gST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
        } else {
          Print (L"     %s\r\n", Items[I]);
        }
      }
      Print (L"\r\n  [Vol+/Vol-] Select   [Power] Confirm\r\n");
      if (Countdown) {
        Print (L"  Auto-booting '%s' in %d s...\r\n", Items[Selected], (INT32)TimeoutSec);
      } else {
        Print (L"  Countdown paused. Press [Power] to boot '%s'.\r\n", Items[Selected]);
      }
    }

    /* Poll keys in 50ms slices for 1 second */
    BOOLEAN Redraw = FALSE;
    for (UINTN Slice = 0; Slice < 20; Slice++) {
      EFI_INPUT_KEY Key;
      if (ShengPollKey (&Key)) {
        Countdown = FALSE;
        if (Key.ScanCode == SCAN_UP) {
          Selected = (Selected == 0) ? 3 : (Selected - 1);
          Redraw = TRUE;
          break;
        } else if (Key.ScanCode == SCAN_DOWN) {
          Selected = (Selected + 1) % 4;
          Redraw = TRUE;
          break;
        } else if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN || Key.UnicodeChar == L'\n') {
          goto chosen;
        }
      }
      gBS->Stall (50000);
    }
    if (Redraw) continue;
    if (Countdown) {
      TimeoutSec--;
      if (TimeoutSec <= 0) break;
    }
  }

chosen:
  if (Selected == 1) {
    ShengBcbReboot ("bootonce-bootloader");
  } else if (Selected == 2) {
    ShengBcbReboot ("boot-recovery");
  } else if (Selected == 3) {
    gRT->ResetSystem (EfiResetShutdown, EFI_SUCCESS, 0, NULL);
  }
  return 0;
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
  CONST CHAR16 *Paths[] = {
    L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi",
    L"\\EFI\\Boot\\bootaa64.efi"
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

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status) || HandleCount == 0) {
    DEBUG ((DEBUG_ERROR, "[WIN] ERR: No FAT32 SimpleFS mounted (Status=%r)! Pausing 15s...\n", Status));
    gBS->Stall (15000000);
    return;
  }

  BOOLEAN HasWin11 = FALSE;
  BOOLEAN HasWinPe = FALSE;
  for (UINTN I = 0; I < HandleCount; I++) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
    EFI_FILE_PROTOCOL *Root = NULL, *File = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) continue;
    if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) continue;
    if (!EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Paths[0], EFI_FILE_MODE_READ, 0))) { HasWin11 = TRUE; File->Close (File); }
    if (!EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Paths[1], EFI_FILE_MODE_READ, 0))) { HasWinPe = TRUE; File->Close (File); }
    Root->Close (Root);
  }
  if (HasWin11 || HasWinPe) {
    (VOID)ShengShowBootMenu (HasWin11, HasWinPe);
  }

  for (UINTN P = 0; P < ARRAY_SIZE (Paths); P++) {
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
      Status = Root->Open (Root, &File, (CHAR16 *)Paths[P], EFI_FILE_MODE_READ, 0);
      if (!EFI_ERROR (Status)) {
        File->Close (File);
#if defined(SHENG_FASTBOOT_TEST_BUILD)
        {
          EFI_STATUS BcbSt = ShengWriteMiscBcb ("bootonce-bootloader");
          DEBUG ((DEBUG_ERROR, "[WIN] Test build: wrote misc BCB 'bootonce-bootloader' -> %r\n", BcbSt));
        }
#endif
        ShengFlushLogs (Root, (UINT32)I, Paths[P], UfsCount, BlkCount);
        Root->Close (Root);
        EFI_DEVICE_PATH_PROTOCOL *DevPath = FileDevicePath (Handles[I], Paths[P]);
        EFI_HANDLE ImageHandle = NULL;
        DEBUG ((DEBUG_ERROR, "[WIN] 3. Found %s on FS[%u], signaling ReadyToBoot (KEP) & LoadImage...\n", Paths[P], (UINT32)I));
        EfiSignalEventReadyToBoot ();
        Status = gBS->LoadImage (TRUE, gImageHandle, DevPath, NULL, 0, &ImageHandle);
        DEBUG ((DEBUG_ERROR, "[WIN] 4. LoadImage -> %r\n", Status));
        if (!EFI_ERROR (Status)) {
          DEBUG ((DEBUG_ERROR, "[WIN] 5. Calling StartImage...\n"));
          Status = gBS->StartImage (ImageHandle, NULL, NULL);
          DEBUG ((DEBUG_ERROR, "[WIN] 6. StartImage returned -> %r\n", Status));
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
  DEBUG ((DEBUG_ERROR, "[WIN] ERR: Checked %u FS volumes, no Windows EFI found! Pausing 15s...\n", (UINT32)HandleCount));
  gBS->Stall (15000000);
  FreePool (Handles);
}
