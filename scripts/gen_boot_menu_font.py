#!/usr/bin/env python3
"""
gen_boot_menu_font.py - Rasterize crisp anti-aliased Inter typography for
Sharky Boot Menu (3048x2032 native Xiaomi Pad 6S Pro / sheng) into a compact
per-row RLE-compressed C header (Include/SharkyBootMenuFont.h).

Generates:
  1. Pre-kerned Inter Display SemiBold title run ("Sharky Boot Menu").
  2. Full printable ASCII 0x20..0x7E (95 glyphs) Inter Display Medium glyph
     atlas + exact FreeType subpixel advances & kerning table so Sharky Boot
     Menu can render ANY dynamically discovered OS title (Windows 11, HyperOS,
     Ubuntu, Arch Linux, Fedora, systemd-boot entries, custom sharky-boot.cfg
     labels, etc.) with zero hardcoded OS strings.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ASCII_FIRST = 0x20
ASCII_LAST = 0x7E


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
            lit_start = i
            i += run_len
            while i < n and (i - lit_start) < 128:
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


def find_inter_font(explicit: str | None) -> str:
    candidates = []
    if explicit:
        candidates.append(explicit)
    candidates.extend([
        "/tmp/inter_font/Inter.ttf",
        os.path.expanduser("~/Library/Fonts/Inter.ttf"),
        os.path.expanduser("~/Library/Fonts/InterVariable.ttf"),
        "/Library/Fonts/Inter.ttf",
        "/usr/share/fonts/truetype/inter/Inter.ttf",
    ])
    for p in candidates:
        if p and os.path.isfile(p):
            return p
    raise FileNotFoundError(
        "Inter variable font (Inter.ttf) not found; pass --font /path/to/Inter.ttf"
    )


def load_inter(font_path: str, size: int, weight: int, optical_size: int) -> tuple[ImageFont.FreeTypeFont, str]:
    font = ImageFont.truetype(font_path, size)
    try:
        axes = font.get_variation_axes()
        # Inter variable axes: [Optical size (14..32), Weight (100..900)]
        vals = []
        for ax in axes:
            name = ax["name"].decode("utf-8", errors="ignore").lower()
            lo, hi = ax["minimum"], ax["maximum"]
            if "optical" in name or "opsz" in name:
                vals.append(max(lo, min(hi, optical_size)))
            elif "weight" in name or "wght" in name:
                vals.append(max(lo, min(hi, weight)))
            else:
                vals.append(ax["default"])
        if vals:
            font.set_variation_by_axes(vals)
        return font, f"Inter (size={size}px, weight={weight}, opsz={optical_size})"
    except Exception:
        return font, f"Inter (size={size}px)"


def rasterize_title_run(text: str, font: ImageFont.FreeTypeFont, tracking_px: float = -1.0) -> dict:
    pad = 64
    cap_bb = font.getbbox("H")
    cap_mid_ref = pad + 0.5 * (cap_bb[1] + cap_bb[3])

    bb = font.getbbox(text)
    canvas_w = int((bb[2] - bb[0]) + len(text) * abs(tracking_px) + pad * 2 + 48)
    canvas_h = (bb[3] - bb[1]) + pad * 2 + 48
    img = Image.new("L", (canvas_w, canvas_h), 0)
    draw = ImageDraw.Draw(img)

    if tracking_px == 0.0:
        draw.text((pad, pad), text, fill=255, font=font)
    else:
        for idx, ch in enumerate(text):
            x = float(pad) if idx == 0 else float(pad) + font.getlength(text[:idx]) + idx * tracking_px
            draw.text((round(x), pad), ch, fill=255, font=font)

    nz = img.getbbox()
    assert nz is not None, f"Empty rasterization for {text!r}"
    x0, y0, x1, y1 = nz
    crop = img.crop((x0, y0, x1, y1))
    w, h = crop.size
    cap_center_y256 = int(round((cap_mid_ref - y0) * 256.0))

    raw = crop.tobytes()
    row_offsets = []
    rle_blob = bytearray()
    for y in range(h):
        row = raw[y * w:(y + 1) * w]
        row_offsets.append(len(rle_blob))
        rle_blob.extend(rle_encode_row(row))
        assert rle_decode_row(rle_blob, row_offsets[-1], w) == row

    return {
        "text": text,
        "width": w,
        "height": h,
        "cap_center_y256": cap_center_y256,
        "row_offsets": row_offsets,
        "data": bytes(rle_blob),
        "raw_size": w * h,
    }


def rasterize_ascii_atlas(font: ImageFont.FreeTypeFont) -> dict:
    pad = 48
    cap_bb = font.getbbox("H")
    cap_top = cap_bb[1]
    cap_bot = cap_bb[3]
    cap_mid = 0.5 * (cap_top + cap_bot)
    cap_height = cap_bot - cap_top

    glyphs = []
    all_row_offsets = []
    all_rle_data = bytearray()
    max_glyph_w = 0
    max_glyph_h = 0
    raw_total = 0

    for code in range(ASCII_FIRST, ASCII_LAST + 1):
        ch = chr(code)
        adv_f = font.getlength(ch)
        adv256 = int(round(adv_f * 256.0))

        img = Image.new("L", (220, 220), 0)
        draw = ImageDraw.Draw(img)
        draw.text((pad, pad), ch, fill=255, font=font)
        nz = img.getbbox()

        if nz is None:
            glyphs.append({
                "code": code,
                "width": 0,
                "height": 0,
                "bearing_x": 0,
                "bearing_y_from_cap_mid": 0,
                "advance256": adv256,
                "row_off_idx": len(all_row_offsets),
                "data_off": len(all_rle_data),
                "data_size": 0,
            })
            continue

        x0, y0, x1, y1 = nz
        crop = img.crop((x0, y0, x1, y1))
        w, h = crop.size
        bearing_x = x0 - pad
        # Offset from shared optical cap-height midpoint (pad + cap_mid) to bitmap top (y0)
        bearing_y = int(round(y0 - (pad + cap_mid)))

        row_off_idx = len(all_row_offsets)
        data_off = len(all_rle_data)
        raw = crop.tobytes()
        raw_total += w * h
        glyph_rle = bytearray()
        for y in range(h):
            row = raw[y * w:(y + 1) * w]
            all_row_offsets.append(len(glyph_rle))
            enc = rle_encode_row(row)
            glyph_rle.extend(enc)
            assert rle_decode_row(glyph_rle, all_row_offsets[-1], w) == row
        all_rle_data.extend(glyph_rle)

        max_glyph_w = max(max_glyph_w, w)
        max_glyph_h = max(max_glyph_h, h)
        glyphs.append({
            "code": code,
            "width": w,
            "height": h,
            "bearing_x": bearing_x,
            "bearing_y_from_cap_mid": bearing_y,
            "advance256": adv256,
            "row_off_idx": row_off_idx,
            "data_off": data_off,
            "data_size": len(glyph_rle),
        })

    # Extract true Inter pair kerning from FreeType for common OS/menu characters
    kern_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -./()_:"
    adv_cache = {c: font.getlength(c) for c in kern_chars}
    kerns = []
    for a in kern_chars:
        for b in kern_chars:
            delta = font.getlength(a + b) - (adv_cache[a] + adv_cache[b])
            if abs(delta) >= 0.35:
                k256 = int(round(delta * 256.0))
                if -2048 <= k256 <= 2047 and k256 != 0:
                    kerns.append(((ord(a) << 8) | ord(b), k256))
    kerns.sort(key=lambda t: t[0])

    return {
        "glyphs": glyphs,
        "row_offsets": all_row_offsets,
        "rle_data": bytes(all_rle_data),
        "kerns": kerns,
        "max_glyph_w": max_glyph_w,
        "max_glyph_h": max_glyph_h,
        "cap_height": int(round(cap_height)),
        "raw_total": raw_total,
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
    ap = argparse.ArgumentParser(description="Generate Inter ASCII RLE font header for Sharky Boot Menu")
    ap.add_argument("--font", type=str, default=None, help="Path to Inter.ttf")
    args = ap.parse_args()

    repo_root = Path(__file__).resolve().parents[1]
    out_path = repo_root / "Include" / "SharkyBootMenuFont.h"
    font_path = find_inter_font(args.font)

    title_font, title_desc = load_inter(font_path, size=104, weight=600, optical_size=32)
    item_font, item_desc = load_inter(font_path, size=58, weight=500, optical_size=32)

    title = rasterize_title_run("Sharky Boot Menu", title_font, tracking_px=-1.0)
    atlas = rasterize_ascii_atlas(item_font)

    print(
        f"[FONT] Title ({title_desc}): {title['width']}x{title['height']} "
        f"rle={len(title['data'])}B ({100.0*len(title['data'])/title['raw_size']:.1f}%)"
    )
    print(
        f"[FONT] ASCII Atlas ({item_desc}): {len(atlas['glyphs'])} glyphs "
        f"max={atlas['max_glyph_w']}x{atlas['max_glyph_h']} capH={atlas['cap_height']}px "
        f"rle={len(atlas['rle_data'])}B ({100.0*len(atlas['rle_data'])/atlas['raw_total']:.1f}%) "
        f"kerns={len(atlas['kerns'])}"
    )

    max_run_w = max(title["width"], atlas["max_glyph_w"])

    parts = [
        "// SPDX-License-Identifier: MIT",
        "// Auto-generated by scripts/gen_boot_menu_font.py — DO NOT EDIT BY HAND.",
        f"// Title font: {title_desc}",
        f"// Item font:  {item_desc} (printable ASCII 0x20..0x7E + FreeType kerning)",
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
        "typedef INT16   sharky_i16;",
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
        "typedef int16_t  sharky_i16;",
        "typedef int32_t  sharky_i32;",
        "typedef int64_t  sharky_i64;",
        "typedef size_t   sharky_usize;",
        "#endif",
        "#endif",
        "",
        f"#define SHARKY_FONT_MAX_RUN_WIDTH  {max_run_w}u",
        f"#define SHARKY_FONT_MAX_GLYPH_W    {atlas['max_glyph_w']}u",
        f"#define SHARKY_FONT_ASCII_FIRST    {ASCII_FIRST}u",
        f"#define SHARKY_FONT_ASCII_LAST     {ASCII_LAST}u",
        f"#define SHARKY_FONT_ASCII_COUNT    {ASCII_LAST - ASCII_FIRST + 1}u",
        f"#define SHARKY_FONT_ITEM_CAP_H     {atlas['cap_height']}u",
        f"#define SHARKY_FONT_KERN_COUNT     {len(atlas['kerns'])}u",
        "",
        "typedef struct {",
        "  sharky_u16       Width;",
        "  sharky_u16       Height;",
        "  sharky_i32       CapCenterY256;",
        "  sharky_u32       DataSize;",
        "  const sharky_u32 *RowOffsets;",
        "  const sharky_u8  *Data;",
        "} SHARKY_GLYPH_RUN;",
        "",
        "typedef struct {",
        "  sharky_u16 Width;",
        "  sharky_u16 Height;",
        "  sharky_i16 BearingX;",
        "  sharky_i16 BearingY;    /* Relative to shared optical cap-height midpoint */",
        "  sharky_u16 Advance256;  /* Subpixel horizontal advance in Q8.8 */",
        "  sharky_u32 RowOffIdx;",
        "  sharky_u32 DataOffset;",
        "  sharky_u32 DataSize;",
        "} SHARKY_ASCII_GLYPH;",
        "",
        "typedef struct {",
        "  sharky_u16 Pair;        /* ((Left << 8) | Right) sorted ascending */",
        "  sharky_i16 Kern256;     /* Kerning delta in Q8.8 */",
        "} SHARKY_KERN_PAIR;",
        "",
        "/* Pre-kerned Inter Display SemiBold title: \"Sharky Boot Menu\" */",
        format_u32_array("gSharkyTitleRowOff", title["row_offsets"]),
        format_u8_array("gSharkyTitleData", title["data"]),
        "static const SHARKY_GLYPH_RUN gSharkyGlyphTitle = {",
        f"  {title['width']}u, {title['height']}u, {title['cap_center_y256']}, {len(title['data'])}u,",
        "  gSharkyTitleRowOff, gSharkyTitleData",
        "};",
        "",
        "/* Inter Display Medium printable ASCII (0x20..0x7E) dynamic glyph atlas */",
        format_u32_array("gSharkyItemRowOffsets", atlas["row_offsets"]),
        format_u8_array("gSharkyItemRleData", atlas["rle_data"]),
        "",
        f"static const SHARKY_ASCII_GLYPH gSharkyItemGlyphs[{len(atlas['glyphs'])}] = {{",
    ]

    for g in atlas["glyphs"]:
        ch = chr(g["code"])
        lbl = ch if ch not in ("\\", '"') else f"\\{ch}"
        parts.append(
            f"  {{ {g['width']}u, {g['height']}u, {g['bearing_x']}, {g['bearing_y_from_cap_mid']}, "
            f"{g['advance256']}u, {g['row_off_idx']}u, {g['data_off']}u, {g['data_size']}u }}, /* 0x{g['code']:02X} '{lbl}' */"
        )
    parts.append("};")
    parts.append("")
    parts.append(f"static const SHARKY_KERN_PAIR gSharkyItemKerns[{max(1, len(atlas['kerns']))}] = {{")
    if atlas["kerns"]:
        for i in range(0, len(atlas["kerns"]), 4):
            chunk = ", ".join(f"{{ 0x{p:04X}u, {k} }}" for p, k in atlas["kerns"][i:i + 4])
            parts.append(f"  {chunk},")
    else:
        parts.append("  { 0u, 0 },")
    parts.append("};")
    parts.append("")
    parts.append("#endif /* SHARKY_BOOT_MENU_FONT_H */")
    parts.append("")

    out_path.write_text("\n".join(parts), encoding="utf-8")
    print(f"[FONT] Wrote {out_path} ({out_path.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
