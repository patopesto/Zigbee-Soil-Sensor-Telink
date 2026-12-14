/*
 * zs304z_light.c
 *
 * ZS-304Z illuminance sensor: raw voltage, calibration and reporting.
 */
#include "tl_common.h"
#if USE_LIGHT_SENSOR

#include "zcl_include.h"
#include "battery.h"
#include "sensor_lx.h"
#include "app_main.h"
#include "fortify_link.h"
#include "zs304z_light.h"

light_cfg_t g_light_cfg;
u16 g_light_raw_mv;
u8 g_light_cal_capture;

static void light_cfg_save(void) {
	if(nv_flashWriteNew(1, NV_MODULE_APP, NV_ITEM_APP_LIGHT_CFG,
			sizeof(g_light_cfg), (u8 *)&g_light_cfg) != NV_SUCC)
		sws_printf("light cfg save failed\n");
}

static void light_cfg_sanitize(void) {
	if(g_light_cfg.zero_mv > LIGHT_ADC_MAX_MV)
		g_light_cfg.zero_mv = LIGHT_ZERO_MV_DEF;
	if(g_light_cfg.span_mv < LIGHT_MIN_SPAN_MV || g_light_cfg.span_mv > LIGHT_ADC_MAX_MV)
		g_light_cfg.span_mv = LIGHT_SPAN_MV_DEF;
	if(g_light_cfg.span_lux == 0)
		g_light_cfg.span_lux = LIGHT_SPAN_LUX_DEF;
}

static void light_cfg_load(void) {
	if(nv_flashReadNew(1, NV_MODULE_APP, NV_ITEM_APP_LIGHT_CFG,
			sizeof(g_light_cfg), (u8 *)&g_light_cfg) != NV_SUCC) {
		g_light_cfg.zero_mv = LIGHT_ZERO_MV_DEF;
		g_light_cfg.span_mv = LIGHT_SPAN_MV_DEF;
		g_light_cfg.span_lux = LIGHT_SPAN_LUX_DEF;
	}
	light_cfg_sanitize();
}

static void light_adc_start(void) {
	gpio_set_output_en(GPIO_LIGHT, 0);
	gpio_set_input_en(GPIO_LIGHT, 1);
	gpio_set_func(GPIO_LIGHT, AS_ADC);
}

static u16 light_adc_read(void) {
	adc_channel_init(CHNL_LIGHT);
	u16 mv = get_adc_mv(0);
	gpio_set_func(GPIO_LIGHT, AS_GPIO);
	return mv;
}

u16 light_read_mv(void) {
	gpio_write(GPIO_PROBE_PWR, PROBE_PWR_ON);
	light_adc_start();
	sleep_us(LIGHT_SETTLE_US);
	u16 mv = light_adc_read();
	gpio_write(GPIO_PROBE_PWR, !PROBE_PWR_ON);
	return mv;
}

static void light_apply_mv(u16 mv) {
	g_light_raw_mv = mv;
	if(g_light_cfg.span_mv == 0 || g_light_cfg.span_lux == 0)
		return;
	u32 lux = 0;
	if(mv > g_light_cfg.zero_mv) {
		lux = (u32)(mv - g_light_cfg.zero_mv) * g_light_cfg.span_lux
				/ g_light_cfg.span_mv;
	}
	u16 zlx = 0;
	if(lux) {
		zlx = calk_10000_log10(lux);
		if(zlx < 0xfffe)
			zlx++;	// ZCL: 10000 * log10(lux) + 1
	}
	g_zcl_illuminanceAttrs.measuredVal = zlx;
}

void light_update(void) {
	light_apply_mv(light_read_mv());
}

/* PD3 already on, as during the probe measurement. */
void light_update_powered(void) {
	light_adc_start();
	sleep_us(LIGHT_CHANNEL_SETTLE_US);
	light_apply_mv(light_adc_read());
}

static int light_cal_capture_cb(void *arg) {
	(void) arg;
	u8 which = g_light_cal_capture;
	g_light_cal_capture = 0;
	if(which != 1 && which != 2)
		return -1;
	u16 mv = light_read_mv();
	if(which == 1) {
		g_light_cfg.zero_mv = mv;
	} else if(mv > g_light_cfg.zero_mv) {
		u16 span = mv - g_light_cfg.zero_mv;
		if(span >= LIGHT_MIN_SPAN_MV)
			g_light_cfg.span_mv = span;
		else
			sws_printf("light span too small: %d mV\n", span);
	}
	light_cfg_sanitize();
	light_cfg_save();
	light_apply_mv(mv);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			which == 1 ? LIGHT_ZERO_MV_ATTRID : LIGHT_SPAN_MV_ATTRID);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			LIGHT_SPAN_LUX_ATTRID);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT2, ZCL_CLUSTER_MS_RELATIVE_HUMIDITY,
			LIGHT_RAW_ATTRID);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_MS_ILLUMINANCE_MEASUREMENT,
			ZCL_ATTRID_MEASURED_VALUE);
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			LIGHT_CAL_CAPTURE_ATTRID);
	sws_printf("light cal %s = %d mV\n", which == 1 ? "zero" : "span", mv);
	return -1;
}

static ev_timer_event_t *lightCfgTimerEvt = NULL;

static int light_cfg_update_cb(void *arg) {
	(void) arg;
	lightCfgTimerEvt = NULL;
	light_update();
	return -1;
}

/* Side effects of a written light attribute (NV save happens here). */
void light_cfg_written(u16 attrID) {
	switch(attrID) {
	case LIGHT_ZERO_MV_ATTRID:
	case LIGHT_SPAN_MV_ATTRID:
	case LIGHT_SPAN_LUX_ATTRID:
		light_cfg_sanitize();
		light_cfg_save();
		if(!lightCfgTimerEvt)
			lightCfgTimerEvt = TL_ZB_TIMER_SCHEDULE(light_cfg_update_cb, NULL, 250);
		break;
	case LIGHT_CAL_CAPTURE_ATTRID:
		if(g_light_cal_capture)
			TL_ZB_TIMER_SCHEDULE(light_cal_capture_cb, NULL, 250);
		break;
	}
}

void light_sensor_init(void) {
	light_cfg_load();
	g_light_raw_mv = 0;
	g_light_cal_capture = 0;
	g_zcl_illuminanceAttrs.minMeasuredVal = 0;
	g_zcl_illuminanceAttrs.measuredVal = 0xffff;
}
#endif /* USE_LIGHT_SENSOR */
