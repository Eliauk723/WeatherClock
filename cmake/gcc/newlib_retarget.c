/*
 * WeatherClock 的 newlib 最小运行环境适配。
 *
 * 原工程使用的是 Keil MicroLIB：board.c 定义 fputc()，MicroLIB 的 printf
 * 会自动调用它。换到 arm-none-eabi-gcc 后 C 库变成 newlib-nano，printf 最终
 * 调用的是 _write()。因此本文件只负责把 _write() 接到现有的 fputc()，
 * 不修改 board.c、console.c 或任何屏幕/传感器驱动。
 *
 * 这里没有重写串口初始化，也没有直接操作 USART、DMA 或引脚：
 * 输出路径仍是原来的 fputc() -> USART1 轮询发送。
 *
 * 编码：按工程约定使用 GB2312（代码页 936）保存中文注释。
 * CMakeLists.txt 为本文件传入 -finput-charset=GBK，避免 GCC 按 UTF-8 误读。
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* 以下符号由链接脚本提供：C 堆起点、栈保护区下界。 */
extern char _end;
extern char __stack_limit;

/* newlib 的 stdout 写入口。fd 1/2 都沿用原 printf 日志的 USART1 输出。 */
int _write(int fd, char *ptr, int len)
{
    int i;

    if ((fd != STDOUT_FILENO) && (fd != STDERR_FILENO))
    {
        errno = EBADF;
        return -1;
    }

    for (i = 0; i < len; i++)
    {
        /* 必须传无符号字节，避免 GBK 或高位字节经有符号 char 变成负数。 */
        if (fputc((unsigned char)ptr[i], stdout) == EOF)
        {
            return -1;
        }
    }

    return len;
}

/*
 * 极小的 _sbrk：仅供 newlib 的 printf/strtod 等内部必要时使用。
 * 从链接脚本的 _end（静态 .bss 之后）向上增长，不能越过预留的主栈区。
 * FreeRTOS 的 pvPortMalloc 使用自己的 92 KiB 静态 ucHeap，不走这里。
 */
void *_sbrk(ptrdiff_t incr)
{
    static char *heap_end;
    uintptr_t previous;
    uintptr_t limit = (uintptr_t)&__stack_limit;

    if (heap_end == NULL)
    {
        heap_end = &_end;
    }

    previous = (uintptr_t)heap_end;
    if ((incr < 0) || ((uintptr_t)incr > (limit - previous)))
    {
        errno = ENOMEM;
        return (void *)-1;
    }

    heap_end = (char *)(previous + (uintptr_t)incr);
    return (void *)previous;
}

/* 工程没有通过 C 库读串口或访问文件的业务，以下桩只满足 newlib 的链接约定。 */
int _read(int fd, char *ptr, int len)
{
    (void)fd;
    (void)ptr;
    (void)len;
    errno = EBADF;
    return -1;
}

int _close(int fd)
{
    (void)fd;
    errno = EBADF;
    return -1;
}

int _lseek(int fd, int offset, int whence)
{
    (void)fd;
    (void)offset;
    (void)whence;
    return 0;
}

int _fstat(int fd, struct stat *st)
{
    (void)fd;
    st->st_mode = S_IFCHR;
    return 0;
}

int _isatty(int fd)
{
    (void)fd;
    return 1;
}

int _kill(int pid, int sig)
{
    (void)pid;
    (void)sig;
    errno = EINVAL;
    return -1;
}

int _getpid(void)
{
    return 1;
}

/* C 库要求中止后不能返回；关闭中断后停住，避免误跳回未知地址。 */
void _exit(int status)
{
    (void)status;
    __asm volatile("cpsid i" ::: "memory");

    for (;;)
    {
        __asm volatile("nop");
    }
}
