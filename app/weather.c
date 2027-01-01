#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "weather.h"

bool parse_seniverse_response(const char *response, weather_info_t *info)
{
    if (response == NULL || info == NULL)
        return false;

    memset(info, 0, sizeof(*info));

    response = strstr(response, "\"results\":");
    if (response == NULL)
        return false;

    const char *location_response = strstr(response, "\"location\":");
    if (location_response == NULL)
        return false;

    const char *name_pos = strstr(location_response, "\"name\":");
    if (name_pos != NULL)
        sscanf(name_pos, "\"name\":\"%31[^\"]\"", info->city);
    if (info->city[0] == '\0' && name_pos != NULL)
        sscanf(name_pos, "\"name\": \"%31[^\"]\"", info->city);

    const char *path_pos = strstr(location_response, "\"path\":");
    if (path_pos != NULL)
        sscanf(path_pos, "\"path\":\"%127[^\"]\"", info->loaction);
    if (info->loaction[0] == '\0' && path_pos != NULL)
        sscanf(path_pos, "\"path\": \"%127[^\"]\"", info->loaction);

    const char *now_response = strstr(response, "\"now\":");
    if (now_response == NULL)
        return false;

    const char *text_pos = strstr(now_response, "\"text\":");
    if (text_pos != NULL)
    {
        if (sscanf(text_pos, "\"text\":\"%15[^\"]\"", info->weather) != 1)
            sscanf(text_pos, "\"text\": \"%15[^\"]\"", info->weather);
    }

    const char *code_pos = strstr(now_response, "\"code\":");
    if (code_pos != NULL)
    {
        if (sscanf(code_pos, "\"code\":\"%d\"", &info->weather_code) != 1)
            sscanf(code_pos, "\"code\": \"%d\"", &info->weather_code);
    }

    char temperature_str[16] = { 0 };
    const char *temp_pos = strstr(now_response, "\"temperature\":");
    if (temp_pos != NULL)
    {
        if (sscanf(temp_pos, "\"temperature\":\"%15[^\"]\"", temperature_str) == 1 ||
            sscanf(temp_pos, "\"temperature\": \"%15[^\"]\"", temperature_str) == 1)
        {
            info->temperature = (float)atof(temperature_str);
        }
    }

    return true;
}

static bool extract_json_str(const char *obj, const char *key, char *out, size_t out_size)
{
    const char *p = strstr(obj, key);
    if (p == NULL)
        return false;
    p += strlen(key);
    while (*p == ' ' || *p == ':' || *p == '"')
    {
        if (*p == '"')
        {
            p++;
            break;
        }
        p++;
    }
    size_t i = 0;
    while (*p != '\0' && *p != '"' && i + 1u < out_size)
        out[i++] = *p++;
    out[i] = '\0';
    return i > 0;
}

bool parse_seniverse_daily_response(const char *response, weather_forecast_t *out)
{
    if (response == NULL || out == NULL)
        return false;

    memset(out, 0, sizeof(*out));

    const char *loc = strstr(response, "\"location\":");
    if (loc != NULL)
        (void)extract_json_str(loc, "\"name\"", out->city, sizeof(out->city));

    const char *p = strstr(response, "\"daily\":");
    if (p == NULL)
        return false;

    for (uint8_t i = 0; i < 3u; i++)
    {
        const char *date_p = strstr(p, "\"date\"");
        if (date_p == NULL)
            break;

        char buf[16];
        if (!extract_json_str(date_p, "\"date\"", out->days[i].date, sizeof(out->days[i].date)))
            break;

        if (extract_json_str(date_p, "\"code_day\"", buf, sizeof(buf)))
            out->days[i].code_day = atoi(buf);
        else
            out->days[i].code_day = -1;

        if (extract_json_str(date_p, "\"high\"", buf, sizeof(buf)))
            out->days[i].high = atoi(buf);
        if (extract_json_str(date_p, "\"low\"", buf, sizeof(buf)))
            out->days[i].low = atoi(buf);

        out->count++;
        p = date_p + 6;
    }

    return out->count > 0;
}

const char *weather_code_to_cn(int code)
{
    if (code >= 0 && code <= 3) return "晴";
    if (code >= 4 && code <= 8) return "多云";
    if (code == 9) return "阴";
    if (code == 10) return "阵雨";
    if (code == 11 || code == 12) return "雷阵雨";
    if (code == 13) return "小雨";
    if (code == 14) return "中雨";
    if (code == 15) return "大雨";
    if (code >= 16 && code <= 18) return "暴雨";
    if (code == 19) return "冻雨";
    if (code == 20) return "雨夹雪";
    if (code >= 21 && code <= 25) return "雪";
    if (code >= 26 && code <= 29) return "沙尘";
    if (code == 30) return "雾";
    if (code == 31) return "霾";
    if (code >= 32 && code <= 36) return "大风";
    if (code == 37) return "冷";
    if (code == 38) return "热";
    return "未知";
}

static bool ascii_str_eq_nocase(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0')
    {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
        if (ca != cb)
            return false;
    }
    return *a == '\0' && *b == '\0';
}

const char *weather_city_en_to_cn(const char *en_name)
{
    if (en_name == NULL)
        return NULL;

    static const struct { const char *en; const char *cn; } map[] = {
        {"Fuzhou",    "福州"}, {"Xiamen",    "厦门"}, {"Quanzhou",  "泉州"},
        {"Beijing",   "北京"}, {"Shanghai",  "上海"}, {"Guangzhou", "广州"},
        {"Shenzhen",  "深圳"}, {"Hangzhou",  "杭州"}, {"Nanjing",   "南京"},
        {"Hefei",     "合肥"}, {"Suzhou",    "苏州"}, {"Wuhan",     "武汉"},
        {"Chengdu",   "成都"}, {"Chongqing", "重庆"}, {"Xi'an",     "西安"},
        {"Changsha",  "长沙"}, {"Zhengzhou", "郑州"}, {"Jinan",     "济南"},
        {"Qingdao",   "青岛"}, {"Tianjin",   "天津"}, {"Ningbo",    "宁波"},
        {"Wenzhou",   "温州"}, {"Dongguan",  "东莞"}, {"Foshan",    "佛山"},
        {"Kunming",   "昆明"}, {"Guiyang",   "贵阳"}, {"Nanning",   "南宁"},
        {"Haikou",    "海口"}, {"Harbin",    "哈尔滨"}, {"Shenyang", "沈阳"},
        {"Dalian",    "大连"}, {"Changchun", "长春"}, {"Nanchang",  "南昌"},
    };
    const char *tail = strrchr(en_name, ' ');
    if (tail != NULL && tail[1] != '\0')
        tail++;
    else
        tail = NULL;

    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
    {
        if (ascii_str_eq_nocase(en_name, map[i].en) ||
            (tail != NULL && ascii_str_eq_nocase(tail, map[i].en)))
            return map[i].cn;
    }
    return NULL;
}
