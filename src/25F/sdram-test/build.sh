#!/usr/bin/env bash
#
# Build the iCESugar-Pro (LFE5U-25F-6BG256C) SDRAM test bitstream.
#
# Everything runs inside the Linux VM:
#   - RISC-V compiler : /home/ubuntu/oss/.oss/opt/riscv32i/bin (GCC 9.2.0)
#   - yosys / nextpnr-ecp5 / ecppack : /usr/local/bin, /usr/bin
#
# Output: build/icesugar_pro_25f/gateware/platform_icesugar_pro.bit
#
# Extra arguments are forwarded to the LiteX builder, e.g.:
#   ./build.sh --sdram-rate 1:2
#   ./build.sh --sys-clk-freq 40e6
#

set -e
cd "$(dirname "$(readlink -f "$0")")"

# RISC-V toolchain used to build the LiteX BIOS.
export PATH="/home/ubuntu/oss/.oss/opt/riscv32i/bin:$PATH"

echo "== toolchain =="
for t in riscv32-unknown-elf-gcc yosys nextpnr-ecp5 ecppack; do
    printf "%-24s " "$t"
    command -v "$t" || { echo "MISSING"; exit 1; }
done
riscv32-unknown-elf-gcc --version | head -1

echo
echo "== build =="
python3 target_icesugar_pro_25f.py \
    --build \
    --output-dir build/icesugar_pro_25f \
    "$@"

echo
echo "== artifacts =="
ls -l build/icesugar_pro_25f/gateware/platform_icesugar_pro.bit
echo "LPF: build/icesugar_pro_25f/gateware/platform_icesugar_pro.lpf"
