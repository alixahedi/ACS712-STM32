/**
 * @file    ACS.c
 * @brief   ACS712-STM32: ADC1, zero calibration, true RMS in milliamps.
 */
#include "ACS.h"

#include <stddef.h>

#define ACS_ADC_MAX       4095U
#define ACS_VREFINT_MV    1200U

static ADC_HandleTypeDef s_hadc;
static uint8_t s_adc_ready;
static uint8_t s_adc_running;
static uint32_t s_adc_sel = 0xFFFFFFFFUL;
static uint16_t s_vdda_mv = 3300U;
static uint16_t s_vref_raw;

static uint32_t isqrt_u32(uint32_t x)
{
    uint32_t rms = 0U;
    uint32_t bit;
    uint32_t rem = x;

    for (bit = 1UL << 30; bit != 0U; bit >>= 2) {
        uint32_t trial = rms + bit;
        if (trial <= rem) {
            rem -= trial;
            rms = (rms >> 1) + bit;
        } else {
            rms >>= 1;
        }
    }
    return rms;
}

static uint32_t isqrt_u64(uint64_t x)
{
    uint64_t res = 0ULL;
    uint64_t bit = 1ULL << 62;

    while (bit > x) {
        bit >>= 2;
    }
    while (bit != 0ULL) {
        if (x >= (res + bit)) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)res;
}

static void sample_clear(ACS_Sample *out)
{
    out->raw = 0U;
    out->mean = 0U;
    out->peakToPeak = 0U;
    out->rmsCounts = 0U;
    out->mA = 0;
    out->ac_mA = 0;
    out->dc_mA = 0;
}

static void adc_stop(void)
{
    if (s_adc_running != 0U) {
        (void)HAL_ADC_Stop(&s_hadc);
        s_adc_running = 0U;
    }
}

static uint16_t adc_once(void)
{
    if (s_adc_running == 0U) {
        if (HAL_ADC_Start(&s_hadc) != HAL_OK) {
            return 0xFFFFU;
        }
        s_adc_running = 1U;
    }
    if (HAL_ADC_PollForConversion(&s_hadc, 10U) != HAL_OK) {
        adc_stop();
        return 0xFFFFU;
    }
    return (uint16_t)HAL_ADC_GetValue(&s_hadc);
}

static uint8_t adc_select(uint32_t channel)
{
    ADC_ChannelConfTypeDef ch = {0};

    if (s_adc_sel == channel) {
        return 1U;
    }

    adc_stop();
    ch.Channel = channel;
    ch.Rank = ADC_REGULAR_RANK_1;
    ch.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
    if (HAL_ADC_ConfigChannel(&s_hadc, &ch) != HAL_OK) {
        s_adc_sel = 0xFFFFFFFFUL;
        return 0U;
    }
    s_adc_sel = channel;
    (void)adc_once();
    return 1U;
}

static void gpio_clock(GPIO_TypeDef *port)
{
    if (port == GPIOA) {
        __HAL_RCC_GPIOA_CLK_ENABLE();
    } else if (port == GPIOB) {
        __HAL_RCC_GPIOB_CLK_ENABLE();
    } else if (port == GPIOC) {
        __HAL_RCC_GPIOC_CLK_ENABLE();
#ifdef GPIOD
    } else if (port == GPIOD) {
        __HAL_RCC_GPIOD_CLK_ENABLE();
#endif
    }
}

static int pin_index(uint16_t pin)
{
    uint8_t i;

    for (i = 0U; i < 16U; i++) {
        if (pin == (uint16_t)(1U << i)) {
            return (int)i;
        }
    }
    return -1;
}

