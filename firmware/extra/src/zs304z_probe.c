/*
 * zs304z_probe.c
 *
 * ZS-304Z raw probe configuration, calibration, sweep and debug mode.
 */
#include "tl_common.h"
#include "zcl_include.h"
#include "zcl_relative_humidity.h"
#include "zcl_thermostat_ui_cfg.h"
#include "battery.h"
#include "sensor_rh.h"
#include "app_main.h"
#include "fortify_link.h"
#include "zs304z_probe.h"
#if USE_LIGHT_SENSOR
#include "zs304z_light.h"
#endif

#if USE_PROBE_CAL
#if (DEV_SERVICES & SERVICE_PLM)
u8 g_probe_reset_cmd = 0;			// attribute 0x0138 (command: 1 = reset probe settings)

static int probe_reset_cb(void *arg) {
	(void) arg;
	zcl_thermostatUICfgAttr_t *c = &g_zcl_thermostatUICfgAttrs;
	const zcl_thermostatUICfgAttr_t *d = &g_zcl_thermostatUICfgDefault;
	c->probe_interval_s = d->probe_interval_s;
	c->probe_settle_ms = d->probe_settle_ms;
	c->probe_report_change = d->probe_report_change;
	c->probe_samples = d->probe_samples;
	c->probe_heartbeat_n = d->probe_heartbeat_n;
	c->probe_pwm_khz = d->probe_pwm_khz;
	c->probe_pwm_duty = d->probe_pwm_duty;
	c->probe_comp_slope_dry = d->probe_comp_slope_dry;
	c->probe_comp_slope_wet = d->probe_comp_slope_wet;
	g_probe_reset_cmd = 0;		// switch feedback
	zcl_thermostatConfig_save(0);
	probe_apply_reporting();
	g_zcl_MoistureAttrs.measuredValue = probe_percent(g_zcl_MoistureAttrs.raw_adc);
	app_report_config();
	sws_printf("probe settings reset to defaults\n");
	return -1;
}

/* Write to PROBE_RESET_ATTRID; deferred so the write response precedes the reports. */
void probe_reset_written(void) {
	if(g_probe_reset_cmd)
		TL_ZB_TIMER_SCHEDULE(probe_reset_cb, NULL, 250);
}

/* Reporting of the soil values on EP2 from config: threshold (0x0128) for raw
 * 0xF000/0xF001; heartbeat = N (0x012A) x probe interval (0x0126) for those
 * and the moisture % (0x0000), capped below 0xFFFF ("no reporting"). */
void probe_apply_reporting(void) {
	u16 change = g_zcl_thermostatUICfgAttrs.probe_report_change;
	u32 n = g_zcl_thermostatUICfgAttrs.probe_heartbeat_n;
	u32 iv = g_zcl_thermostatUICfgAttrs.probe_interval_s;
	if(n < 1 || n > PROBE_HEARTBEAT_N_MAX)
		n = PROBE_HEARTBEAT_N_DEF;
	if(iv < PROBE_INTERVAL_MIN_S)
		iv = PROBE_INTERVAL_DEF_S;
	u32 hb = n * iv;
	u16 heartbeat = hb > 0xFFFE ? 0xFFFE : (u16)hb;
	static const u16 attrs[] = {0xF000, 0xF001, ZCL_RELATIVE_HUMIDITY_ATTRID_MEASUREDVALUE};
	for(int i = 0; i < 3; i++) {
		reportCfgInfo_t *pEntry = zcl_reportCfgInfoEntryFind(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY, attrs[i]);
		if(!pEntry)
			continue;
		if(attrs[i] != ZCL_RELATIVE_HUMIDITY_ATTRID_MEASUREDVALUE) {
			pEntry->reportableChange[0] = change & 0xff;
			pEntry->reportableChange[1] = change >> 8;
		}
		pEntry->maxInterval = heartbeat;
		if(pEntry->maxIntCnt > heartbeat)
			pEntry->maxIntCnt = heartbeat;
	}
}

u8 g_probe_cal_capture = 0;	// attribute 0x012F (command: 1 = dry, 2 = wet)

/* Store the current probe reading as the dry or wet calibration point. Runs from
 * a timer after the write, so the write response precedes the "off" report. */
static int probe_cal_capture_cb(void *arg) {
	(void) arg;
	u8 which = g_probe_cal_capture;
	g_probe_cal_capture = 0;
	if(which != 1 && which != 2)
		return -1;
	read_rh_sensor_now();	// fresh reading with the current probe settings
	u16 raw = g_zcl_MoistureAttrs.raw_adc;
	u16 vbat = measured_battery.average_mv;	// for battery compensation of this point
	if(which == 1) {
		g_zcl_thermostatUICfgAttrs.probe_cal_dry = raw;
		g_zcl_thermostatUICfgAttrs.probe_cal_dry_mv = vbat;
	} else {
		g_zcl_thermostatUICfgAttrs.probe_cal_wet = raw;
		g_zcl_thermostatUICfgAttrs.probe_cal_wet_mv = vbat;
	}
	g_zcl_MoistureAttrs.measuredValue = probe_percent(raw);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			which == 1 ? PROBE_CAL_DRY_ATTRID : PROBE_CAL_WET_ATTRID);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			which == 1 ? PROBE_CAL_DRY_MV_ATTRID : PROBE_CAL_WET_MV_ATTRID);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY, 0xF000);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY, ZCL_RELATIVE_HUMIDITY_ATTRID_MEASUREDVALUE);
	zcl_thermostatConfig_save(0);	// the write handler saved before this ran
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			PROBE_CAL_CAPTURE_ATTRID);	// switch feedback: back to off
	sws_printf("probe cal %s = %d\n", which == 1 ? "dry" : "wet", raw);
	return -1;
}

