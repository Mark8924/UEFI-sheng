// SPDX-License-Identifier: MIT
// SharkyLinuxBoot.h — Portable, zero-heap, zero-EDK2-dependency ARM64 Linux
// Image validator and in-place big-endian FDT v17 initrd patcher for direct
// Slot-A UEFI boot of HarmonyOS 7 (GKI 5.15.178) on Xiaomi Pad 6S Pro (sheng).
#ifndef SHARKY_LINUX_BOOT_H
#define SHARKY_LINUX_BOOT_H

#ifndef SHARKY_TYPES_DEFINED
#define SHARKY_TYPES_DEFINED
#if defined(SHARKY_UEFI_TYPES)
typedef UINT8   sharky_u8;
typedef UINT16  sharky_u16;
typedef UINT32  sharky_u32;
typedef UINT64  sharky_u64;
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
typedef int32_t  sharky_i32;
typedef int64_t  sharky_i64;
typedef size_t   sharky_usize;
#endif
#endif

#define SHARKY_ARM64_ALIGN_2MB        0x200000ULL
#define SHARKY_ARM64_MAX_TEXT_OFFSET  0x10000000ULL
#define SHARKY_ARM64_MAX_ALLOC_SIZE   (256ULL << 20)

#define SHARKY_FDT_MAGIC              0xD00DFEEDU
#define SHARKY_FDT_BEGIN_NODE         0x00000001U
#define SHARKY_FDT_END_NODE           0x00000002U
#define SHARKY_FDT_PROP               0x00000003U
#define SHARKY_FDT_NOP                0x00000004U
#define SHARKY_FDT_END                0x00000009U

typedef struct {
  sharky_u64 TextOffset;
  sharky_u64 ImageSize;
  sharky_u64 Flags;
  sharky_u64 AllocSize;
} SHARKY_ARM64_IMAGE_INFO;

static inline sharky_u32
SharkyLinReadLe32 (const sharky_u8 *P)
{
  return (sharky_u32)P[0]
       | ((sharky_u32)P[1] << 8)
       | ((sharky_u32)P[2] << 16)
       | ((sharky_u32)P[3] << 24);
}

static inline sharky_u64
SharkyLinReadLe64 (const sharky_u8 *P)
{
  return (sharky_u64)SharkyLinReadLe32 (P)
       | ((sharky_u64)SharkyLinReadLe32 (P + 4) << 32);
}

static inline sharky_u32
SharkyLinReadBe32 (const sharky_u8 *P)
{
  return ((sharky_u32)P[0] << 24)
       | ((sharky_u32)P[1] << 16)
       | ((sharky_u32)P[2] << 8)
       | (sharky_u32)P[3];
}

static inline void
SharkyLinWriteBe32 (sharky_u8 *P, sharky_u32 V)
{
  P[0] = (sharky_u8)((V >> 24) & 0xFFU);
  P[1] = (sharky_u8)((V >> 16) & 0xFFU);
  P[2] = (sharky_u8)((V >> 8) & 0xFFU);
  P[3] = (sharky_u8)(V & 0xFFU);
}

static inline void
SharkyLinWriteBe64 (sharky_u8 *P, sharky_u64 V)
{
  SharkyLinWriteBe32 (P, (sharky_u32)(V >> 32));
  SharkyLinWriteBe32 (P + 4, (sharky_u32)(V & 0xFFFFFFFFULL));
}

static inline sharky_u32
SharkyLinStrEq (const char *A, const char *B)
{
  if (A == NULL || B == NULL) {
    return 0u;
  }
  sharky_usize i = 0u;
  while (A[i] != '\0' && B[i] != '\0') {
    if (A[i] != B[i]) {
      return 0u;
    }
    i++;
  }
  return (A[i] == '\0' && B[i] == '\0') ? 1u : 0u;
}

