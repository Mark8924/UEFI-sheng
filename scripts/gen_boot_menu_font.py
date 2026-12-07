#!/usr/bin/env python3
"""
gen_boot_menu_font.py - Rasterize crisp anti-aliased TrueType typography for
Sharky Boot Menu (3048x2032 native Xiaomi Pad 6S Pro / sheng) into a compact
per-row RLE-compressed C header (Include/SharkyBootMenuFont.h).

Zero runtime font dependencies, zero bitmap/pixel-font blockiness:
uses macOS SF Pro Display (SFNS.ttf) variable axes (Optical Size + Weight)
with full 8-bit anti-aliased coverage and shared cap-height alignment.
"""
from __future__ import annotations

import os
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont


def rle_encode_row(row: bytes) -> bytes:
    """PackBits-style RLE for one scanline of 8-bit alpha values.
    Control byte:
      bit7 == 1: repeat next 1 byte ((ctrl & 0x7F) + 1) times (1..128)
      bit7 == 0: copy next (ctrl + 1) literal bytes (1..128)
    """
    out = bytearray()
    n = len(row)
    i = 0
    while i < n:
        # Count identical run starting at i
        run_val = row[i]
        j = i + 1
        while j < n and row[j] == run_val and (j - i) < 128:
            j += 1
        run_len = j - i
        if run_len >= 3:
            out.append(0x80 | (run_len - 1))
            out.append(run_val)
            i = j
        else:
            # Accumulate literals until a repeat run of >=3 or length 128
            lit_start = i
            i += run_len
            while i < n and (i - lit_start) < 128:
                # Peek ahead for repeat >= 3
                k = i + 1
                while k < n and row[k] == row[i] and (k - i) < 3:
                    k += 1
                if (k - i) >= 3:
                    break
                i += 1
            lit_len = i - lit_start
            out.append(lit_len - 1)
            out.extend(row[lit_start:lit_start + lit_len])
    return bytes(out)


def rle_decode_row(data: bytes, offset: int, width: int) -> bytes:
    out = bytearray()
    pos = offset
    while len(out) < width:
        ctrl = data[pos]
        pos += 1
        if ctrl & 0x80:
            cnt = (ctrl & 0x7F) + 1
            val = data[pos]
            pos += 1
            out.extend(bytes([val]) * cnt)
        else:
            cnt = ctrl + 1
            out.extend(data[pos:pos + cnt])
            pos += cnt
    assert len(out) == width
    return bytes(out)


def load_clean_sans(size: int, weight: int, optical_size: int) -> tuple[ImageFont.FreeTypeFont, str]:
    sf_path = "/System/Library/Fonts/SFNS.ttf"
    if os.path.isfile(sf_path):
        font = ImageFont.truetype(sf_path, size)
        try:
            # Axes: [Width, Optical Size, GRAD, Weight]
            opt = max(17, min(96, optical_size))
            font.set_variation_by_axes([100, opt, 400, weight])
            return font, f"SFNS.ttf (SF Pro Display, size={size}px, weight={weight}, opt={opt})"
        except Exception:
            return font, f"SFNS.ttf (size={size}px)"

    avenir_path = "/System/Library/Fonts/Avenir Next.ttc"
    if os.path.isfile(avenir_path):
        idx = 2 if weight >= 550 else 5  # Demi Bold / Medium
        return ImageFont.truetype(avenir_path, size, index=idx), f"Avenir Next.ttc idx={idx} size={size}px"

    helv_path = "/System/Library/Fonts/HelveticaNeue.ttc"
    if os.path.isfile(helv_path):
        idx = 1 if weight >= 550 else 10
        return ImageFont.truetype(helv_path, size, index=idx), f"HelveticaNeue.ttc idx={idx} size={size}px"

    raise FileNotFoundError("No clean geometric sans-serif system font found on macOS")


