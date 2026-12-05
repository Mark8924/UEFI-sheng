# WinUEFI-sheng

Mu-Silicium UEFI firmware and SM8550/sheng ACPI tables for booting Windows 11 ARM64
on Xiaomi Pad 6S Pro (`sheng`, SM8550).

- Pairs with `UniXNU/uefi-sheng` (`shengPkg`) + `Project-Silicium/Silicium-ACPI` (`Kailua`)
- Adds `AcpiTables/SSDT_Sheng.asl` enumerating all modular `sheng` Windows drivers
- Retains `ShengBootGuardDxe` early-boot watchdog for unattended fastboot recovery

## License

This repository is licensed under the **GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`)**. See [LICENSE](LICENSE) for the full license text.
