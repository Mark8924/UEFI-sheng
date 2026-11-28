/*
 * Intel ACPI Component Architecture
 * AML/ASL+ Disassembler version 20230628 (64-bit version)
 * Copyright (c) 2000 - 2023 Intel Corporation
 * 
 * Disassembling to symbolic ASL+ operators
 *
 * Disassembly of Platforms/Xiaomi/shengPkg/AcpiTables/SSDT_Sheng.aml, Sat Nov 28 01:59:51 2026
 *
 * Original Table Header:
 *     Signature        "SSDT"
 *     Length           0x000002EE (750)
 *     Revision         0x02
 *     Checksum         0x80
 *     OEM ID           "XIAOMI"
 *     OEM Table ID     "SHENGWIN"
 *     OEM Revision     0x00000003 (3)
 *     Compiler ID      "INTL"
 *     Compiler Version 0x20230628 (539166248)
 */
DefinitionBlock ("", "SSDT", 2, "XIAOMI", "SHENGWIN", 0x00000003)
{
    Scope (\_SB)
    {
        Device (GPU0)
        {
            Name (_HID, "QCOM0740")  // _HID: Hardware ID
            Name (_CID, "SHENG0740")  // _CID: Compatible ID
            Name (_UID, Zero)  // _UID: Unique ID
            Name (_CCA, Zero)  // _CCA: Cache Coherency Attribute
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x03D00000,         // Address Base
                    0x00040000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x03D6A000,         // Address Base
                    0x00016000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x03D90000,         // Address Base
                    0x0000A000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x03DA0000,         // Address Base
                    0x00040000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x0AE00000,         // Address Base
                    0x00090000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x0AF00000,         // Address Base
                    0x00020000,         // Address Length
                    )
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                {
                    0x0000014C,
                    0x00000073,
                }
            })
        }

        Device (PERF)
        {
            Name (_HID, "SHNG0001")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x17D90000,         // Address Base
                    0x00004000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x0C271000,         // Address Base
                    0x00003000,         // Address Length
                    )
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                {
                    0x0000021A,
                    0x0000021B,
                    0x0000021C,
                }
            })
        }

        Device (TPL0)
        {
            Name (_HID, "NVTK3653")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x00A90000,         // Address Base
                    0x00004000,         // Address Length
                    )
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, ,, )
                {
                    0x000000F0,
                }
            })
        }

        Device (KBD0)
        {
            Name (_HID, "NANO8030")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x00884000,         // Address Base
                    0x00004000,         // Address Length
                    )
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, ,, )
                {
                    0x000000F0,
                }
            })
        }

        Device (WCN0)
        {
            Name (_HID, "QCOM7850")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status (disabled: native PCI0 + qcwlanhmt8380 owns WCN7850)
            {
                Return (Zero)
            }
        }

        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A08"))  // PCI Express Root Bridge
            Name (_CID, EisaId ("PNP0A03"))  // PCI Root Bridge
            Name (_UID, Zero)
            Name (_SEG, Zero)
            Name (_BBN, Zero)
            Name (_CCA, One)                 // Hardware DMA coherent (sm8550.dtsi dma-coherent)

            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }

            Name (_PRT, Package (0x04)
            {
                // sm8550.dtsi pcie0 interrupt-map: SPI 149..152 -> GSIV 181..184 (0xB5..0xB8)
                Package (0x04) { 0x0000FFFF, 0x00, Zero, 0x000000B5 },
                Package (0x04) { 0x0000FFFF, 0x01, Zero, 0x000000B6 },
                Package (0x04) { 0x0000FFFF, 0x02, Zero, 0x000000B7 },
                Package (0x04) { 0x0000FFFF, 0x03, Zero, 0x000000B8 }
            })

            Name (_CRS, ResourceTemplate ()
            {
                WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                    0x0000,             // Granularity
                    0x0000,             // Range Minimum (Bus 0)
                    0x0001,             // Range Maximum (Bus 1)
                    0x0000,             // Translation Offset
                    0x0002,             // Length (2 buses)
                    ,, )
                DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed, NonCacheable, ReadWrite,
                    0x00000000,         // Granularity
                    0x60300000,         // Range Minimum (sm8550.dtsi pcie0 MEM)
                    0x63FFFFFF,         // Range Maximum
                    0x00000000,         // Translation Offset
                    0x03D00000,         // Length (61 MiB)
                    ,, , AddressRangeMemory, TypeStatic)
            })

            Name (SUPP, Zero)
            Name (CTRL, Zero)

            Method (_OSC, 4, NotSerialized)
            {
                CreateDWordField (Arg3, Zero, CDW1)
                If ((Arg0 == ToUUID ("33db4d5b-1ff7-401c-9657-7441c03dd766")))
                {
                    CreateDWordField (Arg3, 0x04, CDW2)
                    CreateDWordField (Arg3, 0x08, CDW3)
                    SUPP = CDW2
                    CTRL = CDW3
                    If ((Arg1 != One))
                    {
                        CDW1 |= 0x08
                    }
                    // Grant PCIe Native Hot Plug / PME / AER / Capability control
                    CTRL &= 0x1F
                    If ((CDW3 != CTRL))
                    {
                        CDW1 |= 0x10
                    }
                    CDW3 = CTRL
                    Return (Arg3)
                }
                Else
                {
                    CDW1 |= 0x04
                    Return (Arg3)
                }
            }
        }

        Device (AUD0)
        {
            Name (_HID, "SHNG0002")  // _HID: Hardware ID
            Name (_CID, "S23A8550")  // _CID: Compatible ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
        }

        Device (PWR0)
        {
            Name (_HID, "SHNG0003")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
        }

        Device (SNS0)
        {
            Name (_HID, "SHNG0004")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, ,, )
                {
                    0x000000F0,
                }
            })
        }

        Device (CAM0)
        {
            Name (_HID, "SHNG0005")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x0AC00000,         // Address Base
                    0x00020000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x0AD00000,         // Address Base
                    0x00010000,         // Address Length
                    )
            })
        }

        Device (USB1)
        {
            Name (_HID, "SHNG0006")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
        }

        Device (BTH0)
        {
            Name (_HID, "QCOM85B0")
            Name (_UID, Zero)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x00898000, 0x00004000)
                Memory32Fixed (ReadWrite, 0x008C0000, 0x00002000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                {
                    0x00000276,
                }
            })
        }

        Device (KEY0)
        {
            Name (_HID, "SHNG0007")
            Name (_UID, Zero)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                {
                    0x00000201,
                }
            })
        }
    }
}
