// SPDX-License-Identifier: MIT
// SharkyBootConfig.h — Portable, zero-heap, zero-EDK2-dependency parsers for
// dynamic Sharky Boot Menu OS discovery:
//   1. Optional \sharky-boot.cfg key=value config (timeout, default, label overrides, custom entries)
//   2. Boot Loader Specification (\loader\entries\*.conf) title & efi path extraction
//   3. Windows \EFI\Microsoft\Boot\BCD UTF-16LE OS description extraction (e.g. "Windows 11")
//   4. Android Boot Image v4 os_version bitfield decoding (e.g. "Android 14")
//   5. Dynamic \EFI\<Vendor>\ directory name normalization (Title-Case / known brand casing)
#ifndef SHARKY_BOOT_CONFIG_H
#define SHARKY_BOOT_CONFIG_H

#ifndef SHARKY_TYPES_DEFINED
#define SHARKY_TYPES_DEFINED
#if defined(SHARKY_UEFI_TYPES)
typedef UINT8   sharky_u8;
typedef UINT16  sharky_u16;
typedef UINT32  sharky_u32;
typedef UINT64  sharky_u64;
typedef INT16   sharky_i16;
typedef INT32   sharky_i32;
typedef INT64   sharky_i64;
typedef UINTN   sharky_usize;
#else
#include <stdint.h>
#include <stddef.h>
typedef uint8_t  sharky_u8;
typedef uint16_t sharky_u16;
typedef uint32_t sharky_u32;
typedef uint64_t sharky_u64;
typedef int16_t  sharky_i16;
typedef int32_t  sharky_i32;
typedef int64_t  sharky_i64;
typedef size_t   sharky_usize;
#endif
#endif

#define SHARKY_CFG_MAX_CUSTOM   4u
#define SHARKY_CFG_LABEL_CAP    64u
#define SHARKY_CFG_TITLE_CAP    96u
#define SHARKY_CFG_PATH_CAP     128u
#define SHARKY_UNIXNU_ARGS_CAP  1280u

#define SHARKY_LANG_ZH          0u
#define SHARKY_LANG_EN          1u

typedef struct {
  char Label[SHARKY_CFG_LABEL_CAP];
  char EfiPath[SHARKY_CFG_PATH_CAP];
} SHARKY_CFG_CUSTOM_ENTRY;

typedef struct {
  sharky_u32              TimeoutSec;      /* Default 5; 0 = no auto-boot timeout */
  sharky_u32              HasTimeout;
  sharky_u32              Lang;            /* SHARKY_LANG_ZH (0) or SHARKY_LANG_EN (1) */
  sharky_u32              HasLang;
  sharky_u32              RememberLast;    /* 1 = persist booted OS as new default */
  char                    Title[SHARKY_CFG_TITLE_CAP];
  char                    DefaultMatch[SHARKY_CFG_LABEL_CAP];
  char                    OnceMatch[SHARKY_CFG_LABEL_CAP];
  char                    WindowsLabel[SHARKY_CFG_LABEL_CAP];
  char                    MacOsLabel[SHARKY_CFG_LABEL_CAP];
  char                    AndroidLabel[SHARKY_CFG_LABEL_CAP];
  char                    HarmonyOsLabel[SHARKY_CFG_LABEL_CAP];
  char                    SlotALabel[SHARKY_CFG_LABEL_CAP];
  char                    SlotBLabel[SHARKY_CFG_LABEL_CAP];
  char                    FastbootLabel[SHARKY_CFG_LABEL_CAP];
  sharky_u32              CustomCount;
  SHARKY_CFG_CUSTOM_ENTRY Custom[SHARKY_CFG_MAX_CUSTOM];
} SHARKY_BOOT_CFG;

static inline char
SharkyAsciiLower (char C)
{
  return (C >= 'A' && C <= 'Z') ? (char)(C + ('a' - 'A')) : C;
}

static inline char
SharkyAsciiUpper (char C)
{
  return (C >= 'a' && C <= 'z') ? (char)(C - ('a' - 'A')) : C;
}

static inline sharky_u32
SharkyStrLen (const char *S)
{
  sharky_u32 N = 0u;
  if (S != NULL) {
    while (S[N] != '\0') { N++; }
  }
  return N;
}

static inline void
SharkyStrCopy (char *Dst, sharky_u32 Cap, const char *Src)
{
  if (Dst == NULL || Cap == 0u) { return; }
  sharky_u32 i = 0u;
  if (Src != NULL) {
    while (Src[i] != '\0' && i + 1u < Cap) {
      Dst[i] = Src[i];
      i++;
    }
  }
  Dst[i] = '\0';
}

