#ifndef __SHT30_H__
#define __SHT30_H__

#include <stdbool.h>
#include <stdint.h>

bool sht30_init(void);
bool sht30_start_measurement(void);
bool sht30_wait_for_measurement(void);
bool sht30_read_measurement(float *temperature, float *humidity);

#endif /* __SHT30_H__ */
