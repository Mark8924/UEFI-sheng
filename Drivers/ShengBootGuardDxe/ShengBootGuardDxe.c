#include <Uefi.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Guid/EventGroup.h>
#include "../../Include/ShengBootGuard.h"

#if defined(SHENG_FASTBOOT_TEST_BUILD)
STATIC EFI_EVENT mExitBootEvt = NULL;

STATIC VOID EFIAPI OnExitBootServices (EFI_EVENT Event, VOID *Context) {
  (VOID)Event;
  (VOID)Context;
  /* Arm 360s (6-minute) Gunyah hardware watchdog in TEST builds ONLY so any
   * boot-spinner hang or OS freeze is GUARANTEED to reset straight back to fastboot
   * (SDAM 0x04 latch is armed in ShengPlatformSecLib). Daily builds remain untouched
   * (no BR_WDT_DISABLE / BR_WDT_ENABLE calls). */
  ShengWatchdogCall (BR_WDT_SET_TIME, 355000U, 360000U);
  ShengWatchdogCall (BR_WDT_CONTROL, BR_WDT_ENABLE, 0);
  ShengWatchdogCall (BR_WDT_PING, 0, 0);
}
#endif

EFI_STATUS EFIAPI ShengBootGuardDxeEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  (VOID)ImageHandle;
  (VOID)SystemTable;
#if defined(SHENG_FASTBOOT_TEST_BUILD)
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
