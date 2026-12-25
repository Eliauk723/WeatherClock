cmake_minimum_required(VERSION 3.22)

# WeatherClock 的 GCC 构建入口。这里只复刻 Keil 工程的构建关系，不改变应用逻辑。
# 交叉编译所需的系统名、编译器和静态库试编译方式在 cmake/toolchains/ 中设置。
project(WeatherClock LANGUAGES C ASM)

# 使用 C99，并保留原 Keil 工程勾选的 GNU 扩展。
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "本工程只支持 arm-none-eabi-gcc，当前 C 编译器是 ${CMAKE_C_COMPILER_ID}")
endif()

# 原 Keil 工程的 Cads/Aads 没有额外宏；保留用户要求的三个工程宏。
# STM32F40_41xxx：指定 STM32F40x/41x 器件系列。
# USE_STDPERIPH_DRIVER：启用标准外设库。
# HSE_VALUE=8000000：告诉时钟代码板载外部晶振为 8 MHz。
set(WEATHERCLOCK_DEFINES
    STM32F40_41xxx
    USE_STDPERIPH_DRIVER
    HSE_VALUE=8000000
)

# Cortex-M4 + 单精度硬件 FPU，使用硬浮点调用约定。
# 原工程启用了 Keil 的 FPU 选项；GCC 的 ARM_CM4F 端口也会检查 __VFP_FP__，
# 所以这四个选项必须同时用于 C 和汇编，链接时也要保持一致。
set(WEATHERCLOCK_MCU_FLAGS
    -mcpu=cortex-m4
    -mthumb
    -mfpu=fpv4-sp-d16
    -mfloat-abi=hard
)

# 原 Keil 工程实际参与编译 89 个 C 源：88 个原始源 + ARMCC 专用 port.c。
# GCC 改用 cmake/freertos_gcc/ARM_CM4F/port.c；原 port.c 仍在原处。
# 按用户要求，原温湿度传感器驱动已替换为 SHT30 驱动并删除，所以下面保留 87 个
# 原始源；SHT30 驱动作为新增源列在 WEATHERCLOCK_USER_SOURCES。
#
# 这里故意逐个列出，不使用 file(GLOB ...)：
# stm32f4xx_it.c、croutine.c、event_groups.c、stream_buffer.c 等文件虽然存在，
# 但原 Keil 工程没有编译它们，不能擅自加入。
set(WEATHERCLOCK_UNCHANGED_C_SOURCES
    # app（7 个）
    app/main.c
    app/board.c
    app/wifi.c
    app/weather.c
    app/app.c
    app/ui.c
    app/workqueue.c

    # app/font（9 个）
    app/font/font16_maple.c
    app/font/font20_maple_bold.c
    app/font/font24_maple_bold.c
    app/font/font24_maple_semibold.c
    app/font/font32_maple_bold.c
    app/font/font54_maple_bold.c
    app/font/font54_maple_semibold.c
    app/font/font64_maple_extrabold.c
    app/font/font76_maple_extrabold.c

    # app/image（13 个）
    app/image/img_meihua.c
    app/image/img_error.c
    app/image/img_wifi.c
    app/image/icon_wifi.c
    app/image/icon_wenduji.c
    app/image/icon_duoyun.c
    app/image/icon_leizhenyu.c
    app/image/icon_qing.c
    app/image/icon_yintian.c
    app/image/icon_yueliang.c
    app/image/icon_zhongxue.c
    app/image/icon_zhongyu.c
    app/image/icon_na.c

    # app/page（4 个）
    app/page/welcome_page.c
    app/page/error_page.c
    app/page/wifi_page.c
    app/page/main_page.c

    # driver（6 个）
    driver/rtc/rtc.c
    driver/console/console.c
    driver/st7789/st7789.c
    driver/esp_at/esp_at.c
    driver/tim_delay/tim_delay.c
    driver/led/led.c

    # firmware/cmsis（1 个 C；启动汇编单独列在下面）
    firmware/cmsis/device/system_stm32f4xx.c

    # firmware/driver（42 个）
    firmware/driver/src/misc.c
    firmware/driver/src/stm32f4xx_adc.c
    firmware/driver/src/stm32f4xx_can.c
    firmware/driver/src/stm32f4xx_cec.c
    firmware/driver/src/stm32f4xx_crc.c
    firmware/driver/src/stm32f4xx_cryp.c
    firmware/driver/src/stm32f4xx_cryp_aes.c
    firmware/driver/src/stm32f4xx_cryp_des.c
    firmware/driver/src/stm32f4xx_cryp_tdes.c
    firmware/driver/src/stm32f4xx_dac.c
    firmware/driver/src/stm32f4xx_dbgmcu.c
    firmware/driver/src/stm32f4xx_dcmi.c
    firmware/driver/src/stm32f4xx_dfsdm.c
    firmware/driver/src/stm32f4xx_dma.c
    firmware/driver/src/stm32f4xx_dma2d.c
    firmware/driver/src/stm32f4xx_dsi.c
    firmware/driver/src/stm32f4xx_exti.c
    firmware/driver/src/stm32f4xx_flash.c
    firmware/driver/src/stm32f4xx_flash_ramfunc.c
    firmware/driver/src/stm32f4xx_fmpi2c.c
    firmware/driver/src/stm32f4xx_fsmc.c
    firmware/driver/src/stm32f4xx_gpio.c
    firmware/driver/src/stm32f4xx_hash.c
    firmware/driver/src/stm32f4xx_hash_md5.c
    firmware/driver/src/stm32f4xx_hash_sha1.c
    firmware/driver/src/stm32f4xx_i2c.c
    firmware/driver/src/stm32f4xx_iwdg.c
    firmware/driver/src/stm32f4xx_lptim.c
    firmware/driver/src/stm32f4xx_ltdc.c
    firmware/driver/src/stm32f4xx_pwr.c
    firmware/driver/src/stm32f4xx_qspi.c
    firmware/driver/src/stm32f4xx_rcc.c
    firmware/driver/src/stm32f4xx_rng.c
    firmware/driver/src/stm32f4xx_rtc.c
    firmware/driver/src/stm32f4xx_sai.c
    firmware/driver/src/stm32f4xx_sdio.c
    firmware/driver/src/stm32f4xx_spdifrx.c
    firmware/driver/src/stm32f4xx_spi.c
    firmware/driver/src/stm32f4xx_syscfg.c
    firmware/driver/src/stm32f4xx_tim.c
    firmware/driver/src/stm32f4xx_usart.c
    firmware/driver/src/stm32f4xx_wwdg.c

    # FreeRTOS 通用内核（5 个；编译器相关端口见下方 GCC ARM_CM4F）
    third_lib/freertos/list.c
    third_lib/freertos/queue.c
    third_lib/freertos/tasks.c
    third_lib/freertos/timers.c
    third_lib/freertos/portable/heap_4.c
)

