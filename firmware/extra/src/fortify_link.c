/*
 * fortify_link.c
 *
 * Adaptive TX power, parent link monitoring, re-homing and config reporting.
 * Kept out of app_main.c so the upstream file only carries hooks.
 */
#include "tl_common.h"
#include "zcl_include.h"
#include "zcl_thermostat_ui_cfg.h"
#include "reporting.h"
#include "app_main.h"
#include "fortify_link.h"
#include "zs304z_probe.h"

/**********************************************************************
 * Adaptive TX power control (TPC) — boost-on-failure, then force-rejoin-when-stuck
 *
 * Output: g_zb_txPowerSet is re-applied by the MAC on every radio power-up
 *         (rf_reset -> rf_setTxPower), so a change survives sleep/wake.
 * Input:  per-report APS data-confirm status (MAC_STA_NO_ACK = the parent did
 *         not hear us) and parent-loss / rejoin events.
 * Config: g_zcl_thermostatUICfgAttrs.txpwr_* (persisted to NV on HA write).
 */
extern u8 g_zb_txPowerSet;
extern void rf_setTxPower(u8 power);

static const u8 tpc_ladder[] = {
	RF_POWER_INDEX_P3p01dBm,  // ~+3 dBm (pvvx default)
	RF_POWER_INDEX_P4p57dBm,  // ~+5
	RF_POWER_INDEX_P6p14dBm,  // ~+6
	RF_POWER_INDEX_P7p79dBm,  // ~+8
	RF_POWER_INDEX_P8p97dBm,  // ~+9
	RF_POWER_INDEX_P9p81dBm,  // ~+10 (near chip max)
};
static const u8 tpc_dbm[] = { 3, 5, 6, 8, 9, 10 };
#define TPC_N (sizeof(tpc_ladder) / sizeof(tpc_ladder[0]))

u8 g_txpwr_step    = 0;
s8 g_txpwr_cur_dbm = 3;
extern u32 rtcSeconds;
static u8  tpc_badscore      = 0;  // rolling bad-parent-link score (NO_ACK +2, ok -1)

/* Binary search for the lowest rung at which the parent acknowledges TPC_PROBE_N
 * polls in a row. A poll is MAC-acknowledged by the parent, so its ACK proves our
 * uplink at that power, and a missed poll loses no data. hi = a rung known to work,
 * lo = lowest rung not yet ruled out. Runs after boot and every TPC_SEARCH_PERIOD_S;
 * in between, misses still climb one rung at a time (tpc_note_tx). */
static u8  tpc_srch;               // search running
static u8  tpc_srch_done;          // a search has run since boot
static u8  tpc_lo, tpc_hi, tpc_probe_ok;
static u32 tpc_srch_last;          // rtcSeconds when the last search started
/* Diagnostics, attribute 0x0139 (read-only): byte 0 probe polls of the last search
 * (0 = none ran), byte 1 rung of its last miss (0xFF = none), byte 2 MAC status of
 * that miss, byte 3 the rung it settled on. */
u32 g_tpc_trace;


static u8 tpc_step_for_dbm(u8 d){
	u8 s = 0;
	for(u8 i = 0; i < TPC_N; i++){
		if(tpc_dbm[i] <= d) s = i;   // highest rung whose dBm <= requested
	}
	return s;
}

static void tpc_set_step(u8 step){
	if(step >= TPC_N) step = TPC_N - 1;
	g_txpwr_step    = step;
	g_txpwr_cur_dbm = (s8)tpc_dbm[step];
	g_zb_txPowerSet = tpc_ladder[step];   // re-applied by MAC across sleep/wake
	rf_setTxPower(tpc_ladder[step]);      // apply immediately
}

/* Probe the middle of [lo, hi], or settle on hi once the interval is one rung. */
static void tpc_search_next(void){
	if(tpc_lo >= tpc_hi){
		tpc_srch = 0;
		g_tpc_trace = (g_tpc_trace & 0x00ffffff) | ((u32)tpc_hi << 24);
		tpc_set_step(tpc_hi);
		tpc_badscore = 0;
		return;
	}
	tpc_probe_ok = 0;
	tpc_set_step((tpc_lo + tpc_hi) / 2);
}

