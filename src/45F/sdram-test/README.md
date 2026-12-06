# iCESugar-Pro SDRAM 测试用例（LiteX）

针对 **iCESugar-Pro v1.3**（主芯片为 `LFE5U-45F-7BG256C`，原厂型号是 `LFE5U-25F-6BG256C`）的
SDRAM（`IS42S16160B`，32MB）测试工程，基于 **LiteX / LiteDRAM**。

> **实测结论**：在该板上实测 **SDRAM TEST RESULT: PASS (0 errors)** —— 全片 32MB 九项测试全部通过。

## 设计要点

| 项目 | 说明 |
| --- | --- |
| SoC | VexRiscv（32 位）+ LiteX BIOS，`csr_data_width=32`（BIOS 打印为 8-bit，见下） |
| SDRAM | `IS42S16160B`：4 bank × 8192 行 × 512 列 × 16bit = **32MB**，映射到 `0x40000000` |
| SDRAM PHY | LiteDRAM 通用 1:1 SDR PHY（`GENSDRPHY`），与上游 iCESugar-Pro 工程一致 |
| 时钟 | 25MHz 晶振 → ECP5 PLL → 50MHz 系统时钟；SDRAM 时钟由 FPGA 输出（ball R15，相移 180°） |
| 串口 | 板上 USB-CDC（iCELink）→ FPGA ball B9(TX)/A9(RX)，115200 8N1 |
| 指示灯 | RGB LED：**A12=测试中（蓝）**，**A11=PASS（绿）**，**B11=FAIL（红）**，高电平点亮 |
| 器件/速度 | nextpnr 按 `--45k --package CABGA256 --speed 7` 配置，时序 **57.81MHz** ≥ 50MHz PASS |

引脚约束 1:1 来自参考 LPF
`linux-on-litex-vexriscv/build/ulx3s/gateware_icesugar_pro_v1.3/top_bg256.lpf`，
并已与 **`icesugar-pro/schematic/iCESugar-Pro-v1.3.pdf` 原理图逐条比对**（一致），
同时与官方例程 `icesugar-pro/src/*/uart_tx/top.lpf`（TX=B9、RX=A9、clk=P6）交叉核对。

## 测试用例

测试程序 `sw/cmd_sdram_test.c` 被编进 LiteX BIOS：

* **上电自动执行**：SDRAM 控制器初始化完成后立刻跑一遍；
* **可手动重跑**：BIOS 控制台输入 `sdramtest` 命令。

流程：

0. **测试机自检**（Harness self-test）：在片内 SRAM 的空闲区（`_ebss` ~ `_fstack-4KB`）跑同一套
   地址/数据测试。**自检 PASS 说明测试代码、CPU、wishbone 总线都正常**，
   失败则说明问题不在 SDRAM 本身；
1. `raw read` / `wrote A5A5A5xx`：直接打印总线上读回的原始值与写入后的回读值；
2. `block walk 4KB`：逐 4KB 块写读，定位**从哪个地址开始失效**；
3. `address-bit walk`：每个地址位各写一个 32 位字，查地址线粘连/别名；
4. `address lines`：每个 4KB 页写唯一签名，查地址线错误；
5. `data 0x00000000` / `0xFFFFFFFF` / `0x55-0xAA` / `walking 1s` / `random`：全片数据模式；
6. `litex memtest`：LiteX 自带的 bus/address/data 测试。

每次写完都会 `flush_cpu_dcache()` + `flush_l2_cache()` 再回读，确保数据真的落到 SDRAM。

串口输出格式（失败时会额外打印首个出错地址、期望值与实际值）：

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

若 SDRAM 有问题，失败时输出形如：

```
SDRAM TEST RESULT: FAIL (<错误计数> errors)
  first error @0x40000001: expected 0xffffffff, got 0x00000000
```

## 目录结构

