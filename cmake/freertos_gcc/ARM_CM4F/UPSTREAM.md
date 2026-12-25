# FreeRTOS GCC ARM_CM4F 端口来源

本目录的 `port.c`、`portmacro.h` 和 `LICENSE.md` 均从 FreeRTOS 官方仓库
[FreeRTOS/FreeRTOS-Kernel](https://github.com/FreeRTOS/FreeRTOS-Kernel) 原样复制，
三个文件的内容都没有改动，许可证头完整保留。

- **版本标签**：`V10.4.3-LTS-Patch-3`（不是较早的 `V10.4.3` 标签）
- **标签指向的提交**：`0437c8257aaeed4ecf0c50d2e1c7e8e48c4b799e`
  - 提交日期：2022-09-16
  - 提交说明：`[AUTO][RELEASE]: Bump file header version to "10.4.3 LTS Patch 3"`
- **许可证**：MIT；每个源文件顶部保留原版权与许可声明，全文见同目录 `LICENSE.md`
- **原工程版本依据**：原 `third_lib/freertos/portable/port.c` 与 `portmacro.h` 首行均写明
  `FreeRTOS Kernel V10.4.3 LTS Patch 3`

## 取用文件与校验值

| 上游路径（提交 `0437c825…` 下） | 本地文件 | 字节数 | SHA256（小写） |
|---|---|---:|---|
| `portable/GCC/ARM_CM4F/port.c` | `port.c` | 34391 | `52286fda435033b89541b64d44bfc7c87cb527ee159fafb5566d61f7ab945b5f` |
| `portable/GCC/ARM_CM4F/portmacro.h` | `portmacro.h` | 9749 | `c2314e301c4972dddb8078de8bfec0ff0e936bbdedf215ff83a492e8e1e5cd1e` |
| `LICENSE.md` | `LICENSE.md` | 1036 | `508a77d2e7b51d98adeed32648ad124b7b30241a8e70b2e72c99f92d8e5874d1` |

上游原文入口：

- <https://github.com/FreeRTOS/FreeRTOS-Kernel/blob/0437c8257aaeed4ecf0c50d2e1c7e8e48c4b799e/portable/GCC/ARM_CM4F/port.c>
- <https://github.com/FreeRTOS/FreeRTOS-Kernel/blob/0437c8257aaeed4ecf0c50d2e1c7e8e48c4b799e/portable/GCC/ARM_CM4F/portmacro.h>

## 为什么单独放这里

原 [third_lib/freertos/portable/port.c](../../../third_lib/freertos/portable/port.c)
使用 ARMCC 的 `__asm void` 嵌入式汇编和 `__forceinline` 等内建函数，不能由
arm-none-eabi-gcc 编译。GCC 端口用标准 GNU 内联汇编、`naked` 属性和
`__attribute__((weak))` 等实现同一件事：Cortex-M4F 的 SysTick、SVC、PendSV、
FPU 上下文及临界区操作。

CMake 只编译本目录的 `port.c`，并优先搜索本目录的 `portmacro.h`。
原 `third_lib/freertos/portable/` 中的源码与 `FreeRTOSConfig.h` 均未改动。
内核仍是工程原有的 `list.c`、`queue.c`、`tasks.c`、`timers.c`、`heap_4.c`；
本兼容层不包含业务或驱动逻辑。
