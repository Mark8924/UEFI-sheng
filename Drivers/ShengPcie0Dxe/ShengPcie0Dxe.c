/** @file
  ShengPcie0Dxe.c - Qualcomm SM8550 PCIe0 RC + ECAM Bring-up DXE for Xiaomi Pad 6S Pro (sheng).

  Brings up the onboard WCN7850 (FastConnect 7800, PCI\VEN_17CB&DEV_1107) on PCIe0 to L0
  and configures hardware ECAM (DesignWare iATU CFG_SHIFT_MODE + PARF Outbound AXI Blocker)
  so Windows 11 ARM64 native pci.sys + official Qualcomm qcwlanhmt8380.sys take over cleanly.
  Intentionally leaves WCN7850 in clean cold-reset PBL state (does NOT load Linux amss.bin).
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define PA_GCC                  0x00100000ULL
#define PA_PCIE0_PARF           0x01C00000ULL
#define PA_PCIE0_PHY            0x01C06000ULL
#define PA_TCSR_CLKREF          0x01FD5000ULL
#define PA_SPMI_CORE            0x0C400000ULL
#define PA_SPMI_CNFG            0x0C42D000ULL
#define PA_SPMI_OBSRVR          0x0C440000ULL
#define PA_SPMI_CHNLS           0x0C500000ULL
#define PA_TLMM                 0x0F100000ULL
#define PA_APPS_RSC             0x17A20000ULL
#define PA_PCIE0_DBI            0x60000000ULL
#define PA_PCIE0_ELBI           0x60000F20ULL
#define PA_PCIE0_ATU            0x60001000ULL
#define PA_PCIE0_CFG            0x60100000ULL
#define PA_PCIE0_MEM            0x60300000ULL
#define SZ_PCIE0_MEM            0x03D00000ULL
#define PA_CMD_DB               0x81C60000ULL

#define GPIO_WLAN_EN            80U
#define GPIO_PCIE0_PERST        94U
#define GPIO_PCIE0_CLKREQ       95U
#define TLMM_GPIO_STRIDE        0x1000U

/* GCC PCIe0 offsets (gcc-sm8550.c) */
#define GCC_VOTE_0              0x52000U
#define GCC_VOTE_8              0x52008U
#define GCC_COLLAPSE            0x52020U
#define GCC_PCIE0_BCR           0x6B000U
#define GCC_PCIE0_GDSC          0x6B004U
#define GCC_PCIE0_RCHNG_RCG     0x6B058U
#define GCC_PCIE0_PIPE_MUX      0x6B070U
#define GCC_PCIE0_AUX_RCG       0x6B074U
#define GCC_PCIE0_PHY_GDSC      0x6C000U
#define GCC_PCIE0_PHY_BCR       0x6C01CU
#define GCC_VOTE8_BITS          0x7FU
#define GCC_VOTE0_BITS          ((1U << 12) | (1U << 19) | (1U << 22))

/* PARF 2.7.0 offsets (pcie-qcom.c) */
#define PARF_SYS_CTRL           0x0000U
#define PARF_PM_CTRL            0x0020U
#define PARF_PHY_CTRL           0x0040U
#define PARF_MHI_CLK_RST        0x0174U
#define PARF_AXI_HALT           0x01A8U
#define PARF_LTSSM              0x01B0U
#define PARF_DBI_BASE           0x0350U
#define PARF_DBI_BASE_HI        0x0354U
#define PARF_SLV_SPACE          0x0358U
#define PARF_SLV_SPACE_HI       0x035CU
#define PARF_BLOCK_WR_BASE      0x0360U
#define PARF_BLOCK_WR_BASE_HI   0x0364U
#define PARF_BLOCK_WR_LIMIT     0x0368U
#define PARF_NO_SNOOP_OVERRIDE  0x03D4U
#define PARF_BLOCK_WR_LIMIT_HI  0x036CU
#define PARF_BLOCK_RD_BASE      0x0370U
#define PARF_BLOCK_RD_BASE_HI   0x0374U
#define PARF_BLOCK_RD_LIMIT     0x0378U
#define PARF_BLOCK_RD_LIMIT_HI  0x037CU
#define PARF_ECAM_BASE          0x0380U
#define PARF_ECAM_BASE_HI       0x0384U
#define PARF_ATU_BASE           0x0634U
#define PARF_ATU_BASE_HI        0x0638U
#define PARF_DEVICE_TYPE        0x1000U
#define PARF_SID_HASH_BASE      0x2000U
#define PARF_SID_BYPASS         0x2C00U

/* DesignWare DBI offsets */
#define DBI_COMMAND             0x0004U
#define DBI_CLASS_REV           0x0008U
#define DBI_BAR0                0x0010U
#define DBI_BAR1                0x0014U
#define DBI_BUS_NUMBERS         0x0018U
#define DBI_MEM_BASE_LIMIT      0x0020U
#define DBI_PREF_BASE_LIMIT     0x0024U
#define DBI_LINK_CTRL_STAT      0x0080U
#define DBI_PORT_DEBUG0         0x0728U
#define DBI_PORT_DEBUG1         0x072CU
#define DBI_MISC_CTRL_1         0x08BCU

/* QMP v5 Gen3 x2 PHY tables (phy-qcom-qmp-pcie.c) */
#define WIFI_PHY_SW_RESET        0x0200U
#define WIFI_PHY_PCS_STATUS1     0x0214U
#define WIFI_PHY_POWER_DOWN_CTRL 0x0240U
#define WIFI_PHY_START_CTRL      0x0244U
#define WIFI_PHY_TX2_DELTA       (0x1600U - 0x0E00U)
#define WIFI_PHY_RX2_DELTA       (0x1800U - 0x1000U)

typedef struct {
  UINT16 Offset;
  UINT8  Value;
} PHY_REG_INIT;

STATIC CONST PHY_REG_INIT mPhySerdes[] = {
  {0x00c0, 0x01}, {0x00cc, 0x62}, {0x00d0, 0x02}, {0x0060, 0xf8}, {0x0064, 0x01}, {0x0000, 0x93},
  {0x0004, 0x01}, {0x00e0, 0x90}, {0x00e4, 0x82}, {0x00f4, 0x07}, {0x0070, 0x02}, {0x0010, 0x02},
  {0x0074, 0x16}, {0x0014, 0x16}, {0x0078, 0x36}, {0x0018, 0x36}, {0x0110, 0x08}, {0x00bc, 0x0a},
  {0x0120, 0x42}, {0x0080, 0x04}, {0x0084, 0x0d}, {0x0020, 0x0a}, {0x0024, 0x1a}, {0x0088, 0x41},
  {0x0028, 0x34}, {0x0090, 0xab}, {0x0094, 0xaa}, {0x0098, 0x01}, {0x0030, 0x55}, {0x0034, 0x55},
  {0x0038, 0x01}, {0x0140, 0x14}, {0x0164, 0x34}, {0x003c, 0x01}, {0x001c, 0x04}, {0x0174, 0x16},
  {0x01bc, 0x0f}, {0x0170, 0xa0},
};

