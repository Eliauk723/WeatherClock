# WeatherClock

**基于 STM32F407VET6 + FreeRTOS 的桌面天气时钟（开源项目二次开发）**

作者：[Eliauk723](https://github.com/Eliauk723)

本项目基于 [梅花嵌入式 WeatherClock](https://github.com/yuxingcao6/WeatherClock) 二次开发。原项目教学视频：[【全开源手把手项目实战】基于 FreeRTOS 的 STM32 智能天气时钟](https://www.bilibili.com/video/BV1tfL1zeEQN)。

> 本仓库是个人学习与作品展示用途的修改版本，不是原作者的官方版本。上游基线为 `3df3fd2`，主要修改日期为 2026-12-19。

## 功能

- 240 x 320 ST7789 彩屏：显示时间、日期、WiFi 状态、室内温湿度和室外天气。
- SHT30 温湿度采集：I2C2，100 kHz，每 3 秒测量一次。
- SNTP 校时 + STM32 片内 RTC：成功后每 1 小时校准一次，本地每秒刷新时间。
- 心知天气 API：每 60 秒请求一次，更新室外温度和天气图标。
- ESP32-C3 通过 ESP-AT 固件提供 WiFi、SNTP 与 HTTPS 能力；STM32 通过 USART2 发送 AT 指令。
- 欢迎页、WiFi 连接页、主页、错误页；页面刷新统一经过 UI 命令队列。
- WiFi 密码和心知天气私钥保存在本地忽略文件中，不进入 Git 仓库。

## 硬件

| 模块 | 型号 / 参数 | 连接方式 |
|---|---|---|
| 主控 | STM32F407VET6，Cortex-M4F，168 MHz，512 KB Flash，128 KB SRAM | 独立 USB 供电 |
| 显示屏 | ST7789，240 x 320，SPI | SPI2 + DMA1_Stream4 |
| 温湿度 | SHT30（模块丝印 SHT3X-DIS） | I2C2，PB10/PB11 |
| 无线 | ESP32-C3，ESP-AT 固件 | USART2，PA2/PA3，115200 |
| 调试 | ST-Link V2 + OpenOCD | SWD：PA13/PA14 |
| 日志 | USB 转串口 / CH340 | USART1：PA9/PA10，115200 |

### 接线速查

```text
ST7789:  VCC=3.3V  GND=GND  SCL=PB13  SDA=PC3  MISO=PC2（可选）
         CS=PE2  RES=PE3  DC=PE4  BL=PE5
SHT30:   VCC=3.3V  GND=GND  SCL=PB10  SDA=PB11
ESP32-C3: AT_UART1  GPIO6(RX) <- PA2(TX)   GPIO7(TX) -> PA3(RX)
          3.3V  GND；UART0 日志 GPIO20/21 接板载 CH343
STM32 日志: PA9(TX) -> USB-TTL RXD，PA10(RX) <- USB-TTL TXD
SWD:      SWDIO=PA13，SWCLK=PA14，GND，3.3V/TVref；NRST 可选
```

注意：

- 所有模块必须共地，逻辑电平为 3.3 V，不要把 5 V 接到信号脚。
- ST-Link 的 3.3 V/TVref 用作电平参考，5 V 不接；整板由独立 USB 供电，不要只靠 ST-Link 带整板。
- ESP32-C3 的 AT 串口当前使用 UART1：GPIO6 为 RX、GPIO7 为 TX；GPIO20/21 只用于 ESP 日志。
- ST7789 背光 BL 接 PE5；SHT30 模块一般已有上拉电阻，裸片需要外加。
- 上面的 AT 引脚对应板子当前使用的 ESP-AT 固件；烧录其他固件后需要按新固件的 UART 配置重新确认。

## 软件架构

```text
                心知天气 HTTPS API
                       ^
                       | WiFi / HTTPS
              +--------+---------+
              | ESP32-C3 (ESP-AT)|
              +--------+---------+
                       | USART2 115200（AT 指令）
              +--------v------------------------------+
              | STM32F407VET6 + FreeRTOS 10.4.3 LTS   |
              | app / page / ui / workqueue / drivers |
              +---+----------------+------------------+
                  | SPI2 + DMA     | I2C2
              ST7789 240x320     SHT30 温湿度
```

系统只创建三个业务任务，由 FreeRTOS 调度：

| 任务 | 优先级 | 职责 |
|---|---:|---|
| `init` | 9 | 一次性初始化，完成后删除自己 |
| `ui` | 8 | 从 UI 队列取命令，独占 ST7789 刷屏 |
| `workqueue` | 5 | 串行执行慢操作：SNTP、WiFi 查询、SHT30、天气 HTTP |

另有 FreeRTOS 内核自动创建的定时器服务任务（优先级 9）和空闲任务（优先级 0）。配置在 `third_lib/freertos/portable/FreeRTOSConfig.h`：1 kHz 系统节拍、10 个优先级、92 KB `heap_4` 动态堆。

### 数据刷新

| 定时器 | 周期 | 工作 | 执行位置 |
|---|---|---|---|
| `time_update` | 每 1 秒 | 读 RTC，刷新时间和日期 | 定时器回调直接处理 |
| `time_sync` | 上电立即一次；成功后 1 小时，失败后 1 秒 | SNTP 取时间并写入 RTC | `workqueue` |
| `wifi_update` | 每 5 秒 | 查询 WiFi 状态 | `workqueue` |
| `inner_update` | 每 3 秒 | 读取 SHT30 温湿度 | `workqueue` |
| `outdoor_update` | 每 60 秒 | 请求并解析天气 | `workqueue` |

软件定时器的回调运行在定时器服务任务中，不在硬件中断中。耗时操作统一交回 `workqueue`，避免拖延其他定时器。页面函数不直接操作屏幕，而是把“写字、填充、画图”命令放进 UI 队列，由 `ui` 任务统一刷屏。

一次室内温湿度更新的完整路径：

```text
3 秒定时器 -> workqueue -> SHT30(I2C2) -> 页面函数 -> UI 队列 -> ui 任务 -> ST7789(SPI2+DMA)
```

## 我的二次开发工作

相对上游版本，本仓库完成的主要改动：

- **温湿度方案替换**：删除 AHT20 驱动及引用，新增 SHT30 驱动；支持 `0x44/0x45` 地址探测、软复位、单次高重复性测量、CRC-8 校验、超时与 I2C 错误恢复；同步更新应用层、CMake、VS Code 和 Keil 工程中的引用。
- **SNTP 校时修复**：定位到 ESP 已返回时间但解析一直失败的问题；根因是 newlib-nano 的 `sscanf` 不支持 `%hhu`，改用 `%u` 并增加范围校验，恢复了 SNTP 到 RTC 的校时。
- **构建系统迁移**：在保留 Keil 工程的同时，新增 CMake + Ninja + arm-none-eabi-gcc 构建；补齐 GCC 启动文件、链接脚本、newlib-nano 适配、FreeRTOS GCC ARM_CM4F 端口和 VS Code 构建/调试配置。
- **烧录问题定位**：OpenOCD 在 `reset-init` 后 SWD 速率过高会导致 Flash 写入中断；新增本地 500 kHz 配置 `cmake/openocd/stm32f4x_500khz.cfg`，并记录独立供电、共地和 ST-Link 参考电平的接线要求。
- **显示与源码整理**：修复时间/日期显示缓冲区、湿度占位符、城市标签字库和若干编译告警；补充 GCC 构建与烧录文档。
- **凭据整理**：把真实 WiFi 密码和心知天气私钥移到被 `.gitignore` 忽略的 `app/secrets.h`，仓库只保留 `app/secrets.example.h` 模板。

## 目录结构

```text
WeatherClock/
├─ app/            应用入口、业务定时器、UI 队列、页面、字库和图片
├─ driver/         ST7789、ESP-AT、SHT30、RTC、延时、串口等驱动
├─ firmware/       STM32F4 标准外设库、CMSIS 和启动支持
├─ third_lib/      FreeRTOS 内核源码
├─ cmake/          GCC 启动/链接脚本、FreeRTOS 端口、newlib 适配、OpenOCD 配置
├─ docs/           GCC 构建与烧录说明
├─ mdk/            原 Keil MDK 工程
├─ CMakeLists.txt  CMake 构建入口
└─ CMakePresets.json
```

## 快速开始

### 1. 准备本地凭据

新克隆的仓库不包含真实凭据。先复制模板，再填写自己的值：

```powershell
copy app\secrets.example.h app\secrets.h
```

在 `app/secrets.h` 中填写：

```c
#define WIFI_SSID        "..."
#define WIFI_PASSWD      "..."
#define WEATHER_API_KEY  "..."
```

`app/secrets.h` 已被 `.gitignore` 忽略，**不要提交**。默认天气地点为 `fujian%20fuzhou`，如需更换城市，请修改 `app/app.c` 中 `weather_url` 的 `location` 参数。

### 2. 构建

当前工程使用 STM32Cube for VS Code 工具包配置，已验证工具链为 arm-none-eabi-gcc 15.3.1、CMake 4.4.3、Ninja 1.13.2。详细环境、工具绝对路径和命令见 [docs/GCC_BUILD_AND_FLASH.md](docs/GCC_BUILD_AND_FLASH.md)。

在 VS Code 中：

1. 执行任务 **配置 CMake (GCC)**；
2. 执行任务 **构建固件 (GCC)**（或按 `Ctrl+Shift+B`）；
3. 生成 `build/WeatherClock.elf` 和 `build/WeatherClock.bin`。

换到其他电脑时，需要按实际安装位置调整 `CMakePresets.json` 和 `.vscode/` 里的工具路径。

### 3. 烧录与调试

- 通过 ST-Link 连接 SWD，供电和接线要求见 [docs/GCC_BUILD_AND_FLASH.md](docs/GCC_BUILD_AND_FLASH.md) 第 7 节。
- VS Code 任务 **烧录并校验 (ST-Link + OpenOCD)** 会构建、烧录、回读校验并复位；F5 可启动调试。
- 串口日志使用 USART1，115200 8N1；ESP32-C3 自身的日志走 UART0（经 CH343），两者不是同一个串口。

### 4. 构建结果与实测

本机使用 GCC 15.3.1 构建通过：

```text
Flash: 306748 B / 512 KB (58.51%)
RAM:   115528 B / 128 KB (88.14%)
```

已经上板验证的功能包括 SHT30 温湿度读取、SNTP 校时与 RTC 走时、WiFi 连接、心知天气请求、ST7789 主页显示，以及 OpenOCD 烧录校验。日志示例（数值随实际环境变化）：

```text
[SNTP] sync time: 2026-12-19 02:16:45 (6)
[SHT30] Temperature: 21.3, Humidity: 80.2
[WEATHER] Fuzhou, Overcast, 14.0
```

## 已知限制与后续方向

- 开机 10 秒内连不上 WiFi 时，代码会进入带 `while(1)` 的错误处理；`init` 任务优先级为 9，会饿死 UI 任务，错误页可能显示不出来，而且不会自动重连。后续可改成非阻塞状态机和自动重连。
- 城市显示标签固定为 `FuZhou`，没有根据天气 JSON 自动更新。
- 没有 OTA、参数配置界面和看门狗；改 WiFi、天气 key 或城市后需要重新构建烧录。
- RAM 已使用约 88%，增加缓冲区或任务前要重新评估内存余量。

## 许可与致谢

- 本仓库基于梅花嵌入式（GitHub：[yuxingcao6](https://github.com/yuxingcao6)）的 [WeatherClock](https://github.com/yuxingcao6/WeatherClock) 二次开发；原项目教学视频见 [Bilibili](https://www.bilibili.com/video/BV1tfL1zeEQN)。
- 原项目部分版权归原作者所有；本仓库的修改部分由 [Eliauk723](https://github.com/Eliauk723) 完成。本仓库不是原作者的官方版本。
- 本仓库以 GNU General Public License v3.0（GPL-3.0）发布，完整许可证见 [LICENSE](LICENSE)。
- FreeRTOS、STM32F4 标准外设库、CMSIS 等第三方组件遵循各自的许可证，相关声明保留在原文件和 `cmake/` 目录中。