static void tpc_search_note(bool ok, u8 status){
	if((g_tpc_trace & 0xff) < 0xff)
		g_tpc_trace++;
	if(!ok) {
		g_tpc_trace = (g_tpc_trace & 0xff0000ff) | ((u32)status << 16) | ((u32)g_txpwr_step << 8);
		tpc_lo = g_txpwr_step + 1;     // too weak: everything up to here is ruled out
	}
	else if(++tpc_probe_ok >= TPC_PROBE_N)
		tpc_hi = g_txpwr_step;         // passed: new known-good rung
	else
		return;
	tpc_search_next();
}

static void tpc_search_start(void){
	tpc_srch_done = 1;
	tpc_srch_last = rtcSeconds;
	tpc_lo = tpc_step_for_dbm(g_zcl_thermostatUICfgAttrs.txpwr_min_dbm);
	tpc_hi = g_txpwr_step;            // the current rung works
	if(tpc_hi < tpc_lo)
		tpc_hi = tpc_lo;
	tpc_srch = 1;
	g_tpc_trace = 0x0000ff00;         // no probe yet, no miss yet
	tpc_search_next();
}

/* The parent acknowledged our data poll: with data for us (SUCCESS), with nothing
 * queued (NO_DATA) or with more queued (FRAME_PENDING, 0x20). Counting only the
 * first two made every poll with pending data look like a lost link. */
static bool poll_acked(u8 status){
	return status == SUCCESS || status == MAC_STA_NO_DATA || status == MAC_STA_FRAME_PENDING;
}

/* Next probe poll of a search burst, right after the previous confirm. */
static void tpc_probe_poll(void *arg){
	(void) arg;
	if(tpc_srch)
		zb_endDeviceSyncReq();
}

/* Poll again right away (after a miss, now at max power). */
static void tpc_repoll(void *arg){
	(void) arg;
	if(zb_isDeviceJoinedNwk())
		zb_endDeviceSyncReq();
}

/* Poll result: feeds the search, or starts one when due on a healthy link. The
 * search runs as one burst of back-to-back polls (<= 3 rungs x TPC_PROBE_N, well
 * under a second), so it never skips a regular poll: the parent keeps queued
 * messages for a sleeping child only ~7.7 s (macTransactionPersistenceTime). */
static void tpc_note_poll(u8 status){
	bool ok = poll_acked(status);
	if(!g_zcl_thermostatUICfgAttrs.txpwr_mode)
		return;                       // fixed power
	if(tpc_srch) {
		tpc_search_note(ok, status);
	} else {
		tpc_note_tx(ok ? SUCCESS : MAC_STA_NO_ACK);
		if(ok && !tpc_badscore && zb_isDeviceJoinedNwk() && !g_sensorAppCtx.linkDown
		 && (!tpc_srch_done || rtcSeconds - tpc_srch_last >= TPC_SEARCH_PERIOD_S))
			tpc_search_start();
	}
	if(tpc_srch)
		TL_SCHEDULE_TASK(tpc_probe_poll, NULL);
}

void tpc_apply(void){
	zcl_thermostatUICfgAttr_t *c = &g_zcl_thermostatUICfgAttrs;
	if(tpc_srch)
		g_txpwr_step = tpc_hi;            // interrupted burst: back to the known-good rung
	tpc_srch = 0;                         // (re)join or new limits: search again
	tpc_srch_done = 0;
	u8 mn = tpc_step_for_dbm(c->txpwr_min_dbm);
	u8 mx = tpc_step_for_dbm(c->txpwr_max_dbm);
	if(mx < mn) mx = mn;
	if(c->txpwr_mode == 0){               // fixed
		tpc_set_step(tpc_step_for_dbm(c->txpwr_fixed_dbm));
	} else {                              // adaptive: clamp current to [min,max]
		u8 s = g_txpwr_step;
		if(s < mn) s = mn;
		if(s > mx) s = mx;
		tpc_set_step(s);
	}
	tpc_badscore = 0;
}

