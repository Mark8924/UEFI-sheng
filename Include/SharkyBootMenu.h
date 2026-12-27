// SPDX-License-Identifier: MIT
// SharkyBootMenu.h — Portable, zero-float, zero-heap full-screen 32-bit GOP
// framebuffer renderer for Xiaomi Pad 6S Pro 12.4 (sheng / SM8550, 3048x2032).
//
// Features:
//   - Matte obsidian-charcoal monochrome anime studio wallpaper (762x508
//     Bayer-dithered RGB565 in SharkyBootMenuBg.h) with smooth Q8.8 bilinear
//     aspect-cover upscaling.
//   - True real-time integer frosted-glass cards (8-tap isotropic backdrop
//     blur + translucent smoked-charcoal glass tint + luminous silver-white
//     selection border & soft white outer halo).
//   - Top creator IP header bar: circular avatar (SharkyBootMenuBrand.h) +
//     brand name ("幻梦OuO") on top-left; live RTC HH:MM clock + minimalist
//     vector status icons on top-right.
//   - Center title with flanking 4-point star sparkles and tapered silver lines,
//     plus floating live RAM / Storage / SM8550 hardware telemetry line.
//   - Stacked wide glassmorphic OS cards with native vector Windows 11 /
//     macOS / Xiaomi HyperOS / Linux icons, inline frosted [★ 默认] default
//     badge, and far-right SDF radio checkmark indicators.
//   - Frosted-glass countdown pill capsule housing a smooth 10Hz circular SDF
//     progress ring with live digit + split inline status text (zero-flicker
//     dirty-rect updates).
//   - Unified segmented frosted-glass utility capsule (Toggle Default |
//     Fastboot | Power Off) and bottom outlined keycap legend bar.
//   - 100% pure-black framebuffer clear (0x00000000) before OS handoff.
#ifndef SHARKY_BOOT_MENU_H
#define SHARKY_BOOT_MENU_H

#include "SharkyBootMenuFont.h"
#include "SharkyBootMenuBrand.h"
#include "SharkyBootMenuBg.h"

#define SHARKY_MENU_ITEM_COUNT  2u  /* Legacy default count */
#define SHARKY_MENU_MAX_ITEMS   8u  /* Up to 5 primary OSes + 3 utility pills */
#define SHARKY_MENU_LABEL_MAX   64u /* Null-terminated UTF-8 display label */
#define SHARKY_MENU_SUB_MAX     80u /* Null-terminated UTF-8 subtitle */
#define SHARKY_MENU_TEXT_MAX    128u
#define SHARKY_MENU_REF_HEIGHT  2032u

/* Monochrome obsidian-charcoal frosted-glass palette (0x00RRGGBB) */
#define SHARKY_COL_CANVAS       0x1A1B1Eu
#define SHARKY_COL_TITLE        0xF7F8FAu
#define SHARKY_COL_HW_BG        0x222428u
#define SHARKY_COL_HW_BD        0x52555Cu
#define SHARKY_COL_HW_TX        0xB8BCC4u
#define SHARKY_COL_CARD_SEL_BG  0x44464Cu
#define SHARKY_COL_CARD_SEL_BD  0xECEEF2u
#define SHARKY_COL_CARD_SEL_TX  0xFFFFFFu
#define SHARKY_COL_CARD_SEL_SUB 0xC4C8D0u
#define SHARKY_COL_CARD_UNS_BG  0x282A2Eu
#define SHARKY_COL_CARD_UNS_BD  0x7A7E86u
#define SHARKY_COL_CARD_UNS_TX  0xECEDF0u
#define SHARKY_COL_CARD_UNS_SUB 0xA0A4ACu
#define SHARKY_COL_ACCENT       0xE8EAEEu
#define SHARKY_COL_ACCENT_WIN   0x4EA8FFu
#define SHARKY_COL_ACCENT_MAC   0xE4E6EAu
#define SHARKY_COL_ACCENT_HYP   0xFF6A20u
#define SHARKY_COL_ACCENT_HMOS  0x2B7BFFu
#define SHARKY_COL_ACCENT_LNX   0x38D490u
#define SHARKY_COL_ACCENT_FB    0xDCDFE4u
#define SHARKY_COL_ACCENT_DEF   0xDCDFE4u
#define SHARKY_COL_ACCENT_PWR   0xDCDFE4u
#define SHARKY_COL_TRACK_BG     0x4E5158u
#define SHARKY_COL_DIVIDER      0x6C7078u
#define SHARKY_COL_HINT_TX      0xA6AAB2u
#define SHARKY_COL_STATUS_TX    0xF4F5F7u
#define SHARKY_COL_STATUS_MUTED 0xB2B6BEu
#define SHARKY_COL_STATUS_OK    0xD8F5E6u
#define SHARKY_COL_STATUS_WARN  0xFCA5A5u

typedef enum {
  SharkyPixelBgrx = 0, /* EFI PixelBlueGreenRedReserved8BitPerColor: LE 0x00RRGGBB */
  SharkyPixelRgbx = 1  /* EFI PixelRedGreenBlueReserved8BitPerColor: LE 0x00BBGGRR */
} SHARKY_PIXEL_FORMAT;

typedef enum {
  SharkyIconGeneric  = 0,
  SharkyIconWindows  = 1,
  SharkyIconHyperOs  = 2,
  SharkyIconLinux    = 3,
  SharkyIconFastboot = 4,
  SharkyIconDefault  = 5,
  SharkyIconPower     = 6,
  SharkyIconMacOs     = 7,
  SharkyIconHarmonyOs = 8
} SHARKY_ICON_KIND;

typedef enum {
  SharkyRolePrimary = 0, /* Primary OS card (Windows 11, HyperOS, Linux) */
  SharkyRoleUtility = 1  /* Utility segment inside bottom capsule (Toggle Default, Fastboot, Power Off) */
} SHARKY_ITEM_ROLE;

typedef struct {
  sharky_u32         *Pixels;
  sharky_u32          Width;
  sharky_u32          Height;
  sharky_u32          Stride; /* PixelsPerScanLine (>= Width) */
  SHARKY_PIXEL_FORMAT Format;
} SHARKY_FB;

typedef struct {
  sharky_i32 X;
  sharky_i32 Y;
  sharky_i32 W;
  sharky_i32 H;
} SHARKY_RECT;

typedef struct {
  char             Label[SHARKY_MENU_LABEL_MAX];
  char             Subtitle[SHARKY_MENU_SUB_MAX];
  SHARKY_ICON_KIND Icon;
  SHARKY_ITEM_ROLE Role;
  sharky_u32       AccentHex;  /* 0 = auto from Icon */
  sharky_u8        Shortcut;   /* '1'..'6' or 0 for none */
} SHARKY_MENU_ENTRY_DESC;

typedef struct {
  sharky_u32             LangEn;        /* 0 = zh-CN, 1 = en-US */
  sharky_u32             KeyboardReady; /* 1 when WN8030 magnetic keyboard cover is active */
  char                   BrandName[48];
  char                   ClockText[16]; /* Optional "HH:MM" top-right RTC clock */
  char                   Title[SHARKY_MENU_TEXT_MAX];
  char                   HwInfo[SHARKY_MENU_TEXT_MAX];
  char                   FooterHint[SHARKY_MENU_TEXT_MAX];
  sharky_u32             ItemCount;
  SHARKY_MENU_ENTRY_DESC Items[SHARKY_MENU_MAX_ITEMS];
} SHARKY_MENU_SPEC;

typedef struct {
  sharky_u32  ScaleNum;
  sharky_u32  ScaleDen;
  sharky_u32  ItemCount;
  sharky_u32  PrimaryCount;
  sharky_u32  UtilityCount;
  sharky_u32  HeroMode;      /* 0 = stacked wide glass cards (reference aesthetic) */
  sharky_u32  LangEn;
  SHARKY_MENU_SPEC Spec;     /* Saved copy so legacy wrappers & dirty-rect redraws match 1:1 */
  SHARKY_RECT TopBarRect;
  SHARKY_RECT AvatarRect;
  SHARKY_RECT TitleRect;
  SHARKY_RECT HwPillRect;
  SHARKY_RECT CardRect[SHARKY_MENU_MAX_ITEMS];
  SHARKY_RECT UtilCapsuleRect;
  SHARKY_RECT CardsBounds;   /* Covers all primary cards (+ glow halos) & utility capsule */
  SHARKY_RECT StatusBounds;  /* Covers circular countdown ring + inline status strip */
  SHARKY_RECT DividerRect;
  sharky_i32  FooterCenterY;
  sharky_i32  CardRadius256;
  sharky_i32  PillRadius256;
  sharky_i32  BorderWidth256;
  sharky_i32  BorderSelWidth256;
  sharky_i32  GlowPadPx;
  sharky_i32  HairlineHeight;
  sharky_i32  PillInsetX;
  sharky_i32  PillWidth;
  sharky_i32  PillHeight;
  sharky_i32  TextInsetX;
  sharky_i32  TextRightPad;
} SHARKY_MENU_LAYOUT;

/* ---------- String & UTF-8 helpers ---------- */

static inline void
SharkyCopyUtf8 (char *Dst, sharky_u32 DstCap, const char *Src)
{
  if (Dst == NULL || DstCap == 0u) {
    return;
  }
  sharky_u32 i = 0u;
  if (Src != NULL) {
    while (Src[i] != '\0' && i + 1u < DstCap) {
      sharky_u8 Ch = (sharky_u8)Src[i];
      Dst[i] = (Ch >= 0x20u && Ch != 0x7Fu) ? (char)Ch : ' ';
      i++;
    }
    while (i > 0u && (((sharky_u8)Dst[i - 1u] & 0xC0u) == 0x80u || ((sharky_u8)Dst[i - 1u] >= 0xC0u))) {
      sharky_u8 Prev = (sharky_u8)Dst[i - 1u];
      if (Prev >= 0xC0u) {
        i--;
        break;
      }
      sharky_u32 SeqStart = i - 1u;
      while (SeqStart > 0u && ((sharky_u8)Dst[SeqStart] & 0xC0u) == 0x80u) {
        SeqStart--;
      }
      sharky_u8 Lead = (sharky_u8)Dst[SeqStart];
      sharky_u32 Need = 1u;
      if ((Lead & 0xE0u) == 0xC0u)      { Need = 2u; }
      else if ((Lead & 0xF0u) == 0xE0u) { Need = 3u; }
      else if ((Lead & 0xF8u) == 0xF0u) { Need = 4u; }
      if (i - SeqStart < Need) {
        i = SeqStart;
      }
      break;
    }
  }
  Dst[i] = '\0';
}

static inline void
SharkyCopyLabel (char *Dst, sharky_u32 DstCap, const char *Src)
{
  SharkyCopyUtf8 (Dst, DstCap, Src);
}

static inline sharky_u32
SharkyNextUtf8 (const char *S, sharky_u32 *Pos)
{
  sharky_u32 i = *Pos;
  sharky_u8 B0 = (sharky_u8)S[i];
  if (B0 == 0u) {
    return 0u;
  }
  if (B0 < 0x80u) {
    *Pos = i + 1u;
    return (sharky_u32)B0;
  }
  if ((B0 & 0xE0u) == 0xC0u && S[i + 1u] != '\0') {
    sharky_u8 B1 = (sharky_u8)S[i + 1u];
    if ((B1 & 0xC0u) == 0x80u) {
      *Pos = i + 2u;
      return (((sharky_u32)(B0 & 0x1Fu)) << 6) | (sharky_u32)(B1 & 0x3Fu);
    }
  } else if ((B0 & 0xF0u) == 0xE0u && S[i + 1u] != '\0' && S[i + 2u] != '\0') {
    sharky_u8 B1 = (sharky_u8)S[i + 1u];
    sharky_u8 B2 = (sharky_u8)S[i + 2u];
    if ((B1 & 0xC0u) == 0x80u && (B2 & 0xC0u) == 0x80u) {
      *Pos = i + 3u;
      return (((sharky_u32)(B0 & 0x0Fu)) << 12) | (((sharky_u32)(B1 & 0x3Fu)) << 6) | (sharky_u32)(B2 & 0x3Fu);
    }
  } else if ((B0 & 0xF8u) == 0xF0u && S[i + 1u] != '\0' && S[i + 2u] != '\0' && S[i + 3u] != '\0') {
    sharky_u8 B1 = (sharky_u8)S[i + 1u];
    sharky_u8 B2 = (sharky_u8)S[i + 2u];
    sharky_u8 B3 = (sharky_u8)S[i + 3u];
    if ((B1 & 0xC0u) == 0x80u && (B2 & 0xC0u) == 0x80u && (B3 & 0xC0u) == 0x80u) {
      *Pos = i + 4u;
      return (((sharky_u32)(B0 & 0x07u)) << 18) | (((sharky_u32)(B1 & 0x3Fu)) << 12) |
             (((sharky_u32)(B2 & 0x3Fu)) << 6) | (sharky_u32)(B3 & 0x3Fu);
    }
  }
  *Pos = i + 1u;
  return (sharky_u32)'?';
}

/* ---------- Pixel / Math / Trig / SDF primitives ---------- */

static inline sharky_u32
SharkyPackRgb (SHARKY_PIXEL_FORMAT Fmt, sharky_u8 R, sharky_u8 G, sharky_u8 B)
{
  if (Fmt == SharkyPixelRgbx) {
    return ((sharky_u32)B << 16) | ((sharky_u32)G << 8) | (sharky_u32)R;
  }
  return ((sharky_u32)R << 16) | ((sharky_u32)G << 8) | (sharky_u32)B;
}

static inline sharky_u32
SharkyPackHex (SHARKY_PIXEL_FORMAT Fmt, sharky_u32 RgbHex)
{
  sharky_u8 R = (sharky_u8)((RgbHex >> 16) & 0xFFu);
  sharky_u8 G = (sharky_u8)((RgbHex >> 8) & 0xFFu);
  sharky_u8 B = (sharky_u8)(RgbHex & 0xFFu);
  return SharkyPackRgb (Fmt, R, G, B);
}

static inline void
SharkyUnpackPixel (SHARKY_PIXEL_FORMAT Fmt, sharky_u32 Px, sharky_u8 *R, sharky_u8 *G, sharky_u8 *B)
{
  if (Fmt == SharkyPixelRgbx) {
    *R = (sharky_u8)(Px & 0xFFu);
    *G = (sharky_u8)((Px >> 8) & 0xFFu);
    *B = (sharky_u8)((Px >> 16) & 0xFFu);
  } else {
    *R = (sharky_u8)((Px >> 16) & 0xFFu);
    *G = (sharky_u8)((Px >> 8) & 0xFFu);
    *B = (sharky_u8)(Px & 0xFFu);
  }
}

static inline sharky_u32
SharkyBlendRgb (SHARKY_PIXEL_FORMAT Fmt, sharky_u32 BgPx, sharky_u32 FgHex, sharky_u32 Alpha255)
{
  if (Alpha255 == 0u) {
    return BgPx;
  }
  if (Alpha255 >= 255u) {
    return SharkyPackHex (Fmt, FgHex);
  }
  sharky_u8 Br, Bg, Bb;
  SharkyUnpackPixel (Fmt, BgPx, &Br, &Bg, &Bb);
  sharky_u32 Fr = (FgHex >> 16) & 0xFFu;
  sharky_u32 Fg = (FgHex >> 8) & 0xFFu;
  sharky_u32 Fb = FgHex & 0xFFu;
  sharky_u32 Inv = 255u - Alpha255;
  sharky_u8 Or = (sharky_u8)((Fr * Alpha255 + (sharky_u32)Br * Inv + 127u) / 255u);
  sharky_u8 Og = (sharky_u8)((Fg * Alpha255 + (sharky_u32)Bg * Inv + 127u) / 255u);
  sharky_u8 Ob = (sharky_u8)((Fb * Alpha255 + (sharky_u32)Bb * Inv + 127u) / 255u);
  return SharkyPackRgb (Fmt, Or, Og, Ob);
}

static inline sharky_u32
SharkyMixHex (sharky_u32 BaseHex, sharky_u32 TintHex, sharky_u32 TintAlpha255)
{
  sharky_u32 Br = (BaseHex >> 16) & 0xFFu;
  sharky_u32 Bg = (BaseHex >> 8) & 0xFFu;
  sharky_u32 Bb = BaseHex & 0xFFu;
  sharky_u32 Tr = (TintHex >> 16) & 0xFFu;
  sharky_u32 Tg = (TintHex >> 8) & 0xFFu;
  sharky_u32 Tb = TintHex & 0xFFu;
  sharky_u32 Inv = 255u - TintAlpha255;
  sharky_u32 Or = (Tr * TintAlpha255 + Br * Inv + 127u) / 255u;
  sharky_u32 Og = (Tg * TintAlpha255 + Bg * Inv + 127u) / 255u;
  sharky_u32 Ob = (Tb * TintAlpha255 + Bb * Inv + 127u) / 255u;
  return (Or << 16) | (Og << 8) | Ob;
}

static inline sharky_u32
SharkyUnpackRgb565 (sharky_u16 P)
{
  sharky_u32 R = (sharky_u32)((P >> 11) & 0x1Fu);
  sharky_u32 G = (sharky_u32)((P >> 5)  & 0x3Fu);
  sharky_u32 B = (sharky_u32)(P         & 0x1Fu);
  R = (R << 3) | (R >> 2);
  G = (G << 2) | (G >> 4);
  B = (B << 3) | (B >> 2);
  return (R << 16) | (G << 8) | B;
}

static inline sharky_u64
SharkyISqrt64 (sharky_u64 N)
{
  sharky_u64 Res = 0u;
  sharky_u64 Bit = 1ULL << 62;
  while (Bit > N) {
    Bit >>= 2;
  }
  while (Bit != 0u) {
    if (N >= Res + Bit) {
      N -= Res + Bit;
      Res = (Res >> 1) + Bit;
    } else {
      Res >>= 1;
    }
    Bit >>= 2;
  }
  return Res;
}

static inline sharky_i32
SharkyScaleI32 (sharky_i32 Val, sharky_u32 Num, sharky_u32 Den)
{
  if (Num == Den) {
    return Val;
  }
  sharky_i64 Prod = (sharky_i64)Val * (sharky_i64)Num;
  if (Prod >= 0) {
    return (sharky_i32)((Prod + (sharky_i64)(Den / 2u)) / (sharky_i64)Den);
  }
  return (sharky_i32)((Prod - (sharky_i64)(Den / 2u)) / (sharky_i64)Den);
}

static inline sharky_i32
SharkyClampCov255 (sharky_i64 Dist256)
{
  sharky_i64 Cov = 128 - Dist256;
  if (Cov <= 0) {
    return 0;
  }
  if (Cov >= 256) {
    return 255;
  }
  return (sharky_i32)((Cov * 255 + 128) >> 8);
}

static inline sharky_i64
SharkyRoundedRectSdf256 (
  sharky_i32 Px,
  sharky_i32 Py,
  sharky_i64 Cx256,
  sharky_i64 Cy256,
  sharky_i64 Hx256,
  sharky_i64 Hy256,
  sharky_i64 R256
  )
{
  sharky_i64 X256 = ((sharky_i64)Px << 8) + 128;
  sharky_i64 Y256 = ((sharky_i64)Py << 8) + 128;
  sharky_i64 Dx = X256 - Cx256;
  sharky_i64 Dy = Y256 - Cy256;
  if (Dx < 0) { Dx = -Dx; }
  if (Dy < 0) { Dy = -Dy; }
  if (R256 > Hx256) { R256 = Hx256; }
  if (R256 > Hy256) { R256 = Hy256; }
  sharky_i64 Qx = Dx - (Hx256 - R256);
  sharky_i64 Qy = Dy - (Hy256 - R256);
  if (Qx > 0 && Qy > 0) {
    sharky_u64 Sq = (sharky_u64)Qx * (sharky_u64)Qx + (sharky_u64)Qy * (sharky_u64)Qy;
    return (sharky_i64)SharkyISqrt64 (Sq) - R256;
  }
  return ((Qx > Qy) ? Qx : Qy) - R256;
}

static inline sharky_i64
SharkySegmentSdf256 (
  sharky_i64 Px256,
  sharky_i64 Py256,
  sharky_i64 Ax256,
  sharky_i64 Ay256,
  sharky_i64 Bx256,
  sharky_i64 By256
  )
{
  sharky_i64 Pax = Px256 - Ax256;
  sharky_i64 Pay = Py256 - Ay256;
  sharky_i64 Bax = Bx256 - Ax256;
  sharky_i64 Bay = By256 - Ay256;
  sharky_i64 Den = Bax * Bax + Bay * Bay;
  sharky_i64 H1024 = 0;
  if (Den > 0) {
    sharky_i64 Dot = Pax * Bax + Pay * Bay;
    if (Dot <= 0) {
      H1024 = 0;
    } else if (Dot >= Den) {
      H1024 = 1024;
    } else {
      H1024 = (Dot * 1024) / Den;
    }
  }
  sharky_i64 Dx = Pax - ((Bax * H1024) >> 10);
  sharky_i64 Dy = Pay - ((Bay * H1024) >> 10);
  sharky_u64 Sq = (sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy);
  return (sharky_i64)SharkyISqrt64 (Sq);
}

