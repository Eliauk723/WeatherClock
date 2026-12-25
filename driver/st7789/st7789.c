#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "stm32f4xx.h"
#include "st7789.h"
#include "font.h"
#include "image.h"

/*
 * Pin map:
 *   CLK   - PB13 (SPI2_SCK)
 *   MOSI  - PC3  (SPI2_MOSI)
 *   MISO  - PC2  (SPI2_MISO)
 *   CS    - PE2
 *   RESET - PE3
 *   DC    - PE4
 *   BL    - PE5  (TIM9_CH1 PWM)
 */
#define CS_PORT         GPIOE
#define CS_PIN          GPIO_Pin_2
#define RESET_PORT      GPIOE
#define RESET_PIN       GPIO_Pin_3
#define DC_PORT         GPIOE
#define DC_PIN          GPIO_Pin_4
#define BL_PORT         GPIOE
#define BL_PIN          GPIO_Pin_5

#define FONT_MAX_WIDTH  80u
#define FONT_CHUNK_ROWS 16u

static SemaphoreHandle_t write_gram_semaphore;
static uint8_t backlight_percent = 85;
static uint16_t font_chunk_buf[FONT_MAX_WIDTH * FONT_CHUNK_ROWS];

static void st7789_init_display(void);

static void st7789_backlight_pwm_init(void)
{
    /* APB2 timer clock = 168 MHz -> Prescaler 168 -> 1 MHz; Period 1000 -> 1 kHz PWM */
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_TimeBaseStructInit(&TIM_TimeBaseStructure);
    TIM_TimeBaseStructure.TIM_Prescaler = 168u - 1u;
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
    TIM_TimeBaseStructure.TIM_Period = 1000u - 1u;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseInit(TIM9, &TIM_TimeBaseStructure);

    TIM_OCInitTypeDef TIM_OCInitStructure;
    TIM_OCStructInit(&TIM_OCInitStructure);
    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_Pulse = 0;
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;
    TIM_OC1Init(TIM9, &TIM_OCInitStructure);
    TIM_OC1PreloadConfig(TIM9, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(TIM9, ENABLE);
    TIM_Cmd(TIM9, ENABLE);
}

void st7789_set_backlight_percent(uint8_t percent)
{
    if (percent > 100u)
        percent = 100u;
    backlight_percent = percent;
    TIM_SetCompare1(TIM9, (uint32_t)percent * 10u);
}

uint8_t st7789_get_backlight_percent(void)
{
    return backlight_percent;
}

static void st7789_io_init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct;
    GPIO_StructInit(&GPIO_InitStruct);

    GPIO_SetBits(GPIOE, CS_PIN | RESET_PIN | DC_PIN);

    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_OUT;
    GPIO_InitStruct.GPIO_OType = GPIO_OType_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Medium_Speed;
    GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_NOPULL;
    GPIO_InitStruct.GPIO_Pin = CS_PIN | RESET_PIN | DC_PIN;
    GPIO_Init(GPIOE, &GPIO_InitStruct);

    /* PE5 -> TIM9_CH1 PWM backlight */
    GPIO_PinAFConfig(BL_PORT, GPIO_PinSource5, GPIO_AF_TIM9);
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStruct.GPIO_Pin = BL_PIN;
    GPIO_Init(BL_PORT, &GPIO_InitStruct);

    GPIO_PinAFConfig(GPIOB, GPIO_PinSource13, GPIO_AF_SPI2);
    GPIO_PinAFConfig(GPIOC, GPIO_PinSource2, GPIO_AF_SPI2);
    GPIO_PinAFConfig(GPIOC, GPIO_PinSource3, GPIO_AF_SPI2);

    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStruct.GPIO_OType = GPIO_OType_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Medium_Speed;
    GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_NOPULL;
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_13;
    GPIO_Init(GPIOB, &GPIO_InitStruct);
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_2 | GPIO_Pin_3;
    GPIO_Init(GPIOC, &GPIO_InitStruct);
}

static void st7789_spi_init(void)
{
    SPI_InitTypeDef SPI_InitStruct;
    SPI_StructInit(&SPI_InitStruct);
    SPI_InitStruct.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStruct.SPI_Mode = SPI_Mode_Master;
    SPI_InitStruct.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStruct.SPI_CPOL = SPI_CPOL_Low;
    SPI_InitStruct.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStruct.SPI_NSS = SPI_NSS_Soft;
    SPI_InitStruct.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_8;
    SPI_InitStruct.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_Init(SPI2, &SPI_InitStruct);
    SPI_DMACmd(SPI2, SPI_I2S_DMAReq_Tx, ENABLE);
    SPI_Cmd(SPI2, ENABLE);
}

