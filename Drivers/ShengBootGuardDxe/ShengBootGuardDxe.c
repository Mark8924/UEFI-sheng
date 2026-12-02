#include <Uefi.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Guid/EventGroup.h>
#include "../../Include/ShengBootGuard.h"

#if defined(SHENG_FASTBOOT_TEST_BUILD)
STATIC EFI_EVENT mExitBootEvt = NULL;

STATIC VOID ArmTestWatchdog (VOID) {
  /* Arm generous 900s (15-minute) Gunyah hardware watchdog in TEST builds ONLY so
   * slow WinPE DISM Apply-Image + Add-Driver completes comfortably while any true
   * pre-EBS Recovery hang, boot-spinner hang, or OS freeze is STILL GUARANTEED to
   * reset straight back to fastboot (misc BCB bootonce-bootloader is armed in
   * ShengAutoBoot.c).
   * Daily builds remain untouched (no BR_WDT_DISABLE / BR_WDT_ENABLE calls).
   * Cascade down cleanly if Gunyah caps SET_TIME below 900s. */
  if (ShengWatchdogCall (BR_WDT_SET_TIME, 895000U, 900000U) != 0) {
    if (ShengWatchdogCall (BR_WDT_SET_TIME, 595000U, 600000U) != 0) {
      if (ShengWatchdogCall (BR_WDT_SET_TIME, 475000U, 480000U) != 0) {
        ShengWatchdogCall (BR_WDT_SET_TIME, 355000U, 360000U);
      }
    }
  }
  ShengWatchdogCall (BR_WDT_CONTROL, BR_WDT_ENABLE, 0);
  ShengWatchdogCall (BR_WDT_PING, 0, 0);
}

STATIC VOID EFIAPI OnExitBootServices (EFI_EVENT Event, VOID *Context) {
  (VOID)Event;
  (VOID)Context;
  /* Refresh full 900s window right as Windows / WinPE takes over hardware. */
  ArmTestWatchdog ();
}
#endif

EFI_STATUS EFIAPI ShengBootGuardDxeEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  (VOID)ImageHandle;
  (VOID)SystemTable;
#if defined(SHENG_FASTBOOT_TEST_BUILD)
  /* Arm ONCE at ExitBootServices (never double-call BR_WDT_SET_TIME while already enabled).
   * Pre-EBS StartImage() returns are caught immediately in ShengAutoBoot.c via ShengBcbReboot(). */
  (VOID)gBS->CreateEventEx (
               EVT_NOTIFY_SIGNAL,
               TPL_CALLBACK,
               OnExitBootServices,
               NULL,
               &gEfiEventExitBootServicesGuid,
               &mExitBootEvt
             );
#endif
  return EFI_SUCCESS;
}
