# iCESugar-Pro 25F SDRAM 测试用例（LiteX）

针对 **iCESugar-Pro v1.3**（主芯片 `LFE5U-25F-6BG256C`，即该板的原厂型号）的
SDRAM（`IS42S16160B`，32MB）测试工程，基于 **LiteX / LiteDRAM**。

> **LED 判定**：测试 **通过 → 绿灯闪烁**（ball `A11` / `PT53A`），
> 测试 **失败 → 红灯闪烁**（ball `B11` / `PT49A`），测试过程中 **蓝灯常亮**（ball `A12` / `PT53B`）。

> **实测结论**：在 `LFE5U-25F-6BG256C` 的 iCESugar-Pro v1.3 上实测
> **SDRAM TEST RESULT: PASS (0 errors)** —— 全片 32MB 全部测试项通过，随后进入绿灯闪烁状态。

## 设计要点

| 项目 | 说明 |
| --- | --- |
| SoC | VexRiscv（32 位）+ LiteX BIOS，`csr_data_width=32`（BIOS 打印为 8-bit，见文末备注） |
| SDRAM | `IS42S16160B`：4 bank × 8192 行 × 512 列 × 16bit = **32MB**，映射到 `0x40000000` |
| SDRAM PHY | LiteDRAM 通用 1:1 SDR PHY（`GENSDRPHY`），与上游 iCESugar-Pro 工程一致 |
| 时钟 | 25MHz 晶振 → ECP5 PLL → 50MHz 系统时钟；SDRAM 时钟由 FPGA 输出（ball R15，相移 180°） |
| 串口 | 板上 USB-CDC（iCELink）→ FPGA ball B9(TX)/A9(RX)，115200 8N1 |
| 指示灯 | RGB LED：**B11 = 红（PT49A）**、**A11 = 绿（PT53A）**、**A12 = 蓝（PT53B）**，高电平点亮 |
| 器件/速度 | nextpnr 按 `--25k --package CABGA256 --speed 6` 配置，时序 **58.46MHz** ≥ 50MHz PASS |

25F 器件资源占用（nextpnr 报告）：

| 资源 | 占用 | 比例 |
| --- | --- | --- |
| `TRELLIS_SLICE` | 4238 / 12144 | 34% |
| `TRELLIS_IO` | 51 / 197 | 25% |
| `DP16KD`（EBR） | 45 / 56 | **80%** |
| `MULT18X18D` | 4 / 28 | 14% |

> 25F 只有 24k LUT / 56 EBR，**EBR 已用到 80%**：L2 缓存（8KB）占了其中大部分。
> 如果后续要在同一工程里再加功能，优先考虑减小 `l2_size`，否则会放不下。

引脚约束 1:1 来自参考 LPF
`linux-on-litex-vexriscv/build/ulx3s/gateware_icesugar_pro_v1.3/top_bg256.lpf`，
并已与 **`icesugar-pro/schematic/iCESugar-Pro-v1.3.pdf` 原理图逐条比对**（一致），
同时与官方例程 `icesugar-pro/src/25F/uart_tx/top.lpf`（TX=B9、RX=A9、clk=P6）交叉核对。

> `LFE5U-25F` / `LFE5U-45F` / `LFE5U-85F` 在 `CABGA256` 封装内球脚兼容，
> 因此同一块 iCESugar-Pro 换不同速度等级的芯片时，SDRAM/串口/LED 引脚完全相同。

## LED 指示逻辑

RGB LED（原理图器件 `D3`）的三个阳极分别由 FPGA 驱动，阴极各自串电阻接地，
所以 **高电平点亮、低电平熄灭**：

| 颜色 | FPGA 球脚 | 原理图网络 | 驱动电平 | 含义 |
| --- | --- | --- | --- | --- |
| 蓝 Blue | `A12` | `PT53B`（1K） | 高电平 | 测试进行中 |
| 绿 Green | `A11` | `PT53A`（2.7K） | 高电平 | **PASS**（绿灯闪烁） |
| 红 Red | `B11` | `PT49A`（2.7K） | 高电平 | **FAIL**（红灯闪烁） |

