#ifndef __WEAHTER_H__
#define __WEAHTER_H__

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    char city[32];
    char loaction[128];
    char weather[16];
    int weather_code;
    float temperature;
} weather_info_t;

typedef struct
{
    char date[12];
    int code_day;
    int high;
    int low;
} weather_day_t;

typedef struct
{
    char city[32];
    weather_day_t days[3];
    uint8_t count;
} weather_forecast_t;

bool parse_seniverse_response(const char *response, weather_info_t *info);
bool parse_seniverse_daily_response(const char *response, weather_forecast_t *out);
const char *weather_code_to_cn(int code);
const char *weather_city_en_to_cn(const char *en_name);

#endif /* __WEAHTER_H__ */
