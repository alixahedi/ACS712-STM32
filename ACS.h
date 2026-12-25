/**
 * @file    ACS.h
 * @brief   ACS712-STM32 current sensor object.
 *
 * One ACS object is one sensor. Begin starts ADC1, sets the pin analog,
 * and takes the ADC channel from the pin.
 *
 *   ACS sensor;
 *   ACS_Begin(&sensor, GPIOA, GPIO_PIN_1);
 *   ACS_Zero(&sensor);              // load OFF
 *   int32_t mA = ACS_mA(&sensor);
 *
 * The STM32 pin must stay inside 0..3.3 V.
 */
#ifndef ACS_H
#define ACS_H

#include <stdint.h>

#if defined(STM32F4) || defined(STM32F4xx)
#include "stm32f4xx_hal.h"
#elif defined(STM32L4) || defined(STM32L4xx)
#include "stm32l4xx_hal.h"
#elif defined(STM32G0) || defined(STM32G0xx)
#include "stm32g0xx_hal.h"
#else
#include "stm32f1xx_hal.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define ACS_NAME     "ACS712-STM32"
#define ACS_VERSION  "1.1.0"

#define ACS_MV_5A    185U
#define ACS_MV_20A   100U
#define ACS_MV_30A    66U

typedef enum {
    ACS_OK = 0,
    ACS_ERR_PARAM,
    ACS_ERR_PIN,
    ACS_ERR_ADC,
    ACS_ERR_NOT_READY,
    ACS_ERR_NO_ZERO
} ACS_Status;

typedef enum {
    ACS_MODEL_5A = 0,
    ACS_MODEL_20A,
    ACS_MODEL_30A
} ACS_Model;

typedef struct {
    uint16_t raw;
    uint16_t mean;
    uint16_t peakToPeak;
    uint16_t rmsCounts;
    int32_t mA;
    int32_t ac_mA;
    int32_t dc_mA;
} ACS_Sample;

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint32_t channel;
    uint16_t mvPerAmp;
    uint16_t dividerNum;
    uint16_t dividerDen;
    uint16_t scaleNum;
    uint16_t scaleDen;
    uint16_t zeroMs;
    uint16_t rmsMs;
    uint16_t zeroRaw;
    uint16_t idleRms;
    uint32_t idleSquare;
    uint8_t ready;
    uint8_t zeroReady;
    void (*onIdle)(void);
    ACS_Status status;
    ACS_Sample last;
} ACS;

/** Start ADC1 once. Begin() calls this. */
ACS_Status ACS_AdcBegin(void);
void ACS_AdcAnalog(GPIO_TypeDef *port, uint16_t pin);
uint16_t ACS_AdcRead(uint32_t channel);
void ACS_AdcStop(void);
void ACS_AdcUpdateVdda(void);
uint16_t ACS_AdcVddaMv(void);
uint16_t ACS_AdcVrefRaw(void);

/** ADC1 channel of PA0..PA7, PB0..PB1, PC0..PC5. 0xFFFFFFFF if the pin has none. */
uint32_t ACS_ChannelOf(GPIO_TypeDef *port, uint16_t pin);

void ACS_Init(ACS *self);

/**
 * Start one sensor. Defaults: ACS712-30A, 66 mV/A, no divider, scale 1/1.
 * Change model, divider or scale after Begin and before Zero.
 */
ACS_Status ACS_Begin(ACS *self, GPIO_TypeDef *port, uint16_t pin);

void ACS_SetModel(ACS *self, ACS_Model model);
void ACS_SetMvPerAmp(ACS *self, uint16_t mvPerAmp);
void ACS_SetDivider(ACS *self, uint16_t num, uint16_t den);
/** ammeter and reading use the same unit. */
void ACS_SetScale(ACS *self, uint16_t ammeter, uint16_t reading);
void ACS_SetIdle(ACS *self, void (*onIdle)(void));
void ACS_SetWindows(ACS *self, uint16_t zeroMs, uint16_t rmsMs);

ACS_Status ACS_Zero(ACS *self);
ACS_Status ACS_Read(ACS *self, ACS_Sample *out);

int32_t ACS_mA(ACS *self);
float ACS_Amps(ACS *self);

uint16_t ACS_Raw(ACS *self);
uint16_t ACS_ZeroRaw(const ACS *self);
uint16_t ACS_VddaMv(const ACS *self);
uint8_t ACS_Ready(const ACS *self);
ACS_Status ACS_LastStatus(const ACS *self);
const ACS_Sample *ACS_Last(const ACS *self);

#ifdef __cplusplus
}
#endif

#endif /* ACS_H */
