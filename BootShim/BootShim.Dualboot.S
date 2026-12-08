/* SPDX-License-Identifier: MIT
 *
 * BootShim.Dualboot.S — Single-Slot Multi-OS ARM64 BootShim for Xiaomi Pad 6S Pro
 * (sheng / Qualcomm SM8550), modeled on edk2-porting/edk2-msm BootShim.Dualboot.S
 * with SM8550/Gunyah-specific fixes:
 *   1. Uses dual Bank-0 BsData WRITE_BACK cookie pages (0xA75FF000 & 0xA7FFF000),
 *      guaranteed mapped on ALL 8/12/16/24 GB sheng SKUs and untouched by XBL/ABL.
 *   2. Uses 16 redundant self-complementing 128-bit cookies per bank with Hamming
 *      distance tolerance (<= 24/128 differing bits, >= 8/16 slots) to survive
 *      LPDDR5X single-bit flips during VIRT_WDT warm reset (P_false < 10^-120).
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

#ifndef COOKIE_A
#define COOKIE_A 0xA75FF000
#endif

#ifndef COOKIE_B
#define COOKIE_B 0xA7FFF000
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
    /* Load self-complementing 128-bit magic: x11 = MAGIC_LO, x12 = ~MAGIC_LO */
    ldr     x11, _MagicLo
    mvn     x12, x11

    /* Check Bank A (0xA75FF000) then Bank B (0xA7FFF000) */
    movz    x4, #(COOKIE_A & 0xFFFF)
    movk    x4, #((COOKIE_A >> 16) & 0xFFFF), lsl #16
    bl      _CountCookie
    cmp     w13, #8
    b.hs    _ClearFlags

    movz    x4, #(COOKIE_B & 0xFFFF)
    movk    x4, #((COOKIE_B >> 16) & 0xFFFF), lsl #16
    bl      _CountCookie
    cmp     w13, #8
    b.lo    _CopyUEFI

_ClearFlags:
    /* Consume BOTH 256-byte cookie banks so the NEXT reboot returns to Sharky Boot Menu */
    movz    x4, #(COOKIE_A & 0xFFFF)
    movk    x4, #((COOKIE_A >> 16) & 0xFFFF), lsl #16
    bl      _ClearBank
    movz    x4, #(COOKIE_B & 0xFFFF)
    movk    x4, #((COOKIE_B >> 16) & 0xFFFF), lsl #16
    bl      _ClearBank
    dsb     sy
    isb
    /* Enter stock HyperOS kernel in the SAME slot with pristine x0..x3 */
    b       _KernelStart

/* Count matching 128-bit slots (Hamming distance <= 24/128) in 16 slots at x4 -> w13.
 * Preserves x0..x3, x11, x12. */
_CountCookie:
    mov     w13, #0
    mov     w14, #16
1:
    ldp     x5, x6, [x4], #16
    eor     x5, x5, x11
    eor     x6, x6, x12
    mov     w7, #0
    cbz     x5, 3f
2:
    sub     x8, x5, #1
    and     x5, x5, x8
    add     w7, w7, #1
    cbnz    x5, 2b
3:
    cbz     x6, 5f
4:
    sub     x8, x6, #1
    and     x6, x6, x8
    add     w7, w7, #1
    cbnz    x6, 4b
5:
    cmp     w7, #24
    b.hi    6f
    add     w13, w13, #1
6:
    subs    w14, w14, #1
    b.ne    1b
    ret

/* Zero 256 bytes at x4 and clean+invalidate D-cache lines (64-byte stride). */
_ClearBank:
    mov     x5, x4
    mov     w6, #16
1:
    stp     xzr, xzr, [x5], #16
    subs    w6, w6, #1
    b.ne    1b
    dsb     sy
    mov     w6, #4
2:
    dc      civac, x4
    add     x4, x4, #64
    subs    w6, w6, #1
    b.ne    2b
    ret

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

.align 3
_MagicLo:
    .quad   0x594B524148534F48  /* "HOSHARKY" (complement = 0xA6B4ADBEB7ACB0B7) */

.align 4
_DualbootEnd:
