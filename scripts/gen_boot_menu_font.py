#!/usr/bin/env python3
"""
gen_boot_menu_font.py - Rasterize crisp anti-aliased bilingual (Simplified Chinese
+ Latin/ASCII) typography for Sharky Boot Menu (3048x2032 native Xiaomi Pad 6S Pro
/ sheng) into a compact per-row PackBits RLE C header (Include/SharkyBootMenuFont.h).

Generates two native 1:1 optical-size atlases:
  1. gSharkyFontLg (64px Semibold): Main header title & Hero OS card titles.
  2. gSharkyFontSm (34px Medium):   Hardware telemetry pill, partition subtitles,
                                    default badges, utility pills, countdown
                                    banner, status feedback, and keycap legend.

Both atlases store printable ASCII 0x20..0x7E at indices 0..94 (O(1) lookup)
followed by sorted Unicode/CJK codepoints (O(log N) binary search), plus true
FreeType ASCII pair kerning tables.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ASCII_FIRST = 0x20
ASCII_LAST = 0x7E

# Curated CJK + typography punctuation baked for native 1:1 crisp rendering
LARGE_EXTRA_CHARS = (
    "·—…→：（）"
    "幻梦选择小米平板系统启动引导管理双器菜单"
    "澎湃安卓苹果鸿蒙桌面通用原厂"
    "模式线刷关机重启默认切换"
)

SMALL_EXTRA_CHARS = (
    LARGE_EXTRA_CHARS
    + "自定义当前已选中"
    + "内存存储空间分区硬件检测自适应"
    + "秒后自动按任意键取消倒计时"
    + "暂停请要进入的项"
    + "将设为保存配置成功失败未找到"
    + "音量方向电源回车确认数字直快速语言"
    + "正在进入恢复"
)


def unique_sorted_codepoints(extra: str) -> list[int]:
    cps = list(range(ASCII_FIRST, ASCII_LAST + 1))
    extras = sorted({ord(ch) for ch in extra if ord(ch) > ASCII_LAST and not ch.isspace()})
    return cps + extras


def rle_encode_row(row: bytes) -> bytes:
    """PackBits-style RLE for one scanline of 8-bit alpha values."""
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


def find_cjk_font(explicit: str | None) -> str:
    candidates: list[str] = []
    if explicit:
        candidates.append(explicit)
    # Search macOS AssetsV2 PingFang.ttc dynamically first (best Simplified Chinese UI font)
    assets_root = Path("/System/Library/AssetsV2")
    if assets_root.is_dir():
        for p in sorted(assets_root.glob("**/PingFang.ttc")):
            if p.is_file():
                candidates.append(str(p))
    candidates.extend([
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansSC-Medium.otf",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
    ])
    for p in candidates:
        if p and os.path.isfile(p):
            return p
    raise FileNotFoundError(
        "No CJK UI font found (PingFang.ttc / Hiragino Sans GB / NotoSansCJK). Pass --font /path/to/font."
    )


def load_cjk_face(font_path: str, size: int, prefer_weight: str) -> tuple[ImageFont.FreeTypeFont, str]:
    """Load the best SC face index from a TTC or single TTF/OTF."""
    best_idx = 0
    best_score = -1
    if font_path.lower().endswith(".ttc"):
        for idx in range(32):
            try:
                f = ImageFont.truetype(font_path, size, index=idx)
            except Exception:
                break
            fam, style = f.getname()
            fam_l = fam.lower()
            sty_l = style.lower()
            score = 0
            if "sc" in fam_l or "gb" in fam_l or "cn" in fam_l:
                score += 100
            elif "hk" in fam_l or "tc" in fam_l or "jp" in fam_l or "kr" in fam_l:
                score += 10
            else:
                score += 40
            if prefer_weight.lower() in sty_l:
                score += 50
            elif prefer_weight.lower() == "semibold" and ("bold" in sty_l or "w6" in sty_l or "medium" in sty_l):
                score += 30
            elif prefer_weight.lower() == "medium" and ("regular" in sty_l or "w3" in sty_l):
                score += 20
            if score > best_score:
                best_score = score
                best_idx = idx
        font = ImageFont.truetype(font_path, size, index=best_idx)
        fam, style = font.getname()
        return font, f"{fam} {style} ({size}px, idx={best_idx})"

    font = ImageFont.truetype(font_path, size)
    fam, style = font.getname()
    return font, f"{fam} {style} ({size}px)"


def rasterize_atlas(font: ImageFont.FreeTypeFont, codepoints: list[int]) -> dict:
    pad = 40
    cap_bb = font.getbbox("H")
    cap_top = cap_bb[1]
    cap_bot = cap_bb[3]
    cap_mid = 0.5 * (cap_top + cap_bot)
    cap_height = cap_bot - cap_top

    canvas_dim = max(160, int(cap_height * 3.2) + pad * 2)

    glyphs = []
    all_row_offsets: list[int] = []
    all_rle_data = bytearray()
    max_glyph_w = 0
    max_glyph_h = 0
    raw_total = 0

    for code in codepoints:
        ch = chr(code)
        adv_f = font.getlength(ch)
        adv256 = int(round(adv_f * 256.0))

        img = Image.new("L", (canvas_dim, canvas_dim), 0)
        draw = ImageDraw.Draw(img)
        draw.text((pad, pad), ch, fill=255, font=font)
        nz = img.getbbox()

        if nz is None:
            glyphs.append({
                "code": code,
                "width": 0,
                "height": 0,
                "bearing_x": 0,
                "bearing_y": 0,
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
            "bearing_y": bearing_y,
            "advance256": adv256,
            "row_off_idx": row_off_idx,
            "data_off": data_off,
            "data_size": len(glyph_rle),
        })

    # Extract true FreeType ASCII pair kerning
    kern_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -./()_:"
    adv_cache = {c: font.getlength(c) for c in kern_chars}
    kerns: list[tuple[int, int]] = []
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


def emit_atlas_c(prefix: str, atlas: dict, desc: str) -> list[str]:
    out = [
        f"/* {desc}: {len(atlas['glyphs'])} glyphs (95 ASCII + {len(atlas['glyphs']) - 95} Unicode/CJK), RLE={len(atlas['rle_data'])}B */",
        format_u32_array(f"g{prefix}RowOffsets", atlas["row_offsets"]),
        format_u8_array(f"g{prefix}RleData", atlas["rle_data"]),
        "",
        f"static const SHARKY_FONT_GLYPH g{prefix}Glyphs[{len(atlas['glyphs'])}] = {{",
    ]
    for g in atlas["glyphs"]:
        cp = g["code"]
        ch = chr(cp)
        lbl = ch if (0x20 <= cp <= 0x7E and ch not in ("\\", '"', "*")) else f"U+{cp:04X}"
        out.append(
            f"  {{ 0x{cp:04X}u, {g['width']}u, {g['height']}u, {g['bearing_x']}, {g['bearing_y']}, "
            f"{g['advance256']}u, {g['row_off_idx']}u, {g['data_off']}u, {g['data_size']}u }}, /* {lbl} */"
        )
    out.append("};")
    out.append("")
    kern_n = max(1, len(atlas["kerns"]))
    out.append(f"static const SHARKY_KERN_PAIR g{prefix}Kerns[{kern_n}] = {{")
    if atlas["kerns"]:
        for i in range(0, len(atlas["kerns"]), 4):
            chunk = ", ".join(f"{{ 0x{p:04X}u, {k} }}" for p, k in atlas["kerns"][i:i + 4])
            out.append(f"  {chunk},")
    else:
        out.append("  { 0u, 0 },")
    out.append("};")
    out.append("")
    out.append(f"static const SHARKY_FONT_ATLAS g{prefix} = {{")
    out.append(
        f"  {len(atlas['glyphs'])}u, {atlas['max_glyph_w']}u, {atlas['cap_height']}u, "
        f"{len(atlas['kerns'])}u, g{prefix}Glyphs, g{prefix}RowOffsets, g{prefix}RleData, g{prefix}Kerns"
    )
    out.append("};")
    out.append("")
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate bilingual CJK+ASCII RLE font header for Sharky Boot Menu")
    ap.add_argument("--font", type=str, default=None, help="Path to CJK+Latin UI font (.ttc/.ttf/.otf)")
    ap.add_argument("--lg-size", type=int, default=82, help="Large atlas pixel size (default: 82)")
    ap.add_argument("--sm-size", type=int, default=34, help="Small/UI atlas pixel size (default: 34)")
    args = ap.parse_args()

    repo_root = Path(__file__).resolve().parents[1]
    out_path = repo_root / "Include" / "SharkyBootMenuFont.h"
    font_path = find_cjk_font(args.font)

    lg_font, lg_desc = load_cjk_face(font_path, args.lg_size, "Semibold")
    sm_font, sm_desc = load_cjk_face(font_path, args.sm_size, "Medium")

    lg_cps = unique_sorted_codepoints(LARGE_EXTRA_CHARS)
    sm_cps = unique_sorted_codepoints(SMALL_EXTRA_CHARS)

    lg_atlas = rasterize_atlas(lg_font, lg_cps)
    sm_atlas = rasterize_atlas(sm_font, sm_cps)

    total_rle = len(lg_atlas["rle_data"]) + len(sm_atlas["rle_data"])
    total_offs = (len(lg_atlas["row_offsets"]) + len(sm_atlas["row_offsets"])) * 4
    print(
        f"[FONT] Large ({lg_desc}): {len(lg_cps)} glyphs "
        f"max={lg_atlas['max_glyph_w']}x{lg_atlas['max_glyph_h']} capH={lg_atlas['cap_height']}px "
        f"rle={len(lg_atlas['rle_data'])}B ({100.0*len(lg_atlas['rle_data'])/lg_atlas['raw_total']:.1f}%) "
        f"kerns={len(lg_atlas['kerns'])}"
    )
    print(
        f"[FONT] Small ({sm_desc}): {len(sm_cps)} glyphs "
        f"max={sm_atlas['max_glyph_w']}x{sm_atlas['max_glyph_h']} capH={sm_atlas['cap_height']}px "
        f"rle={len(sm_atlas['rle_data'])}B ({100.0*len(sm_atlas['rle_data'])/sm_atlas['raw_total']:.1f}%) "
        f"kerns={len(sm_atlas['kerns'])}"
    )
    print(f"[FONT] Total binary footprint estimate: {(total_rle + total_offs) / 1024.0:.1f} KiB")

    max_glyph_w = max(lg_atlas["max_glyph_w"], sm_atlas["max_glyph_w"])

    parts = [
        "// SPDX-License-Identifier: MIT",
        "// Auto-generated by scripts/gen_boot_menu_font.py — DO NOT EDIT BY HAND.",
        f"// Large atlas: {lg_desc}",
        f"// Small atlas: {sm_desc}",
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
        f"#define SHARKY_FONT_MAX_GLYPH_W    {max_glyph_w}u",
        f"#define SHARKY_FONT_ASCII_FIRST    {ASCII_FIRST}u",
        f"#define SHARKY_FONT_ASCII_LAST     {ASCII_LAST}u",
        f"#define SHARKY_FONT_ASCII_COUNT    {ASCII_LAST - ASCII_FIRST + 1}u",
        "",
        "typedef struct {",
        "  sharky_u32 Codepoint;   /* Unicode codepoint, ascending (0..94 = ASCII 0x20..0x7E) */",
        "  sharky_u16 Width;",
        "  sharky_u16 Height;",
        "  sharky_i16 BearingX;",
        "  sharky_i16 BearingY;    /* Relative to shared optical cap-height midpoint */",
        "  sharky_u16 Advance256;  /* Subpixel horizontal advance in Q8.8 */",
        "  sharky_u32 RowOffIdx;",
        "  sharky_u32 DataOffset;",
        "  sharky_u32 DataSize;",
        "} SHARKY_FONT_GLYPH;",
        "",
        "typedef struct {",
        "  sharky_u16 Pair;        /* ((Left << 8) | Right) sorted ascending */",
        "  sharky_i16 Kern256;     /* Kerning delta in Q8.8 */",
        "} SHARKY_KERN_PAIR;",
        "",
        "typedef struct {",
        "  sharky_u32               GlyphCount;",
        "  sharky_u32               MaxGlyphW;",
        "  sharky_u32               CapHeight;",
        "  sharky_u32               KernCount;",
        "  const SHARKY_FONT_GLYPH *Glyphs;",
        "  const sharky_u32        *RowOffsets;",
        "  const sharky_u8         *RleData;",
        "  const SHARKY_KERN_PAIR  *Kerns;",
        "} SHARKY_FONT_ATLAS;",
        "",
    ]

    parts.extend(emit_atlas_c("SharkyFontLg", lg_atlas, lg_desc))
    parts.extend(emit_atlas_c("SharkyFontSm", sm_atlas, sm_desc))
    parts.append("#endif /* SHARKY_BOOT_MENU_FONT_H */")
    parts.append("")

    out_path.write_text("\n".join(parts), encoding="utf-8")
    print(f"[FONT] Wrote {out_path} ({out_path.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