static inline sharky_u32
SharkyValidateArm64Image (
  const sharky_u8        *Buf,
  sharky_usize            Len,
  SHARKY_ARM64_IMAGE_INFO *Out
  )
{
  if (Buf == NULL || Len < 64u) {
    return 0u;
  }
  /* ARM64 Linux Image magic "ARM\x64" at offset 0x38 */
  if (Buf[0x38] != 'A' || Buf[0x39] != 'R' || Buf[0x3A] != 'M' || Buf[0x3B] != 0x64u) {
    return 0u;
  }
  sharky_u64 TextOffset = SharkyLinReadLe64 (Buf + 0x08);
  sharky_u64 ImageSize  = SharkyLinReadLe64 (Buf + 0x10);
  sharky_u64 Flags      = SharkyLinReadLe64 (Buf + 0x18);

  if (TextOffset > SHARKY_ARM64_MAX_TEXT_OFFSET) {
    return 0u;
  }

  sharky_u64 Span = (ImageSize != 0ULL && ImageSize > (sharky_u64)Len) ? ImageSize : (sharky_u64)Len;
  /* Guard overflow before adding 2 MiB alignment rounding */
  if (Span > SHARKY_ARM64_MAX_ALLOC_SIZE) {
    return 0u;
  }
  sharky_u64 AllocSize = (Span + (SHARKY_ARM64_ALIGN_2MB - 1ULL)) & ~(SHARKY_ARM64_ALIGN_2MB - 1ULL);
  if (AllocSize == 0ULL || AllocSize > SHARKY_ARM64_MAX_ALLOC_SIZE) {
    return 0u;
  }

  if (Out != NULL) {
    Out->TextOffset = TextOffset;
    Out->ImageSize  = ImageSize;
    Out->Flags      = Flags;
    Out->AllocSize  = AllocSize;
  }
  return 1u;
}

static inline sharky_u32
SharkyCheckFdtHeader (
  const sharky_u8 *Fdt,
  sharky_usize     FdtSize,
  sharky_u32      *OutTotalSize
  )
{
  if (Fdt == NULL || FdtSize < 40u) {
    return 0u;
  }
  sharky_u32 Magic      = SharkyLinReadBe32 (Fdt + 0);
  sharky_u32 TotalSize  = SharkyLinReadBe32 (Fdt + 4);
  sharky_u32 OffStruct  = SharkyLinReadBe32 (Fdt + 8);
  sharky_u32 OffStrings = SharkyLinReadBe32 (Fdt + 12);
  sharky_u32 Version    = SharkyLinReadBe32 (Fdt + 20);
  sharky_u32 SizeStr    = SharkyLinReadBe32 (Fdt + 32);
  sharky_u32 SizeStruct = SharkyLinReadBe32 (Fdt + 36);

  if (Magic != SHARKY_FDT_MAGIC || Version < 16u || TotalSize < 40u || (sharky_usize)TotalSize > FdtSize) {
    return 0u;
  }
  if ((OffStruct & 3u) != 0u || OffStruct < 40u || OffStruct > TotalSize ||
      SizeStruct > TotalSize - OffStruct) {
    return 0u;
  }
  if (OffStrings < 40u || OffStrings > TotalSize || SizeStr > TotalSize - OffStrings) {
    return 0u;
  }
  if (OutTotalSize != NULL) {
    *OutTotalSize = TotalSize;
  }
  return 1u;
}

/* Overwrite /chosen/linux,initrd-start and /chosen/linux,initrd-end in-place.
 * Returns bitmask: bit 0 = start patched, bit 1 = end patched (3 = both OK). */
