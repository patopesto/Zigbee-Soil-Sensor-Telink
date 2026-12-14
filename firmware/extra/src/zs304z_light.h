/*
 * zs304z_light.h
 *
 * ZS-304Z illuminance sensor: raw voltage, calibration and reporting.
 */
#ifndef _ZS304Z_LIGHT_H_
#define _ZS304Z_LIGHT_H_

#include "tl_common.h"

#define LIGHT_RAW_ATTRID		0xF002
#define LIGHT_ZERO_MV_ATTRID	0x013A
#define LIGHT_SPAN_MV_ATTRID	0x013B
#define LIGHT_SPAN_LUX_ATTRID	0x013C
#define LIGHT_CAL_CAPTURE_ATTRID	0x013D

typedef struct {
	u16 zero_mv;
	u16 span_mv;
	u16 span_lux;
} light_cfg_t;

extern light_cfg_t g_light_cfg;
extern u16 g_light_raw_mv;
extern u8 g_light_cal_capture;

void light_sensor_init(void);
void light_update(void);
void light_update_powered(void);
void light_cfg_written(u16 attrID);
u16 light_read_mv(void);

#endif /* _ZS304Z_LIGHT_H_ */