static inline sharky_u32
SharkyStrCaseEq (const char *A, const char *B)
{
  if (A == NULL || B == NULL) { return 0u; }
  sharky_u32 i = 0u;
  while (A[i] != '\0' && B[i] != '\0') {
    if (SharkyAsciiLower (A[i]) != SharkyAsciiLower (B[i])) { return 0u; }
    i++;
  }
  return (A[i] == '\0' && B[i] == '\0') ? 1u : 0u;
}

static inline sharky_u32
SharkyStrCaseContains (const char *Haystack, const char *Needle)
{
  if (Haystack == NULL || Needle == NULL || Needle[0] == '\0') { return 0u; }
  sharky_u32 HLen = SharkyStrLen (Haystack);
  sharky_u32 NLen = SharkyStrLen (Needle);
  if (NLen > HLen) { return 0u; }
  for (sharky_u32 i = 0u; i + NLen <= HLen; i++) {
    sharky_u32 Match = 1u;
    for (sharky_u32 j = 0u; j < NLen; j++) {
      if (SharkyAsciiLower (Haystack[i + j]) != SharkyAsciiLower (Needle[j])) {
        Match = 0u;
        break;
      }
    }
    if (Match) { return 1u; }
  }
  return 0u;
}

static inline sharky_u32
SharkyStrEndsWithCase (const char *Str, const char *Suffix)
{
  sharky_u32 SLen = SharkyStrLen (Str);
  sharky_u32 SufLen = SharkyStrLen (Suffix);
  if (SufLen > SLen) { return 0u; }
  return SharkyStrCaseEq (Str + (SLen - SufLen), Suffix);
}

static inline void
SharkyTrimSlice (const char *Buf, sharky_usize Start, sharky_usize End, char *Out, sharky_u32 Cap)
{
  while (Start < End && (Buf[Start] == ' ' || Buf[Start] == '\t' || Buf[Start] == '\r' || Buf[Start] == '\n')) {
    Start++;
  }
  while (End > Start && (Buf[End - 1u] == ' ' || Buf[End - 1u] == '\t' || Buf[End - 1u] == '\r' || Buf[End - 1u] == '\n')) {
    End--;
  }
  if (End >= Start + 2u && ((Buf[Start] == '"' && Buf[End - 1u] == '"') || (Buf[Start] == '\'' && Buf[End - 1u] == '\''))) {
    Start++;
    End--;
  }
  sharky_u32 OutIdx = 0u;
  for (sharky_usize i = Start; i < End && OutIdx + 1u < Cap; i++) {
    sharky_u8 Ch = (sharky_u8)Buf[i];
    if (Ch >= 0x20u && Ch != 0x7Fu) {
      Out[OutIdx++] = (char)Ch;
    }
  }
  Out[OutIdx] = '\0';
}

/* Normalize an \EFI\<DirName> folder name dynamically into a clean display label. */
static inline void
SharkyFormatVendorLabel (const char *DirName, char *Out, sharky_u32 Cap)
{
  if (DirName == NULL || DirName[0] == '\0' || Cap == 0u) {
    if (Out != NULL && Cap > 0u) { Out[0] = '\0'; }
    return;
  }
  /* Well-known mixed-case brand normalizations (fallback is generic Title Case) */
  if (SharkyStrCaseEq (DirName, "microsoft")) { SharkyStrCopy (Out, Cap, "Windows"); return; }
  if (SharkyStrCaseEq (DirName, "opensuse"))  { SharkyStrCopy (Out, Cap, "openSUSE"); return; }
  if (SharkyStrCaseEq (DirName, "nixos"))     { SharkyStrCopy (Out, Cap, "NixOS"); return; }
  if (SharkyStrCaseEq (DirName, "pop"))       { SharkyStrCopy (Out, Cap, "Pop!_OS"); return; }
  if (SharkyStrCaseEq (DirName, "centos"))    { SharkyStrCopy (Out, Cap, "CentOS"); return; }
  if (SharkyStrCaseEq (DirName, "arch"))      { SharkyStrCopy (Out, Cap, "Arch Linux"); return; }
  if (SharkyStrCaseEq (DirName, "systemd"))   { SharkyStrCopy (Out, Cap, "Linux"); return; }
  if (SharkyStrCaseEq (DirName, "kali"))      { SharkyStrCopy (Out, Cap, "Kali Linux"); return; }

  sharky_u32 OutIdx = 0u;
  sharky_u32 NewWord = 1u;
  for (sharky_u32 i = 0u; DirName[i] != '\0' && OutIdx + 1u < Cap; i++) {
    char C = DirName[i];
    if (C == '_' || C == '-') {
      Out[OutIdx++] = ' ';
      NewWord = 1u;
    } else if ((sharky_u8)C >= 0x20u && (sharky_u8)C <= 0x7Eu) {
      Out[OutIdx++] = NewWord ? SharkyAsciiUpper (C) : C;
      NewWord = (C == ' ') ? 1u : 0u;
    }
  }
  Out[OutIdx] = '\0';
}