/* Probe sweep: one reading per settle time, each from cold, reported as it is taken. */
static const u16 probe_sweep_ms[PROBE_SWEEP_N] = {1, 5, 20, 50, 100, 300, 1000};
u16 g_probe_sweep[PROBE_SWEEP_N];	// EP2 attrs 0xF010.. raw ADC (x4); 0 = not measured yet
u8 g_probe_sweep_cmd = 0;			// attribute 0x0130 (command: 1 = run)
static u8 sweep_step;
static ev_timer_event_t *sweepTimerEvt = NULL;

static int probe_sweep_cb(void *arg) {
	(void) arg;
	g_probe_sweep[sweep_step] = probe_measure_raw(probe_sweep_ms[sweep_step]); // ends with PD3 off
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY,
			PROBE_SWEEP_RESULT_ATTRID + sweep_step);
	sws_printf("sweep %d ms: %d\n", probe_sweep_ms[sweep_step], g_probe_sweep[sweep_step]);
	if(++sweep_step < PROBE_SWEEP_N)
		return 0;			// next point after another cold gap
	sweepTimerEvt = NULL;
	g_probe_sweep_cmd = 0;	// switch feedback: back to off when done
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG, PROBE_SWEEP_ATTRID);
	return -1;
}

/* Command stays 1 (switch on) while the sweep runs. */
static void probe_sweep_start(void) {
	if(sweepTimerEvt)
		return;			// already running
	sweep_step = 0;
	sweepTimerEvt = TL_ZB_TIMER_SCHEDULE(probe_sweep_cb, NULL, PROBE_SWEEP_GAP_MS);
}

/* Side effects of a written probe config attribute (NV save happens in the caller). */
void probe_cfg_written(u16 attrID) {
	switch(attrID) {
	case PROBE_SWEEP_ATTRID:
		if(g_probe_sweep_cmd)
			probe_sweep_start();
		break;
	case PROBE_REPORT_CHANGE_ATTRID:
	case PROBE_HEARTBEAT_ATTRID:
	case PROBE_INTERVAL_ATTRID:		// heartbeat scales with the probe interval
		probe_apply_reporting();
		break;
	case PROBE_CAL_CAPTURE_ATTRID:
		if(g_probe_cal_capture)
			TL_ZB_TIMER_SCHEDULE(probe_cal_capture_cb, NULL, 250);
		break;
	case PROBE_RESET_ATTRID:
		probe_reset_written();
		break;
	case PROBE_CAL_DRY_ATTRID:
	case PROBE_CAL_WET_ATTRID:
	case PROBE_CAL_DRY_MV_ATTRID:
	case PROBE_CAL_WET_MV_ATTRID:
	case PROBE_COMP_SLOPE_DRY_ATTRID:
	case PROBE_COMP_SLOPE_WET_ATTRID:
		g_zcl_MoistureAttrs.measuredValue = probe_percent(g_zcl_MoistureAttrs.raw_adc);
		break;
	}
}

u8 g_debug_on = 0;			// attribute 0x0125
static u16 debug_secs_left;
static u16 debug_period_ms;
static ev_timer_event_t *debugTimerEvt = NULL;
static u8 debug_ticks;

static int debug_timer_cb(void *arg) {
	(void) arg;
	if(!g_debug_on || !debug_secs_left || !zb_isDeviceJoinedNwk()) {
		g_debug_on = 0;
		debug_secs_left = 0;
		debugTimerEvt = NULL;
		set_PollRate();		// back to the normal long poll
		app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG, DEBUG_MODE_ATTRID);
		sws_printf("debug mode off\n");
		return -1;			// cancel timer
	}
	read_rh_sensor_now();	// PD3 + PWM + settle + ADC -> raw_adc / adc_diode
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY, 0xF000);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY, 0xF001);
#if USE_LIGHT_SENSOR
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY, LIGHT_RAW_ATTRID);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_MS_ILLUMINANCE_MEASUREMENT, ZCL_ATTRID_MEASURED_VALUE);
#endif
	u32 ticks_per_sec = debug_period_ms ? 1000 / debug_period_ms : 1;
	if(ticks_per_sec < 1)
		ticks_per_sec = 1;
	if(++debug_ticks >= ticks_per_sec) {
		debug_ticks = 0;
		debug_secs_left--;
	}
	return 0;				// keep the period
}

/* Called after a write to DEBUG_MODE_ATTRID. On (re)starts the 10-min window;
 * off stops at the next tick. */
void debug_mode_update(void) {
	if(!g_debug_on)
		return;
	g_debug_on = 1;
	debug_secs_left = DEBUG_MODE_SEC;
	if(!debugTimerEvt) {
		u32 settle = g_zcl_thermostatUICfgAttrs.probe_settle_ms;
		if(settle < 1 || settle > PROBE_SETTLE_MAX_MS)
			settle = PROBE_SETTLE_DEF_MS;
#if USE_LIGHT_SENSOR
		if(settle < LIGHT_SETTLE_US / 1000)
			settle = LIGHT_SETTLE_US / 1000;
#endif
		debug_period_ms = DEBUG_MODE_PERIOD_MS;
		if(debug_period_ms < settle + 100)
			debug_period_ms = (u16)(settle + 100);
		debug_ticks = 0;
		zb_setPollRate(1000);	// poll the parent every second so "off" arrives quickly
		debugTimerEvt = TL_ZB_TIMER_SCHEDULE(debug_timer_cb, NULL, debug_period_ms);
		sws_printf("debug mode on: %d s, %d ms\n", debug_secs_left, debug_period_ms);
	}
}
#endif
#endif // USE_PROBE_CAL
