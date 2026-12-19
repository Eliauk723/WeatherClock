# WeatherClock：VS Code + CMake + arm-none-eabi-gcc 构建与烧录

## 1. 当前状态

2026-12-19 已用你现有的 STM32Cube for VS Code 工具包（ST 版 GCC 15.3.1、CMake 4.4.3、Ninja 1.13.2）
完成正式构建，`WeatherClock.elf` 和 `WeatherClock.bin` 已通过静态、链接与字节级检查。
**用户实测进展：改用独立 USB 供电后，屏幕正常显示并进入过主界面；低压时曾出现 HardFault/OpenOCD 连接失败。ST-Link 调试与烧录前必须确认板子 3.3 V 稳定。**

构建迁移阶段未改原源码；新增的只是兼容 GCC 的官方端口、GCC 启动文件、链接脚本和 newlib 适配。
之后按用户调试与个性化请求，做了 Wi-Fi 凭据、天气 location、城市显示字库、时间/日期缓冲区、
4 条源码告警、SNTP 解析、SHT30 温湿度驱动和 OpenOCD 低速烧录增量修改。关键修复及实测结果见
第 9 节。原 AHT20 驱动及相关文件已按用户要求删除，最终固件只使用 SHT30 驱动（实物型号 SHT30）。

2026-12-19 发布前已整理凭据：Wi-Fi 和天气私钥移到本地 `app/secrets.h`，仓库仅保留 `app/secrets.example.h` 模板。

## 2. 实际使用的工具

构建使用你已安装的 VS Code `STM32` 配置档随附的 STM32Cube for VS Code 工具包，位置在
`C:\Users\CZH\AppData\Local\stm32cube\bundles`。编译器、CMake、Ninja 均来自这套现有 ST 环境。

| 工具 | 版本 | 本机位置 |
|---|---|---|
| arm-none-eabi-gcc / objcopy / size / nm / readelf | GNU Tools for STM32 **15.3.1+st.1**（GCC 输出 15.3.1） | `...\bundles\gnu-tools-for-stm32\15.3.1+st.1\bin` |
| CMake | **4.4.3+st.1** | `...\bundles\cmake\4.4.3+st.1\bin\cmake.exe` |
| Ninja | **1.13.2+st.1** | `...\bundles\ninja\1.13.2+st.1\bin\ninja.exe` |
| Cortex-Debug | **1.12.1** | VS Code 的 `STM32` 配置档 |
| OpenOCD | **0.12.0** | 原有 `C:\openocd\openocd-v0.12.0-i686-w64-mingw32\bin\openocd.exe` |

这套 ST 工具包还包含 GDB 14.3.1/15.3.1、ST-LINK GDB Server、ST-LINK Server、ST-LINK USB 驱动和
STM32CubeProgrammer CLI 等；它们是你原有 STM32 环境的一部分。当前调试仍使用 Cortex-Debug + OpenOCD。

[`CMakePresets.json`](../CMakePresets.json) 定义唯一的 configure/build 预设 `weatherclock-st`：使用 Ninja、输出到 `build/`、采用项目的工具链文件，并由预设自己把 ST GCC 的 `bin` 加到配置/构建进程的 PATH 最前，因此不依赖系统 PATH 或旧的 CMake Tools Kit。`tasks.json` 的配置、构建和 F5 的 preLaunchTask 都调用这个预设。

CMake Tools 通过 `.vscode/settings.json` 设置 `cmake.useCMakePresets: always`，并关闭打开时/编辑时/自动重新配置。ST 扩展会把 `cmake.cmakePath` 写成它随附的 `cube-cmake.exe`；工作区 PATH 已包含该包装器目录，且已用 `cube-cmake.exe --preset weatherclock-st` 实测配置成功。全局旧 13.2 Kit 已从 CMake Tools 的 Kit 缓存中移除并替换为 ST GCC 15.3.1。旧工具链、无效的便携工具和临时文件均已清理。

## 3. 新增、修改的文件

