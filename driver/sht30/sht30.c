#include <stdbool.h>
#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx.h"
#include "tim_delay.h"
#include "sht30.h"

// SHT30-DIS 的 8 位写地址：7 位地址 0x44 左移一位，ADDR 接高电平时为 0x45。
#define SHT30_ADDR_PRIMARY    0x88
#define SHT30_ADDR_ALTERNATE  0x8A

#define SHT30_CMD_SOFT_RESET  0x30A2
#define SHT30_CMD_MEASURE_HIGH 0x2400

static uint8_t sht30_addr;

static void sht30_i2c_hw_init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct;
    GPIO_StructInit(&GPIO_InitStruct);
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStruct.GPIO_OType = GPIO_OType_OD;
    GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_InitStruct.GPIO_Speed = GPIO_High_Speed;
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_10 | GPIO_Pin_11;
    GPIO_Init(GPIOB, &GPIO_InitStruct);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource10, GPIO_AF_I2C2);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource11, GPIO_AF_I2C2);

    I2C_DeInit(I2C2);
    I2C_SoftwareResetCmd(I2C2, ENABLE);
    tim_delay_us(10);
    I2C_SoftwareResetCmd(I2C2, DISABLE);

    I2C_InitTypeDef I2C_InitStruct;
    I2C_StructInit(&I2C_InitStruct);
    I2C_InitStruct.I2C_Ack = I2C_Ack_Enable;
    I2C_InitStruct.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
    I2C_InitStruct.I2C_ClockSpeed = 100ul * 1000ul;
    I2C_InitStruct.I2C_DutyCycle = I2C_DutyCycle_2;
    I2C_InitStruct.I2C_Mode = I2C_Mode_I2C;
    I2C_InitStruct.I2C_OwnAddress1 = 0x00;
    I2C_Init(I2C2, &I2C_InitStruct);
    I2C_Cmd(I2C2, ENABLE);
}

static void sht30_i2c_bus_unlock(void)
{
    I2C_Cmd(I2C2, DISABLE);

    GPIO_InitTypeDef GPIO_InitStruct;
    GPIO_StructInit(&GPIO_InitStruct);
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_OUT;
    GPIO_InitStruct.GPIO_OType = GPIO_OType_OD;
    GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Medium_Speed;
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_10 | GPIO_Pin_11;
    GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* Release SCL/SDA high, then clock up to 9 SCL pulses until SDA is released */
    GPIO_SetBits(GPIOB, GPIO_Pin_10 | GPIO_Pin_11);
    tim_delay_us(5);

    for (uint8_t i = 0; i < 9u; i++) {
        if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_11) == Bit_SET)
            break;
        GPIO_ResetBits(GPIOB, GPIO_Pin_10);
        tim_delay_us(5);
        GPIO_SetBits(GPIOB, GPIO_Pin_10);
        tim_delay_us(5);
    }

    /* Generate an explicit STOP condition: SDA low -> SCL high -> SDA high */
    GPIO_ResetBits(GPIOB, GPIO_Pin_11);
    tim_delay_us(5);
    GPIO_SetBits(GPIOB, GPIO_Pin_10);
    tim_delay_us(5);
    GPIO_SetBits(GPIOB, GPIO_Pin_11);
    tim_delay_us(5);

    sht30_i2c_hw_init();
}

static void sht30_i2c_recover(void)
{
    I2C_GenerateSTOP(I2C2, ENABLE);
    I2C_ClearFlag(I2C2, I2C_FLAG_AF);
    I2C_AcknowledgeConfig(I2C2, ENABLE);

    uint32_t timeout = 1000;
    while (I2C_GetFlagStatus(I2C2, I2C_FLAG_BUSY) && timeout > 0) {
        tim_delay_us(10);
        timeout -= 10;
    }

    if (I2C_GetFlagStatus(I2C2, I2C_FLAG_BUSY) == SET) {
        sht30_i2c_bus_unlock();
    }
}

static bool sht30_wait_event(uint32_t event)
{
    uint32_t timeout = 1000;
    while (!I2C_CheckEvent(I2C2, event) && timeout > 0) {
        tim_delay_us(10);
        timeout -= 10;
    }
    if (timeout <= 0) {
        sht30_i2c_recover();
        return false;
    }
    return true;
}

static bool sht30_wait_flag_set(uint32_t flag)
{
    uint32_t timeout = 1000;
    while (I2C_GetFlagStatus(I2C2, flag) == RESET && timeout > 0) {
        tim_delay_us(10);
        timeout -= 10;
    }
    if (timeout <= 0) {
        sht30_i2c_recover();
        return false;
    }
    return true;
}

