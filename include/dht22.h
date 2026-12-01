#ifndef DHT22_H
#define DHT22_H

#include "stm32f1xx_hal.h"

/* DHT22/AM2302: 3.3 V, GND, DATA = PB9. TIM2 is reserved by this driver.
 * Use a 4.7-10 kohm DATA pull-up to 3.3 V unless the module includes one. */
#define DHT22_SAMPLE_INTERVAL_MS 2100U

typedef struct
{
    int16_t temperature_tenths;
    uint16_t humidity_tenths;
} DHT22_Reading;

typedef enum
{
    DHT22_OK = 0,
    DHT22_NOT_READY,
    DHT22_BUS_LOW,
    DHT22_NO_RESPONSE,
    DHT22_TIMEOUT,
    DHT22_CHECKSUM_ERROR,
    DHT22_RANGE_ERROR,
    DHT22_ERROR
} DHT22_Status;

HAL_StatusTypeDef DHT22_Init(void);

/* Call from the main loop, not from an ISR. Power-up and retry delays are
 * enforced internally, including after failed transactions. Only DHT22_OK
 * modifies the reading. Capture masks interrupts for at most about 6 ms;
 * the millisecond HAL tick consequently loses a few ticks per transaction. */
DHT22_Status DHT22_Read(DHT22_Reading *reading);

#endif