> **踩过的坑（很隐蔽）**：LiteX 生成的 `csr.h` 里，CSR 字段的宏叫
> **`CSR_<csr>_<field>_ADDR` / `CSR_<csr>_<field>_SIZE`**（旧版本才是 `..._BASE`）。
> 如果用 `#ifdef CSR_LEDS_OUT_BASE` 来判断"LED CSR 是否存在"，
> 判断永远为假 → 写 CSR 的函数被编译成**空函数** → **FPGA 从头到尾没驱动过 LED**，
> 但编译、时序、串口、SDRAM 测试全部正常，灯就是不亮，非常难查。
> 本工程用三种宏名一起判断，并且在都找不到时 `#warning` 报错，避免再次静默失效。

测试结束后进入**闪烁判定**状态：

* 绿灯闪烁 = 通过；
* 红灯闪烁 = 失败；
* 闪烁期间在串口上每 500ms 打印一个 `.`，方便远程确认软件确实在翻转 LED；
* **在串口控制台按任意可打印字符键可停止闪烁**，回到 LiteX 的 `litex>` 提示符，
  方便继续手动复测（闪烁默认不停止，直到按键）。
  只认可打印字符：USB-CDC 串口重新打开时会把波特率/break 之类的杂散字节送进 UART，
  这些不会打断闪烁判定（产线上接了 PC 也不会把绿灯判据停掉）。

## 测试用例

测试程序 `sw/cmd_sdram_test.c` 被编进 LiteX BIOS，**默认只做快速的基本读写测试**，
完整测试用例改为**手动调用**（完整跑一遍要两分多钟，没必要每次上电都跑）。

### 上电自动执行（默认，约半分钟）

1. **LED 自检**：红 → 绿 → 蓝 → 三色全亮，各 0.4s，共两轮。
   用来肉眼确认**哪个物理灯对应哪个球脚**（顺便验证 FPGA 能不能驱动这三个灯）；
2. **测试机自检**（Harness self-test）：在片内 SRAM 的空闲区（`_ebss` ~ `_fstack-4KB`）
   跑同一套地址/数据测试。**自检 PASS 说明测试代码、CPU、wishbone 总线都正常**，
   失败则说明问题不在 SDRAM 本身；
3. **基本读写测试**（全片 32MB）：
   * `address-bit walk`：每个地址位各写一个 32 位字，查地址线粘连/别名；
   * `address lines`：每个 4KB 页写唯一签名，查地址线错误；
   * `data 0x55/0xAA`：全片写读一种交替数据模式；
4. 判定：**绿灯闪烁 = 通过，红灯闪烁 = 失败**。

### 手动调用（BIOS 控制台）

| 命令 | 内容 | 耗时 |
| --- | --- | --- |
| `sdramcheck` | 与上电自动执行的基本读写测试相同 | 约半分钟 |
| `sdramtest` | **完整测试用例**（下面列的全部项目） | 约 2～3 分钟 |
| `ledtest` | 红→绿→蓝→三色全亮各闪两轮，用于核对 LED 接线和球脚对应 | 约 3 秒 |

完整测试用例额外包含：

* `raw read` / `wrote A5A5A5xx`：直接打印总线上读回的原始值与写入后的回读值；
* `block walk 4KB`：逐 4KB 块写读，定位**从哪个地址开始失效**；
* `data 0x00000000` / `0xFFFFFFFF` / `walking 1s` / `random`：其余数据模式；
* `litex memtest`：LiteX 自带的 bus/address/data 测试。

每次写完都会 `flush_cpu_dcache()` + `flush_l2_cache()` 再回读，确保数据真的落到 SDRAM。

串口输出格式（失败时会额外打印首个出错地址、期望值与实际值）：

```
LED self-test (RED=B11/PT49A, GREEN=A11/PT53A, BLUE=A12/PT53B):
  RED   GREEN BLUE  ALL
  RED   GREEN BLUE  ALL

--- iCESugar-Pro SDRAM quick check (IS42S16160B) ---
FPGA          : LFE5U-25F-6BG256C
SDRAM base   : 0x40000000
SDRAM size   : 33554432 bytes (32 MB)
CPU          : VexRiscv @ 50MHz
LEDs         : BLUE=A12 (running), GREEN=A11 (PASS), RED=B11 (FAIL)
Harness self-test (internal SRAM @0x01000800, 510 words):
  [address-bit walk    ] OK (0 errors)
  [sram 0x55/0xAA      ] OK (0 errors)
  [sram random         ] OK (0 errors)
HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)

SDRAM tests:
  [address-bit walk    ] OK (0 errors)
  [address lines       ] OK (0 errors)
  [data 0x55/0xAA      ] OK (0 errors)
SDRAM TEST RESULT: PASS (0 errors)
--- end of SDRAM test ---

  [VERDICT] GREEN LED blinking (press any key on the console to stop)
```

