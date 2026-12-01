#include "stm32f1xx_hal.h"
#include "dht22.h"
#include <stdio.h>
#include <string.h>

/* SSD1306, 128 x 64, I2C1: PB6 = SCL, PB7 = SDA. */
#define OLED_WIDTH 128U
#define OLED_HEIGHT 64U
#define OLED_TIMEOUT_MS 100U

static I2C_HandleTypeDef hi2c1;
static uint16_t oled_address;
static uint8_t framebuffer[OLED_WIDTH * OLED_HEIGHT / 8U];

/* The startup file only provides a weak default handler. HAL timeouts and
 * HAL_Delay require a real millisecond tick handler. */
void SysTick_Handler(void)
{
    HAL_IncTick();
}

static void StatusLED_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOC_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
}

static HAL_StatusTypeDef SystemClock_Config(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clock = {0};

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    /* 64 MHz from the internal oscillator gives margin for DHT22 bit timing. */
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
    oscillator.PLL.PLLMUL = RCC_PLL_MUL16;
    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK)
    {
        return HAL_ERROR;
    }

    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                      RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV2;
    clock.APB2CLKDivider = RCC_HCLK_DIV1;
    return HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_2);
}

static HAL_StatusTypeDef I2C1_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_AF_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);

    hi2c1.Instance = I2C1;
    hi2c1.Init.ClockSpeed = 100000;
    hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
    hi2c1.Init.OwnAddress1 = 0;
    hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c1.Init.OwnAddress2 = 0;
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    return HAL_I2C_Init(&hi2c1);
}

static HAL_StatusTypeDef OLED_Commands(const uint8_t *commands, uint8_t count)
{
    uint8_t packet[32];

    if (count > sizeof(packet) - 1U)
    {
        return HAL_ERROR;
    }
    packet[0] = 0x00; /* Following bytes are commands. */
    memcpy(&packet[1], commands, count);
    return HAL_I2C_Master_Transmit(&hi2c1, oled_address, packet,
                                   (uint16_t)(count + 1U), OLED_TIMEOUT_MS);
}

static HAL_StatusTypeDef OLED_Update(void)
{
    uint8_t packet[OLED_WIDTH + 1U];
    packet[0] = 0x40; /* Following bytes are display data. */

    for (uint8_t page = 0; page < OLED_HEIGHT / 8U; ++page)
    {
        const uint8_t position[] = {(uint8_t)(0xB0U + page), 0x00, 0x10};
        if (OLED_Commands(position, sizeof(position)) != HAL_OK)
        {
            return HAL_ERROR;
        }
        memcpy(&packet[1], &framebuffer[page * OLED_WIDTH], OLED_WIDTH);
        if (HAL_I2C_Master_Transmit(&hi2c1, oled_address, packet,
                                    sizeof(packet), OLED_TIMEOUT_MS) != HAL_OK)
        {
            return HAL_ERROR;
        }
    }
    return HAL_OK;
}

static HAL_StatusTypeDef OLED_Init(void)
{
    /* HAL expects the seven-bit I2C address shifted left by one bit. */
    oled_address = 0x3CU << 1;
    if (HAL_I2C_IsDeviceReady(&hi2c1, oled_address, 2, OLED_TIMEOUT_MS) != HAL_OK)
    {
        oled_address = 0x3DU << 1;
        if (HAL_I2C_IsDeviceReady(&hi2c1, oled_address, 2,
                                  OLED_TIMEOUT_MS) != HAL_OK)
        {
            return HAL_ERROR;
        }
    }

    const uint8_t commands[] = {
        0xAE,             /* Display off. */
        0xD5, 0x80,       /* Display clock. */
        0xA8, 0x3F,       /* 64 multiplexed rows. */
        0xD3, 0x00,       /* No display offset. */
        0x40,             /* Start line zero. */
        0x8D, 0x14,       /* Enable internal charge pump. */
        0x20, 0x02,       /* Page addressing mode. */
        0xA1, 0xC8,       /* Segment and COM scan orientation. */
        0xDA, 0x12,       /* COM configuration for 128 x 64. */
        0x81, 0x7F,       /* Contrast. */
        0xD9, 0xF1,       /* Precharge period. */
        0xDB, 0x40,       /* VCOMH level. */
        0xA4, 0xA6,       /* Use RAM contents, non-inverted. */
        0x2E              /* Disable scrolling. */
    };

    if (OLED_Commands(commands, sizeof(commands)) != HAL_OK)
    {
        return HAL_ERROR;
    }
    memset(framebuffer, 0, sizeof(framebuffer));
    if (OLED_Update() != HAL_OK)
    {
        return HAL_ERROR;
    }
    const uint8_t display_on = 0xAF;
    return OLED_Commands(&display_on, 1);
}

static void OLED_Pixel(int x, int y)
{
    if (x >= 0 && x < (int)OLED_WIDTH && y >= 0 && y < (int)OLED_HEIGHT)
    {
        framebuffer[x + (y / 8) * OLED_WIDTH] |= (uint8_t)(1U << (y % 8));
    }
}

