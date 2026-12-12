/*
 * zs304z_probe.h
 *
 * ZS-304Z raw probe configuration, calibration, sweep and debug mode.
 */
#ifndef _ZS304Z_PROBE_H_
#define _ZS304Z_PROBE_H_

#include "tl_common.h"

#define PROBE_RESET_ATTRID		0x0138
#define DEBUG_MODE_ATTRID		0x0125
#define DEBUG_MODE_PERIOD_MS	500
#define DEBUG_MODE_SEC			600

#define PROBE_SWEEP_ATTRID		0x0130
#define PROBE_SWEEP_RESULT_ATTRID	0xF010
#define PROBE_SWEEP_N			7
#define PROBE_SWEEP_GAP_MS		1000

#define PROBE_INTERVAL_ATTRID	0x0126
#define PROBE_SETTLE_ATTRID		0x0127
#define PROBE_REPORT_CHANGE_ATTRID	0x0128
#define PROBE_SAMPLES_ATTRID	0x0129
#define PROBE_HEARTBEAT_ATTRID	0x012A
#define PROBE_PWM_KHZ_ATTRID	0x012B
#define PROBE_PWM_DUTY_ATTRID	0x012C
#define PROBE_CAL_DRY_ATTRID	0x012D
#define PROBE_CAL_WET_ATTRID	0x012E
#define PROBE_CAL_CAPTURE_ATTRID	0x012F
#define PROBE_CAL_DRY_MV_ATTRID		0x0131
#define PROBE_CAL_WET_MV_ATTRID		0x0132
#define PROBE_COMP_SLOPE_DRY_ATTRID	0x0133
#define PROBE_COMP_SLOPE_WET_ATTRID	0x0134

#define PROBE_INTERVAL_MIN_S	10
#define PROBE_SETTLE_MAX_MS		1000
#define PROBE_SAMPLES_MAX		16
#define PROBE_HEARTBEAT_N_MAX	100
#define PROBE_PWM_KHZ_MIN		10
#define PROBE_PWM_KHZ_MAX		2000

extern u8 g_debug_on;
extern u8 g_probe_cal_capture;
extern u8 g_probe_sweep_cmd;
extern u8 g_probe_reset_cmd;
extern u16 g_probe_sweep[PROBE_SWEEP_N];

void debug_mode_update(void);
void probe_reset_written(void);
void probe_apply_reporting(void);
void probe_cfg_written(u16 attrID);
u16 probe_percent(u16 raw);
int read_rh_sensor_now(void);
u16 probe_measure_raw(u32 settle_ms);

#endif /* _ZS304Z_PROBE_H_ */
