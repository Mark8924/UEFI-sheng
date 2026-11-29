// SPDX-License-Identifier: MIT
#include <Uefi.h>
#include <Library/DebugLib.h>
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
  if (ShengWatchdogCall (BR_WDT_SET_TIME, 120000, 120000) != 0) {
    if (ShengWatchdogCall (BR_WDT_SET_TIME, 60000, 60000) != 0) {
      ShengWatchdogCall (BR_WDT_SET_TIME, 30000, 30000);
    }
  }
  ShengWatchdogCall (BR_WDT_CONTROL, BR_WDT_ENABLE, 0);
  ShengWatchdogCall (BR_WDT_PING, 0, 0);
}
EFI_STATUS EFIAPI ShengBootGuardDxeEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT ExitEvent;
  UINT64 Frequency = ShengBootFrequency ();
  if (Frequency == 0 || ShengWatchdogCall (BR_WDT_STATUS, 0, 0) != 0) return EFI_UNSUPPORTED;
  Deadline = ShengBootTicks () + Frequency * 180;
  if (EFI_ERROR (gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, PingWatchdog, NULL, &PingEvent))) return EFI_UNSUPPORTED;
  if (EFI_ERROR (gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, HandOffWatchdog, NULL, &gEfiEventExitBootServicesGuid, &ExitEvent))) return EFI_UNSUPPORTED;
  ShengWatchdogCall (BR_WDT_PING, 0, 0);
  gBS->SetTimer (PingEvent, TimerPeriodic, 20000000);
  return EFI_SUCCESS;
}