| 文件 | 作用 |
|---|---|
| [`CMakeLists.txt`](../CMakeLists.txt) | 固件目标；显式列出保留的原工程 87 个 C 源（原温湿度驱动已由 SHT30 驱动替代，不含 ARMCC 端口），加入官方 GCC 端口、newlib 适配、GCC 启动文件；设置三个宏、16 条原搜索路径、CPU/FPU、字符集、链接选项；生成 ELF/BIN 和映射文件 |
| [`cmake/toolchains/arm-none-eabi-gcc.cmake`](../cmake/toolchains/arm-none-eabi-gcc.cmake) | 告诉 CMake 这是 Generic/ARM 裸机交叉编译，用 `arm-none-eabi-gcc` 编译 C 与汇编，试编译只做静态库 |
| [`cmake/gcc/startup_stm32f407xx.s`](../cmake/gcc/startup_stm32f407xx.s) | ST 官方 GNU 启动文件底稿；建立 98 项向量表，复位后初始化主栈、复制 `.data`、清零 `.bss`、调用 `SystemInit`、`__libc_init_array`、`main`。原 Keil 汇编启动文件不参与构建也不被修改 |
| [`cmake/gcc/STM32F407VETx_FLASH.ld`](../cmake/gcc/STM32F407VETx_FLASH.ld) | GNU ld 链接脚本；Flash 512 KiB @ `0x08000000`、SRAM 128 KiB @ `0x20000000`，定义向量/代码/只读数据/初值/`.bss`、加载地址、栈与 newlib 堆边界；不使用 CCMRAM |
| [`cmake/gcc/newlib_retarget.c`](../cmake/gcc/newlib_retarget.c) | 新增的最小 C 库适配：`_write` 逐字节调用原来的 `fputc`，`_sbrk` 使用链接脚本给出的堆边界，其余为不使用的外设/文件 IO 提供链接桩；不初始化引脚或改动 UART 驱动 |
| [`cmake/freertos_gcc/ARM_CM4F/port.c`](../cmake/freertos_gcc/ARM_CM4F/port.c)、[`portmacro.h`](../cmake/freertos_gcc/ARM_CM4F/portmacro.h) | FreeRTOS **官方 V10.4.3 LTS Patch 3** 的 GCC ARM_CM4F 端口，逐字节拷贝；替代 ARMCC 专用的上下文切换、中断入口、临界区及 FPU 支持；原 `third_lib/freertos/portable/` 文件不动 |
| [`cmake/freertos_gcc/ARM_CM4F/LICENSE.md`](../cmake/freertos_gcc/ARM_CM4F/LICENSE.md)、[`UPSTREAM.md`](../cmake/freertos_gcc/ARM_CM4F/UPSTREAM.md) | 官方 MIT 许可证全文；标签、提交号、上游路径、字节数和 SHA256 来源记录 |
| [`cmake/gcc/LICENSE_ST.md`](../cmake/gcc/LICENSE_ST.md)、[`UPSTREAM.md`](../cmake/gcc/UPSTREAM.md) | ST 启动模板的 Apache-2.0 许可全文与底稿来源；列出本地相对上游的适配 |
| [`.vscode/tasks.json`](../.vscode/tasks.json) | 三个任务：配置 CMake、构建固件、用 ST-Link + OpenOCD 烧录并校验；构建是默认生成任务，烧录前自动构建 |
| [`.vscode/launch.json`](../.vscode/launch.json) | Cortex-Debug 启动配置：OpenOCD + ST-Link 调试 `build/WeatherClock.elf`，启动前先构建，运行到 `main` |
| [`.gitignore`](../.gitignore) | 忽略 `/build/`、`app/secrets.h` 和本地工具状态 `/.settings/`，避免构建产物和真实凭据进入 Git |
| [`app/secrets.example.h`](../app/secrets.example.h) | 本地凭据模板；复制为 `app/secrets.h` 后填入自己的 Wi-Fi 和心知天气 API key；真实文件不入库 |
| `docs/GCC_BUILD_AND_FLASH.md` | 本说明 |

编码约定：原旧源文件仍保持原字节；本次新增的 C、汇编、链接脚本和说明文档按工程的
GB2312（代码页 936）保存，VS Code 沿用 `files.encoding: gb2312` 即可正常阅读。
CMake 与 JSON 等由工具直接解析的文件仍用其要求的 UTF-8；[settings.json](../.vscode/settings.json)
已为 `[cmake]`、`[json]`、`[jsonc]` 单独指定 `files.encoding: utf8`，打开这些新配置也不会乱码。

## 4. 如何构建

