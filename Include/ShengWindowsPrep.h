// SPDX-License-Identifier: MIT
// ShengWindowsPrep.h — Deferred Windows 11 ARM64 hardware bring-up protocol.
//
// In the unified Windows 11 + macOS 27.3 UEFI image, apps_smmu USB0/QUP bypass
// routes, WCN7850 PMIC rails, USB3/PS5169 PHY init, PCIe0 RC/ECAM training, and
// PCIe0/ADSP/CAMSS coherent SMMU context banks must NOT run during DXE init
// because macOS drivers (Sm8550AppsSmmu, Ath12kWifi, QcomDwc3, ShengNovatekTouch)
// reject pre-routed SIDs with -EBUSY or expect PCIe0/WCN7850 in cold reset.
//
// ShengPcie0Dxe installs this protocol at DXE entry without touching hardware.
// ShengAutoBoot.c invokes PrepareForWindows() ONLY after the user selects
// Windows 11 (or WinPE), preserving 100% identical hardware state for both OSes.
#ifndef SHENG_WINDOWS_PREP_H
#define SHENG_WINDOWS_PREP_H

#include <Uefi.h>

#define SHENG_WINDOWS_PREP_PROTOCOL_GUID \
  { 0x9f6b4e12, 0x8550, 0x4a1d, { 0x91, 0xa2, 0x53, 0x48, 0x57, 0x49, 0x4e, 0x01 } }

#define SHENG_WINDOWS_PREP_REVISION  0x00010000U

typedef struct _SHENG_WINDOWS_PREP_PROTOCOL SHENG_WINDOWS_PREP_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *SHENG_WINDOWS_PREP_RUN)(
  IN SHENG_WINDOWS_PREP_PROTOCOL  *This
  );

struct _SHENG_WINDOWS_PREP_PROTOCOL {
  UINT32                  Revision;
  SHENG_WINDOWS_PREP_RUN  PrepareForWindows;
};

#endif