/* Format Android Boot Image os_version bitfield (AOSP spec: major=(v>>25)&0x7F, minor=(v>>18)&0x7F).
 * Returns 1 if os_version carried a valid Android major version (1..99), 0 otherwise. */
static inline sharky_u32
SharkyFormatAndroidOsVersion (sharky_u32 OsVer, char *Out, sharky_u32 Cap)
{
  if (OsVer == 0u || Out == NULL || Cap < 12u) {
    return 0u;
  }
  sharky_u32 VerBits = (OsVer >> 11) & 0x1FFFFFu;
  sharky_u32 Major = (VerBits >> 14) & 0x7Fu;
  sharky_u32 Minor = (VerBits >> 7) & 0x7Fu;
  if (Major == 0u || Major > 99u) {
    return 0u;
  }
  const char *Pfx = "Android ";
  sharky_u32 p = 0u;
  while (Pfx[p] != '\0' && p + 1u < Cap) { Out[p] = Pfx[p]; p++; }
  if (Major >= 10u && p + 1u < Cap) { Out[p++] = (char)('0' + (Major / 10u)); }
  if (p + 1u < Cap) { Out[p++] = (char)('0' + (Major % 10u)); }
  if (Minor > 0u && Minor <= 9u && p + 3u < Cap) {
    Out[p++] = '.';
    Out[p++] = (char)('0' + Minor);
  }
  Out[p] = '\0';
  return 1u;
}

/* Extract the Windows OS Loader description (e.g. "Windows 11", "Windows 10") from a
 * raw Windows Registry Hive (\EFI\Microsoft\Boot\BCD) buffer.
 * Searches for UTF-16LE "Windows " strings while skipping generic "Windows Boot Manager" /
 * "Windows Boot Loader" / "Windows Memory Tester" / "Windows Recovery" helper entries.
 * Returns 1 if a specific Windows OS description was found, 0 otherwise. */
static inline sharky_u32
SharkyExtractBcdWindowsLabel (const sharky_u8 *Bcd, sharky_usize Len, char *Out, sharky_u32 Cap)
{
  if (Bcd == NULL || Len < 64u || Out == NULL || Cap < 16u) {
    return 0u;
  }
  /* Verify Windows Registry Hive magic "regf" */
  if (Bcd[0] != 'r' || Bcd[1] != 'e' || Bcd[2] != 'g' || Bcd[3] != 'f') {
    return 0u;
  }
  static const char kPfx[8] = { 'W','i','n','d','o','w','s',' ' };
  char Fallback[SHARKY_CFG_LABEL_CAP];
  Fallback[0] = '\0';

  for (sharky_usize Off = 4096u; Off + 18u <= Len; Off += 2u) {
    sharky_u32 Match = 1u;
    for (sharky_u32 k = 0u; k < 8u; k++) {
      if (Bcd[Off + k * 2u] != (sharky_u8)kPfx[k] || Bcd[Off + k * 2u + 1u] != 0u) {
        Match = 0u;
        break;
      }
    }
    if (!Match) { continue; }

    /* Decode null-terminated UTF-16LE ASCII string */
    char Cand[SHARKY_CFG_LABEL_CAP];
    sharky_u32 Clen = 0u;
    sharky_usize Pos = Off;
    sharky_u32 Valid = 1u;
    while (Pos + 1u < Len && Clen + 1u < SHARKY_CFG_LABEL_CAP) {
      sharky_u16 Ch = (sharky_u16)Bcd[Pos] | ((sharky_u16)Bcd[Pos + 1u] << 8);
      Pos += 2u;
      if (Ch == 0u) { break; }
      if (Ch < 0x20u || Ch > 0x7Eu) { Valid = 0u; break; }
      Cand[Clen++] = (char)Ch;
    }
    Cand[Clen] = '\0';
    if (!Valid || Clen < 9u) { continue; }
    /* Skip non-OS BCD descriptions */
    if (SharkyStrCaseContains (Cand, "Boot Manager") ||
        SharkyStrCaseContains (Cand, "Boot Loader") ||
        SharkyStrCaseContains (Cand, "Memory") ||
        SharkyStrCaseContains (Cand, "Resume") ||
        SharkyStrCaseContains (Cand, "Recovery") ||
        SharkyStrCaseContains (Cand, "Debugger") ||
        SharkyStrCaseContains (Cand, "EMS") ||
        SharkyStrCaseContains (Cand, "Setup")) {
      continue;
    }
    /* Prefer versioned Windows OS labels like "Windows 11" or "Windows 10" immediately */
    if (Cand[8] >= '0' && Cand[8] <= '9') {
      SharkyStrCopy (Out, Cap, Cand);
      return 1u;
    }
    if (Fallback[0] == '\0') {
      SharkyStrCopy (Fallback, sizeof (Fallback), Cand);
    }
  }
  if (Fallback[0] != '\0') {
    SharkyStrCopy (Out, Cap, Fallback);
    return 1u;
  }
  return 0u;
}