uint32_t ACS_ChannelOf(GPIO_TypeDef *port, uint16_t pin)
{
    int idx = pin_index(pin);

    if (idx < 0) {
        return 0xFFFFFFFFUL;
    }
    if ((port == GPIOA) && (idx <= 7)) {
        return (uint32_t)idx;
    }
    if ((port == GPIOB) && (idx <= 1)) {
        return (uint32_t)(8 + idx);
    }
    if ((port == GPIOC) && (idx <= 5)) {
        return (uint32_t)(10 + idx);
    }
    return 0xFFFFFFFFUL;
}

void ACS_AdcAnalog(GPIO_TypeDef *port, uint16_t pin)
{
    GPIO_InitTypeDef cfg = {0};

    if ((port == 0) || (pin == 0U)) {
        return;
    }
    gpio_clock(port);
    cfg.Pin = pin;
    cfg.Mode = GPIO_MODE_ANALOG;
    cfg.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(port, &cfg);
}

ACS_Status ACS_AdcBegin(void)
{
    if (s_adc_ready != 0U) {
        return ACS_OK;
    }

    s_vdda_mv = 3300U;
    s_vref_raw = 0U;
    s_adc_running = 0U;
    s_adc_sel = 0xFFFFFFFFUL;

#if defined(STM32F1) || defined(STM32F103xE) || defined(STM32F103xB) || \
    defined(STM32F103xC) || defined(STM32F103x8)
    {
        RCC_PeriphCLKInitTypeDef per = {0};

        __HAL_RCC_ADC1_CLK_ENABLE();
        per.PeriphClockSelection = RCC_PERIPHCLK_ADC;
        per.AdcClockSelection = RCC_ADCPCLK2_DIV6;
        (void)HAL_RCCEx_PeriphCLKConfig(&per);
    }
#else
    __HAL_RCC_ADC1_CLK_ENABLE();
#endif

    s_hadc.Instance = ADC1;
    s_hadc.Init.ScanConvMode = ADC_SCAN_DISABLE;
    s_hadc.Init.ContinuousConvMode = ENABLE;
    s_hadc.Init.DiscontinuousConvMode = DISABLE;
    s_hadc.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    s_hadc.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    s_hadc.Init.NbrOfConversion = 1;
    if (HAL_ADC_Init(&s_hadc) != HAL_OK) {
        s_adc_ready = 0U;
        return ACS_ERR_ADC;
    }

#if defined(STM32F1) || defined(STM32F103xE) || defined(STM32F103xB) || \
    defined(STM32F103xC)
    if (HAL_ADCEx_Calibration_Start(&s_hadc) != HAL_OK) {
        s_adc_ready = 0U;
        return ACS_ERR_ADC;
    }
#endif

    s_adc_running = 0U;
    s_adc_sel = 0xFFFFFFFFUL;
    s_adc_ready = 1U;
    ACS_AdcUpdateVdda();
    return ACS_OK;
}

uint16_t ACS_AdcRead(uint32_t channel)
{
    uint16_t value;
    uint8_t tries;

    if ((s_adc_ready == 0U) || (adc_select(channel) == 0U)) {
        return 0U;
    }
    for (tries = 0U; tries < 3U; tries++) {
        value = adc_once();
        if (value != 0xFFFFU) {
            return value;
        }
    }
    return 0U;
}

void ACS_AdcStop(void)
{
    adc_stop();
}

void ACS_AdcUpdateVdda(void)
{
    uint32_t sum = 0U;
    uint32_t i;
    uint16_t raw;

    if (s_adc_ready == 0U) {
        return;
    }

#if defined(ADC_CHANNEL_VREFINT)
    SET_BIT(ADC1->CR2, ADC_CR2_TSVREFE);
    HAL_Delay(1);
    adc_stop();
    s_adc_sel = 0xFFFFFFFFUL;
    for (i = 0U; i < 8U; i++) {
        sum += ACS_AdcRead(ADC_CHANNEL_VREFINT);
    }
    adc_stop();
    s_adc_sel = 0xFFFFFFFFUL;

    raw = (uint16_t)(sum / 8U);
    s_vref_raw = raw;
    if (raw >= 1000U) {
        s_vdda_mv = (uint16_t)(((uint32_t)ACS_VREFINT_MV * ACS_ADC_MAX) /
                               (uint32_t)raw);
    } else {
        s_vdda_mv = 3300U;
    }
#else
    (void)sum;
    (void)i;
    (void)raw;
#endif
}