/* Fixed-point clockwise angle from 12 o'clock (0, -1) in [0..999] permille (0 = 12h, 250 = 3h, 500 = 6h, 750 = 9h). */
static inline sharky_u32
SharkyAngleCw1000 (sharky_i64 Dx, sharky_i64 Dy)
{
  /* round(atan(k / 64.0) / (2 * pi) * 1000) for k = 0..64 */
  static const sharky_u8 kAtanOct[65] = {
      0u,   2u,   5u,   7u,  10u,  12u,  15u,  17u,  20u,  22u,  25u,  27u,  29u,  32u,  34u,  37u,
     39u,  41u,  44u,  46u,  48u,  50u,  53u,  55u,  57u,  59u,  61u,  64u,  66u,  68u,  70u,  72u,
     74u,  76u,  78u,  80u,  82u,  83u,  85u,  87u,  89u,  91u,  92u,  94u,  96u,  98u,  99u, 101u,
    102u, 104u, 105u, 107u, 108u, 110u, 111u, 113u, 114u, 116u, 117u, 118u, 120u, 121u, 122u, 124u,
    125u
  };
  /* Clockwise from top: let Ux = Dx (right), Uy = -Dy (up) */
  sharky_i64 Ux = Dx;
  sharky_i64 Uy = -Dy;
  sharky_i64 Ax = (Ux < 0) ? -Ux : Ux;
  sharky_i64 Ay = (Uy < 0) ? -Uy : Uy;
  if (Ax == 0 && Ay == 0) { return 0u; }
  sharky_u32 OctAngle;
  if (Ax <= Ay) {
    sharky_u32 Idx = (sharky_u32)((Ax * 64 + (Ay / 2)) / Ay);
    if (Idx > 64u) { Idx = 64u; }
    OctAngle = kAtanOct[Idx];
  } else {
    sharky_u32 Idx = (sharky_u32)((Ay * 64 + (Ax / 2)) / Ax);
    if (Idx > 64u) { Idx = 64u; }
    OctAngle = 250u - (sharky_u32)kAtanOct[Idx];
  }
  if (Ux >= 0 && Uy >= 0) { return OctAngle; }
  if (Ux >= 0 && Uy < 0)  { return 500u - OctAngle; }
  if (Ux < 0  && Uy < 0)  { return 500u + OctAngle; }
  return (OctAngle == 0u) ? 0u : (1000u - OctAngle);
}

/* Fixed-point sin(Angle1000 * 2pi / 1000) in Q10 (-1024..+1024). */
static inline sharky_i32
SharkySin1000Q10 (sharky_u32 Angle1000)
{
  /* round(sin(k * pi / 2 / 32) * 1024) for k = 0..32 */
  static const sharky_u16 kSinQ[33] = {
       0u,   50u,  100u,  150u,  200u,  249u,  297u,  345u,
     392u,  438u,  483u,  526u,  569u,  610u,  650u,  688u,
     724u,  759u,  792u,  822u,  851u,  878u,  903u,  926u,
     946u,  964u,  980u,  994u, 1004u, 1013u, 1019u, 1023u,
    1024u
  };
  sharky_u32 A = Angle1000 % 1000u;
  sharky_i32 Sign = 1;
  if (A >= 500u) {
    A -= 500u;
    Sign = -1;
  }
  if (A > 250u) {
    A = 500u - A;
  }
  sharky_u32 Scaled = A * 32u;
  sharky_u32 Idx = Scaled / 250u;
  sharky_u32 Rem = Scaled % 250u;
  if (Idx >= 32u) {
    return Sign * 1024;
  }
  sharky_i32 V0 = (sharky_i32)kSinQ[Idx];
  sharky_i32 V1 = (sharky_i32)kSinQ[Idx + 1u];
  sharky_i32 Val = V0 + (sharky_i32)(((V1 - V0) * (sharky_i32)Rem + 125) / 250);
  return Sign * Val;
}

static inline sharky_i32
SharkyCos1000Q10 (sharky_u32 Angle1000)
{
  return SharkySin1000Q10 ((Angle1000 + 250u) % 1000u);
}

/* ---------- Starry-Night Wallpaper Sampling & Frosted-Glass Blur ---------- */

/* Compute aspect-cover Q8.8 source coordinates in gSharkyBgPixels for screen pixel (Px, Py). */
static inline void
SharkyMapBgCoord256 (
  sharky_u32  FbW,
  sharky_u32  FbH,
  sharky_i32  Px,
  sharky_i32  Py,
  sharky_i32 *OutX256,
  sharky_i32 *OutY256
  )
{
  sharky_i64 MaxX = ((sharky_i64)(SHARKY_BG_WIDTH  - 1u)) << 8;
  sharky_i64 MaxY = ((sharky_i64)(SHARKY_BG_HEIGHT - 1u)) << 8;
  if (FbW <= 1u || FbH <= 1u) {
    *OutX256 = 0;
    *OutY256 = 0;
    return;
  }
  sharky_i64 U256, V256;
  if ((sharky_u64)FbW * (sharky_u64)SHARKY_BG_HEIGHT >= (sharky_u64)FbH * (sharky_u64)SHARKY_BG_WIDTH) {
    /* Screen is wider than or equal to 3:2: fill full width, crop vertically centered */
    sharky_i64 SpanY = (MaxX * (sharky_i64)FbH) / (sharky_i64)FbW;
    if (SpanY > MaxY) { SpanY = MaxY; }
    sharky_i64 OffY = (MaxY - SpanY) >> 1;
    U256 = ((sharky_i64)Px * MaxX) / (sharky_i64)(FbW - 1u);
    V256 = OffY + ((sharky_i64)Py * SpanY) / (sharky_i64)(FbH - 1u);
  } else {
    /* Portrait screen: fill full height, crop horizontally centered */
    sharky_i64 SpanX = (MaxY * (sharky_i64)FbW) / (sharky_i64)FbH;
    if (SpanX > MaxX) { SpanX = MaxX; }
    sharky_i64 OffX = (MaxX - SpanX) >> 1;
    U256 = OffX + ((sharky_i64)Px * SpanX) / (sharky_i64)(FbW - 1u);
    V256 = ((sharky_i64)Py * MaxY) / (sharky_i64)(FbH - 1u);
  }
  if (U256 < 0)    { U256 = 0; }
  if (U256 > MaxX) { U256 = MaxX; }
  if (V256 < 0)    { V256 = 0; }
  if (V256 > MaxY) { V256 = MaxY; }
  *OutX256 = (sharky_i32)U256;
  *OutY256 = (sharky_i32)V256;
}

/* Bilinear sample of gSharkyBgPixels at Q8.8 coordinates (U256, V256) -> 0x00RRGGBB. */
static inline sharky_u32
SharkySampleBgBilinear256 (sharky_i32 U256, sharky_i32 V256)
{
  sharky_i32 MaxX = (sharky_i32)((SHARKY_BG_WIDTH  - 1u) << 8);
  sharky_i32 MaxY = (sharky_i32)((SHARKY_BG_HEIGHT - 1u) << 8);
  if (U256 < 0)    { U256 = 0; }
  if (U256 > MaxX) { U256 = MaxX; }
  if (V256 < 0)    { V256 = 0; }
  if (V256 > MaxY) { V256 = MaxY; }

  sharky_u32 X0 = (sharky_u32)(U256 >> 8);
  sharky_u32 Y0 = (sharky_u32)(V256 >> 8);
  sharky_u32 X1 = (X0 + 1u < SHARKY_BG_WIDTH)  ? (X0 + 1u) : (SHARKY_BG_WIDTH  - 1u);
  sharky_u32 Y1 = (Y0 + 1u < SHARKY_BG_HEIGHT) ? (Y0 + 1u) : (SHARKY_BG_HEIGHT - 1u);
  sharky_u32 Fx = (sharky_u32)(U256 & 0xFF);
  sharky_u32 Fy = (sharky_u32)(V256 & 0xFF);
  sharky_u32 Ix = 256u - Fx;
  sharky_u32 Iy = 256u - Fy;

  sharky_u32 Row0 = Y0 * SHARKY_BG_WIDTH;
  sharky_u32 Row1 = Y1 * SHARKY_BG_WIDTH;
  sharky_u32 C00 = SharkyUnpackRgb565 (gSharkyBgPixels[Row0 + X0]);
  sharky_u32 C10 = SharkyUnpackRgb565 (gSharkyBgPixels[Row0 + X1]);
  sharky_u32 C01 = SharkyUnpackRgb565 (gSharkyBgPixels[Row1 + X0]);
  sharky_u32 C11 = SharkyUnpackRgb565 (gSharkyBgPixels[Row1 + X1]);

  sharky_u32 R0 = ((C00 >> 16) & 0xFFu) * Ix + ((C10 >> 16) & 0xFFu) * Fx;
  sharky_u32 R1 = ((C01 >> 16) & 0xFFu) * Ix + ((C11 >> 16) & 0xFFu) * Fx;
  sharky_u32 R  = (R0 * Iy + R1 * Fy + 32768u) >> 16;

  sharky_u32 G0 = ((C00 >> 8) & 0xFFu) * Ix + ((C10 >> 8) & 0xFFu) * Fx;
  sharky_u32 G1 = ((C01 >> 8) & 0xFFu) * Ix + ((C11 >> 8) & 0xFFu) * Fx;
  sharky_u32 G  = (G0 * Iy + G1 * Fy + 32768u) >> 16;

  sharky_u32 B0 = (C00 & 0xFFu) * Ix + (C10 & 0xFFu) * Fx;
  sharky_u32 B1 = (C01 & 0xFFu) * Ix + (C11 & 0xFFu) * Fx;
  sharky_u32 B  = (B0 * Iy + B1 * Fy + 32768u) >> 16;

  return (R << 16) | (G << 8) | B;
}

/* Real-time 8-tap isotropic frosted-glass backdrop blur (~18px smooth optical blur on 3048x2032). */
static inline sharky_u32
SharkySampleBgGlass256 (sharky_i32 U256, sharky_i32 V256)
{
  const sharky_i32 Ra = 640; /* 2.50 bg texels (~10px axial on 3048x2032) */
  const sharky_i32 Rd = 768; /* 3.00 bg texels (~17px diagonal on 3048x2032) */
  sharky_u32 S0 = SharkySampleBgBilinear256 (U256 - Ra, V256);
  sharky_u32 S1 = SharkySampleBgBilinear256 (U256 + Ra, V256);
  sharky_u32 S2 = SharkySampleBgBilinear256 (U256,      V256 - Ra);
  sharky_u32 S3 = SharkySampleBgBilinear256 (U256,      V256 + Ra);
  sharky_u32 S4 = SharkySampleBgBilinear256 (U256 - Rd, V256 - Rd);
  sharky_u32 S5 = SharkySampleBgBilinear256 (U256 + Rd, V256 - Rd);
  sharky_u32 S6 = SharkySampleBgBilinear256 (U256 - Rd, V256 + Rd);
  sharky_u32 S7 = SharkySampleBgBilinear256 (U256 + Rd, V256 + Rd);
  sharky_u32 R = (((S0 >> 16) & 0xFFu) + ((S1 >> 16) & 0xFFu) + ((S2 >> 16) & 0xFFu) + ((S3 >> 16) & 0xFFu) +
                  ((S4 >> 16) & 0xFFu) + ((S5 >> 16) & 0xFFu) + ((S6 >> 16) & 0xFFu) + ((S7 >> 16) & 0xFFu) + 4u) >> 3;
  sharky_u32 G = (((S0 >> 8)  & 0xFFu) + ((S1 >> 8)  & 0xFFu) + ((S2 >> 8)  & 0xFFu) + ((S3 >> 8)  & 0xFFu) +
                  ((S4 >> 8)  & 0xFFu) + ((S5 >> 8)  & 0xFFu) + ((S6 >> 8)  & 0xFFu) + ((S7 >> 8)  & 0xFFu) + 4u) >> 3;
  sharky_u32 B = ((S0 & 0xFFu)         + (S1 & 0xFFu)         + (S2 & 0xFFu)         + (S3 & 0xFFu) +
                  (S4 & 0xFFu)         + (S5 & 0xFFu)         + (S6 & 0xFFu)         + (S7 & 0xFFu)         + 4u) >> 3;
  return (R << 16) | (G << 8) | B;
}

/* Fill an arbitrary screen rectangle with exact bilinear-upscaled starry-night wallpaper pixels. */
static inline void
SharkyFillBgRect (const SHARKY_FB *Fb, sharky_i32 X, sharky_i32 Y, sharky_i32 W, sharky_i32 H)
{
  if (Fb == NULL || Fb->Pixels == NULL || W <= 0 || H <= 0 || Fb->Width == 0u || Fb->Height == 0u) {
    return;
  }
  sharky_i32 X0 = (X < 0) ? 0 : X;
  sharky_i32 Y0 = (Y < 0) ? 0 : Y;
  sharky_i32 X1 = X + W;
  sharky_i32 Y1 = Y + H;
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }
  if (X0 >= X1 || Y0 >= Y1) { return; }

  /* Precompute linear U/V mapping parameters outside the inner pixel loop for max speed */
  sharky_i64 MaxX = ((sharky_i64)(SHARKY_BG_WIDTH  - 1u)) << 8;
  sharky_i64 MaxY = ((sharky_i64)(SHARKY_BG_HEIGHT - 1u)) << 8;
  sharky_i64 OffX = 0, OffY = 0, SpanX = MaxX, SpanY = MaxY;
  if ((sharky_u64)Fb->Width * (sharky_u64)SHARKY_BG_HEIGHT >= (sharky_u64)Fb->Height * (sharky_u64)SHARKY_BG_WIDTH) {
    SpanY = (MaxX * (sharky_i64)Fb->Height) / (sharky_i64)Fb->Width;
    if (SpanY > MaxY) { SpanY = MaxY; }
    OffY = (MaxY - SpanY) >> 1;
  } else {
    SpanX = (MaxY * (sharky_i64)Fb->Width) / (sharky_i64)Fb->Height;
    if (SpanX > MaxX) { SpanX = MaxX; }
    OffX = (MaxX - SpanX) >> 1;
  }
  sharky_i64 DenX = (Fb->Width  > 1u) ? (sharky_i64)(Fb->Width  - 1u) : 1;
  sharky_i64 DenY = (Fb->Height > 1u) ? (sharky_i64)(Fb->Height - 1u) : 1;

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 V256 = OffY + ((sharky_i64)Py * SpanY) / DenY;
    if (V256 < 0)    { V256 = 0; }
    if (V256 > MaxY) { V256 = MaxY; }
    sharky_u32 Sy0 = (sharky_u32)(V256 >> 8);
    sharky_u32 Sy1 = (Sy0 + 1u < SHARKY_BG_HEIGHT) ? (Sy0 + 1u) : (SHARKY_BG_HEIGHT - 1u);
    sharky_u32 Fy  = (sharky_u32)(V256 & 0xFF);
    sharky_u32 Iy  = 256u - Fy;
    const sharky_u16 *Src0 = gSharkyBgPixels + (sharky_usize)Sy0 * SHARKY_BG_WIDTH;
    const sharky_u16 *Src1 = gSharkyBgPixels + (sharky_usize)Sy1 * SHARKY_BG_WIDTH;

    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 U256 = OffX + ((sharky_i64)Px * SpanX) / DenX;
      if (U256 < 0)    { U256 = 0; }
      if (U256 > MaxX) { U256 = MaxX; }
      sharky_u32 Sx0 = (sharky_u32)(U256 >> 8);
      sharky_u32 Sx1 = (Sx0 + 1u < SHARKY_BG_WIDTH) ? (Sx0 + 1u) : (SHARKY_BG_WIDTH - 1u);
      sharky_u32 Fx  = (sharky_u32)(U256 & 0xFF);
      sharky_u32 Ix  = 256u - Fx;

      sharky_u32 C00 = SharkyUnpackRgb565 (Src0[Sx0]);
      sharky_u32 C10 = SharkyUnpackRgb565 (Src0[Sx1]);
      sharky_u32 C01 = SharkyUnpackRgb565 (Src1[Sx0]);
      sharky_u32 C11 = SharkyUnpackRgb565 (Src1[Sx1]);

      sharky_u32 R0 = ((C00 >> 16) & 0xFFu) * Ix + ((C10 >> 16) & 0xFFu) * Fx;
      sharky_u32 R1 = ((C01 >> 16) & 0xFFu) * Ix + ((C11 >> 16) & 0xFFu) * Fx;
      sharky_u8  R  = (sharky_u8)((R0 * Iy + R1 * Fy + 32768u) >> 16);

      sharky_u32 G0 = ((C00 >> 8) & 0xFFu) * Ix + ((C10 >> 8) & 0xFFu) * Fx;
      sharky_u32 G1 = ((C01 >> 8) & 0xFFu) * Ix + ((C11 >> 8) & 0xFFu) * Fx;
      sharky_u8  G  = (sharky_u8)((G0 * Iy + G1 * Fy + 32768u) >> 16);

      sharky_u32 B0 = (C00 & 0xFFu) * Ix + (C10 & 0xFFu) * Fx;
      sharky_u32 B1 = (C01 & 0xFFu) * Ix + (C11 & 0xFFu) * Fx;
      sharky_u8  B  = (sharky_u8)((B0 * Iy + B1 * Fy + 32768u) >> 16);

      Row[Px] = SharkyPackRgb (Fb->Format, R, G, B);
    }
  }
}

static inline void
SharkyFillRectSolid (const SHARKY_FB *Fb, sharky_i32 X, sharky_i32 Y, sharky_i32 W, sharky_i32 H, sharky_u32 RgbHex)
{
  if (Fb == NULL || Fb->Pixels == NULL || W <= 0 || H <= 0) {
    return;
  }
  sharky_i32 X0 = (X < 0) ? 0 : X;
  sharky_i32 Y0 = (Y < 0) ? 0 : Y;
  sharky_i32 X1 = X + W;
  sharky_i32 Y1 = Y + H;
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }
  if (X0 >= X1 || Y0 >= Y1) { return; }
  sharky_u32 Px = SharkyPackHex (Fb->Format, RgbHex);
  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    for (sharky_i32 P = X0; P < X1; P++) {
      Row[P] = Px;
    }
  }
}

static inline void
SharkyFillRectAlpha (
  const SHARKY_FB *Fb,
  sharky_i32       X,
  sharky_i32       Y,
  sharky_i32       W,
  sharky_i32       H,
  sharky_u32       RgbHex,
  sharky_u32       Alpha255
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || W <= 0 || H <= 0 || Alpha255 == 0u) {
    return;
  }
  sharky_i32 X0 = (X < 0) ? 0 : X;
  sharky_i32 Y0 = (Y < 0) ? 0 : Y;
  sharky_i32 X1 = X + W;
  sharky_i32 Y1 = Y + H;
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }
  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    for (sharky_i32 P = X0; P < X1; P++) {
      Row[P] = SharkyBlendRgb (Fb->Format, Row[P], RgbHex, Alpha255);
    }
  }
}

/* Composite an anti-aliased opaque SDF rounded box over existing framebuffer pixels. */
static inline void
SharkyDrawRoundedBox (
  const SHARKY_FB *Fb,
  sharky_i32       X,
  sharky_i32       Y,
  sharky_i32       W,
  sharky_i32       H,
  sharky_i32       Rad256,
  sharky_i32       Border256,
  sharky_u32       FillHex,
  sharky_u32       BorderHex,
  sharky_u32       HasBorder
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || W <= 0 || H <= 0) {
    return;
  }
  sharky_i64 Cx256 = ((sharky_i64)X * 2 + (sharky_i64)W) << 7;
  sharky_i64 Cy256 = ((sharky_i64)Y * 2 + (sharky_i64)H) << 7;
  sharky_i64 Hx256 = (sharky_i64)W << 7;
  sharky_i64 Hy256 = (sharky_i64)H << 7;
  sharky_i32 X0 = X - 2;
  sharky_i32 Y0 = Y - 2;
  sharky_i32 X1 = X + W + 2;
  sharky_i32 Y1 = Y + H + 2;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  sharky_i32 RadCeil = (sharky_i32)((Rad256 + Border256 + 511) >> 8);
  sharky_i32 Fx0 = X + RadCeil;
  sharky_i32 Fx1 = X + W - RadCeil;
  sharky_i32 Fy0 = Y + RadCeil;
  sharky_i32 Fy1 = Y + H - RadCeil;
  sharky_u32 FillPx = SharkyPackHex (Fb->Format, FillHex);

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_u32 FastY = (Py >= Fy0 && Py < Fy1) ? 1u : 0u;
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      if (FastY && Px >= Fx0 && Px < Fx1) {
        Row[Px] = FillPx;
        continue;
      }
      sharky_i64 D = SharkyRoundedRectSdf256 (Px, Py, Cx256, Cy256, Hx256, Hy256, Rad256);
      sharky_i32 OuterCov = SharkyClampCov255 (D);
      if (OuterCov == 0) { continue; }
      if (!HasBorder || Border256 <= 0) {
        Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], FillHex, (sharky_u32)OuterCov);
      } else {
        sharky_u32 Col = SharkyBlendRgb (Fb->Format, Row[Px], BorderHex, (sharky_u32)OuterCov);
        sharky_i32 InnerCov = SharkyClampCov255 (D + Border256);
        if (InnerCov > 0) {
          Col = SharkyBlendRgb (Fb->Format, Col, FillHex, (sharky_u32)InnerCov);
        }
        Row[Px] = Col;
      }
    }
  }
}

