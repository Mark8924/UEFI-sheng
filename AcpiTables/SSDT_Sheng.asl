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
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x01C00000,         // Address Base
                    0x00010000,         // Address Length
                    )
                Memory32Fixed (ReadWrite,
                    0x60000000,         // Address Base
                    0x00100000,         // Address Length
                    )
            })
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
