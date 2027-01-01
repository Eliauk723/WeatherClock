# WeatherClock

**基于 STM32F407VET6 + FreeRTOS 的多页面智能桌面天气时钟终端**

作者：[Eliauk723](https://github.com/Eliauk723)

本项目是一套独立构建并实机验证的嵌入式桌面信息终端，运行于 STM32F407VET6（168 MHz Cortex-M4F）与 FreeRTOS 10.4.3 LTS 之上。整机采用 `init` / `ui` / `input` / `workqueue` / `cli` 五任务解耦架构，集成了 ST7789 16 行分块 Direct DMA 彩屏渲染、SHT30 硬件 I2C（`RM0090` BTF 收尾 + 9-SCL 总线自恢复与热重探）室内温湿度传感、ESP32-C3 Wi-Fi/SNTP/三日 HTTPS 天气接入、`TIM9` 1 kHz 硬件 PWM 昼夜自动调光、外置四键与板载按键交互、片内 Flash Sector 7 磨损均衡原子配置持久化、三路心跳位图 `IWDG` 看门狗以及 `USART1` 串口命令行免烧录配网系统。

## 功能特性

- **三页面中文交互界面（ST7789 240×320）**：
  - **主页（1/3）**：实时大字时钟与日期、Wi-Fi 状态、SHT30 室内温湿度、室外实时温度与天气图标；切页采用快照一步绘制，零占位符闪烁。
  - **三日天气预报页（2/3）**：对接心知天气 `daily.json` 展示今明后三日天气图标、中文天气状态与高低温区间，顶部同步实时跳动时钟。
  - **系统状态诊断页（3/3）**：实时无闪烁增量展示 Wi-Fi 信号强度/本地 IP、SHT30 0.1 精度原始温湿度、背光模式与百分比、RTC 时钟源（`LSE`/`LSI`）、系统累计运行时长、FreeRTOS 堆水位及 Flash 配置保存状态。
- **硬件 PWM 昼夜自动调光**：`PE5 (TIM9_CH1)` 输出 1 kHz 硬件 PWM 无级调光，支持 `23:00–07:00` 自动切换夜间护眼亮度（默认 15%），白天恢复 85%，并支持手动多档切换与一键息屏。
- **外置四按键 + 板载备用键**：支持面包板外接 4 颗独立按键（`PE7~PE10`，内部上拉低电平有效，单击零延迟响应 + 长按扩展功能，上电自动检测引脚常通防插反），同时兼容板载 `PA0` 自适应极性单键多手势控制。
- **片内 Flash 免烧录持久化 + 串口 CLI**：将 512 KB 片内 Flash 划分为 384 KB 代码区与 128 KB `Sector 7` 参数区，采用 256 B × 512 槽位日志式追加写入 + CRC32 校验 + 递归互斥锁保护（写槽失败自动顺延重试），重烧固件不丢失配置；通过 `USART1 (115200 8N1)` 即可随时动态修改 Wi-Fi、城市、API Key、亮度与按键极性。
- **高可靠运行保障**：完整 `NVIC_PriorityGroup_4` 中断优先级体系、RTC 外部 `LSE` 起振超时自动降级片内 `LSI`、~20 s 多任务心跳位图独立看门狗（`IWDG`）与 `RCC_CSR` 启动复位原因诊断、开机非阻塞联网与断线冷却自动重连、SHT30 I2C 9-SCL 脉冲总线解锁与热重探、FreeRTOS 栈溢出检测（模式 2）与任务栈高水位监控。

## 硬件与接线速查

| 模块 | 型号 / 参数 | 接口与引脚 |
|---|---|---|
| 主控 | STM32F407VET6，Cortex-M4F，168 MHz，512 KB Flash，128 KB SRAM | 独立 USB 供电 |
| 显示屏 | ST7789，240 × 320，RGB565 | `SPI2 + DMA1_Stream4` + `TIM9_CH1` PWM 背光 |
| 温湿度 | SHT30（SHT3X-DIS） | `I2C2`，`PB10 / PB11`，100 kHz |
| 无线模块 | ESP32-C3（ESP-AT 固件） | `USART2`，`PA2 / PA3`，115200 |
| 外置按键 | 4 颗面包板轻触开关（接 GND，内部上拉） | `PE7 / PE8 / PE9 / PE10`（备用板载 `PA0`） |
| 调试烧录 | ST-Link V2 + OpenOCD | `SWD`：`PA13 / PA14` |
| 串口 CLI / 日志 | USB 转串口（CH340） | `USART1`：`PA9 / PA10`，115200 8N1 |

```text
ST7789:    VCC=3.3V  GND=GND  SCL=PB13  SDA=PC3  MISO=PC2（可选）
           CS=PE2    RES=PE3  DC=PE4    BL=PE5 (TIM9_CH1 PWM)
SHT30:     VCC=3.3V  GND=GND  SCL=PB10  SDA=PB11
ESP32-C3:  AT_UART1  GPIO6(RX) <- PA2(TX)   GPIO7(TX) -> PA3(RX)  GND=GND
外置按键:  KEY1(下一页)=PE7  KEY2(上一页)=PE8  KEY3(背光)=PE9  KEY4(刷新)=PE10  公共端=GND
STM32 CLI: PA9(TX) -> CH340 RXD，PA10(RX) <- CH340 TXD，GND=GND（不接 CH340 的 3.3V/5V）
SWD:       SWDIO=PA13，SWCLK=PA14，GND，3.3V/TVref
```

接线注意：

- 所有模块必须共地（推荐使用面包板蓝色负轨作为公共 `GND` 汇流排），信号电平均为 `3.3 V`，严禁接入 `5 V`。
- 若 ESP32-C3 开发板自带独立 USB 供电，请勿将其 `3V3` 与 STM32 `3.3V` 并联，仅共地即可；CH340 仅接 `TXD / RXD / GND`。

## 软件架构

```text
                心知天气 HTTPS API (now.json / daily.json)
                       ^
                       | Wi-Fi / SNTP / HTTPS
              +--------+---------+
              | ESP32-C3 (ESP-AT)|
              +--------+---------+
                       | USART2 115200 (DMA TX + 2KB RX 独立行匹配)
              +--------v----------------------------------------+
              |     STM32F407VET6 + FreeRTOS 10.4.3 LTS         |
              |  app / app_config / cli / ui / workqueue / key  |
              +---+----------------+---------------+------------+
                  | SPI2 + DMA     | I2C2          | Flash Sector 7
              ST7789 + TIM9 PWM   SHT30       256B×512 配置持久化
```

### FreeRTOS 任务与定时器

系统配置 `1 kHz` 系统节拍、10 级优先级、**`32 KB` `heap_4` 动态堆**：

| 任务 | 优先级 | 职责 |
|---|---:|---|
| `init` | 9 | 系统外设、配置、UI、按键与 CLI 初始化，完成后自删 |
| `ui` | 8 | 独占 ST7789，消费 32 深度定长 UI 命令队列执行 DMA 刷屏，并向 IWDG 心跳位图打卡 |
| `input` | 6 | 消费 16 深度按键事件队列，执行切页、调光与刷新触发，彻底解耦 `Tmr Svc` 阻塞 |
| `workqueue` | 5 | 串行执行慢操作：SNTP 校时、Wi-Fi 状态/重连/IP 查询、SHT30 采样与热重探、天气与三日预报 HTTP，并向 IWDG 心跳打卡 |
| `cli` | 4 | 响应 `USART1` 串口命令行配网、状态诊断与页面/亮度控制 |

| 软件定时器 | 周期 | 职责 | 执行位置 |
|---|---|---|---|
| `key_scan` | 20 ms | 5 路按键状态机消抖与单击/双击/长按判定 | 定时器服务任务 |
| `time_update` | 1 s | 读取 RTC，按当前页无闪烁局部刷新时间/日期/诊断项，并自动评估昼夜亮度 | 定时器服务任务 |
| `inner_update` | 3 s | SHT30 单次高重复性测量与 CRC-8 校验 | `workqueue` |
| `wifi_update` | 5 s | 查询 Wi-Fi 连接/RSSI/IP，断线按 25 s 冷却自动重连 | `workqueue` |
| `time_sync` | 成功 1 h / 失败 30 s | SNTP 校时并同步至片内 RTC | `workqueue` |
| `outdoor_update` | 10 min | 同步心知实时天气与近 3 日天气预报 | `workqueue` |

### 按键与串口 CLI 操作

- **外置四按键（`PE7~PE10`）**：
  - **`KEY1 (PE7)` 下页面键**：单击切下一页（息屏时优先亮屏）；长按（≥1.2 s）直接回主页。
  - **`KEY2 (PE8)` 上页面键**：单击切上一页（息屏时优先亮屏）；长按直接回主页。
  - **`KEY3 (PE9)` 背光键**：单击循环切换 `AUTO → 100% → 50% → 15% → 0% 息屏`；长按一键息屏 / 亮屏。
  - **`KEY4 (PE10)` 刷新键**：单击立即刷新校时与实时/三日天气；长按保存当前配置到 Flash 并刷新。
- **板载 `PA0` 备用键**：单击切下一页 / 双击切背光 / 长按刷新。
- **串口命令行（`USART1`，`115200 8N1`，兼容带/不带回车换行发送）**：

| 命令 | 作用 |
|---|---|
| `help` | 查看全部命令帮助 |
| `status` | 查看运行时间、RTC、Wi-Fi/IP/RSSI、SHT30、天气、背光、按键电平、复位原因/看门狗位图、Heap、各任务栈高水位与 Flash 槽位 |
| `wifi <ssid> <pwd>` | 动态修改 Wi-Fi 凭据（含空格用双引号）、保存到 Flash 并立即重连 |
| `city <location> [label]` | 动态切换天气城市（如 `city "fujian xiamen" 厦门`）并立即刷新 |
| `key <api_key>` | 更新心知天气 API Key 并保存 |
| `bright <auto\|0-100>` | 设置自动调光或手动亮度百分比；另支持 `bright day\|night <1-100>` |
| `keypol <auto\|high\|low>` | 手动切换板载 `PA0` 有效电平并保存 |
| `page <1\|2\|3\|next\|prev>` | 通过串口直接切换屏幕页面 |
| `refresh` / `log <on\|off>` | 手动立即刷新全部数据 / 开关脱敏 AT 调试日志 |
| `save` / `reset` | 保存当前配置到 Flash Sector 7 / 擦除配置恢复 `secrets.h` 默认值 |

> 提示：若通过 `city <location> [label]` 传入自定义中文城市名，请将串口助手发送编码设为 `GBK/GB2312`；省略 `[label]` 时，内置 33 个常见城市会自动按英文名映射为 GB2312 中文。

## 核心工程设计与技术亮点

1. **内存治理与分块 DMA 渲染（SRAM 从 115.5 KB 降至 48.8 KB）**：
   - 将 UI 字符串消息由动态 `pvPortMalloc/vPortFree` 改为定长队列槽位，消除高频走秒堆碎片，FreeRTOS 动态堆从 `92 KB` 精简至 `32 KB`。
   - 重写 ST7789 字模渲染为 **16 行分块 Direct 半字 DMA 流式发送**，静态缓冲由 `10.1 KB` 降至 `2.5 KB`（支持最大 80 px 字宽无越界风险），并严格在 `SPE=0` 切换 SPI 8b/16b 数据宽度、补齐 `SLPOUT 120 ms` 唤醒时序，彻底消除长线花屏。
2. **片内 Flash 磨损均衡持久化与免烧录配置**：
   - 在链接脚本 [STM32F407VETx_FLASH.ld](cmake/gcc/STM32F407VETx_FLASH.ld) 将固件空间限定在前 `384 KB`（Sectors 0–6），末尾 `128 KB`（`Sector 7`，`0x08060000`）专供 `app_config` 按 **256 B × 512 槽位日志式追加写入 + CRC32 校验 + 递归互斥锁**，写槽校验失败自动顺延下一空槽重试，常规保存约 1 ms 且重烧固件自动保留配置。
3. **高鲁棒通信与串口并发架构**：
   - 打通 `USART1` `DMA2_Stream7` + FreeRTOS Mutex 线程安全日志输出（早期启动、ISR 与关中断断言时自动切回轮询直出，确保崩溃日志不丢失），并增加 256 B RX 环形队列与 250 ms 无回车自动提交。
   - 重构 `esp_at` 驱动：2 KB 接收缓冲支撑三日天气 JSON、ISR 独立行尾匹配缓冲防止超长报文漏判 `OK`、`busy p...` 退避重试、`AT+CIPSTA?` IP 查询，以及日志中自动对 `AT+CWJAP` 密码与 `key=` 脱敏。
4. **自研传感器驱动与底层容错**：
   - 实现完整 SHT30 驱动（`0x44/0x45` 自动探测、软复位、CRC-8 校验、I2C `BUSY` 锁死时 9-SCL 脉冲 + STOP 解锁与硬件外设软复位），并在连续采样失败时自动触发热重探。
   - 修复 `NVIC_PriorityGroup_4` 配置、RTC 影子寄存器解锁顺序与 `LSE` 超时自动降级 `LSI` 机制；升级 `~20 s` IWDG 为 `ui`/`workqueue`/`Tmr Svc` 三路心跳位图喂狗，配合独立 `input` 按键任务、`page_mutex` 与启动复位原因诊断保障长期稳定运行。
5. **现代 CMake/GCC 构建链与自动化字库工具**：
   - 搭建 CMake + Ninja + `arm-none-eabi-gcc`（15.3.1）交叉编译与 OpenOCD `1800 kHz` 稳定高速烧录/调试体系，提供 [tools/gen_project_fonts.py](tools/gen_project_fonts.py) 自动化生成 GB2312 点阵字库。

## 目录结构

```text
WeatherClock/
├─ app/            业务调度、Flash 配置中心、串口 CLI、UI 队列、三页面与字库/图标
├─ driver/         ST7789(SPI2+DMA+TIM9)、ESP-AT、SHT30、RTC、多通道按键、DMA 串口、定时器
├─ firmware/       STM32F4 标准外设库与 CMSIS
├─ third_lib/      FreeRTOS 10.4.3 LTS 内核
├─ cmake/          GCC 启动/链接脚本、FreeRTOS GCC ARM_CM4F 端口、newlib 适配、OpenOCD 配置
├─ tools/          GB2312 点阵字库自动生成脚本
├─ docs/           GCC 构建与烧录说明
├─ CMakeLists.txt  CMake 构建入口
└─ CMakePresets.json
```

## 快速开始

### 1. 准备默认凭据

复制模板为本地忽略文件 `app/secrets.h`（不入库）并填入默认 Wi-Fi 与心知天气私钥（上板后可随时通过串口 CLI 修改并保存到 Flash，无需重新编译）：

```powershell
copy app\secrets.example.h app\secrets.h
```

### 2. 构建与烧录

使用 STM32Cube for VS Code 工具包（已验证 `arm-none-eabi-gcc 15.3.1`、`CMake 4.4.3`、`Ninja 1.13.2`、`OpenOCD 0.12.0`），详细步骤见 [docs/GCC_BUILD_AND_FLASH.md](docs/GCC_BUILD_AND_FLASH.md)：

1. VS Code 执行任务 **构建固件 (GCC)**（`Ctrl+Shift+B`）生成 `build/WeatherClock.elf` 与 `build/WeatherClock.bin`；
2. 执行任务 **烧录并校验 (ST-Link + OpenOCD)** 完成烧录、回读校验与自动复位（按 `F5` 可启动 Cortex-Debug 单步调试）。

### 3. 构建结果与实机状态

GCC 15.3.1 全量构建通过（**0 Error，0 Warning**）：

```text
Flash: 305596 B / 384 KB (77.72%)  # 0x08000000..0x0805FFFF（末尾 128 KB Sector 7 专供配置持久化）
RAM:    48856 B / 128 KB (37.27%)  # 含 32 KB FreeRTOS heap_4 与 8 KB 主栈/newlib 堆预留
```

实机串口 `status` 输出示例：

```text
=== WeatherClock Status (v2.0) ===
  Uptime    : 0d 00:03:59 | Page: 1/3
  RTC       : 2027-01-01 19:55:38 (LSE)
  Wi-Fi     : Connected | SSID: Office_WiFi | IP: 192.168.1.25 | RSSI: -43 dBm
  SHT30     : 17.7 C, 56.4 %
  Weather   : loc='fujian fuzhou' | key=*** | outdoor=10.0 C (code 4) | forecast=3 days
  Backlight : AUTO (85%, day=85%, night=15%)
  Key PA0   : active-HIGH (cfg=0)
  ExtKeys   : PE7=HIGH PE8=HIGH PE9=HIGH PE10=HIGH (pull-up, active-LOW)
  Reset/WDT : Reset=POR | WDT mask=0x05/0x07
  Heap      : Free=16696 B, MinEver=12472 B
  StackHWM  : ui=780 wq=620 input=390 cli=360 tmr=320 (words)
  FlashCfg  : Saved (slot 5 / 512)
====================================
```

## 已知限制与后续规划

- 当前通过 `USART1` 串口 CLI 完成免烧录配网，后续可扩展 ESP-AT SoftAP 网页配网与番茄钟/闹钟页面。
- `mdk/stm32f407.uvprojx` 暂未同步新增 C 源，当前默认使用 CMake + GCC 构建。

## 开源许可

- 本项目以 GNU General Public License v3.0（GPL-3.0）发布，完整许可证见 [LICENSE](LICENSE)。
- FreeRTOS、STM32F4 标准外设库与 CMSIS 遵循各自的开源许可证，相关声明与来源说明保留在源码及 `cmake/` 目录中。