static void st7789_dma_init(void)
{
    DMA_InitTypeDef DMA_InitStruct;
    DMA_StructInit(&DMA_InitStruct);
    DMA_InitStruct.DMA_Channel = DMA_Channel_0;
    DMA_InitStruct.DMA_PeripheralBaseAddr = (uint32_t)&SPI2->DR;
    DMA_InitStruct.DMA_DIR = DMA_DIR_MemoryToPeripheral;
    DMA_InitStruct.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    DMA_InitStruct.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    DMA_InitStruct.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
    DMA_InitStruct.DMA_Mode = DMA_Mode_Normal;
    DMA_InitStruct.DMA_Priority = DMA_Priority_High;
    DMA_InitStruct.DMA_FIFOMode = DMA_FIFOMode_Disable;
    DMA_InitStruct.DMA_FIFOThreshold = DMA_FIFOThreshold_1QuarterFull;
    DMA_InitStruct.DMA_MemoryBurst = DMA_MemoryBurst_Single;
    DMA_InitStruct.DMA_PeripheralBurst = DMA_PeripheralBurst_Single;
    DMA_ITConfig(DMA1_Stream4, DMA_IT_TC, ENABLE);
    DMA_Init(DMA1_Stream4, &DMA_InitStruct);
}

static void st7789_int_init(void)
{
    NVIC_InitTypeDef NVIC_InitStructure;
    NVIC_InitStructure.NVIC_IRQChannel = DMA1_Stream4_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 5;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
}

void st7789_init(void)
{
    write_gram_semaphore = xSemaphoreCreateBinary();
    configASSERT(write_gram_semaphore);

    st7789_spi_init();
    st7789_dma_init();
    st7789_int_init();
    st7789_backlight_pwm_init();
    st7789_io_init();

    st7789_init_display();
}

static void st7789_spi_set_datasize(uint16_t datasize)
{
    while (SPI_GetFlagStatus(SPI2, SPI_FLAG_BSY) != RESET)
    {
        ;
    }
    SPI_Cmd(SPI2, DISABLE);
    SPI_DataSizeConfig(SPI2, datasize);
    SPI_Cmd(SPI2, ENABLE);
}

static void st7789_write_register(uint8_t reg, uint8_t data[], uint16_t length)
{
    st7789_spi_set_datasize(SPI_DataSize_8b);

    GPIO_ResetBits(CS_PORT, CS_PIN);

    GPIO_ResetBits(DC_PORT, DC_PIN);
    SPI_SendData(SPI2, reg);
    while (SPI_GetFlagStatus(SPI2, SPI_FLAG_TXE) == RESET);
    while (SPI_GetFlagStatus(SPI2, SPI_FLAG_BSY) != RESET);

    GPIO_SetBits(DC_PORT, DC_PIN);
    for (uint16_t i = 0; i < length; i++)
    {
        SPI_SendData(SPI2, data[i]);
        while (!SPI_GetFlagStatus(SPI2, SPI_FLAG_TXE));
    }
    while (SPI_GetFlagStatus(SPI2, SPI_FLAG_BSY) != RESET);

    GPIO_SetBits(CS_PORT, CS_PIN);
}

static void st7789_dma_send_halfwords(const uint8_t *data, uint32_t halfwords, bool singlecolor)
{
    while (halfwords > 0)
    {
        uint32_t chunk_size = halfwords < 65535u ? halfwords : 65535u;

        if (DMA_GetCmdStatus(DMA1_Stream4) != DISABLE)
        {
            DMA_Cmd(DMA1_Stream4, DISABLE);
            while (DMA_GetCmdStatus(DMA1_Stream4) != DISABLE)
            {
                ;
            }
        }

        (void)xSemaphoreTake(write_gram_semaphore, 0);
        DMA_ClearFlag(DMA1_Stream4,
                      DMA_FLAG_TCIF4 | DMA_FLAG_HTIF4 | DMA_FLAG_TEIF4 |
                      DMA_FLAG_DMEIF4 | DMA_FLAG_FEIF4);

        if (singlecolor) DMA1_Stream4->CR &= ~DMA_SxCR_MINC;
        else             DMA1_Stream4->CR |= DMA_SxCR_MINC;
        DMA1_Stream4->M0AR = (uint32_t)data;
        DMA1_Stream4->NDTR = chunk_size;

        DMA_Cmd(DMA1_Stream4, ENABLE);
        xSemaphoreTake(write_gram_semaphore, portMAX_DELAY);

        if (!singlecolor)
            data += chunk_size * 2u;
        halfwords -= chunk_size;
    }
}