STATIC CONST PHY_REG_INIT mPhyTx[] = {
  {0x0e84, 0x15}, {0x0e90, 0x3f}, {0x0ee4, 0x02}, {0x0e40, 0x06}, {0x0e3c, 0x18},
};

STATIC CONST PHY_REG_INIT mPhyRx[] = {
  {0x11a4, 0x38}, {0x10dc, 0x11}, {0x1160, 0xbf}, {0x1164, 0xbf}, {0x1168, 0xb7}, {0x116c, 0xea},
  {0x115c, 0x3f}, {0x1174, 0x5c}, {0x1178, 0x9c}, {0x117c, 0x1a}, {0x1180, 0x89}, {0x1170, 0xdc},
  {0x1188, 0x94}, {0x118c, 0x5b}, {0x1190, 0x1a}, {0x1194, 0x89}, {0x10cc, 0x00}, {0x1008, 0x09},
  {0x1014, 0x05}, {0x104c, 0x08}, {0x1050, 0x08}, {0x10d8, 0x0f}, {0x1118, 0x1c}, {0x10f8, 0x07},
  {0x11f8, 0x08},
};

STATIC CONST PHY_REG_INIT mPhyPcs[] = {
  {0x02dc, 0x05}, {0x0388, 0x77}, {0x0398, 0x0b}, {0x03e0, 0x0f}, {0x03d0, 0x8c},
};

STATIC CONST PHY_REG_INIT mPhyPcsMisc[] = {
  {0x06a4, 0x1e}, {0x06f4, 0x27}, {0x060c, 0x1d}, {0x0614, 0x07}, {0x0620, 0xc1}, {0x0694, 0x00},
};

STATIC UINT8 mCmdDbCopy[0x20000U];

STATIC VOID
StallMs (UINT32 Ms)
{
  gBS->Stall ((UINTN)Ms * 1000U);
}

STATIC VOID
TlmmCfg (UINT32 Pin, UINT32 Func, UINT32 Drv, UINT32 Pull, BOOLEAN Oe)
{
  UINT32 Val = (Pull & 3U) | ((Func & 0xFU) << 2) | ((Drv & 7U) << 6) | (Oe ? (1U << 9) : 0U);
  MmioWrite32 ((UINTN)(PA_TLMM + Pin * TLMM_GPIO_STRIDE), Val);
}

STATIC VOID
TlmmWrite (UINT32 Pin, BOOLEAN High)
{
  UINTN Reg = (UINTN)(PA_TLMM + Pin * TLMM_GPIO_STRIDE + 4U);
  UINT32 Val = MmioRead32 (Reg);
  if (High) { Val |= 2U; } else { Val &= ~2U; }
  MmioWrite32 (Reg, Val);
}

STATIC BOOLEAN
SpmiObsRd8 (UINT32 Apid, UINT8 Reg, UINT8 *Out)
{
  UINTN Base = (UINTN)(PA_SPMI_OBSRVR + Apid * 0x20U);
  MmioWrite32 (Base + 0x00U, (1U << 27) | ((UINT32)Reg << 4));
  for (UINT32 i = 0; i < 1000U; i++) {
    UINT32 St = MmioRead32 (Base + 0x08U);
    if (St & 1U) {
      if (St & 0xEU) { return FALSE; }
      *Out = (UINT8)(MmioRead32 (Base + 0x18U) & 0xFFU);
      return TRUE;
    }
    gBS->Stall (2);
  }
  return FALSE;
}

STATIC BOOLEAN
SpmiChnWr8 (UINT32 Apid, UINT8 Reg, UINT8 Val)
{
  UINTN Base = (UINTN)(PA_SPMI_CHNLS + Apid * 0x1000U);
  MmioWrite32 (Base + 0x10U, (UINT32)Val);
  MmioWrite32 (Base + 0x00U, ((UINT32)Reg << 4));
  for (UINT32 i = 0; i < 1000U; i++) {
    UINT32 St = MmioRead32 (Base + 0x08U);
    if (St & 1U) { return (St & 0xEU) == 0U; }
    gBS->Stall (2);
  }
  return FALSE;
}

STATIC UINT16 RdLe16 (CONST UINT8 *p) { return (UINT16)(p[0] | ((UINT16)p[1] << 8)); }
STATIC UINT32 RdLe32 (CONST UINT8 *p) { return (UINT32)RdLe16 (p) | ((UINT32)RdLe16 (p + 2) << 16); }

typedef struct {
  UINT32 Address;
  UINT16 Levels[16];
  UINT32 LevelCount;
} RPMH_RES;

STATIC BOOLEAN
CmdDbFind (CONST UINT8 *Db, UINTN Bytes, CONST CHAR8 *Name, RPMH_RES *Out)
{
  if (Bytes < 144 || RdLe32 (Db + 4) != 0x0c0330dbU) { return FALSE; }
  CHAR8 Id[8];
  ZeroMem (Id, sizeof (Id));
  for (UINTN i = 0; i < 8 && Name[i]; i++) { Id[i] = Name[i]; }
  for (UINTN s = 0; s < 8; s++) {
    CONST UINT8 *Slave = Db + 8 + 16 * s;
    if (!RdLe16 (Slave)) { break; }
    UINTN Heads = 144U + RdLe16 (Slave + 2);
    UINTN Data  = 144U + RdLe16 (Slave + 4);
    UINTN Count = RdLe16 (Slave + 6);
    if (Heads + Count * 24 > Bytes) { return FALSE; }
    for (UINTN e = 0; e < Count; e++) {
      CONST UINT8 *Entry = Db + Heads + 24 * e;
      if (CompareMem (Entry, Id, 8) != 0) { continue; }
      ZeroMem (Out, sizeof (*Out));
      Out->Address = RdLe32 (Entry + 16);
      UINTN Len = RdLe16 (Entry + 20);
      UINTN At  = Data + RdLe16 (Entry + 22);
      if (!Out->Address || At + Len > Bytes) { return FALSE; }
      for (UINTN l = 0; l + 1 < Len && Out->LevelCount < 16; l += 2) {
        UINT16 Lv = RdLe16 (Db + At + l);
        if (Out->LevelCount && !Lv) { break; }
        Out->Levels[Out->LevelCount++] = Lv;
      }
      return TRUE;
    }
  }
  return FALSE;
}