/* Translucent rounded glass box (alpha-blended over existing pixels, e.g. badges, keycaps, segment highlight). */
static inline void
SharkyDrawGlassPill (
  const SHARKY_FB *Fb,
  sharky_i32       X,
  sharky_i32       Y,
  sharky_i32       W,
  sharky_i32       H,
  sharky_i32       Rad256,
  sharky_i32       Border256,
  sharky_u32       FillHex,
  sharky_u32       FillAlpha255,
  sharky_u32       BorderHex,
  sharky_u32       BorderAlpha255
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || W <= 0 || H <= 0) {
    return;
  }
  sharky_i64 Cx256 = ((sharky_i64)X * 2 + (sharky_i64)W) << 7;
  sharky_i64 Cy256 = ((sharky_i64)Y * 2 + (sharky_i64)H) << 7;
  sharky_i64 Hx256 = (sharky_i64)W << 7;
  sharky_i64 Hy256 = (sharky_i64)H << 7;
  sharky_i32 X0 = X - 2;
  sharky_i32 Y0 = Y - 2;
  sharky_i32 X1 = X + W + 2;
  sharky_i32 Y1 = Y + H + 2;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 D = SharkyRoundedRectSdf256 (Px, Py, Cx256, Cy256, Hx256, Hy256, Rad256);
      sharky_i32 OuterCov = SharkyClampCov255 (D);
      if (OuterCov == 0) { continue; }
      sharky_u32 Bg = Row[Px];
      sharky_i32 InnerCov = (Border256 > 0) ? SharkyClampCov255 (D + Border256) : OuterCov;
      sharky_u32 Col = Bg;
      if (FillAlpha255 > 0u && InnerCov > 0) {
        sharky_u32 Fa = (FillAlpha255 * (sharky_u32)InnerCov + 127u) / 255u;
        Col = SharkyBlendRgb (Fb->Format, Col, FillHex, Fa);
      }
      if (Border256 > 0 && BorderAlpha255 > 0u) {
        sharky_i32 BdCov = OuterCov - InnerCov;
        if (BdCov > 0) {
          sharky_u32 Ba = (BorderAlpha255 * (sharky_u32)BdCov + 127u) / 255u;
          Col = SharkyBlendRgb (Fb->Format, Col, BorderHex, Ba);
        }
      }
      Row[Px] = Col;
    }
  }
}

/* True backdrop-blurred frosted-glass card with optional luminous cyan outer glow & left specular strip. */
static inline void
SharkyDrawFrostedCard (
  const SHARKY_FB *Fb,
  sharky_i32       X,
  sharky_i32       Y,
  sharky_i32       W,
  sharky_i32       H,
  sharky_i32       Rad256,
  sharky_i32       Border256,
  sharky_i32       GlowPadPx,
  sharky_u32       IsSelected,
  sharky_u32       TopTintHex,
  sharky_u32       BotTintHex,
  sharky_u32       TopAlpha255,
  sharky_u32       BotAlpha255,
  sharky_u32       BorderHex,
  sharky_u32       BorderAlpha255
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || W <= 0 || H <= 0) {
    return;
  }
  sharky_i32 Pad = IsSelected ? GlowPadPx : 3;
  if (Pad < 3) { Pad = 3; }

  sharky_i64 Cx256 = ((sharky_i64)X * 2 + (sharky_i64)W) << 7;
  sharky_i64 Cy256 = ((sharky_i64)Y * 2 + (sharky_i64)H) << 7;
  sharky_i64 Hx256 = (sharky_i64)W << 7;
  sharky_i64 Hy256 = (sharky_i64)H << 7;
  sharky_i64 GlowW256 = (sharky_i64)GlowPadPx << 8;

  sharky_i32 X0 = X - Pad;
  sharky_i32 Y0 = Y - Pad;
  sharky_i32 X1 = X + W + Pad;
  sharky_i32 Y1 = Y + H + Pad;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  sharky_i32 MidY   = Y + H / 2;
  sharky_i32 HalfH  = (H > 2) ? (H / 2) : 1;
  sharky_i32 LeftGlowW = (W / 7);
  if (LeftGlowW < 36) { LeftGlowW = 36; }

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i32 RelY = Py - Y;
    sharky_u32 Vy = (RelY <= 0) ? 0u : ((RelY >= H) ? 255u : (sharky_u32)((RelY * 255) / H));
    sharky_u32 TintHex = SharkyMixHex (TopTintHex, BotTintHex, Vy);
    sharky_u32 TintA   = TopAlpha255 + (((sharky_i32)BotAlpha255 - (sharky_i32)TopAlpha255) * (sharky_i32)Vy) / 255;

    sharky_i32 DyMid = Py - MidY;
    if (DyMid < 0) { DyMid = -DyMid; }
    /* Vertical falloff (0..255) for left-edge specular bar */
    sharky_u32 SpecV = 0u;
    if (IsSelected && DyMid < (HalfH * 62) / 100) {
      sharky_i32 Span = (HalfH * 62) / 100;
      if (Span < 1) { Span = 1; }
      sharky_i32 T = ((Span - DyMid) * 255) / Span;
      SpecV = (sharky_u32)((T * T) / 255);
    }

    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 D = SharkyRoundedRectSdf256 (Px, Py, Cx256, Cy256, Hx256, Hy256, Rad256);
      if (D > GlowW256 + 256) { continue; }
      sharky_u32 Col = Row[Px];

      /* 1. Soft neutral white outer glow halo on selected card */
      if (IsSelected && D > 0 && GlowW256 > 0 && D < GlowW256) {
        sharky_i64 T = ((GlowW256 - D) * 255) / GlowW256;
        sharky_u32 Ga = (sharky_u32)((T * T * 72) / (255 * 255));
        /* Subtle boost near the left-edge specular highlight */
        if (SpecV > 0u && Px <= X + 4) {
          sharky_u32 Extra = (sharky_u32)(((sharky_u64)T * (sharky_u64)SpecV * 44u) / (255u * 255u));
          Ga += Extra;
          if (Ga > 136u) { Ga = 136u; }
        }
        if (Ga > 0u) {
          Col = SharkyBlendRgb (Fb->Format, Col, 0xE6E8ECu, Ga);
        }
      }

      sharky_i32 OuterCov = SharkyClampCov255 (D);
      if (OuterCov == 0) {
        Row[Px] = Col;
        continue;
      }

      /* 2. Frosted glass interior: 8-tap blurred wallpaper + neutral smoked-charcoal tint */
      sharky_i32 U256, V256;
      SharkyMapBgCoord256 (Fb->Width, Fb->Height, Px, Py, &U256, &V256);
      sharky_u32 BlurHex = SharkySampleBgGlass256 (U256, V256);
      sharky_u32 GlassHex = SharkyMixHex (BlurHex, TintHex, TintA);

      /* Subtle left-edge neutral inner glass sheen on selected card */
      if (IsSelected && SpecV > 0u && Px >= X && Px < X + LeftGlowW) {
        sharky_i32 DxL = Px - X;
        sharky_u32 Lf = (sharky_u32)(((LeftGlowW - DxL) * 255) / LeftGlowW);
        sharky_u32 WashA = (sharky_u32)((Lf * Lf * SpecV * 32ULL) / (255ULL * 255ULL * 255ULL));
        if (WashA > 0u) {
          GlassHex = SharkyMixHex (GlassHex, 0xF0F2F5u, WashA);
        }
      }

      /* Subtle top-edge inner glass rim sheen (first 2px inside top) */
      if (RelY >= 1 && RelY <= 3 && D < -Border256) {
        GlassHex = SharkyMixHex (GlassHex, 0xFFFFFFu, IsSelected ? 36u : 20u);
      }

      sharky_i32 InnerCov = (Border256 > 0) ? SharkyClampCov255 (D + Border256) : OuterCov;
      if (InnerCov > 0) {
        Col = SharkyBlendRgb (Fb->Format, Col, GlassHex, (sharky_u32)InnerCov);
      }

      /* 3. Crisp SDF glass border + refined pure-white left-edge specular accent on selected card */
      sharky_i32 BdCov = OuterCov - InnerCov;
      if (BdCov > 0 && Border256 > 0) {
        sharky_u32 BdCol = BorderHex;
        sharky_u32 BdA   = BorderAlpha255;
        if (IsSelected && SpecV > 0u && Px <= X + 10) {
          BdCol = SharkyMixHex (BorderHex, 0xFFFFFFu, (SpecV * 200u) / 255u);
          BdA   = 255u;
        } else if (!IsSelected && RelY < H / 4) {
          /* Slightly brighter upper glass rim on unselected card */
          BdA = BorderAlpha255 + ((255u - BorderAlpha255) * 18u) / 255u;
        }
        sharky_u32 EffA = (BdA * (sharky_u32)BdCov + 127u) / 255u;
        Col = SharkyBlendRgb (Fb->Format, Col, BdCol, EffA);
      }

      /* Refined tight pure-white specular accent right along left edge of selected card */
      if (IsSelected && SpecV > 16u && Px >= X - 1 && Px <= X + 5) {
        sharky_i32 Dx = Px - (X + 1);
        if (Dx < 0) { Dx = -Dx; }
        if (Dx <= 3) {
          sharky_u32 CoreA = (sharky_u32)(((4 - Dx) * (sharky_i32)SpecV * 104) / (4 * 255));
          if (CoreA > 255u) { CoreA = 255u; }
          Col = SharkyBlendRgb (Fb->Format, Col, 0xFFFFFFu, CoreA);
        }
      }

      Row[Px] = Col;
    }
  }
}

/* ---------- RLE UTF-8 Font Rendering ---------- */

static inline void
SharkyDecodeRleStream (
  const sharky_u8 *Data,
  sharky_u32       DataSize,
  sharky_u32       RowOffset,
  sharky_u32       Width,
  sharky_u8       *OutRow
  )
{
  for (sharky_u32 i = 0u; i < Width; i++) {
    OutRow[i] = 0u;
  }
  sharky_u32 Pos = RowOffset;
  sharky_u32 X = 0u;
  while (X < Width && Pos < DataSize) {
    sharky_u8 Ctrl = Data[Pos++];
    if ((Ctrl & 0x80u) != 0u) {
      sharky_u32 Cnt = (sharky_u32)(Ctrl & 0x7Fu) + 1u;
      if (Pos >= DataSize) { break; }
      sharky_u8 Val = Data[Pos++];
      if (X + Cnt > Width) { Cnt = Width - X; }
      for (sharky_u32 k = 0u; k < Cnt; k++) { OutRow[X++] = Val; }
    } else {
      sharky_u32 Cnt = (sharky_u32)Ctrl + 1u;
      if (Pos + Cnt > DataSize) { Cnt = DataSize - Pos; }
      if (X + Cnt > Width) { Cnt = Width - X; }
      for (sharky_u32 k = 0u; k < Cnt; k++) { OutRow[X++] = Data[Pos++]; }
    }
  }
}

static inline sharky_i32
SharkyLookupKern256 (const SHARKY_FONT_ATLAS *Atlas, sharky_u32 LeftCp, sharky_u32 RightCp)
{
  if (Atlas == NULL || Atlas->KernCount == 0u || LeftCp > 0x7Eu || RightCp > 0x7Eu) {
    return 0;
  }
  sharky_u16 Key = (sharky_u16)(((sharky_u16)LeftCp << 8) | (sharky_u16)RightCp);
  sharky_u32 Lo = 0u;
  sharky_u32 Hi = Atlas->KernCount;
  while (Lo < Hi) {
    sharky_u32 Mid = Lo + ((Hi - Lo) >> 1);
    sharky_u16 Val = Atlas->Kerns[Mid].Pair;
    if (Val == Key) { return (sharky_i32)Atlas->Kerns[Mid].Kern256; }
    if (Val < Key)  { Lo = Mid + 1u; }
    else            { Hi = Mid; }
  }
  return 0;
}

static inline const SHARKY_FONT_GLYPH *
SharkyFindGlyph (const SHARKY_FONT_ATLAS *Atlas, sharky_u32 Cp)
{
  if (Atlas == NULL || Atlas->GlyphCount == 0u) {
    return NULL;
  }
  if (Cp >= SHARKY_FONT_ASCII_FIRST && Cp <= SHARKY_FONT_ASCII_LAST) {
    sharky_u32 Idx = Cp - SHARKY_FONT_ASCII_FIRST;
    if (Idx < Atlas->GlyphCount) {
      return &Atlas->Glyphs[Idx];
    }
  }
  sharky_u32 Lo = SHARKY_FONT_ASCII_COUNT;
  sharky_u32 Hi = Atlas->GlyphCount;
  while (Lo < Hi) {
    sharky_u32 Mid = Lo + ((Hi - Lo) >> 1);
    sharky_u32 Val = Atlas->Glyphs[Mid].Codepoint;
    if (Val == Cp) { return &Atlas->Glyphs[Mid]; }
    if (Val < Cp)  { Lo = Mid + 1u; }
    else           { Hi = Mid; }
  }
  return &Atlas->Glyphs[(sharky_u32)'?' - SHARKY_FONT_ASCII_FIRST];
}

static inline void
SharkyDrawAtlasGlyph (
  const SHARKY_FB         *Fb,
  const SHARKY_FONT_ATLAS *Atlas,
  const SHARKY_FONT_GLYPH *G,
  sharky_i32               DstX,
  sharky_i32               DstY,
  sharky_u32               ScaleNum,
  sharky_u32               ScaleDen,
  sharky_u32               FgHex
  )
{
  if (G == NULL || G->Width == 0u || G->Height == 0u || G->Width > SHARKY_FONT_MAX_GLYPH_W) {
    return;
  }
  const sharky_u8  *Data    = Atlas->RleData + G->DataOffset;
  const sharky_u32 *RowOffs = Atlas->RowOffsets + G->RowOffIdx;

  if (ScaleNum == ScaleDen) {
    sharky_u8 RowBuf[SHARKY_FONT_MAX_GLYPH_W];
    sharky_i32 Sw = (sharky_i32)G->Width;
    sharky_i32 Sh = (sharky_i32)G->Height;
    sharky_i32 Y0 = (DstY < 0) ? -DstY : 0;
    sharky_i32 Y1 = Sh;
    if (DstY + Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height - DstY; }
    sharky_i32 X0 = (DstX < 0) ? -DstX : 0;
    sharky_i32 X1 = Sw;
    if (DstX + X1 > (sharky_i32)Fb->Width) { X1 = (sharky_i32)Fb->Width - DstX; }
    if (X0 >= X1 || Y0 >= Y1) { return; }
    for (sharky_i32 Sy = Y0; Sy < Y1; Sy++) {
      SharkyDecodeRleStream (Data, G->DataSize, RowOffs[Sy], G->Width, RowBuf);
      sharky_u32 *DstRow = Fb->Pixels + (sharky_usize)(DstY + Sy) * (sharky_usize)Fb->Stride + DstX;
      for (sharky_i32 Sx = X0; Sx < X1; Sx++) {
        sharky_u8 A = RowBuf[Sx];
        if (A != 0u) {
          DstRow[Sx] = SharkyBlendRgb (Fb->Format, DstRow[Sx], FgHex, (sharky_u32)A);
        }
      }
    }
    return;
  }

  sharky_i32 DstW = SharkyScaleI32 ((sharky_i32)G->Width,  ScaleNum, ScaleDen);
  sharky_i32 DstH = SharkyScaleI32 ((sharky_i32)G->Height, ScaleNum, ScaleDen);
  if (DstW <= 0 || DstH <= 0) { return; }
  sharky_u8 Row0[SHARKY_FONT_MAX_GLYPH_W];
  sharky_u8 Row1[SHARKY_FONT_MAX_GLYPH_W];
  sharky_u32 Cached0 = 0xFFFFFFFFu;
  sharky_u32 Cached1 = 0xFFFFFFFFu;

  sharky_i32 Dy0 = (DstY < 0) ? -DstY : 0;
  sharky_i32 Dy1 = DstH;
  if (DstY + Dy1 > (sharky_i32)Fb->Height) { Dy1 = (sharky_i32)Fb->Height - DstY; }
  sharky_i32 Dx0 = (DstX < 0) ? -DstX : 0;
  sharky_i32 Dx1 = DstW;
  if (DstX + Dx1 > (sharky_i32)Fb->Width) { Dx1 = (sharky_i32)Fb->Width - DstX; }
  if (Dx0 >= Dx1 || Dy0 >= Dy1) { return; }

  sharky_u32 SrcW = G->Width;
  sharky_u32 SrcH = G->Height;
  for (sharky_i32 Dy = Dy0; Dy < Dy1; Dy++) {
    sharky_i64 Sy256 = ((((sharky_i64)Dy * 2 + 1) * (sharky_i64)SrcH * 128) / (sharky_i64)DstH) - 128;
    if (Sy256 < 0) { Sy256 = 0; }
    sharky_u32 Sy0 = (sharky_u32)(Sy256 >> 8);
    if (Sy0 >= SrcH) { Sy0 = SrcH - 1u; }
    sharky_u32 Sy1 = (Sy0 + 1u < SrcH) ? (Sy0 + 1u) : (SrcH - 1u);
    sharky_u32 Fy = (sharky_u32)(Sy256 & 0xFF);

    if (Cached0 != Sy0) {
      SharkyDecodeRleStream (Data, G->DataSize, RowOffs[Sy0], SrcW, Row0);
      Cached0 = Sy0;
    }
    if (Cached1 != Sy1) {
      if (Sy1 == Sy0) {
        for (sharky_u32 i = 0u; i < SrcW; i++) { Row1[i] = Row0[i]; }
      } else {
        SharkyDecodeRleStream (Data, G->DataSize, RowOffs[Sy1], SrcW, Row1);
      }
      Cached1 = Sy1;
    }

    sharky_u32 *DstRow = Fb->Pixels + (sharky_usize)(DstY + Dy) * (sharky_usize)Fb->Stride + DstX;
    for (sharky_i32 Dx = Dx0; Dx < Dx1; Dx++) {
      sharky_i64 Sx256 = ((((sharky_i64)Dx * 2 + 1) * (sharky_i64)SrcW * 128) / (sharky_i64)DstW) - 128;
      if (Sx256 < 0) { Sx256 = 0; }
      sharky_u32 Sx0 = (sharky_u32)(Sx256 >> 8);
      if (Sx0 >= SrcW) { Sx0 = SrcW - 1u; }
      sharky_u32 Sx1 = (Sx0 + 1u < SrcW) ? (Sx0 + 1u) : (SrcW - 1u);
      sharky_u32 Fx = (sharky_u32)(Sx256 & 0xFF);

      sharky_u32 A00 = Row0[Sx0];
      sharky_u32 A10 = Row0[Sx1];
      sharky_u32 A01 = Row1[Sx0];
      sharky_u32 A11 = Row1[Sx1];
      sharky_u32 Top = A00 * (256u - Fx) + A10 * Fx;
      sharky_u32 Bot = A01 * (256u - Fx) + A11 * Fx;
      sharky_u32 A   = (Top * (256u - Fy) + Bot * Fy + 32768u) >> 16;
      if (A != 0u) {
        if (A > 255u) { A = 255u; }
        DstRow[Dx] = SharkyBlendRgb (Fb->Format, DstRow[Dx], FgHex, A);
      }
    }
  }
}

static inline sharky_i32
SharkyMeasureUtf8256 (const SHARKY_FONT_ATLAS *Atlas, const char *Text, sharky_u32 MaxBytes)
{
  if (Atlas == NULL || Text == NULL) { return 0; }
  sharky_i32 Total256 = 0;
  sharky_u32 Pos = 0u;
  sharky_u32 Prev = 0u;
  while (Pos < MaxBytes && Text[Pos] != '\0') {
    sharky_u32 Cp = SharkyNextUtf8 (Text, &Pos);
    if (Cp == 0u) { break; }
    if (Prev != 0u) {
      Total256 += SharkyLookupKern256 (Atlas, Prev, Cp);
    }
    const SHARKY_FONT_GLYPH *G = SharkyFindGlyph (Atlas, Cp);
    if (G != NULL) {
      Total256 += (sharky_i32)G->Advance256;
    }
    Prev = Cp;
  }
  return Total256;
}

static inline sharky_i32
SharkyMeasureUtf8ScaledPx (const SHARKY_FONT_ATLAS *Atlas, const char *Text, sharky_u32 ScaleNum, sharky_u32 ScaleDen)
{
  sharky_i32 Raw256 = SharkyMeasureUtf8256 (Atlas, Text, SHARKY_MENU_TEXT_MAX);
  return (SharkyScaleI32 (Raw256, ScaleNum, ScaleDen) + 128) >> 8;
}