```
icesugar-sdram-test/
├── platform_icesugar_pro.py     # 板级引脚定义（来自 top_bg256.lpf，已与原理图核对）
├── target_icesugar_pro_45f.py   # LiteX SoC 目标（CPU + SDRAM + UART + LED）
├── patch_bios.py                # 生成打过补丁的 BIOS（加命令 + 上电自动跑）
├── sw/cmd_sdram_test.c          # SDRAM 测试程序（含自检与定位诊断）
├── build.sh                     # 虚拟机内一键编译（LiteX 主工程）
├── flash_and_test.ps1           # Windows 侧：烧录 + 串口采集 + PASS/FAIL 判定
├── platform_icesugar_pro.bit    # 编译产物：已实测 PASS 的位流，可直接拖进 DAPLink 虚拟盘
├── README.md                    # 本文档（中文）
└── README_en.md                 # 本文档的英文版
```

编译产物在 `build/icesugar_pro_45f/gateware/`，运行 `./build.sh` 会重新生成。

## 使用方法

### 1. 编译（在 Linux 虚拟机 192.168.123.203 内）

```bash
cd /home/ubuntu/oss/icesugar-sdram-test
./build.sh
```

产物：`build/icesugar_pro_45f/gateware/platform_icesugar_pro.bit`

工具链：RISC-V 编译器 `/home/ubuntu/oss/.oss/opt/riscv32i/bin`（GCC 9.2.0），
yosys / nextpnr-ecp5 / ecppack 均已在虚拟机中。

### 2. 烧录 + 测试（在 Windows 主机上，开发板直连 Windows）

```powershell
cd <本工程目录>
.\flash_and_test.ps1 -Bit .\platform_icesugar_pro.bit
```

* 默认用 iCELink DAPLink 虚拟磁盘（`H:`）拖拽烧录；也可用 `-Method icesprog` 走 JTAG/SPI Flash；
* 串口端口**自动识别**（按 iCELink CDC 的 VID/PID 找），换板后 COM 号变了也不用改；
* 脚本会先打开串口再烧录，避免漏掉上电日志；端口被别的程序占用时会重试 30 秒；
* 退出码：`0` = PASS，`1` = FAIL，`2` = 异常（未检测到板卡/无输出/超时）；
* 日志保存在 bitstream 同目录的 `sdram_test_log.txt`。

**不重新烧录、只重跑一次测试**（板子已停在 `litex>` 提示符时）：

```powershell
.\flash_and_test.ps1 -NoFlash -ConsoleCmd "sdramtest"
```

脚本会往控制台发一条 `sdramtest` 命令，BIOS 回显并执行，测试重跑一遍后输出 PASS/FAIL。

**另一种复测方式（按复位键重测）**：

```powershell
.\flash_and_test.ps1 -WaitReset
```

脚本会打开串口并等待，你按一下 iCELink 上的 **RST 复位键**，
FPGA 重新从 SPI Flash 加载 bitstream，SDRAM 测试会**自动再跑一遍**，
脚本自动抓取并判定 PASS/FAIL。适合批量测试时不想手工敲命令的场景。

### 3. 手动复测（BIOS 控制台）

串口（115200 8N1；COM 号因板而异，实测见过 COM100 / COM102，用 `-ComPort auto` 让脚本自动识别）里输入：

```
sdramtest
```

也可以用 LiteX 自带命令做快速自检：

```
memtest 0x40000000 0x2000000
```

> BIOS 补丁把 `boot_sequence()` 注释掉了：测试跑完直接停在 `litex>` 提示符，
> 不会再进 "Booting from serial" 的握手等待（那里会一直等主机应答，把控制台占住），
> 因此可以随时在控制台里手动重跑测试。

## 串口与位流打包注意事项

**串口引脚**（已按原理图逐条核对）：板上 USB-CDC（iCELink）→ FPGA ball **B9(TX) / A9(RX)**。
原理图 `iCESugar-Pro-v1.3.pdf` 上：FPGA 球脚表 `PT42A → A9`、`PT38A → B9`；
FPGA 符号端口 `UART1_TX → A9`、`UART1_RX → B9`；iCELink 侧 `PA9 = UART1_TX`、
`PA10 = UART1_RX`。与厂商例程 `src/45F/uart_tx/top.lpf`（`TX = B9`、`RX = A9`）
以及 LiteX 生成的 `top_bg256.lpf`（`serial_tx = B9`、`serial_rx = A9`）完全一致。