构建前先准备本地凭据：新克隆的仓库中没有 `app/secrets.h`，请复制 `app/secrets.example.h` 为 `app/secrets.h`，并填入自己的 Wi-Fi SSID、密码和心知天气 API key。`app/secrets.h` 已被 `.gitignore` 忽略，不要提交。

### 4.1 在 VS Code 中

1. 使用当前已打开 `WeatherClock` 的 VS Code 窗口；它绑定了带 STM32Cube 扩展的 `STM32` 配置档。
   不要另开默认配置档窗口，否则可能没有 STM32/Cortex-Debug 扩展。
2. 按 `Ctrl+Shift+B`，或打开“终端 → 运行任务…”，选择 **构建固件 (GCC)**。
3. 任务会先执行 **配置 CMake (GCC)**，再执行 `cmake --build build --parallel`。
   如只需重新生成配置，单独运行 **配置 CMake (GCC)**。
4. 成功后固件位于 `build/WeatherClock.elf` 和 `build/WeatherClock.bin`。

这不是在 Keil 里点击编译，也没有调用 ARMCC。编译数据库在 `build/compile_commands.json`。

### 4.2 等价的 PowerShell 命令

```powershell
$cmake = "$env:LOCALAPPDATA\stm32cube\bundles\cmake\4.4.3+st.1\bin\cmake.exe"

# 预设会选 ST 的 GCC 15.3.1、Ninja，并生成 build/ 的构建规则。
& $cmake --preset weatherclock-st -S 'D:\WeatherClock'
if ($LASTEXITCODE -ne 0) { throw 'CMake 配置失败' }

# 按同一预设构建；链接后自动用 ST 的 objcopy 生成 BIN、用 size 打印大小。
& $cmake --build --preset weatherclock-st --parallel
if ($LASTEXITCODE -ne 0) { throw 'GCC 构建失败' }
```

**为什么是三步工具链：** CMake 只生成规则与检查环境；Ninja 按依赖关系实际调用
`arm-none-eabi-gcc` 和 GNU ld；链接完成后的自定义命令再用 `arm-none-eabi-objcopy`
生成纯二进制并调用 `arm-none-eabi-size`。三者不是三个编译器，只有 GCC 生成机器码。

### 4.3 关键选项及原因

- **三个宏**：`STM32F40_41xxx`、`USE_STDPERIPH_DRIVER`、`HSE_VALUE=8000000` 原样传入。
  最后一个告外部高速晶振是 8 MHz，缺省时器件头会按 25 MHz 计算，不能漏。
- **CPU/FPU**：`-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard`。
  原工程启用 Keil 浮点硬件，FreeRTOS 的 GCC ARM_CM4F 端口也检查硬件浮点宏；
  ELF 的标签为 VFPv4-D16、VFP 寄存器传参、单精度硬浮点。
- **优化/调试**：首版用 `-Os -g3`，保留符号供 GDB/OpenOCD 使用，并优先保证 512 KiB Flash
  能装下。没有加入 CMake `Release` 的默认 `-O3 -DNDEBUG`，避免隐式改变行为。
  开启 `-ffunction-sections -fdata-sections` 与 `--gc-sections` 清除未引用段。
- **语言与类型**：`-std=gnu99` 对齐原工程的 C99 + GNU；`-funsigned-char` 对齐 Keil 的
  `PlainCh=0`（普通 `char` 无符号），这对用 `char` 判断 GBK 高位很重要；
  `-fshort-enums` 对齐 `EnumInt=0 / vShortEn=1`。
- **原源码字符集**：87 个保留的原 C 源分别加 `-finput-charset=ISO-8859-1` 与
  `-fexec-charset=ISO-8859-1`，把编译当作字节透传，不把 GBK 改成 UTF-8。
  旧文件里还有极少数非 GBK 的单字节弯引号，所以单字节透传比逐文件选 GBK/1252 更简单可靠。
  新增的 GCC 端口是纯 ASCII，不走上述单字节选项；新增的 newlib 适配按工程约定
  用 GB2312 保存，由 CMake 单独为它传入 `-finput-charset=GBK`，避免误当 UTF-8。
- **头文件优先级**：`cmake/freertos_gcc/ARM_CM4F` 必须排在原
  `third_lib/freertos/portable` 前，`FreeRTOS.h → portable.h → portmacro.h` 才会拿到
  GCC 版；`FreeRTOSConfig.h` 仍从原目录读取，没有复制或修改。