/* Draw UTF-8 text optically centered on CenterY; returns drawn pixel width. */
static inline sharky_i32
SharkyDrawUtf8Text (
  const SHARKY_FB         *Fb,
  const SHARKY_FONT_ATLAS *Atlas,
  const char              *Text,
  sharky_i32               DstX,
  sharky_i32               CenterY,
  sharky_i32               MaxW,
  sharky_u32               AlignCenter,
  sharky_u32               ScaleNum,
  sharky_u32               ScaleDen,
  sharky_u32               FgHex
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Atlas == NULL || Text == NULL || Text[0] == '\0' || MaxW <= 0) {
    return 0;
  }
  char RenderBuf[SHARKY_MENU_TEXT_MAX + 8u];
  SharkyCopyUtf8 (RenderBuf, SHARKY_MENU_TEXT_MAX, Text);
  sharky_u32 Len = 0u;
  while (RenderBuf[Len] != '\0') { Len++; }

  sharky_i32 MaxSrc256 = (ScaleNum > 0u)
                           ? (sharky_i32)(((sharky_i64)MaxW * (sharky_i64)ScaleDen * 256) / (sharky_i64)ScaleNum)
                           : (MaxW * 256);
  sharky_i32 Text256 = SharkyMeasureUtf8256 (Atlas, RenderBuf, Len);
  if (Text256 > MaxSrc256) {
    sharky_i32 Ell256 = SharkyMeasureUtf8256 (Atlas, "...", 3u);
    sharky_u32 BestByteEnd = 0u;
    sharky_u32 Pos = 0u;
    sharky_i32 Acc256 = 0;
    sharky_u32 Prev = 0u;
    while (Pos < Len) {
      sharky_u32 NextPos = Pos;
      sharky_u32 Cp = SharkyNextUtf8 (RenderBuf, &NextPos);
      if (Cp == 0u) { break; }
      sharky_i32 Step = (Prev != 0u ? SharkyLookupKern256 (Atlas, Prev, Cp) : 0);
      const SHARKY_FONT_GLYPH *G = SharkyFindGlyph (Atlas, Cp);
      if (G != NULL) { Step += (sharky_i32)G->Advance256; }
      if (Acc256 + Step + Ell256 > MaxSrc256) {
        break;
      }
      Acc256 += Step;
      BestByteEnd = NextPos;
      Prev = Cp;
      Pos = NextPos;
    }
    while (BestByteEnd > 0u && RenderBuf[BestByteEnd - 1u] == ' ') {
      BestByteEnd--;
    }
    RenderBuf[BestByteEnd + 0u] = '.';
    RenderBuf[BestByteEnd + 1u] = '.';
    RenderBuf[BestByteEnd + 2u] = '.';
    RenderBuf[BestByteEnd + 3u] = '\0';
    Len = BestByteEnd + 3u;
    Text256 = SharkyMeasureUtf8256 (Atlas, RenderBuf, Len);
  }

  sharky_i32 DrawnW = (SharkyScaleI32 (Text256, ScaleNum, ScaleDen) + 128) >> 8;
  sharky_i32 StartX = AlignCenter ? (DstX + (MaxW - DrawnW) / 2) : DstX;

  sharky_i32 Pen256 = 0;
  sharky_u32 Pos = 0u;
  sharky_u32 Prev = 0u;
  while (Pos < Len && RenderBuf[Pos] != '\0') {
    sharky_u32 Cp = SharkyNextUtf8 (RenderBuf, &Pos);
    if (Cp == 0u) { break; }
    if (Prev != 0u) {
      Pen256 += SharkyLookupKern256 (Atlas, Prev, Cp);
    }
    const SHARKY_FONT_GLYPH *G = SharkyFindGlyph (Atlas, Cp);
    if (G != NULL) {
      if (G->Width > 0u && G->Height > 0u) {
        sharky_i32 SrcX256 = Pen256 + ((sharky_i32)G->BearingX << 8);
        sharky_i32 Gx = StartX + ((SharkyScaleI32 (SrcX256, ScaleNum, ScaleDen) + 128) >> 8);
        sharky_i32 Gy = CenterY + SharkyScaleI32 ((sharky_i32)G->BearingY, ScaleNum, ScaleDen);
        SharkyDrawAtlasGlyph (Fb, Atlas, G, Gx, Gy, ScaleNum, ScaleDen, FgHex);
      }
      Pen256 += (sharky_i32)G->Advance256;
    }
    Prev = Cp;
  }
  return DrawnW;
}

/* ---------- Crisp Vector SDF Icons, Sparkles, Radio, Keycap Glyphs & Top Bar Icons ---------- */

static inline sharky_u32
SharkyDefaultAccentForIcon (SHARKY_ICON_KIND Icon)
{
  switch (Icon) {
    case SharkyIconWindows:  return SHARKY_COL_ACCENT_WIN;
    case SharkyIconMacOs:    return SHARKY_COL_ACCENT_MAC;
    case SharkyIconHyperOs:    return SHARKY_COL_ACCENT_HYP;
    case SharkyIconHarmonyOs:  return SHARKY_COL_ACCENT_HMOS;
    case SharkyIconLinux:      return SHARKY_COL_ACCENT_LNX;
    case SharkyIconFastboot: return SHARKY_COL_ACCENT_FB;
    case SharkyIconDefault:  return SHARKY_COL_ACCENT_DEF;
    case SharkyIconPower:    return SHARKY_COL_ACCENT_PWR;
    default:                 return SHARKY_COL_ACCENT;
  }
}

/* 4-point star sparkle (✦) with delicate outer luminous glow for flanking the title. */
static inline void
SharkyDrawSparkle4 (const SHARKY_FB *Fb, sharky_i32 Cx, sharky_i32 Cy, sharky_i32 Rad, sharky_u32 ColorHex)
{
  if (Fb == NULL || Fb->Pixels == NULL || Rad < 3) { return; }
  sharky_i32 Pad = Rad + 6;
  sharky_i32 X0 = Cx - Pad, Y0 = Cy - Pad, X1 = Cx + Pad, Y1 = Cy + Pad;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i32 Ay = (Py >= Cy) ? (Py - Cy) : (Cy - Py);
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i32 Ax = (Px >= Cx) ? (Px - Cx) : (Cx - Px);
      /* Concave 4-point diamond star: (sqrt(Ax) + sqrt(Ay))^2 <= Rad */
      sharky_u64 Sx = SharkyISqrt64 ((sharky_u64)Ax << 12);
      sharky_u64 Sy = SharkyISqrt64 ((sharky_u64)Ay << 12);
      sharky_u64 Sum = Sx + Sy;
      sharky_u64 MaxS = SharkyISqrt64 ((sharky_u64)Rad << 12);
      if (Sum < MaxS + 48u) {
        sharky_i64 Diff = (sharky_i64)Sum - (sharky_i64)MaxS;
        sharky_i32 Cov = (Diff <= 0) ? 255 : (sharky_i32)((48 - Diff) * 255 / 48);
        if (Cov > 0) {
          Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], ColorHex, (sharky_u32)Cov);
        }
      }
      /* Soft radial neutral silver glow around sparkle center */
      sharky_u64 D2 = (sharky_u64)(Ax * Ax + Ay * Ay);
      sharky_u64 R2 = (sharky_u64)(Rad * Rad);
      if (D2 < R2) {
        sharky_u32 Ga = (sharky_u32)(((R2 - D2) * 72ULL) / R2);
        Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], 0xE6E8ECu, Ga);
      }
    }
  }
}

/* Horizontal tapered luminous accent line (DirRight=1 fades left->right, DirRight=0 fades right->left). */
static inline void
SharkyDrawTaperedLine (
  const SHARKY_FB *Fb,
  sharky_i32       X0,
  sharky_i32       Y,
  sharky_i32       Len,
  sharky_i32       Thick,
  sharky_u32       DirRight,
  sharky_u32       ColorHex,
  sharky_u32       PeakAlpha
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Len <= 0 || Thick <= 0) { return; }
  for (sharky_i32 i = 0; i < Len; i++) {
    sharky_i32 Px = X0 + i;
    if (Px < 0 || Px >= (sharky_i32)Fb->Width) { continue; }
    sharky_u32 T = DirRight ? (sharky_u32)(((Len - i) * 255) / Len) : (sharky_u32)((i * 255) / Len);
    sharky_u32 A = (T * T * PeakAlpha) / (255u * 255u);
    if (A == 0u) { continue; }
    for (sharky_i32 t = 0; t < Thick; t++) {
      sharky_i32 Py = Y + t;
      if (Py < 0 || Py >= (sharky_i32)Fb->Height) { continue; }
      sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
      Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], ColorHex, A);
    }
  }
}

/* Small 5-point star SDF icon for the inline "[★ 默认]" badge. */
static inline void
SharkyDrawMiniStar (const SHARKY_FB *Fb, sharky_i32 Cx, sharky_i32 Cy, sharky_i32 Rad, sharky_u32 ColorHex)
{
  if (Fb == NULL || Fb->Pixels == NULL || Rad < 3) { return; }
  sharky_i32 X0 = Cx - Rad - 2, Y0 = Cy - Rad - 2, X1 = Cx + Rad + 2, Y1 = Cy + Rad + 2;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  /* 10 vertices of a crisp 5-point star (outer Rad, inner 0.44*Rad) in Q8.8 */
  sharky_i64 Vx[10], Vy[10];
  sharky_i64 Ro = (sharky_i64)Rad << 8;
  sharky_i64 Ri = (Ro * 44) / 100;
  for (sharky_u32 k = 0u; k < 10u; k++) {
    sharky_u32 Ang = k * 100u; /* 0..900 permille = 36 deg step */
    sharky_i64 Rk = ((k & 1u) == 0u) ? Ro : Ri;
    Vx[k] = (((sharky_i64)Cx << 8) + 128) + ((Rk * SharkySin1000Q10 (Ang)) >> 10);
    Vy[k] = (((sharky_i64)Cy << 8) + 128) - ((Rk * SharkyCos1000Q10 (Ang)) >> 10);
  }

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
      /* Point-in-polygon winding + min edge distance for crisp AA */
      sharky_i64 MinD = 1000000;
      sharky_u32 Inside = 0u;
      for (sharky_u32 k = 0u; k < 10u; k++) {
        sharky_u32 Nxt = (k + 1u) % 10u;
        sharky_i64 D = SharkySegmentSdf256 (Px256, Py256, Vx[k], Vy[k], Vx[Nxt], Vy[Nxt]);
        if (D < MinD) { MinD = D; }
        if (((Vy[k] > Py256) != (Vy[Nxt] > Py256)) &&
            (Px256 < ((Vx[Nxt] - Vx[k]) * (Py256 - Vy[k])) / (Vy[Nxt] - Vy[k]) + Vx[k])) {
          Inside ^= 1u;
        }
      }
      sharky_i64 SignedD = Inside ? -MinD : MinD;
      sharky_i32 Cov = SharkyClampCov255 (SignedD);
      if (Cov > 0) {
        Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], ColorHex, (sharky_u32)Cov);
      }
    }
  }
}

/* Far-right circular radio checkmark (selected: solid ice-blue circle + dark check; unselected: hairline ring). */
static inline void
SharkyDrawRadioIndicator (
  const SHARKY_FB *Fb,
  sharky_i32       Cx,
  sharky_i32       Cy,
  sharky_i32       Diam,
  sharky_u32       IsSelected
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Diam < 14) { return; }
  sharky_i32 R = Diam / 2;
  sharky_i32 X0 = Cx - R - 3, Y0 = Cy - R - 3, X1 = Cx + R + 3, Y1 = Cy + R + 3;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  sharky_i64 Cx256 = ((sharky_i64)Cx << 8) + 128;
  sharky_i64 Cy256 = ((sharky_i64)Cy << 8) + 128;
  sharky_i64 R256  = (sharky_i64)Diam << 7;
  sharky_i64 Sw256 = (R256 * 15) / 100;
  if (Sw256 < 320) { Sw256 = 320; }

  /* Checkmark polyline vertices inside circle */
  sharky_i64 Ax = Cx256 - (R256 * 40) / 100;
  sharky_i64 Ay = Cy256 + (R256 * 2)  / 100;
  sharky_i64 Bx = Cx256 - (R256 * 10) / 100;
  sharky_i64 By = Cy256 + (R256 * 32) / 100;
  sharky_i64 Ex = Cx256 + (R256 * 44) / 100;
  sharky_i64 Ey = Cy256 - (R256 * 28) / 100;
  sharky_i64 ChkHalf = (R256 * 11) / 100;
  if (ChkHalf < 240) { ChkHalf = 240; }

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
    sharky_i64 Dy = Py256 - Cy256;
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
      sharky_i64 Dx = Px256 - Cx256;
      sharky_i64 Len = (sharky_i64)SharkyISqrt64 ((sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy));
      if (IsSelected) {
        sharky_i32 Cov = SharkyClampCov255 (Len - R256);
        if (Cov > 0) {
          sharky_u32 Col = SharkyBlendRgb (Fb->Format, Row[Px], 0xF4F5F7u, (sharky_u32)Cov);
          sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Ax, Ay, Bx, By) - ChkHalf;
          sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Bx, By, Ex, Ey) - ChkHalf;
          sharky_i64 Dchk = (D1 < D2) ? D1 : D2;
          sharky_i32 ChkCov = SharkyClampCov255 (Dchk);
          if (ChkCov > 0) {
            Col = SharkyBlendRgb (Fb->Format, Col, 0x222428u, (sharky_u32)ChkCov);
          }
          Row[Px] = Col;
        }
      } else {
        sharky_i64 RingD = Len - R256;
        if (RingD < 0) { RingD = -RingD; }
        sharky_i32 Cov = SharkyClampCov255 (RingD - Sw256 / 2);
        if (Cov > 0) {
          sharky_u32 A = ((sharky_u32)Cov * 168u + 127u) / 255u;
          Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], 0x8C9098u, A);
        }
      }
    }
  }
}

/* Minimalist top-right vector icons: Frame/Scan brackets & Settings Gear (matching mockup). */
static inline void
SharkyDrawTopBarIcons (
  const SHARKY_FB *Fb,
  sharky_i32       GearCx,
  sharky_i32       ScanCx,
  sharky_i32       Cy,
  sharky_i32       Size
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Size < 12) { return; }
  sharky_i64 R256  = ((sharky_i64)Size << 7);
  sharky_i64 Sw256 = (R256 * 15) / 100;
  if (Sw256 < 280) { Sw256 = 280; }
  const sharky_u32 ColHex = 0xD8DCE2u;

  /* 1. Scan / Frame 4-corner bracket icon */
  {
    sharky_i32 Half = Size / 2 + 4;
    sharky_i64 Cx256 = ((sharky_i64)ScanCx << 8) + 128;
    sharky_i64 Cy256 = ((sharky_i64)Cy     << 8) + 128;
    sharky_i64 BoxH  = (R256 * 78) / 100;
    sharky_i64 Arm   = (R256 * 48) / 100;
    for (sharky_i32 Py = Cy - Half; Py <= Cy + Half; Py++) {
      if (Py < 0 || Py >= (sharky_i32)Fb->Height) { continue; }
      sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
      sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
      sharky_i64 Ay = (Py256 >= Cy256) ? (Py256 - Cy256) : (Cy256 - Py256);
      for (sharky_i32 Px = ScanCx - Half; Px <= ScanCx + Half; Px++) {
        if (Px < 0 || Px >= (sharky_i32)Fb->Width) { continue; }
        sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
        sharky_i64 Ax = (Px256 >= Cx256) ? (Px256 - Cx256) : (Cx256 - Px256);
        /* Mirror into first quadrant: corner at (BoxH, BoxH), two arms inward by Arm */
        sharky_i64 D1 = SharkySegmentSdf256 (Ax, Ay, BoxH, BoxH, BoxH - Arm, BoxH) - Sw256 / 2;
        sharky_i64 D2 = SharkySegmentSdf256 (Ax, Ay, BoxH, BoxH, BoxH, BoxH - Arm) - Sw256 / 2;
        sharky_i32 Cov = SharkyClampCov255 ((D1 < D2) ? D1 : D2);
        if (Cov > 0) {
          Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], ColHex, (sharky_u32)Cov);
        }
      }
    }
  }

  /* 2. Settings Gear outline icon (inner ring + outer toothed ring) */
  {
    sharky_i32 Half = Size / 2 + 5;
    sharky_i64 Cx256 = ((sharky_i64)GearCx << 8) + 128;
    sharky_i64 Cy256 = ((sharky_i64)Cy     << 8) + 128;
    sharky_i64 Rin   = (R256 * 34) / 100;
    sharky_i64 Rmid  = (R256 * 68) / 100;
    sharky_i64 Rtip  = (R256 * 92) / 100;
    for (sharky_i32 Py = Cy - Half; Py <= Cy + Half; Py++) {
      if (Py < 0 || Py >= (sharky_i32)Fb->Height) { continue; }
      sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
      sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
      sharky_i64 Dy = Py256 - Cy256;
      for (sharky_i32 Px = GearCx - Half; Px <= GearCx + Half; Px++) {
        if (Px < 0 || Px >= (sharky_i32)Fb->Width) { continue; }
        sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
        sharky_i64 Dx = Px256 - Cx256;
        sharky_i64 Len = (sharky_i64)SharkyISqrt64 ((sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy));
        sharky_i64 Din  = Len - Rin;  if (Din  < 0) { Din  = -Din; }
        sharky_i64 Dout = Len - Rmid; if (Dout < 0) { Dout = -Dout; }
        sharky_i64 Best = (Din < Dout) ? (Din - Sw256 / 2) : (Dout - Sw256 / 2);
        /* 8 gear teeth around perimeter */
        for (sharky_u32 t = 0u; t < 8u; t++) {
          sharky_u32 Ang = t * 125u;
          sharky_i64 Sx = SharkySin1000Q10 (Ang);
          sharky_i64 Sy = -SharkyCos1000Q10 (Ang);
          sharky_i64 Dtooth = SharkySegmentSdf256 (
                                Px256, Py256,
                                Cx256 + ((Rmid * Sx) >> 10), Cy256 + ((Rmid * Sy) >> 10),
                                Cx256 + ((Rtip * Sx) >> 10), Cy256 + ((Rtip * Sy) >> 10)
                                ) - (Sw256 * 75) / 100;
          if (Dtooth < Best) { Best = Dtooth; }
        }
        sharky_i32 Cov = SharkyClampCov255 (Best);
        if (Cov > 0) {
          Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], ColHex, (sharky_u32)Cov);
        }
      }
    }
  }
}