void tpc_boost_max(void){
	zcl_thermostatUICfgAttr_t *c = &g_zcl_thermostatUICfgAttrs;
	if(c->txpwr_mode){                    // adaptive only
		tpc_srch = 0;
		tpc_srch_done = 0;                // search down again once the link is back
		tpc_set_step(tpc_step_for_dbm(c->txpwr_max_dbm));
		tpc_badscore = 0;
	}
}

/* ---- Parent link monitoring / re-homing ---------------------------------- */
static u16 link_hist;			// bit i = 1: event i (0 = newest) failed
static u32 rehome_last_sec;		// rtcSeconds of the last proactive re-home
static u8  rehome_done;			// a proactive re-home happened since boot
u8 g_rehome_cmd = 0;			// attribute 0x0137 (command: 1 = re-home now)

static int link_rehome_cb(void *arg) {
	(void) arg;
	if(zb_isDeviceJoinedNwk()) {
		sws_printf("re-home: rejoin via best parent\n");
		tpc_boost_max();			// scan for parents at full TX power
		zb_rejoinSecModeSet(REJOIN_SECURITY);
		zb_rejoinReq(zb_apsChannelMaskGet(), g_bdbAttrs.scanDuration);
	}
	return -1;
}

/* Rejoin through the best parent in range. Proactive (not forced) re-homes are
 * capped to one per LINK_REHOME_MIN_S; returns whether one was scheduled. */
static bool link_rehome(bool forced, u32 delay_ms) {
	if(!forced && rehome_done && rtcSeconds - rehome_last_sec < LINK_REHOME_MIN_S)
		return false;
	if(!forced) {
		rehome_done = 1;
		rehome_last_sec = rtcSeconds;
	}
	link_hist = 0;
	TL_ZB_TIMER_SCHEDULE(link_rehome_cb, NULL, delay_ms);
	return true;
}

/* Record one link event; too many failures in the window -> proactive re-home. */
void link_note(bool ok) {
	link_hist = ((link_hist << 1) | (ok ? 0 : 1)) & ((1 << LINK_WINDOW) - 1);
	u8 fails = 0;
	for(u16 h = link_hist; h; h >>= 1)
		fails += h & 1;
	if(fails >= LINK_FAIL_THRESHOLD && zb_isDeviceJoinedNwk())
		link_rehome(false, 10);
}

/* Data poll to the parent: answered (with or without pending data) = ok. */
void sensorDevice_nlmeSyncCnf(void *arg) {
	nlme_sync_cnf_t *cnf = (nlme_sync_cnf_t *)arg;
	bool ok = poll_acked(cnf->status);
	/* Fortify: a parent that answers our polls means the link is up, even if no
	 * BDB success callback reported it; this also ends a pending rejoin backoff. */
	if(ok && g_sensorAppCtx.linkDown && zb_isDeviceJoinedNwk())
		g_sensorAppCtx.linkDown = 0;
	link_note(ok);
	/* TX power feedback. During a search burst any other failure also counts as a
	 * miss, so the burst always continues (or settles) instead of stalling low. */
	if(ok || cnf->status == MAC_STA_NO_ACK || tpc_srch)
		tpc_note_poll(cnf->status);
}

static int rehome_cmd_cb(void *arg) {
	(void) arg;
	g_rehome_cmd = 0;		// switch feedback: report "off" before leaving the parent
	app_report_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG, REHOME_ATTRID);
	link_rehome(true, 500);	// manual: not capped; give the report time to go out
	return -1;
}

/* Write to REHOME_ATTRID. Deferred so the write response precedes the "off" report. */
void rehome_cmd_written(void) {
	if(g_rehome_cmd)
		TL_ZB_TIMER_SCHEDULE(rehome_cmd_cb, NULL, 250);
}

