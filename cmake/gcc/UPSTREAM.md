# GCC 启动文件与 newlib 适配来源

## `startup_stm32f407xx.s`

以 STMicroelectronics 官方 CMSIS 器件包
[STMicroelectronics/cmsis_device_f4](https://github.com/STMicroelectronics/cmsis_device_f4)
的 GCC 模板为底稿：

- **上游提交**：`3b64b7b0b546cefe84f13c65508126eea58b97d8`（`Release v2.6.9`，2023-11-08）
- **上游路径**：`Source/Templates/gcc/startup_stm32f407xx.s`
- **上游原文 SHA256**：`430f14fd00db0f7aa88f354aee54064efb582ddc4cc264fb8e435dc7d7a2f53d`
- **许可证**：Apache-2.0；原版权、许可注释保留，全文见同目录 `LICENSE_ST.md`
  （取自同一提交的仓库根 `LICENSE.md`，SHA256 `dadb755f51d36614173b28c5790cb4a991e8f4cc822e5b634fd66a4f4145824d`）
- **上游原文入口**：<https://github.com/STMicroelectronics/cmsis_device_f4/blob/3b64b7b0b546cefe84f13c65508126eea58b97d8/Source/Templates/gcc/startup_stm32f407xx.s>

相对上游模板的项目适配（仅此文件，原 Keil 启动文件不动）：

1. 开头加入中文来源说明，并在复位入口补充中文注释；
2. 上游向量表在 CRYP 中断槽写的是保留值 `0`，原 Keil 向量表写的是
   `CRYP_IRQHandler`，并具有指向 `Default_Handler` 的弱别名。本地文件恢复为
   `CRYP_IRQHandler` 并补上同名弱别名，使启动文件的 98 个 32 位向量槽与 Keil 版逐项一致。

其余指令、向量顺序、弱别名、初始化流程保持上游原样。`newlib_retarget.c`、
`STM32F407VETx_FLASH.ld` 是本项目针对 GCC/newlib 新写的适配文件。

## 工具链

本项目不下载或随源码分发编译器、CMake、Ninja。构建直接使用本机 VS Code `STM32` 配置档
随附的 STM32Cube for VS Code 工具包（GNU Tools for STM32、ST 版 CMake 与 Ninja）。
具体路径和版本见 [构建与烧录说明](../../docs/GCC_BUILD_AND_FLASH.md)。