/* Draw crisp vector SDF OS & utility icons centered at (Cx, Cy). */
static inline void
SharkyDrawVectorIcon (
  const SHARKY_FB *Fb,
  SHARKY_ICON_KIND Icon,
  sharky_i32       Cx,
  sharky_i32       Cy,
  sharky_i32       Size,
  sharky_u32       AccentHex,
  sharky_u32       IsSelected
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Size < 12) {
    return;
  }

  if (Icon == SharkyIconWindows) {
    /* Modern Windows 11 4-pane luminous blue grid floating directly on glass */
    sharky_i32 Gap  = Size / 12;
    if (Gap < 2) { Gap = 2; }
    sharky_i32 Pane = (Size - Gap) / 2;
    sharky_i32 Rad  = (Pane * 256) / 10;
    sharky_i32 X0   = Cx - (Pane + Gap / 2);
    sharky_i32 Y0   = Cy - (Pane + Gap / 2);
    sharky_i32 X1   = X0 + Pane + Gap;
    sharky_i32 Y1   = Y0 + Pane + Gap;
    sharky_u32 TL = IsSelected ? 0x62BCFFu : 0x56A8EBu;
    sharky_u32 TR = IsSelected ? 0x4CA9FFu : 0x4596DEu;
    sharky_u32 BL = IsSelected ? 0x3D98FAu : 0x3987D4u;
    sharky_u32 BR = IsSelected ? 0x2B84ECu : 0x2A76C8u;
    SharkyDrawRoundedBox (Fb, X0, Y0, Pane, Pane, Rad, 0, TL, 0, 0u);
    SharkyDrawRoundedBox (Fb, X1, Y0, Pane, Pane, Rad, 0, TR, 0, 0u);
    SharkyDrawRoundedBox (Fb, X0, Y1, Pane, Pane, Rad, 0, BL, 0, 0u);
    SharkyDrawRoundedBox (Fb, X1, Y1, Pane, Pane, Rad, 0, BR, 0, 0u);
    return;
  }

  if (Icon == SharkyIconMacOs) {
    /* Sleek frosted obsidian-silver squircle with pure-integer SDF Apple silhouette */
    sharky_i32 SqW = Size;
    sharky_i32 SqX = Cx - SqW / 2;
    sharky_i32 SqY = Cy - SqW / 2;
    sharky_i32 SqRad = (SqW * 256 * 29) / 100;
    sharky_u32 TopBg = IsSelected ? 0x36383Eu : 0x2A2C30u;
    sharky_u32 BotBg = IsSelected ? 0x18191Cu : 0x141518u;
    sharky_u32 RimCol = IsSelected ? 0xB8BCC4u : 0x82868Eu;
    sharky_u32 LogoCol = IsSelected ? 0xFFFFFFu : 0xECEEF2u;

    sharky_i32 X0 = SqX - 2, Y0 = SqY - 2, X1 = SqX + SqW + 2, Y1 = SqY + SqW + 2;
    if (X0 < 0) { X0 = 0; }
    if (Y0 < 0) { Y0 = 0; }
    if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
    if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

    sharky_i64 HalfW256 = (sharky_i64)SqW << 7;
    sharky_i64 SqCx256  = ((sharky_i64)SqX << 8) + HalfW256;
    sharky_i64 SqCy256  = ((sharky_i64)SqY << 8) + HalfW256;
    sharky_i64 RimW256  = 384; /* 1.5px crisp specular rim */

    for (sharky_i32 Py = Y0; Py < Y1; Py++) {
      sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
      sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
      sharky_i64 Ny = ((Py256 - SqCy256) * 1000) / (HalfW256 > 0 ? HalfW256 : 1);
      sharky_u32 T = (Py <= SqY) ? 0u : ((Py >= SqY + SqW) ? 255u : (sharky_u32)(((Py - SqY) * 255) / SqW));
      sharky_u32 GradCol = SharkyMixHex (TopBg, BotBg, T);

      for (sharky_i32 Px = X0; Px < X1; Px++) {
        sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
        sharky_i64 SqDist = SharkyRoundedRectSdf256 (Px, Py, SqCx256, SqCy256, HalfW256, HalfW256, SqRad);
        sharky_i32 SqCov = SharkyClampCov255 (SqDist);
        if (SqCov <= 0) { continue; }

        sharky_u32 Col = SharkyBlendRgb (Fb->Format, Row[Px], GradCol, (sharky_u32)SqCov);
        /* Delicate top-lit metallic hairline border */
        if (SqDist >= -RimW256 - 256 && SqDist <= 256) {
          sharky_i32 InCov = SharkyClampCov255 (SqDist + RimW256);
          sharky_i32 BorderCov = SqCov - InCov;
          if (BorderCov > 0) {
            sharky_u32 RimAlpha = ((sharky_u32)BorderCov * (IsSelected ? 135u : 90u)) / 255u;
            Col = SharkyBlendRgb (Fb->Format, Col, RimCol, RimAlpha);
          }
        }

        /* Normalized coordinates in [-1000, +1000] for crisp bitten-apple SDF */
        sharky_i64 Nx = ((Px256 - SqCx256) * 1000) / (HalfW256 > 0 ? HalfW256 : 1);
        if (Nx > -660 && Nx < 660 && Ny > -680 && Ny < 680) {
          /* Four smooth-blended lobe circles form classic Apple shoulder + waist + base dimples */
          sharky_i64 Dul = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx + 165) * (Nx + 165) + (Ny + 35) * (Ny + 35))) - 268;
          sharky_i64 Dur = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx - 165) * (Nx - 165) + (Ny + 35) * (Ny + 35))) - 268;
          sharky_i64 Dll = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx + 122) * (Nx + 122) + (Ny - 235) * (Ny - 235))) - 218;
          sharky_i64 Dlr = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx - 122) * (Nx - 122) + (Ny - 235) * (Ny - 235))) - 218;

          /* Polynomial smooth-min (k=145) vertically merges upper cheek + lower hip per side */
          sharky_i64 DiffL = Dul - Dll; if (DiffL < 0) { DiffL = -DiffL; }
          sharky_i64 HL = (DiffL < 145) ? (145 - DiffL) : 0;
          sharky_i64 DLeft = ((Dul < Dll) ? Dul : Dll) - (HL * HL) / (4 * 145);

          sharky_i64 DiffR = Dur - Dlr; if (DiffR < 0) { DiffR = -DiffR; }
          sharky_i64 HR = (DiffR < 145) ? (145 - DiffR) : 0;
          sharky_i64 DRight = ((Dur < Dlr) ? Dur : Dlr) - (HR * HR) / (4 * 145);

          /* Smooth-min (k=85) horizontally joins left & right halves leaving crisp top/bottom clefts */
          sharky_i64 DiffLR = DLeft - DRight; if (DiffLR < 0) { DiffLR = -DiffLR; }
          sharky_i64 HLR = (DiffLR < 85) ? (85 - DiffLR) : 0;
          sharky_i64 DBody = ((DLeft < DRight) ? DLeft : DRight) - (HLR * HLR) / (4 * 85);

          /* Crisp right-side circular bite subtraction */
          sharky_i64 DBite = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx - 445) * (Nx - 445) + (Ny + 15) * (Ny + 15))) - 228;
          if (-DBite > DBody) { DBody = -DBite; }

          /* Tilted top-right leaf (vesica piscis intersection of two offset circles) */
          sharky_i64 DLeafA = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx + 22) * (Nx + 22) + (Ny + 510) * (Ny + 510))) - 224;
          sharky_i64 DLeafB = (sharky_i64)SharkyISqrt64 ((sharky_u64)((Nx - 190) * (Nx - 190) + (Ny + 328) * (Ny + 328))) - 224;
          sharky_i64 DLeaf  = (DLeafA > DLeafB) ? DLeafA : DLeafB;

          sharky_i64 DNorm = (DBody < DLeaf) ? DBody : DLeaf;
          /* Convert normalized SDF back to Q8.8 pixel units for exact 1px analytical AA */
          sharky_i64 DPx256 = (DNorm * HalfW256) / 1000;
          sharky_i32 LogoCov = SharkyClampCov255 (DPx256);
          if (LogoCov > 0) {
            sharky_u32 Eff = ((sharky_u32)LogoCov * (sharky_u32)SqCov) / 255u;
            Col = SharkyBlendRgb (Fb->Format, Col, LogoCol, Eff);
          }
        }
        Row[Px] = Col;
      }
    }
    return;
  }

  if (Icon == SharkyIconHyperOs) {
    /* Vibrant Xiaomi HyperOS orange squircle with bold white MI monogram */
    sharky_i32 SqW = Size;
    sharky_i32 SqX = Cx - SqW / 2;
    sharky_i32 SqY = Cy - SqW / 2;
    sharky_i32 SqRad = (SqW * 256 * 29) / 100;
    sharky_u32 SqCol = IsSelected ? 0xFF6A1Eu : 0xF05F19u;
    SharkyDrawRoundedBox (Fb, SqX, SqY, SqW, SqW, SqRad, 0, SqCol, 0, 0u);

    sharky_u32 Fg = 0xFFFFFFu;
    sharky_i32 St = (Size * 11) / 100;
    if (St < 2) { St = 2; }
    sharky_i32 InW = (Size * 58) / 100;
    sharky_i32 InH = (Size * 46) / 100;
    sharky_i32 Ix0 = Cx - InW / 2;
    sharky_i32 Iy0 = Cy - InH / 2;
    sharky_i32 BarR = St * 80;
    sharky_i32 LeftSpan = (InW * 68) / 100;
    SharkyDrawRoundedBox (Fb, Ix0, Iy0, St, InH, BarR, 0, Fg, 0, 0u);
    SharkyDrawRoundedBox (Fb, Ix0, Iy0, LeftSpan, St, BarR, 0, Fg, 0, 0u);
    SharkyDrawRoundedBox (Fb, Ix0 + LeftSpan - St, Iy0, St, InH, BarR, 0, Fg, 0, 0u);
    sharky_i32 MidX = Ix0 + (LeftSpan - St) / 2;
    SharkyDrawRoundedBox (Fb, MidX, Iy0 + (InH * 36) / 100, St, InH - (InH * 36) / 100, BarR, 0, Fg, 0, 0u);
    SharkyDrawRoundedBox (Fb, Ix0 + InW - St, Iy0, St, InH, BarR, 0, Fg, 0, 0u);
    return;
  }

  if (Icon == SharkyIconHarmonyOs) {
    /* Deep HarmonyOS blue squircle with luminous white ring (O) and bottom bar */
    sharky_i32 SqW = Size;
    sharky_i32 SqX = Cx - SqW / 2;
    sharky_i32 SqY = Cy - SqW / 2;
    sharky_i32 SqRad = (SqW * 256 * 29) / 100;
    sharky_u32 SqCol = IsSelected ? 0x0A59F7u : 0x084AD4u;
    SharkyDrawRoundedBox (Fb, SqX, SqY, SqW, SqW, SqRad, 0, SqCol, 0, 0u);

    sharky_i64 Rcx256 = ((sharky_i64)Cx << 8) + 128;
    sharky_i64 Rcy256 = ((sharky_i64)(Cy - (Size * 6) / 100) << 8) + 128;
    sharky_i64 RingR256 = ((sharky_i64)Size * 256 * 25) / 100;
    sharky_i64 RingHalfW256 = ((sharky_i64)Size * 256 * 52) / 1000;
    if (RingHalfW256 < 256) { RingHalfW256 = 256; }
    sharky_i32 Pad = (Size * 36) / 100 + 3;
    sharky_i32 Rx0 = Cx - Pad, Ry0 = (Cy - (Size * 6) / 100) - Pad;
    sharky_i32 Rx1 = Cx + Pad, Ry1 = (Cy - (Size * 6) / 100) + Pad;
    if (Rx0 < 0) { Rx0 = 0; }
    if (Ry0 < 0) { Ry0 = 0; }
    if (Rx1 > (sharky_i32)Fb->Width)  { Rx1 = (sharky_i32)Fb->Width; }
    if (Ry1 > (sharky_i32)Fb->Height) { Ry1 = (sharky_i32)Fb->Height; }
    for (sharky_i32 Py = Ry0; Py < Ry1; Py++) {
      sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
      sharky_i64 Dy = ((sharky_i64)Py << 8) + 128 - Rcy256;
      for (sharky_i32 Px = Rx0; Px < Rx1; Px++) {
        sharky_i64 Dx = ((sharky_i64)Px << 8) + 128 - Rcx256;
        sharky_i64 Len = (sharky_i64)SharkyISqrt64 ((sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy));
        sharky_i64 RingD = Len - RingR256;
        if (RingD < 0) { RingD = -RingD; }
        sharky_i32 Cov = SharkyClampCov255 (RingD - RingHalfW256);
        if (Cov > 0) {
          Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], 0xFFFFFFu, (sharky_u32)Cov);
        }
      }
    }

    sharky_i32 BarW = (Size * 34) / 100;
    sharky_i32 BarH = (Size * 7) / 100;
    if (BarH < 2) { BarH = 2; }
    sharky_i32 BarX = Cx - BarW / 2;
    sharky_i32 BarY = Cy + (Size * 26) / 100;
    SharkyDrawRoundedBox (Fb, BarX, BarY, BarW, BarH, (BarH * 128), 0, 0xDCEAFFu, 0, 0u);
    return;
  }

  /* Minimalist SDF stroke icons (Utility capsule: pure silver-white matching monochrome theme; Linux: emerald) */
  sharky_u32 MainCol;
  if (Icon == SharkyIconLinux || Icon == SharkyIconGeneric) {
    MainCol = IsSelected ? AccentHex : SharkyMixHex (0x9498A0u, AccentHex, 140u);
  } else {
    MainCol = IsSelected ? 0xFFFFFFu : 0xD8DCE2u;
  }

  sharky_i32 Half = Size / 2 + 4;
  sharky_i32 X0 = Cx - Half, Y0 = Cy - Half, X1 = Cx + Half, Y1 = Cy + Half;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  sharky_i64 Cx256 = ((sharky_i64)Cx << 8) + 128;
  sharky_i64 Cy256 = ((sharky_i64)Cy << 8) + 128;
  sharky_i64 R256  = ((sharky_i64)Size * 256) / 2;
  sharky_i64 Sw256 = ((sharky_i64)Size * 256) / 13;
  if (Sw256 < 320) { Sw256 = 320; }

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
      sharky_i64 Dist = 1000000;

      if (Icon == SharkyIconPower) {
        sharky_i64 Dx = Px256 - Cx256;
        sharky_i64 Dy = Py256 - Cy256;
        sharky_i64 RadRing = (R256 * 76) / 100;
        sharky_i64 Len = (sharky_i64)SharkyISqrt64 ((sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy));
        sharky_i64 RingD = Len - RadRing;
        if (RingD < 0) { RingD = -RingD; }
        sharky_i64 AbsDx = (Dx < 0) ? -Dx : Dx;
        if (!(Dy < 0 && AbsDx * 100 < (-Dy) * 58)) {
          Dist = RingD - (Sw256 / 2);
        } else {
          sharky_i64 CapX = (RadRing * 50) / 100;
          sharky_i64 CapY = -(RadRing * 86) / 100;
          sharky_i64 D1 = (sharky_i64)SharkyISqrt64 ((sharky_u64)((AbsDx - CapX) * (AbsDx - CapX)) + (sharky_u64)((Dy - CapY) * (Dy - CapY))) - (Sw256 / 2);
          if (D1 < Dist) { Dist = D1; }
        }
        sharky_i64 StemD = SharkySegmentSdf256 (Px256, Py256, Cx256, Cy256 - (R256 * 92) / 100, Cx256, Cy256 - (R256 * 8) / 100) - (Sw256 / 2);
        if (StemD < Dist) { Dist = StemD; }
      } else if (Icon == SharkyIconFastboot) {
        sharky_i64 Ax = Cx256 + (R256 * 12) / 100;
        sharky_i64 Ay = Cy256 - (R256 * 86) / 100;
        sharky_i64 Bx = Cx256 - (R256 * 40) / 100;
        sharky_i64 By = Cy256 + (R256 * 4)  / 100;
        sharky_i64 Ex = Cx256 + (R256 * 34) / 100;
        sharky_i64 Ey = Cy256 - (R256 * 4)  / 100;
        sharky_i64 Fx = Cx256 - (R256 * 16) / 100;
        sharky_i64 Fy = Cy256 + (R256 * 86) / 100;
        sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Ax, Ay, Bx, By) - (Sw256 * 52) / 100;
        sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Bx, By, Ex, Ey) - (Sw256 * 52) / 100;
        sharky_i64 D3 = SharkySegmentSdf256 (Px256, Py256, Ex, Ey, Fx, Fy) - (Sw256 * 52) / 100;
        Dist = D1;
        if (D2 < Dist) { Dist = D2; }
        if (D3 < Dist) { Dist = D3; }
      } else if (Icon == SharkyIconDefault) {
        sharky_i64 TopY = Cy256 - (R256 * 32) / 100;
        sharky_i64 BotY = Cy256 + (R256 * 32) / 100;
        sharky_i64 Lx   = Cx256 - (R256 * 66) / 100;
        sharky_i64 Rx   = Cx256 + (R256 * 66) / 100;
        sharky_i64 Head = (R256 * 26) / 100;
        sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Lx, TopY, Rx, TopY) - (Sw256 / 2);
        sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Rx - Head, TopY - Head, Rx, TopY) - (Sw256 / 2);
        sharky_i64 D3 = SharkySegmentSdf256 (Px256, Py256, Rx - Head, TopY + Head, Rx, TopY) - (Sw256 / 2);
        sharky_i64 D4 = SharkySegmentSdf256 (Px256, Py256, Rx, BotY, Lx, BotY) - (Sw256 / 2);
        sharky_i64 D5 = SharkySegmentSdf256 (Px256, Py256, Lx + Head, BotY - Head, Lx, BotY) - (Sw256 / 2);
        sharky_i64 D6 = SharkySegmentSdf256 (Px256, Py256, Lx + Head, BotY + Head, Lx, BotY) - (Sw256 / 2);
        Dist = D1;
        if (D2 < Dist) { Dist = D2; }
        if (D3 < Dist) { Dist = D3; }
        if (D4 < Dist) { Dist = D4; }
        if (D5 < Dist) { Dist = D5; }
        if (D6 < Dist) { Dist = D6; }
      } else {
        sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Cx256 - (R256 * 60) / 100, Cy256 - (R256 * 44) / 100,
                                             Cx256 - (R256 * 6) / 100, Cy256) - (Sw256 * 62) / 100;
        sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Cx256 - (R256 * 60) / 100, Cy256 + (R256 * 44) / 100,
                                             Cx256 - (R256 * 6) / 100, Cy256) - (Sw256 * 62) / 100;
        sharky_i64 D3 = SharkySegmentSdf256 (Px256, Py256, Cx256 + (R256 * 6) / 100, Cy256 + (R256 * 44) / 100,
                                             Cx256 + (R256 * 66) / 100, Cy256 + (R256 * 44) / 100) - (Sw256 * 62) / 100;
        Dist = D1;
        if (D2 < Dist) { Dist = D2; }
        if (D3 < Dist) { Dist = D3; }
      }

      sharky_i32 Cov = SharkyClampCov255 (Dist);
      if (Cov > 0) {
        Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], MainCol, (sharky_u32)Cov);
      }
    }
  }
}

/* ---------- Brand Avatar (RGB565 + Analytical Circular SDF) ---------- */

static inline void
SharkyDrawBrandAvatar (
  const SHARKY_FB *Fb,
  sharky_i32       X,
  sharky_i32       Y,
  sharky_i32       Diam,
  sharky_u32       ScaleNum,
  sharky_u32       ScaleDen
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Diam < 16) {
    return;
  }
  sharky_i64 Cx256 = ((sharky_i64)X * 2 + (sharky_i64)Diam) << 7;
  sharky_i64 Cy256 = ((sharky_i64)Y * 2 + (sharky_i64)Diam) << 7;
  sharky_i64 Rad256 = (sharky_i64)Diam << 7;
  sharky_i64 RimW256 = SharkyScaleI32 (3 * 256, ScaleNum, ScaleDen);
  if (RimW256 < 320) { RimW256 = 320; }
  sharky_i64 HaloW256 = SharkyScaleI32 (5 * 256, ScaleNum, ScaleDen);
  sharky_i32 Pad = (sharky_i32)((HaloW256 >> 8) + 3);

  sharky_i32 X0 = X - Pad, Y0 = Y - Pad, X1 = X + Diam + Pad, Y1 = Y + Diam + Pad;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  const sharky_u32 SrcSz = SHARKY_BRAND_AVATAR_SIZE;
  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 Dy = (((sharky_i64)Py << 8) + 128) - Cy256;
    sharky_i64 Sy256 = 0;
    if (Py >= Y && Py < Y + Diam) {
      Sy256 = (((sharky_i64)(Py - Y) * (sharky_i64)(SrcSz - 1u)) << 8) / (sharky_i64)(Diam - 1);
    }
    sharky_u32 Sy0 = (sharky_u32)(Sy256 >> 8);
    if (Sy0 >= SrcSz) { Sy0 = SrcSz - 1u; }
    sharky_u32 Sy1 = (Sy0 + 1u < SrcSz) ? (Sy0 + 1u) : (SrcSz - 1u);
    sharky_u32 Fy  = (sharky_u32)(Sy256 & 0xFF);
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 Dx = (((sharky_i64)Px << 8) + 128) - Cx256;
      sharky_i64 Dist = (sharky_i64)SharkyISqrt64 ((sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy)) - Rad256;
      if (Dist > HaloW256 + 256) { continue; }
      sharky_u32 Col = Row[Px];
      if (Dist > 0 && HaloW256 > 0) {
        sharky_i64 HaloCov = ((HaloW256 - Dist) * 56) / HaloW256;
        if (HaloCov > 0) {
          if (HaloCov > 56) { HaloCov = 56; }
          Col = SharkyBlendRgb (Fb->Format, Col, 0xC8CCD4u, (sharky_u32)HaloCov);
        }
      }
      sharky_i32 OuterCov = SharkyClampCov255 (Dist);
      if (OuterCov > 0) {
        Col = SharkyBlendRgb (Fb->Format, Col, 0xDCDEE4u, (sharky_u32)OuterCov);
        sharky_i32 InnerCov = SharkyClampCov255 (Dist + RimW256);
        if (InnerCov > 0 && Px >= X && Px < X + Diam && Py >= Y && Py < Y + Diam) {
          sharky_i64 Sx256 = (((sharky_i64)(Px - X) * (sharky_i64)(SrcSz - 1u)) << 8) / (sharky_i64)(Diam - 1);
          sharky_u32 Sx0 = (sharky_u32)(Sx256 >> 8);
          if (Sx0 >= SrcSz) { Sx0 = SrcSz - 1u; }
          sharky_u32 Sx1 = (Sx0 + 1u < SrcSz) ? (Sx0 + 1u) : (SrcSz - 1u);
          sharky_u32 Fx  = (sharky_u32)(Sx256 & 0xFF);
          sharky_u32 C00 = SharkyUnpackRgb565 (gSharkyBrandAvatar[Sy0 * SrcSz + Sx0]);
          sharky_u32 C10 = SharkyUnpackRgb565 (gSharkyBrandAvatar[Sy0 * SrcSz + Sx1]);
          sharky_u32 C01 = SharkyUnpackRgb565 (gSharkyBrandAvatar[Sy1 * SrcSz + Sx0]);
          sharky_u32 C11 = SharkyUnpackRgb565 (gSharkyBrandAvatar[Sy1 * SrcSz + Sx1]);
          sharky_u32 R = ((((C00 >> 16) & 0xFFu) * (256u - Fx) + ((C10 >> 16) & 0xFFu) * Fx) * (256u - Fy) +
                          (((C01 >> 16) & 0xFFu) * (256u - Fx) + ((C11 >> 16) & 0xFFu) * Fx) * Fy + 32768u) >> 16;
          sharky_u32 G = ((((C00 >> 8) & 0xFFu)  * (256u - Fx) + ((C10 >> 8) & 0xFFu)  * Fx) * (256u - Fy) +
                          (((C01 >> 8) & 0xFFu)  * (256u - Fx) + ((C11 >> 8) & 0xFFu)  * Fx) * Fy + 32768u) >> 16;
          sharky_u32 B = (((C00 & 0xFFu)         * (256u - Fx) + (C10 & 0xFFu)         * Fx) * (256u - Fy) +
                          ((C01 & 0xFFu)         * (256u - Fx) + (C11 & 0xFFu)         * Fx) * Fy + 32768u) >> 16;
          Col = SharkyBlendRgb (Fb->Format, Col, (R << 16) | (G << 8) | B, (sharky_u32)InnerCov);
        }
      }
      Row[Px] = Col;
    }
  }
}

/* ---------- Circular Countdown Progress Ring + Split Inline Status ---------- */

