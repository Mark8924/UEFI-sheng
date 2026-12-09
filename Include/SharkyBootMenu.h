// SPDX-License-Identifier: MIT
// SharkyBootMenu.h — Portable, zero-float, zero-heap full-screen 32-bit GOP
// framebuffer renderer for WinSheng (Xiaomi Pad 6S Pro / SM8550, 3048x2032 native).
//
// Features:
//   - Solid matte dark obsidian aesthetic (#0B0D12), ZERO gradients anywhere.
//   - Analytical Q24.8 fixed-point Signed Distance Field (SDF) rounded cards
//     with razor-crisp subpixel anti-aliased borders and left accent pill.
//   - Retina 8-bit anti-aliased Inter Display typography (SharkyBootMenuFont.h):
//       * Pre-kerned Inter SemiBold title ("Sharky Boot Menu")
//       * Full printable ASCII (0x20..0x7E) Inter Medium atlas + 654 FreeType
//         kerning pairs for rendering ANY dynamically discovered OS label with
//         exact optical cap-height centering and automatic "..." truncation.
//   - Exact 1:1 native fast path at 3048x2032 / 2032x3048 and 2D bilinear
//     scaling for any arbitrary resolution / aspect ratio.
//   - Supports 1..6 dynamic OS cards plus optional 3px bottom accent hairline
//     during the auto-boot countdown (vanishing immediately on keypress).
//   - Full-screen pure-black framebuffer clear (0x00000000) across entire Stride*Height.
#ifndef SHARKY_BOOT_MENU_H
#define SHARKY_BOOT_MENU_H

#include "SharkyBootMenuFont.h"

#define SHARKY_MENU_ITEM_COUNT  2u  /* Legacy default count */
#define SHARKY_MENU_MAX_ITEMS   6u  /* Dynamic multi-OS capacity (1..6 cards) */
#define SHARKY_MENU_LABEL_MAX   48u /* Null-terminated ASCII display label buffer */
#define SHARKY_MENU_REF_HEIGHT  2032u

/* Exact solid matte dark palette (0x00RRGGBB) — ZERO gradients */
#define SHARKY_COL_CANVAS       0x0B0D12u
#define SHARKY_COL_TITLE        0xF4F7FBu
#define SHARKY_COL_CARD_SEL_BG  0x1A202Cu
#define SHARKY_COL_CARD_SEL_BD  0x4D8DFFu
#define SHARKY_COL_CARD_SEL_TX  0xF4F7FBu
#define SHARKY_COL_CARD_UNS_BG  0x12151Cu
#define SHARKY_COL_CARD_UNS_BD  0x232936u
#define SHARKY_COL_CARD_UNS_TX  0x8A94A6u
#define SHARKY_COL_ACCENT       0x4D8DFFu

typedef enum {
  SharkyPixelBgrx = 0, /* EFI PixelBlueGreenRedReserved8BitPerColor: LE 0x00RRGGBB */
  SharkyPixelRgbx = 1  /* EFI PixelRedGreenBlueReserved8BitPerColor: LE 0x00BBGGRR */
} SHARKY_PIXEL_FORMAT;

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
  sharky_u32  ScaleNum;
  sharky_u32  ScaleDen;
  sharky_u32  ItemCount;
  char        Labels[SHARKY_MENU_MAX_ITEMS][SHARKY_MENU_LABEL_MAX];
  SHARKY_RECT TitleRect;
  SHARKY_RECT CardRect[SHARKY_MENU_MAX_ITEMS];
  SHARKY_RECT CardsBounds;
  sharky_i32  CardRadius256;
  sharky_i32  BorderWidth256;
  sharky_i32  PillInsetX;
  sharky_i32  PillWidth;
  sharky_i32  PillHeight;
  sharky_i32  TextInsetX;
  sharky_i32  TextRightPad;
  sharky_i32  HairlineHeight;
} SHARKY_MENU_LAYOUT;

static inline void
SharkyCopyLabel (char *Dst, sharky_u32 DstCap, const char *Src)
{
  if (Dst == NULL || DstCap == 0u) {
    return;
  }
  sharky_u32 i = 0u;
  if (Src != NULL) {
    while (Src[i] != '\0' && i + 1u < DstCap) {
      sharky_u8 Ch = (sharky_u8)Src[i];
      Dst[i] = (Ch >= SHARKY_FONT_ASCII_FIRST && Ch <= SHARKY_FONT_ASCII_LAST) ? (char)Ch : ' ';
      i++;
    }
  }
  Dst[i] = '\0';
}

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

/* Exact integer floor square root for 64-bit unsigned values (zero float deps). */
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
  /* Smooth 1-pixel anti-aliasing ramp over [-128, +128] in Q24.8 subpixel units. */
  sharky_i64 Cov = 128 - Dist256;
  if (Cov <= 0) {
    return 0;
  }
  if (Cov >= 256) {
    return 255;
  }
  return (sharky_i32)((Cov * 255 + 128) >> 8);
}

/* Exact analytical rounded-rectangle signed distance at pixel center (Px, Py),
 * returned in Q24.8 units (256 = 1.0 pixel; negative inside, positive outside). */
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

  sharky_i64 Qx = Dx - (Hx256 - R256);
  sharky_i64 Qy = Dy - (Hy256 - R256);
  if (Qx > 0 && Qy > 0) {
    sharky_u64 Sq = (sharky_u64)Qx * (sharky_u64)Qx + (sharky_u64)Qy * (sharky_u64)Qy;
    return (sharky_i64)SharkyISqrt64 (Sq) - R256;
  }
  return ((Qx > Qy) ? Qx : Qy) - R256;
}