void tpc_note_tx(u8 status){
	zcl_thermostatUICfgAttr_t *c = &g_zcl_thermostatUICfgAttrs;
	if(!c->txpwr_mode) return;            // adaptive only
	u8 mx = tpc_step_for_dbm(c->txpwr_max_dbm);

	bool miss = status == APS_STATUS_NO_ACK || status == MAC_STA_NO_ACK;
	if(tpc_srch){                                   // a report failed at a probed rung
		if(miss)
			tpc_search_note(false, status);
		return;
	}
	if(!miss){
		if(tpc_badscore) tpc_badscore--;            // a good tx slowly heals
		return;
	}

	/* A miss below max: jump to max and poll again at once, so whatever the parent
	 * queued for us (kept only ~7.7 s) is fetched; that poll's success then starts
	 * a new search burst. No immediate re-poll at max, so a lost parent cannot
	 * cause a poll storm. */
	if(g_txpwr_step < mx){
		tpc_set_step(mx);
		tpc_badscore = 0;
		tpc_srch_done = 0;
		TL_SCHEDULE_TASK(tpc_repoll, NULL);
		return;
	}
	/* Bad even at max TX power: force a rejoin so the stack re-picks a parent.
	 * The NWK LQI threshold (NWK_NEIGHBORTBL_ADD_LQITHRESHOLD) then excludes a
	 * too-weak coordinator, which lets us land on a nearer router. */
	if(tpc_badscore < 200) tpc_badscore += 2;
	if(tpc_badscore >= 12){
		tpc_badscore = 0;
		if(zb_isDeviceJoinedNwk())
			link_rehome(false, 10);                 // shares the daily re-home cap
	}
}

/* EP1 data-confirm: feed TPC and link monitoring, then chain the existing on/off retry handler. */
void sensorDevice_dataCnfCb(void *arg){
	apsdeDataConf_t *cnf = (apsdeDataConf_t *)arg;
	tpc_note_tx(cnf->status);
	link_note(cnf->status == SUCCESS);
#if defined(ZCL_ON_OFF) && USE_RETRY_ONOFF
	afTestOnOffCb(arg);
#endif
}

/* Report one attribute straight to the coordinator (nwk 0x0000, endpoint 1),
 * independent of the binding table. */
status_t app_report_to_coordinator(u8 endpoint, u16 cluster_id, u16 attr_id) {
	if(!zb_isDeviceJoinedNwk())
		return ZCL_STA_FAILURE;
	zclAttrInfo_t *pAttrEntry = zcl_findAttribute(endpoint, cluster_id, attr_id);
	if(!pAttrEntry)
		return ZCL_STA_FAILURE;
	epInfo_t dstEpInfo;
	TL_SETSTRUCTCONTENT(dstEpInfo, 0);
	dstEpInfo.profileId = HA_PROFILE_ID;
	dstEpInfo.dstAddrMode = APS_SHORT_DSTADDR_WITHEP;
	dstEpInfo.dstAddr.shortAddr = 0x0000;
	dstEpInfo.dstEp = 1;
	return zcl_sendReportCmd(endpoint, &dstEpInfo, TRUE, ZCL_FRAME_SERVER_CLIENT_DIR,
			cluster_id, pAttrEntry->id, pAttrEntry->type, pAttrEntry->data);
}

/* Report several attributes of one cluster straight to the coordinator, in
 * frames of up to 8 records (no APS fragmentation needed). */
static void app_report_attrs_to_coordinator(u8 endpoint, u16 cluster_id, const u16 *ids, u8 n) {
	if(!zb_isDeviceJoinedNwk())
		return;
	u8 buf[sizeof(zclReportCmd_t) + 8 * sizeof(zclReport_t)];
	zclReportCmd_t *cmd = (zclReportCmd_t *)buf;
	epInfo_t dstEpInfo;
	TL_SETSTRUCTCONTENT(dstEpInfo, 0);
	dstEpInfo.profileId = HA_PROFILE_ID;
	dstEpInfo.dstAddrMode = APS_SHORT_DSTADDR_WITHEP;
	dstEpInfo.dstAddr.shortAddr = 0x0000;
	dstEpInfo.dstEp = 1;
	cmd->numAttr = 0;
	for(u8 i = 0; i < n; i++) {
		zclAttrInfo_t *a = zcl_findAttribute(endpoint, cluster_id, ids[i]);
		if(a) {
			cmd->attrList[cmd->numAttr].attrID = a->id;
			cmd->attrList[cmd->numAttr].dataType = a->type;
			cmd->attrList[cmd->numAttr].attrData = a->data;
			cmd->numAttr++;
		}
		if(cmd->numAttr == 8 || (i == n - 1 && cmd->numAttr)) {
			zcl_sendReportAttrsCmd(endpoint, &dstEpInfo, TRUE, ZCL_FRAME_SERVER_CLIENT_DIR, cluster_id, cmd);
			cmd->numAttr = 0;
		}
	}
}

