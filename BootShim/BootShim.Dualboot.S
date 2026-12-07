/* SPDX-License-Identifier: MIT
 *
 * BootShim.Dualboot.S — Single-Slot Multi-OS ARM64 BootShim for Xiaomi Pad 6S Pro
 * (sheng / Qualcomm SM8550), modeled on edk2-porting/edk2-msm BootShim.Dualboot.S
 * with SM8550-specific fixes:
 *   1. Uses 0x9FE000000 (verified LPDDR5X Bank 1 SDRAM on ALL 8/12/16/24 GB sheng SKUs;
 *      edk2-msm's 0x17FE00000 is an unmapped address hole on sheng -> SEA crash!).
 *   2. Uses a 256-bit magic signature (4 x 64-bit words) instead of a 16-bit halfword
 *      scan, eliminating false triggers on cold boot or OS memory residue.
 *   3. Preserves x0..x3 completely untouched on BOTH the HyperOS kernel path and the
 *      UEFI-sheng path (so ShengPlatformSecLib receives ABL's authentic FDT in x0!).
 *   4. Performs overlap-safe forward/backward copy of SILICIUM_UEFI.fd to FD_BASE and
 *      cleans D-cache (dc cvac) + invalidates I-cache (ic iallu; isb) before jumping
 *      to FD_BASE (required on Cortex-X3 / ARMv9).
 *   5. Retains 100% edk2-msm header compatibility at +0x00..+0x47 ("ARM\x64" at +0x38,
 *      "EDK2-MSM" at +0x40) plus lossless metadata at +0x48..+0x67 ("SHKYDB01").
 */

#ifndef FD_BASE
#define FD_BASE 0xA7100000
#endif

#ifndef FD_SIZE
#define FD_SIZE 0x00300000
#endif

.text
.globl _Head
_Head:
    /* +0x00: ARM64 code0 — Qualcomm ABL jumps here with x0=DTB, x1=x2=x3=0 */
    b       _Start

_KernelStart:
    /* +0x04: ARM64 code1 — patched by installer with stock HyperOS entry branch */
    b       #0x02000000

    /* +0x08: text_offset — preserved from stock HyperOS Image header */
    .quad   0x0000000000000000

    /* +0x10: image_size — patched to align_up_2MiB(max(orig_img_sz, ksz_aligned + fd_sz)) */
    .quad   0x000000000BADFACE

    /* +0x18: flags — preserved from stock HyperOS Image header (0xA on sheng) */
    .quad   0x000000000000000A

_StackBase:
    /* +0x20: res2 — UEFI FD load destination (FD_BASE = 0xA7100000) */
    .quad   FD_BASE

_StackSize:
    /* +0x28: res3 — UEFI FD byte length (FD_SIZE = 0x00300000) */
    .quad   FD_SIZE

_KernelSize:
    /* +0x30: res4 — 4 KiB-aligned stock HyperOS kernel length (= offset to SILICIUM_UEFI.fd) */
    .quad   0x00000000DEADBEEF

    /* +0x38: ARM64 Linux kernel Image magic */
    .ascii  "ARM\x64"

    /* +0x3C: res5 (PE header offset cleared to 0; ABL boots raw ARM64 Image) */
    .long   0

    /* +0x40: Dualboot identification magic (edk2-msm compatible) */
    .ascii  "EDK2-MSM"

    /* +0x48: orig_image_size (saved by patcher for lossless re-update & unpatch) */
    .quad   0

    /* +0x50: orig_code0_code1 (original bytes +0x00..+0x07 saved for lossless unpatch) */
    .quad   0

    /* +0x58: low32 = orig_raw_kernel_size, high32 = orig_pe_res5 (lossless unpatch) */
    .quad   0

    /* +0x60: Extended Sharky Dualboot metadata magic */
    .ascii  "SHKYDB01"

