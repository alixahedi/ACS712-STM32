# ACS712-STM32

Object-style C library for an **ACS712** Hall current sensor on **STM32**, using the STM32 HAL.

One `ACS` object is one sensor. `ACS_Begin()` starts ADC1, sets the pin to analog, and selects the ADC channel from the pin. Current is true RMS around a calibrated zero, in milliamps.

```c
#include "ACS.h"

ACS sensor;

ACS_Begin(&sensor, GPIOA, GPIO_PIN_1);
ACS_Zero(&sensor);            /* load off */
int32_t mA = ACS_mA(&sensor);
```

## Features

- One object per sensor, shared ADC1
- ACS712-05B / 20A / 30A sensitivity presets
- Custom mV/A for other Hall sensors
- Resistor divider and one-point bench scale
- No-load zero, idle-noise subtraction, true RMS
- AC RMS and signed DC current from the same window
- VDDA measured from the internal VREFINT
- Blocking sample windows that can call an idle hook

## Hardware

| Item | Requirement |
|------|-------------|
| MCU | STM32F1 with STM32 HAL. Built for STM32F103. |
| ADC | ADC1, 12-bit. The library owns ADC1. |
| Sensor | ACS712-05B, ACS712-20A, or ACS712-30A |
| Pin voltage | The STM32 pin must stay inside **0 … 3.3 V** |

A 5 V ACS712 rests near 2.5 V and swings with current. Put a divider in front of the STM32 pin when that swing can leave 0 … 3.3 V, then tell the library the divider ratio.

ADC1 pins:

| Port | Pins | ADC1 channel |
|------|------|--------------|
| GPIOA | PA0 … PA7 | IN0 … IN7 |
| GPIOB | PB0, PB1 | IN8, IN9 |
| GPIOC | PC0 … PC5 | IN10 … IN15 |

## Getting started

### Prerequisites

- STM32F103 (or another STM32F1) project with STM32 HAL
- `HAL_Init()`, the system clock, and the SysTick time base already running
- ACS712 output wired to an ADC1 pin, with the pin voltage inside 0 … 3.3 V

### Installation

1. Clone or download this repository:

   ```bash
   git clone https://github.com/alixahedi/ACS712-STM32.git
   ```

2. Copy `ACS.h` and `ACS.c` into the project.
3. Add the folder that contains `ACS.h` to the include path.
4. Compile `ACS.c` with the rest of the firmware.
5. Include the header:

   ```c
   #include "ACS.h"
   ```

6. Open `examples/Current/main.c` and set the pin to the ADC input on your board.

STM32CubeIDE: add the files to the project, then **Properties → C/C++ Build → Settings → MCU GCC Compiler → Include paths**. Leave the `examples` folder out of the firmware build. The sketch is a usage reference.

## Usage

### Quick start

Call this after `HAL_Init()` and the clock setup. Keep the load off during `ACS_Zero()`.

```c
#include "ACS.h"

ACS sensor;

void current_start(void)
{
    if (ACS_Begin(&sensor, GPIOA, GPIO_PIN_1) != ACS_OK) {
        return;
    }
    ACS_SetModel(&sensor, ACS_MODEL_30A);
    ACS_Zero(&sensor);
}

int32_t current_mA(void)
{
    return ACS_mA(&sensor);
}
```

`ACS_Begin()` defaults to the 30 A sensor: **66 mV/A**, no divider, scale 1/1, zero window 300 ms, RMS window 200 ms.

### 5 A or 20 A sensor

```c
ACS_Begin(&sensor, GPIOA, GPIO_PIN_1);
ACS_SetModel(&sensor, ACS_MODEL_20A);   /* 100 mV/A */
ACS_Zero(&sensor);
```

| Model | `ACS_SetModel` | Sensitivity |
|-------|----------------|-------------|
| ACS712-05B | `ACS_MODEL_5A` | 185 mV/A |
| ACS712-20A | `ACS_MODEL_20A` | 100 mV/A |
| ACS712-30A | `ACS_MODEL_30A` | 66 mV/A |

Set the model, divider, and scale **after** `ACS_Begin()` and **before** `ACS_Zero()`.

### Divider

`ACS_SetDivider(num, den)` is the fraction of the sensor voltage that reaches the pin.

A 10 kΩ / 10 kΩ divider passes half the sensor voltage:

```c
ACS_SetDivider(&sensor, 1, 2);
```

### Bench scale

Measure one known current. Pass the clamp-meter value and the value this library reported, in the same unit.

If the meter reads 3.19 A and the library reads 3.36 A:

```c
ACS_SetScale(&sensor, 319, 336);
```

The library raises pin sensitivity by `reading / ammeter`, so that point comes back to the meter value.

### Other Hall sensors

```c
ACS_SetMvPerAmp(&sensor, 67);   /* mV/A at the sensor output, before the divider */
```

### Full sample

`ACS_Read()` fills one window. `ACS_mA()` is the same measurement and returns only the RMS milliamps.

```c
ACS_Sample sample;

if (ACS_Read(&sensor, &sample) == ACS_OK) {
    int32_t rms_mA = sample.mA;     /* total RMS, idle noise removed */
    int32_t ac_mA  = sample.ac_mA;  /* AC RMS, DC mean removed */
    int32_t dc_mA  = sample.dc_mA;  /* signed DC from the window mean */
}
```

`ACS_mA()` and `ACS_Read()` need a successful `ACS_Zero()` first. Otherwise the status is `ACS_ERR_NO_ZERO`.

### Two sensors

Both objects share ADC1. Read them one after the other.