static inline void
SharkyDrawCountdownRing (
  const SHARKY_FB *Fb,
  sharky_i32       Cx,
  sharky_i32       Cy,
  sharky_i32       Diam,
  sharky_u32       ProgressPermille,
  const char      *DigitText,
  sharky_u32       ScaleNum,
  sharky_u32       ScaleDen
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Diam < 18) { return; }
  if (ProgressPermille > 1000u) { ProgressPermille = 1000u; }

  sharky_i32 Rad = Diam / 2;
  sharky_i32 Pad = (Diam >= 40) ? 5 : 3;
  sharky_i32 X0 = Cx - Rad - Pad, Y0 = Cy - Rad - Pad;
  sharky_i32 X1 = Cx + Rad + Pad, Y1 = Cy + Rad + Pad;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  sharky_i64 Cx256 = ((sharky_i64)Cx << 8) + 128;
  sharky_i64 Cy256 = ((sharky_i64)Cy << 8) + 128;
  sharky_i64 R256  = ((sharky_i64)Diam << 7) - 384;
  sharky_i64 Thick256 = SharkyScaleI32 (5 * 256, ScaleNum, ScaleDen);
  if (Thick256 < 512) { Thick256 = 512; }
  sharky_i64 HalfT = Thick256 / 2;

  /* Active arc endpoints for smooth round caps */
  sharky_i64 Cap0X = Cx256;
  sharky_i64 Cap0Y = Cy256 - R256;
  sharky_i64 Cap1X = Cx256 + ((R256 * SharkySin1000Q10 (ProgressPermille)) >> 10);
  sharky_i64 Cap1Y = Cy256 - ((R256 * SharkyCos1000Q10 (ProgressPermille)) >> 10);

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
    sharky_i64 Dy = Py256 - Cy256;
    for (sharky_i32 Px = X0; Px < X1; Px++) {
      sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
      sharky_i64 Dx = Px256 - Cx256;
      sharky_i64 Len = (sharky_i64)SharkyISqrt64 ((sharky_u64)(Dx * Dx) + (sharky_u64)(Dy * Dy));
      sharky_u32 Col = Row[Px];

      /* Subtle dark frosted circular disc behind digit */
      sharky_i32 DiscCov = SharkyClampCov255 (Len - (R256 + HalfT));
      if (DiscCov > 0) {
        Col = SharkyBlendRgb (Fb->Format, Col, 0x1C1E22u, ((sharky_u32)DiscCov * 155u) / 255u);
      }

      /* Recessed circular background track */
      sharky_i64 RingD = Len - R256;
      if (RingD < 0) { RingD = -RingD; }
      sharky_i32 TrackCov = SharkyClampCov255 (RingD - HalfT);
      if (TrackCov > 0) {
        Col = SharkyBlendRgb (Fb->Format, Col, 0x585B62u, ((sharky_u32)TrackCov * 170u) / 255u);
      }

      /* Active crisp silver-white progress arc (clockwise from 12 o'clock) */
      if (ProgressPermille > 0u) {
        sharky_i64 ArcD = 1000000;
        if (ProgressPermille >= 998u) {
          ArcD = RingD - HalfT;
        } else {
          sharky_u32 Ang = SharkyAngleCw1000 (Dx, Dy);
          if (Ang <= ProgressPermille) {
            ArcD = RingD - HalfT;
          }
          /* Round caps at arc start & active sweep end */
          sharky_i64 D0x = Px256 - Cap0X, D0y = Py256 - Cap0Y;
          sharky_i64 D1x = Px256 - Cap1X, D1y = Py256 - Cap1Y;
          sharky_i64 C0 = (sharky_i64)SharkyISqrt64 ((sharky_u64)(D0x * D0x + D0y * D0y)) - HalfT;
          sharky_i64 C1 = (sharky_i64)SharkyISqrt64 ((sharky_u64)(D1x * D1x + D1y * D1y)) - HalfT;
          if (C0 < ArcD) { ArcD = C0; }
          if (C1 < ArcD) { ArcD = C1; }
        }
        /* Subtle neutral white bloom around active arc */
        if (ArcD > 0 && ArcD < 640) {
          sharky_u32 Ga = (sharky_u32)(((640 - ArcD) * 56) / 640);
          Col = SharkyBlendRgb (Fb->Format, Col, 0xDCE0E6u, Ga);
        }
        sharky_i32 ArcCov = SharkyClampCov255 (ArcD);
        if (ArcCov > 0) {
          Col = SharkyBlendRgb (Fb->Format, Col, 0xF4F6F9u, (sharky_u32)ArcCov);
        }
      }
      Row[Px] = Col;
    }
  }

  if (DigitText != NULL && DigitText[0] != '\0') {
    SharkyDrawUtf8Text (Fb, &gSharkyFontSm, DigitText, Cx - Rad, Cy, Diam, 1u,
                        (ScaleNum * 96u) / 100u, ScaleDen, 0xFFFFFFu);
  }
}

/* ---------- Keycap Legend Bar (Bottom Outlined Keycaps with SDF Arrow Glyphs) ---------- */

typedef enum {
  SharkyKeyUp     = 1,
  SharkyKeyDown   = 2,
  SharkyKeyEnter  = 3,
  SharkyKeyChar   = 4
} SHARKY_KEYCAP_KIND;

static inline void
SharkyDrawKeycap (
  const SHARKY_FB    *Fb,
  sharky_i32          X,
  sharky_i32          Y,
  sharky_i32          Sz,
  SHARKY_KEYCAP_KIND  Kind,
  char                Ch,
  sharky_u32          ScaleNum,
  sharky_u32          ScaleDen
  )
{
  sharky_i32 Rad256 = SharkyScaleI32 (10 * 256, ScaleNum, ScaleDen);
  sharky_i32 Bd256  = SharkyScaleI32 (384, ScaleNum, ScaleDen);
  if (Bd256 < 256) { Bd256 = 256; }
  SharkyDrawGlassPill (Fb, X, Y, Sz, Sz, Rad256, Bd256, 0x222428u, 155u, 0x787C84u, 138u);

  sharky_i32 Cx = X + Sz / 2;
  sharky_i32 Cy = Y + Sz / 2;
  if (Kind == SharkyKeyChar) {
    char Str[2] = { Ch, '\0' };
    SharkyDrawUtf8Text (Fb, &gSharkyFontSm, Str, X, Cy, Sz, 1u, (ScaleNum * 84u) / 100u, ScaleDen, 0xE4E6ECu);
    return;
  }

  /* Analytical SDF arrows inside keycap (↑, ↓, ↵) */
  sharky_i32 Half = (Sz * 38) / 100;
  sharky_i64 Cx256 = ((sharky_i64)Cx << 8) + 128;
  sharky_i64 Cy256 = ((sharky_i64)Cy << 8) + 128;
  sharky_i64 R256  = (sharky_i64)Half << 8;
  sharky_i64 Sw256 = (R256 * 18) / 100;
  if (Sw256 < 240) { Sw256 = 240; }

  for (sharky_i32 Py = Cy - Half - 2; Py <= Cy + Half + 2; Py++) {
    if (Py < 0 || Py >= (sharky_i32)Fb->Height) { continue; }
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_i64 Py256 = ((sharky_i64)Py << 8) + 128;
    for (sharky_i32 Px = Cx - Half - 2; Px <= Cx + Half + 2; Px++) {
      if (Px < 0 || Px >= (sharky_i32)Fb->Width) { continue; }
      sharky_i64 Px256 = ((sharky_i64)Px << 8) + 128;
      sharky_i64 D = 1000000;
      if (Kind == SharkyKeyUp) {
        sharky_i64 TopY = Cy256 - (R256 * 72) / 100;
        sharky_i64 BotY = Cy256 + (R256 * 72) / 100;
        sharky_i64 Hd   = (R256 * 48) / 100;
        sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Cx256, TopY, Cx256, BotY) - Sw256 / 2;
        sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Cx256, TopY, Cx256 - Hd, TopY + Hd) - Sw256 / 2;
        sharky_i64 D3 = SharkySegmentSdf256 (Px256, Py256, Cx256, TopY, Cx256 + Hd, TopY + Hd) - Sw256 / 2;
        D = (D1 < D2) ? D1 : D2; if (D3 < D) { D = D3; }
      } else if (Kind == SharkyKeyDown) {
        sharky_i64 TopY = Cy256 - (R256 * 72) / 100;
        sharky_i64 BotY = Cy256 + (R256 * 72) / 100;
        sharky_i64 Hd   = (R256 * 48) / 100;
        sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Cx256, TopY, Cx256, BotY) - Sw256 / 2;
        sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Cx256, BotY, Cx256 - Hd, BotY - Hd) - Sw256 / 2;
        sharky_i64 D3 = SharkySegmentSdf256 (Px256, Py256, Cx256, BotY, Cx256 + Hd, BotY - Hd) - Sw256 / 2;
        D = (D1 < D2) ? D1 : D2; if (D3 < D) { D = D3; }
      } else {
        /* Return elbow arrow ↵ */
        sharky_i64 Rx   = Cx256 + (R256 * 66) / 100;
        sharky_i64 Lx   = Cx256 - (R256 * 62) / 100;
        sharky_i64 TopY = Cy256 - (R256 * 44) / 100;
        sharky_i64 BotY = Cy256 + (R256 * 26) / 100;
        sharky_i64 Hd   = (R256 * 36) / 100;
        sharky_i64 D1 = SharkySegmentSdf256 (Px256, Py256, Rx, TopY, Rx, BotY) - Sw256 / 2;
        sharky_i64 D2 = SharkySegmentSdf256 (Px256, Py256, Rx, BotY, Lx, BotY) - Sw256 / 2;
        sharky_i64 D3 = SharkySegmentSdf256 (Px256, Py256, Lx, BotY, Lx + Hd, BotY - Hd) - Sw256 / 2;
        sharky_i64 D4 = SharkySegmentSdf256 (Px256, Py256, Lx, BotY, Lx + Hd, BotY + Hd) - Sw256 / 2;
        D = (D1 < D2) ? D1 : D2; if (D3 < D) { D = D3; } if (D4 < D) { D = D4; }
      }
      sharky_i32 Cov = SharkyClampCov255 (D);
      if (Cov > 0) {
        Row[Px] = SharkyBlendRgb (Fb->Format, Row[Px], 0xE4E6ECu, (sharky_u32)Cov);
      }
    }
  }
}

static inline void
SharkyDrawKeycapLegend (const SHARKY_FB *Fb, const SHARKY_MENU_LAYOUT *L)
{
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) { return; }
  const sharky_u32 Kb = L->Spec.KeyboardReady;
  const char *LblNav  = L->LangEn ? (Kb ? "Arrows/Vol Navigate" : "Vol/Arrows Navigate")
                                  : (Kb ? "方向/音量 切换" : "音量+/- 切换");
  const char *LblBoot = L->LangEn ? (Kb ? "Enter/Power Boot" : "Power/Enter Boot")
                                  : (Kb ? "回车/电源 启动" : "电源/回车 启动");
  const char *LblQck  = L->LangEn ? "Quick Select" : "快速选择";
  const char *LblDef  = L->LangEn ? "Set Default"  : "设为默认";

  sharky_u32 TxtNum = (L->ScaleNum * 90u) / 100u;
  sharky_i32 KeySz  = SharkyScaleI32 (48, L->ScaleNum, L->ScaleDen);
  if (KeySz < 20) { KeySz = 20; }
  sharky_i32 KeyGap = SharkyScaleI32 (12, L->ScaleNum, L->ScaleDen);
  sharky_i32 LblGap = SharkyScaleI32 (18, L->ScaleNum, L->ScaleDen);
  sharky_i32 GrpGap = SharkyScaleI32 (64, L->ScaleNum, L->ScaleDen);

  sharky_i32 WNav  = KeySz * 2 + KeyGap + LblGap + SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, LblNav,  TxtNum, L->ScaleDen);
  sharky_i32 WBoot = KeySz     +          LblGap + SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, LblBoot, TxtNum, L->ScaleDen);
  sharky_i32 WQck  = KeySz * 2 + KeyGap + LblGap + SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, LblQck,  TxtNum, L->ScaleDen);
  sharky_i32 WDef  = KeySz     +          LblGap + SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, LblDef,  TxtNum, L->ScaleDen);
  sharky_i32 TotalW = WNav + WBoot + WQck + WDef + GrpGap * 3;
  if (TotalW > (sharky_i32)Fb->Width - 40) {
    /* Narrow screen fallback: plain centered FooterHint text */
    SharkyDrawUtf8Text (Fb, &gSharkyFontSm, L->Spec.FooterHint, 20, L->FooterCenterY,
                        (sharky_i32)Fb->Width - 40, 1u, TxtNum, L->ScaleDen, SHARKY_COL_HINT_TX);
    return;
  }

  sharky_i32 CurX = ((sharky_i32)Fb->Width - TotalW) / 2;
  sharky_i32 KeyY = L->FooterCenterY - KeySz / 2;
  sharky_i32 Cy   = L->FooterCenterY;

  /* Group 1: [↑] [↓] 切换系统 */
  SharkyDrawKeycap (Fb, CurX, KeyY, KeySz, SharkyKeyUp, 0, L->ScaleNum, L->ScaleDen);
  CurX += KeySz + KeyGap;
  SharkyDrawKeycap (Fb, CurX, KeyY, KeySz, SharkyKeyDown, 0, L->ScaleNum, L->ScaleDen);
  CurX += KeySz + LblGap;
  CurX += SharkyDrawUtf8Text (Fb, &gSharkyFontSm, LblNav, CurX, Cy, 400, 0u, TxtNum, L->ScaleDen, SHARKY_COL_HINT_TX);
  CurX += GrpGap;

  /* Group 2: [↵] 确认启动 */
  SharkyDrawKeycap (Fb, CurX, KeyY, KeySz, SharkyKeyEnter, 0, L->ScaleNum, L->ScaleDen);
  CurX += KeySz + LblGap;
  CurX += SharkyDrawUtf8Text (Fb, &gSharkyFontSm, LblBoot, CurX, Cy, 400, 0u, TxtNum, L->ScaleDen, SHARKY_COL_HINT_TX);
  CurX += GrpGap;

  /* Group 3: [1] [2] 快速选择 */
  SharkyDrawKeycap (Fb, CurX, KeyY, KeySz, SharkyKeyChar, '1', L->ScaleNum, L->ScaleDen);
  CurX += KeySz + KeyGap;
  SharkyDrawKeycap (Fb, CurX, KeyY, KeySz, SharkyKeyChar, '2', L->ScaleNum, L->ScaleDen);
  CurX += KeySz + LblGap;
  CurX += SharkyDrawUtf8Text (Fb, &gSharkyFontSm, LblQck, CurX, Cy, 400, 0u, TxtNum, L->ScaleDen, SHARKY_COL_HINT_TX);
  CurX += GrpGap;

  /* Group 4: [D] 设为默认 */
  SharkyDrawKeycap (Fb, CurX, KeyY, KeySz, SharkyKeyChar, 'D', L->ScaleNum, L->ScaleDen);
  CurX += KeySz + LblGap;
  (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, LblDef, CurX, Cy, 400, 0u, TxtNum, L->ScaleDen, SHARKY_COL_HINT_TX);
}

/* ---------- Layout Computation ---------- */

static inline void
SharkyInitMenuSpec (SHARKY_MENU_SPEC *Spec, sharky_u32 LangEn)
{
  if (Spec == NULL) { return; }
  Spec->LangEn = LangEn ? 1u : 0u;
  Spec->KeyboardReady = 0u;
  Spec->ItemCount = 0u;
  SharkyCopyUtf8 (Spec->BrandName, sizeof (Spec->BrandName), "幻梦OuO");
  Spec->ClockText[0] = '\0';
  if (Spec->LangEn) {
    SharkyCopyUtf8 (Spec->Title, sizeof (Spec->Title), "Select Operating System");
    SharkyCopyUtf8 (Spec->HwInfo, sizeof (Spec->HwInfo), "Xiaomi Pad 6S Pro  ·  SM8550");
    SharkyCopyUtf8 (Spec->FooterHint, sizeof (Spec->FooterHint),
      "Vol/Arrows Navigate   ·   Power/Enter Boot   ·   1-2 Quick Select   ·   D Set Default");
  } else {
    SharkyCopyUtf8 (Spec->Title, sizeof (Spec->Title), "选择启动系统");
    SharkyCopyUtf8 (Spec->HwInfo, sizeof (Spec->HwInfo), "小米平板 6S Pro  ·  SM8550");
    SharkyCopyUtf8 (Spec->FooterHint, sizeof (Spec->FooterHint),
      "音量+/- / 方向 切换   ·   电源/回车 启动   ·   1-2 快速选择   ·   D 设为默认");
  }
  for (sharky_u32 i = 0u; i < SHARKY_MENU_MAX_ITEMS; i++) {
    Spec->Items[i].Label[0] = '\0';
    Spec->Items[i].Subtitle[0] = '\0';
    Spec->Items[i].Icon = SharkyIconGeneric;
    Spec->Items[i].Role = SharkyRolePrimary;
    Spec->Items[i].AccentHex = 0u;
    Spec->Items[i].Shortcut = 0u;
  }
}

static inline void
SharkyRectUnion (SHARKY_RECT *Acc, const SHARKY_RECT *Add)
{
  if (Add->W <= 0 || Add->H <= 0) { return; }
  if (Acc->W <= 0 || Acc->H <= 0) {
    *Acc = *Add;
    return;
  }
  sharky_i32 X0 = (Acc->X < Add->X) ? Acc->X : Add->X;
  sharky_i32 Y0 = (Acc->Y < Add->Y) ? Acc->Y : Add->Y;
  sharky_i32 X1 = ((Acc->X + Acc->W) > (Add->X + Add->W)) ? (Acc->X + Acc->W) : (Add->X + Add->W);
  sharky_i32 Y1 = ((Acc->Y + Acc->H) > (Add->Y + Add->H)) ? (Acc->Y + Acc->H) : (Add->Y + Add->H);
  Acc->X = X0;
  Acc->Y = Y0;
  Acc->W = X1 - X0;
  Acc->H = Y1 - Y0;
}

