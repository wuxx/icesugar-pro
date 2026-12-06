# iCESugar-Pro SDRAM Test (LiteX)

An SDRAM (`IS42S16160B`, 32 MB) test project for the **iCESugar-Pro v1.3** board, built on
**LiteX / LiteDRAM**. The FPGA on this board is an `LFE5U-45F-7BG256C` (the board originally
shipped with an `LFE5U-25F-6BG256C`).

> **Measured result**: **SDRAM TEST RESULT: PASS (0 errors)** on this board — all nine test
> items pass over the full 32 MB.

## Design summary

| Item | Description |
| --- | --- |
| SoC | VexRiscv (32-bit) + LiteX BIOS, `csr_data_width=32` (the BIOS prints 8-bit, see below) |
| SDRAM | `IS42S16160B`: 4 bank × 8192 rows × 512 columns × 16 bit = **32 MB**, mapped at `0x40000000` |
| SDRAM PHY | LiteDRAM generic 1:1 SDR PHY (`GENSDRPHY`), same as the upstream iCESugar-Pro project |
| Clock | 25 MHz crystal → ECP5 PLL → 50 MHz system clock; the SDRAM clock is driven by the FPGA (ball R15, 180° phase shift) |
| Serial | On-board USB-CDC (iCELink) → FPGA ball B9 (TX) / A9 (RX), 115200 8N1 |
| LEDs | RGB LED: **A12 = test running (BLUE)**, **A11 = PASS (GREEN)**, **B11 = FAIL (RED)**, active high |
| Device / speed | nextpnr configured with `--45k --package CABGA256 --speed 7`, timing **57.81 MHz** ≥ 50 MHz → PASS |

The pin constraints are taken 1:1 from the reference LPF
`linux-on-litex-vexriscv/build/ulx3s/gateware_icesugar_pro_v1.3/top_bg256.lpf` and were
checked line by line against the **`icesugar-pro/schematic/iCESugar-Pro-v1.3.pdf` schematic**
(consistent), then cross-checked against the vendor example `icesugar-pro/src/*/uart_tx/top.lpf`
(TX = B9, RX = A9, clk = P6).

## The test case

The test program `sw/cmd_sdram_test.c` is compiled into the LiteX BIOS:

* **Runs automatically at power-up**: it runs once as soon as the SDRAM controller is initialised;
* **Can be re-run manually**: type the `sdramtest` command in the BIOS console.

Sequence:

0. **Harness self-test**: runs the same address/data tests in a free area of the internal SRAM
   (`_ebss` … `_fstack-4KB`). **A passing self-test proves the test code, the CPU and the
   wishbone bus are all fine**; a failure means the problem is not in the SDRAM itself;
1. `raw read` / `wrote A5A5A5xx`: prints the raw value read back from the bus and the value
   read back after writing;
2. `block walk 4KB`: writes and reads back 4 KB block by block to locate **the address from
   which the memory starts to fail**;
3. `address-bit walk`: writes one 32-bit word per address bit to detect stuck/aliased address
   lines;
4. `address lines`: writes a unique signature into every 4 KB page to detect address-line errors;
5. `data 0x00000000` / `0xFFFFFFFF` / `0x55-0xAA` / `walking 1s` / `random`: data patterns over
   the whole chip;
6. `litex memtest`: the bus/address/data test built into LiteX.

After every write the test performs `flush_cpu_dcache()` + `flush_l2_cache()` before reading
back, so the data really reaches the SDRAM.

Serial output format (on failure the first failing address, the expected value and the actual
value are printed as well):

```
Harness self-test (internal SRAM @0x01000800, 510 words):
  [address-bit walk    ] OK (0 errors)
  [sram 0x55/0xAA      ] OK (0 errors)
  [sram random         ] OK (0 errors)
HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)

  [raw read @0x40000000] 0xffffffff 0xffffffff ...
  [wrote A5A5A5xx]      0xa5a5a500 0xa5a5a501 ...
  [block walk 4KB]      OK (all 8192 blocks)
  [address-bit walk    ] OK (0 errors)
  [address lines       ] OK (0 errors)
  [data 0x00000000     ] OK (0 errors)
  ...
SDRAM TEST RESULT: PASS (0 errors)
```

If the SDRAM is faulty, the failure report looks like this:

```
SDRAM TEST RESULT: FAIL (<error count> errors)
  first error @0x40000001: expected 0xffffffff, got 0x00000000
```

## Directory layout

