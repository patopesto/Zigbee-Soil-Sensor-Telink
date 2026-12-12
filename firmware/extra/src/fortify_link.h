/*
 * fortify_link.h
 *
 * Adaptive TX power, parent link monitoring, re-homing and config reporting.
 */
#ifndef _FORTIFY_LINK_H_
#define _FORTIFY_LINK_H_

#include "tl_common.h"
#include "zcl_include.h"

/* Parent link monitoring. The last LINK_WINDOW link events (data polls and APS
 * data confirms) are kept; LINK_FAIL_THRESHOLD failures among them trigger a
 * proactive re-home (rejoin through the best parent in range), at most once per
 * LINK_REHOME_MIN_S to protect the battery. A manual re-home (UI cfg attr
 * 0x0137, write 1) is not capped. */
#define LINK_WINDOW				10
#define LINK_FAIL_THRESHOLD		3
#define LINK_REHOME_MIN_S		86400
#define REHOME_ATTRID			0x0137

/* Adaptive TX power: binary search for the lowest rung at which the parent
 * acknowledges TPC_PROBE_N polls in a row. */
#define TPC_PROBE_N				8
#define TPC_SEARCH_PERIOD_S		(6 * 3600)

/* Parents hold frames for a sleepy child only ~7.68 s (Zigbee default), so the
 * device polls at least this often regardless of the measurement interval. */
#define LONG_POLL_MAX_SEC		7

extern u8 g_txpwr_step;
extern s8 g_txpwr_cur_dbm;
extern u32 g_tpc_trace;
extern u8 g_rehome_cmd;

void tpc_apply(void);
void tpc_note_tx(u8 status);
void tpc_boost_max(void);
void sensorDevice_dataCnfCb(void *arg);
void sensorDevice_nlmeSyncCnf(void *arg);
void link_note(bool ok);
void rehome_cmd_written(void);
void app_report_config(void);
void app_report_config_later(void);
void fortify_default_reporting(void);
status_t app_report_to_coordinator(u8 endpoint, u16 cluster_id, u16 attr_id);

#endif /* _FORTIFY_LINK_H_ */