- **C 库**：用 `--specs=nano.specs`，并显式链接 `_printf_float`。主页和日志用到
  `%2.0f`、`%.1f`，不加会丢失浮点格式化支持。`_write` 反汇编确认调用的是原 `fputc`。
- **未使用的 C 文件不加入**：原工程没编译 `stm32f4xx_it.c`、FreeRTOS 的
  `croutine.c`、`event_groups.c`、`stream_buffer.c`，这里也不加入。
  特别地 `stm32f4xx_it.c` 会与 FreeRTOS 的 SVC/PendSV/SysTick 强符号冲突，不能靠通配符收进来。
- **启动与链接**：Flash 映像从 `0x08000000` 开始；`SystemInit` 中向量表偏移为 0，
  没有 bootloader 偏移。GCC 启动文件用弱符号指向默认死循环，FreeRTOS GCC 端口的
  `SVC_Handler`、`PendSV_Handler`、`SysTick_Handler` 强符号覆盖默认项。

## 5. 实际构建结果

| 产物 | 磁盘字节数 | SHA256（告警修复后最终构建） |
|---|---:|---|
| [`build/WeatherClock.elf`](../build/WeatherClock.elf) | 1,279,484 | `84d1900b848dfb2b72856170c07dfac9c616b331298cfce3f54ac1bbf3c54dec` |
| [`build/WeatherClock.bin`](../build/WeatherClock.bin) | **306,748** | `f45eb058b8399f2098e680d8e31d1d4f0bbae468e1c5641a0c46e1cfab815c1b` |

ELF 的约 1.22 MiB 包含调试信息，**烧录到 Flash 的大小看 BIN：306,748 字节 ≈ 299.39 KiB**。
BIN 是 `0x08000000` 起的原始字节流，自己不带地址。源码包含 `__DATE__`/`__TIME__`，
每次完整重编的时间不同会使 ELF/BIN 的 SHA256 改变，尺寸和内存布局随源码改动变化。

| 区域 | 链接实际使用 | 容量 | 占比 | 剩余 |
|---|---:|---:|---:|---:|
| Flash | **306,748 B** | 524,288 B（512 KiB） | **58.51%** | 217,540 B |
| SRAM | **115,528 B** | 131,072 B（128 KiB） | **88.14%** | 15,544 B |

`arm-none-eabi-size WeatherClock.elf`（使用 ST 工具链 15.3.1）：

```text
   text    data     bss     dec     hex filename
 306276     464  115064  421804   66fac WeatherClock.elf
```

各节：`.isr_vector` 392 B、`.text` 41,824 B、`.rodata` 264,044 B、`.data` 464 B、
`.bss` 106,872 B、`._user_heap_stack`（NOLOAD 预留）8,192 B。Flash 实际用量比
`text + data` 多 8 B，是节对齐填充；`WeatherClock.bin` 包含这段映像。

RAM 的 `.bss` 包含 `heap_4.c` 的 `ucHeap[92 * 1024]`＝**94,208 B**。`.data`、`.bss`
之外还预留了 4 KiB 主栈和 4 KiB newlib 堆。**这些是链接期容量结果，不等于已经实测运行期
最大栈深或堆碎片情况；首次上板后仍应观察是否崩溃、复位或任务栈溢出。**

## 6. 已经验证什么

- 最终 ST 工具链全量干净构建：92 个动作全部完成（91 次 C/汇编编译 + 1 次链接），退出码 0；
  **0 个错误、0 个警告、没有未定义符号**。链接器 RWX 警告已通过把 Flash 中初始化/析构数组
  标为 `READONLY` 消除。原 4 条 GCC 警告的处理见第 8 节。
- **确实使用现有 ST 环境**：`build/CMakeFiles/4.4.3/CMakeCCompiler.cmake` 记录的 C 编译器
  （以及 `compile_commands.json` 中各 C 文件的命令）是
  `C:/Users/CZH/AppData/Local/stm32cube/bundles/gnu-tools-for-stm32/15.3.1+st.1/bin/arm-none-eabi-gcc.exe`；
  CMake 是 ST 的 `4.4.3+st.1`，Ninja 是 ST 的 `1.13.2+st.1`。