list(LENGTH WEATHERCLOCK_UNCHANGED_C_SOURCES WEATHERCLOCK_UNCHANGED_C_COUNT)
if(NOT WEATHERCLOCK_UNCHANGED_C_COUNT EQUAL 87)
    message(FATAL_ERROR "保留的原工程 C 源清单应为 87 个（原温湿度驱动已由 SHT30 替代），实际为 ${WEATHERCLOCK_UNCHANGED_C_COUNT} 个。")
endif()

# ---------------------------------------------------------------------------
# 工具链兼容层：这些文件只补齐 GCC/官方 GNU 实现，不承担应用或驱动逻辑。
# ---------------------------------------------------------------------------
set(WEATHERCLOCK_GCC_PORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake/freertos_gcc/ARM_CM4F")
set(WEATHERCLOCK_GCC_PORT_SOURCE "${WEATHERCLOCK_GCC_PORT_DIR}/port.c")
set(WEATHERCLOCK_GCC_STARTUP "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc/startup_stm32f407xx.s")
set(WEATHERCLOCK_NEWLIB_ADAPTER "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc/newlib_retarget.c")
set(WEATHERCLOCK_LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc/STM32F407VETx_FLASH.ld")

# 用户实际接入的 SHT30 与新增功能模块源码。
set(WEATHERCLOCK_USER_SOURCES
    driver/sht30/sht30.c
    driver/key/key.c
    app/app_config.c
    app/cli.c
    app/page/forecast_page.c
    app/page/diag_page.c
)

add_executable(WeatherClock
    ${WEATHERCLOCK_UNCHANGED_C_SOURCES}
    ${WEATHERCLOCK_USER_SOURCES}
    ${WEATHERCLOCK_GCC_PORT_SOURCE}
    ${WEATHERCLOCK_NEWLIB_ADAPTER}
    ${WEATHERCLOCK_GCC_STARTUP}
)

# 原源码及新增中文页面均按 GB2312（代码页 936）字节透传，确保屏幕字模匹配一致。
set_source_files_properties(${WEATHERCLOCK_UNCHANGED_C_SOURCES} ${WEATHERCLOCK_USER_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-finput-charset=ISO-8859-1;-fexec-charset=ISO-8859-1"
)

# newlib_retarget.c 是按工程约定保存为 GB2312（代码页 936）的新增文件。
# 它不含中文输出字符串，只需正确读取注释；显式指定 GBK 输入编码，
# 不要让 GCC 按默认 UTF-8 误读。CMakeLists.txt 本身仍为 UTF-8（CMake 的要求）。
set_source_files_properties(${WEATHERCLOCK_NEWLIB_ADAPTER} PROPERTIES
    COMPILE_OPTIONS "-finput-charset=GBK;-fexec-charset=GBK"
)

# 头文件搜索顺序有讲究：
# 1. GCC 端口目录放在原 third_lib/freertos/portable 之前，让 portable.h 找到
#    与 GCC 匹配的 portmacro.h，而不是原 ARMCC 版 portmacro.h；
# 2. FreeRTOSConfig.h 仍取自原 third_lib/freertos/portable，配置不复制、不改动；
# 3. 之后保留 Keil 工程原来的全部 16 条搜索路径和原顺序。
target_include_directories(WeatherClock PRIVATE
    ${WEATHERCLOCK_GCC_PORT_DIR}
    app
    app/font
    app/image
    app/page
    driver/tim_delay
    driver/rtc
    driver/console
    driver/sht30
    driver/st7789
    driver/esp_at
    driver/key
    firmware/cmsis/core
    firmware/cmsis/device
    firmware/driver/inc
    third_lib/freertos/include
    third_lib/freertos/portable
    driver/led
)

target_compile_definitions(WeatherClock PRIVATE ${WEATHERCLOCK_DEFINES})

# GCC 的优化级别与 Keil 的 Optim 编号不是同一套枚举，不能机械写 -O1。
# 本移植以首版能装进 512 KiB 且保留调试信息为目标：使用 -Os -g3。
# 原 ARMCC 的几项语义在这里显式保留：
#   -funsigned-char：原工程 PlainCh=0（普通 char 无符号），而 GCC 默认有符号；
#   -fshort-enums：原工程 EnumInt=0、vShortEn=1，使用最小可用枚举宽度；
#   -ffunction-sections -fdata-sections：对应 OneElfS，并配合 --gc-sections 淘汰未用函数。
# -Wall 只帮助发现移植警告，不把旧代码警告升级成错误，更不会修改旧代码。
target_compile_options(WeatherClock PRIVATE
    ${WEATHERCLOCK_MCU_FLAGS}
    $<$<COMPILE_LANGUAGE:C>:-Os>
    $<$<COMPILE_LANGUAGE:C>:-g3>
    $<$<COMPILE_LANGUAGE:C>:-funsigned-char>
    $<$<COMPILE_LANGUAGE:C>:-fshort-enums>
    $<$<COMPILE_LANGUAGE:C>:-ffunction-sections>
    $<$<COMPILE_LANGUAGE:C>:-fdata-sections>
    $<$<COMPILE_LANGUAGE:C>:-Wall>
)

# 链接位置来自原 Keil 目标：Flash 512 KiB @ 0x08000000，SRAM 128 KiB @ 0x20000000。
# newlib-nano 提供精简 C 库；应用使用 %.1f / %2.0f，故必须显式链接浮点 printf。
# -Wl,--gc-sections 只删除从未被引用的段；RESET、初始化数组等由链接脚本/启动文件保留。
# -Wl,--print-memory-usage 让每次链接都打印 Flash/RAM 实际用量，便于核对是否越界。
target_link_options(WeatherClock PRIVATE
    ${WEATHERCLOCK_MCU_FLAGS}
    -T${WEATHERCLOCK_LINKER_SCRIPT}
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/WeatherClock.map
    -Wl,--print-memory-usage
    --specs=nano.specs
    -Wl,-u,_printf_float
)
target_link_libraries(WeatherClock PRIVATE m)

set_target_properties(WeatherClock PROPERTIES
    PREFIX ""
    SUFFIX ".elf"
    ADDITIONAL_CLEAN_FILES "${CMAKE_BINARY_DIR}/WeatherClock.bin;${CMAKE_BINARY_DIR}/WeatherClock.map"
)

# ELF 用于调试和 OpenOCD 下载；BIN 是去掉 ELF 封装后的纯 Flash 映像。
# BIN 的第一个字节就是 0x08000000 处的初始栈顶，不含地址信息，烧录时必须指定基址。
find_program(WEATHERCLOCK_OBJCOPY NAMES arm-none-eabi-objcopy REQUIRED)
find_program(WEATHERCLOCK_SIZE NAMES arm-none-eabi-size REQUIRED)
set(WEATHERCLOCK_BIN "${CMAKE_BINARY_DIR}/WeatherClock.bin")
add_custom_command(TARGET WeatherClock POST_BUILD
    COMMAND ${WEATHERCLOCK_OBJCOPY} -O binary $<TARGET_FILE:WeatherClock> ${WEATHERCLOCK_BIN}
    COMMAND ${WEATHERCLOCK_SIZE} $<TARGET_FILE:WeatherClock>
    COMMENT "生成 WeatherClock.bin，并打印 ELF 的 text/data/bss 大小"
    BYPRODUCTS ${WEATHERCLOCK_BIN}
    VERBATIM
)

message(STATUS "WeatherClock GCC 宏定义: ${WEATHERCLOCK_DEFINES}")
message(STATUS "WeatherClock 未改动 C 源: ${WEATHERCLOCK_UNCHANGED_C_COUNT} 个；另用官方 GCC 端口、newlib 适配与 GCC 启动文件")
