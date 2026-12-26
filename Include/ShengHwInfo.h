// SPDX-License-Identifier: MIT
// ShengHwInfo.h — Portable SEC->DXE hardware summary block & SKU formatting helpers
// for Xiaomi Pad 6S Pro (sheng, SM8550: 8/12/16/24 GB RAM, 256/512 GB/1 TB UFS 4.0).
//
// Zero EDK2 dependencies so SEC (MemoryMapLib/ShengPlatformSecLib), DXE
// (ShengAutoBoot.c), and host ASan/UBSan tests share identical definitions.
#ifndef SHENG_HW_INFO_H
#define SHENG_HW_INFO_H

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

/* Tail 4 KiB of the 32 KiB RtData "Log Buffer" region (0xA7605000..0xA760CFFF).
 * FrameBufferSerialPortLib uses [0xA7605000, 0xA760C000) (0x7000 bytes), leaving
 * [0xA760C000, 0xA760D000) permanently mapped and untouched across SEC and DXE. */
#define SHENG_HW_INFO_PA      0xA760C000ULL
#define SHENG_HW_INFO_MAGIC   0x314D4853U /* "SHM1" LE */
#define SHENG_HW_INFO_VERSION 1U

typedef enum {
  ShengMemSrcStatic = 0,
  ShengMemSrcSmem   = 1,
  ShengMemSrcFdt    = 2
} SHENG_MEM_SOURCE;

typedef struct {
  sharky_u32 Magic;
  sharky_u32 Version;
  sharky_u32 Source;          /* SHENG_MEM_SOURCE */
  sharky_u32 FdtFailCode;     /* 0 if FDT succeeded, else stage code 1..20 */
  sharky_u32 SmemFailCode;    /* 0 if SMEM succeeded or unused, else stage code */
  sharky_u32 DescriptorCount; /* Final GetMemoryMap() descriptor count (<128) */
  sharky_u64 TotalDramBytes;  /* Physical DDR sum derived from FDT/SMEM/static */
  sharky_u64 UsableConvBytes; /* Total Conv SYS_MEM bytes handed to UEFI/OS */
  sharky_u64 HighBankTop;     /* Uppermost DRAM physical address (e.g. 0xB00000000, 0xC00000000) */
} SHENG_MEM_SUMMARY;

/* Round physical DRAM byte count to nominal Xiaomi Pad 6S Pro RAM SKU (GB). */
static inline sharky_u32
ShengNominalRamGb (sharky_u64 TotalDramBytes)
{
  sharky_u64 Gib = (TotalDramBytes + (512ULL << 20)) >> 30;
  if (Gib >= 20ULL) { return 24U; }
  if (Gib >= 14ULL) { return 16U; }
  if (Gib >= 10ULL) { return 12U; }
  if (Gib >= 6ULL)  { return 8U;  }
  return (Gib > 0ULL) ? (sharky_u32)Gib : 8U;
}

/* Round raw UFS LUN 0 byte count to nominal storage SKU in GB (256 / 512 / 1024). */
static inline sharky_u32
ShengNominalStorageGb (sharky_u64 Lun0Bytes)
{
  sharky_u64 Gib = Lun0Bytes >> 30;
  if (Gib >= 1500ULL) { return 2048U; }
  if (Gib >= 750ULL)  { return 1024U; }
  if (Gib >= 360ULL)  { return 512U;  }
  if (Gib >= 180ULL)  { return 256U;  }
  if (Gib >= 90ULL)   { return 128U;  }
  return (sharky_u32)Gib;
}

/* Round a partition byte size to nearest integer GiB for clean UI badges. */
static inline sharky_u32
ShengBytesToGiBRounded (sharky_u64 Bytes)
{
  return (sharky_u32)((Bytes + (512ULL << 20)) >> 30);
}

#endif /* SHENG_HW_INFO_H */