def rasterize_label(
    text: str,
    font: ImageFont.FreeTypeFont,
    tracking_px: float = 0.0,
) -> dict:
    """Rasterize text at 4x supersampling (or native FreeType coverage) with exact
    optical cap-height midpoint so labels with/without descenders align identically."""
    # Render onto generous scratch canvas at origin (pad, pad)
    pad = 64
    # Compute cap-height reference on 'H' drawn at the same y=pad origin
    cap_bb = font.getbbox("H")
    cap_top_ref = pad + cap_bb[1]
    cap_bot_ref = pad + cap_bb[3]
    cap_mid_ref = 0.5 * (cap_top_ref + cap_bot_ref)

    # Measure total width with optional subtle tracking
    if tracking_px == 0.0:
        bb = font.getbbox(text)
        canvas_w = (bb[2] - bb[0]) + pad * 2 + 16
        canvas_h = (bb[3] - bb[1]) + pad * 2 + 32
        img = Image.new("L", (canvas_w, canvas_h), 0)
        draw = ImageDraw.Draw(img)
        draw.text((pad, pad), text, fill=255, font=font)
    else:
        # Per-character placement preserving native kerning via pair width delta
        adv_x = float(pad)
        # Estimate canvas width
        bb = font.getbbox(text)
        canvas_w = int((bb[2] - bb[0]) + len(text) * abs(tracking_px) + pad * 2 + 32)
        canvas_h = (bb[3] - bb[1]) + pad * 2 + 32
        img = Image.new("L", (canvas_w, canvas_h), 0)
        draw = ImageDraw.Draw(img)
        prev_len = 0.0
        for idx, ch in enumerate(text):
            if idx == 0:
                x = float(pad)
            else:
                # Native kerning-adjusted position from cumulative length
                prefix_len = font.getlength(text[:idx])
                x = float(pad) + prefix_len + idx * tracking_px
            draw.text((round(x), pad), ch, fill=255, font=font)

    # Tight non-zero alpha bounding box (with 1px clean safety margin if present)
    nz = img.getbbox()
    assert nz is not None, f"Empty rasterization for {text!r}"
    x0, y0, x1, y1 = nz
    crop = img.crop((x0, y0, x1, y1))
    w, h = crop.size

    # Cap midpoint relative to cropped top y0, in Q24.8 fixed-point
    cap_center_y256 = int(round((cap_mid_ref - y0) * 256.0))

    raw = crop.tobytes()
    row_offsets = []
    rle_blob = bytearray()
    for y in range(h):
        row = raw[y * w:(y + 1) * w]
        row_offsets.append(len(rle_blob))
        enc = rle_encode_row(row)
        rle_blob.extend(enc)
        # Round-trip self-check
        dec = rle_decode_row(rle_blob, row_offsets[-1], w)
        assert dec == row, f"RLE mismatch on row {y} of {text!r}"

    return {
        "text": text,
        "width": w,
        "height": h,
        "cap_center_y256": cap_center_y256,
        "row_offsets": row_offsets,
        "data": bytes(rle_blob),
        "raw_size": w * h,
    }


def format_u8_array(name: str, data: bytes) -> str:
    lines = [f"static const sharky_u8 {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}u" for b in data[i:i + 16])
        lines.append(f"  {chunk},")
    lines.append("};")
    return "\n".join(lines)


def format_u32_array(name: str, vals: list[int]) -> str:
    lines = [f"static const sharky_u32 {name}[{len(vals)}] = {{"]
    for i in range(0, len(vals), 12):
        chunk = ", ".join(f"{v}u" for v in vals[i:i + 12])
        lines.append(f"  {chunk},")
    lines.append("};")
    return "\n".join(lines)


