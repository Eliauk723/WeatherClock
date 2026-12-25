/*
 * WeatherClock 的 GNU ld 链接脚本：原 Keil 目标 STM32F407VETx。
 * 目标布局来自 mdk/stm32f407.uvprojx 的内存配置：
 *   Flash / IROM1：起点 0x08000000，大小 0x00080000 = 512 KiB；
 *   SRAM  / IRAM1：起点 0x20000000，大小 0x00020000 = 128 KiB。
 * Keil 的 IRAM2（CCMRAM，0x10000000，64 KiB）虽出现在器件描述里，但未勾选；
 * 本脚本不把代码、常量或变量搬进 CCMRAM，保证首版内存属性与 Keil 相同。
 */

/* ELF 入口是复位处理函数；mcu 复位时由硬件从向量表第二项取该地址。 */
ENTRY(Reset_Handler)

/* MSP 初始栈顶为 SRAM 末尾（Cortex-M 栈向下生长）。 */
_estack = ORIGIN(RAM) + LENGTH(RAM);

/*
 * 原 Keil 启动文件预留 Stack_Size=0x1000、Heap_Size=0x1000。
 * 这里使用相同的 4 KiB；FreeRTOS 的 92 KiB ucHeap 是 heap_4.c 中的静态数组，
 * 位于 .bss，不属于这个给 newlib 的 4 KiB 堆。
 */
_Min_Heap_Size  = 0x1000;
_Min_Stack_Size = 0x1000;
__stack_limit   = _estack - _Min_Stack_Size;

MEMORY
{
    /* 前384K(Sectors 0-6)存放固件，末尾128K(Sector 7, 0x08060000)专供参数持久化 */
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 384K
    RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
}

SECTIONS
{
    /* 中断向量表必须放在 Flash 第一个字节；KEEP 防止 --gc-sections 删除它。 */
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } >FLASH

    /* 程序代码以及编译器放入的初始化/析构胶水代码。 */
    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
        *(.eh_frame)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
        _etext = .;
    } >FLASH

    /* 只读数据，包括中文字库、图片数组和字符串常量。 */
    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } >FLASH

    /* C 库的反向展开索引；本工程不靠 C++ 异常运行，但保留标准段布局。 */
    .ARM.extab :
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } >FLASH

    .ARM :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } >FLASH

    /* GCC 启动文件会调用 __libc_init_array，链接器需给出这些数组的边界。 */
    .preinit_array (READONLY) :
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } >FLASH

    .init_array (READONLY) :
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } >FLASH

    .fini_array (READONLY) :
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } >FLASH

    /*
     * 已初始化变量：运行地址在 SRAM，初值镜像紧跟在 Flash 的 .rodata 之后。
     * Reset_Handler 用 _sidata 作 Flash 源地址，把数据复制到 _sdata.._edata。
     */
    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } >RAM AT> FLASH
    _sidata = LOADADDR(.data);

    /* .bss 不占 Flash、上电内容不可信，Reset_Handler 必须在 main 前清零。 */
    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
        __bss_end__ = _ebss;
    } >RAM

    /*
     * 在 .bss 后留出 newlib 的 4 KiB 堆和 4 KiB 主栈预算。
     * 如果静态 RAM + 预留量超过 128 KiB，ld 会报溢出，而不是悄悄生成坏固件。
     */
    ._user_heap_stack (NOLOAD) :
    {
        . = ALIGN(8);
        PROVIDE(end = .);
        PROVIDE(_end = .);
        . = . + _Min_Heap_Size;
        . = . + _Min_Stack_Size;
        . = ALIGN(8);
    } >RAM

    /* 保留 ARM 架构属性，供调试器和 ELF 检查工具读取。 */
    .ARM.attributes 0 : { *(.ARM.attributes) }
}