若 SDRAM 有问题，失败时输出形如：

```
SDRAM TEST RESULT: FAIL (<错误计数> errors)
  first error @0x40000001: expected 0xffffffff, got 0x00000000
--- end of SDRAM test ---
  [VERDICT] RED LED blinking (press any key on the console to stop)
```

## 目录结构

```
25F/sdram-test/
├── platform_icesugar_pro.py     # 板级引脚定义（来自 top_bg256.lpf，已与原理图核对）
├── target_icesugar_pro_25f.py   # LiteX SoC 目标（CPU + SDRAM + UART + LED）
├── patch_bios.py                # 生成打过补丁的 BIOS（加命令 + 上电自动跑）
├── sw/cmd_sdram_test.c          # SDRAM 测试程序（含自检、定位诊断与 LED 判定闪烁）
├── build.sh                     # 虚拟机内一键编译（LiteX 主工程）
├── flash_and_test.ps1           # Windows 侧：烧录 + 串口采集 + PASS/FAIL 判定
├── platform_icesugar_pro.bit    # 编译产物：位流，可直接拖进 DAPLink 虚拟盘
├── README.md                    # 本文档（中文）
└── README_en.md                 # 本文档的英文版
```

编译产物在 `build/icesugar_pro_25f/gateware/`，运行 `./build.sh` 会重新生成。

## 使用方法

### 1. 编译（在 Linux 虚拟机 192.168.123.203 内）

```bash
cd /home/ubuntu/oss/icesugar-pro/src/25F/sdram-test
./build.sh
```

产物：`build/icesugar_pro_25f/gateware/platform_icesugar_pro.bit`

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

**只看灯、不用电脑**：烧录完成后板子会自己跑测试并用绿灯/红灯给出判定，
适合产线来料检验（操作员只看灯即可）。

**不重新烧录、只重跑一次测试**（板子已停在 `litex>` 提示符时）：

```powershell
.\flash_and_test.ps1 -NoFlash -ConsoleCmd "sdramcheck"   # 快速读写检查（约半分钟）
.\flash_and_test.ps1 -NoFlash -ConsoleCmd "sdramtest"    # 完整测试用例（约 2~3 分钟）
```

脚本会往控制台发一条命令，BIOS 回显并执行，测试重跑一遍后输出 PASS/FAIL。

**另一种复测方式（按复位键重测）**：

```powershell
.\flash_and_test.ps1 -WaitReset
```

脚本会打开串口并等待，你按一下 iCELink 上的 **RST 复位键**，
FPGA 重新从 SPI Flash 加载 bitstream，上电自动执行的**快速读写检查**会再跑一遍，
脚本自动抓取并判定 PASS/FAIL。适合批量测试时不想手工敲命令的场景。

### 3. 手动复测（BIOS 控制台）

串口（115200 8N1；COM 号因板而异，用 `-ComPort auto` 让脚本自动识别）里输入：

```
sdramcheck      # 快速基本读写检查（与上电自动执行的一致）
sdramtest       # 完整测试用例
ledtest         # 红/绿/蓝依次闪，核对 LED 接线
```

也可以用 LiteX 自带命令做快速自检：

```
memtest 0x40000000 0x2000000
```

> BIOS 补丁把 `boot_sequence()` 注释掉了：测试跑完直接停在 `litex>` 提示符，
> 不会再进 "Booting from serial" 的握手等待（那里会一直等主机应答，把控制台占住），
> 因此可以随时在控制台里手动重跑测试。

## 串口与位流打包注意事项

**串口引脚**（已按原理图逐条核对）：板上 USB-CDC（iCELink）→ FPGA ball **B9(TX) / A9(RX)**，
与厂商例程 `src/25F/uart_tx/top.lpf`（`TX = B9`、`RX = A9`）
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