static void st7789_write_gram(const uint8_t *data, uint32_t length, bool singlecolor)
{
    st7789_spi_set_datasize(SPI_DataSize_16b);

    GPIO_ResetBits(CS_PORT, CS_PIN);
    GPIO_SetBits(DC_PORT, DC_PIN);

    st7789_dma_send_halfwords(data, length >> 1, singlecolor);

    while (SPI_GetFlagStatus(SPI2, SPI_FLAG_BSY) != RESET);

    GPIO_SetBits(CS_PORT, CS_PIN);
}

static void st7789_reset(void)
{
    GPIO_ResetBits(RESET_PORT, RESET_PIN);
    vTaskDelay(pdMS_TO_TICKS(10));
    GPIO_SetBits(RESET_PORT, RESET_PIN);
    vTaskDelay(pdMS_TO_TICKS(120));
}

static void st7789_init_display(void)
{
    st7789_reset();

    st7789_write_register(0x11, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(120));

    st7789_write_register(0x36, (uint8_t[]){0x00}, 1);
    st7789_write_register(0x3A, (uint8_t[]){0x55}, 1);
    st7789_write_register(0xB7, (uint8_t[]){0x46}, 1);
    st7789_write_register(0xBB, (uint8_t[]){0x1B}, 1);
    st7789_write_register(0xC0, (uint8_t[]){0x2C}, 1);
    st7789_write_register(0xC2, (uint8_t[]){0x01}, 1);
    st7789_write_register(0xC4, (uint8_t[]){0x20}, 1);
    st7789_write_register(0xC6, (uint8_t[]){0x0F}, 1);
    st7789_write_register(0xD0, (uint8_t[]){0xA4, 0xA1}, 2);
    st7789_write_register(0xD6, (uint8_t[]){0xA1}, 1);
    st7789_write_register(0xE0, (uint8_t[]){0xF0, 0x00, 0x06, 0x04, 0x05, 0x05, 0x31, 0x44, 0x48, 0x36, 0x12, 0x12, 0x2B, 0x34}, 14);
    st7789_write_register(0xE1, (uint8_t[]){0xF0, 0x0B, 0x0F, 0x0F, 0x0D, 0x26, 0x31, 0x43, 0x47, 0x38, 0x14, 0x14, 0x2C, 0x32}, 14);
    st7789_write_register(0x21, NULL, 0);
    st7789_write_register(0x29, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    st7789_fill_color(0, 0, ST7789_WIDTH - 1, ST7789_HEIGHT - 1, 0x0000);
    st7789_set_backlight_percent(backlight_percent);
}

static bool in_screen_range(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    if (x1 >= ST7789_WIDTH || y1 >= ST7789_HEIGHT)
        return false;
    if (x2 >= ST7789_WIDTH || y2 >= ST7789_HEIGHT)
        return false;
    if (x1 > x2 || y1 > y2)
        return false;
    return true;
}

static void st7789_set_range_and_prepare_gram(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    st7789_write_register(0x2A, (uint8_t[]){(x1 >> 8) & 0xff, x1 & 0xff, (x2 >> 8) & 0xff, x2 & 0xff}, 4);
    st7789_write_register(0x2B, (uint8_t[]){(y1 >> 8) & 0xff, y1 & 0xff, (y2 >> 8) & 0xff, y2 & 0xff}, 4);
    st7789_write_register(0x2C, NULL, 0);
}

void st7789_fill_color(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    static uint16_t fill_pixel;
    if (!in_screen_range(x1, y1, x2, y2))
        return;

    st7789_set_range_and_prepare_gram(x1, y1, x2, y2);

    fill_pixel = color;
    uint32_t pixels = (uint32_t)(x2 - x1 + 1u) * (uint32_t)(y2 - y1 + 1u);
    st7789_write_gram((const uint8_t *)&fill_pixel, pixels * 2u, true);
}

static void st7789_draw_font(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                             const uint8_t *model, uint16_t color, uint16_t bg_color)
{
    if (width == 0 || height == 0 || width > FONT_MAX_WIDTH)
        return;

    uint16_t bytes_per_row = (width + 7u) / 8u;

    st7789_set_range_and_prepare_gram(x, y, x + width - 1u, y + height - 1u);

    st7789_spi_set_datasize(SPI_DataSize_16b);
    GPIO_ResetBits(CS_PORT, CS_PIN);
    GPIO_SetBits(DC_PORT, DC_PIN);

    for (uint16_t row_start = 0; row_start < height; row_start += FONT_CHUNK_ROWS)
    {
        uint16_t chunk_rows = height - row_start;
        if (chunk_rows > FONT_CHUNK_ROWS)
            chunk_rows = FONT_CHUNK_ROWS;

        uint16_t *pbuf = font_chunk_buf;
        for (uint16_t r = 0; r < chunk_rows; r++)
        {
            const uint8_t *row_data = model + (row_start + r) * bytes_per_row;
            for (uint16_t col = 0; col < width; col++)
            {
                uint8_t pixel = row_data[col / 8u] & (uint8_t)(1u << (7u - (col % 8u)));
                *pbuf++ = pixel ? color : bg_color;
            }
        }
        st7789_dma_send_halfwords((const uint8_t *)font_chunk_buf, (uint32_t)width * chunk_rows, false);
    }

    while (SPI_GetFlagStatus(SPI2, SPI_FLAG_BSY) != RESET);
    GPIO_SetBits(CS_PORT, CS_PIN);
}

static const uint8_t *ascii_get_model(const char ch, const font_t *font)
{
    if (font->ascii_model == NULL)
        return NULL;

    uint16_t bytes_per_row = (font->size / 2u + 7u) / 8u;
    uint16_t bytes_per_char = font->size * bytes_per_row;

    if (font->ascii_map)
    {
        const char *map = font->ascii_map;
        do
        {
            if (*map == ch)
                return font->ascii_model + (map - font->ascii_map) * bytes_per_char;
        } while (*(++map) != '\0');
    }
    else
    {
        return font->ascii_model + (ch - ' ') * bytes_per_char;
    }

    return NULL;
}

static void st7789_write_ascii(uint16_t x, uint16_t y, char ch, uint16_t color, uint16_t bg_color, const font_t *font)
{
    if (font == NULL)
        return;

    uint16_t fheight = font->size, fwidth = font->size / 2u;
    if (!in_screen_range(x, y, x + fwidth - 1u, y + fheight - 1u))
        return;

    if (ch < 0x20 || ch > 0x7E)
        return;

    const uint8_t *model = ascii_get_model(ch, font);
    if (model)
        st7789_draw_font(x, y, fwidth, fheight, model, color, bg_color);
}

static void st7789_write_chinese(uint16_t x, uint16_t y, const char *ch, uint16_t color, uint16_t bg_color, const font_t *font)
{
    if (ch == NULL || font == NULL || font->chinese == NULL)
        return;

    uint16_t fheight = font->size, fwidth = font->size;
    if (!in_screen_range(x, y, x + fwidth - 1u, y + fheight - 1u))
        return;

    const font_chinese_t *c = font->chinese;
    for (; c->name != NULL; c++)
    {
        if (strcmp(c->name, ch) == 0)
            break;
    }
    if (c->name == NULL)
        return;

    st7789_draw_font(x, y, fwidth, fheight, c->model, color, bg_color);
}

static bool is_gb2312(char ch)
{
    return ((unsigned char)ch >= 0xA1u && (unsigned char)ch <= 0xF7u);
}

void st7789_write_string(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg_color, const font_t *font)
{
    if (str == NULL || font == NULL)
        return;

    while (*str)
    {
        int len = is_gb2312(*str) ? 2 : 1;
        if (len == 1)
        {
            st7789_write_ascii(x, y, *str, color, bg_color, font);
            str++;
            x += font->size / 2u;
        }
        else
        {
            if (str[1] == '\0')
                break;
            char ch[5];
            ch[0] = str[0];
            ch[1] = str[1];
            ch[2] = '\0';
            st7789_write_chinese(x, y, ch, color, bg_color, font);
            str += 2;
            x += font->size;
        }
    }
}

void st7789_draw_image(uint16_t x, uint16_t y, const image_t *image)
{
    if (image == NULL || image->data == NULL)
        return;
    if (x >= ST7789_WIDTH || y >= ST7789_HEIGHT ||
        x + image->width - 1u >= ST7789_WIDTH || y + image->height - 1u >= ST7789_HEIGHT)
        return;

    st7789_set_range_and_prepare_gram(x, y, x + image->width - 1u, y + image->height - 1u);
    st7789_write_gram(image->data, (uint32_t)image->width * image->height * 2u, false);
}

void DMA1_Stream4_IRQHandler(void)
{
    if (DMA_GetITStatus(DMA1_Stream4, DMA_IT_TCIF4) == SET)
    {
        DMA_ClearITPendingBit(DMA1_Stream4, DMA_IT_TCIF4);
        BaseType_t pxHigherPriorityTaskWoken = pdFALSE;
        xSemaphoreGiveFromISR(write_gram_semaphore, &pxHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(pxHigherPriorityTaskWoken);
    }
}