static inline void
SharkyComputeLayoutDynamic (
  sharky_u32        Width,
  sharky_u32        Height,
  sharky_u32        ItemCount,
  const char *const *Labels,
  SHARKY_MENU_LAYOUT *Out
  )
{
  if (ItemCount == 0u) {
    ItemCount = 1u;
  }
  if (ItemCount > SHARKY_MENU_MAX_ITEMS) {
    ItemCount = SHARKY_MENU_MAX_ITEMS;
  }
  Out->ItemCount = ItemCount;
  for (sharky_u32 i = 0u; i < SHARKY_MENU_MAX_ITEMS; i++) {
    if (Labels != NULL && i < ItemCount && Labels[i] != NULL && Labels[i][0] != '\0') {
      SharkyCopyLabel (Out->Labels[i], SHARKY_MENU_LABEL_MAX, Labels[i]);
    } else {
      Out->Labels[i][0] = '\0';
    }
    Out->CardRect[i].X = 0;
    Out->CardRect[i].Y = 0;
    Out->CardRect[i].W = 0;
    Out->CardRect[i].H = 0;
  }

  sharky_u32 MinDim = (Width < Height) ? Width : Height;
  sharky_u32 ScaleNum = MinDim;
  sharky_u32 ScaleDen = SHARKY_MENU_REF_HEIGHT;

  sharky_u32 RefCardW = 860u;
  sharky_u32 RefMaxW  = ((sharky_u32)gSharkyGlyphTitle.Width > RefCardW)
                          ? (sharky_u32)gSharkyGlyphTitle.Width
                          : RefCardW;

  /* Guarantee title and cards always fit with generous horizontal margins. */
  if (Width > 0u && RefMaxW > 0u) {
    sharky_u64 MaxScaleNum = ((sharky_u64)Width * 84u * ScaleDen) / (100u * (sharky_u64)RefMaxW);
    if (MaxScaleNum < (sharky_u64)ScaleNum) {
      ScaleNum = (sharky_u32)MaxScaleNum;
    }
  }
  /* Guarantee vertical fit across 1..6 stacked cards on any aspect ratio. */
  sharky_u32 RefTitleGap = (ItemCount >= 5u) ? 60u : ((ItemCount >= 4u) ? 76u : 96u);
  sharky_u32 RefCardH    = (ItemCount >= 5u) ? 114u : ((ItemCount >= 4u) ? 128u : 138u);
  sharky_u32 RefCardGap  = (ItemCount >= 5u) ? 20u : ((ItemCount >= 4u) ? 24u : 28u);
  sharky_u32 RefTotalH   = (sharky_u32)gSharkyGlyphTitle.Height + RefTitleGap
                         + ItemCount * RefCardH + (ItemCount - 1u) * RefCardGap;
  if (Height > 0u && RefTotalH > 0u) {
    sharky_u64 MaxScaleV = ((sharky_u64)Height * 82u * ScaleDen) / (100u * (sharky_u64)RefTotalH);
    if (MaxScaleV < (sharky_u64)ScaleNum) {
      ScaleNum = (sharky_u32)MaxScaleV;
    }
  }
  if (ScaleNum < 256u) {
    ScaleNum = 256u;
  }

  Out->ScaleNum = ScaleNum;
  Out->ScaleDen = ScaleDen;

  sharky_i32 TitleW   = SharkyScaleI32 ((sharky_i32)gSharkyGlyphTitle.Width,  ScaleNum, ScaleDen);
  sharky_i32 TitleH   = SharkyScaleI32 ((sharky_i32)gSharkyGlyphTitle.Height, ScaleNum, ScaleDen);
  sharky_i32 TitleGap = SharkyScaleI32 ((sharky_i32)RefTitleGap, ScaleNum, ScaleDen);
  sharky_i32 CardW    = SharkyScaleI32 ((sharky_i32)RefCardW, ScaleNum, ScaleDen);
  sharky_i32 CardH    = SharkyScaleI32 ((sharky_i32)RefCardH, ScaleNum, ScaleDen);
  sharky_i32 CardGap  = SharkyScaleI32 ((sharky_i32)RefCardGap, ScaleNum, ScaleDen);

  if (TitleW < 1)  { TitleW = 1; }
  if (TitleH < 1)  { TitleH = 1; }
  if (CardW < 64)  { CardW = 64; }
  if (CardH < 24)  { CardH = 24; }
  if (CardGap < 4) { CardGap = 4; }

  sharky_i32 CardsH = (sharky_i32)ItemCount * CardH + (sharky_i32)(ItemCount - 1u) * CardGap;
  sharky_i32 TotalH = TitleH + TitleGap + CardsH;
  /* Subtle upward optical centering (~1.2% of reference height) so visual weight sits calmly centered. */
  sharky_i32 OpticalNudge = SharkyScaleI32 (24, ScaleNum, ScaleDen);
  sharky_i32 TopY = ((sharky_i32)Height - TotalH) / 2 - OpticalNudge;
  if (TopY < 16) {
    TopY = ((sharky_i32)Height - TotalH) / 2;
    if (TopY < 0) { TopY = 0; }
  }

  Out->TitleRect.X = ((sharky_i32)Width - TitleW) / 2;
  Out->TitleRect.Y = TopY;
  Out->TitleRect.W = TitleW;
  Out->TitleRect.H = TitleH;

  sharky_i32 CardX  = ((sharky_i32)Width - CardW) / 2;
  sharky_i32 Card0Y = TopY + TitleH + TitleGap;

  for (sharky_u32 i = 0u; i < ItemCount; i++) {
    Out->CardRect[i].X = CardX;
    Out->CardRect[i].Y = Card0Y + (sharky_i32)i * (CardH + CardGap);
    Out->CardRect[i].W = CardW;
    Out->CardRect[i].H = CardH;
  }

  Out->CardsBounds.X = CardX - 4;
  Out->CardsBounds.Y = Card0Y - 4;
  Out->CardsBounds.W = CardW + 8;
  Out->CardsBounds.H = CardsH + 8;

  Out->CardRadius256  = SharkyScaleI32 (22 * 256, ScaleNum, ScaleDen);
  Out->BorderWidth256 = SharkyScaleI32 (2 * 256,  ScaleNum, ScaleDen);
  if (Out->BorderWidth256 < 320) {
    Out->BorderWidth256 = 320; /* Minimum 1.25px crisp border on low-res screens */
  }
  Out->PillInsetX = SharkyScaleI32 (30, ScaleNum, ScaleDen);
  Out->PillWidth  = SharkyScaleI32 (7,  ScaleNum, ScaleDen);
  Out->PillHeight = SharkyScaleI32 ((ItemCount >= 5u) ? 48 : 56, ScaleNum, ScaleDen);
  if (Out->PillWidth < 3)   { Out->PillWidth = 3; }
  if (Out->PillHeight < 12) { Out->PillHeight = 12; }

  Out->TextInsetX     = SharkyScaleI32 (72, ScaleNum, ScaleDen);
  Out->TextRightPad   = SharkyScaleI32 (44, ScaleNum, ScaleDen);
  Out->HairlineHeight = SharkyScaleI32 (3,  ScaleNum, ScaleDen);
  if (Out->HairlineHeight < 2) { Out->HairlineHeight = 2; }
}