```c
ACS hall;
ACS ct;

ACS_Begin(&hall, GPIOA, GPIO_PIN_1);
ACS_Begin(&ct, GPIOA, GPIO_PIN_3);
ACS_SetMvPerAmp(&ct, 100);

ACS_Zero(&hall);
ACS_Zero(&ct);

int32_t hall_mA = ACS_mA(&hall);
int32_t ct_mA = ACS_mA(&ct);
```

### Idle hook

A current window blocks for `rmsMs` (200 ms by default). `ACS_SetIdle()` runs a callback every 32 samples, so buttons or a watchdog can still be serviced.

```c
ACS_SetIdle(&sensor, Buttons_Process);
```

### Window length

```c
ACS_SetWindows(&sensor, 300, 200);   /* zero window ms, RMS window ms */
```

`ACS_Zero()` samples two windows: one for the midpoint, one for the idle noise.

## Measurement

1. `ACS_Zero()` stores the no-load midpoint and the idle mean square. The load must be off.
2. `ACS_Read()` samples for `rmsMs` and computes RMS around that midpoint.
3. The idle mean square is subtracted. A quiet sensor reads 0 mA.
4. ADC counts become millivolts with the measured VDDA, then milliamps with the sensitivity at the pin.

VDDA comes from VREFINT. A typical STM32F103 reading is about 3280 … 3300 mV.

## API

### Lifecycle

```c
ACS_Status ACS_Begin(ACS *self, GPIO_TypeDef *port, uint16_t pin);
ACS_Status ACS_Zero(ACS *self);
ACS_Status ACS_Read(ACS *self, ACS_Sample *out);
int32_t    ACS_mA(ACS *self);
float      ACS_Amps(ACS *self);
```

### Settings

```c
void ACS_SetModel(ACS *self, ACS_Model model);
void ACS_SetMvPerAmp(ACS *self, uint16_t mvPerAmp);
void ACS_SetDivider(ACS *self, uint16_t num, uint16_t den);
void ACS_SetScale(ACS *self, uint16_t ammeter, uint16_t reading);
void ACS_SetIdle(ACS *self, void (*onIdle)(void));
void ACS_SetWindows(ACS *self, uint16_t zeroMs, uint16_t rmsMs);
```

### Status

```c
uint16_t          ACS_Raw(ACS *self);
uint16_t          ACS_ZeroRaw(const ACS *self);
uint16_t          ACS_VddaMv(const ACS *self);
uint8_t           ACS_Ready(const ACS *self);
ACS_Status        ACS_LastStatus(const ACS *self);
const ACS_Sample *ACS_Last(const ACS *self);
```

| Status | Meaning |
|--------|---------|
| `ACS_OK` | Done |
| `ACS_ERR_PARAM` | Null pointer, or a zero pin |
| `ACS_ERR_PIN` | That pin has no ADC1 channel |
| `ACS_ERR_ADC` | ADC1 init or calibration failed |
| `ACS_ERR_NOT_READY` | `ACS_Begin()` has not succeeded |
| `ACS_ERR_NO_ZERO` | `ACS_Read()` before `ACS_Zero()` |

### Sample fields

| Field | Meaning |
|-------|---------|
| `raw` | Last ADC code in the window |
| `mean` | Mean ADC code |
| `peakToPeak` | Max minus min, in ADC codes |
| `rmsCounts` | RMS around the calibrated zero, in ADC codes |
| `mA` | Total RMS current after idle-noise subtraction |
| `ac_mA` | AC RMS current, DC mean removed |
| `dc_mA` | Signed DC current from the window mean |

### Shared ADC

`ACS_Begin()` calls these. Use them when another analog pin must share the same ADC1, for example a voltage sensor on PA0.

```c
ACS_Status ACS_AdcBegin(void);
void       ACS_AdcAnalog(GPIO_TypeDef *port, uint16_t pin);
uint16_t   ACS_AdcRead(uint32_t channel);
void       ACS_AdcStop(void);
void       ACS_AdcUpdateVdda(void);
uint16_t   ACS_AdcVddaMv(void);
uint16_t   ACS_AdcVrefRaw(void);
uint32_t   ACS_ChannelOf(GPIO_TypeDef *port, uint16_t pin);
```

## Example

`examples/Current/main.c` starts one sensor on PA1, zeros it with the load off, and reads milliamps.

```c
#include "ACS.h"

static ACS sensor;

void example_acs_start(void)
{
    if (ACS_Begin(&sensor, GPIOA, GPIO_PIN_1) != ACS_OK) {
        return;
    }
    ACS_SetModel(&sensor, ACS_MODEL_30A);
    (void)ACS_Zero(&sensor);
}

int32_t example_acs_read_mA(void)
{
    return ACS_mA(&sensor);
}
```

Call `example_acs_start()` after `HAL_Init()` and the clock setup, then call `example_acs_read_mA()` in the loop.

## Notes

- Keep the load off while `ACS_Zero()` runs.
- Call the setters after `ACS_Begin()`. `ACS_Begin()` restores the defaults.
- The library configures ADC1 itself. Do not start a second ADC1 handle in the same firmware.
- `ACS_mA()`, `ACS_Read()`, and `ACS_Zero()` block for the window length.
- Mains wiring stays on the high-voltage side of the sensor. The STM32 pin sees only the conditioned analog voltage.

## Project layout

```
ACS712-STM32/
├── ACS.h
├── ACS.c
├── LICENSE
├── README.md
└── examples/
    └── Current/
        └── main.c
```

## License

MIT License. See [LICENSE](LICENSE).

## Contact

For questions or suggestions, feel free to reach out via email:  
Alixahedi@gmail.com
# ACS712-STM32