/* Parse a Boot Loader Specification (\loader\entries\*.conf) text buffer for `title` and optional `efi`. */
static inline void
SharkyParseBlsEntryConf (
  const char *Data,
  sharky_usize Len,
  char *OutTitle, sharky_u32 TitleCap,
  char *OutEfi,   sharky_u32 EfiCap
  )
{
  if (OutTitle != NULL && TitleCap > 0u) { OutTitle[0] = '\0'; }
  if (OutEfi != NULL && EfiCap > 0u)     { OutEfi[0] = '\0'; }
  if (Data == NULL || Len == 0u) { return; }

  sharky_usize Pos = 0u;
  while (Pos < Len) {
    sharky_usize LineStart = Pos;
    while (Pos < Len && Data[Pos] != '\n') { Pos++; }
    sharky_usize LineEnd = Pos;
    if (Pos < Len && Data[Pos] == '\n') { Pos++; }

    while (LineStart < LineEnd && (Data[LineStart] == ' ' || Data[LineStart] == '\t')) { LineStart++; }
    if (LineStart >= LineEnd || Data[LineStart] == '#') { continue; }

    sharky_usize KeyEnd = LineStart;
    while (KeyEnd < LineEnd && Data[KeyEnd] != ' ' && Data[KeyEnd] != '\t') { KeyEnd++; }
    sharky_usize KeyLen = KeyEnd - LineStart;
    if (KeyLen == 5u &&
        SharkyAsciiLower (Data[LineStart + 0u]) == 't' &&
        SharkyAsciiLower (Data[LineStart + 1u]) == 'i' &&
        SharkyAsciiLower (Data[LineStart + 2u]) == 't' &&
        SharkyAsciiLower (Data[LineStart + 3u]) == 'l' &&
        SharkyAsciiLower (Data[LineStart + 4u]) == 'e') {
      if (OutTitle != NULL && OutTitle[0] == '\0') {
        SharkyTrimSlice (Data, KeyEnd, LineEnd, OutTitle, TitleCap);
      }
    } else if (KeyLen == 3u &&
               SharkyAsciiLower (Data[LineStart + 0u]) == 'e' &&
               SharkyAsciiLower (Data[LineStart + 1u]) == 'f' &&
               SharkyAsciiLower (Data[LineStart + 2u]) == 'i') {
      if (OutEfi != NULL && OutEfi[0] == '\0') {
        SharkyTrimSlice (Data, KeyEnd, LineEnd, OutEfi, EfiCap);
        /* Convert forward slashes to UEFI backslashes */
        for (sharky_u32 k = 0u; OutEfi[k] != '\0'; k++) {
          if (OutEfi[k] == '/') { OutEfi[k] = '\\'; }
        }
      }
    }
  }
}

/* Parse optional \sharky-boot.cfg UTF-8/ASCII text into SHARKY_BOOT_CFG. */
static inline void
SharkyInitBootCfg (SHARKY_BOOT_CFG *Cfg)
{
  if (Cfg == NULL) { return; }
  Cfg->TimeoutSec = 5u;
  Cfg->HasTimeout = 0u;
  Cfg->Lang = SHARKY_LANG_ZH;
  Cfg->HasLang = 0u;
  Cfg->RememberLast = 0u;
  Cfg->Title[0] = '\0';
  Cfg->DefaultMatch[0] = '\0';
  Cfg->OnceMatch[0] = '\0';
  Cfg->WindowsLabel[0] = '\0';
  Cfg->MacOsLabel[0] = '\0';
  Cfg->AndroidLabel[0] = '\0';
  Cfg->HarmonyOsLabel[0] = '\0';
  Cfg->SlotALabel[0] = '\0';
  Cfg->SlotBLabel[0] = '\0';
  Cfg->FastbootLabel[0] = '\0';
  Cfg->CustomCount = 0u;
  for (sharky_u32 i = 0u; i < SHARKY_CFG_MAX_CUSTOM; i++) {
    Cfg->Custom[i].Label[0] = '\0';
    Cfg->Custom[i].EfiPath[0] = '\0';
  }
}