static inline void
SharkyComputeLayoutRich (
  sharky_u32              Width,
  sharky_u32              Height,
  const SHARKY_MENU_SPEC *Spec,
  SHARKY_MENU_LAYOUT     *Out
  )
{
  sharky_u32 ItemCount = (Spec != NULL) ? Spec->ItemCount : 0u;
  if (ItemCount == 0u) { ItemCount = 1u; }
  if (ItemCount > SHARKY_MENU_MAX_ITEMS) { ItemCount = SHARKY_MENU_MAX_ITEMS; }

  Out->ItemCount = ItemCount;
  Out->LangEn = (Spec != NULL) ? Spec->LangEn : 0u;
  if (Spec != NULL) {
    Out->Spec = *Spec;
    Out->Spec.ItemCount = ItemCount;
  } else {
    SharkyInitMenuSpec (&Out->Spec, 0u);
    Out->Spec.ItemCount = ItemCount;
  }

  sharky_u32 PrimaryCount = 0u;
  sharky_u32 UtilityCount = 0u;
  for (sharky_u32 i = 0u; i < SHARKY_MENU_MAX_ITEMS; i++) {
    Out->CardRect[i].X = 0; Out->CardRect[i].Y = 0;
    Out->CardRect[i].W = 0; Out->CardRect[i].H = 0;
    if (i < ItemCount) {
      if (Out->Spec.Items[i].Role == SharkyRoleUtility) {
        UtilityCount++;
      } else {
        PrimaryCount++;
      }
    }
  }
  Out->PrimaryCount = PrimaryCount;
  Out->UtilityCount = UtilityCount;
  Out->HeroMode     = 0u; /* Vertical stack of wide frosted glass cards (matches target UI) */

  sharky_u32 MinDim   = (Width < Height) ? Width : Height;
  sharky_u32 ScaleNum = MinDim;
  sharky_u32 ScaleDen = SHARKY_MENU_REF_HEIGHT;

  sharky_u32 RefCardW = 1660u;
  sharky_u32 RefCardH = (PrimaryCount <= 2u) ? 260u : ((PrimaryCount == 3u) ? 202u : ((PrimaryCount == 4u) ? 156u : 132u));
  sharky_u32 RefGap   = (PrimaryCount <= 2u) ? 38u  : ((PrimaryCount == 3u) ? 28u  : 20u);
  sharky_u32 RefPrimaryH = (PrimaryCount > 0u) ? (PrimaryCount * RefCardH + (PrimaryCount - 1u) * RefGap) : 0u;
  sharky_u32 RefUtilH    = (UtilityCount > 0u) ? 120u : 0u;

  /* Fit cleanly within 90% of screen width and height */
  sharky_u32 RefTotalH = 192u /* top bar */ + 150u /* title+hw */ + 112u + RefPrimaryH + 80u + 104u /* status pill */ + 68u + RefUtilH + 170u /* footer */;
  if (Width > 0u) {
    sharky_u64 MaxScaleH = ((sharky_u64)Width * 88u * ScaleDen) / (100u * (sharky_u64)RefCardW);
    if (MaxScaleH < (sharky_u64)ScaleNum) { ScaleNum = (sharky_u32)MaxScaleH; }
  }
  if (Height > 0u && RefTotalH > 0u) {
    sharky_u64 MaxScaleV = ((sharky_u64)Height * 96u * ScaleDen) / (100u * (sharky_u64)RefTotalH);
    if (MaxScaleV < (sharky_u64)ScaleNum) { ScaleNum = (sharky_u32)MaxScaleV; }
  }
  if (ScaleNum < 256u) { ScaleNum = 256u; }

  Out->ScaleNum = ScaleNum;
  Out->ScaleDen = ScaleDen;

  /* 1. Top Header Bar (Avatar + 幻梦OuO on top-left; Clock + icons on top-right) */
  sharky_i32 MarginX  = SharkyScaleI32 (96, ScaleNum, ScaleDen);
  sharky_i32 TopBarY  = SharkyScaleI32 (68, ScaleNum, ScaleDen);
  sharky_i32 AvatarSz = SharkyScaleI32 (92, ScaleNum, ScaleDen);
  Out->AvatarRect.X = MarginX;
  Out->AvatarRect.Y = TopBarY;
  Out->AvatarRect.W = AvatarSz;
  Out->AvatarRect.H = AvatarSz;
  Out->TopBarRect.X = MarginX;
  Out->TopBarRect.Y = TopBarY;
  Out->TopBarRect.W = (sharky_i32)Width - 2 * MarginX;
  Out->TopBarRect.H = AvatarSz;

  /* 2. Compute vertically balanced middle composition (Title + HwInfo + OS Cards + Countdown + Util Capsule) */
  sharky_i32 TitleH    = SharkyScaleI32 (92, ScaleNum, ScaleDen);
  sharky_i32 HwGap     = SharkyScaleI32 (34, ScaleNum, ScaleDen);
  sharky_i32 HwH       = SharkyScaleI32 (44, ScaleNum, ScaleDen);
  sharky_i32 StageGap  = SharkyScaleI32 (108, ScaleNum, ScaleDen);
  sharky_i32 CardH     = SharkyScaleI32 ((sharky_i32)RefCardH, ScaleNum, ScaleDen);
  sharky_i32 CardGap   = SharkyScaleI32 ((sharky_i32)RefGap,   ScaleNum, ScaleDen);
  sharky_i32 PrimaryH  = (PrimaryCount > 0u) ? ((sharky_i32)PrimaryCount * CardH + (sharky_i32)(PrimaryCount - 1u) * CardGap) : 0;
  sharky_i32 StatusGap = SharkyScaleI32 (80, ScaleNum, ScaleDen);
  sharky_i32 StatusH   = SharkyScaleI32 (104, ScaleNum, ScaleDen);
  sharky_i32 UtilGap   = (UtilityCount > 0u) ? SharkyScaleI32 (68, ScaleNum, ScaleDen) : 0;
  sharky_i32 UtilH     = (UtilityCount > 0u) ? SharkyScaleI32 ((sharky_i32)RefUtilH, ScaleNum, ScaleDen) : 0;

  sharky_i32 FooterMargin = SharkyScaleI32 (116, ScaleNum, ScaleDen);
  Out->FooterCenterY = (sharky_i32)Height - FooterMargin;

  sharky_i32 MiddleH = TitleH + HwGap + HwH + StageGap + PrimaryH + StatusGap + StatusH + UtilGap + UtilH;
  sharky_i32 AvailTop = Out->TopBarRect.Y + Out->TopBarRect.H + SharkyScaleI32 (32, ScaleNum, ScaleDen);
  sharky_i32 AvailBot = Out->FooterCenterY - SharkyScaleI32 (84, ScaleNum, ScaleDen);
  sharky_i32 StartY   = AvailTop + ((AvailBot - AvailTop) - MiddleH) / 2;
  if (StartY < AvailTop) { StartY = AvailTop; }

  /* Title Rect */
  sharky_i32 MaxTitleW = (sharky_i32)Width - SharkyScaleI32 (160, ScaleNum, ScaleDen);
  if (MaxTitleW < 64) { MaxTitleW = (sharky_i32)Width; }
  Out->TitleRect.X = ((sharky_i32)Width - MaxTitleW) / 2;
  Out->TitleRect.Y = StartY;
  Out->TitleRect.W = MaxTitleW;
  Out->TitleRect.H = TitleH;

  /* Floating Hardware Telemetry Line Rect */
  Out->HwPillRect.X = Out->TitleRect.X;
  Out->HwPillRect.Y = Out->TitleRect.Y + Out->TitleRect.H + HwGap;
  Out->HwPillRect.W = Out->TitleRect.W;
  Out->HwPillRect.H = HwH;

  /* Primary OS Stacked Wide Glass Cards */
  sharky_i32 CardW = SharkyScaleI32 ((sharky_i32)RefCardW, ScaleNum, ScaleDen);
  sharky_i32 MaxCW = (sharky_i32)Width - SharkyScaleI32 (120, ScaleNum, ScaleDen);
  if (CardW > MaxCW) { CardW = MaxCW; }
  sharky_i32 CardX  = ((sharky_i32)Width - CardW) / 2;
  sharky_i32 StageY = Out->HwPillRect.Y + Out->HwPillRect.H + StageGap;
  sharky_u32 PIdx   = 0u;
  for (sharky_u32 i = 0u; i < ItemCount; i++) {
    if (Out->Spec.Items[i].Role != SharkyRolePrimary) { continue; }
    Out->CardRect[i].X = CardX;
    Out->CardRect[i].Y = StageY + (sharky_i32)PIdx * (CardH + CardGap);
    Out->CardRect[i].W = CardW;
    Out->CardRect[i].H = CardH;
    PIdx++;
  }

  /* Countdown Ring + Inline Status Bounds (directly below OS cards, above utility capsule!) */
  sharky_i32 StatusY = StageY + PrimaryH + StatusGap;
  sharky_i32 StatusW = (sharky_i32)Width - SharkyScaleI32 (120, ScaleNum, ScaleDen);
  Out->StatusBounds.X = ((sharky_i32)Width - StatusW) / 2;
  Out->StatusBounds.Y = StatusY;
  Out->StatusBounds.W = StatusW;
  Out->StatusBounds.H = StatusH;

  /* Unified Segmented Glass Utility Capsule (below countdown status) */
  Out->UtilCapsuleRect.X = 0; Out->UtilCapsuleRect.Y = 0;
  Out->UtilCapsuleRect.W = 0; Out->UtilCapsuleRect.H = 0;
  if (UtilityCount > 0u) {
    sharky_i32 UtilY = StatusY + StatusH + UtilGap;
    sharky_i32 CapW  = SharkyScaleI32 ((UtilityCount == 3u) ? 1240 : (sharky_i32)(UtilityCount * 410u), ScaleNum, ScaleDen);
    sharky_i32 MaxCapW = (sharky_i32)Width - SharkyScaleI32 (120, ScaleNum, ScaleDen);
    if (CapW > MaxCapW) { CapW = MaxCapW; }
    sharky_i32 CapX = ((sharky_i32)Width - CapW) / 2;
    Out->UtilCapsuleRect.X = CapX;
    Out->UtilCapsuleRect.Y = UtilY;
    Out->UtilCapsuleRect.W = CapW;
    Out->UtilCapsuleRect.H = UtilH;

    sharky_i32 SegW = CapW / (sharky_i32)UtilityCount;
    sharky_u32 UIdx = 0u;
    for (sharky_u32 i = 0u; i < ItemCount; i++) {
      if (Out->Spec.Items[i].Role != SharkyRoleUtility) { continue; }
      Out->CardRect[i].X = CapX + (sharky_i32)UIdx * SegW;
      Out->CardRect[i].Y = UtilY;
      Out->CardRect[i].W = (UIdx + 1u == UtilityCount) ? (CapX + CapW - Out->CardRect[i].X) : SegW;
      Out->CardRect[i].H = UtilH;
      UIdx++;
    }
  }

  Out->GlowPadPx = SharkyScaleI32 (30, ScaleNum, ScaleDen);
  if (Out->GlowPadPx < 10) { Out->GlowPadPx = 10; }

  /* CardsBounds covers all primary cards (+ glow halos) + utility capsule, clipped to non-overlapping vertical spans */
  Out->CardsBounds.X = 0; Out->CardsBounds.Y = 0;
  Out->CardsBounds.W = 0; Out->CardsBounds.H = 0;
  for (sharky_u32 i = 0u; i < ItemCount; i++) {
    sharky_i32 Pad = (Out->Spec.Items[i].Role == SharkyRolePrimary) ? (Out->GlowPadPx + 4) : 6;
    SHARKY_RECT Padded = {
      Out->CardRect[i].X - Pad, Out->CardRect[i].Y - Pad,
      Out->CardRect[i].W + 2 * Pad, Out->CardRect[i].H + 2 * Pad
    };
    SharkyRectUnion (&Out->CardsBounds, &Padded);
  }

  Out->DividerRect.X = CardX;
  Out->DividerRect.Y = Out->FooterCenterY - SharkyScaleI32 (48, ScaleNum, ScaleDen);
  Out->DividerRect.W = CardW;
  Out->DividerRect.H = 0; /* No line over lake — clean floating keycaps */

  Out->CardRadius256     = SharkyScaleI32 (30 * 256, ScaleNum, ScaleDen);
  Out->PillRadius256     = (UtilH > 0) ? (UtilH << 7) : SharkyScaleI32 (58 * 256, ScaleNum, ScaleDen);
  Out->BorderWidth256    = SharkyScaleI32 (512, ScaleNum, ScaleDen);  /* 2.0 px */
  Out->BorderSelWidth256 = SharkyScaleI32 (896, ScaleNum, ScaleDen);  /* 3.5 px */
  if (Out->BorderWidth256 < 256)    { Out->BorderWidth256 = 256; }
  if (Out->BorderSelWidth256 < 512) { Out->BorderSelWidth256 = 512; }

  Out->HairlineHeight = SharkyScaleI32 (8, ScaleNum, ScaleDen);
  if (Out->HairlineHeight < 4) { Out->HairlineHeight = 4; }
  Out->PillInsetX   = SharkyScaleI32 (36, ScaleNum, ScaleDen);
  Out->PillWidth    = SharkyScaleI32 (7,  ScaleNum, ScaleDen);
  Out->PillHeight   = SharkyScaleI32 (52, ScaleNum, ScaleDen);
  Out->TextInsetX   = SharkyScaleI32 (72, ScaleNum, ScaleDen);
  Out->TextRightPad = SharkyScaleI32 (44, ScaleNum, ScaleDen);
}

/* ---------- Card, Segmented Utility Capsule, and Countdown Strip Drawing ---------- */

static inline void
SharkyDrawPrimaryCard (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Index,
  sharky_u32                IsSelected,
  sharky_u32                IsDefault
  )
{
  const SHARKY_RECT            *R = &L->CardRect[Index];
  const SHARKY_MENU_ENTRY_DESC *E = &L->Spec.Items[Index];
  sharky_u32 AccentHex = (E->AccentHex != 0u) ? E->AccentHex : SharkyDefaultAccentForIcon (E->Icon);

  /* 1. Draw true frosted-glass rounded card with crisp silver-white border & subtle halo when selected */
  if (IsSelected) {
    SharkyDrawFrostedCard (
      Fb, R->X, R->Y, R->W, R->H,
      L->CardRadius256, L->BorderSelWidth256, L->GlowPadPx, 1u,
      0x4E5056u, 0x3A3C42u, 148u, 164u,
      SHARKY_COL_CARD_SEL_BD, 248u
      );
  } else {
    SharkyDrawFrostedCard (
      Fb, R->X, R->Y, R->W, R->H,
      L->CardRadius256, L->BorderWidth256, L->GlowPadPx, 0u,
      0x303236u, 0x24262Au, 152u, 168u,
      SHARKY_COL_CARD_UNS_BD, 132u
      );
  }

  /* 2. Left OS Icon floating directly on glass */
  sharky_i32 IconSz = (R->H * 50) / 100;
  sharky_i32 MaxIcon = SharkyScaleI32 (128, L->ScaleNum, L->ScaleDen);
  if (IconSz > MaxIcon) { IconSz = MaxIcon; }
  if (IconSz < 28)      { IconSz = 28; }
  sharky_i32 IconCx = R->X + SharkyScaleI32 (148, L->ScaleNum, L->ScaleDen);
  sharky_i32 IconCy = R->Y + R->H / 2;
  SharkyDrawVectorIcon (Fb, E->Icon, IconCx, IconCy, IconSz, AccentHex, IsSelected);

  /* 3. Far-right circular radio checkmark indicator */
  sharky_i32 RadioDiam = SharkyScaleI32 (58, L->ScaleNum, L->ScaleDen);
  if (RadioDiam > R->H / 2) { RadioDiam = R->H / 2; }
  sharky_i32 RadioCx = R->X + R->W - SharkyScaleI32 (108, L->ScaleNum, L->ScaleDen);
  SharkyDrawRadioIndicator (Fb, RadioCx, IconCy, RadioDiam, IsSelected);

  /* 4. Middle OS Title + Inline [★ 默认] Badge + Subtitle */
  sharky_i32 TxX     = R->X + SharkyScaleI32 (270, L->ScaleNum, L->ScaleDen);
  sharky_i32 MaxTxW  = (RadioCx - RadioDiam / 2 - SharkyScaleI32 (40, L->ScaleNum, L->ScaleDen)) - TxX;
  sharky_u32 TxHex   = IsSelected ? SHARKY_COL_CARD_SEL_TX  : SHARKY_COL_CARD_UNS_TX;
  sharky_u32 SubHex  = IsSelected ? SHARKY_COL_CARD_SEL_SUB : SHARKY_COL_CARD_UNS_SUB;
  sharky_u32 NameNum = (L->ScaleNum * ((L->PrimaryCount <= 2u) ? 72u : 60u)) / 100u;

  sharky_i32 DefReserve = 0;
  const char *DefText = L->LangEn ? "DEFAULT" : "默认";
  sharky_i32 DefH   = SharkyScaleI32 (48, L->ScaleNum, L->ScaleDen);
  sharky_i32 StarR  = SharkyScaleI32 (10, L->ScaleNum, L->ScaleDen);
  sharky_u32 DefNum = (L->ScaleNum * 84u) / 100u;
  sharky_i32 DefTxW = SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, DefText, DefNum, L->ScaleDen);
  sharky_i32 DefW   = SharkyScaleI32 (22, L->ScaleNum, L->ScaleDen) + StarR * 2 + SharkyScaleI32 (10, L->ScaleNum, L->ScaleDen) + DefTxW + SharkyScaleI32 (22, L->ScaleNum, L->ScaleDen);
  sharky_i32 DefGap = SharkyScaleI32 (28, L->ScaleNum, L->ScaleDen);
  if (IsDefault) {
    DefReserve = DefGap + DefW;
  }

  sharky_i32 NameY = (E->Subtitle[0] != '\0') ? (R->Y + (R->H * 38) / 100) : IconCy;
  sharky_i32 SubY  = R->Y + (R->H * 66) / 100;
  sharky_i32 NameMaxW = MaxTxW - DefReserve;
  if (NameMaxW < 64) { NameMaxW = MaxTxW; }

  sharky_i32 DrawnNameW = SharkyDrawUtf8Text (Fb, &gSharkyFontLg, E->Label, TxX, NameY, NameMaxW, 0u,
                                              NameNum, L->ScaleDen, TxHex);

  if (IsDefault && (TxX + DrawnNameW + DefGap + DefW <= RadioCx - RadioDiam / 2 - 16)) {
    sharky_i32 DefX = TxX + DrawnNameW + DefGap;
    sharky_i32 DefY = NameY - DefH / 2;
    SharkyDrawGlassPill (
      Fb, DefX, DefY, DefW, DefH, DefH << 7, L->BorderWidth256,
      IsSelected ? 0x6E7178u : 0x484B52u, IsSelected ? 148u : 124u,
      IsSelected ? 0xB8BCC4u : 0x82868Eu, IsSelected ? 140u : 105u
      );
    sharky_i32 StarCx = DefX + SharkyScaleI32 (22, L->ScaleNum, L->ScaleDen) + StarR;
    SharkyDrawMiniStar (Fb, StarCx, NameY, StarR, IsSelected ? 0xF2F4F7u : 0xD0D4DCu);
    sharky_i32 DefTxtX = StarCx + StarR + SharkyScaleI32 (10, L->ScaleNum, L->ScaleDen);
    (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, DefText, DefTxtX, NameY, DefTxW + 12, 0u,
                              DefNum, L->ScaleDen, IsSelected ? 0xFFFFFFu : 0xDCE0E6u);
  }

  if (E->Subtitle[0] != '\0') {
    (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, E->Subtitle, TxX, SubY, MaxTxW, 0u,
                              L->ScaleNum, L->ScaleDen, SubHex);
  }
}

/* Draw the single unified segmented frosted-glass utility capsule (Toggle Default | Fastboot | Power Off). */
static inline void
SharkyDrawUtilityCapsule (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Selected
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL || L->UtilityCount == 0u || L->UtilCapsuleRect.W <= 0) {
    return;
  }
  const SHARKY_RECT *C = &L->UtilCapsuleRect;
  /* Outer translucent frosted charcoal glass pill */
  SharkyDrawFrostedCard (
    Fb, C->X, C->Y, C->W, C->H,
    C->H << 7, L->BorderWidth256, 4, 0u,
    0x2E3034u, 0x222428u, 144u, 162u,
    0x848890u, 142u
    );

  sharky_i32 Inset = SharkyScaleI32 (8, L->ScaleNum, L->ScaleDen);
  if (Inset < 3) { Inset = 3; }
  sharky_i32 SepH  = (C->H * 40) / 100;
  sharky_i32 SepW  = SharkyScaleI32 (2, L->ScaleNum, L->ScaleDen);
  if (SepW < 1) { SepW = 1; }
  sharky_i32 SepY  = C->Y + (C->H - SepH) / 2;

  sharky_u32 UIdx = 0u;
  for (sharky_u32 i = 0u; i < L->ItemCount; i++) {
    if (L->Spec.Items[i].Role != SharkyRoleUtility) { continue; }
    const SHARKY_RECT            *R = &L->CardRect[i];
    const SHARKY_MENU_ENTRY_DESC *E = &L->Spec.Items[i];
    sharky_u32 IsSel = (i == Selected) ? 1u : 0u;
    sharky_u32 AccentHex = (E->AccentHex != 0u) ? E->AccentHex : SharkyDefaultAccentForIcon (E->Icon);

    /* Vertical glass separator before segments 1..N-1 */
    if (UIdx > 0u) {
      SharkyFillRectAlpha (Fb, R->X - SepW / 2, SepY, SepW, SepH, 0x9A9EA6u, 76u);
    }

    /* Active segment highlight inside the capsule */
    if (IsSel) {
      sharky_i32 Hx = R->X + Inset;
      sharky_i32 Hy = R->Y + Inset;
      sharky_i32 Hw = R->W - 2 * Inset;
      sharky_i32 Hh = R->H - 2 * Inset;
      SharkyDrawGlassPill (
        Fb, Hx, Hy, Hw, Hh, Hh << 7, L->BorderSelWidth256,
        0x565960u, 158u, 0xECEEF2u, 238u
        );
    }

    sharky_i32 IconSz = SharkyScaleI32 (34, L->ScaleNum, L->ScaleDen);
    sharky_i32 Gap    = SharkyScaleI32 (16, L->ScaleNum, L->ScaleDen);
    sharky_u32 TxtNum = (L->ScaleNum * 96u) / 100u;
    sharky_i32 TextW  = SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, E->Label, TxtNum, L->ScaleDen);
    sharky_i32 MaxW   = R->W - SharkyScaleI32 (36, L->ScaleNum, L->ScaleDen);
    if (TextW > MaxW - IconSz - Gap) { TextW = MaxW - IconSz - Gap; }
    if (TextW < 16) { TextW = 16; }

    sharky_i32 GroupW = IconSz + Gap + TextW;
    sharky_i32 StartX = R->X + (R->W - GroupW) / 2;
    sharky_i32 MidY   = R->Y + R->H / 2;
    SharkyDrawVectorIcon (Fb, E->Icon, StartX + IconSz / 2, MidY, IconSz, AccentHex, IsSel);
    (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, E->Label, StartX + IconSz + Gap, MidY, TextW + 12, 0u,
                              TxtNum, L->ScaleDen, IsSel ? 0xFFFFFFu : 0xE2E5EAu);
    UIdx++;
  }
}

/* Render frosted-glass countdown pill capsule housing circular ring + split inline status strip
 * strictly inside L->StatusBounds (guaranteeing 100% bit-for-bit dirty-rect parity!).
 * When ProgressPermille > 0:
 *   - If StatusText starts with a number (e.g. "5 秒后自动启动 Windows 11 | 按任意键取消"),
 *     renders frosted glass pill [Ring(digit) + bright left text | muted right text].
 *   - If StatusText is NULL (legacy callers), renders the sleek circular countdown ring alone.
 * When ProgressPermille == 0:
 *   - Renders centered status/toast text inside a matching frosted glass pill. */