**波特率**由 USB CDC 的 `SET_LINE_CODING` 决定，**终端必须设成和 FPGA 内 UART 相同的速率**
（本工程 115200 8N1）。换板后 COM 号可能变化，用 `-ComPort auto` 让脚本自动识别即可。

**打包位流时不要用 `ecppack --compress`**：压缩后的短位流（约 170 KB）写进 SPI Flash 后，
FPGA 根本不会重新配置（板子保持旧设计，表现就是"烧了没反应"），
压缩位流只适合 JTAG/SRAM 直刷。正确做法与 LiteX 一致：

```bash
ecppack <config> --svf <out>.svf --bit <out>.bit --bootaddr 0     # 不压缩，~1.1 MB
```

另外，`ecppack` 生成的位流头尾应与厂商镜像逐字节一致，可用 `xxd` 对比前 64 字节确认打包方式没问题。

## 可调参数

`target_icesugar_pro_45f.py` 支持：

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `--device` | `LFE5U-45F-7BG256C` | 目标器件 |
| `--sys-clk-freq` | `50e6` | 系统时钟（SDRAM 随之变化） |
| `--sdram-rate` | `1:1` | `1:1` 全速 / `1:2` 半速（半速时序余量更大） |
| `--sdram-phase` | `180` | SDRAM 时钟相移（度） |
| `--max-sdram-size` | `0x2000000` | 映射大小（物理 32MB） |

## 实测结果

### PASS（上电自动执行）

用最终版位流（BIOS 跳过 `boot_sequence()`、时序 57.81MHz）实测：

```
SDRAM TEST RESULT: PASS (0 errors)
--- end of SDRAM test ---
--============== Boot ==================--
--============= Console ================--
litex>
```

完整测试项：

```
Memtest OK
Memspeed at 0x40000000...   Writes: 98 Mbps   Reads: 89 Mbps

HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)

  [raw read @0x40000000] 0xffffffff 0xffffffff ...      ← 未初始化的 SDRAM 内容
  [wrote A5A5A5xx]      0xa5a5a500 0xa5a5a501 ...      ← 写入立刻读回，一致
  [block walk 4KB]      OK (all 8192 blocks)             ← 整片 32MB 逐块写读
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

### PASS（控制台手动重跑）

在 `litex>` 提示符下回车，BIOS 正常回显并重新打印提示符；输入 `sdramtest` 后命令被回显、
执行，测试完整重跑一遍：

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

**几点结论**

1. **测试用例本身可靠**：自检在片内 SRAM 上 `HARNESS SELF-TEST: PASS`，
   说明 CPU、wishbone 总线、缓存刷新、测试算法都正常 —— 因此一旦 SDRAM 段 FAIL，
   可以确定是 SDRAM 侧的问题，而不是测试程序或 FPGA 配置；
2. **门级网表与引脚已逐条核对**：`sdram_clock` 由 ODDRX1F 驱动、
   `cs_n`/`cke` 由 DFI 驱动、DQ 为双向 IO；引脚与原理图 `iCESugar-Pro-v1.3.pdf`
   逐条一致（SDRAM_A0→H15、DQ0→F16、nWE→A15、nCS→A14、BA0→G15 …）；
3. 本测试用例可用于**来料检验**，以及更换 SDRAM 芯片或整板之后的 SDRAM 复检。

### 性能参考（50MHz / 1:1 / GENSDRPHY）

| 指标 | 实测 |
| --- | --- |
| 写带宽 | 98 Mbps |
| 读带宽 | 89 Mbps |

## 备注

* **不修改 LiteX 源码树**：`patch_bios.py` 把 BIOS 复制到 `build/bios_patched` 后再打补丁，
  Builder 里把 `bios` 软件包替换成这份副本；
* 板卡原理图：`icesugar-pro/schematic/iCESugar-Pro-v1.3.pdf`，
  SDRAM 器件手册：`icesugar-pro/doc/IS42S16160B.pdf`（16M × 16bit，4 bank × 8192 行 × 512 列）；
* 同一台虚拟机的 LiteX 是 2021-08 版本，BIOS 打印 `CSR: 8-bit data`（LiteX 默认 CSR 宽度）。