STATIC VOID
RpmhSendOne (UINT32 DrvMajor, UINT32 Addr, UINT32 Val)
{
  UINTN Base = (UINTN)(PA_APPS_RSC + 0x0D00U);
  UINT32 IrqClr = 0x08U;
  UINT32 Wait   = (DrvMajor >= 3U) ? 0x20U : 0x10U;
  UINT32 Ctrl   = (DrvMajor >= 3U) ? 0x24U : 0x14U;
  UINT32 CmdEn  = (DrvMajor >= 3U) ? 0x2CU : 0x1CU;
  UINT32 MsgId  = (DrvMajor >= 3U) ? 0x34U : 0x30U;
  UINT32 CAddr  = (DrvMajor >= 3U) ? 0x38U : 0x34U;
  UINT32 CData  = (DrvMajor >= 3U) ? 0x3CU : 0x38U;

  MmioWrite32 (Base + Ctrl, 0U);
  MmioWrite32 (Base + IrqClr, 1U);
  MmioWrite32 (Base + MsgId, 8U | (1U << 8) | (1U << 16));
  MmioWrite32 (Base + CAddr, Addr);
  MmioWrite32 (Base + CData, Val);
  MmioWrite32 (Base + Wait, 1U);
  MmioWrite32 (Base + CmdEn, 1U);
  MmioWrite32 (Base + Ctrl, 1U << 16);
  MmioWrite32 (Base + Ctrl, (1U << 16) | (1U << 24));
  StallMs (2);
  MmioWrite32 (Base + IrqClr, 1U);
  MmioWrite32 (Base + Ctrl, 0U);
  MmioWrite32 (Base + CmdEn, 0U);
}

STATIC VOID
EnableSleepClkAndRails (VOID)
{
  /* 1. PMK8550 GPIO3 32kHz sleep clock (SPMI v7 PPID 0x0BA) */
  UINT32 Ver = MmioRead32 ((UINTN)PA_SPMI_CORE);
  UINT32 Apids = MmioRead32 ((UINTN)(PA_SPMI_CORE + 0x04U)) & 0x7FFU;
  INT32 FoundApid = -1, Owner = -1;
  if ((Ver & 0xF0000000U) == 0x70000000U && Apids > 0U && Apids <= 1024U) {
    for (UINT32 i = 0; i < Apids; i++) {
      UINT32 m = MmioRead32 ((UINTN)(PA_SPMI_CORE + 0x2000U + 4U * i));
      if (!m || (((m >> 8) & 0xFFFU) != 0x0BAU)) { continue; }
      INT32 o = (INT32)(MmioRead32 ((UINTN)(PA_SPMI_CNFG + 4U * i)) & 7U);
      if (FoundApid < 0 || o == 0) { FoundApid = (INT32)i; Owner = o; }
    }
  }
  if (FoundApid >= 0 && Owner == 0) {
    /* Unconditionally configure PMK8550 GPIO3 (SID=0, PPID=0xBA) as func1 32.768 kHz sleep_clk
       (exact match to sm8550-xiaomi-sheng.dts & OpenWcnSleepClk). */
    SpmiChnWr8 ((UINT32)FoundApid, 0x40U, 0x01U); /* MODE_CTL: OUTPUT */
    SpmiChnWr8 ((UINT32)FoundApid, 0x41U, 0x00U); /* DIG_VIN_CTL: power-source 0 */
    SpmiChnWr8 ((UINT32)FoundApid, 0x42U, 0x05U); /* DIG_PULL_CTL: NO_PULL */
    SpmiChnWr8 ((UINT32)FoundApid, 0x44U, 0x02U); /* DIG_OUT_SRC_CTL: func1 (32.768 kHz sleep_clk) */
    SpmiChnWr8 ((UINT32)FoundApid, 0x45U, 0x03U); /* DIG_OUT_DRV_CTL: high drive */
    SpmiChnWr8 ((UINT32)FoundApid, 0x46U, 0x80U); /* EN_CTL: PERPH_EN = 1 */
    UINT8 r40 = 0, r42 = 0, r44 = 0, r45 = 0, r46 = 0;
    SpmiObsRd8 ((UINT32)FoundApid, 0x40U, &r40);
    SpmiObsRd8 ((UINT32)FoundApid, 0x42U, &r42);
    SpmiObsRd8 ((UINT32)FoundApid, 0x44U, &r44);
    SpmiObsRd8 ((UINT32)FoundApid, 0x45U, &r45);
    SpmiObsRd8 ((UINT32)FoundApid, 0x46U, &r46);
    DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: PMK8550 GPIO3 (apid=%d) sleep_clk cfg: 40=%02x 42=%02x 44=%02x 45=%02x 46=%02x\n",
            FoundApid, r40, r42, r44, r45, r46));
  }

  /* 2. RPMh WCN7850 6-rail PMU + PCIe0 PHY 2-rail + SN7 PCIe NoC BCM vote
        Exact SM8550 voltages from g289_boot_votes.c & sm8550-xiaomi-sheng.dts */
  for (UINT32 Off = 0; Off < sizeof (mCmdDbCopy); Off += 4U) {
    UINT32 w = MmioRead32 ((UINTN)(PA_CMD_DB + Off));
    mCmdDbCopy[Off + 0] = (UINT8)(w & 0xFFU);
    mCmdDbCopy[Off + 1] = (UINT8)((w >> 8) & 0xFFU);
    mCmdDbCopy[Off + 2] = (UINT8)((w >> 16) & 0xFFU);
    mCmdDbCopy[Off + 3] = (UINT8)((w >> 24) & 0xFFU);
  }
  UINT32 DrvMajor = (MmioRead32 ((UINTN)PA_APPS_RSC) >> 16) & 0xFFU;
  MmioWrite32 ((UINTN)(PA_APPS_RSC + 0x0D00U), 7U);

  STATIC CONST struct { CONST CHAR8 *Name; UINT32 Mv; } Rails[8] = {
    { "smpg5", 1000U }, { "ldob15", 1800U }, { "smpg2", 980U },
    { "smpe4", 950U },  { "smpg4", 1350U },  { "smpg6", 1900U },
    { "ldoe1", 880U },  { "ldoe3", 1200U }
  };
  UINT32 VotedMask = 0U;
  for (UINT32 i = 0; i < 8U; i++) {
    RPMH_RES Res;
    if (!CmdDbFind (mCmdDbCopy, sizeof (mCmdDbCopy), Rails[i].Name, &Res)) { continue; }
    RpmhSendOne (DrvMajor, Res.Address + 8U, 7U);
    RpmhSendOne (DrvMajor, Res.Address,      Rails[i].Mv);
    RpmhSendOne (DrvMajor, Res.Address + 4U, 1U);
    VotedMask |= (1U << i);
  }
  RPMH_RES Bcm;
  UINT32 BcmVote = 0U;
  if (CmdDbFind (mCmdDbCopy, sizeof (mCmdDbCopy), "SN7", &Bcm)) {
    UINT32 Vote = 0x400U;
    UINT64 Unit = (UINT64)Bcm.Levels[0] | ((UINT64)Bcm.Levels[1] << 16);
    if (Bcm.LevelCount >= 3U && Unit && Bcm.Levels[2]) {
      UINT64 Scaled = (2000000ULL * Bcm.Levels[2] + 15ULL) / 16ULL;
      UINT64 X = (Scaled * 1000ULL + Unit - 1ULL) / Unit;
      Vote = (X < 1ULL) ? 1U : ((X > 0x3FFFULL) ? 0x3FFFU : (UINT32)X);
    }
    RpmhSendOne (DrvMajor, Bcm.Address, (1U << 30) | (1U << 29) | (Vote << 14) | Vote);
    BcmVote = Vote;
  }
  DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: RPMh rails=%02x SN7=%x\n", VotedMask, BcmVote));
  StallMs (20);
}