- **端口来源**：本地 `port.c`/`portmacro.h`/`LICENSE.md` 的 SHA256 与官方
  `V10.4.3-LTS-Patch-3` 提交 `0437c8257aaeed4ecf0c50d2e1c7e8e48c4b799e` 下载件完全一致；
  官方提交标题明确为升级版本头到 `10.4.3 LTS Patch 3`。许可证头保留。
- **原源码改动受控**：构建迁移阶段的原始 RTOS 端口、Keil 启动文件与业务源码保持原样；
  后续仅为用户 Wi-Fi/城市/缓冲区及 GCC 警告做了第 1 节列出的少量定制，核心业务和外设逻辑未改。
  新写文件仍保持约定编码，GBK 中文字符串字节比对 77/77 通过。
- **ELF 架构**：ELF32、小端、ARM、EXEC；入口 `0x08005749`（`Reset_Handler` 的 Thumb 位），
  `Tag_CPU_arch=v7E-M`、`VFPv4-D16`、硬浮点 ABI；第一个 LOAD 为 `R E`，不含 W。
- **向量表**：`.isr_vector` 392 B＝98×4 B，位于 `0x08000000`。GCC 启动文件与原 Keil
  启动文件的 98 个槽逐项一致，包括保留 0 和 `CRYP_IRQHandler`；最终 BIN 前两字为
  `0x20020000`（初始 MSP）和 `0x08005749`（Reset）。
- **中断归属**：`SVC_Handler`（`0x080053f0`）、`PendSV_Handler`（`0x08005480`）、
  `SysTick_Handler`（`0x080054e4`）为 GCC 端口对象里的强符号；BIN 对应向量分别是
  `0x080053f1`、`0x08005481`、`0x080054e5`（Thumb 位置 1）。
- **C 库输出**：`_write`（`0x08005684`）是新增适配中的强符号；其反汇编在 `0x080056a6` 处
  `bl` 到原 `fputc`（`0x08000e18`）；`_printf_float` 已进 ELF（`0x0800650c`）。
- **GBK 字节级比对**：用 C 词法扫描器从保留的 87 个原 C 源提取非 ASCII 窄字符串字面量，并用最终
  ST 工具链产物重新核对。共 **77 处、去重后 42 个字节序列**，分布在 8 个文件：
  `font20_maple_bold.c` 22、`font24_maple_bold.c` 17、`font24_maple_semibold.c` 14、
  `font32_maple_bold.c` 9、`main_page.c` 11、`welcome_page.c` 2、`wifi_page.c` 1、`esp_at.c` 1。
  **77/77 均在提取的 ELF `.rodata` 中以原字节出现，且都以 NUL 结尾；42/42 个去重序列
  在 `.rodata` 与最终 BIN 中都命中，缺失 0、未以 NUL 结尾 0。** 例：
  `"星"` = `d0 c7`、`"连接中"` = `c1 ac bd d3 d6 d0`、
  `"梅花嵌入式"` = `c3 b7 bb a8 c7 b6 c8 eb ca bd`；
  `esp_at.c` 的 `"busy p…\r\n"` 的省略号也是 GBK `a1 ad`，随后 `0d 0a`。
  这说明编译选项保留了旧字符串的 GBK 字节，而不是把它们转成 UTF-8。

## 7. 烧录到 STM32F407 板子

### 7.1 前提与接线

工程目标和外设配置属于 `STM32F407VETx`（512 KiB Flash），下面按最常见的独立
ST-Link/V2 SWD 调试器说明。**烧录前确认实物确实是这个型号，且板子能由 3.3 V 正常供电。**
若使用板载 ST-Link、另一款仿真器或不同板级定义，需要按其实际连接选接口；我没有改动固件来适应接线。

| ST-Link SWD 引脚 | 目标板 | 说明 |
|---|---|---|
| SWDIO | PA13（SWDIO） | SWD 数据，不能与 SWCLK 接反 |
| SWCLK | PA14（SWCLK） | SWD 时钟 |
| GND | GND | 必须共地 |
| 3.3V / TVref | 3.3V 参考/供电 | 按调试器与板子的电平要求；不要把 5 V 接入 SWD 引脚 |
| NRST（可选） | NRST | 连接不稳定或需要复位时接；BOOT0 应为 0（从主 Flash 启动） |