static inline sharky_u32
SharkyPatchFdtInitrdInPlace (
  sharky_u8   *Fdt,
  sharky_usize FdtSize,
  sharky_u64   InitrdStart,
  sharky_u64   InitrdEnd
  )
{
  sharky_u32 TotalSize = 0u;
  if (!SharkyCheckFdtHeader (Fdt, FdtSize, &TotalSize)) {
    return 0u;
  }
  sharky_u32 OffStruct  = SharkyLinReadBe32 (Fdt + 8);
  sharky_u32 OffStrings = SharkyLinReadBe32 (Fdt + 12);
  sharky_u32 SizeStr    = SharkyLinReadBe32 (Fdt + 32);
  sharky_u32 SizeStruct = SharkyLinReadBe32 (Fdt + 36);

  sharky_usize Pos = (sharky_usize)OffStruct;
  sharky_usize End = (sharky_usize)OffStruct + (sharky_usize)SizeStruct;
  sharky_usize StrBase = (sharky_usize)OffStrings;
  sharky_usize StrEnd  = (sharky_usize)OffStrings + (sharky_usize)SizeStr;

  sharky_i32 Depth = 0;
  sharky_u32 InChosen = 0u;
  sharky_u32 Mask = 0u;

  while (Pos + 4u <= End) {
    sharky_u32 Token = SharkyLinReadBe32 (Fdt + Pos);
    Pos += 4u;

    if (Token == SHARKY_FDT_BEGIN_NODE) {
      sharky_usize NameStart = Pos;
      while (Pos < End && Fdt[Pos] != 0u) {
        Pos++;
      }
      if (Pos >= End) {
        return 0u;
      }
      const char *NodeName = (const char *)(Fdt + NameStart);
      Pos++; /* consume NUL */
      Pos = (Pos + 3u) & ~(sharky_usize)3u;
      if (Pos > End) {
        return 0u;
      }
      Depth++;
      if (Depth == 2 && SharkyLinStrEq (NodeName, "chosen")) {
        InChosen = 1u;
      } else if (Depth == 2) {
        InChosen = 0u;
      }
    } else if (Token == SHARKY_FDT_END_NODE) {
      if (Depth <= 0) {
        return 0u;
      }
      if (Depth == 2) {
        InChosen = 0u;
      }
      Depth--;
    } else if (Token == SHARKY_FDT_PROP) {
      if (Pos + 8u > End) {
        return 0u;
      }
      sharky_u32 PropLen = SharkyLinReadBe32 (Fdt + Pos);
      sharky_u32 NameOff = SharkyLinReadBe32 (Fdt + Pos + 4u);
      Pos += 8u;
      sharky_usize ValPos = Pos;
      sharky_usize PaddedLen = ((sharky_usize)PropLen + 3u) & ~(sharky_usize)3u;
      if (PaddedLen > End - Pos) {
        return 0u;
      }
      Pos += PaddedLen;

      if (InChosen && Depth == 2 && NameOff < SizeStr) {
        sharky_usize NamePos = StrBase + (sharky_usize)NameOff;
        sharky_usize Scan = NamePos;
        while (Scan < StrEnd && Fdt[Scan] != 0u) {
          Scan++;
        }
        if (Scan >= StrEnd) {
          return 0u;
        }
        const char *PropName = (const char *)(Fdt + NamePos);
        sharky_u32 IsStart = SharkyLinStrEq (PropName, "linux,initrd-start");
        sharky_u32 IsEnd   = SharkyLinStrEq (PropName, "linux,initrd-end");
        if (IsStart || IsEnd) {
          sharky_u64 Val = IsStart ? InitrdStart : InitrdEnd;
          if (PropLen == 8u) {
            SharkyLinWriteBe64 (Fdt + ValPos, Val);
            Mask |= IsStart ? 1u : 2u;
          } else if (PropLen == 4u) {
            if (Val > 0xFFFFFFFFULL) {
              return 0u;
            }
            SharkyLinWriteBe32 (Fdt + ValPos, (sharky_u32)Val);
            Mask |= IsStart ? 1u : 2u;
          } else {
            return 0u;
          }
        }
      }
    } else if (Token == SHARKY_FDT_NOP) {
      continue;
    } else if (Token == SHARKY_FDT_END) {
      break;
    } else {
      return 0u;
    }
  }

  return Mask;
}

#endif /* SHARKY_LINUX_BOOT_H */
