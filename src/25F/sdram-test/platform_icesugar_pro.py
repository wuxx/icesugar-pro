#
# iCESugar-Pro platform (Lattice ECP5) for LiteX -- 25F version.
#
# Board : iCESugar-Pro v1.3
# FPGA  : LFE5U-25F-6BG256C  (24k LUT / 56 EBR, pin-compatible with 45F/85F in CABGA256)
# SDRAM : IS42S16160B, 32MB (4 banks x 8192 rows x 512 cols x 16 bit)
# Flash : W25Q256JV, 32MB
# Clk   : 25MHz oscillator on P6
#
# Pin constraints are taken 1:1 from the reference LPF:
#   /home/ubuntu/oss/linux-on-litex-vexriscv/build/ulx3s/gateware_icesugar_pro_v1.3/top_bg256.lpf
# and cross-checked against the vendor examples (src/*/uart_tx/top.lpf):
#   TX = B9 (iCELink UART3 RX), RX = A9, clk = P6.
#
# The RGB LED (D3) is driven from {B11, A11, A12}.  The net names below come
# from the board schematic (iCESugar-Pro-v1.3.pdf):
#
#   ball B11 = PT49A = RED   anode  (2.7K to GND) -> high level = red ON
#   ball A11 = PT53A = GREEN anode  (2.7K to GND) -> high level = green ON
#   ball A12 = PT53B = BLUE  anode  (1K   to GND) -> high level = blue ON
#
# user_led3..7 (R1..R5) are broken out to the extension header.
#

from litex.build.generic_platform import *
from litex.build.lattice import LatticePlatform


_io = [
    # Clk / Rst ------------------------------------------------------------------------------------
    ("clk25", 0, Pins("P6"),  IOStandard("LVCMOS33")),
    ("rst",   0, Pins("L14"), IOStandard("LVCMOS33")),

    # Serial: on-board USB-CDC UART (iCELink) wired to the FPGA balls below -----------------------------
    ("serial", 0,
        Subsignal("tx", Pins("B9"), IOStandard("LVCMOS33")),
        Subsignal("rx", Pins("A9"), IOStandard("LVCMOS33")),
    ),

    # SDRAM: IS42S16160B (32MB, plain SDR) -------------------------------------------------------------
    ("sdram_clock", 0, Pins("R15"), IOStandard("LVCMOS33")),
    ("sdram", 0,
        Subsignal("a", Pins(
            "H15 B13 B12 J16 J15 R12 K16 R13 T13 K15 A13 R14 T14"), IOStandard("LVCMOS33")),
        Subsignal("dq", Pins(
            "F16 E15 F15 D14 E16 C15 D16 B15 R16 P16 P15 N16 N14 M16 M15 L15"), IOStandard("LVCMOS33")),
        Subsignal("we_n",  Pins("A15"), IOStandard("LVCMOS33")),
        Subsignal("ras_n", Pins("B16"), IOStandard("LVCMOS33")),
        Subsignal("cas_n", Pins("G16"), IOStandard("LVCMOS33")),
        Subsignal("cs_n",  Pins("A14"), IOStandard("LVCMOS33")),
        Subsignal("cke",   Pins("L16"), IOStandard("LVCMOS33")),
        Subsignal("ba",    Pins("G15 B14"), IOStandard("LVCMOS33")),
        Subsignal("dm",    Pins("C16 T15"), IOStandard("LVCMOS33")),
        Misc("PULLMODE=NONE"),
        Misc("DRIVE=4"),
        Misc("SLEWRATE=FAST"),
    ),

    # LEDs -------------------------------------------------------------------------------------------
    ("user_led", 0, Pins("B11"), IOStandard("LVCMOS33")), # RGB LED, RED   (PT49A)
    ("user_led", 1, Pins("A11"), IOStandard("LVCMOS33")), # RGB LED, GREEN (PT53A)
    ("user_led", 2, Pins("A12"), IOStandard("LVCMOS33")), # RGB LED, BLUE  (PT53B)
    ("user_led", 3, Pins("R1"),  IOStandard("LVCMOS33")), # ext. header
    ("user_led", 4, Pins("R2"),  IOStandard("LVCMOS33")), # ext. header
    ("user_led", 5, Pins("R3"),  IOStandard("LVCMOS33")), # ext. header
    ("user_led", 6, Pins("R4"),  IOStandard("LVCMOS33")), # ext. header
    ("user_led", 7, Pins("R5"),  IOStandard("LVCMOS33")), # ext. header

    # SPI SD-Card ------------------------------------------------------------------------------------
    ("spisdcard", 0,
        Subsignal("clk",  Pins("J12"), IOStandard("LVCMOS33")),
        Subsignal("mosi", Pins("H12"), IOStandard("LVCMOS33")),
        Subsignal("cs_n", Pins("G12"), IOStandard("LVCMOS33")),
        Subsignal("miso", Pins("K12"), IOStandard("LVCMOS33")),
    ),
]


class Platform(LatticePlatform):
    default_clk_name = "clk25"
    default_clk_period = 1e9/25e6

    def __init__(self, device="LFE5U-25F-6BG256C", toolchain="trellis", **kwargs):
        LatticePlatform.__init__(self, device, _io, toolchain=toolchain, **kwargs)

    def do_finalize(self, fragment):
        LatticePlatform.do_finalize(self, fragment)
        # 25MHz input oscillator
        self.add_period_constraint(self.lookup_request("clk25", loose=True), 1e9/25e6)