static inline void
SharkyParseBootCfg (const char *Data, sharky_usize Len, SHARKY_BOOT_CFG *Cfg)
{
  if (Data == NULL || Len == 0u || Cfg == NULL) { return; }

  sharky_usize Pos = 0u;
  /* Skip optional UTF-8 BOM */
  if (Len >= 3u && (sharky_u8)Data[0] == 0xEFu && (sharky_u8)Data[1] == 0xBBu && (sharky_u8)Data[2] == 0xBFu) {
    Pos = 3u;
  }
  while (Pos < Len) {
    sharky_usize LineStart = Pos;
    while (Pos < Len && Data[Pos] != '\n') { Pos++; }
    sharky_usize LineEnd = Pos;
    if (Pos < Len && Data[Pos] == '\n') { Pos++; }

    while (LineStart < LineEnd && (Data[LineStart] == ' ' || Data[LineStart] == '\t')) { LineStart++; }
    if (LineStart >= LineEnd || Data[LineStart] == '#' || Data[LineStart] == ';') { continue; }

    sharky_usize Eq = LineStart;
    while (Eq < LineEnd && Data[Eq] != '=') { Eq++; }
    if (Eq >= LineEnd) { continue; }

    char Key[32];
    char Val[SHARKY_CFG_TITLE_CAP + SHARKY_CFG_PATH_CAP + 4u];
    SharkyTrimSlice (Data, LineStart, Eq, Key, sizeof (Key));
    SharkyTrimSlice (Data, Eq + 1u, LineEnd, Val, sizeof (Val));
    if (Key[0] == '\0' || Val[0] == '\0') { continue; }

    if (SharkyStrCaseEq (Key, "timeout")) {
      sharky_u32 Sec = 0u;
      sharky_u32 Ok = 1u;
      for (sharky_u32 i = 0u; Val[i] != '\0'; i++) {
        if (Val[i] < '0' || Val[i] > '9') { Ok = 0u; break; }
        Sec = Sec * 10u + (sharky_u32)(Val[i] - '0');
        if (Sec > 60u) { Sec = 60u; break; }
      }
      if (Ok) {
        Cfg->TimeoutSec = Sec;
        Cfg->HasTimeout = 1u;
      }
    } else if (SharkyStrCaseEq (Key, "lang") || SharkyStrCaseEq (Key, "language")) {
      if (SharkyStrCaseEq (Val, "en") || SharkyStrCaseEq (Val, "en-us") || SharkyStrCaseEq (Val, "english")) {
        Cfg->Lang = SHARKY_LANG_EN;
        Cfg->HasLang = 1u;
      } else if (SharkyStrCaseEq (Val, "zh") || SharkyStrCaseEq (Val, "zh-cn") || SharkyStrCaseEq (Val, "chinese")) {
        Cfg->Lang = SHARKY_LANG_ZH;
        Cfg->HasLang = 1u;
      }
    } else if (SharkyStrCaseEq (Key, "remember_last")) {
      Cfg->RememberLast = (SharkyStrCaseEq (Val, "1") || SharkyStrCaseEq (Val, "true") || SharkyStrCaseEq (Val, "yes")) ? 1u : 0u;
    } else if (SharkyStrCaseEq (Key, "title")) {
      SharkyStrCopy (Cfg->Title, sizeof (Cfg->Title), Val);
    } else if (SharkyStrCaseEq (Key, "once") || SharkyStrCaseEq (Key, "boot_once")) {
      SharkyStrCopy (Cfg->OnceMatch, sizeof (Cfg->OnceMatch), Val);
    } else if (SharkyStrCaseEq (Key, "default")) {
      SharkyStrCopy (Cfg->DefaultMatch, sizeof (Cfg->DefaultMatch), Val);
    } else if (SharkyStrCaseEq (Key, "windows_label")) {
      SharkyStrCopy (Cfg->WindowsLabel, sizeof (Cfg->WindowsLabel), Val);
    } else if (SharkyStrCaseEq (Key, "macos_label") || SharkyStrCaseEq (Key, "darwin_label")) {
      SharkyStrCopy (Cfg->MacOsLabel, sizeof (Cfg->MacOsLabel), Val);
    } else if (SharkyStrCaseEq (Key, "android_label") || SharkyStrCaseEq (Key, "hyperos_label")) {
      SharkyStrCopy (Cfg->AndroidLabel, sizeof (Cfg->AndroidLabel), Val);
    } else if (SharkyStrCaseEq (Key, "harmonyos_label") || SharkyStrCaseEq (Key, "hmos_label")) {
      SharkyStrCopy (Cfg->HarmonyOsLabel, sizeof (Cfg->HarmonyOsLabel), Val);
    } else if (SharkyStrCaseEq (Key, "slot_a_label")) {
      SharkyStrCopy (Cfg->SlotALabel, sizeof (Cfg->SlotALabel), Val);
    } else if (SharkyStrCaseEq (Key, "slot_b_label")) {
      SharkyStrCopy (Cfg->SlotBLabel, sizeof (Cfg->SlotBLabel), Val);
    } else if (SharkyStrCaseEq (Key, "fastboot_label")) {
      SharkyStrCopy (Cfg->FastbootLabel, sizeof (Cfg->FastbootLabel), Val);
    } else if (SharkyStrCaseEq (Key, "entry") && Cfg->CustomCount < SHARKY_CFG_MAX_CUSTOM) {
      /* Format: entry = Display Label | \EFI\Vendor\loader.efi */
      sharky_usize Bar = 0u;
      sharky_usize VLen = SharkyStrLen (Val);
      while (Bar < VLen && Val[Bar] != '|') { Bar++; }
      if (Bar > 0u && Bar + 1u < VLen) {
        SHARKY_CFG_CUSTOM_ENTRY *E = &Cfg->Custom[Cfg->CustomCount];
        SharkyTrimSlice (Val, 0u, Bar, E->Label, sizeof (E->Label));
        SharkyTrimSlice (Val, Bar + 1u, VLen, E->EfiPath, sizeof (E->EfiPath));
        for (sharky_u32 k = 0u; E->EfiPath[k] != '\0'; k++) {
          if (E->EfiPath[k] == '/') { E->EfiPath[k] = '\\'; }
        }
        if (E->Label[0] != '\0' && E->EfiPath[0] != '\0') {
          Cfg->CustomCount++;
        }
      }
    }
  }
}