```
icesugar-sdram-test/
├── platform_icesugar_pro.py     # Board pin definitions (from top_bg256.lpf, checked against the schematic)
├── target_icesugar_pro_45f.py   # LiteX SoC target (CPU + SDRAM + UART + LED)
├── patch_bios.py                # Generates the patched BIOS (adds the command + auto-run at boot)
├── sw/cmd_sdram_test.c          # SDRAM test program (self-test + localisation diagnostics)
├── build.sh                     # One-shot build inside the Linux VM (main LiteX project)
├── flash_and_test.ps1           # Windows side: programming + serial capture + PASS/FAIL verdict
├── platform_icesugar_pro.bit    # Build artifact: bitstream measured as PASS, can be dropped into the DAPLink virtual disk
├── README.md                    # This document (Chinese)
└── README_en.md                 # This document (English)
```

Build artifacts are produced in `build/icesugar_pro_45f/gateware/`; running `./build.sh`
regenerates them.

## Usage

### 1. Build (inside the Linux VM 192.168.123.203)

```bash
cd /home/ubuntu/oss/icesugar-sdram-test
./build.sh
```

Artifact: `build/icesugar_pro_45f/gateware/platform_icesugar_pro.bit`

Toolchain: RISC-V compiler `/home/ubuntu/oss/.oss/opt/riscv32i/bin` (GCC 9.2.0);
yosys / nextpnr-ecp5 / ecppack are all available in the VM.

### 2. Program + test (on the Windows host, the board is connected to Windows directly)

```powershell
cd <project directory>
.\flash_and_test.ps1 -Bit .\platform_icesugar_pro.bit
```

* By default the bitstream is dragged onto the iCELink DAPLink virtual disk (`H:`);
  `-Method icesprog` uses JTAG/SPI flash instead;
* The serial port is **detected automatically** (by the iCELink CDC VID/PID), so a changed COM
  number after a board swap needs no edit;
* The script opens the serial port *before* programming so the power-up log is not missed; if the
  port is held by another program it retries for 30 seconds;
* Exit code: `0` = PASS, `1` = FAIL, `2` = error (no board / no output / timeout);
* The log is saved as `sdram_test_log.txt` next to the bitstream.

**Re-run the test without re-programming** (when the board is already sitting at the `litex>`
prompt):

```powershell
.\flash_and_test.ps1 -NoFlash -ConsoleCmd "sdramtest"
```

The script sends a `sdramtest` command to the console; the BIOS echoes it, executes it, and the
test runs once more before printing PASS/FAIL.

**Another way to re-run (reset and re-test)**:

```powershell
.\flash_and_test.ps1 -WaitReset
```

The script opens the serial port and waits; press the **RST button** on the iCELink and the FPGA
reloads the bitstream from the SPI flash, so the SDRAM test **runs again automatically**. The
script captures the output and reports PASS/FAIL. Handy when running a batch of boards and you
do not want to type commands by hand.

### 3. Manual re-run (BIOS console)

Type the following in the serial terminal (115200 8N1; the COM number depends on the board —
COM100 and COM102 have both been seen, use `-ComPort auto` to let the script detect it):

```
sdramtest
```

A quick self-test with the built-in LiteX commands also works:

```
memtest 0x40000000 0x2000000
```

> The BIOS patch comments out `boot_sequence()`: after the test the board stays at the `litex>`
> prompt instead of entering the "Booting from serial" handshake (which waits for a host reply
> and holds the console busy), so the test can be re-run manually from the console at any time.

## Serial link and bitstream packaging notes

**Serial pins** (checked line by line against the schematic): the on-board USB-CDC (iCELink)
connects to FPGA ball **B9 (TX) / A9 (RX)**. On `iCESugar-Pro-v1.3.pdf`: FPGA ball table
`PT42A → A9`, `PT38A → B9`; FPGA symbol ports `UART1_TX → A9`, `UART1_RX → B9`; iCELink side
`PA9 = UART1_TX`, `PA10 = UART1_RX`. This matches the vendor example
`src/45F/uart_tx/top.lpf` (`TX = B9`, `RX = A9`) and the LiteX-generated `top_bg256.lpf`
(`serial_tx = B9`, `serial_rx = A9`) exactly.

**The baud rate** is decided by the USB CDC `SET_LINE_CODING`, so **the terminal must be set to
the same rate as the UART inside the FPGA** (115200 8N1 for this project). The COM number may
change with the board; use `-ComPort auto` to let the script detect it.

**Do not use `ecppack --compress` when packaging the bitstream**: a short compressed bitstream
(~170 KB) written into the SPI flash is not reloaded by the FPGA at all (the board keeps running
the previous design, which looks like "programming did nothing"). Compressed bitstreams are only
suitable for direct JTAG/SRAM programming. The correct invocation is the same as LiteX's:

```bash
ecppack <config> --svf <out>.svf --bit <out>.bit --bootaddr 0     # no compression, ~1.1 MB
```

Also, the header and tail produced by `ecppack` should be byte-identical to those of the vendor
image — compare the first 64 bytes with `xxd` to confirm the packaging is correct.

## Tunable parameters

`target_icesugar_pro_45f.py` supports:

| Parameter | Default | Description |
| --- | --- | --- |
| `--device` | `LFE5U-45F-7BG256C` | Target device |
| `--sys-clk-freq` | `50e6` | System clock (the SDRAM clock follows it) |
| `--sdram-rate` | `1:1` | `1:1` full rate / `1:2` half rate (more timing margin at half rate) |
| `--sdram-phase` | `180` | SDRAM clock phase shift (degrees) |
| `--max-sdram-size` | `0x2000000` | Mapped size (32 MB physical) |

## Measured result

### PASS (automatic run at power-up)

Measured with the final bitstream (BIOS with `boot_sequence()` skipped, timing 57.81 MHz):

```
SDRAM TEST RESULT: PASS (0 errors)
--- end of SDRAM test ---
--============== Boot ==================--
--============= Console ================--
litex>
```

Full test output:

```
Memtest OK
Memspeed at 0x40000000...   Writes: 98 Mbps   Reads: 89 Mbps

HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)

  [raw read @0x40000000] 0xffffffff 0xffffffff ...      ← uninitialised SDRAM content
  [wrote A5A5A5xx]      0xa5a5a500 0xa5a5a501 ...      ← written value reads back identically
  [block walk 4KB]      OK (all 8192 blocks)             ← whole 32 MB, block by block
  [address-bit walk    ] OK (0 errors)
  [address lines       ] OK (0 errors)
  [data 0x00000000     ] OK (0 errors)
  [data 0xFFFFFFFF     ] OK (0 errors)
  [data 0x55/0xAA      ] OK (0 errors)
  [data walking 1s     ] OK (0 errors)
  [data random         ] OK (0 errors)
  [litex memtest       ] Memtest OK
SDRAM TEST RESULT: PASS (0 errors)
```

### PASS (manual re-run from the console)

Pressing Enter at the `litex>` prompt is echoed by the BIOS, which prints the prompt again;
typing `sdramtest` is echoed and executed, and the test runs through again from the top:

```
litex>
sdramtest
--- iCESugar-Pro SDRAM test (IS42S16160B) ---
SDRAM base   : 0x40000000
SDRAM size   : 33554432 bytes (32 MB)
CPU          : VexRiscv @ 50MHz
Harness self-test (internal SRAM @0x01000800, 510 words):
  [address-bit walk    ] OK (0 errors)
  [sram 0x55/0xAA      ] OK (0 errors)
  [sram random         ] OK (0 errors)
HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)

SDRAM tests:
  ...
  [litex memtest       ] Memtest OK
SDRAM TEST RESULT: PASS (0 errors)
litex>
```

**A few conclusions**

1. **The test case itself is reliable**: the harness self-test reports `HARNESS SELF-TEST: PASS`
   in the internal SRAM, which proves the CPU, the wishbone bus, the cache flush and the test
   algorithm are all fine — so if the SDRAM section FAILs, the problem can be attributed to the
   SDRAM side and not to the test program or the FPGA configuration;
2. **The gate-level netlist and the pins were checked line by line**: `sdram_clock` is driven by
   an ODDRX1F, `cs_n`/`cke` are driven by the DFI, DQ is a bidirectional IO; the pins match the
   schematic `iCESugar-Pro-v1.3.pdf` line by line (SDRAM_A0→H15, DQ0→F16, nWE→A15, nCS→A14,
   BA0→G15, …);
3. This test case can be used for **incoming inspection** and for re-inspecting the SDRAM after
   the memory chip or the whole board has been replaced.

### Performance reference (50 MHz / 1:1 / GENSDRPHY)

| Metric | Measured |
| --- | --- |
| Write bandwidth | 98 Mbps |
| Read bandwidth | 89 Mbps |

## Notes

* **The LiteX source tree is not modified**: `patch_bios.py` copies the BIOS to
  `build/bios_patched` and patches the copy; the Builder then replaces the `bios` software
  package with that copy;
* Board schematic: `icesugar-pro/schematic/iCESugar-Pro-v1.3.pdf`;
  SDRAM datasheet: `icesugar-pro/doc/IS42S16160B.pdf` (16M × 16 bit, 4 bank × 8192 rows × 512
  columns);
* The LiteX in the same VM is the 2021-08 version; the BIOS prints `CSR: 8-bit data` (the LiteX
  default CSR width).