static void OLED_DrawChinese16(int x, int y, const uint16_t rows[16])
{
    for (int row = 0; row < 16; ++row)
    {
        for (int column = 0; column < 16; ++column)
        {
            if (rows[row] & (0x8000U >> column))
            {
                OLED_Pixel(x + column, y + row);
            }
        }
    }
}

static void OLED_Line(int x0, int y0, int x1, int y1)
{
    int dx = x1 >= x0 ? x1 - x0 : x0 - x1;
    int dy = y1 >= y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;

    while (1)
    {
        OLED_Pixel(x0, y0);
        if (x0 == x1 && y0 == y1)
        {
            break;
        }
        int twice_error = 2 * error;
        if (twice_error >= dy)
        {
            error += dy;
            x0 += sx;
        }
        if (twice_error <= dx)
        {
            error += dx;
            y0 += sy;
        }
    }
}

/* Five column bytes per glyph, bit zero at the top. Only uppercase ASCII is
 * needed; the temperature/humidity labels use the 16 x 16 Chinese glyphs. */
static void OLED_Char(int x, int y, char character, uint8_t scale)
{
    static const uint8_t digits[10][5] = {
        {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00},
        {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31},
        {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
        {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
        {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E}
    };
    static const uint8_t letters[26][5] = {
        {0x7E, 0x11, 0x11, 0x11, 0x7E}, {0x7F, 0x49, 0x49, 0x49, 0x36},
        {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x41, 0x41, 0x22, 0x1C},
        {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 0x09, 0x09, 0x09, 0x01},
        {0x3E, 0x41, 0x49, 0x49, 0x7A}, {0x7F, 0x08, 0x08, 0x08, 0x7F},
        {0x00, 0x41, 0x7F, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3F, 0x01},
        {0x7F, 0x08, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40},
        {0x7F, 0x02, 0x0C, 0x02, 0x7F}, {0x7F, 0x04, 0x08, 0x10, 0x7F},
        {0x3E, 0x41, 0x41, 0x41, 0x3E}, {0x7F, 0x09, 0x09, 0x09, 0x06},
        {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 0x09, 0x19, 0x29, 0x46},
        {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7F, 0x01, 0x01},
        {0x3F, 0x40, 0x40, 0x40, 0x3F}, {0x1F, 0x20, 0x40, 0x20, 0x1F},
        {0x3F, 0x40, 0x38, 0x40, 0x3F}, {0x63, 0x14, 0x08, 0x14, 0x63},
        {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}
    };
    static const uint8_t blank[5] = {0};
    static const uint8_t minus[5] = {0x08, 0x08, 0x08, 0x08, 0x08};
    static const uint8_t point[5] = {0x00, 0x60, 0x60, 0x00, 0x00};
    static const uint8_t slash[5] = {0x20, 0x10, 0x08, 0x04, 0x02};
    static const uint8_t percent[5] = {0x23, 0x13, 0x08, 0x64, 0x62};
    const uint8_t *glyph = blank;

    if (character >= '0' && character <= '9')
    {
        glyph = digits[character - '0'];
    }
    else if (character >= 'A' && character <= 'Z')
    {
        glyph = letters[character - 'A'];
    }
    else
    {
        switch (character)
        {
        case '-': glyph = minus; break;
        case '.': glyph = point; break;
        case '/': glyph = slash; break;
        case '%': glyph = percent; break;
        default: break;
        }
    }

    for (int column = 0; column < 5; ++column)
    {
        for (int row = 0; row < 7; ++row)
        {
            if (glyph[column] & (1U << row))
            {
                for (int dx = 0; dx < scale; ++dx)
                {
                    for (int dy = 0; dy < scale; ++dy)
                    {
                        OLED_Pixel(x + column * scale + dx, y + row * scale + dy);
                    }
                }
            }
        }
    }
}

static void OLED_Text(int x, int y, const char *text, uint8_t scale)
{
    while (*text != '\0')
    {
        OLED_Char(x, y, *text++, scale);
        x += 6 * scale;
    }
}

static void FormatTenths(char text[8], int16_t value)
{
    uint16_t magnitude = value < 0 ? (uint16_t)(-(int32_t)value) : (uint16_t)value;
    /* Format sign separately so -0.5 is not accidentally shown as 0.5.
     * Integer formatting avoids pulling floating-point printf into flash. */
    snprintf(text, 8, "%s%u.%u", value < 0 ? "-" : "",
             (unsigned)(magnitude / 10U), (unsigned)(magnitude % 10U));
}

static const char *DHT22_StatusText(DHT22_Status status)
{
    switch (status)
    {
    case DHT22_OK: return "OK  /  2.1S";
    case DHT22_NOT_READY: return "STARTING...";
    case DHT22_BUS_LOW: return "DATA STUCK LOW";
    case DHT22_NO_RESPONSE: return "NO SENSOR / PB9";
    case DHT22_TIMEOUT: return "DATA TIMEOUT";
    case DHT22_CHECKSUM_ERROR: return "CHECKSUM ERROR";
    case DHT22_RANGE_ERROR: return "DATA RANGE ERROR";
    default: return "SENSOR INIT ERROR";
    }
}

static void OLED_DrawMonitor(DHT22_Status status, const DHT22_Reading *reading)
{
    /* Row-major, MSB-left glyphs: 温 (U+6E29), 湿 (U+6E7F), 度 (U+5EA6). */
    static const uint16_t wen[16] = {
        0x0000, 0x47F0, 0x2410, 0x2410, 0x07F0, 0x8410, 0x8410, 0x27F0,
        0x2000, 0x4FF8, 0xC948, 0x4948, 0x4948, 0x4948, 0x5FFC, 0x0000
    };
    static const uint16_t shi[16] = {
        0x0000, 0x4FF0, 0x2810, 0x2810, 0x0FF0, 0x8810, 0x8810, 0x2FF0,
        0x2240, 0x4240, 0xD248, 0x4A50, 0x4660, 0x4240, 0x5FFC, 0x0000
    };
    static const uint16_t du[16] = {
        0x0200, 0x0100, 0x7FFC, 0x4440, 0x4440, 0x7FF8, 0x4440, 0x4440,
        0x47C0, 0x4000, 0x5FE0, 0x4820, 0x8440, 0x8380, 0x0C60, 0x701C
    };
    char temperature[8] = "--.-";
    char humidity[8] = "--.-";
    if (status == DHT22_OK)
    {
        FormatTenths(temperature, reading->temperature_tenths);
        FormatTenths(humidity, (int16_t)reading->humidity_tenths);
    }

    /* Center two 16px rows in the upper 54px, with an 8px gap between them.
     * Keep the footer separate now that the header has been removed. */
    const int label_x = 4;
    const int temperature_y = 7;
    const int humidity_y = 31;
    const int value_right = 100;
    const char *status_text = DHT22_StatusText(status);
    const int status_width = (int)strlen(status_text) * 6 - 1;
    const int status_x = ((int)OLED_WIDTH - status_width) / 2;

    memset(framebuffer, 0, sizeof(framebuffer));
    OLED_DrawChinese16(label_x, temperature_y, wen);
    OLED_DrawChinese16(label_x + 16, temperature_y, du);
    OLED_DrawChinese16(label_x, humidity_y, shi);
    OLED_DrawChinese16(label_x + 16, humidity_y, du);

    /* Right alignment leaves room for -40.0 C and 100.0 % without overlap. */
    OLED_Text(value_right - (int)strlen(temperature) * 12,
              temperature_y + 1, temperature, 2);
    OLED_Text(value_right - (int)strlen(humidity) * 12,
              humidity_y + 1, humidity, 2);
    OLED_Line(104, temperature_y + 1, 107, temperature_y + 1);
    OLED_Line(104, temperature_y + 4, 107, temperature_y + 4);
    OLED_Line(104, temperature_y + 1, 104, temperature_y + 4);
    OLED_Line(107, temperature_y + 1, 107, temperature_y + 4);
    OLED_Text(112, temperature_y + 1, "C", 2);
    OLED_Text(109, humidity_y + 1, "%", 2);
    OLED_Text(status_x, 56, status_text, 1);
}

int main(void)
{
    HAL_Init();
    StatusLED_Init();

    if (SystemClock_Config() != HAL_OK || DHT22_Init() != HAL_OK)
    {
        /* Fatal clock/timer initialization failure: blink the active-low LED. */
        while (1)
        {
            HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
            HAL_Delay(250);
        }
    }

    uint8_t i2c_ready = (I2C1_Init() == HAL_OK);
    uint8_t display_ready = 0U;
    uint8_t display_dirty = 1U;
    DHT22_Reading reading = {0};
    DHT22_Status sensor_status = DHT22_NOT_READY;

    /* OLED settling is independent of the longer DHT22 power-up delay. */
    HAL_Delay(200);
    uint32_t last_display_attempt = HAL_GetTick() - 1000U;
    while (1)
    {
        /* NOT_READY means no transaction took place; retain the current UI. */
        DHT22_Status result = DHT22_Read(&reading);
        if (result != DHT22_NOT_READY)
        {
            sensor_status = result;
            display_dirty = 1U;
        }

        uint32_t now = HAL_GetTick();
        if (!display_ready && (uint32_t)(now - last_display_attempt) >= 1000U)
        {
            last_display_attempt = now;
            if (!i2c_ready)
            {
                i2c_ready = (I2C1_Init() == HAL_OK);
            }
            if (i2c_ready)
            {
                display_ready = (OLED_Init() == HAL_OK);
                if (!display_ready)
                {
                    HAL_I2C_DeInit(&hi2c1);
                    i2c_ready = 0U;
                }
            }
            display_dirty = 1U;
        }

        if (display_ready && display_dirty)
        {
            OLED_DrawMonitor(sensor_status, &reading);
            if (OLED_Update() == HAL_OK)
            {
                display_dirty = 0U;
            }
            else
            {
                display_ready = 0U;
                HAL_I2C_DeInit(&hi2c1);
                i2c_ready = 0U;
                last_display_attempt = HAL_GetTick();
            }
        }

        /* No OLED failure can skip sensor polling. PC13 stays off normally. */
        HAL_Delay(20);
    }
}