def main() -> int:
    repo_root = Path(__file__).resolve().parents[1]
    out_path = repo_root / "Include" / "SharkyBootMenuFont.h"

    title_font, title_desc = load_clean_sans(size=108, weight=600, optical_size=96)
    item_font, item_desc = load_clean_sans(size=60, weight=500, optical_size=60)

    specs = [
        ("Title",    "Sharky Boot Menu", title_font, 0.0),
        ("Windows",  "Windows",          item_font,  0.0),
        ("HyperOs",  "HyperOS",          item_font,  0.0),
        ("Linux",    "Linux",            item_font,  0.0),
        ("Fastboot", "Fastboot",         item_font,  0.0),
    ]

    runs = []
    for sym, text, font, track in specs:
        r = rasterize_label(text, font, tracking_px=track)
        r["sym"] = sym
        runs.append(r)
        print(
            f"[FONT] {sym:8s} {text!r:20s}: {r['width']}x{r['height']} "
            f"cap_mid={r['cap_center_y256']/256.0:.2f}px "
            f"raw={r['raw_size']}B rle={len(r['data'])}B ({100.0*len(r['data'])/r['raw_size']:.1f}%)"
        )

    max_w = max(r["width"] for r in runs)
    total_rle = sum(len(r["data"]) for r in runs)
    print(f"[FONT] Total RLE payload: {total_rle} bytes, max_width={max_w}px")

    header_parts = [
        "// SPDX-License-Identifier: MIT",
        "// Auto-generated by scripts/gen_boot_menu_font.py — DO NOT EDIT BY HAND.",
        f"// Title font: {title_desc}",
        f"// Item font:  {item_desc}",
        "// Per-row PackBits RLE 8-bit anti-aliased alpha coverage for native 3048x2032.",
        "#ifndef SHARKY_BOOT_MENU_FONT_H",
        "#define SHARKY_BOOT_MENU_FONT_H",
        "",
        "#ifndef SHARKY_TYPES_DEFINED",
        "#define SHARKY_TYPES_DEFINED",
        "#if defined(SHARKY_UEFI_TYPES)",
        "typedef UINT8   sharky_u8;",
        "typedef UINT16  sharky_u16;",
        "typedef UINT32  sharky_u32;",
        "typedef UINT64  sharky_u64;",
        "typedef INT32   sharky_i32;",
        "typedef INT64   sharky_i64;",
        "typedef UINTN   sharky_usize;",
        "#else",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "typedef uint8_t  sharky_u8;",
        "typedef uint16_t sharky_u16;",
        "typedef uint32_t sharky_u32;",
        "typedef uint64_t sharky_u64;",
        "typedef int32_t  sharky_i32;",
        "typedef int64_t  sharky_i64;",
        "typedef size_t   sharky_usize;",
        "#endif",
        "#endif",
        "",
        f"#define SHARKY_FONT_MAX_RUN_WIDTH {max_w}u",
        "",
        "typedef struct {",
        "  sharky_u16        Width;",
        "  sharky_u16        Height;",
        "  sharky_i32        CapCenterY256;",
        "  sharky_u32        DataSize;",
        "  const sharky_u32 *RowOffsets;",
        "  const sharky_u8  *Data;",
        "} SHARKY_GLYPH_RUN;",
        "",
    ]

    for r in runs:
        sym = r["sym"]
        header_parts.append(format_u32_array(f"gSharkyGlyph{sym}RowOff", r["row_offsets"]))
        header_parts.append("")
        header_parts.append(format_u8_array(f"gSharkyGlyph{sym}Data", r["data"]))
        header_parts.append("")
        header_parts.append(f"static const SHARKY_GLYPH_RUN gSharkyGlyph{sym} = {{")
        header_parts.append(f"  {r['width']}u,")
        header_parts.append(f"  {r['height']}u,")
        header_parts.append(f"  {r['cap_center_y256']},")
        header_parts.append(f"  {len(r['data'])}u,")
        header_parts.append(f"  gSharkyGlyph{sym}RowOff,")
        header_parts.append(f"  gSharkyGlyph{sym}Data")
        header_parts.append("};")
        header_parts.append("")

    header_parts.append("#endif /* SHARKY_BOOT_MENU_FONT_H */")
    header_parts.append("")

    out_path.write_text("\n".join(header_parts), encoding="utf-8")
    print(f"[OK] Wrote {out_path} ({out_path.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