static inline void
SharkyComputeLayout (sharky_u32 Width, sharky_u32 Height, SHARKY_MENU_LAYOUT *Out)
{
  static const char *const DefaultLabels[2] = { "Windows", "HyperOS" };
  SharkyComputeLayoutDynamic (Width, Height, 2u, DefaultLabels, Out);
}

/* Fill a clipped rectangle with a solid color. */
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
  if (X0 >= X1 || Y0 >= Y1) {
    return;
  }
  sharky_u32 Px = SharkyPackHex (Fb->Format, RgbHex);
  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    for (sharky_i32 P = X0; P < X1; P++) {
      Row[P] = Px;
    }
  }
}

/* Decode a single scanline of a PackBits RLE stream into OutRow[0..Width-1]. */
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
      if (Pos >= DataSize) {
        break;
      }
      sharky_u8 Val = Data[Pos++];
      if (X + Cnt > Width) {
        Cnt = Width - X;
      }
      for (sharky_u32 k = 0u; k < Cnt; k++) {
        OutRow[X++] = Val;
      }
    } else {
      sharky_u32 Cnt = (sharky_u32)Ctrl + 1u;
      if (Pos + Cnt > DataSize) {
        Cnt = DataSize - Pos;
      }
      if (X + Cnt > Width) {
        Cnt = Width - X;
      }
      for (sharky_u32 k = 0u; k < Cnt; k++) {
        OutRow[X++] = Data[Pos++];
      }
    }
  }
}

static inline void
SharkyDecodeRleRow (const SHARKY_GLYPH_RUN *Glyph, sharky_u32 RowIdx, sharky_u8 *OutRow)
{
  if (RowIdx >= Glyph->Height) {
    for (sharky_u32 i = 0u; i < Glyph->Width; i++) { OutRow[i] = 0u; }
    return;
  }
  SharkyDecodeRleStream (Glyph->Data, Glyph->DataSize, Glyph->RowOffsets[RowIdx], Glyph->Width, OutRow);
}