static bool sht30_write_bytes(uint8_t addr, const uint8_t data[], uint32_t length)
{
    if (I2C_GetFlagStatus(I2C2, I2C_FLAG_BUSY) == SET)
        sht30_i2c_recover();

    I2C_AcknowledgeConfig(I2C2, ENABLE);
    I2C_GenerateSTART(I2C2, ENABLE);
    if (!sht30_wait_event(I2C_EVENT_MASTER_MODE_SELECT))
        return false;

    I2C_Send7bitAddress(I2C2, addr, I2C_Direction_Transmitter);
    if (!sht30_wait_event(I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED))
        return false;
    if (I2C_GetFlagStatus(I2C2, I2C_FLAG_AF) == SET) {
        sht30_i2c_recover();
        return false;
    }

    for (uint32_t i = 0; i < length; i++) {
        I2C_SendData(I2C2, data[i]);
        uint32_t ev = (i + 1u < length) ? I2C_EVENT_MASTER_BYTE_TRANSMITTING
                                        : I2C_EVENT_MASTER_BYTE_TRANSMITTED;
        if (!sht30_wait_event(ev))
            return false;
    }
    if (I2C_GetFlagStatus(I2C2, I2C_FLAG_AF) == SET) {
        sht30_i2c_recover();
        return false;
    }

    I2C_GenerateSTOP(I2C2, ENABLE);
    return true;
}

static bool sht30_read_bytes(uint8_t addr, uint8_t data[], uint32_t length)
{
    if (I2C_GetFlagStatus(I2C2, I2C_FLAG_BUSY) == SET)
        sht30_i2c_recover();

    I2C_AcknowledgeConfig(I2C2, ENABLE);
    I2C_GenerateSTART(I2C2, ENABLE);
    if (!sht30_wait_event(I2C_EVENT_MASTER_MODE_SELECT))
        return false;

    I2C_Send7bitAddress(I2C2, addr, I2C_Direction_Receiver);
    if (!sht30_wait_event(I2C_EVENT_MASTER_RECEIVER_MODE_SELECTED))
        return false;
    if (I2C_GetFlagStatus(I2C2, I2C_FLAG_AF) == SET) {
        sht30_i2c_recover();
        return false;
    }

    if (length == 0u) {
        I2C_GenerateSTOP(I2C2, ENABLE);
        return true;
    }

    if (length == 1u) {
        I2C_AcknowledgeConfig(I2C2, DISABLE);
        I2C_GenerateSTOP(I2C2, ENABLE);
        if (!sht30_wait_event(I2C_EVENT_MASTER_BYTE_RECEIVED))
            return false;
        data[0] = I2C_ReceiveData(I2C2);
        I2C_AcknowledgeConfig(I2C2, ENABLE);
        return true;
    }

    for (uint32_t i = 0; i < length - 2u; i++) {
        if (!sht30_wait_event(I2C_EVENT_MASTER_BYTE_RECEIVED))
            return false;
        data[i] = I2C_ReceiveData(I2C2);
    }

    if (!sht30_wait_flag_set(I2C_FLAG_BTF))
        return false;

    taskENTER_CRITICAL();
    I2C_AcknowledgeConfig(I2C2, DISABLE);
    data[length - 2u] = I2C_ReceiveData(I2C2);
    I2C_GenerateSTOP(I2C2, ENABLE);
    taskEXIT_CRITICAL();

    if (!sht30_wait_event(I2C_EVENT_MASTER_BYTE_RECEIVED))
        return false;
    data[length - 1u] = I2C_ReceiveData(I2C2);

    I2C_AcknowledgeConfig(I2C2, ENABLE);
    return true;
}

static bool sht30_send_command(uint16_t command)
{
    uint8_t data[2] = { (uint8_t)(command >> 8), (uint8_t)command };
    return sht30_write_bytes(sht30_addr, data, sizeof(data));
}

static uint8_t sht30_crc8(uint8_t msb, uint8_t lsb)
{
    uint8_t crc = 0xFF;
    uint8_t data[2] = { msb, lsb };

    for (uint32_t i = 0; i < sizeof(data); i++) {
        crc ^= data[i];
        for (uint32_t bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }

    return crc;
}

bool sht30_init(void)
{
    sht30_i2c_bus_unlock();

    vTaskDelay(pdMS_TO_TICKS(2));

    const uint8_t addresses[] = { SHT30_ADDR_PRIMARY, SHT30_ADDR_ALTERNATE };
    for (uint32_t i = 0; i < sizeof(addresses); i++) {
        sht30_addr = addresses[i];
        if (sht30_send_command(SHT30_CMD_SOFT_RESET)) {
            vTaskDelay(pdMS_TO_TICKS(2));
            return true;
        }
    }

    sht30_addr = 0;
    return false;
}

bool sht30_start_measurement(void)
{
    if (sht30_addr == 0)
        return false;
    return sht30_send_command(SHT30_CMD_MEASURE_HIGH);
}

bool sht30_wait_for_measurement(void)
{
    // 高重复性单次测量最长 15.5 ms；多等一点，禁用时钟拉伸后等待是安全的。
    vTaskDelay(pdMS_TO_TICKS(20));
    return true;
}

bool sht30_read_measurement(float *temperature, float *humidity)
{
    if (sht30_addr == 0)
        return false;

    uint8_t data[6];
    if (!sht30_read_bytes(sht30_addr, data, sizeof(data)))
        return false;
    if (sht30_crc8(data[0], data[1]) != data[2] || sht30_crc8(data[3], data[4]) != data[5])
        return false;

    uint16_t raw_temperature = ((uint16_t)data[0] << 8) | data[1];
    uint16_t raw_humidity = ((uint16_t)data[3] << 8) | data[4];

    *temperature = -45.0f + 175.0f * (float)raw_temperature / 65535.0f;
    *humidity = 100.0f * (float)raw_humidity / 65535.0f;
    return true;
}