STATIC UINT8
PcieCrc8 (UINT16 Bdf)
{
  UINT8 Crc = 0U;
  UINT8 Bytes[2] = { (UINT8)(Bdf >> 8), (UINT8)(Bdf & 0xFFU) };
  for (UINTN i = 0; i < 2U; i++) {
    Crc ^= Bytes[i];
    for (UINTN Bit = 0; Bit < 8U; Bit++) {
      Crc = (Crc & 0x80U) ? (UINT8)((Crc << 1) ^ 7U) : (UINT8)(Crc << 1);
    }
  }
  return Crc;
}

STATIC VOID
SetupPcie0SmmuCoherentIdentity (VOID)
{
  /* Exact SM8550 apps_smmu coherent identity override (proven in g735_smmu_identity.c):
   * - Two dedicated inactive CBs (one for SID 0x1401 [WCN7850], one for SID 0x1400 [RC]).
   * - Hardware ACTLR == 3 is NEVER modified.
   * - M = 0 coherent override (SCTLR = 0x0A5F00E0, CBAR = 0x0001F300, CBA2R = 1,
   *   TCR2 = 0x60, TCR = 0x80A000A0): zero page tables, works dynamically on 8/12/16 GB RAM!
   * - Global TLBGSYNC (0x15000070) after binding both streams.
   */
  CONST UINTN SmmuBase = 0x15000000ULL;
  CONST UINT16 Pcie0Streams[2] = { 0x1401U, 0x1400U };
  UINT32 Idr0 = MmioRead32 (SmmuBase + 0x20U);
  UINT32 Idr1 = MmioRead32 (SmmuBase + 0x24U);
  UINT32 SmrCount = Idr0 & 0xFFU;
  UINT32 Banks = Idr1 & 0xFFU;
  UINT32 PageSize = (Idr1 & (1U << 31)) ? 0x10000U : 0x1000U;
  UINT32 Pages = 1U << (((Idr1 >> 28) & 7U) + 1U);

  if (!(Idr0 & (1U << 30)) || SmrCount == 0U || SmrCount > 128U || Banks < 4U || Banks > 128U) {
    DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 G735 abort: idr0=%08x idr1=%08x\n", Idr0, Idr1));
    return;
  }

  BOOLEAN UsedCb[128];
  ZeroMem (UsedCb, sizeof (UsedCb));
  UINT32 Slots[5] = { 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU };
  UINT32 FoundSlots = 0U;

  for (UINT32 i = 0; i < SmrCount; i++) {
    UINT32 Smr  = MmioRead32 (SmmuBase + 0x800U + 4U * i);
    UINT32 S2cr = MmioRead32 (SmmuBase + 0xC00U + 4U * i);
    if (((S2cr >> 16) & 3U) == 0U) {
      UINT32 Cb = S2cr & 0xFFU;
      if (Cb < Banks) { UsedCb[Cb] = TRUE; }
    }
    if ((Smr & 0x80000000U) == 0U && FoundSlots < 5U) {
      Slots[FoundSlots++] = i;
    }
  }

  /* Pick 4 separate inactive CBs matching g735 inactive_profile:
   *   [0] PCIe0 WCN7850 (SID 0x1401)
   *   [1] PCIe0 RC      (SID 0x1400)
   *   [2] ADSP FastRPC compute-cb@3 (SIDs 0x1003/0x1083 [mask 0x80] + 0x1063, sm8550.dtsi dma-coherent)
   *   [3] CAMSS VFE/CSID DMA (SID 0x800 mask 0x20 -> 0x80200800, sm8550.dtsi camss iommus) */
  UINT32 SelCb[4] = { 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU };
  UINT32 FoundCbs = 0U;
  for (UINT32 cb = 1U; cb < Banks && FoundCbs < 4U; cb++) {
    if (UsedCb[cb]) { continue; }
    UINTN CbAddr = SmmuBase + (UINTN)(Pages + cb) * PageSize;
    UINT32 Sctlr = MmioRead32 (CbAddr + 0x00U);
    UINT32 Actlr = MmioRead32 (CbAddr + 0x04U);
    UINT32 Fsr   = MmioRead32 (CbAddr + 0x58U);
    UINT32 Cbar  = MmioRead32 (SmmuBase + PageSize + 4U * cb);
    UINT32 Cba2r = MmioRead32 (SmmuBase + PageSize + 0x800U + 4U * cb);
    if ((Sctlr & 0x61U) == 0U && Actlr == 3U && Fsr == 0U && Cbar == 0U && Cba2r == 0U) {
      SelCb[FoundCbs++] = cb;
    }
  }

  if (FoundSlots < 2U || FoundCbs < 2U) {
    DEBUG ((DEBUG_ERROR, "[SMMU] PCIe0 G735 abort: slots=%u cbs=%u\n", FoundSlots, FoundCbs));
    return;
  }

  UINT32 NumCbs = (FoundSlots >= 5U && FoundCbs >= 4U) ? 4U
                : ((FoundSlots >= 4U && FoundCbs >= 3U) ? 3U : 2U);
  for (UINT32 k = 0; k < NumCbs; k++) {
    UINT32 Cb = SelCb[k];
    UINTN  CbAddr = SmmuBase + (UINTN)(Pages + Cb) * PageSize;

    MmioWrite32 (CbAddr + 0x00U, 0U);                               /* SCTLR = 0 */
    MmioWrite32 (SmmuBase + PageSize + 0x800U + 4U * Cb, 1U);       /* CBA2R = AArch64 */
    MmioWrite32 (SmmuBase + PageSize + 4U * Cb, 0x0001F300U);       /* CBAR = S1+S2-bypass WB-RWA */
    MmioWrite32 (CbAddr + 0x10U, 0x00000060U);                      /* TCR2 = TBI1|TBI0 */
    MmioWrite32 (CbAddr + 0x20U, 0U);                               /* TTBR0_LO */
    MmioWrite32 (CbAddr + 0x24U, 0U);                               /* TTBR0_HI */
    MmioWrite32 (CbAddr + 0x28U, 0U);                               /* TTBR1_LO */
    MmioWrite32 (CbAddr + 0x2CU, 0U);                               /* TTBR1_HI */
    MmioWrite32 (CbAddr + 0x30U, 0x80A000A0U);                      /* TCR = 4K, walks disabled */
    MmioWrite32 (CbAddr + 0x34U, 0U);                               /* CONTEXTIDR */
    MmioWrite32 (CbAddr + 0x38U, 0U);                               /* MAIR0 */
    MmioWrite32 (CbAddr + 0x3CU, 0U);                               /* MAIR1 */
    MmioWrite32 (CbAddr + 0x00U, 0x0A5F00E0U);                      /* SCTLR = coherent M=0 override */
    MemoryFence ();
    if (k < 2U) {
      UINT32 Slot = Slots[k];
      UINT16 Sid  = Pcie0Streams[k];
      MmioWrite32 (SmmuBase + 0xC00U + 4U * Slot, Cb);                /* S2CR = Cb */
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0x800U + 4U * Slot, 0x80000000U | Sid); /* SMR = VALID | Sid */
      MemoryFence ();
    } else if (k == 2U) {
      /* ADSP FastRPC compute-cb@3: SID 0x1003 mask 0x80 (matches 0x1003 & 0x1083) + SID 0x1063 */
      MmioWrite32 (SmmuBase + 0xC00U + 4U * Slots[2], Cb);
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0x800U + 4U * Slots[2], 0x80801003U);
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0xC00U + 4U * Slots[3], Cb);
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0x800U + 4U * Slots[3], 0x80001063U);
      MemoryFence ();
    } else {
      /* CAMSS VFE/CSID DMA: SID 0x800 mask 0x20 (matches 0x800 & 0x820, sm8550.dtsi) */
      MmioWrite32 (SmmuBase + 0xC00U + 4U * Slots[4], Cb);
      MemoryFence ();
      MmioWrite32 (SmmuBase + 0x800U + 4U * Slots[4], 0x80200800U);
      MemoryFence ();
    }
  }

  /* Global TLBGSYNC (0x15000070) */
  MmioWrite32 (SmmuBase + 0x70U, 0U);
  for (UINT32 n = 0; n < 100000U; n++) {
    if ((MmioRead32 (SmmuBase + 0x74U) & 1U) == 0U) { break; }
  }
  DEBUG ((DEBUG_ERROR, "[SMMU] G735 OK: 0x1401->CB%u 0x1400->CB%u ADSP->CB%u CAMSS->CB%u GFSR=%08x\n",
          SelCb[0], SelCb[1], (NumCbs >= 3U) ? SelCb[2] : 0xFFU,
          (NumCbs >= 4U) ? SelCb[3] : 0xFFU, MmioRead32 (SmmuBase + 0x48U)));
}