static inline void
SharkyDrawStatusStripEx (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                ProgressPermille,
  const char               *StatusText,
  sharky_u32                StatusColorHex
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) { return; }
  const SHARKY_RECT *S = &L->StatusBounds;
  /* Always restore sharp wallpaper pixels underneath for bit-for-bit dirty parity! */
  SharkyFillBgRect (Fb, S->X, S->Y, S->W, S->H);

  sharky_i32 Cy = S->Y + S->H / 2;
  /* Strictly inset frosted pill by 4px (>= unselected FrostedCard Pad=3) so zero pixels escape StatusBounds */
  sharky_i32 PillPadV = 4;
  sharky_i32 PillH    = S->H - 2 * PillPadV;
  sharky_i32 PillY    = Cy - PillH / 2;
  sharky_i32 RingDiam = SharkyScaleI32 (60, L->ScaleNum, L->ScaleDen);
  if (RingDiam > PillH - 16) { RingDiam = PillH - 16; }
  if (RingDiam > S->H - 14)  { RingDiam = S->H - 14; }
  if (RingDiam < 18)         { RingDiam = 18; }

  /* Case 1: Active countdown (ProgressPermille > 0) with circular progress ring */
  if (ProgressPermille > 0u) {
    char DigitBuf[8];
    const char *Rest = StatusText;
    DigitBuf[0] = '\0';
    if (StatusText != NULL && StatusText[0] >= '0' && StatusText[0] <= '9') {
      sharky_u32 k = 0u;
      while (StatusText[k] >= '0' && StatusText[k] <= '9' && k < 3u) {
        DigitBuf[k] = StatusText[k];
        k++;
      }
      DigitBuf[k] = '\0';
      Rest = StatusText + k;
      while (*Rest == ' ') { Rest++; }
    } else {
      sharky_u32 EstSec = (ProgressPermille + 199u) / 200u;
      if (EstSec < 1u) { EstSec = 1u; }
      if (EstSec > 9u) { EstSec = 9u; }
      DigitBuf[0] = (char)('0' + EstSec);
      DigitBuf[1] = '\0';
    }

    if (Rest == NULL || Rest[0] == '\0') {
      SharkyDrawCountdownRing (Fb, S->X + S->W / 2, Cy, RingDiam, ProgressPermille, DigitBuf, L->ScaleNum, L->ScaleDen);
      return;
    }

    /* Split Rest at optional '|' separator into LeftPart (bright) and RightPart (muted) */
    char LeftPart[SHARKY_MENU_TEXT_MAX];
    char RightPart[SHARKY_MENU_TEXT_MAX];
    LeftPart[0] = '\0';
    RightPart[0] = '\0';
    sharky_u32 BarPos = 0u;
    while (Rest[BarPos] != '\0' && Rest[BarPos] != '|') { BarPos++; }
    if (Rest[BarPos] == '|') {
      sharky_u32 LEnd = BarPos;
      while (LEnd > 0u && Rest[LEnd - 1u] == ' ') { LEnd--; }
      if (LEnd >= sizeof (LeftPart)) { LEnd = sizeof (LeftPart) - 1u; }
      for (sharky_u32 k = 0u; k < LEnd; k++) { LeftPart[k] = Rest[k]; }
      LeftPart[LEnd] = '\0';
      const char *Rp = Rest + BarPos + 1u;
      while (*Rp == ' ') { Rp++; }
      SharkyCopyUtf8 (RightPart, sizeof (RightPart), Rp);
    } else {
      SharkyCopyUtf8 (LeftPart, sizeof (LeftPart), Rest);
    }

    sharky_u32 TxtNum  = (L->ScaleNum * 96u) / 100u;
    sharky_i32 RingGap = SharkyScaleI32 (22, L->ScaleNum, L->ScaleDen);
    sharky_i32 SepPad  = SharkyScaleI32 (26, L->ScaleNum, L->ScaleDen);
    sharky_i32 SepW    = SharkyScaleI32 (2,  L->ScaleNum, L->ScaleDen);
    if (SepW < 1) { SepW = 1; }
    sharky_i32 SepH    = SharkyScaleI32 (28, L->ScaleNum, L->ScaleDen);

    sharky_i32 LeftW  = SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, LeftPart, TxtNum, L->ScaleDen);
    sharky_i32 RightW = (RightPart[0] != '\0') ? SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, RightPart, TxtNum, L->ScaleDen) : 0;
    sharky_i32 TotalW = RingDiam + RingGap + LeftW + ((RightW > 0) ? (SepPad * 2 + SepW + RightW) : 0);

    sharky_i32 PadL = SharkyScaleI32 (26, L->ScaleNum, L->ScaleDen);
    sharky_i32 PadR = SharkyScaleI32 (40, L->ScaleNum, L->ScaleDen);
    sharky_i32 PillW = TotalW + PadL + PadR;
    if (PillW > S->W - 8) { PillW = S->W - 8; }
    sharky_i32 PillX = S->X + (S->W - PillW) / 2;
    if (PillH >= 18 && PillW > 24) {
      SharkyDrawFrostedCard (
        Fb, PillX, PillY, PillW, PillH,
        PillH << 7, L->BorderWidth256, 3, 0u,
        0x2A2C30u, 0x1E2024u, 158u, 174u,
        0x868A92u, 146u
        );
    }

    sharky_i32 CurX = PillX + PadL;
    if (CurX + TotalW > PillX + PillW - 6) {
      CurX = S->X + (S->W - TotalW) / 2;
      if (CurX < PillX + 6) { CurX = PillX + 6; }
    }
    SharkyDrawCountdownRing (Fb, CurX + RingDiam / 2, Cy, RingDiam, ProgressPermille, DigitBuf, L->ScaleNum, L->ScaleDen);
    CurX += RingDiam + RingGap;

    sharky_i32 RightLim = PillX + PillW - 10;
    if (RightLim > S->X + S->W) { RightLim = S->X + S->W; }
    sharky_u32 PrimaryCol = (StatusColorHex != 0u) ? StatusColorHex : SHARKY_COL_STATUS_TX;
    CurX += SharkyDrawUtf8Text (Fb, &gSharkyFontSm, LeftPart, CurX, Cy, RightLim - CurX, 0u, TxtNum, L->ScaleDen, PrimaryCol);
    if (RightPart[0] != '\0' && CurX + SepPad + SepW < RightLim) {
      CurX += SepPad;
      SharkyFillRectAlpha (Fb, CurX, Cy - SepH / 2, SepW, SepH, 0xFFFFFFu, 72u);
      CurX += SepW + SepPad;
      (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, RightPart, CurX, Cy, RightLim - CurX, 0u, TxtNum, L->ScaleDen, SHARKY_COL_STATUS_MUTED);
    }
    return;
  }

  /* Case 2: Countdown paused or toast notification inside matching frosted pill */
  if (StatusText != NULL && StatusText[0] != '\0') {
    sharky_u32 TxtNum = (L->ScaleNum * 96u) / 100u;
    sharky_i32 TxtW   = SharkyMeasureUtf8ScaledPx (&gSharkyFontSm, StatusText, TxtNum, L->ScaleDen);
    sharky_i32 PadX   = SharkyScaleI32 (44, L->ScaleNum, L->ScaleDen);
    sharky_i32 PillW  = TxtW + 2 * PadX;
    if (PillW > S->W - 8) { PillW = S->W - 8; }
    sharky_i32 PillX  = S->X + (S->W - PillW) / 2;
    if (PillH >= 18 && PillW > 24) {
      SharkyDrawFrostedCard (
        Fb, PillX, PillY, PillW, PillH,
        PillH << 7, L->BorderWidth256, 3, 0u,
        0x2A2C30u, 0x1E2024u, 158u, 174u,
        0x868A92u, 146u
        );
    }
    sharky_u32 Col = (StatusColorHex != 0u) ? StatusColorHex : SHARKY_COL_STATUS_TX;
    (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, StatusText, PillX + 8, Cy, PillW - 16, 1u,
                              TxtNum, L->ScaleDen, Col);
  }
}

static inline void
SharkyDrawStatusStrip (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  const char               *StatusText,
  sharky_u32                StatusColorHex
  )
{
  SharkyDrawStatusStripEx (Fb, L, 0u, StatusText, StatusColorHex);
}

/* ---------- Public Render & Dirty-Rect API ---------- */

static inline void
SharkyMenuClearFramebuffer (const SHARKY_FB *Fb)
{
  if (Fb == NULL || Fb->Pixels == NULL || Fb->Height == 0u || Fb->Stride == 0u) {
    return;
  }
  sharky_usize TotalPixels = (sharky_usize)Fb->Height * (sharky_usize)Fb->Stride;
  for (sharky_usize i = 0u; i < TotalPixels; i++) {
    Fb->Pixels[i] = 0x00000000u;
  }
}

/* Redraw interactive frosted-glass OS cards + segmented utility capsule + countdown/status strip.
 * Restores exact starry wallpaper under CardsBounds first so glow halos clear cleanly with zero ghosting! */
static inline void
SharkyMenuRenderInteractive (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Selected,
  sharky_u32                DefaultIndex,
  sharky_u32                ProgressPermille,
  const char               *StatusText,
  sharky_u32                StatusColorHex,
  SHARKY_RECT              *OutDirtyRect
  )
{
  if (OutDirtyRect != NULL) {
    OutDirtyRect->X = 0; OutDirtyRect->Y = 0; OutDirtyRect->W = 0; OutDirtyRect->H = 0;
  }
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) { return; }
  sharky_u32 Count = L->ItemCount;
  if (Count == 0u || Count > SHARKY_MENU_MAX_ITEMS) { Count = SHARKY_MENU_ITEM_COUNT; }
  if (Selected >= Count) { Selected = 0u; }

  /* 1. Restore sharp starry wallpaper under all cards + glow halos + utility capsule */
  SharkyFillBgRect (Fb, L->CardsBounds.X, L->CardsBounds.Y, L->CardsBounds.W, L->CardsBounds.H);

  /* 2. Draw primary frosted-glass OS cards */
  for (sharky_u32 i = 0u; i < Count; i++) {
    if (L->Spec.Items[i].Role != SharkyRolePrimary) { continue; }
    sharky_u32 IsSel = (i == Selected) ? 1u : 0u;
    sharky_u32 IsDef = (i == DefaultIndex) ? 1u : 0u;
    SharkyDrawPrimaryCard (Fb, L, i, IsSel, IsDef);
  }

  /* 3. Draw unified segmented glass utility capsule */
  SharkyDrawUtilityCapsule (Fb, L, Selected);

  /* 4. Draw circular countdown progress ring + inline status strip */
  sharky_u32 EffProg = (L->Spec.Items[Selected].Role == SharkyRolePrimary) ? ProgressPermille : 0u;
  SharkyDrawStatusStripEx (Fb, L, EffProg, StatusText, StatusColorHex);

  if (OutDirtyRect != NULL) {
    *OutDirtyRect = L->CardsBounds;
    SharkyRectUnion (OutDirtyRect, &L->StatusBounds);
  }
}

/* Zero-flicker 10Hz circular countdown ring + inline status update. */
static inline void
SharkyMenuUpdateCountdown (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                ProgressPermille,
  const char               *StatusText,
  sharky_u32                StatusColorHex,
  SHARKY_RECT              *OutDirtyRect
  )
{
  if (OutDirtyRect != NULL) {
    OutDirtyRect->X = 0; OutDirtyRect->Y = 0; OutDirtyRect->W = 0; OutDirtyRect->H = 0;
  }
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) { return; }
  SharkyDrawStatusStripEx (Fb, L, ProgressPermille, StatusText, StatusColorHex);
  if (OutDirtyRect != NULL) {
    *OutDirtyRect = L->StatusBounds;
  }
}

/* Legacy 10Hz countdown updater wrapper (maps cleanly to StatusBounds circular ring!). */
static inline void
SharkyMenuUpdateHairline (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Selected,
  sharky_u32                ProgressPermille,
  SHARKY_RECT              *OutDirtyRect
  )
{
  if (OutDirtyRect != NULL) {
    OutDirtyRect->X = 0; OutDirtyRect->Y = 0; OutDirtyRect->W = 0; OutDirtyRect->H = 0;
  }
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) { return; }
  sharky_u32 Count = L->ItemCount;
  if (Count == 0u || Count > SHARKY_MENU_MAX_ITEMS) { return; }
  if (Selected >= Count) { Selected = 0u; }
  if (L->Spec.Items[Selected].Role == SharkyRoleUtility) { return; }
  SharkyMenuUpdateCountdown (Fb, L, ProgressPermille, NULL, SHARKY_COL_STATUS_TX, OutDirtyRect);
}

/* Full-screen render of the starry-night frosted-glass 幻梦OuO boot menu. */
static inline void
SharkyMenuRenderRich (
  const SHARKY_FB        *Fb,
  const SHARKY_MENU_SPEC *Spec,
  sharky_u32              Selected,
  sharky_u32              DefaultIndex,
  sharky_u32              ProgressPermille,
  const char             *StatusText,
  sharky_u32              StatusColorHex,
  SHARKY_MENU_LAYOUT     *OutLayout
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Fb->Width == 0u || Fb->Height == 0u || Fb->Stride < Fb->Width) {
    return;
  }
  SHARKY_MENU_LAYOUT Local;
  SHARKY_MENU_LAYOUT *L = (OutLayout != NULL) ? OutLayout : &Local;
  SharkyComputeLayoutRich (Fb->Width, Fb->Height, Spec, L);

  /* 1. Render full-screen starry-night alpine mountain lake wallpaper */
  SharkyFillBgRect (Fb, 0, 0, (sharky_i32)Fb->Width, (sharky_i32)Fb->Height);

  /* 2. Top Header Bar: top-left Avatar + "幻梦OuO", top-right Clock + divider + minimalist icons */
  {
    sharky_i32 TopCy = L->AvatarRect.Y + L->AvatarRect.H / 2;
    SharkyDrawBrandAvatar (Fb, L->AvatarRect.X, L->AvatarRect.Y, L->AvatarRect.W, L->ScaleNum, L->ScaleDen);
    if (L->Spec.BrandName[0] != '\0') {
      sharky_i32 BrandX = L->AvatarRect.X + L->AvatarRect.W + SharkyScaleI32 (26, L->ScaleNum, L->ScaleDen);
      (void)SharkyDrawUtf8Text (Fb, &gSharkyFontLg, L->Spec.BrandName, BrandX, TopCy,
                                SharkyScaleI32 (640, L->ScaleNum, L->ScaleDen), 0u,
                                (L->ScaleNum * 54u) / 100u, L->ScaleDen, 0xF5F6F8u);
    }

    sharky_i32 RightEdge = L->TopBarRect.X + L->TopBarRect.W;
    sharky_i32 IconSz    = SharkyScaleI32 (38, L->ScaleNum, L->ScaleDen);
    sharky_i32 GearCx    = RightEdge - IconSz / 2;
    sharky_i32 ScanCx    = GearCx - SharkyScaleI32 (80, L->ScaleNum, L->ScaleDen);
    SharkyDrawTopBarIcons (Fb, GearCx, ScanCx, TopCy, IconSz);

    if (L->Spec.ClockText[0] != '\0') {
      sharky_i32 DivH = SharkyScaleI32 (36, L->ScaleNum, L->ScaleDen);
      sharky_i32 DivW = SharkyScaleI32 (2,  L->ScaleNum, L->ScaleDen);
      if (DivW < 1) { DivW = 1; }
      sharky_i32 DivX = ScanCx - IconSz / 2 - SharkyScaleI32 (44, L->ScaleNum, L->ScaleDen);
      SharkyFillRectAlpha (Fb, DivX, TopCy - DivH / 2, DivW, DivH, 0xFFFFFFu, 72u);

      sharky_u32 ClkNum = (L->ScaleNum * 52u) / 100u;
      sharky_i32 ClkW   = SharkyMeasureUtf8ScaledPx (&gSharkyFontLg, L->Spec.ClockText, ClkNum, L->ScaleDen);
      sharky_i32 ClkX   = DivX - SharkyScaleI32 (42, L->ScaleNum, L->ScaleDen) - ClkW;
      (void)SharkyDrawUtf8Text (Fb, &gSharkyFontLg, L->Spec.ClockText, ClkX, TopCy, ClkW + 16, 0u,
                                ClkNum, L->ScaleDen, 0xF2F4F7u);
    }
  }

  /* 3. Center Title ("选择启动系统") flanked by 4-point sparkles + fading silver lines */
  {
    sharky_i32 TitleCy = L->TitleRect.Y + L->TitleRect.H / 2;
    sharky_i32 TitleW  = SharkyDrawUtf8Text (Fb, &gSharkyFontLg, L->Spec.Title, L->TitleRect.X,
                                             TitleCy, L->TitleRect.W, 1u,
                                             L->ScaleNum, L->ScaleDen, SHARKY_COL_TITLE);
    sharky_i32 TitleLeft  = L->TitleRect.X + (L->TitleRect.W - TitleW) / 2;
    sharky_i32 TitleRight = TitleLeft + TitleW;
    sharky_i32 SpGap = SharkyScaleI32 (52,  L->ScaleNum, L->ScaleDen);
    sharky_i32 SpRad = SharkyScaleI32 (16,  L->ScaleNum, L->ScaleDen);
    sharky_i32 LnGap = SharkyScaleI32 (24,  L->ScaleNum, L->ScaleDen);
    sharky_i32 LnLen = SharkyScaleI32 (164, L->ScaleNum, L->ScaleDen);
    sharky_i32 LnThk = SharkyScaleI32 (2,   L->ScaleNum, L->ScaleDen);
    if (LnThk < 1) { LnThk = 1; }

    sharky_i32 SpL = TitleLeft  - SpGap;
    sharky_i32 SpR = TitleRight + SpGap;
    if (SpL - SpRad - LnGap - LnLen > 24 && SpR + SpRad + LnGap + LnLen < (sharky_i32)Fb->Width - 24) {
      SharkyDrawSparkle4 (Fb, SpL, TitleCy, SpRad, 0xEAECEFu);
      SharkyDrawSparkle4 (Fb, SpR, TitleCy, SpRad, 0xEAECEFu);
      SharkyDrawTaperedLine (Fb, SpL - SpRad - LnGap - LnLen, TitleCy - LnThk / 2, LnLen, LnThk, 0u, 0xB4B8C0u, 145u);
      SharkyDrawTaperedLine (Fb, SpR + SpRad + LnGap,         TitleCy - LnThk / 2, LnLen, LnThk, 1u, 0xB4B8C0u, 145u);
    }
  }

  /* 4. Floating Live Hardware Telemetry Subtitle (clean text, no pill) */
  if (L->Spec.HwInfo[0] != '\0') {
    (void)SharkyDrawUtf8Text (Fb, &gSharkyFontSm, L->Spec.HwInfo, L->HwPillRect.X,
                              L->HwPillRect.Y + L->HwPillRect.H / 2, L->HwPillRect.W, 1u,
                              L->ScaleNum, L->ScaleDen, SHARKY_COL_HW_TX);
  }

  /* 5. Interactive Frosted-Glass OS Cards, Unified Utility Capsule, and Circular Countdown Ring */
  SharkyMenuRenderInteractive (Fb, L, Selected, DefaultIndex, ProgressPermille, StatusText, StatusColorHex, NULL);

  /* 6. Bottom Outlined Keycap Legend Bar */
  SharkyDrawKeycapLegend (Fb, L);
}

/* ---------- Backward-Compatible Legacy Wrappers ---------- */

static inline SHARKY_ICON_KIND
SharkyInferIconFromLabel (const char *Lbl)
{
  if (Lbl == NULL) { return SharkyIconGeneric; }
  char C0 = Lbl[0];
  if (C0 >= 'A' && C0 <= 'Z') { C0 = (char)(C0 + 32); }
  if (C0 == 'w') { return SharkyIconWindows; }
  if (C0 == 'h' || C0 == 'a') { return SharkyIconHyperOs; }
  if (C0 == 'f') { return SharkyIconFastboot; }
  if (C0 == 'p' || C0 == 's') { return SharkyIconPower; }
  return SharkyIconLinux;
}

static inline void
SharkyMenuRenderCards (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Selected,
  sharky_u32                ProgressPermille
  )
{
  SharkyMenuRenderInteractive (Fb, L, Selected, 0xFFFFFFFFu, ProgressPermille, NULL, 0u, NULL);
}

static inline void
SharkyMenuRenderDynamic (
  const SHARKY_FB    *Fb,
  sharky_u32          ItemCount,
  const char *const  *Labels,
  sharky_u32          Selected,
  sharky_u32          ProgressPermille,
  SHARKY_MENU_LAYOUT *OutLayout
  )
{
  SHARKY_MENU_SPEC Spec;
  SharkyInitMenuSpec (&Spec, 1u);
  if (ItemCount == 0u) { ItemCount = 1u; }
  if (ItemCount > SHARKY_MENU_MAX_ITEMS) { ItemCount = SHARKY_MENU_MAX_ITEMS; }
  Spec.ItemCount = ItemCount;
  for (sharky_u32 i = 0u; i < ItemCount; i++) {
    const char *Lbl = (Labels != NULL && Labels[i] != NULL) ? Labels[i] : "";
    SharkyCopyUtf8 (Spec.Items[i].Label, sizeof (Spec.Items[i].Label), Lbl);
    Spec.Items[i].Icon = SharkyInferIconFromLabel (Lbl);
    Spec.Items[i].Role = SharkyRolePrimary;
    Spec.Items[i].Shortcut = (i < 6u) ? (sharky_u8)('1' + i) : 0u;
  }
  SharkyMenuRenderRich (Fb, &Spec, Selected, 0xFFFFFFFFu, ProgressPermille, NULL, 0u, OutLayout);
}

static inline void
SharkyMenuRenderFull (
  const SHARKY_FB    *Fb,
  sharky_u32          Selected,
  sharky_u32          ProgressPermille,
  SHARKY_MENU_LAYOUT *OutLayout
  )
{
  static const char *const DefaultLabels[2] = { "Windows 11", "HyperOS" };
  SharkyMenuRenderDynamic (Fb, 2u, DefaultLabels, Selected, ProgressPermille, OutLayout);
}

#endif /* SHARKY_BOOT_MENU_H */