/* Composite an anti-aliased glyph run onto the framebuffer (used for pre-kerned title). */
static inline void
SharkyDrawGlyphRun (
  const SHARKY_FB        *Fb,
  const SHARKY_GLYPH_RUN *Glyph,
  sharky_i32              DstX,
  sharky_i32              DstY,
  sharky_u32              ScaleNum,
  sharky_u32              ScaleDen,
  sharky_u32              FgHex
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Glyph == NULL || Glyph->Width == 0u || Glyph->Height == 0u) {
    return;
  }
  if (Glyph->Width > SHARKY_FONT_MAX_RUN_WIDTH) {
    return;
  }

  /* Fast 1:1 native path (exact zero-blur rasterized Inter Display at 3048x2032 / 2032x3048) */
  if (ScaleNum == ScaleDen) {
    sharky_u8 RowBuf[SHARKY_FONT_MAX_RUN_WIDTH];
    sharky_i32 Sw = (sharky_i32)Glyph->Width;
    sharky_i32 Sh = (sharky_i32)Glyph->Height;
    sharky_i32 Y0 = (DstY < 0) ? -DstY : 0;
    sharky_i32 Y1 = Sh;
    if (DstY + Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height - DstY; }
    sharky_i32 X0 = (DstX < 0) ? -DstX : 0;
    sharky_i32 X1 = Sw;
    if (DstX + X1 > (sharky_i32)Fb->Width) { X1 = (sharky_i32)Fb->Width - DstX; }
    if (X0 >= X1 || Y0 >= Y1) {
      return;
    }

    for (sharky_i32 Sy = Y0; Sy < Y1; Sy++) {
      SharkyDecodeRleRow (Glyph, (sharky_u32)Sy, RowBuf);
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

  /* Scaled bilinear path for arbitrary resolutions (e.g. 1920x1080, 1280x720) */
  sharky_i32 DstW = SharkyScaleI32 ((sharky_i32)Glyph->Width,  ScaleNum, ScaleDen);
  sharky_i32 DstH = SharkyScaleI32 ((sharky_i32)Glyph->Height, ScaleNum, ScaleDen);
  if (DstW <= 0 || DstH <= 0) {
    return;
  }
  sharky_u8 Row0[SHARKY_FONT_MAX_RUN_WIDTH];
  sharky_u8 Row1[SHARKY_FONT_MAX_RUN_WIDTH];
  sharky_u32 Cached0 = 0xFFFFFFFFu;
  sharky_u32 Cached1 = 0xFFFFFFFFu;

  sharky_i32 Dy0 = (DstY < 0) ? -DstY : 0;
  sharky_i32 Dy1 = DstH;
  if (DstY + Dy1 > (sharky_i32)Fb->Height) { Dy1 = (sharky_i32)Fb->Height - DstY; }
  sharky_i32 Dx0 = (DstX < 0) ? -DstX : 0;
  sharky_i32 Dx1 = DstW;
  if (DstX + Dx1 > (sharky_i32)Fb->Width) { Dx1 = (sharky_i32)Fb->Width - DstX; }
  if (Dx0 >= Dx1 || Dy0 >= Dy1) {
    return;
  }

  sharky_u32 SrcW = Glyph->Width;
  sharky_u32 SrcH = Glyph->Height;
  for (sharky_i32 Dy = Dy0; Dy < Dy1; Dy++) {
    sharky_i64 Sy256 = ((((sharky_i64)Dy * 2 + 1) * (sharky_i64)SrcH * 128) / (sharky_i64)DstH) - 128;
    if (Sy256 < 0) { Sy256 = 0; }
    sharky_u32 Sy0 = (sharky_u32)(Sy256 >> 8);
    if (Sy0 >= SrcH) { Sy0 = SrcH - 1u; }
    sharky_u32 Sy1 = (Sy0 + 1u < SrcH) ? (Sy0 + 1u) : (SrcH - 1u);
    sharky_u32 Fy = (sharky_u32)(Sy256 & 0xFF);

    if (Cached0 != Sy0) {
      SharkyDecodeRleRow (Glyph, Sy0, Row0);
      Cached0 = Sy0;
    }
    if (Cached1 != Sy1) {
      if (Sy1 == Sy0) {
        for (sharky_u32 i = 0u; i < SrcW; i++) { Row1[i] = Row0[i]; }
      } else {
        SharkyDecodeRleRow (Glyph, Sy1, Row1);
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

/* Binary search Inter kerning pair table (Q8.8 pixels). */
static inline sharky_i32
SharkyLookupKern256 (sharky_u8 Left, sharky_u8 Right)
{
  if (SHARKY_FONT_KERN_COUNT == 0u) {
    return 0;
  }
  sharky_u16 Key = (sharky_u16)(((sharky_u16)Left << 8) | (sharky_u16)Right);
  sharky_u32 Lo = 0u;
  sharky_u32 Hi = SHARKY_FONT_KERN_COUNT;
  while (Lo < Hi) {
    sharky_u32 Mid = Lo + ((Hi - Lo) >> 1);
    sharky_u16 Val = gSharkyItemKerns[Mid].Pair;
    if (Val == Key) {
      return (sharky_i32)gSharkyItemKerns[Mid].Kern256;
    }
    if (Val < Key) {
      Lo = Mid + 1u;
    } else {
      Hi = Mid;
    }
  }
  return 0;
}

static inline const SHARKY_ASCII_GLYPH *
SharkyAsciiGlyph (sharky_u8 Ch)
{
  if (Ch < SHARKY_FONT_ASCII_FIRST || Ch > SHARKY_FONT_ASCII_LAST) {
    Ch = (sharky_u8)'?';
  }
  return &gSharkyItemGlyphs[Ch - SHARKY_FONT_ASCII_FIRST];
}

/* Composite one Inter ASCII glyph at (DstX, DstY) using exact 1:1 native or bilinear scaling. */
static inline void
SharkyDrawAsciiGlyph (
  const SHARKY_FB          *Fb,
  const SHARKY_ASCII_GLYPH *G,
  sharky_i32                DstX,
  sharky_i32                DstY,
  sharky_u32                ScaleNum,
  sharky_u32                ScaleDen,
  sharky_u32                FgHex
  )
{
  if (G == NULL || G->Width == 0u || G->Height == 0u || G->Width > SHARKY_FONT_MAX_GLYPH_W) {
    return;
  }
  const sharky_u8  *Data    = gSharkyItemRleData + G->DataOffset;
  const sharky_u32 *RowOffs = gSharkyItemRowOffsets + G->RowOffIdx;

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
    if (X0 >= X1 || Y0 >= Y1) {
      return;
    }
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
  if (DstW <= 0 || DstH <= 0) {
    return;
  }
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
  if (Dx0 >= Dx1 || Dy0 >= Dy1) {
    return;
  }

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

/* Measure unscaled Inter ASCII string advance width in Q8.8 fixed-point pixels. */
static inline sharky_i32
SharkyMeasureAscii256 (const char *Text, sharky_u32 Len)
{
  sharky_i32 Total256 = 0;
  sharky_u8 Prev = 0u;
  for (sharky_u32 i = 0u; i < Len && Text[i] != '\0'; i++) {
    sharky_u8 Ch = (sharky_u8)Text[i];
    if (Ch < SHARKY_FONT_ASCII_FIRST || Ch > SHARKY_FONT_ASCII_LAST) {
      Ch = (sharky_u8)'?';
    }
    if (Prev != 0u) {
      Total256 += SharkyLookupKern256 (Prev, Ch);
    }
    Total256 += (sharky_i32)SharkyAsciiGlyph (Ch)->Advance256;
    Prev = Ch;
  }
  return Total256;
}

/* Draw any dynamic ASCII string in Inter Medium, optically centered on CenterY,
 * with native FreeType kerning and automatic "..." ellipsis truncation if > MaxW. */
static inline void
SharkyDrawAsciiString (
  const SHARKY_FB *Fb,
  const char      *Text,
  sharky_i32       DstX,
  sharky_i32       CenterY,
  sharky_i32       MaxW,
  sharky_u32       ScaleNum,
  sharky_u32       ScaleDen,
  sharky_u32       FgHex
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || Text == NULL || Text[0] == '\0' || MaxW <= 0) {
    return;
  }

  /* Copy into bounded scratch buffer and apply "..." truncation if exceeding MaxW */
  char RenderBuf[SHARKY_MENU_LABEL_MAX + 4u];
  sharky_u32 Len = 0u;
  while (Text[Len] != '\0' && Len < SHARKY_MENU_LABEL_MAX - 1u) {
    RenderBuf[Len] = Text[Len];
    Len++;
  }
  RenderBuf[Len] = '\0';

  sharky_i32 MaxSrc256 = (ScaleNum > 0u)
                           ? (sharky_i32)(((sharky_i64)MaxW * (sharky_i64)ScaleDen * 256) / (sharky_i64)ScaleNum)
                           : (MaxW * 256);
  if (SharkyMeasureAscii256 (RenderBuf, Len) > MaxSrc256) {
    sharky_i32 Ellipsis256 = SharkyMeasureAscii256 ("...", 3u);
    sharky_u32 FitLen = Len;
    while (FitLen > 0u && SharkyMeasureAscii256 (RenderBuf, FitLen) + Ellipsis256 > MaxSrc256) {
      FitLen--;
    }
    /* Trim trailing space before ellipsis for clean visual rhythm */
    while (FitLen > 0u && RenderBuf[FitLen - 1u] == ' ') {
      FitLen--;
    }
    RenderBuf[FitLen + 0u] = '.';
    RenderBuf[FitLen + 1u] = '.';
    RenderBuf[FitLen + 2u] = '.';
    RenderBuf[FitLen + 3u] = '\0';
    Len = FitLen + 3u;
  }

  sharky_i32 Pen256 = 0;
  sharky_u8 Prev = 0u;
  for (sharky_u32 i = 0u; i < Len; i++) {
    sharky_u8 Ch = (sharky_u8)RenderBuf[i];
    if (Ch < SHARKY_FONT_ASCII_FIRST || Ch > SHARKY_FONT_ASCII_LAST) {
      Ch = (sharky_u8)'?';
    }
    if (Prev != 0u) {
      Pen256 += SharkyLookupKern256 (Prev, Ch);
    }
    const SHARKY_ASCII_GLYPH *G = SharkyAsciiGlyph (Ch);
    if (G->Width > 0u && G->Height > 0u) {
      sharky_i32 SrcX256 = Pen256 + ((sharky_i32)G->BearingX << 8);
      sharky_i32 Gx = DstX + ((SharkyScaleI32 (SrcX256, ScaleNum, ScaleDen) + 128) >> 8);
      sharky_i32 Gy = CenterY + SharkyScaleI32 ((sharky_i32)G->BearingY, ScaleNum, ScaleDen);
      SharkyDrawAsciiGlyph (Fb, G, Gx, Gy, ScaleNum, ScaleDen, FgHex);
    }
    Pen256 += (sharky_i32)G->Advance256;
    Prev = Ch;
  }
}

/* Draw one rounded matte card with analytical SDF border, optional left vertical
 * rounded accent pill (selected), optional 3px bottom countdown hairline, and dynamic label. */
static inline void
SharkyDrawCard (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Index,
  sharky_u32                IsSelected,
  sharky_u32                ProgressPermille
  )
{
  const SHARKY_RECT *R = &L->CardRect[Index];
  sharky_u32 BgHex = IsSelected ? SHARKY_COL_CARD_SEL_BG : SHARKY_COL_CARD_UNS_BG;
  sharky_u32 BdHex = IsSelected ? SHARKY_COL_CARD_SEL_BD : SHARKY_COL_CARD_UNS_BD;
  sharky_u32 TxHex = IsSelected ? SHARKY_COL_CARD_SEL_TX : SHARKY_COL_CARD_UNS_TX;
  sharky_u32 CanvasPx = SharkyPackHex (Fb->Format, SHARKY_COL_CANVAS);

  sharky_i64 Cx256 = ((sharky_i64)R->X * 2 + (sharky_i64)R->W) << 7;
  sharky_i64 Cy256 = ((sharky_i64)R->Y * 2 + (sharky_i64)R->H) << 7;
  sharky_i64 Hx256 = (sharky_i64)R->W << 7;
  sharky_i64 Hy256 = (sharky_i64)R->H << 7;
  sharky_i64 Rad256 = L->CardRadius256;
  sharky_i64 Bw256  = L->BorderWidth256;

  /* Optional left vertical accent pill SDF parameters (selected card only) */
  sharky_i64 PillCx256 = (((sharky_i64)(R->X + L->PillInsetX) * 2) + (sharky_i64)L->PillWidth) << 7;
  sharky_i64 PillCy256 = Cy256;
  sharky_i64 PillHx256 = (sharky_i64)L->PillWidth << 7;
  sharky_i64 PillHy256 = (sharky_i64)L->PillHeight << 7;
  sharky_i64 PillRad256 = PillHx256;

  /* Optional 3px bottom progress hairline tucked cleanly along bottom edge of selected card */
  if (ProgressPermille > 1000u) { ProgressPermille = 1000u; }
  sharky_i32 HairInsetX = L->PillInsetX;
  sharky_i32 HairMaxW   = R->W - 2 * HairInsetX;
  if (HairMaxW < 0) { HairMaxW = 0; }
  sharky_i32 HairW = (sharky_i32)(((sharky_i64)HairMaxW * (sharky_i64)ProgressPermille + 500) / 1000);
  sharky_u32 ShowHair = (IsSelected && ProgressPermille > 0u && HairW >= L->HairlineHeight) ? 1u : 0u;
  sharky_i32 HairGapBot = SharkyScaleI32 (8, L->ScaleNum, L->ScaleDen);
  if (HairGapBot < 4) { HairGapBot = 4; }
  sharky_i32 HairY1 = R->Y + R->H - HairGapBot;
  sharky_i32 HairY0 = HairY1 - L->HairlineHeight;
  sharky_i32 HairX0 = R->X + HairInsetX;
  sharky_i32 HairX1 = HairX0 + HairW;
  sharky_i64 HairCx256  = ((sharky_i64)HairX0 * 2 + (sharky_i64)HairW) << 7;
  sharky_i64 HairCy256  = ((sharky_i64)HairY0 * 2 + (sharky_i64)L->HairlineHeight) << 7;
  sharky_i64 HairHx256  = (sharky_i64)HairW << 7;
  sharky_i64 HairHy256  = (sharky_i64)L->HairlineHeight << 7;
  sharky_i64 HairRad256 = HairHy256;

  sharky_i32 Y0 = R->Y - 2;
  sharky_i32 Y1 = R->Y + R->H + 2;
  sharky_i32 X0 = R->X - 2;
  sharky_i32 X1 = R->X + R->W + 2;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (sharky_i32)Fb->Width)  { X1 = (sharky_i32)Fb->Width; }
  if (Y1 > (sharky_i32)Fb->Height) { Y1 = (sharky_i32)Fb->Height; }

  sharky_i32 RadPxCeil = (sharky_i32)((Rad256 + Bw256 + 511) >> 8);
  sharky_i32 FastY0 = R->Y + RadPxCeil;
  sharky_i32 FastY1 = R->Y + R->H - RadPxCeil;
  sharky_i32 FastX0 = R->X + RadPxCeil;
  sharky_i32 FastX1 = R->X + R->W - RadPxCeil;
  if (IsSelected) {
    sharky_i32 PillRight = R->X + L->PillInsetX + L->PillWidth + 2;
    if (FastX0 < PillRight) { FastX0 = PillRight; }
  }
  sharky_u32 BgPx = SharkyPackHex (Fb->Format, BgHex);

  for (sharky_i32 Py = Y0; Py < Y1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    sharky_u32 InFastY = (Py >= FastY0 && Py < FastY1 && (!ShowHair || Py < (HairY0 - 2))) ? 1u : 0u;

    for (sharky_i32 Px = X0; Px < X1; Px++) {
      if (InFastY && Px >= FastX0 && Px < FastX1) {
        Row[Px] = BgPx;
        continue;
      }

      sharky_i64 D = SharkyRoundedRectSdf256 (Px, Py, Cx256, Cy256, Hx256, Hy256, Rad256);
      sharky_i32 OuterCov = SharkyClampCov255 (D);
      if (OuterCov == 0) {
        Row[Px] = CanvasPx;
        continue;
      }

      sharky_u32 Col = SharkyBlendRgb (Fb->Format, CanvasPx, BdHex, (sharky_u32)OuterCov);
      sharky_i32 InnerCov = SharkyClampCov255 (D + Bw256);
      if (InnerCov > 0) {
        Col = SharkyBlendRgb (Fb->Format, Col, BgHex, (sharky_u32)InnerCov);

        if (ShowHair && Py >= (HairY0 - 2) && Py < (HairY1 + 2) && Px >= (HairX0 - 2) && Px < (HairX1 + 2)) {
          sharky_i64 Hd = SharkyRoundedRectSdf256 (Px, Py, HairCx256, HairCy256, HairHx256, HairHy256, HairRad256);
          sharky_i32 HairCov = SharkyClampCov255 (Hd);
          if (HairCov > 0) {
            sharky_u32 EffCov = ((sharky_u32)HairCov * (sharky_u32)InnerCov + 127u) / 255u;
            Col = SharkyBlendRgb (Fb->Format, Col, SHARKY_COL_ACCENT, EffCov);
          }
        }

        if (IsSelected) {
          sharky_i64 Pd = SharkyRoundedRectSdf256 (Px, Py, PillCx256, PillCy256, PillHx256, PillHy256, PillRad256);
          sharky_i32 PillCov = SharkyClampCov255 (Pd);
          if (PillCov > 0) {
            sharky_u32 EffCov = ((sharky_u32)PillCov * (sharky_u32)InnerCov + 127u) / 255u;
            Col = SharkyBlendRgb (Fb->Format, Col, SHARKY_COL_ACCENT, EffCov);
          }
        }
      }
      Row[Px] = Col;
    }
  }

  /* Draw dynamic Inter Medium label optically centered vertically on the card */
  sharky_i32 TextX    = R->X + L->TextInsetX;
  sharky_i32 CenterY  = R->Y + (R->H / 2);
  sharky_i32 MaxTextW = R->W - L->TextInsetX - L->TextRightPad;
  SharkyDrawAsciiString (Fb, L->Labels[Index], TextX, CenterY, MaxTextW, L->ScaleNum, L->ScaleDen, TxHex);
}

/* Redraw ONLY the 3px bottom countdown hairline band inside the selected card.
 * Never touches card text, borders, pills, or unselected cards — eliminates
 * 10Hz countdown flicker completely. Outputs the exact modified dirty rect. */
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
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) {
    return;
  }
  sharky_u32 Count = L->ItemCount;
  if (Count == 0u || Count > SHARKY_MENU_MAX_ITEMS) {
    Count = SHARKY_MENU_ITEM_COUNT;
  }
  if (Selected >= Count) {
    Selected = 0u;
  }

  const SHARKY_RECT *R = &L->CardRect[Selected];
  if (ProgressPermille > 1000u) { ProgressPermille = 1000u; }

  sharky_i32 HairInsetX = L->PillInsetX;
  sharky_i32 HairMaxW   = R->W - 2 * HairInsetX;
  if (HairMaxW <= 0) {
    return;
  }
  sharky_i32 HairW = (sharky_i32)(((sharky_i64)HairMaxW * (sharky_i64)ProgressPermille + 500) / 1000);
  sharky_u32 ShowHair = (ProgressPermille > 0u && HairW >= L->HairlineHeight) ? 1u : 0u;
  sharky_i32 HairGapBot = SharkyScaleI32 (8, L->ScaleNum, L->ScaleDen);
  if (HairGapBot < 4) { HairGapBot = 4; }
  sharky_i32 HairY1 = R->Y + R->H - HairGapBot;
  sharky_i32 HairY0 = HairY1 - L->HairlineHeight;
  sharky_i32 HairX0 = R->X + HairInsetX;
  sharky_i32 HairX1 = HairX0 + HairW;

  sharky_i32 DirtyX0 = HairX0 - 2;
  sharky_i32 DirtyX1 = HairX0 + HairMaxW + 2;
  sharky_i32 DirtyY0 = HairY0 - 2;
  sharky_i32 DirtyY1 = HairY1 + 2;
  if (DirtyX0 < 0) { DirtyX0 = 0; }
  if (DirtyY0 < 0) { DirtyY0 = 0; }
  if (DirtyX1 > (sharky_i32)Fb->Width)  { DirtyX1 = (sharky_i32)Fb->Width; }
  if (DirtyY1 > (sharky_i32)Fb->Height) { DirtyY1 = (sharky_i32)Fb->Height; }
  if (DirtyX0 >= DirtyX1 || DirtyY0 >= DirtyY1) {
    return;
  }

  sharky_u32 CanvasPx = SharkyPackHex (Fb->Format, SHARKY_COL_CANVAS);
  sharky_i64 Cx256  = ((sharky_i64)R->X * 2 + (sharky_i64)R->W) << 7;
  sharky_i64 Cy256  = ((sharky_i64)R->Y * 2 + (sharky_i64)R->H) << 7;
  sharky_i64 Hx256  = (sharky_i64)R->W << 7;
  sharky_i64 Hy256  = (sharky_i64)R->H << 7;
  sharky_i64 Rad256 = L->CardRadius256;
  sharky_i64 Bw256  = L->BorderWidth256;

  sharky_i64 PillCx256  = (((sharky_i64)(R->X + L->PillInsetX) * 2) + (sharky_i64)L->PillWidth) << 7;
  sharky_i64 PillCy256  = Cy256;
  sharky_i64 PillHx256  = (sharky_i64)L->PillWidth << 7;
  sharky_i64 PillHy256  = (sharky_i64)L->PillHeight << 7;
  sharky_i64 PillRad256 = PillHx256;

  sharky_i64 HairCx256  = ((sharky_i64)HairX0 * 2 + (sharky_i64)HairW) << 7;
  sharky_i64 HairCy256  = ((sharky_i64)HairY0 * 2 + (sharky_i64)L->HairlineHeight) << 7;
  sharky_i64 HairHx256  = (sharky_i64)HairW << 7;
  sharky_i64 HairHy256  = (sharky_i64)L->HairlineHeight << 7;
  sharky_i64 HairRad256 = HairHy256;

  for (sharky_i32 Py = DirtyY0; Py < DirtyY1; Py++) {
    sharky_u32 *Row = Fb->Pixels + (sharky_usize)Py * (sharky_usize)Fb->Stride;
    for (sharky_i32 Px = DirtyX0; Px < DirtyX1; Px++) {
      sharky_i64 D = SharkyRoundedRectSdf256 (Px, Py, Cx256, Cy256, Hx256, Hy256, Rad256);
      sharky_i32 OuterCov = SharkyClampCov255 (D);
      if (OuterCov == 0) {
        Row[Px] = CanvasPx;
        continue;
      }
      sharky_u32 Col = SharkyBlendRgb (Fb->Format, CanvasPx, SHARKY_COL_CARD_SEL_BD, (sharky_u32)OuterCov);
      sharky_i32 InnerCov = SharkyClampCov255 (D + Bw256);
      if (InnerCov > 0) {
        Col = SharkyBlendRgb (Fb->Format, Col, SHARKY_COL_CARD_SEL_BG, (sharky_u32)InnerCov);
        if (ShowHair && Px >= (HairX0 - 2) && Px < (HairX1 + 2)) {
          sharky_i64 Hd = SharkyRoundedRectSdf256 (Px, Py, HairCx256, HairCy256, HairHx256, HairHy256, HairRad256);
          sharky_i32 HairCov = SharkyClampCov255 (Hd);
          if (HairCov > 0) {
            sharky_u32 EffCov = ((sharky_u32)HairCov * (sharky_u32)InnerCov + 127u) / 255u;
            Col = SharkyBlendRgb (Fb->Format, Col, SHARKY_COL_ACCENT, EffCov);
          }
        }
        sharky_i64 Pd = SharkyRoundedRectSdf256 (Px, Py, PillCx256, PillCy256, PillHx256, PillHy256, PillRad256);
        sharky_i32 PillCov = SharkyClampCov255 (Pd);
        if (PillCov > 0) {
          sharky_u32 EffCov = ((sharky_u32)PillCov * (sharky_u32)InnerCov + 127u) / 255u;
          Col = SharkyBlendRgb (Fb->Format, Col, SHARKY_COL_ACCENT, EffCov);
        }
      }
      Row[Px] = Col;
    }
  }

  if (OutDirtyRect != NULL) {
    OutDirtyRect->X = DirtyX0;
    OutDirtyRect->Y = DirtyY0;
    OutDirtyRect->W = DirtyX1 - DirtyX0;
    OutDirtyRect->H = DirtyY1 - DirtyY0;
  }
}

/* Clear the ENTIRE framebuffer (including any scanline stride padding) to pure solid black (0x00000000). */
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

/* Render ONLY the option cards (fast dirty-rect update on key press or countdown tick). */
static inline void
SharkyMenuRenderCards (
  const SHARKY_FB          *Fb,
  const SHARKY_MENU_LAYOUT *L,
  sharky_u32                Selected,
  sharky_u32                ProgressPermille
  )
{
  if (Fb == NULL || Fb->Pixels == NULL || L == NULL) {
    return;
  }
  sharky_u32 Count = L->ItemCount;
  if (Count == 0u || Count > SHARKY_MENU_MAX_ITEMS) {
    Count = SHARKY_MENU_ITEM_COUNT;
  }
  if (Selected >= Count) {
    Selected = 0u;
  }
  for (sharky_u32 i = 0u; i < Count; i++) {
    sharky_u32 IsSel = (i == Selected) ? 1u : 0u;
    SharkyDrawCard (Fb, L, i, IsSel, IsSel ? ProgressPermille : 0u);
  }
}

/* Full-screen render of Sharky Boot Menu with arbitrary dynamic ASCII OS labels (1..6 cards). */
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
  if (Fb == NULL || Fb->Pixels == NULL || Fb->Width == 0u || Fb->Height == 0u || Fb->Stride < Fb->Width) {
    return;
  }
  SHARKY_MENU_LAYOUT Local;
  SHARKY_MENU_LAYOUT *L = (OutLayout != NULL) ? OutLayout : &Local;
  SharkyComputeLayoutDynamic (Fb->Width, Fb->Height, ItemCount, Labels, L);

  /* 1. Fill 100% of screen with solid deep matte obsidian (#0B0D12) */
  SharkyFillRectSolid (Fb, 0, 0, (sharky_i32)Fb->Width, (sharky_i32)Fb->Height, SHARKY_COL_CANVAS);

  /* 2. Render crisp Inter SemiBold title: "Sharky Boot Menu" */
  SharkyDrawGlyphRun (
    Fb,
    &gSharkyGlyphTitle,
    L->TitleRect.X,
    L->TitleRect.Y,
    L->ScaleNum,
    L->ScaleDen,
    SHARKY_COL_TITLE
    );

  /* 3. Render selectable dynamic OS cards */
  SharkyMenuRenderCards (Fb, L, Selected, ProgressPermille);
}

/* Backward-compatible 2-item wrapper: "Windows" (0) and "HyperOS" (1). */
static inline void
SharkyMenuRenderFull (
  const SHARKY_FB    *Fb,
  sharky_u32          Selected,
  sharky_u32          ProgressPermille,
  SHARKY_MENU_LAYOUT *OutLayout
  )
{
  static const char *const DefaultLabels[2] = { "Windows", "HyperOS" };
  SharkyMenuRenderDynamic (Fb, 2u, DefaultLabels, Selected, ProgressPermille, OutLayout);
}

#endif /* SHARKY_BOOT_MENU_H */
