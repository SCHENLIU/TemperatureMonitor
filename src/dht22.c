#include "dht22.h"
#include <stddef.h>

#define DHT22_PORT GPIOB
#define DHT22_PIN GPIO_PIN_9
#define DHT22_CAPTURE_TIMEOUT_US 6000U

static TIM_HandleTypeDef dht_timer;
static uint32_t last_attempt_ms;
static uint8_t initialized;

static uint16_t DHT22_Micros(void)
{
    return (uint16_t)__HAL_TIM_GET_COUNTER(&dht_timer);
}

static void DHT22_DelayUs(uint16_t duration)
{
    uint16_t start = DHT22_Micros();
    while ((uint16_t)(DHT22_Micros() - start) < duration)
    {
    }
}

static void DHT22_Release(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = DHT22_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(DHT22_PORT, &gpio);
}

static void DHT22_StartSignal(void)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_GPIO_WritePin(DHT22_PORT, DHT22_PIN, GPIO_PIN_RESET);
    gpio.Pin = DHT22_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT22_PORT, &gpio);

    /* DHT22 needs at least 1 ms low. Interrupts are still enabled here. */
    DHT22_DelayUs(1100U);
}

static uint8_t DHT22_WaitForLevel(GPIO_PinState level, uint16_t timeout_us,
                                uint16_t capture_start)
{
    uint16_t start = DHT22_Micros();
    while (((DHT22_PORT->IDR & DHT22_PIN) != 0U) != (level == GPIO_PIN_SET))
    {
        uint16_t now = DHT22_Micros();
        if ((uint16_t)(now - start) >= timeout_us ||
            (uint16_t)(now - capture_start) >= DHT22_CAPTURE_TIMEOUT_US)
        {
            return 0U;
        }
    }

    return (uint16_t)(DHT22_Micros() - capture_start) < DHT22_CAPTURE_TIMEOUT_US;
}

HAL_StatusTypeDef DHT22_Init(void)
{
    RCC_ClkInitTypeDef clock = {0};
    uint32_t flash_latency;
    initialized = 0U;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();
    DHT22_Release();

    HAL_RCC_GetClockConfig(&clock, &flash_latency);
    uint32_t timer_clock = HAL_RCC_GetPCLK1Freq();
    if (clock.APB1CLKDivider != RCC_HCLK_DIV1)
    {
        /* STM32F1 doubles the timer clock when APB1 is prescaled. */
        timer_clock *= 2U;
    }
    if (timer_clock < 1000000U || timer_clock % 1000000U != 0U)
    {
        return HAL_ERROR;
    }

    dht_timer.Instance = TIM2;
    dht_timer.Init.Prescaler = timer_clock / 1000000U - 1U;
    dht_timer.Init.CounterMode = TIM_COUNTERMODE_UP;
    dht_timer.Init.Period = 0xFFFFU;
    dht_timer.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    dht_timer.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&dht_timer) != HAL_OK ||
        HAL_TIM_Base_Start(&dht_timer) != HAL_OK)
    {
        return HAL_ERROR;
    }

    /* Also enforces the sensor's stabilization delay after power-on. */
    last_attempt_ms = HAL_GetTick();
    initialized = 1U;
    return HAL_OK;
}

DHT22_Status DHT22_Read(DHT22_Reading *reading)
{
    if (!initialized || reading == NULL)
    {
        return DHT22_ERROR;
    }
    if ((uint32_t)(HAL_GetTick() - last_attempt_ms) < DHT22_SAMPLE_INTERVAL_MS)
    {
        return DHT22_NOT_READY;
    }

    uint8_t bytes[5] = {0};
    DHT22_Status status = DHT22_OK;
    DHT22_StartSignal();

    /* The timer keeps running while interrupts are masked; HAL_GetTick does
     * not. Save PRIMASK so every exit restores the caller's interrupt state. */
    uint32_t interrupt_mask = __get_PRIMASK();
    __disable_irq();
    uint16_t capture_start = DHT22_Micros();
    DHT22_Release();

    if (!DHT22_WaitForLevel(GPIO_PIN_SET, 40U, capture_start))
    {
        status = DHT22_BUS_LOW;
        goto capture_done;
    }
    if (!DHT22_WaitForLevel(GPIO_PIN_RESET, 120U, capture_start))
    {
        status = DHT22_NO_RESPONSE;
        goto capture_done;
    }
    /* Sensor response: approximately 80 us low followed by 80 us high. */
    if (!DHT22_WaitForLevel(GPIO_PIN_SET, 120U, capture_start) ||
        !DHT22_WaitForLevel(GPIO_PIN_RESET, 120U, capture_start))
    {
        status = DHT22_TIMEOUT;
        goto capture_done;
    }

    for (uint8_t bit = 0U; bit < 40U; ++bit)
    {
        /* Each bit begins low, then is high for ~26 us (0) or ~70 us (1). */
        if (!DHT22_WaitForLevel(GPIO_PIN_SET, 100U, capture_start))
        {
            status = DHT22_TIMEOUT;
            goto capture_done;
        }
        uint16_t high_start = DHT22_Micros();
        if (!DHT22_WaitForLevel(GPIO_PIN_RESET, 100U, capture_start))
        {
            status = DHT22_TIMEOUT;
            goto capture_done;
        }
        uint16_t high_duration = (uint16_t)(DHT22_Micros() - high_start);
        if (high_duration < 10U)
        {
            status = DHT22_TIMEOUT;
            goto capture_done;
        }
        bytes[bit / 8U] = (uint8_t)((bytes[bit / 8U] << 1U) |
                                   (high_duration >= 50U ? 1U : 0U));
    }

capture_done:
    DHT22_Release();
    __set_PRIMASK(interrupt_mask);
    /* Failures also get the full cooldown, measured from capture completion. */
    last_attempt_ms = HAL_GetTick();
    if (status != DHT22_OK)
    {
        return status;
    }

    uint8_t checksum = (uint8_t)(bytes[0] + bytes[1] + bytes[2] + bytes[3]);
    if (checksum != bytes[4])
    {
        return DHT22_CHECKSUM_ERROR;
    }

    uint16_t humidity = (uint16_t)(((uint16_t)bytes[0] << 8U) | bytes[1]);
    uint16_t raw_temperature = (uint16_t)(((uint16_t)bytes[2] << 8U) | bytes[3]);
    uint16_t magnitude = raw_temperature & 0x7FFFU;
    uint8_t negative = (raw_temperature & 0x8000U) != 0U;
    if (humidity > 1000U || magnitude > (negative ? 400U : 800U))
    {
        return DHT22_RANGE_ERROR;
    }

    reading->temperature_tenths = negative ? -(int16_t)magnitude : (int16_t)magnitude;
    reading->humidity_tenths = humidity;
    return DHT22_OK;
}
