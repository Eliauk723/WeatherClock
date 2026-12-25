#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "stm32f4xx.h"
#include "console.h"

#define CONSOLE_DMA_BUF_SIZE    256u
#define CONSOLE_RX_RING_SIZE    256u

static SemaphoreHandle_t write_async_semaphore;
static SemaphoreHandle_t console_tx_mutex;
static console_received_func_t received_func;
static TaskHandle_t rx_notify_task;
static uint8_t dma_tx_buf[CONSOLE_DMA_BUF_SIZE];

static volatile uint8_t rx_ring[CONSOLE_RX_RING_SIZE];
static volatile uint16_t rx_head = 0;
static volatile uint16_t rx_tail = 0;

static void console_io_init(void)
{
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource9, GPIO_AF_USART1);
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource10, GPIO_AF_USART1);

    GPIO_InitTypeDef GPIO_InitStructure;
    GPIO_StructInit(&GPIO_InitStructure);
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
    GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_InitStructure.GPIO_Speed = GPIO_High_Speed;
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_9 | GPIO_Pin_10;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
}

static void console_usart_init(void)
{
    USART_InitTypeDef USART_InitStructure;
    USART_StructInit(&USART_InitStructure);

    USART_InitStructure.USART_BaudRate = 115200u;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;

    USART_Init(USART1, &USART_InitStructure);
    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);
    USART_DMACmd(USART1, USART_DMAReq_Tx, ENABLE);
    USART_Cmd(USART1, ENABLE);
}

static void console_dma_init(void)
{
    DMA_InitTypeDef DMA_InitStruct;
    DMA_StructInit(&DMA_InitStruct);
    DMA_InitStruct.DMA_Channel = DMA_Channel_4;
    DMA_InitStruct.DMA_PeripheralBaseAddr = (uint32_t)&USART1->DR;
    DMA_InitStruct.DMA_DIR = DMA_DIR_MemoryToPeripheral;
    DMA_InitStruct.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    DMA_InitStruct.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    DMA_InitStruct.DMA_MemoryInc = DMA_MemoryInc_Enable;
    DMA_InitStruct.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    DMA_InitStruct.DMA_Mode = DMA_Mode_Normal;
    DMA_InitStruct.DMA_Priority = DMA_Priority_Low;
    DMA_InitStruct.DMA_FIFOMode = DMA_FIFOMode_Disable;
    DMA_InitStruct.DMA_FIFOThreshold = DMA_FIFOThreshold_1QuarterFull;
    DMA_InitStruct.DMA_MemoryBurst = DMA_MemoryBurst_Single;
    DMA_InitStruct.DMA_PeripheralBurst = DMA_PeripheralBurst_Single;
    DMA_ITConfig(DMA2_Stream7, DMA_IT_TC, ENABLE);
    DMA_Init(DMA2_Stream7, &DMA_InitStruct);
}

static void console_int_init(void)
{
    NVIC_InitTypeDef NVIC_InitStructure;
    NVIC_InitStructure.NVIC_IRQChannel = USART1_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 5;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel = DMA2_Stream7_IRQn;
    NVIC_Init(&NVIC_InitStructure);
}

void console_init(void)
{
    write_async_semaphore = xSemaphoreCreateBinary();
    configASSERT(write_async_semaphore);
    console_tx_mutex = xSemaphoreCreateMutex();
    configASSERT(console_tx_mutex);

    console_usart_init();
    console_dma_init();
    console_int_init();
    console_io_init();
}

static void console_write_polling(const char *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
    {
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET)
        {
            ;
        }
        USART_SendData(USART1, (uint8_t)data[i]);
    }
}