uint16_t ACS_AdcVddaMv(void)
{
    return (s_vdda_mv < 1000U) ? 3300U : s_vdda_mv;
}

uint16_t ACS_AdcVrefRaw(void)
{
    return s_vref_raw;
}

static int32_t sens_uV(const ACS *self)
{
    int32_t sens;
    uint16_t den = (self->dividerDen == 0U) ? 1U : self->dividerDen;
    uint16_t num = (self->scaleNum == 0U) ? 1U : self->scaleNum;
    uint16_t reading = (self->scaleDen == 0U) ? 1U : self->scaleDen;

    sens = (int32_t)self->mvPerAmp * 1000 *
           (int32_t)self->dividerNum / (int32_t)den;
    sens = (sens * (int32_t)reading) / (int32_t)num;
    return sens;
}

static int32_t counts_to_mA(const ACS *self, uint32_t rms)
{
    int32_t sens;
    uint64_t uV;

    if (rms == 0U) {
        return 0;
    }
    sens = sens_uV(self);
    if (sens <= 0) {
        return 0;
    }
    uV = ((uint64_t)rms * (uint64_t)ACS_AdcVddaMv() * 1000ULL) /
         (uint64_t)ACS_ADC_MAX;
    return (int32_t)(((uV * 1000ULL) + ((uint64_t)sens / 2ULL)) /
                     (uint64_t)sens);
}

static int32_t meansq_to_mA(const ACS *self, uint64_t meanSq)
{
    int32_t sens;
    uint32_t rms_q8;
    uint64_t uV;

    if (meanSq == 0ULL) {
        return 0;
    }
    sens = sens_uV(self);
    if (sens <= 0) {
        return 0;
    }
    rms_q8 = isqrt_u64(meanSq << 16);
    uV = ((uint64_t)rms_q8 * (uint64_t)ACS_AdcVddaMv() * 1000ULL) /
         ((uint64_t)ACS_ADC_MAX * 256ULL);
    return (int32_t)(((uV * 1000ULL) + ((uint64_t)sens / 2ULL)) /
                     (uint64_t)sens);
}

static uint64_t signal_sq(const ACS *self, uint64_t meanSq)
{
    if (meanSq <= (uint64_t)self->idleSquare) {
        return 0ULL;
    }
    return meanSq - (uint64_t)self->idleSquare;
}

static void idle_hook(ACS *self, uint32_t n)
{
    if ((self->onIdle != 0) && ((n & 31U) == 0U)) {
        self->onIdle();
    }
}

