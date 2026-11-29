#include <Uefi.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Guid/EventGroup.h>
#include "../../Include/ShengBootGuard.h"
STATIC EFI_EVENT PingEvent;
STATIC UINT64 Deadline;
STATIC VOID EFIAPI PingWatchdog (EFI_EVENT Event, VOID *Context) {
  if (ShengBootTicks () < Deadline) ShengWatchdogCall (BR_WDT_PING, 0, 0);
  else gBS->SetTimer (PingEvent, TimerCancel, 0);
}
STATIC VOID EFIAPI HandOffWatchdog (EFI_EVENT Event, VOID *Context) {
  gBS->SetTimer (PingEvent, TimerCancel, 0);
  ShengWatchdogCall (BR_WDT_CONTROL, BR_WDT_DISABLE, 0);
}
EFI_STATUS EFIAPI ShengBootGuardDxeEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  (VOID)ImageHandle;
  (VOID)SystemTable;
  (VOID)PingEvent;
  (VOID)Deadline;
  (VOID)PingWatchdog;
  (VOID)HandOffWatchdog;
  /* Leave Gunyah WDT untouched (same as mainline Linux): calling BR_WDT_CONTROL(2)
   * when WDT is not enabled causes a ~46s reset on sheng. */
  return EFI_SUCCESS;
}