static inline void
SharkyAppendStr (char *Out, sharky_usize Cap, sharky_usize *Pos, const char *S)
{
  if (Out == NULL || Pos == NULL || S == NULL) { return; }
  while (*S != '\0' && (*Pos + 1u) < Cap) {
    Out[(*Pos)++] = *S++;
  }
  if (*Pos < Cap) {
    Out[*Pos] = '\0';
  }
}

static inline void
SharkyAppendU32 (char *Out, sharky_usize Cap, sharky_usize *Pos, sharky_u32 Val)
{
  char Tmp[16];
  sharky_u32 N = 0u;
  if (Val == 0u) {
    Tmp[N++] = '0';
  } else {
    while (Val > 0u && N < sizeof (Tmp)) {
      Tmp[N++] = (char)('0' + (Val % 10u));
      Val /= 10u;
    }
  }
  while (N > 0u && (*Pos + 1u) < Cap) {
    Out[(*Pos)++] = Tmp[--N];
  }
  if (*Pos < Cap) {
    Out[*Pos] = '\0';
  }
}

/* Serialize SHARKY_BOOT_CFG cleanly back to \sharky-boot.cfg UTF-8 text.
 * Returns number of bytes written (excluding NUL terminator). */
static inline sharky_usize
SharkyFormatBootCfg (const SHARKY_BOOT_CFG *Cfg, char *Out, sharky_usize Cap)
{
  if (Cfg == NULL || Out == NULL || Cap < 16u) {
    return 0u;
  }
  sharky_usize Pos = 0u;
  Out[0] = '\0';

  SharkyAppendStr (Out, Cap, &Pos, "# Sharky Boot Menu configuration (Xiaomi Pad 6S Pro / sheng)\n");
  if (Cfg->DefaultMatch[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "default=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->DefaultMatch);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  SharkyAppendStr (Out, Cap, &Pos, "timeout=");
  SharkyAppendU32 (Out, Cap, &Pos, (Cfg->TimeoutSec > 60u) ? 60u : Cfg->TimeoutSec);
  SharkyAppendStr (Out, Cap, &Pos, "\n");
  SharkyAppendStr (Out, Cap, &Pos, "lang=");
  SharkyAppendStr (Out, Cap, &Pos, (Cfg->Lang == SHARKY_LANG_EN) ? "en\n" : "zh\n");
  SharkyAppendStr (Out, Cap, &Pos, "remember_last=");
  SharkyAppendStr (Out, Cap, &Pos, Cfg->RememberLast ? "1\n" : "0\n");
  if (Cfg->OnceMatch[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "once=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->OnceMatch);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->Title[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "title=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->Title);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->WindowsLabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "windows_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->WindowsLabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->MacOsLabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "macos_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->MacOsLabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->AndroidLabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "android_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->AndroidLabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->HarmonyOsLabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "harmonyos_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->HarmonyOsLabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->SlotALabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "slot_a_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->SlotALabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->SlotBLabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "slot_b_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->SlotBLabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  if (Cfg->FastbootLabel[0] != '\0') {
    SharkyAppendStr (Out, Cap, &Pos, "fastboot_label=");
    SharkyAppendStr (Out, Cap, &Pos, Cfg->FastbootLabel);
    SharkyAppendStr (Out, Cap, &Pos, "\n");
  }
  for (sharky_u32 i = 0u; i < Cfg->CustomCount && i < SHARKY_CFG_MAX_CUSTOM; i++) {
    if (Cfg->Custom[i].Label[0] != '\0' && Cfg->Custom[i].EfiPath[0] != '\0') {
      SharkyAppendStr (Out, Cap, &Pos, "entry=");
      SharkyAppendStr (Out, Cap, &Pos, Cfg->Custom[i].Label);
      SharkyAppendStr (Out, Cap, &Pos, " | ");
      SharkyAppendStr (Out, Cap, &Pos, Cfg->Custom[i].EfiPath);
      SharkyAppendStr (Out, Cap, &Pos, "\n");
    }
  }
  return Pos;
}

/* ---------- Minimal Zero-Heap Parser for \EFI\UniXNU\unixnu.toml ---------- */

typedef struct {
  sharky_u32 Valid;
  char       Id[SHARKY_CFG_LABEL_CAP];
  char       Title[SHARKY_CFG_LABEL_CAP];
  char       KernelPath[SHARKY_CFG_PATH_CAP];  /* Normalized absolute UEFI path (\EFI\UniXNU\...) */
  char       InitrdPath[SHARKY_CFG_PATH_CAP];  /* Normalized absolute UEFI path or empty */
  char       Args[SHARKY_UNIXNU_ARGS_CAP];
} SHARKY_UNIXNU_ENTRY;

static inline void
SharkyNormalizeUniXnuPath (const char *RelOrAbs, char *Out, sharky_u32 Cap)
{
  if (Out == NULL || Cap == 0u) { return; }
  Out[0] = '\0';
  if (RelOrAbs == NULL || RelOrAbs[0] == '\0') { return; }

  char Clean[SHARKY_CFG_PATH_CAP];
  sharky_u32 n = 0u;
  for (sharky_u32 i = 0u; RelOrAbs[i] != '\0' && n + 1u < sizeof (Clean); i++) {
    char c = RelOrAbs[i];
    Clean[n++] = (c == '/') ? '\\' : c;
  }
  Clean[n] = '\0';

  sharky_usize Pos = 0u;
  if (Clean[0] == '\\') {
    SharkyAppendStr (Out, Cap, &Pos, Clean);
  } else {
    SharkyAppendStr (Out, Cap, &Pos, "\\EFI\\UniXNU\\");
    SharkyAppendStr (Out, Cap, &Pos, Clean);
  }
}

/* Strip trailing inline # comment outside quotes and unquote a TOML string value. */
static inline void
SharkyTrimTomlValue (const char *Buf, sharky_usize Start, sharky_usize End, char *Out, sharky_u32 Cap)
{
  if (Out == NULL || Cap == 0u) { return; }
  Out[0] = '\0';
  while (Start < End && (Buf[Start] == ' ' || Buf[Start] == '\t' || Buf[Start] == '\r')) { Start++; }
  if (Start >= End) { return; }

  if (Buf[Start] == '"' || Buf[Start] == '\'') {
    char Quote = Buf[Start++];
    sharky_u32 OutIdx = 0u;
    while (Start < End && Buf[Start] != Quote && OutIdx + 1u < Cap) {
      if (Quote == '"' && Buf[Start] == '\\' && Start + 1u < End) {
        Start++;
      }
      sharky_u8 Ch = (sharky_u8)Buf[Start++];
      if (Ch >= 0x20u && Ch != 0x7Fu) {
        Out[OutIdx++] = (char)Ch;
      }
    }
    Out[OutIdx] = '\0';
    return;
  }

  /* Unquoted scalar: strip from first '#' comment */
  sharky_usize Stop = Start;
  while (Stop < End && Buf[Stop] != '#') { Stop++; }
  SharkyTrimSlice (Buf, Start, Stop, Out, Cap);
}

/* Parse \EFI\UniXNU\unixnu.toml and extract the active type="xnu" entry
 * (preferring [boot] default="<id>", otherwise the first type="xnu" entry).
 * Returns 1 if a valid XNU entry with non-empty path was found, 0 otherwise. */
static inline sharky_u32
SharkyParseUniXnuToml (const char *Data, sharky_usize Len, SHARKY_UNIXNU_ENTRY *Out)
{
  if (Out == NULL) { return 0u; }
  Out->Valid = 0u;
  Out->Id[0] = '\0';
  Out->Title[0] = '\0';
  Out->KernelPath[0] = '\0';
  Out->InitrdPath[0] = '\0';
  Out->Args[0] = '\0';
  if (Data == NULL || Len == 0u) { return 0u; }

  char DefaultId[SHARKY_CFG_LABEL_CAP];
  DefaultId[0] = '\0';

  /* Section: 0=root, 1=[boot], 2=[[entry]], 3=other */
  sharky_u32 Section = 0u;
  sharky_u32 MatchedDefault = 0u;

  SHARKY_UNIXNU_ENTRY Cur;
  char CurType[32];
  Cur.Valid = 0u;
  Cur.Id[0] = '\0';
  Cur.Title[0] = '\0';
  Cur.KernelPath[0] = '\0';
  Cur.InitrdPath[0] = '\0';
  Cur.Args[0] = '\0';
  CurType[0] = '\0';

  sharky_usize Pos = 0u;
  if (Len >= 3u && (sharky_u8)Data[0] == 0xEFu && (sharky_u8)Data[1] == 0xBBu && (sharky_u8)Data[2] == 0xBFu) {
    Pos = 3u;
  }

  for (sharky_u32 Pass = 0u; Pass < 2u; Pass++) {
    /* Pass 0: lines loop; Pass 1: flush final [[entry]] */
    if (Pass == 1u) {
      if (Section == 2u && SharkyStrCaseEq (CurType, "xnu") && Cur.KernelPath[0] != '\0') {
        sharky_u32 IsDef = (DefaultId[0] != '\0' && SharkyStrCaseEq (Cur.Id, DefaultId)) ? 1u : 0u;
        if (!Out->Valid || (IsDef && !MatchedDefault)) {
          *Out = Cur;
          Out->Valid = 1u;
          if (IsDef) { MatchedDefault = 1u; }
        }
      }
      break;
    }

    while (Pos < Len) {
      sharky_usize LineStart = Pos;
      while (Pos < Len && Data[Pos] != '\n') { Pos++; }
      sharky_usize LineEnd = Pos;
      if (Pos < Len && Data[Pos] == '\n') { Pos++; }

      while (LineStart < LineEnd && (Data[LineStart] == ' ' || Data[LineStart] == '\t' || Data[LineStart] == '\r')) {
        LineStart++;
      }
      while (LineEnd > LineStart && (Data[LineEnd - 1u] == ' ' || Data[LineEnd - 1u] == '\t' || Data[LineEnd - 1u] == '\r')) {
        LineEnd--;
      }
      if (LineStart >= LineEnd || Data[LineStart] == '#') { continue; }

      if (Data[LineStart] == '[') {
        /* Flush previous [[entry]] before switching section */
        if (Section == 2u && SharkyStrCaseEq (CurType, "xnu") && Cur.KernelPath[0] != '\0') {
          sharky_u32 IsDef = (DefaultId[0] != '\0' && SharkyStrCaseEq (Cur.Id, DefaultId)) ? 1u : 0u;
          if (!Out->Valid || (IsDef && !MatchedDefault)) {
            *Out = Cur;
            Out->Valid = 1u;
            if (IsDef) { MatchedDefault = 1u; }
          }
        }
        char SecHdr[48];
        SharkyTrimSlice (Data, LineStart, LineEnd, SecHdr, sizeof (SecHdr));
        if (SharkyStrCaseEq (SecHdr, "[boot]")) {
          Section = 1u;
        } else if (SharkyStrCaseEq (SecHdr, "[[entry]]")) {
          Section = 2u;
          Cur.Valid = 0u;
          Cur.Id[0] = '\0';
          Cur.Title[0] = '\0';
          Cur.KernelPath[0] = '\0';
          Cur.InitrdPath[0] = '\0';
          Cur.Args[0] = '\0';
          CurType[0] = '\0';
        } else {
          Section = 3u;
        }
        continue;
      }

      sharky_usize Eq = LineStart;
      while (Eq < LineEnd && Data[Eq] != '=') { Eq++; }
      if (Eq >= LineEnd) { continue; }

      char Key[32];
      SharkyTrimSlice (Data, LineStart, Eq, Key, sizeof (Key));
      if (Key[0] == '\0') { continue; }

      if (Section == 1u && SharkyStrCaseEq (Key, "default")) {
        SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, DefaultId, sizeof (DefaultId));
      } else if (Section == 2u) {
        if (SharkyStrCaseEq (Key, "id")) {
          SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, Cur.Id, sizeof (Cur.Id));
        } else if (SharkyStrCaseEq (Key, "title")) {
          SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, Cur.Title, sizeof (Cur.Title));
        } else if (SharkyStrCaseEq (Key, "type")) {
          SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, CurType, sizeof (CurType));
        } else if (SharkyStrCaseEq (Key, "path")) {
          char RawPath[SHARKY_CFG_PATH_CAP];
          SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, RawPath, sizeof (RawPath));
          SharkyNormalizeUniXnuPath (RawPath, Cur.KernelPath, sizeof (Cur.KernelPath));
        } else if (SharkyStrCaseEq (Key, "initrd")) {
          char RawInitrd[SHARKY_CFG_PATH_CAP];
          SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, RawInitrd, sizeof (RawInitrd));
          SharkyNormalizeUniXnuPath (RawInitrd, Cur.InitrdPath, sizeof (Cur.InitrdPath));
        } else if (SharkyStrCaseEq (Key, "args")) {
          SharkyTrimTomlValue (Data, Eq + 1u, LineEnd, Cur.Args, sizeof (Cur.Args));
        }
      }
    }
  }

  return Out->Valid;
}

#endif /* SHARKY_BOOT_CONFIG_H */