/* Cold-boot USB30_PRIM bring-up:
 * On `fastboot boot`, Qualcomm ABL's Fastboot already powered on USB30_PRIM GDSC + clocks + PHY.
 * On `boot_a` cold boot (Fastboot=0), ABL skips Fastboot and leaves GCC_USB30_PRIM collapsed/gated,
 * causing Windows DSDT URS0 (urssynopsys.sys @ 0x0A600000) to hang the SM8550 NoC during the boot
 * spinner and trigger a PSHOLD reboot loop. Uncollapse GDSC & enable clocks when off; leave fastboot
 * state untouched when already ON. Offsets verified from mainline Linux drivers/clk/qcom/gcc-sm8550.c. */
STATIC VOID
ShengUsb3ColdBootInit (
  VOID
  )
{
  UINT32 Gdsc = MmioRead32 ((UINTN)(PA_GCC + 0x39004U));
  UINT32 Mstr = MmioRead32 ((UINTN)(PA_GCC + 0x39018U));

  if ((Gdsc & (1U << 31)) != 0U && (Mstr & (1U << 31)) == 0U) {
    DEBUG ((DEBUG_ERROR, "ShengUsb3ColdBoot: already ON (gdsc=%08x mstr=%08x)\n", Gdsc, Mstr));
    return;
  }

  /* Ensure USB30_PRIM_BCR reset is deasserted */
  MmioWrite32 ((UINTN)(PA_GCC + 0x39000U), MmioRead32 ((UINTN)(PA_GCC + 0x39000U)) & ~1U);

  /* Uncollapse usb30_prim_gdsc (0x39004) and wait for PWR_ON (bit 31) */
  MmioWrite32 ((UINTN)(PA_GCC + 0x39004U), Gdsc & ~1U);
  for (UINT32 t = 0; t < 500U; t++) {
    Gdsc = MmioRead32 ((UINTN)(PA_GCC + 0x39004U));
    if (Gdsc & (1U << 31)) { break; }
    gBS->Stall (10);
  }

  /* Configure RCGs:
   *  - usb30_prim_master_clk_src (0x3902C): GPLL0_OUT_MAIN (src=1) / 3 (hid_div=5) = 200 MHz
   *  - usb30_prim_mock_utmi_clk_src (0x39044): BI_TCXO (src=0) = 19.2 MHz
   *  - usb3_prim_phy_aux_clk_src (0x39070): BI_TCXO (src=0) = 19.2 MHz
   *  - usb3_prim_phy_pipe_clk_src mux (0x3906C): BI_TCXO (2) safe fallback without SS PHY lock */
  MmioWrite32 ((UINTN)(PA_GCC + 0x39034U), 0U);
  MmioWrite32 ((UINTN)(PA_GCC + 0x39038U), 0U);
  MmioWrite32 ((UINTN)(PA_GCC + 0x3903CU), 0U);
  MmioWrite32 ((UINTN)(PA_GCC + 0x39030U), (1U << 8) | 5U);
  MmioWrite32 ((UINTN)(PA_GCC + 0x3902CU), MmioRead32 ((UINTN)(PA_GCC + 0x3902CU)) | 1U);
  for (UINT32 t = 0; t < 200U && (MmioRead32 ((UINTN)(PA_GCC + 0x3902CU)) & 1U); t++) { gBS->Stall (10); }

  MmioWrite32 ((UINTN)(PA_GCC + 0x39048U), 0U);
  MmioWrite32 ((UINTN)(PA_GCC + 0x39044U), MmioRead32 ((UINTN)(PA_GCC + 0x39044U)) | 1U);
  for (UINT32 t = 0; t < 200U && (MmioRead32 ((UINTN)(PA_GCC + 0x39044U)) & 1U); t++) { gBS->Stall (10); }

  MmioWrite32 ((UINTN)(PA_GCC + 0x39074U), 0U);
  MmioWrite32 ((UINTN)(PA_GCC + 0x39070U), MmioRead32 ((UINTN)(PA_GCC + 0x39070U)) | 1U);
  for (UINT32 t = 0; t < 200U && (MmioRead32 ((UINTN)(PA_GCC + 0x39070U)) & 1U); t++) { gBS->Stall (10); }

  MmioWrite32 ((UINTN)(PA_GCC + 0x3906CU), (MmioRead32 ((UINTN)(PA_GCC + 0x3906CU)) & ~3U) | 2U);

  /* Enable all USB30_PRIM AXI/master/sleep/utmi/phy branch clocks */
  STATIC CONST UINT32 UsbCbcrs[] = {
    0x39088U, /* gcc_cfg_noc_usb3_prim_axi_clk */
    0x3908CU, /* gcc_aggre_usb3_prim_axi_clk */
    0x39018U, /* gcc_usb30_prim_master_clk */
    0x39024U, /* gcc_usb30_prim_sleep_clk */
    0x39028U, /* gcc_usb30_prim_mock_utmi_clk */
    0x39060U, /* gcc_usb3_prim_phy_aux_clk */
    0x39064U, /* gcc_usb3_prim_phy_com_aux_clk */
    0x39068U  /* gcc_usb3_prim_phy_pipe_clk */
  };
  for (UINTN i = 0; i < ARRAY_SIZE (UsbCbcrs); i++) {
    MmioWrite32 ((UINTN)(PA_GCC + UsbCbcrs[i]), MmioRead32 ((UINTN)(PA_GCC + UsbCbcrs[i])) | 1U);
  }
  for (UINT32 t = 0; t < 500U; t++) {
    Mstr = MmioRead32 ((UINTN)(PA_GCC + 0x39018U));
    if ((Mstr & (1U << 31)) == 0U) { break; }
    gBS->Stall (10);
  }
  UINT32 SnpsId = 0U;
  if ((Gdsc & (1U << 31)) != 0U && (Mstr & (1U << 31)) == 0U) {
    SnpsId = MmioRead32 ((UINTN)0x0A60C120ULL);
  }
  DEBUG ((DEBUG_ERROR, "ShengUsb3ColdBoot: brought up gdsc=%08x mstr=%08x snpsid=%08x\n", Gdsc, Mstr, SnpsId));
}

