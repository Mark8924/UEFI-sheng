#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Protocol/SimpleFileSystem.h>

STATIC VOID
ShengTryBootFromAllFs (VOID)
{
  EFI_STATUS                        Status;
  UINTN                             HandleCount = 0;
  EFI_HANDLE                        *Handles = NULL;
  CONST CHAR16                      *Paths[] = {
    L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi",
    L"\\EFI\\Boot\\bootaa64.efi"
  };

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);
  DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: LocateHandleBuffer(SimpleFS) -> %r count=%u\n", Status, (UINT32)HandleCount));
  if (EFI_ERROR (Status) || HandleCount == 0) {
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
        DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: Found %s on FS[%u], launching...\n", Paths[P], (UINT32)I));
        Status = gBS->LoadImage (TRUE, gImageHandle, DevPath, NULL, 0, &ImageHandle);
        DEBUG ((DEBUG_ERROR, "WinUEFI-sheng: LoadImage -> %r\n", Status));
        if (!EFI_ERROR (Status)) {
          Status = gBS->StartImage (ImageHandle, NULL, NULL);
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
