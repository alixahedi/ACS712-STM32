/**
 * ACS712-STM32 — STM32 HAL usage sketch
 * Author: Ali Xahedi — https://github.com/alixahedi
 * License: MIT
 *
 * Wire the ACS712 output to PA1. The pin must stay inside 0..3.3 V.
 * Call these functions after HAL_Init() and the system clock setup.
 * Keep the load off while example_acs_start() runs ACS_Zero().
 */
#include "ACS.h"

static ACS sensor;

void example_acs_start(void)
{
    if (ACS_Begin(&sensor, GPIOA, GPIO_PIN_1) != ACS_OK) {
        return;
    }

    ACS_SetModel(&sensor, ACS_MODEL_30A);

    /* 10k/10k divider in front of the pin: ACS_SetDivider(&sensor, 1, 2); */
    /* One bench point, meter 3.19 A and library 3.36 A:
     * ACS_SetScale(&sensor, 319, 336);
     */

    (void)ACS_Zero(&sensor);
}

int32_t example_acs_read_mA(void)
{
    return ACS_mA(&sensor);
}

void example_acs_read(ACS_Sample *sample)
{
    if (sample == 0) {
        return;
    }
    (void)ACS_Read(&sensor, sample);
}