static void capture(ACS *self, uint32_t windowMs, uint8_t aroundZero, ACS_Sample *out)
{
    uint32_t t0;
    uint32_t n = 0U;
    uint64_t sum = 0ULL;
    uint64_t sumSq = 0ULL;
    uint16_t vmin = 0xFFFFU;
    uint16_t vmax = 0U;
    uint16_t last = 0U;
    int32_t mean;
    uint32_t rms;

    t0 = HAL_GetTick();
    while ((HAL_GetTick() - t0) < windowMs) {
        uint16_t raw = ACS_AdcRead(self->channel);
        int32_t d = (aroundZero != 0U) ? ((int32_t)raw - (int32_t)self->zeroRaw) : 0;

        last = raw;
        sum += (uint64_t)raw;
        if (raw < vmin) {
            vmin = raw;
        }
        if (raw > vmax) {
            vmax = raw;
        }
        if (aroundZero != 0U) {
            sumSq += (uint64_t)((int64_t)d * (int64_t)d);
        }
        n++;
        idle_hook(self, n);
    }

    if (n == 0U) {
        sample_clear(out);
        return;
    }

    mean = (int32_t)(sum / (uint64_t)n);

    if (aroundZero == 0U) {
        sumSq = 0ULL;
        n = 0U;
        vmin = 0xFFFFU;
        vmax = 0U;
        t0 = HAL_GetTick();
        while ((HAL_GetTick() - t0) < windowMs) {
            uint16_t raw = ACS_AdcRead(self->channel);
            int32_t d = (int32_t)raw - mean;

            last = raw;
            if (raw < vmin) {
                vmin = raw;
            }
            if (raw > vmax) {
                vmax = raw;
            }
            sumSq += (uint64_t)((int64_t)d * (int64_t)d);
            n++;
            idle_hook(self, n);
        }
        if (n == 0U) {
            n = 1U;
        }
    }

    {
        uint64_t meanSq = sumSq / (uint64_t)n;

        rms = isqrt_u32((uint32_t)meanSq);
        if (aroundZero != 0U) {
            int32_t dc = mean - (int32_t)self->zeroRaw;
            uint32_t dcAbs = (uint32_t)((dc >= 0) ? dc : -dc);
            uint32_t dc2 = dcAbs * dcAbs;
            uint64_t acSq = (meanSq > (uint64_t)dc2) ? (meanSq - (uint64_t)dc2) : 0ULL;

            out->dc_mA = counts_to_mA(self, dcAbs);
            if (dc < 0) {
                out->dc_mA = -out->dc_mA;
            }
            out->ac_mA = meansq_to_mA(self, signal_sq(self, acSq));
            out->mA = meansq_to_mA(self, signal_sq(self, meanSq));
        } else {
            self->idleSquare = (meanSq > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)meanSq;
            out->dc_mA = 0;
            out->ac_mA = 0;
            out->mA = counts_to_mA(self, rms);
        }
    }

    out->raw = last;
    out->mean = (uint16_t)mean;
    out->peakToPeak = (vmax >= vmin) ? (uint16_t)(vmax - vmin) : 0U;
    out->rmsCounts = (uint16_t)rms;
}

void ACS_Init(ACS *self)
{
    if (self == 0) {
        return;
    }
    self->port = 0;
    self->pin = 0U;
    self->channel = 0U;
    self->mvPerAmp = ACS_MV_30A;
    self->dividerNum = 1U;
    self->dividerDen = 1U;
    self->scaleNum = 1U;
    self->scaleDen = 1U;
    self->zeroMs = 300U;
    self->rmsMs = 200U;
    self->zeroRaw = 0U;
    self->idleRms = 0U;
    self->idleSquare = 0U;
    self->ready = 0U;
    self->zeroReady = 0U;
    self->onIdle = 0;
    self->status = ACS_ERR_NOT_READY;
    sample_clear(&self->last);
}

ACS_Status ACS_Begin(ACS *self, GPIO_TypeDef *port, uint16_t pin)
{
    uint32_t channel;

    if ((self == 0) || (port == 0) || (pin == 0U)) {
        return ACS_ERR_PARAM;
    }

    ACS_Init(self);
    channel = ACS_ChannelOf(port, pin);
    if (channel == 0xFFFFFFFFUL) {
        self->status = ACS_ERR_PIN;
        return self->status;
    }
    if (ACS_AdcBegin() != ACS_OK) {
        self->status = ACS_ERR_ADC;
        return self->status;
    }

    ACS_AdcAnalog(port, pin);
    self->port = port;
    self->pin = pin;
    self->channel = channel;
    self->ready = 1U;
    self->status = ACS_OK;
    return ACS_OK;
}

void ACS_SetModel(ACS *self, ACS_Model model)
{
    if (self == 0) {
        return;
    }
    if (model == ACS_MODEL_5A) {
        self->mvPerAmp = ACS_MV_5A;
    } else if (model == ACS_MODEL_20A) {
        self->mvPerAmp = ACS_MV_20A;
    } else {
        self->mvPerAmp = ACS_MV_30A;
    }
}

