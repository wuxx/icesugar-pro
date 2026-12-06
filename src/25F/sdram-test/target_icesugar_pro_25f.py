#!/usr/bin/env python3
#
# LiteX SoC for the iCESugar-Pro (LFE5U-25F-6BG256C) with an SDRAM test.
#
#   CPU  : VexRiscv (32-bit, bare-metal, LiteX BIOS)
#   RAM  : IS42S16160B SDRAM (32MB) driven by LiteDRAM (generic 1:1 SDR PHY)
#   UART : on-board USB-CDC serial (FPGA balls B9/A9), 115200 8N1
#   LED  : RGB LED (B11 = RED, A11 = GREEN, A12 = BLUE) + 5 LEDs broken out to R1..R5
#
# The LiteX BIOS is patched by patch_bios.py so that:
#   * the SDRAM test runs automatically right after the SDRAM controller init,
#   * the same test is available as the "sdramtest" console command,
#   * the verdict is shown on the RGB LED:
#       PASS -> green blinking, FAIL -> red blinking.
#
# Build (inside the Linux VM):
#   ./build.sh
#

import argparse

from migen import *

from litex.build.io import DDROutput
from litex.build.lattice.trellis import trellis_args, trellis_argdict

from litex.soc.cores.clock import *
from litex.soc.integration.soc_core import *
from litex.soc.integration.soc_sdram import *
from litex.soc.integration.builder import *
from litex.soc.cores.gpio import GPIOOut

from litedram.modules import IS42S16160
from litedram.phy import GENSDRPHY, HalfRateGENSDRPHY

from platform_icesugar_pro import Platform
import patch_bios


# CRG ----------------------------------------------------------------------------------------------

class _CRG(Module):
    def __init__(self, platform, sys_clk_freq, sdram_rate="1:1", sdram_phase=90):
        self.clock_domains.cd_sys    = ClockDomain()
        if sdram_rate == "1:2":
            self.clock_domains.cd_sys2x    = ClockDomain()
            self.clock_domains.cd_sys2x_ps = ClockDomain(reset_less=True)
        else:
            self.clock_domains.cd_sys_ps = ClockDomain(reset_less=True)

        # # #

        # Clk / Rst
        clk25 = platform.request("clk25")
        rst   = platform.request("rst")

        # PLL
        self.submodules.pll = pll = ECP5PLL()
        self.comb += pll.reset.eq(rst)          # iCESugar-Pro: rst is active HIGH
        pll.register_clkin(clk25, 25e6)
        pll.create_clkout(self.cd_sys,    sys_clk_freq)
        if sdram_rate == "1:2":
            pll.create_clkout(self.cd_sys2x,    2*sys_clk_freq)
            pll.create_clkout(self.cd_sys2x_ps, 2*sys_clk_freq, phase=180)
        else:
            pll.create_clkout(self.cd_sys_ps, sys_clk_freq, phase=sdram_phase)

        # SDRAM clock: the FPGA drives the SDRAM clock (ball R15)
        sdram_clk = ClockSignal("sys2x_ps" if sdram_rate == "1:2" else "sys_ps")
        self.specials += DDROutput(1, 0, platform.request("sdram_clock"), sdram_clk)


# BaseSoC ------------------------------------------------------------------------------------------

class BaseSoC(SoCCore):
    def __init__(self, device="LFE5U-25F-6BG256C", sys_clk_freq=int(50e6),
        sdram_rate="1:1", sdram_phase=90, **kwargs):

        platform = Platform(device=device)

        # SoCCore -----------------------------------------------------------------------------------
        SoCCore.__init__(self, platform, sys_clk_freq,
            ident         = "LiteX SoC on iCESugar-Pro 25F (SDRAM test)",
            ident_version = True,
            **kwargs)

        # CRG ---------------------------------------------------------------------------------------
        self.submodules.crg = _CRG(platform, sys_clk_freq,
            sdram_rate  = sdram_rate,
            sdram_phase = sdram_phase,
        )
        # Constrain the system clock so that nextpnr checks the real timing.
        self.platform.add_period_constraint(self.crg.cd_sys.clk, 1e9/sys_clk_freq)

        # SDR SDRAM: IS42S16160B (32MB) --------------------------------------------------------------
        if not self.integrated_main_ram_size:
            sdrphy_cls = HalfRateGENSDRPHY if sdram_rate == "1:2" else GENSDRPHY
            self.submodules.sdrphy = sdrphy_cls(platform.request("sdram"))
            self.add_sdram("sdram",
                phy                     = self.sdrphy,
                module                  = IS42S16160(sys_clk_freq, sdram_rate),
                origin                  = self.mem_map["main_ram"],
                size                    = kwargs.get("max_sdram_size", 0x2000000), # 32MB (physical)
                l2_cache_size           = kwargs.get("l2_size", 8192),
                l2_cache_min_data_width = kwargs.get("min_l2_data_width", 128),
                l2_cache_reverse        = True,
            )

        # LEDs --------------------------------------------------------------------------------------
        # bit0 = B11 (RED), bit1 = A11 (GREEN), bit2 = A12 (BLUE), bit3..7 = R1..R5
        self.submodules.leds = GPIOOut(Cat(platform.request_all("user_led")))
        self.add_csr("leds")


# Build --------------------------------------------------------------------------------------------

def main():
    parser = argparse.ArgumentParser(description="LiteX SoC on iCESugar-Pro 25F (SDRAM test)")
    builder_args(parser)
    soc_sdram_args(parser)   # also adds the soc_core arguments
    trellis_args(parser)
    parser.add_argument("--build",         action="store_true", help="Build bitstream")
    parser.add_argument("--device",        default="LFE5U-25F-6BG256C",
        help="FPGA device (default=LFE5U-25F-6BG256C)")
    parser.add_argument("--sys-clk-freq",  default=50e6, type=float,
        help="System clock frequency (default=50MHz)")
    parser.add_argument("--sdram-rate",    default="1:1",
        help="SDRAM rate 1:1 Full Rate (default) or 1:2 Half Rate")
    parser.add_argument("--sdram-phase",   default=180, type=int,
        help="SDRAM clock phase shift in degrees (default=180)")
    args = parser.parse_args()

    soc = BaseSoC(device          = args.device,
        sys_clk_freq     = int(float(args.sys_clk_freq)),
        sdram_rate       = args.sdram_rate,
        sdram_phase      = args.sdram_phase,
        **soc_sdram_argdict(args))

    builder = Builder(soc, **builder_argdict(args))

    # Use a patched LiteX BIOS: it adds the "sdramtest" console command and runs the
    # SDRAM test automatically right after the SDRAM controller initialisation.
    # The stock LiteX tree is left untouched.
    patched_bios = patch_bios.patch_bios()
    builder.software_packages = [(n, d) for (n, d) in builder.software_packages if n != "bios"]
    builder.add_software_package("bios", src_dir=patched_bios)

    builder.build(**trellis_argdict(args), run=args.build)


if __name__ == "__main__":
    main()