最新只读检查：Windows 已把调试器列为 `STM32 STLink`（`USB\VID_0483&PID_3748`，状态 OK）；单独运行 OpenOCD `init; shutdown` 读到 `STLINK V2J37S7 (API v2)`、`Cortex-M4 r0p1` 和 6 个断点/4 个观察点。这条连接信息证明 SWD 能访问芯片，但 **Target voltage: 1.673915 V 低于 STM32F407 的正常 3.3 V 工作电压**。请先断电检查并从板子 3.3 V 与 GND 直接测量；电压恢复到稳定 3.3 V 前不要擦写 Flash，否则可能掉线、校验失败或运行不稳。

### 7.2 VS Code 一键烧录并校验

“终端 → 运行任务…”选择 **烧录并校验 (ST-Link + OpenOCD)**。该任务先运行
**构建固件 (GCC)**（包含配置），再执行 OpenOCD：

```text
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "program build/WeatherClock.elf verify reset exit"
```

等价 PowerShell（在 `D:\WeatherClock` 目录运行）：

```powershell
& 'C:\openocd\openocd-v0.12.0-i686-w64-mingw32\bin\openocd.exe' `
  -f interface/stlink.cfg -f target/stm32f4x.cfg `
  -c 'program D:/WeatherClock/build/WeatherClock.elf verify reset exit'
```

**为什么会成功写入正确地址：** ELF 携带各段的 Flash 地址和程序头，OpenOCD 会加载到
`0x08000000` 主 Flash；`verify` 再读回并逐字节校验；`reset` 让新固件从复位向量启动；
`exit` 在完成后关闭 OpenOCD。若看到 `** Verified OK **`、`** Resetting Target **` 和
`shutdown command invoked`，说明烧录与回读校验完成。之后观察板子屏幕，USART1（原有
PA9/PA10，115200 8N1）可用于观察启动日志；是否正常显示仍需实物确认。

如果只有 BIN 或用其他烧录器：

```powershell
& 'C:\openocd\openocd-v0.12.0-i686-w64-mingw32\bin\openocd.exe' `
  -f interface/stlink.cfg -f target/stm32f4x.cfg `
  -c 'program D:/WeatherClock/build/WeatherClock.bin 0x08000000 verify reset exit'
```

**BIN 必须显式给 `0x08000000`**；从别的偏移烧录，向量表就不会在 CPU 复位的入口。
推荐优先用 ELF，避免漏写地址。

### 7.3 VS Code 调试

烧录任务成功后，也可按 F5 选择 **调试 WeatherClock (ST-Link + OpenOCD)**。它用已安装的
Cortex-Debug 扩展和 ST 工具包中的 `arm-none-eabi-gdb.exe`，先构建，再通过 OpenOCD 连 ST-Link，下载
`build/WeatherClock.elf` 并运行到 `main`，随后可单步、断点、查看变量/调用栈。
因为工程是从多根 `.code-workspace` 打开的，Cortex-Debug 不会采用文件夹级 settings 中的该扩展设置；
所以 `launch.json` 的启动配置里直接写入 `armToolchainPath = ...\gnu-tools-for-stm32\15.3.1+st.1\bin`，
`gdbPath = 该目录\arm-none-eabi-gdb.exe`（扩展文档明确支持启动配置覆盖），不再依赖已删除的旧 GCC PATH。
若只检查程序能否从零启动，烧录任务的 `reset exit` 更接近实际上电后的运行方式。
该调试配置绑定 ST-Link 的 OpenOCD 配置；换 DAPLink/J-Link 等要改接口配置且未在本机验证。

### 7.4 烧录失败时先检查

1. OpenOCD 是否报找不到 ST-Link/无法打开 USB：查 USB 线、驱动、任务管理器中的调试器；
2. 是否报 `init mode failed`、`target not examined`：查 3.3 V、共地、SWDIO/CLK 是否接反、
   NRST/BOOT0 状态及芯片是否被读保护；
3. 接好后若 `verify` 失败：先不要反复擦写；检查供电和 SWD 线长，再确认工程目标与实物一致；
4. 烧录校验成功但屏幕不亮：这是硬件/启动运行问题，不等同于编译错误。保留 OpenOCD 输出、
   USART1 启动日志、屏幕状态，再以本构建为基础排查；不要靠改引脚或驱动来猜。

