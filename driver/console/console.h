#ifndef __CONSOLE_H__
#define __CONSOLE_H__

#include <stdbool.h>
#include <stdint.h>

typedef void (*console_received_func_t)(uint8_t data);

void console_init(void);
void console_write(const char str[]);
void console_write_len(const char *data, uint32_t len);
void console_received_register(console_received_func_t func);
bool console_read_byte(uint8_t *out);
void console_set_rx_notify_task(void *task_handle);

#endif /* __CONSOLE_H__ */