/* All UI cfg settings, so HA's entities match the device after a (re)join or reset. */
void app_report_config(void) {
	static const u16 ids[] = {
		0x0100, 0x0101, 0x0107,		// temperature/humidity offset, reporting (measurement) interval
#if USE_TPC
		0x0120, 0x0121, 0x0122, 0x0123, 0x0124,
		REHOME_ATTRID,
#endif
#if USE_PROBE_CAL
		DEBUG_MODE_ATTRID, PROBE_INTERVAL_ATTRID, PROBE_SETTLE_ATTRID, PROBE_REPORT_CHANGE_ATTRID,
		PROBE_SAMPLES_ATTRID, PROBE_HEARTBEAT_ATTRID, PROBE_PWM_KHZ_ATTRID, PROBE_PWM_DUTY_ATTRID,
		PROBE_CAL_DRY_ATTRID, PROBE_CAL_WET_ATTRID, PROBE_CAL_DRY_MV_ATTRID, PROBE_CAL_WET_MV_ATTRID,
		PROBE_COMP_SLOPE_DRY_ATTRID, PROBE_COMP_SLOPE_WET_ATTRID,
		PROBE_CAL_CAPTURE_ATTRID, PROBE_SWEEP_ATTRID, PROBE_RESET_ATTRID,
#endif
	};
	app_report_attrs_to_coordinator(SENSOR_DEVICE_ENDPOINT, ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
			ids, sizeof(ids) / sizeof(ids[0]));
}

static int app_report_config_cb(void *arg) {
	(void) arg;
	app_report_config();
	return -1;
}

void app_report_config_later(void) {
	TL_ZB_TIMER_SCHEDULE(app_report_config_cb, NULL, 5000);
}


void fortify_default_reporting(void) {
	u8 reportableChange = 1;
#if USE_TPC
	bdb_defaultReportingCfg(
		SENSOR_DEVICE_ENDPOINT,
		HA_PROFILE_ID,
		ZCL_CLUSTER_HAVC_USER_INTERFACE_CONFIG,
		0x0124,
		REPORTABLE_SENSOR_TIMER_MIN_SEC,
		10800, // 3-hour heartbeat even if unchanged
		(u8 *)&reportableChange
	);
#endif
#if USE_RAW_ADC
#if USE_PROBE_CAL
	reportableChange = g_zcl_thermostatUICfgAttrs.probe_report_change;
#else
	reportableChange = 10;
#endif
	bdb_defaultReportingCfg(
		SENSOR_DEVICE_ENDPOINT2,
		HA_PROFILE_ID,
		ZCL_CLUSTER_MS_RELATIVE_HUMIDITY,
		0xF000,
		REPORTABLE_SENSOR_TIMER_MIN_SEC,
		600, // 10-min heartbeat even if unchanged
		(u8 *)&reportableChange
	);
#if USE_PROBE_CAL
	reportableChange = g_zcl_thermostatUICfgAttrs.probe_report_change;
#else
	reportableChange = 10;
#endif
	bdb_defaultReportingCfg(
		SENSOR_DEVICE_ENDPOINT2,
		HA_PROFILE_ID,
		ZCL_CLUSTER_MS_RELATIVE_HUMIDITY,
		0xF001,
		REPORTABLE_SENSOR_TIMER_MIN_SEC,
		600, // 10-min heartbeat
		(u8 *)&reportableChange
	);
#endif
}
