#!/usr/bin/env bash
set -euo pipefail
# Local build of BOTH daily (UEFI-sheng.img) and test (UEFI-sheng-test.img) inside persistent winuefi-builder container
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
exec(compile(code, "ci_patch", "exec"), {})
PY

pack_img() {
  local fd_path="$1"
  local out_name="$2"
  cat /work/BootShim/BootShim.bin "$fd_path" | gzip -9 -c > /winuefi/out_local/uefi.fd.gz
  cat /winuefi/out_local/uefi.fd.gz /winuefi/Resources/sheng.dtb > /winuefi/out_local/uefi_kernel_dtb
  OUT_IMG="/winuefi/out_local/${out_name}" python3 - << 'PY'
import os, struct, hashlib
from pathlib import Path
k = Path("/winuefi/out_local/uefi_kernel_dtb").read_bytes()
psize = 4096
def pad(b):
    rem = len(b) % psize
    return b + (b"\x00" * (psize - rem) if rem else b"")
h = hashlib.sha1()
h.update(k); h.update(struct.pack("<I", len(k)))
h.update(b""); h.update(struct.pack("<I", 0))
h.update(b""); h.update(struct.pack("<I", 0))
id_bytes = h.digest() + b"\x00" * 12
hdr = bytearray(psize)
struct.pack_into("<8sIIIIIIIIII", hdr, 0,
    b"ANDROID!", len(k), 0x00008000, 0, 0x02000000, 0, 0x00F00000, 0x00000100, psize, 0, 0)
hdr[576:608] = id_bytes
Path(os.environ["OUT_IMG"]).write_bytes(bytes(hdr) + pad(k))
print("Packaged", os.environ["OUT_IMG"])
PY
  rm -f /winuefi/out_local/uefi.fd.gz /winuefi/out_local/uefi_kernel_dtb
}

export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
mkdir -p /winuefi/out_local
make -C /work/BootShim REQUIRES_KERNEL_HEADER=1 FD_BASE=0xA7100000 FD_SIZE=0x00300000

# 1. Clean shengPkg objects to prevent stale mtime bugs, then build Daily UEFI-sheng.img
rm -rf /work/Build/shengPkg/DEBUG_CLANGPDB/AARCH64/shengPkg
python3 ./build_uefi.py -d sheng -r DEBUG
FD=$(find /work/Build/shengPkg -name "*.fd" | head -n 1)
cp "$FD" /winuefi/out_local/SILICIUM_UEFI.fd
pack_img "$FD" "UEFI-sheng.img"

# 2. Incremental rebuild Test UEFI-sheng-test.img (SDAM 0x04 latch + Gunyah WDT guard)
SEC_C="/work/Platforms/Xiaomi/shengPkg/Library/ShengPlatformSecLib/ShengPlatformSecLib.c"
BG_C="/work/Platforms/Xiaomi/shengPkg/Drivers/ShengBootGuardDxe/ShengBootGuardDxe.c"
{ echo "#define SHENG_AUTO_FASTBOOT_REBOOT 1"; cat "$SEC_C"; } > "${SEC_C}.tmp" && mv "${SEC_C}.tmp" "$SEC_C"
{ echo "#define SHENG_FASTBOOT_TEST_BUILD 1"; cat "$BG_C"; } > "${BG_C}.tmp" && mv "${BG_C}.tmp" "$BG_C"
python3 ./build_uefi.py -d sheng -r DEBUG
FD_TEST=$(find /work/Build/shengPkg -name "*.fd" | head -n 1)
cp "$FD_TEST" /winuefi/out_local/SILICIUM_UEFI_TEST.fd
pack_img "$FD_TEST" "UEFI-sheng-test.img"
# Restore daily ShengPlatformSecLib.c & ShengBootGuardDxe.c in /work
cp /winuefi/Library/ShengPlatformSecLib/ShengPlatformSecLib.c "$SEC_C"
cp /winuefi/Drivers/ShengBootGuardDxe/ShengBootGuardDxe.c "$BG_C"

ls -lh /winuefi/out_local/UEFI-sheng.img /winuefi/out_local/UEFI-sheng-test.img
echo "LOCAL_UEFI_BOTH_OK"