## 8. 已处理的源码告警与其他说明

- 原 `-Wall` 的 4 条告警现已全部处理，且不改变正常数据下的显示内容：
  - `app/page/main_page.c:57`：用户把时间缓冲区 `char str[6]` 扩为 `char str[8]`；
  - `app/page/main_page.c:64`：日期缓冲区 `char str[18]` 扩为 `char str[32]` 并加中文注释，
    足以容纳年份、月、日按各自整数类型的最宽十进制输出和中文“星期X”；
  - `driver/st7789/st7789.c:304`：只把行首 Tab 改成 4 个空格，使无条件执行的语句缩进清楚；
  - `firmware/cmsis/device/system_stm32f4xx.c:753` 及同型第 822 行：把 `while(...); { }`
    改成 `while(...) { }`，仍是等待 PLL 成为系统时钟的空循环，逻辑等价。
- `.vscode/c_cpp_properties.json` 中旧作者编译器路径已清理，`compilerPath` 指向现有 ST GCC 15.3.1，
  includePath 补齐 `driver/led` 并保留 `build/compile_commands.json`。
- 原 `FreeRTOSConfig.h` 保持 `configUSE_NEWLIB_REENTRANT=0`。从 Keil MicroLIB 换到
  newlib-nano 后多任务并发调用 C 库的重入性属于运行时验证项，本机没有硬件，未做压力测试。

## 9. 上板调试后的最终修正（2026-12-19）

- **SNTP 时间**：日志中 `AT+CIPSNTPTIME?` 已返回真实 2026 年时间，却仍打印
  `[SNTP] get time failed`。根因是 newlib-nano 的精简 `siscanf` 不支持 C99 的 `%hhu` 修饰符；
  已将 `driver/esp_at/esp_at.c` 的解析改为 C89 `%u` + `unsigned int` 临时变量并校验范围。
  修复后串口出现 `[SNTP] sync time: 2026-12-19 02:16:45 (6)`，RTC 与 `last_date` 持续走秒。

- **温湿度传感器 SHT30**：实物模块丝印为 `SHT3X-DIS`，确认型号为 SHT30（SHT3x-DIS 系列，
  7 位地址默认 0x44，ADDR 接高时 0x45）。按用户要求，原 AHT20 驱动及
  `driver/aht20/aht20.c/.h` 已删除，CMake、VS Code 配置和旧 Keil 工程中的引用全部改为
  `driver/sht30`；原 88 个 C 源中保留 87 个。新驱动 `driver/sht30/sht30.c/.h`：探测
  0x44/0x45、软复位 0x30A2、单次高重复性测量 0x2400、等待 20 ms、读 6 字节并校验 CRC-8
  （多项式 0x31，初值 0xFF），按温度 `-45 + 175*raw/65535`、湿度 `100*raw/65535` 换算。
  `board_init` 与 `inner_update` 只调用 SHT30。实测日志：
  `[SHT30] Temperature: 21.3, Humidity: 80.2`。

- **天气与城市**：`location=FuJian` 经实测返回 HTTP 404；最终使用 `location=fujian%20fuzhou`
  （`fuzhou` 单独会查到江西抚州），返回 `Fuzhou, Overcast, 14.0`。城市标签由没有 ASCII
  字模的 `font24_maple_semibold` 改用 `font24_maple_bold`；湿度占位符初始化为 `--`。
  天气图标表中没有雾/霾代码 30/31，出现时仍显示 N/A。

- **OpenOCD 烧录**：上游 `target/stm32f4x.cfg` 在 reset-init 时把 SWD 提升到 8 MHz，
  在长线/供电余量小时导致 `flash write algorithm aborted by target`。新增
  `cmake/openocd/stm32f4x_500khz.cfg` 在 reset-start/reset-init 均限制为 500 kHz，
  `.vscode/launch.json` 与 `tasks.json` 已使用它。实测写入并校验成功。OpenOCD 仍报告
  `Target voltage` 约 1.95 V，说明 ST-Link 采样不可全信；独立 USB 供电必须保持稳定。

- **未覆盖项**：未做长时间运行、低电量边界、多个任务并发 C 库调用或未来版本 AT 固件的压力测试。

