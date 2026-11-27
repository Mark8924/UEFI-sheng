#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/ScsiPassThruExt.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/UfsHostController.h>

STATIC VOID
ShengConPrint (IN CONST CHAR16 *Msg)
{
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->OutputString (gST->ConOut, (CHAR16 *)Msg);
  }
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
ShengTryBootFromAllFs (VOID)
{
  EFI_STATUS  Status;
  UINTN       AllCount = 0;
  EFI_HANDLE  *HandleBuf = NULL;
  UINTN       HandleCount = 0;
  EFI_HANDLE  *Handles = NULL;
  CHAR16      Line[160];
  CONST CHAR16 *Paths[] = {
    L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi",
    L"\\EFI\\Boot\\bootaa64.efi"
  };

  /* Explicitly connect every controller recursively so UfsPassThruDxe -> ScsiBus -> ScsiDisk -> Partition -> Fat bind! */
  if (!EFI_ERROR (gBS->LocateHandleBuffer (AllHandles, NULL, NULL, &AllCount, &HandleBuf))) {
    for (UINTN I = 0; I < AllCount; I++) {
      gBS->ConnectController (HandleBuf[I], NULL, NULL, TRUE);
    }
    FreePool (HandleBuf);
  }

  UINTN UfsCount  = ShengCountProtocol (&gEdkiiUfsHostControllerProtocolGuid);
  UINTN ScsiCount = ShengCountProtocol (&gEfiExtScsiPassThruProtocolGuid);
  UINTN BlkCount  = ShengCountProtocol (&gEfiBlockIoProtocolGuid);
  UINTN FsCount   = ShengCountProtocol (&gEfiSimpleFileSystemProtocolGuid);

  UnicodeSPrint (Line, sizeof (Line),
                 L"\r\n[WinUEFI-sheng] UFS=%u SCSI=%u BLK=%u FS=%u\r\n",
                 (UINT32)UfsCount, (UINT32)ScsiCount, (UINT32)BlkCount, (UINT32)FsCount);
  ShengConPrint (Line);
  DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: UFS=%u SCSI=%u BLK=%u FS=%u\n",
          (UINT32)UfsCount, (UINT32)ScsiCount, (UINT32)BlkCount, (UINT32)FsCount));

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status) || HandleCount == 0) {
    ShengConPrint (L"[WinUEFI-sheng] No FAT32 volumes mounted!\r\n");
    gBS->Stall (8000000);
    return;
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
        Root->Close (Root);
        EFI_DEVICE_PATH_PROTOCOL *DevPath = FileDevicePath (Handles[I], Paths[P]);
        EFI_HANDLE ImageHandle = NULL;
        UnicodeSPrint (Line, sizeof (Line), L"[WinUEFI-sheng] Booting %s (FS #%u)...\r\n", Paths[P], (UINT32)I);
        ShengConPrint (Line);
        DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: Found %s on FS[%u], launching...\n", Paths[P], (UINT32)I));
        Status = gBS->LoadImage (TRUE, gImageHandle, DevPath, NULL, 0, &ImageHandle);
        UnicodeSPrint (Line, sizeof (Line), L"[WinUEFI-sheng] LoadImage -> %r\r\n", Status);
        ShengConPrint (Line);
        DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: LoadImage -> %r\n", Status));
        if (!EFI_ERROR (Status)) {
          Status = gBS->StartImage (ImageHandle, NULL, NULL);
          UnicodeSPrint (Line, sizeof (Line), L"[WinUEFI-sheng] StartImage -> %r\r\n", Status);
          ShengConPrint (Line);
          DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: StartImage returned -> %r\n", Status));
        }
        if (DevPath != NULL) {
          FreePool (DevPath);
        }
      } else {
        Root->Close (Root);
      }
    }
  }
  FreePool (Handles);
}
