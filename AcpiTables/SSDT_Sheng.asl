/*
 * SSDT_Sheng.asl - Xiaomi Pad 6S Pro (sheng / SM8550) Windows 11 ARM64
 * Interrupt-driven ACPI device enumeration SSDT (verified directly against
 * decompiled sheng.dtb / mainline sm8550.dtsi + sm8550-xiaomi-sheng.dts).
 */
DefinitionBlock ("SSDT_Sheng.aml", "SSDT", 2, "XIAOMI", "SHENGWIN", 0x00000003)
{
    Scope (\_SB)
    {
        /* Adreno 740 GPU (GIC_SPI 300 -> GSIV 332) + MDSS/MDP (GIC_SPI 83 -> GSIV 115) */
        Device (GPU0)
        {
            Name (_HID, "QCOM0740")
            Name (_CID, "SHENG0740")
            Name (_UID, 0)
            Name (_CCA, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x03D00000, 0x00040000) /* KGSL-3D0 */
                Memory32Fixed (ReadWrite, 0x03D6A000, 0x00016000) /* GMU Core */
                Memory32Fixed (ReadWrite, 0x03D90000, 0x0000A000) /* GPUCC */
                Memory32Fixed (ReadWrite, 0x03DA0000, 0x00040000) /* KGSL-SMMU */
                Memory32Fixed (ReadWrite, 0x0AE00000, 0x00090000) /* MDSS/MDP */
                Memory32Fixed (ReadWrite, 0x0AF00000, 0x00020000) /* DISP_CC */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 332, 115 }
            })
        }

        /* SM8550 EPSS CPU DVFS (0x17D90000..0x17D93FFF) & TSENS0..2 TM (0x0C271000..0x0C273FFF) */
        Device (PERF)
        {
            Name (_HID, "SHNG0001")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x17D90000, 0x00004000) /* EPSS L3/Silver/Gold/Gold+ */
                Memory32Fixed (ReadWrite, 0x0C271000, 0x00003000) /* TSENS0/1/2 TM */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 538, 539, 540 }
            })
        }

        /* Novatek NT36532E GENI SPI Touchscreen & Pen (Zero-Polling, QUP1 SE4 0x00A90000, SPI 0x165 -> GSIV 389) */
        Device (TPL0)
        {
            Name (_HID, "NVTK3653")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x00A90000, 0x00004000) /* QUP1 SE4 GENI SPI */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 389 }
            })
        }

        /* Nanosic WN8030 Magnetic POGO Keyboard & Touchpad (Zero-Polling, QUP2 SE1 0x00884000, SPI 0x247 -> GSIV 615) */
        Device (KBD0)
        {
            Name (_HID, "NANO8030")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x00884000, 0x00004000) /* QUP2 SE1 I2C9 @0x4c */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 615 }
            })
        }

        /* Qualcomm WCN7850 PCIe Wi-Fi 6E & BT 5.3 */
        Device (WCN0)
        {
            Name (_HID, "QCOM7850")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x01C00000, 0x00010000) /* PCIe0 PARF */
                Memory32Fixed (ReadWrite, 0x60000000, 0x00100000) /* PCIe0 ECAM */
            })
        }

        /* SM8550 ADSP AudioReach + WCD9380 + 6x Cirrus CS35L43 (Sec MI2S, QUP2 SE0 + QUP1 SE5) */
        Device (AUD0)
        {
            Name (_HID, "SHNG0002")
            Name (_CID, "S23A8550")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        /* PM8550 PMIC GLINK Battery, MIPPS Charging & GPIO Keys */
        Device (PWR0)
        {
            Name (_HID, "SHNG0003")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        /* Qualcomm SSC Sensor Hub & FPC1020 Fingerprint */
        Device (SNS0)
        {
            Name (_HID, "SHNG0004")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        /* SM8550 CAMSS/CCI Cameras: S5KJN1, OV02B1B, OV32D40 */
        Device (CAM0)
        {
            Name (_HID, "SHNG0005")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x0AC00000, 0x00020000) /* CAMSS / CCI0 / CCI1 */
                Memory32Fixed (ReadWrite, 0x0AD00000, 0x00010000) /* CAMCC */
            })
        }

        /* Qualcomm USB-C Companion (PS5169 DP Mux @0x28 + FSA4480 @0x42; DWC3 0x0A600000 owned by DSDT_MTP.URS0) */
        Device (USB1)
        {
            Name (_HID, "SHNG0006")
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }
    }
}
