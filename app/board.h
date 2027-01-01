#ifndef __BOARD_H__
#define __BOARD_H__

#include <stdint.h>

#define WDT_BIT_UI          (1u << 0)
#define WDT_BIT_WORKQUEUE   (1u << 1)
#define WDT_BIT_TIMER       (1u << 2)
#define WDT_REQUIRED_MASK   (WDT_BIT_UI | WDT_BIT_WORKQUEUE | WDT_BIT_TIMER)

void board_lowlevel_init(void);
void board_init(void);
void board_wdt_init(void);
void board_wdt_feed(void);
void board_wdt_checkin(uint32_t bit);
uint32_t board_wdt_get_mask(void);
const char *board_reset_reason_str(void);

#endif /* __BOARD_H__ */
