# UEFI-sheng

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

Mu-Silicium UEFI firmware, **Sharky Boot Menu**, custom DXE drivers, and SM8550/`sheng` ACPI tables for booting Windows 11 26H2 ARM64 on Xiaomi Pad 6S Pro 12.4 (`sheng`, SM8550).

## Key Components

- **Sharky Boot Menu & Dual-Boot Boot Flow** (`Include/SharkyBootMenu.h`, `Include/SharkyBootMenuFont.h`, `Include/BootResetCore.h`):
  - Full-screen graphical Windows / HyperOS boot selector with silent Mu-Silicium boot and black framebuffer clear
  - Automatic refresh of active `boot_a` A/B retry attributes on Windows boot
- **Custom DXE Drivers** (`Drivers/`):
  - `ShengUfsHcDxe`: UFS 4.0 host controller bring-up
  - `ShengPcie0Dxe`: PCIe0 ECAM / WCN7850 link initialization
  - `ShengBootGuardDxe`: Early-boot watchdog for unattended fastboot recovery
- **SM8550 / `sheng` ACPI Tables** (`AcpiTables/`):
  - `SSDT_Sheng.asl` / `.aml`: Enumerates all modular SharkyWoA Windows ARM64 drivers (`GPU0`, `EPSS`, `IRIS`, `WCN7850`, `AUDIO`, `POWER`, `TOUCH`, `KBD`, `SENSORS`, `CAM`, `USB`)
  - `IORT_Sheng.aml`, `MCFG_Sheng.aml`, `APIC*.aml`, `DSDT_MTP.aml`, `FACP.aml`, `GTDT.aml`, `PPTT.aml`, `SPCR.aml`, `DBG2.aml`, `CSRT.aml`

Part of [`SharkyWoA/SharkyWoA-sheng`](https://github.com/SharkyWoA/SharkyWoA-sheng). Pairs with upstream `Project-Silicium/Mu-Silicium` / `Silicium-ACPI` (`Kailua`).

## 12 GiB memory map

Use the 12 GiB fallback when building locally for a physical 12 GiB sheng. It applies when firmware cannot prepare a memory map from the ABL device tree.

```bash
docker exec -e SHENG_12GB_MEMORY_MAP=1 winuefi-builder bash /winuefi/scripts/build_local.sh
```

The resulting images in `out_local/` are intended for the 12 GiB model. Builds without this option use the standard 8 GiB fallback.

## License

This project is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License** as published by the Free Software Foundation, either **version 3** of the License, or (at your option) any later version (`AGPL-3.0-or-later`).

This program is distributed in the hope that it will be useful, but **WITHOUT ANY WARRANTY**; without even the implied warranty of **MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE**. See the [LICENSE](LICENSE) file for the full GNU Affero General Public License v3.0 text.