/* ---- Execution Entry (NEVER clobber x0, x1, x2, x3!) ---- */
_Start:
    /* Load SHARKY_DUALBOOT_MAGIC_ADDR = 0x00000009FE000000 into x4 */
    movz    x4, #0xFE00, lsl #16
    movk    x4, #0x0009, lsl #32

    /* Check 256-bit warm-reboot magic (4 x 64-bit words) written by Sharky Boot Menu */
    ldp     x5, x6, [x4, #0]
    ldp     x7, x8, [x4, #16]

    ldr     x9, _Magic0
    cmp     x5, x9
    b.ne    _CopyUEFI
    ldr     x9, _Magic1
    cmp     x6, x9
    b.ne    _CopyUEFI
    ldr     x9, _Magic2
    cmp     x7, x9
    b.ne    _CopyUEFI
    ldr     x9, _Magic3
    cmp     x8, x9
    b.ne    _CopyUEFI

_ClearFlags:
    /* Consume one-shot warm-reboot request so the NEXT reboot returns to Sharky Boot Menu */
    stp     xzr, xzr, [x4, #0]
    stp     xzr, xzr, [x4, #16]
    dsb     sy
    dc      civac, x4
    dsb     sy
    isb
    /* Enter stock HyperOS kernel in the SAME slot with pristine x0..x3 */
    b       _KernelStart

_CopyUEFI:
    /* Source = _Head + _KernelSize; Dest = _StackBase (FD_BASE); Len = _StackSize (FD_SIZE) */
    adr     x4, _Head
    ldr     x5, _KernelSize
    add     x4, x4, x5
    ldr     x5, _StackBase
    ldr     x6, _StackSize
    /* Align copy length up to 16 bytes so ldp/stp loop always terminates cleanly */
    add     x6, x6, #15
    bic     x6, x6, #15

    /* Skip copy if already in place or zero-sized */
    cbz     x6, _Entry
    cmp     x4, x5
    b.eq    _Entry

    /* Overlap-safe direction selection: if (src < dst && src + len > dst) copy backward */
    b.hs    _CopyFwd
    add     x7, x4, x6
    cmp     x7, x5
    b.ls    _CopyFwd

    add     x4, x4, x6
    add     x5, x5, x6
_CopyBwd:
    ldp     x7, x8, [x4, #-16]!
    stp     x7, x8, [x5, #-16]!
    subs    x6, x6, #16
    b.ne    _CopyBwd
    b       _Entry

_CopyFwd:
    ldp     x7, x8, [x4], #16
    stp     x7, x8, [x5], #16
    subs    x6, x6, #16
    b.ne    _CopyFwd

_Entry:
    /* Clean D-cache across [FD_BASE, FD_BASE + FD_SIZE) and invalidate I-cache (Cortex-X3 safe) */
    ldr     x5, _StackBase
    ldr     x7, _StackSize
    dsb     sy
    mrs     x9, ctr_el0
    ubfx    x9, x9, #16, #4
    mov     x10, #4
    lsl     x9, x10, x9
    sub     x10, x9, #1
    bic     x8, x5, x10
    add     x7, x5, x7
_CleanLoop:
    dc      cvac, x8
    add     x8, x8, x9
    cmp     x8, x7
    b.lo    _CleanLoop
    dsb     sy
    ic      iallu
    dsb     sy
    isb
    /* Jump to SILICIUM_UEFI.fd at FD_BASE with pristine x0 (ABL DTB)! */
    br      x5

_Dead:
    b       _Dead

.align 3
_Magic0:
    .quad   0x594B524148534F48  /* "HOSHARKY" */
_Magic1:
    .quad   0x544F4F4248595052  /* "RPYHBOOT" */
_Magic2:
    .quad   0xA55A0FF05AA5F00F  /* complement guard */
_Magic3:
    .quad   0x0000000000005241  /* edk2-msm RA (Reboot Android) action tag */

.align 4
_DualbootEnd:
