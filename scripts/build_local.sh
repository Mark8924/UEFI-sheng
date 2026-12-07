#!/usr/bin/env bash
set -euo pipefail
# Local build of BOTH daily (UEFI-sheng.img) and test (UEFI-sheng-test.img) inside persistent winuefi-builder container
case "${SHENG_12GB_MEMORY_MAP:-0}" in
  0|1) ;;
  *) echo "SHENG_12GB_MEMORY_MAP must be 0 or 1" >&2; exit 2 ;;
esac
cd /work
iasl -p /winuefi/AcpiTables/SSDT_Sheng /winuefi/AcpiTables/SSDT_Sheng.asl
python3 - << 'PY'
import re
from pathlib import Path
ci = Path("/winuefi/.github/workflows/ci.yml").read_text()
m = re.search(r"python3 - << 'PY'\n(.*?)\n          PY", ci, re.S)
assert m, "Could not extract patch script from ci.yml"
code = "\n".join(line[10:] if line.startswith("          ") else line for line in m.group(1).splitlines())
code = code.replace('"uefi-src/', '"/work/').replace("'uefi-src/", "'/work/").replace('"winuefi/', '"/winuefi/').replace("'winuefi/", "'/winuefi/")
exec(compile(code, "ci_patch", "exec"), {"re": re})
PY

if [[ "${SHENG_12GB_MEMORY_MAP:-0}" == 1 ]]; then
  memory_map="/work/Platforms/Xiaomi/shengPkg/Library/MemoryMapLib/MemoryMapLib.c"
  { printf '#define SHENG_12GB_MEMORY_MAP 1\n'; cat "$memory_map"; } > "${memory_map}.tmp"
  mv "${memory_map}.tmp" "$memory_map"
fi

pack_img() {
  local fd_path="$1"
  local out_name="$2"
  cat /work/BootShim/BootShim.bin "$fd_path" | gzip -9 -c > /winuefi/out_local/uefi.fd.gz
  cat /winuefi/out_local/uefi.fd.gz /winuefi/Resources/sheng.dtb > /winuefi/out_local/uefi_kernel_dtb
  OUT_IMG="/winuefi/out_local/${out_name}" python3 - << 'PY'
import os, struct
from pathlib import Path
k = Path("/winuefi/out_local/uefi_kernel_dtb").read_bytes()
psize = 4096
def pad(b):
    rem = len(b) % psize
    return b + (b"\x00" * (psize - rem) if rem else b"")
# Android Boot Image v4 header (1584 bytes padded to 4096) — required by HyperOS 3 (OS3.0.303.0+) ABL!
hdr = bytearray(psize)
struct.pack_into("<8sIIII", hdr, 0, b"ANDROID!", len(k), 0, 0, 1584)
struct.pack_into("<I", hdr, 40, 4)  # header_version = 4
Path(os.environ["OUT_IMG"]).write_bytes(bytes(hdr) + pad(k))
print("Packaged v4", os.environ["OUT_IMG"])
PY
  rm -f /winuefi/out_local/uefi.fd.gz /winuefi/out_local/uefi_kernel_dtb
}

export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
mkdir -p /winuefi/out_local
make -C /work/BootShim REQUIRES_KERNEL_HEADER=1 FD_BASE=0xA7100000 FD_SIZE=0x00300000
make -C /winuefi/BootShim FD_BASE=0xA7100000 FD_SIZE=0x00300000
cp /winuefi/BootShim/BootShim.Dualboot.bin /winuefi/out_local/BootShim.Dualboot.bin

# 1. Clean shengPkg + patched library objects to prevent stale mtime bugs, then build Daily UEFI-sheng.img
rm -rf /work/Build/shengPkg/DEBUG_CLANGPDB/AARCH64/shengPkg \
       /work/Build/shengPkg/DEBUG_CLANGPDB/AARCH64/Silicon/Qualcomm/QcomPkg/Library/PlatformBootManagerLib \
       /work/Build/shengPkg/DEBUG_CLANGPDB/AARCH64/Silicon/Silicium/SiliciumPkg/Library/FrameBufferSerialPortLib
python3 ./build_uefi.py -d sheng -r DEBUG
FD=$(find /work/Build/shengPkg -name "*.fd" | head -n 1)
cp "$FD" /winuefi/out_local/SILICIUM_UEFI.fd
pack_img "$FD" "UEFI-sheng.img"

# 2. Incremental rebuild Test UEFI-sheng-test.img (misc BCB fastboot latch + Gunyah WDT guard; NO SDAM 0x04!)
BG_C="/work/Platforms/Xiaomi/shengPkg/Drivers/ShengBootGuardDxe/ShengBootGuardDxe.c"
PBM_C="/work/Silicon/Qualcomm/QcomPkg/Library/PlatformBootManagerLib/PlatformBootManager.c"
cp "$PBM_C" "${PBM_C}.daily"
{ echo "#define SHENG_FASTBOOT_TEST_BUILD 1"; cat "$BG_C"; } > "${BG_C}.tmp" && mv "${BG_C}.tmp" "$BG_C"
{ echo "#define SHENG_FASTBOOT_TEST_BUILD 1"; cat "$PBM_C"; } > "${PBM_C}.tmp" && mv "${PBM_C}.tmp" "$PBM_C"
python3 ./build_uefi.py -d sheng -r DEBUG
FD_TEST=$(find /work/Build/shengPkg -name "*.fd" | head -n 1)
cp "$FD_TEST" /winuefi/out_local/SILICIUM_UEFI_TEST.fd
pack_img "$FD_TEST" "UEFI-sheng-test.img"
# Restore daily ShengBootGuardDxe.c & PlatformBootManager.c in /work
cp /winuefi/Drivers/ShengBootGuardDxe/ShengBootGuardDxe.c "$BG_C"
mv "${PBM_C}.daily" "$PBM_C"

ls -lh /winuefi/out_local/UEFI-sheng.img /winuefi/out_local/UEFI-sheng-test.img
echo "LOCAL_UEFI_BOTH_OK"