EFI_STATUS
EFIAPI
ShengPcie0DxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: Bringing up SM8550 PCIe0 RC + WCN7850 ECAM\n"));

  EnableSleepClkAndRails ();
  ShengUsb3ColdBootInit ();

  /* TLMM: PERST# low, CLKREQ# fn1, power-cycle WLAN_EN (GPIO 80) for clean cold-reset PBL state */
  TlmmWrite (GPIO_PCIE0_PERST, FALSE);
  TlmmCfg   (GPIO_PCIE0_PERST, 0U, 0U, 1U, TRUE);
  TlmmCfg   (GPIO_PCIE0_CLKREQ, 1U, 0U, 3U, FALSE);
  TlmmWrite (GPIO_WLAN_EN, FALSE);
  TlmmCfg   (GPIO_WLAN_EN, 0U, 3U, 1U, TRUE);
  StallMs (120);
  TlmmWrite (GPIO_WLAN_EN, TRUE);
  StallMs (60);

  /* GCC PCIe0 + PHY GDSCs */
  UINT32 Col = MmioRead32 ((UINTN)(PA_GCC + GCC_COLLAPSE));
  MmioWrite32 ((UINTN)(PA_GCC + GCC_COLLAPSE), Col & ~((1U << 0) | (1U << 3)));
  for (UINT32 i = 0; i < 200U; i++) {
    if ((MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_GDSC)) & (1U << 31)) &&
        (MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_PHY_GDSC)) & (1U << 31))) {
      break;
    }
    gBS->Stall (10);
  }
  UINT32 GdscOk = ((MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_GDSC)) >> 31) & 1U) |
                  (((MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_PHY_GDSC)) >> 31) & 1U) << 1);
  if (GdscOk != 3U) {
    DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: GDSC fail=%x\n", GdscOk));
    return EFI_SUCCESS;
  }

  /* GCC RCGs, Pipe Mux (TCXO=2), Branch Votes, TCSR CLKREF */
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_AUX_RCG + 4U), 0U);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_AUX_RCG), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_AUX_RCG)) | 1U);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_RCHNG_RCG + 4U), (6U << 8) | 5U);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_RCHNG_RCG), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_RCHNG_RCG)) | 1U);
  gBS->Stall (500);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_PIPE_MUX), (MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_PIPE_MUX)) & ~3U) | 2U);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_VOTE_8), MmioRead32 ((UINTN)(PA_GCC + GCC_VOTE_8)) | GCC_VOTE8_BITS);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_VOTE_0), MmioRead32 ((UINTN)(PA_GCC + GCC_VOTE_0)) | GCC_VOTE0_BITS);
  MmioWrite32 ((UINTN)(PA_TCSR_CLKREF + 0x100U), MmioRead32 ((UINTN)(PA_TCSR_CLKREF + 0x100U)) | 1U);
  gBS->Stall (200);

  STATIC CONST UINT32 Branches[10] = {
    0x6B020U, 0x6B02CU, 0x6B038U, 0x6B03CU, 0x6B048U,
    0x6B01CU, 0x10030U, 0x1003CU, 0x1004CU, 0x6B054U
  };
  UINT32 OffMask = 0U;
  for (UINT32 i = 0; i < 10U; i++) {
    if (MmioRead32 ((UINTN)(PA_GCC + Branches[i])) & (1U << 31)) { OffMask |= (1U << i); }
  }
  if (OffMask & ~(1U << 4)) {
    DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: GCC branches_off=%x aborting\n", OffMask));
    return EFI_SUCCESS;
  }

  /* Assert & deassert BCR resets */
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_BCR), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_BCR)) | 1U);
  gBS->Stall (1000);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_BCR), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_BCR)) & ~1U);
  gBS->Stall (1000);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_PHY_BCR), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_PHY_BCR)) | 1U);
  gBS->Stall (1000);
  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_PHY_BCR), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_PHY_BCR)) & ~1U);
  gBS->Stall (1000);

  /* PARF 2.7.0 init — SM8550 sequence; keep REQ_NOT_ENTR_L1 (bit 5) SET so RC never drops into L1/L1SS without a qcom_pcie driver */
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_DEVICE_TYPE), 4U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_PM_CTRL), MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_PM_CTRL)) | (1U << 5));
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_PHY_CTRL), MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_PHY_CTRL)) & ~1U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_DBI_BASE), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_DBI_BASE_HI), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SYS_CTRL), 0x0000365EU);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_MHI_CLK_RST), MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_MHI_CLK_RST)) | (1U << 4));
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + 0x022CU), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + 0x0508U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SLV_SPACE), 0x04000000U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SLV_SPACE_HI), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_AXI_HALT), MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_AXI_HALT)) | (1U << 31));

  /* QMP v5 Gen3 x2 PHY tables */
  MmioWrite32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_POWER_DOWN_CTRL),
               MmioRead32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_POWER_DOWN_CTRL)) | 3U);
  for (UINTN i = 0; i < ARRAY_SIZE (mPhySerdes); i++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhySerdes[i].Offset), mPhySerdes[i].Value);
  }
  for (UINTN i = 0; i < ARRAY_SIZE (mPhyTx); i++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhyTx[i].Offset), mPhyTx[i].Value);
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhyTx[i].Offset + WIFI_PHY_TX2_DELTA), mPhyTx[i].Value);
  }
  for (UINTN i = 0; i < ARRAY_SIZE (mPhyRx); i++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhyRx[i].Offset), mPhyRx[i].Value);
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhyRx[i].Offset + WIFI_PHY_RX2_DELTA), mPhyRx[i].Value);
  }
  for (UINTN i = 0; i < ARRAY_SIZE (mPhyPcs); i++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhyPcs[i].Offset), mPhyPcs[i].Value);
  }
  for (UINTN i = 0; i < ARRAY_SIZE (mPhyPcsMisc); i++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PHY + mPhyPcsMisc[i].Offset), mPhyPcsMisc[i].Value);
  }

  MmioWrite32 ((UINTN)(PA_GCC + GCC_PCIE0_PIPE_MUX), MmioRead32 ((UINTN)(PA_GCC + GCC_PCIE0_PIPE_MUX)) & ~3U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_SW_RESET), MmioRead32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_SW_RESET)) & ~1U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_START_CTRL), MmioRead32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_START_CTRL)) | 3U);
  gBS->Stall (1000);

  BOOLEAN PhyReady = FALSE;
  for (UINT32 p = 0; p < 200U; p++) {
    if ((MmioRead32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_PCS_STATUS1)) & (1U << 6)) == 0U) {
      PhyReady = TRUE;
      break;
    }
    gBS->Stall (100);
  }
  if (!PhyReady) {
    DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: PHY timeout pcs_st1=%08x\n",
            MmioRead32 ((UINTN)(PA_PCIE0_PHY + WIFI_PHY_PCS_STATUS1))));
    return EFI_SUCCESS;
  }
  StallMs (10);

  /* Exact SM8550 pre-PERST + EQ + LTSSM sequence (g289_rc0.c lines 68-112) */
  UINT32 RootLinkCap = MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x007CU));
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + 0x02C4U), MmioRead32 ((UINTN)(PA_PCIE0_PARF + 0x02C4U)) & ~1U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + 0x02C4U), MmioRead32 ((UINTN)(PA_PCIE0_PARF + 0x02C4U)) | (1U << 8));
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0714U), MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x0714U)) | (1U << 5));

  /* Release PERST# (GPIO 94 HIGH) */
  StallMs (100);
  TlmmWrite (GPIO_PCIE0_PERST, TRUE);
  gBS->Stall (1000);

  /* Gen3/Gen4 EQ presets + 4 KiB Max Read Request (PCIE_TLP_RD_SIZE=5 -> 0x5000) */
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x080CU), (MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x080CU)) & ~0x1F00U) | (1U << 8));
  for (UINT32 Gen = 3U; Gen <= (RootLinkCap & 15U) && Gen <= 4U; Gen++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0890U), (MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x0890U)) & ~(3U << 24)) | ((Gen - 3U) << 24));
    MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x08A8U), MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x08A8U)) & ~0xFFFF00U);
    MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0890U), MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x0890U)) & ~1U);
    MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x08ACU), MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x08ACU)) & ~0x1FU);
  }
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1), MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1)) | 1U);
  if ((RootLinkCap & 15U) >= 3U) { MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0154U), 0x55555555U); }
  if ((RootLinkCap & 15U) >= 4U) { MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0188U), 0x55555555U); }
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1), MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1)) & ~1U);
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x00A0U), (MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x00A0U)) & ~15U) | 1U);
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0078U), (MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x0078U)) & ~0x7000U) | 0x5000U);

  /* Start LTSSM and wait for link L0 */
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_LTSSM), MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_LTSSM)) | (1U << 8));
  UINT32 LinkMs = 0U;
  UINT32 ElbiSt = 0U, Lnk = 0U;
  for (; LinkMs < 800U; LinkMs++) {
    ElbiSt = MmioRead32 ((UINTN)(PA_PCIE0_ELBI + 0x08U));
    Lnk    = MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_LINK_CTRL_STAT));
    if ((ElbiSt & 0x400U) && (Lnk & (1U << 29))) { break; }
    StallMs (1);
  }
  DEBUG ((DEBUG_ERROR, "ShengPcie0Dxe: LinkMs=%u Elbi=%08x LnkSta=%08x\n", LinkMs, ElbiSt, Lnk));
  if (LinkMs >= 800U) {
    return EFI_SUCCESS;
  }

  /* Post-link DBI tuning (g289_rc0.c line 112) */
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x070CU), MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x070CU)) | (1U << 15));
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x0B40U), 20U);

  /* Hidden Root Port bridge setup (g401_transport.c: Primary 0, Secondary 1, Sub 1; MEM 0x60300000..0x63FFFFFF; RP MEM+BME) */
  UINT32 RootBus = (MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_BUS_NUMBERS)) & 0xFF000000U) | 0x00010100U;
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_BUS_NUMBERS), RootBus);
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_MEM_BASE_LIMIT), 0x63F06030U);
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_COMMAND), (MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_COMMAND)) & 0xFFFFU) | 0x0006U);

  /* 3-Slot Outbound iATU at native 0x60001000 (exact match to g401_transport.c):
   *   Slot 0 (+0x000): CFG0 | CFG_SHIFT  0x60100000..0x60107FFF -> target 0x0 (Bus 1 Dev 0 Fn 0..7)
   *   Slot 1 (+0x200): CFG1 (type=5)     0x60108000..0x601FFFFF -> target 0xFF000000 (absent bus sink -> 0xFFFFFFFF)
   *   Slot 2 (+0x400): MEM  (type=0)     0x60300000..0x63FFFFFF -> target 0x60300000 (1:1 CPU->PCI)
   */
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x004U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x000U), 4U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x008U), 0x60100000U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x00CU), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x010U), 0x60107FFFU);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x014U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x018U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x004U), (1U << 31) | (1U << 28));

  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x204U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x200U), 5U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x208U), 0x60108000U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x20CU), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x210U), 0x601FFFFFU);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x214U), 0xFF000000U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x218U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x204U), (1U << 31));

  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x404U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x400U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x408U), 0x60300000U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x40CU), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x410U), 0x63FFFFFFU);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x414U), 0x60300000U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x418U), 0U);
  MmioWrite32 ((UINTN)(PA_PCIE0_ATU + 0x404U), (1U << 31));
  gBS->Stall (1000);

  /* Probe endpoint ID ONLY (do NOT set EP BAR0 or EP BME — let Windows pci.sys cleanly own WCN7850!) */
  UINT32 Ep00 = 0xFFFFFFFFU;
  for (UINT32 n = 0; n < 200U; n++) {
    Ep00 = MmioRead32 ((UINTN)PA_PCIE0_CFG);
    if (Ep00 != 0U && Ep00 != 0xFFFFFFFFU) { break; }
    StallMs (1);
  }
  UINT32 EpCmd  = MmioRead32 ((UINTN)(PA_PCIE0_CFG + 0x04U));
  UINT32 Subsys = MmioRead32 ((UINTN)(PA_PCIE0_CFG + 0x2CU));
  UINT32 Ep01   = MmioRead32 ((UINTN)(PA_PCIE0_CFG + 0x1000U));
  UINT32 Ep10   = MmioRead32 ((UINTN)(PA_PCIE0_CFG + 0x8000U));

  /* Hard-disable ASPM (L0s/L1), CLKPM (CLKREQ#), and L1 PM Substates (L1.1/L1.2) on BOTH RC and WCN7850 EP.
   * Windows has no qcom_pcie RC driver to coordinate SM8550 PARF/QMP PHY L1SS exit, so entering L1/L1SS
   * after Wi-Fi connects stalls BAR0 MMIO on the AXI/NoC bus and triggers a hard freeze/watchdog reset. */
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1), MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1)) | 1U);
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + 0x007CU),
               MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x007CU)) & ~((3U << 10) | (1U << 18)));
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_LINK_CTRL_STAT),
               (MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_LINK_CTRL_STAT)) & 0xFFFFU) & ~0x0103U);
  UINT32 RcL1ssCtl = 0U;
  UINT32 ExtOff = 0x100U;
  for (UINT32 g = 0; g < 32U && ExtOff >= 0x100U && ExtOff < 0x1000U; g++) {
    UINT32 Hdr = MmioRead32 ((UINTN)(PA_PCIE0_DBI + ExtOff));
    if (Hdr == 0U || Hdr == 0xFFFFFFFFU) { break; }
    if ((Hdr & 0xFFFFU) == 0x001EU) {
      MmioWrite32 ((UINTN)(PA_PCIE0_DBI + ExtOff + 0x04U),
                   MmioRead32 ((UINTN)(PA_PCIE0_DBI + ExtOff + 0x04U)) & ~0x1FU);
      MmioWrite32 ((UINTN)(PA_PCIE0_DBI + ExtOff + 0x08U),
                   MmioRead32 ((UINTN)(PA_PCIE0_DBI + ExtOff + 0x08U)) & ~0x0FU);
      RcL1ssCtl = MmioRead32 ((UINTN)(PA_PCIE0_DBI + ExtOff + 0x08U));
      break;
    }
    ExtOff = (Hdr >> 20) & 0xFFCU;
  }
  MmioWrite32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1), MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_MISC_CTRL_1)) & ~1U);

  UINT32 EpLnkCtl = 0U;
  UINT32 EpL1ssCtl = 0U;
  if (Ep00 != 0U && Ep00 != 0xFFFFFFFFU) {
    UINT32 Cap = MmioRead32 ((UINTN)(PA_PCIE0_CFG + 0x34U)) & 0xFCU;
    for (UINT32 g = 0; g < 48U && Cap >= 0x40U && Cap < 0x100U; g++) {
      UINT32 W = MmioRead32 ((UINTN)(PA_PCIE0_CFG + Cap));
      if (W == 0U || W == 0xFFFFFFFFU) { break; }
      if ((W & 0xFFU) == 0x10U) {
        UINT32 Lc = MmioRead32 ((UINTN)(PA_PCIE0_CFG + Cap + 0x10U));
        MmioWrite32 ((UINTN)(PA_PCIE0_CFG + Cap + 0x10U), (Lc & 0xFFFFU) & ~0x0103U);
        EpLnkCtl = MmioRead32 ((UINTN)(PA_PCIE0_CFG + Cap + 0x10U)) & 0xFFFFU;
        break;
      }
      Cap = (W >> 8) & 0xFCU;
    }
    ExtOff = 0x100U;
    for (UINT32 g = 0; g < 32U && ExtOff >= 0x100U && ExtOff < 0x1000U; g++) {
      UINT32 Hdr = MmioRead32 ((UINTN)(PA_PCIE0_CFG + ExtOff));
      if (Hdr == 0U || Hdr == 0xFFFFFFFFU) { break; }
      if ((Hdr & 0xFFFFU) == 0x001EU) {
        MmioWrite32 ((UINTN)(PA_PCIE0_CFG + ExtOff + 0x08U),
                     MmioRead32 ((UINTN)(PA_PCIE0_CFG + ExtOff + 0x08U)) & ~0x0FU);
        EpL1ssCtl = MmioRead32 ((UINTN)(PA_PCIE0_CFG + ExtOff + 0x08U));
        break;
      }
      ExtOff = (Hdr >> 20) & 0xFFCU;
    }
  }
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_PM_CTRL),
               MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_PM_CTRL)) | (1U << 5));
  DEBUG ((DEBUG_ERROR,
          "ShengPcie0Dxe: ASPM/L1SS OFF rcCap=%08x rcCtl=%04x epCtl=%04x rcL1ss=%08x epL1ss=%08x parfPm=%08x\n",
          MmioRead32 ((UINTN)(PA_PCIE0_DBI + 0x007CU)),
          MmioRead32 ((UINTN)(PA_PCIE0_DBI + DBI_LINK_CTRL_STAT)) & 0xFFFFU,
          EpLnkCtl, RcL1ssCtl, EpL1ssCtl,
          MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_PM_CTRL))));

  /* CRC-8 SID hash (exact match to g403_sid.c):
   * Clear all 256 slots while bypass is active, set hash(0x0100) = 0x01000100 (relSID=1 -> 0x1401), then clear bypass! */
  UINT32 SidCfg = MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_SID_BYPASS));
  if (!(SidCfg & 1U)) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SID_BYPASS), SidCfg | 1U);
    MemoryFence ();
  }
  for (UINT32 i = 0; i < 256U; i++) {
    MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SID_HASH_BASE + 4U * i), 0U);
  }
  UINT8 h1 = PcieCrc8 (0x0100U);
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SID_HASH_BASE + 4U * h1), 0x01000100U);
  MemoryFence ();
  MmioWrite32 ((UINTN)(PA_PCIE0_PARF + PARF_SID_BYPASS), SidCfg & ~1U);
  MemoryFence ();

  /* Ensure GIC-600 ITS (0x17140000) is disabled & quiescent; MADT GIC_MSI_FRAME(13) at 0x17110000 owns MSI SPIs 800..831 */
  UINT32 ItsCtlr = MmioRead32 ((UINTN)0x17140000ULL);
  if (ItsCtlr & 1U) {
    MmioWrite32 ((UINTN)0x17140000ULL, ItsCtlr & ~1U);
    for (UINT32 q = 0; q < 1000U; q++) {
      if (MmioRead32 ((UINTN)0x17140000ULL) & (1U << 31)) { break; }
      gBS->Stall (10);
    }
  }

  DEBUG ((DEBUG_ERROR,
          "ShengPcie0Dxe: G401/G403 OK EP=%08x CMD=%08x SUB=%08x B1F1=%08x B1D1=%08x h1=0x%02x sid_cfg=%08x->%08x\n",
          Ep00, EpCmd, Subsys, Ep01, Ep10, h1, SidCfg, MmioRead32 ((UINTN)(PA_PCIE0_PARF + PARF_SID_BYPASS))));

  SetupPcie0SmmuCoherentIdentity ();
  return EFI_SUCCESS;
}
