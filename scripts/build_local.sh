#!/usr/bin/env bash
set -euo pipefail
# Local incremental build of WinUEFI-sheng.img inside persistent winuefi-builder ARM64 container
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
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
python3 ./build_uefi.py -d sheng -r DEBUG
FD=$(find /work/Build/shengPkg -name "*.fd" | head -n 1)
echo "Built FD=$FD"
make -C /work/BootShim REQUIRES_KERNEL_HEADER=1 FD_BASE=0xA7100000 FD_SIZE=0x00300000
mkdir -p /winuefi/out_local
cp "$FD" /winuefi/out_local/SILICIUM_UEFI.fd
cat /work/BootShim/BootShim.bin "$FD" | gzip -9 -c > /winuefi/out_local/uefi.fd.gz
cat /winuefi/out_local/uefi.fd.gz /winuefi/Resources/sheng.dtb > /winuefi/out_local/uefi_kernel_dtb
python3 - << 'PY'
import struct, hashlib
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
Path("/winuefi/out_local/WinUEFI-sheng.img").write_bytes(bytes(hdr) + pad(k))
print("LOCAL_WINUEFI_8GB_OK")
PY
rm -f /winuefi/out_local/uefi.fd.gz /winuefi/out_local/uefi_kernel_dtb
ls -lh /winuefi/out_local/WinUEFI-sheng.img
