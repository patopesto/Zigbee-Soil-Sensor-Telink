/*
 * board_zs304z.h
 * Arteco ZS-304Z, PCB ZSSF21 V1.0, TLSR8251F512ET32
 */
#ifndef _BOARD_ZS304Z_H_
#define _BOARD_ZS304Z_H_

#include "version_cfg.h"

#if (BOARD == BOARD_ZS304Z)

#define DEV_SERVICES (SERVICE_ZIGBEE | SERVICE_OTA | SERVICE_THS | SERVICE_PLM | SERVICE_ILLUMI | SERVICE_LED)

/* Only the measurement cluster: level sensing would add an unused 0x0401. */
#define USE_ILLUMINANCE_LEVEL_SENSING	0

/*TLSR8251
 GPIO_PA7 - SWS
 GPIO_PB4 - RH_IN (ADC)
 GPIO_PB5 - LIGHT (ADC, not fitted)
 GPIO_PB6 - KEY, active low
 GPIO_PC0 - I2C_SDA
 GPIO_PC1 - I2C_SCK
 GPIO_PC2 - stock debug UART TX
 GPIO_PC4 - PWM2 probe excitation
 GPIO_PC5 - VBAT
 GPIO_PD2 - LED, active high
 GPIO_PD3 - probe/light power, active high
*/

#define BLE_MODEL_STR		"ZS-304Z-Raw"
#define BLE_MAN_STR			"Fortify"

#define ZCL_BASIC_MFG_NAME     {7,'F','o','r','t','i','f','y'} // Fortify
#define ZCL_BASIC_MODEL_ID     {11,'Z','S','-','3','0','4','Z','-','R','a','w'} // ZS-304Z-Raw

/* Features */
#define USE_RAW_ADC			1
#define USE_TPC				1
#define USE_PROBE_CAL		1
#define USE_PROBE_SWEEP		1
#define USE_PROBE_PWR		1

// Battery & RF Power
#define USE_BATTERY 	BATTERY_2AAA

// DISPLAY
#define	USE_DISPLAY			0

// BUTTON
#define BUTTON1             GPIO_PB6
#define BUTTON1_ON			0
#define PB6_FUNC			AS_GPIO
#define PB6_OUTPUT_ENABLE	0
#define PB6_INPUT_ENABLE	1
#define	PULL_WAKEUP_SRC_PB6	PM_PIN_PULLUP_10K

// I2C Sensor
#define I2C_GROUP 			I2C_GPIO_GROUP_C0C1
#define	USE_I2C_DRV			I2C_DRV_HARD
#define	I2C_CLOCK			400000 // 400 kHz

// Sensor T&H
#define USE_SENSOR_CHT8305		0
#define USE_SENSOR_CHT8215		1
#define USE_SENSOR_AHT20_30		1
#define USE_SENSOR_SHT4X		1
#define USE_SENSOR_SHTC3		1
#define USE_SENSOR_SHT30		1

// LED
#define LED_ON				1
#define LED_OFF				0
#define GPIO_LED			GPIO_PD2
#define PD2_FUNC			AS_GPIO
#define PD2_OUTPUT_ENABLE	1
#define PD2_INPUT_ENABLE	1
#define PD2_DATA_OUT		LED_OFF

// VBAT
#define SHL_ADC_VBAT		C5P
#define GPIO_VBAT			GPIO_PC5
#define PC5_INPUT_ENABLE	0
#define PC5_DATA_OUT		1
#define PC5_OUTPUT_ENABLE	1
#define PC5_FUNC			AS_GPIO

// Probe excitation
#define PWM_PIN				GPIO_PC4
#define AS_PWMx				AS_PWM2
#define PWM_ID				PWM2_ID
// Probe sense
#define GPIO_RHI			GPIO_PB4
#define CHNL_RHI			5 // B4P

/* Probe/light front-end supply; stock firmware powers it only while measuring. */
#define GPIO_PROBE_PWR		GPIO_PD3
#define PROBE_PWR_ON		1
#define PD3_FUNC			AS_GPIO
#define PD3_OUTPUT_ENABLE	1
#define PD3_INPUT_ENABLE	0
#define PD3_DATA_OUT		0

/* Light sensor, powered by the same PD3 front-end. Optional part, fitted on
 * some units; absent units read 0 mV. */
#define USE_LIGHT_SENSOR	1
#define GPIO_LIGHT			GPIO_PB5
#define CHNL_LIGHT			6 // B5P
#define LIGHT_SETTLE_US		300000 // cold start: stock's 10 ms follows ~300 ms of PD3 power
#define LIGHT_CHANNEL_SETTLE_US	10000 // channel switch while PD3 is already on
#define LIGHT_ZERO_MV_DEF	19
#define LIGHT_SPAN_MV_DEF	1700
#define LIGHT_SPAN_LUX_DEF	10000
#define LIGHT_MIN_SPAN_MV	10
#define LIGHT_ADC_MAX_MV	4095

/* Stock Arteco acquisition: 100 kHz, 50 % PWM (24 MHz PWM clock), 300 ms settle.
 * Probe interval and settle time are runtime config (attrs 0x0126/0x0127). */
#ifndef PWM_CYCLE
#define PWM_CYCLE			240
#endif
#ifndef PWM_PULSE
#define PWM_PULSE			120
#endif
#ifndef PROBE_PWM_KHZ_DEF
#define PROBE_PWM_KHZ_DEF	100
#endif
#ifndef PROBE_PWM_DUTY_DEF
#define PROBE_PWM_DUTY_DEF	50
#endif
#ifndef PROBE_HEARTBEAT_N_DEF
#define PROBE_HEARTBEAT_N_DEF	6
#endif
/* Stock firmware (disassembly): dry = 900/995*V - 248, wet = 800/995*V - 347 (mV). */
#ifndef PROBE_COMP_SLOPE_DRY_DEF
#define PROBE_COMP_SLOPE_DRY_DEF	905
#endif
#ifndef PROBE_COMP_SLOPE_WET_DEF
#define PROBE_COMP_SLOPE_WET_DEF	804
#endif
#ifndef PROBE_INTERVAL_DEF_S
#define PROBE_INTERVAL_DEF_S	600
#endif
#ifndef PROBE_SETTLE_DEF_MS
#define PROBE_SETTLE_DEF_MS		300
#endif
#ifndef PROBE_SAMPLES_DEF
#define PROBE_SAMPLES_DEF		4
#endif
#ifndef PROBE_REPORT_CHANGE_DEF
#define PROBE_REPORT_CHANGE_DEF	40
#endif

#if defined(ZS304Z_HW_TEST)
/* Bench test image: no Zigbee, printf on the SWS pad (1 Mbaud). */
#define GPIO_PRINTF_MODE 1
#endif

#if ZBHCI_UART
#error "UART pin assignments have not been validated for ZS-304Z"
#endif

#if UART_PRINTF_MODE
#define DEBUG_INFO_TX_PIN	    GPIO_SWS
#endif

#endif // BOARD == BOARD_ZS304Z
#endif /* _BOARD_ZS304Z_H_ */