`target_icesugar_pro_25f.py` 支持：

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `--device` | `LFE5U-25F-6BG256C` | 目标器件 |
| `--sys-clk-freq` | `50e6` | 系统时钟（SDRAM 随之变化） |
| `--sdram-rate` | `1:1` | `1:1` 全速 / `1:2` 半速（半速时序余量更大） |
| `--sdram-phase` | `180` | SDRAM 时钟相移（度） |
| `--max-sdram-size` | `0x2000000` | 映射大小（物理 32MB） |

> **关于时序余量**：25F 是 speed grade 6，nextpnr 每次布局布线的随机种子不同，
> 报出的最高频率一般在 **53～57MHz** 之间（都 ≥ 50MHz，即 PASS）。
> 万一某次构建报出时序不通过，重新编译一次（换种子）通常就能过；
> 也可以把 `--sys-clk-freq` 降到 `45e6` 换取更大余量。

## 实测结果

在 `LFE5U-25F-6BG256C` 的 iCESugar-Pro v1.3 上，用本工程编译的位流实测（上电自动执行）：

```
--=============== SoC ==================--
CPU:            VexRiscv @ 50MHz
BUS:            WISHBONE 32-bit @ 4GiB
ROM:            32KiB
SRAM:           8KiB
L2:             8KiB
SDRAM:          32768KiB 16-bit @ 50Mbps/pin

--========== Initialization ============--
Initializing DRAM @0x40000000...
Memtest OK
Memspeed at 0x40000000...   Writes: 98 Mbps   Reads: 89 Mbps

LED self-test (RED=B11/PT49A, GREEN=A11/PT53A, BLUE=A12/PT53B):
  RED     GREEN   BLUE    ALL
  RED     GREEN   BLUE    ALL

--- iCESugar-Pro SDRAM quick check (IS42S16160B) ---
FPGA          : LFE5U-25F-6BG256C
SDRAM base   : 0x40000000
SDRAM size   : 33554432 bytes (32 MB)
CPU          : VexRiscv @ 50MHz
LEDs         : BLUE=A12 (running), GREEN=A11 (PASS), RED=B11 (FAIL)
Harness self-test (internal SRAM @0x01000800, 510 words):
  [address-bit walk    ] OK (0 errors)
  [sram 0x55/0xAA      ] OK (0 errors)
  [sram random         ] OK (0 errors)
HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)

SDRAM tests:
  [address-bit walk    ] OK (0 errors)
  [address lines       ] OK (0 errors)
  [data 0x55/0xAA      ] OK (0 errors)
SDRAM TEST RESULT: PASS (0 errors)
--- end of SDRAM test ---

  [VERDICT] GREEN LED blinking (press any key on the console to stop)
```

即：**上电自动跑一遍快速读写检查（约半分钟）→ 绿灯开始闪烁**（红灯不亮）；
串口上每 500ms 打印一个 `.`，可用于远程确认闪烁确实在跑。
完整测试用例用 `sdramtest` 手动触发。

**几点结论**

1. **测试用例本身可靠**：自检在片内 SRAM 上 `HARNESS SELF-TEST: PASS`，
   说明 CPU、wishbone 总线、缓存刷新、测试算法都正常 —— 因此一旦 SDRAM 段 FAIL，
   可以确定是 SDRAM 侧的问题，而不是测试程序或 FPGA 配置；
2. **25F 与 45F 的引脚完全一致**（同封装球脚兼容），SDRAM/串口/LED 约束可互换，
   只是资源余量和时序不同（25F：58.46MHz，45F：68.92MHz）；
3. 本测试用例可用于**来料检验**（只看灯即可），以及更换 SDRAM 芯片或整板之后的 SDRAM 复检。

## 备注

* **不修改 LiteX 源码树**：`patch_bios.py` 把 BIOS 复制到 `build/bios_patched` 后再打补丁，
  Builder 里把 `bios` 软件包替换成这份副本；
* 板卡原理图：`icesugar-pro/schematic/iCESugar-Pro-v1.3.pdf`，
  SDRAM 器件手册：`icesugar-pro/doc/IS42S16160B.pdf`（16M × 16bit，4 bank × 8192 行 × 512 列）；
* 同一台虚拟机的 LiteX 是 2021-08 版本，BIOS 打印 `CSR: 8-bit data`（LiteX 默认 CSR 宽度）。