void ACS_SetMvPerAmp(ACS *self, uint16_t mvPerAmp)
{
    if ((self != 0) && (mvPerAmp != 0U)) {
        self->mvPerAmp = mvPerAmp;
    }
}

void ACS_SetDivider(ACS *self, uint16_t num, uint16_t den)
{
    if ((self == 0) || (num == 0U) || (den == 0U)) {
        return;
    }
    self->dividerNum = num;
    self->dividerDen = den;
}

void ACS_SetScale(ACS *self, uint16_t ammeter, uint16_t reading)
{
    if ((self == 0) || (ammeter == 0U) || (reading == 0U)) {
        return;
    }
    self->scaleNum = ammeter;
    self->scaleDen = reading;
}

void ACS_SetIdle(ACS *self, void (*onIdle)(void))
{
    if (self != 0) {
        self->onIdle = onIdle;
    }
}

void ACS_SetWindows(ACS *self, uint16_t zeroMs, uint16_t rmsMs)
{
    if (self == 0) {
        return;
    }
    if (zeroMs != 0U) {
        self->zeroMs = zeroMs;
    }
    if (rmsMs != 0U) {
        self->rmsMs = rmsMs;
    }
}

ACS_Status ACS_Zero(ACS *self)
{
    ACS_Sample tmp;
    uint8_t i;

    if ((self == 0) || (self->ready == 0U)) {
        if (self != 0) {
            self->status = ACS_ERR_NOT_READY;
        }
        return ACS_ERR_NOT_READY;
    }

    ACS_AdcUpdateVdda();
    for (i = 0U; i < 20U; i++) {
        (void)ACS_AdcRead(self->channel);
    }
    capture(self, self->zeroMs, 0U, &tmp);
    self->zeroRaw = tmp.mean;
    self->idleRms = tmp.rmsCounts;
    self->zeroReady = 1U;
    self->status = ACS_OK;
    ACS_AdcStop();
    return ACS_OK;
}

ACS_Status ACS_Read(ACS *self, ACS_Sample *out)
{
    if ((self == 0) || (out == 0)) {
        return ACS_ERR_PARAM;
    }
    if (self->ready == 0U) {
        sample_clear(out);
        self->status = ACS_ERR_NOT_READY;
        return self->status;
    }
    if (self->zeroReady == 0U) {
        sample_clear(out);
        self->status = ACS_ERR_NO_ZERO;
        return self->status;
    }

    ACS_AdcUpdateVdda();
    capture(self, self->rmsMs, 1U, out);
    self->last = *out;
    self->status = ACS_OK;
    ACS_AdcStop();
    return ACS_OK;
}

int32_t ACS_mA(ACS *self)
{
    ACS_Sample sample;

    if (ACS_Read(self, &sample) != ACS_OK) {
        return 0;
    }
    return sample.mA;
}

float ACS_Amps(ACS *self)
{
    return (float)ACS_mA(self) / 1000.0f;
}

uint16_t ACS_Raw(ACS *self)
{
    if ((self == 0) || (self->ready == 0U)) {
        return 0U;
    }
    return ACS_AdcRead(self->channel);
}

uint16_t ACS_ZeroRaw(const ACS *self)
{
    return (self == 0) ? 0U : self->zeroRaw;
}

uint16_t ACS_VddaMv(const ACS *self)
{
    (void)self;
    return ACS_AdcVddaMv();
}

uint8_t ACS_Ready(const ACS *self)
{
    return ((self != 0) && (self->ready != 0U)) ? 1U : 0U;
}

ACS_Status ACS_LastStatus(const ACS *self)
{
    return (self == 0) ? ACS_ERR_PARAM : self->status;
}

const ACS_Sample *ACS_Last(const ACS *self)
{
    return (self == 0) ? 0 : &self->last;
}
