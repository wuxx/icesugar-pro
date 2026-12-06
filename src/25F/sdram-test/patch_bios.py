#!/usr/bin/env python3
#
# Patch the LiteX BIOS so that the iCESugar-Pro SDRAM test is integrated:
#
#   * "cmd_sdram_test.c" is added to the BIOS commands (console command "sdramtest"),
#   * "sdram_test_run()" is called right after the SDRAM controller initialisation,
#     so the test runs automatically at boot,
#   * the serial boot handshake ("boot_sequence()") is skipped so that the console
#     stays usable (the test result / a manual re-run can be reached on the UART).
#
# The stock LiteX tree is NOT modified: a patched copy is created in build/bios_patched
# and handed to the LiteX Builder as the "bios" software package.
#
# Usage:
#   python3 patch_bios.py [dst_dir]
#

import os
import shutil
import sys


def litex_root():
    """Root of the LiteX tree (…/litex/litex/soc/software/bios)."""
    env = os.environ.get("LITEX_DIR")
    if env:
        return os.path.join(os.path.abspath(env), "litex")
    import litex
    return os.path.dirname(os.path.dirname(os.path.abspath(litex.__file__)))


# BIOS main.c: run the quick SDRAM check once the SDRAM controller is initialised.
# The *full* test suite is only run on demand (console command "sdramtest"),
# because it takes a couple of minutes.
MAIN_C_ANCHOR = (
    '\tif (sdr_ok !=1)\n'
    '\t\tprintf("Memory initialization failed\\n");\n'
    '\tprintf("\\n");\n'
)
MAIN_C_PATCH = (
    '\tif (sdr_ok !=1)\n'
    '\t\tprintf("Memory initialization failed\\n");\n'
    '\tprintf("\\n");\n'
    '#ifdef CSR_SDRAM_BASE\n'
    '\t/* LED self-test + quick read/write check (the full suite is manual). */\n'
    '\tsdram_boot_check();\n'
    '#endif\n'
)

# BIOS main.c: prototype of the test entry point.
MAIN_C_PROTO_ANCHOR = "static void boot_sequence(void)\n"
MAIN_C_PROTO_PATCH = "extern void sdram_boot_check(void);\n\nstatic void boot_sequence(void)\n"

# BIOS main.c: stay in the console after the test (the serial boot handshake would
# otherwise swallow the console and block any manual re-run).
MAIN_C_BOOT_ANCHOR = "\t\tboot_sequence();\n"
MAIN_C_BOOT_PATCH  = "\t\t/* boot_sequence(); */ /* Skipped: stay in the console for the SDRAM test. */\n"

# BIOS Makefile: build our command file.
MAKEFILE_ANCHOR = "\t  cmd_mem.o\t\t\t\\\n"
MAKEFILE_PATCH  = "\t  cmd_mem.o\t\t\t\\\n\t  cmd_sdram_test.o\t\t\\\n"


def patch_bios(dst_dir=None, src_cmd=None):
    here     = os.path.dirname(os.path.abspath(__file__))
    bios_src = os.path.join(litex_root(), "litex", "soc", "software", "bios")
    src_cmd  = src_cmd or os.path.join(here, "sw", "cmd_sdram_test.c")
    dst_dir  = dst_dir or os.environ.get("PATCH_BIOS_DIR") or os.path.join(here, "build", "bios_patched")

    if not os.path.isdir(bios_src):
        raise RuntimeError("LiteX BIOS sources not found: {}".format(bios_src))
    if not os.path.isfile(src_cmd):
        raise RuntimeError("SDRAM test source not found: {}".format(src_cmd))

    # 1/ Copy the stock BIOS.
    if os.path.isdir(dst_dir):
        shutil.rmtree(dst_dir)
    shutil.copytree(bios_src, dst_dir)

    # 2/ Add our command.
    shutil.copy(src_cmd, os.path.join(dst_dir, "cmds", "cmd_sdram_test.c"))

    # 3/ Build it.
    mk_path = os.path.join(dst_dir, "Makefile")
    with open(mk_path) as f:
        mk = f.read()
    if "cmd_sdram_test.o" not in mk:
        if MAKEFILE_ANCHOR not in mk:
            raise RuntimeError("BIOS Makefile anchor not found (version mismatch?)")
        mk = mk.replace(MAKEFILE_ANCHOR, MAKEFILE_PATCH, 1)
        with open(mk_path, "w") as f:
            f.write(mk)

    # 4/ Auto-run the test at boot.
    main_path = os.path.join(dst_dir, "main.c")
    with open(main_path) as f:
        main_c = f.read()
    if "sdram_boot_check" not in main_c:
        if MAIN_C_ANCHOR not in main_c:
            raise RuntimeError("BIOS main.c anchor not found (version mismatch?)")
        if MAIN_C_PROTO_ANCHOR not in main_c:
            raise RuntimeError("BIOS main.c prototype anchor not found (version mismatch?)")
        main_c = main_c.replace(MAIN_C_ANCHOR, MAIN_C_PATCH, 1)
        main_c = main_c.replace(MAIN_C_PROTO_ANCHOR, MAIN_C_PROTO_PATCH, 1)
        with open(main_path, "w") as f:
            f.write(main_c)

    # 5/ Stay in the console after the test.
    if MAIN_C_BOOT_ANCHOR in main_c:
        main_c = main_c.replace(MAIN_C_BOOT_ANCHOR, MAIN_C_BOOT_PATCH, 1)
        with open(main_path, "w") as f:
            f.write(main_c)

    print("[patch_bios] patched BIOS in {}".format(dst_dir))
    return dst_dir


if __name__ == "__main__":
    patch_bios(sys.argv[1] if len(sys.argv) > 1 else None)