void console_write_len(const char *data, uint32_t len)
{
    if (data == NULL || len == 0)
        return;

    /* Safe polling fallback before scheduler, inside ISR, or when IRQs masked (e.g. vAssertCalled) */
    if (console_tx_mutex == NULL ||
        xTaskGetSchedulerState() != taskSCHEDULER_RUNNING ||
        __get_IPSR() != 0u ||
        __get_PRIMASK() != 0u)
    {
        console_write_polling(data, len);
        return;
    }

    if (xSemaphoreTake(console_tx_mutex, pdMS_TO_TICKS(500)) != pdPASS)
    {
        console_write_polling(data, len);
        return;
    }

    uint32_t offset = 0;
    while (offset < len)
    {
        uint32_t chunk = len - offset;
        if (chunk > CONSOLE_DMA_BUF_SIZE)
            chunk = CONSOLE_DMA_BUF_SIZE;

        memcpy(dma_tx_buf, data + offset, chunk);

        /* Ensure previous DMA transfer fully stopped */
        if (DMA_GetCmdStatus(DMA2_Stream7) != DISABLE)
        {
            DMA_Cmd(DMA2_Stream7, DISABLE);
            while (DMA_GetCmdStatus(DMA2_Stream7) != DISABLE)
            {
                ;
            }
        }

        (void)xSemaphoreTake(write_async_semaphore, 0);
        DMA_ClearFlag(DMA2_Stream7,
                      DMA_FLAG_TCIF7 | DMA_FLAG_HTIF7 | DMA_FLAG_TEIF7 |
                      DMA_FLAG_DMEIF7 | DMA_FLAG_FEIF7);
        USART_ClearFlag(USART1, USART_FLAG_TC);

        DMA2_Stream7->M0AR = (uint32_t)dma_tx_buf;
        DMA2_Stream7->NDTR = chunk;
        DMA_Cmd(DMA2_Stream7, ENABLE);

        if (xSemaphoreTake(write_async_semaphore, pdMS_TO_TICKS(500)) != pdPASS)
        {
            DMA_Cmd(DMA2_Stream7, DISABLE);
            while (DMA_GetCmdStatus(DMA2_Stream7) != DISABLE)
            {
                ;
            }
            console_write_polling(data + offset, len - offset);
            break;
        }

        while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET)
        {
            ;
        }
        offset += chunk;
    }

    xSemaphoreGive(console_tx_mutex);
}

void console_write(const char str[])
{
    if (str == NULL)
        return;
    console_write_len(str, (uint32_t)strlen(str));
}

void console_received_register(console_received_func_t func)
{
    received_func = func;
}

void console_set_rx_notify_task(void *task_handle)
{
    rx_notify_task = (TaskHandle_t)task_handle;
}

bool console_read_byte(uint8_t *out)
{
    if (rx_tail == rx_head)
        return false;
    *out = rx_ring[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1u) % CONSOLE_RX_RING_SIZE);
    return true;
}

void USART1_IRQHandler(void)
{
    if (USART_GetFlagStatus(USART1, USART_FLAG_ORE) == SET)
    {
        (void)USART_ReceiveData(USART1);
    }

    if (USART_GetITStatus(USART1, USART_IT_RXNE) == SET)
    {
        uint8_t data = (uint8_t)USART_ReceiveData(USART1);
        uint16_t next = (uint16_t)((rx_head + 1u) % CONSOLE_RX_RING_SIZE);
        if (next != rx_tail)
        {
            rx_ring[rx_head] = data;
            rx_head = next;
        }
        if (received_func != NULL)
        {
            received_func(data);
        }

        if (rx_notify_task != NULL && (data == '\r' || data == '\n'))
        {
            BaseType_t woken = pdFALSE;
            vTaskNotifyGiveFromISR(rx_notify_task, &woken);
            portYIELD_FROM_ISR(woken);
        }

        USART_ClearITPendingBit(USART1, USART_IT_RXNE);
    }
}

void DMA2_Stream7_IRQHandler(void)
{
    if (DMA_GetITStatus(DMA2_Stream7, DMA_IT_TCIF7) == SET)
    {
        DMA_ClearITPendingBit(DMA2_Stream7, DMA_IT_TCIF7);
        BaseType_t pxHigherPriorityTaskWoken = pdFALSE;
        xSemaphoreGiveFromISR(write_async_semaphore, &pxHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(pxHigherPriorityTaskWoken);
    }
}
