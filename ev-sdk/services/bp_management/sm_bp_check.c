/*
 * sm_bp_check.c
 *
 *  Created on: Dec 8, 2026
 *      Author: vanlo
 */
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "sm_bp_check.h"
#include "notify.h"
#include "sm_math.h"

#define _impl(x)                    ((sm_bp_check_impl_t*)(x))

/* ---------- Ngưỡng điện áp (mV) ---------- */
#define MAX_CELL_VOLTAGE            4200
#define MIN_CELL_VOLTAGE            100
#define CELL_NUMBER                 16
#define VOLTAGE_CELL_CHECK_LV1      2800
#define VOLTAGE_CELL_CHECK_LV2      3000
#define DELTA_VOLTAGE_CELL_CHECK    30
#define DELTA_VOL_RISE_TEST         100
#define DELTA_VOL_STABLE            100

#define DELTA_VOLTAGE_BALANCE_STOP  25      /* mV, ngưỡng dừng xả */
#define TIME_BALANCE_STOP_DEBOUNCE  500     /* ms, delta phải < 25 liên tục */

/* ---------- Ngưỡng nhiệt độ ---------- */
#define FAIL_CELL_TEMP              50
#define MAX_CELL_TEMP               70
#define MIN_CELL_TEMP               0
#define TEMP_NUMBER                 4

/* ---------- Thời gian (ms) ---------- */
#define TIME_CON_ON_DEBOUNCE        3000
#define TIME_CON_OFF_DEBOUNCE       500
#define TIME_START_DEBOUNCE         100
#define TIME_CHECK_VOL_WAIT         500
#define TIME_CHARGE_TEST            60000
#define TIME_CHARGE_TEST_REST       10000
#define TIME_CHARGE_CONTI_DEBOUNCE  5000
#define TIME_CHARGE_CONTI_MAX       10800000
#define TIME_GET_VOL_AFTER_CHAR     10000 // 600000
#define TIME_STABILITY_WAIT         600000
#define TIME_BALANCE_CHECK_WAIT     500
#define TIME_BALANCE_ON             5000
#define TIME_BALANCE_RELAX          2000

#define MAX_CHARGE_CYCLE            3
#define MAX_STABILITY_RECHECK       3

typedef enum {
	SM_CHECK_BP_IDLE = 0,
	SM_CHECK_BP_VOLTAGE,
	SM_BP_CHARGE,
	SM_CHECK_BP_BALANCE,
	SM_BP_BALANCE,
}SM_CHECK_BP_STATE;

typedef enum {
	SM_BP_CHARGE_IDLE = 0,
	SM_BP_CHARGE_1MIU,
	SM_BP_STOP_CHARGE_1MIU,
	SM_BP_CHECK_CHARGE_1MIU,
	SM_BP_CHARGE_CONTI,
	SM_BP_GET_VOL_AFTER_CHAR,
	SM_BP_STABILITY_WAIT,
	SM_BP_CHECK_VOL,
	SM_BP_FAIL,
}SM_CHARGE_STATE;

typedef struct sm_bp_check_impl{

	sm_bp_t* m_bp_check;
	sm_bp_check_if_t* m_if;
	notify_t* notify;

	uint8_t max_temp;
	uint8_t min_temp;
	uint8_t temp_state;

	uint16_t max_vol;
	uint16_t min_vol;
	uint16_t delta_vol;
	uint8_t voltage_state;

	uint8_t m_connect_state;
	elapsed_timer_t m_check_con_timeout;

	uint8_t m_start_state;
	uint8_t m_start_latched;
	elapsed_timer_t m_start_timeout;

	SM_CHECK_BP_STATE m_check_state;
	elapsed_timer_t m_check_vol_timeout;
	elapsed_timer_t m_check_balance_timeout;
	elapsed_timer_t m_balance_timeout;

	SM_CHARGE_STATE m_charge_state;
	elapsed_timer_t m_charger_timeout;
	elapsed_timer_t m_charge_max_timeout;
	uint8_t m_charge_cycle;
	uint8_t m_stability_recheck;
	uint16_t m_cellVols_pre[BP_CELL_VOL_SIZE];
}sm_bp_check_impl_t;

static sm_bp_check_impl_t g_bp_check;

/* ======================= Notify helpers ======================= */

#define NOTIFY_TEXT_WIDTH   44      /* so ky tu noi dung giua "|| " va " ||" */

/* In 1 dong dang "|| <noi dung can trai, dem space> ||\r\n", noi dung qua dai se bi cat */
static void bp_notify_line(const char *fmt, ...)
{
	char text[NOTIFY_TEXT_WIDTH + 1];
	char line[NOTIFY_TEXT_WIDTH + 10];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);

	snprintf(line, sizeof(line), "|| %-*s ||\r\n", NOTIFY_TEXT_WIDTH, text);
	sm_notify_send(line);
}

/* In dong ke ngang cung do rong: "||<c c c ... c>||\r\n" */
static void bp_notify_sep(char c)
{
	char line[NOTIFY_TEXT_WIDTH + 10];
	uint8_t n = 0;

	line[n++] = '|';
	line[n++] = '|';
	memset(&line[n], c, NOTIFY_TEXT_WIDTH + 2);
	n += NOTIFY_TEXT_WIDTH + 2;
	line[n++] = '|';
	line[n++] = '|';
	line[n++] = '\r';
	line[n++] = '\n';
	line[n] = '\0';
	sm_notify_send(line);
}

/* ======================= Output helpers ======================= */

static void sm_bp_check_off_all_if(sm_bp_check_impl_t* this){

	this->m_if->out_start_state_fn_t(0);
	this->m_if->out_conn_state_fn_t(0);

	this->m_if->out_balance_ctl_fn_t(0);
	this->m_if->out_balance_fn_t(0);
	this->m_if->out_balance_state_fn_t(0);

	this->m_if->out_cell_fail_fn_t(0);
	this->m_if->out_cell_votage_ok_fn_t(0);

	this->m_if->out_charge_ctl_fn_t(0);
	this->m_if->out_charge_finish_fn_t(0);
	this->m_if->out_charge_state_fn_t(0);
}

/* Tắt mọi output điều khiển và xóa kết quả lần chạy trước (dùng khi start/stop) */
static void sm_bp_check_clear_process_if(sm_bp_check_impl_t* this){

	this->m_if->out_balance_ctl_fn_t(0);
	this->m_if->out_balance_fn_t(0);


	this->m_if->out_charge_ctl_fn_t(0);
	this->m_if->out_charge_finish_fn_t(0);
	this->m_if->out_charge_state_fn_t(0);

	this->m_if->out_cell_fail_fn_t(0);

	if(this->m_check_state == SM_CHECK_BP_IDLE){

		this->m_if->out_cell_votage_ok_fn_t(0);
		this->m_if->out_balance_state_fn_t(0);
	}
}

/* ======================= State helpers ======================= */

/* Đưa state machine về IDLE, không động tới output */
static void sm_bp_check_reset_sm(sm_bp_check_impl_t* this){

	this->m_start_state = 0;
	this->m_start_latched = 1;      /* phải nhả nút rồi nhấn lại mới start */
	elapsed_timer_resetz(&this->m_start_timeout, TIME_START_DEBOUNCE);

	this->m_check_state = SM_CHECK_BP_IDLE;
	this->m_charge_state = SM_BP_CHARGE_IDLE;
	this->m_charge_cycle = 0;
	this->m_stability_recheck = 0;
}
static void sm_bp_check_finish(sm_bp_check_impl_t* this){

	this->m_check_state = SM_CHECK_BP_IDLE;
	this->m_start_state = 0;
	this->m_if->out_start_state_fn_t(0);
}

static void sm_bp_charge_fail(sm_bp_check_impl_t* this){

	bp_notify_sep('=');
	bp_notify_line("KET QUA: PACK PIN KHONG DAT");
	bp_notify_line("Ket thuc qua trinh kiem tra");
	bp_notify_sep('=');

	this->m_if->out_charge_ctl_fn_t(0);
	this->m_if->out_charge_state_fn_t(0);
	this->m_if->out_charge_finish_fn_t(1);
	this->m_if->out_cell_fail_fn_t(1);
	this->m_charge_state = SM_BP_FAIL;
	sm_bp_check_finish(this);
}

static void sm_bp_check_reset_data(sm_bp_check_impl_t* this){

	this->max_temp = 0;
	this->min_temp = 0;
	this->temp_state = 0;

	this->max_vol = 0;
	this->min_vol = 0;
	this->delta_vol = 0;
	this->voltage_state = 0;

	this->m_connect_state = 0;
	elapsed_timer_resetz(&this->m_check_con_timeout, TIME_CON_ON_DEBOUNCE);

	sm_bp_check_reset_sm(this);
	sm_bp_check_off_all_if(this);
}

static void sm_bp_check_cell_vol(sm_bp_check_impl_t* this) {

	if(!this->m_bp_check->m_is_connected) {
		this->voltage_state = 0;
		return;
	}
	minmax16(this->m_bp_check->m_data.m_cellVols, &this->min_vol, &this->max_vol, CELL_NUMBER);
	this->delta_vol = this->max_vol - this->min_vol;
	this->voltage_state = (this->max_vol < MAX_CELL_VOLTAGE
						&& this->min_vol > MIN_CELL_VOLTAGE) ? 1 : 0;
}

static void sm_bp_check_temp(sm_bp_check_impl_t* this) {

	if(!this->m_bp_check->m_is_connected) {
		this->temp_state = 0;
		return;
	}
	minmax8(this->m_bp_check->m_data.m_temps, &this->min_temp, &this->max_temp, TEMP_NUMBER);
	this->temp_state = (this->max_temp < MAX_CELL_TEMP
					 && this->min_temp > MIN_CELL_TEMP) ? 1 : 0;
}

static uint8_t sm_bp_check_start_state(sm_bp_check_impl_t* this) {

	uint8_t input_st = this->m_if->in_start_fn_t() ? 1 : 0;
	uint8_t start_state = this->m_start_state;

	if (!input_st) {
		elapsed_timer_resetz(&this->m_start_timeout, TIME_START_DEBOUNCE);
		this->m_start_latched = 0;
	} else if (!this->m_start_latched && !elapsed_timer_get_remain(&this->m_start_timeout)) {
		start_state ^= 1;
		this->m_start_latched = 1;
	}
	return start_state;
}

static uint8_t sm_bp_charge_unsafe(sm_bp_check_impl_t* this){

	return (this->max_vol >= MAX_CELL_VOLTAGE || this->max_temp >= FAIL_CELL_TEMP) ? 1 : 0;
}

/* In cac cell co dien ap >= lim */
static void bp_notify_cells_over(sm_bp_check_impl_t* this, uint16_t lim)
{
	for (uint8_t i = 0; i < CELL_NUMBER; i++) {
		uint16_t v = this->m_bp_check->m_data.m_cellVols[i];
		if (v >= lim) {
			bp_notify_line("  Cell %2u: %u mV", (unsigned)(i + 1), (unsigned)v);
		}
	}
}

/* In cac cell co dV = hien tai - moc: over = 1 lay dV >= lim, over = 0 lay dV <= lim */
static void bp_notify_cells_delta(sm_bp_check_impl_t* this, int32_t lim, uint8_t over)
{
	for (uint8_t i = 0; i < CELL_NUMBER; i++) {
		int32_t cur = this->m_bp_check->m_data.m_cellVols[i];
		int32_t pre = this->m_cellVols_pre[i];
		int32_t d = cur - pre;
		if (over ? (d >= lim) : (d <= lim)) {
			bp_notify_line("  Cell %2u: %4ld -> %4ld mV (%+ld)",
					(unsigned)(i + 1), (long)pre, (long)cur, (long)d);
		}
	}
}

/* In nguyen nhan khi sm_bp_charge_unsafe() = 1 */
static void bp_notify_charge_unsafe(sm_bp_check_impl_t* this)
{
	if (this->max_vol >= MAX_CELL_VOLTAGE) {
		bp_notify_line("FAIL: qua ap khi sac (>= %d mV)", MAX_CELL_VOLTAGE);
		bp_notify_cells_over(this, MAX_CELL_VOLTAGE);
	}
	if (this->max_temp >= FAIL_CELL_TEMP) {
		bp_notify_line("FAIL: qua nhiet khi sac (>= %d do C)", FAIL_CELL_TEMP);
		bp_notify_line("Nhiet do lon nhat    : %u do C", (unsigned)this->max_temp);
	}
}

static void sm_bp_charger_process(sm_bp_check_impl_t* this){

	int32_t delta_vol_max = 0;
	int32_t delta_vol_min = 0;

	switch (this->m_charge_state) {
		case SM_BP_CHARGE_IDLE:
			memcpy(this->m_cellVols_pre, this->m_bp_check->m_data.m_cellVols, sizeof(this->m_cellVols_pre));
			elapsed_timer_resetz(&this->m_charger_timeout, TIME_CHARGE_TEST);
			this->m_if->out_charge_finish_fn_t(0);
			this->m_if->out_charge_ctl_fn_t(1);
			this->m_if->out_charge_state_fn_t(1);
			this->m_charge_state = SM_BP_CHARGE_1MIU;
			bp_notify_line("Sac PIN thu trong %lu giay", (unsigned long)(TIME_CHARGE_TEST / 1000));
			break;

		case SM_BP_CHARGE_1MIU:
			if (sm_bp_charge_unsafe(this)) {
				bp_notify_charge_unsafe(this);
				sm_bp_charge_fail(this);
				break;
			}
			if (!elapsed_timer_get_remain(&this->m_charger_timeout)) {
				this->m_if->out_charge_ctl_fn_t(0);
				this->m_if->out_charge_state_fn_t(0);
				elapsed_timer_resetz(&this->m_charger_timeout, TIME_CHARGE_TEST_REST);
				this->m_charge_state = SM_BP_STOP_CHARGE_1MIU;
			}
			break;

		case SM_BP_STOP_CHARGE_1MIU:
			if (!elapsed_timer_get_remain(&this->m_charger_timeout)) {
				this->m_charge_state = SM_BP_CHECK_CHARGE_1MIU;
				bp_notify_line("Kiem tra dien ap cell sau khi sac thu");
			}
			break;

		case SM_BP_CHECK_CHARGE_1MIU:
			diff_min_max(this->m_bp_check->m_data.m_cellVols, this->m_cellVols_pre,
						 &delta_vol_min, &delta_vol_max, CELL_NUMBER);
			if (delta_vol_min > DELTA_VOL_RISE_TEST && this->max_temp < FAIL_CELL_TEMP) {
				elapsed_timer_resetz(&this->m_charger_timeout, TIME_CHARGE_CONTI_DEBOUNCE);
				elapsed_timer_resetz(&this->m_charge_max_timeout, TIME_CHARGE_CONTI_MAX);
				this->m_if->out_charge_ctl_fn_t(1);
				this->m_if->out_charge_state_fn_t(1);
				bp_notify_line("Dien ap cell tang sau khi sac thu");
				bp_notify_line("Muc tang thap nhat   : %ld mV", (long)delta_vol_min);
				bp_notify_line("Sac PIN den nguong an toan %d mV", VOLTAGE_CELL_CHECK_LV2);
				this->m_charge_state = SM_BP_CHARGE_CONTI;
			} else {
				if (delta_vol_min <= DELTA_VOL_RISE_TEST) {
					bp_notify_line("FAIL: cell khong nhan sac (can > %d mV)", DELTA_VOL_RISE_TEST);
					bp_notify_cells_delta(this, DELTA_VOL_RISE_TEST, 0);
				}
				if (this->max_temp >= FAIL_CELL_TEMP) {
					bp_notify_line("FAIL: qua nhiet sau sac thu (>= %d do C)", FAIL_CELL_TEMP);
					bp_notify_line("Nhiet do lon nhat    : %u do C", (unsigned)this->max_temp);
				}
				sm_bp_charge_fail(this);
			}
			break;

		case SM_BP_CHARGE_CONTI:
			if (sm_bp_charge_unsafe(this)) {
				bp_notify_charge_unsafe(this);
				sm_bp_charge_fail(this);
				break;
			}
			if (!elapsed_timer_get_remain(&this->m_charge_max_timeout)) {
				bp_notify_line("FAIL: sac %lu phut chua dat %d mV",
						(unsigned long)(TIME_CHARGE_CONTI_MAX / 60000), VOLTAGE_CELL_CHECK_LV2);
				bp_notify_line("Cell thap nhat       : %u mV", (unsigned)this->min_vol);
				sm_bp_charge_fail(this);
				break;
			}
			if (this->min_vol <= VOLTAGE_CELL_CHECK_LV2) {
				elapsed_timer_resetz(&this->m_charger_timeout, TIME_CHARGE_CONTI_DEBOUNCE);
			}
			if (!elapsed_timer_get_remain(&this->m_charger_timeout)) {
				this->m_if->out_charge_ctl_fn_t(0);
				this->m_stability_recheck = 0;
				elapsed_timer_resetz(&this->m_charger_timeout, TIME_GET_VOL_AFTER_CHAR);
				bp_notify_line("Dien ap cell da sac tren %d mV", VOLTAGE_CELL_CHECK_LV2);
				this->m_charge_state = SM_BP_GET_VOL_AFTER_CHAR;
			}
			break;

		case SM_BP_GET_VOL_AFTER_CHAR:
			if (!elapsed_timer_get_remain(&this->m_charger_timeout)) {
				elapsed_timer_resetz(&this->m_charger_timeout, TIME_STABILITY_WAIT);
				memcpy(this->m_cellVols_pre, this->m_bp_check->m_data.m_cellVols, sizeof(this->m_cellVols_pre));
				this->m_charge_state = SM_BP_STABILITY_WAIT;
				bp_notify_line("Cho %lu giay cho dien ap cell on dinh", (unsigned long)(TIME_STABILITY_WAIT / 1000));
			}
			break;
		case SM_BP_STABILITY_WAIT:
			if (!elapsed_timer_get_remain(&this->m_charger_timeout)) {
				this->m_charge_state = SM_BP_CHECK_VOL;
				bp_notify_line("Kiem tra dien ap cell sau khi on dinh");
			}
			break;

		case SM_BP_CHECK_VOL:

			diff_min_max(this->m_bp_check->m_data.m_cellVols, this->m_cellVols_pre,
						 &delta_vol_min, &delta_vol_max, CELL_NUMBER);
			if (delta_vol_max < DELTA_VOL_STABLE) {
				bp_notify_line("Dien ap cell thay doi < %d mV", DELTA_VOL_STABLE);
				bp_notify_line("Thay doi lon nhat    : %ld mV", (long)delta_vol_max);
				this->m_if->out_charge_state_fn_t(0);
				this->m_if->out_charge_finish_fn_t(1);
				this->m_charge_state = SM_BP_CHARGE_IDLE;
				elapsed_timer_resetz(&this->m_check_vol_timeout, TIME_CHECK_VOL_WAIT);
				this->m_check_state = SM_CHECK_BP_VOLTAGE;
			} else {
				bp_notify_line("FAIL: dien ap cell thay doi >= %d mV", DELTA_VOL_STABLE);
				bp_notify_line("Thay doi lon nhat    : %ld mV", (long)delta_vol_max);
				bp_notify_cells_delta(this, DELTA_VOL_STABLE, 1);
				sm_bp_charge_fail(this);
			}
			break;

		case SM_BP_FAIL:
		default:
			break;
	}
}

sm_bp_check_t* sm_bp_check_init(sm_bp_t* bp, sm_bp_check_if_t *_if, void* drive_notify){

	if (!bp || !_if) return NULL;
	if (!_if->in_start_fn_t
		|| !_if->out_start_state_fn_t
		|| !_if->out_conn_state_fn_t
		|| !_if->out_balance_ctl_fn_t
		|| !_if->out_balance_state_fn_t
		|| !_if->out_cell_fail_fn_t
		|| !_if->out_cell_votage_ok_fn_t
		|| !_if->out_charge_ctl_fn_t
		|| !_if->out_charge_finish_fn_t
		|| !_if->out_charge_state_fn_t) {
		return NULL;
	}

	g_bp_check.m_bp_check = bp;
	g_bp_check.m_if = _if;
	g_bp_check.notify = sm_notify_create(drive_notify);
	sm_bp_check_reset_data(&g_bp_check);
	return &g_bp_check;
}

int32_t sm_bp_check_process(sm_bp_check_t* this){

	if (!this) return -1;
	sm_bp_check_impl_t* impl = _impl(this);

	sm_bp_check_cell_vol(impl);
	sm_bp_check_temp(impl);

	uint8_t raw = (impl->temp_state && impl->voltage_state) ? 1 : 0;

	if (raw == impl->m_connect_state) {
		elapsed_timer_resetz(&impl->m_check_con_timeout,
				raw ? TIME_CON_OFF_DEBOUNCE : TIME_CON_ON_DEBOUNCE);
	} else if (!elapsed_timer_get_remain(&impl->m_check_con_timeout)) {
		impl->m_connect_state = raw;
		elapsed_timer_resetz(&impl->m_check_con_timeout,
				raw ? TIME_CON_OFF_DEBOUNCE : TIME_CON_ON_DEBOUNCE);
		if (raw) {
			impl->m_if->out_conn_state_fn_t(1);
			bp_notify_sep('=');
			bp_notify_line("Da ket noi thanh cong voi pack PIN");
			bp_notify_sep('-');
			bp_notify_line("Dien ap cell lon nhat: %u mV", (unsigned)impl->max_vol);
			bp_notify_line("Dien ap cell nho nhat: %u mV", (unsigned)impl->min_vol);
			bp_notify_line("Do lech dien ap cell : %u mV", (unsigned)impl->delta_vol);
			bp_notify_line("Nhiet do lon nhat    : %u do C", (unsigned)impl->max_temp);
			bp_notify_line("Nhiet do nho nhat    : %u do C", (unsigned)impl->min_temp);
			bp_notify_sep('=');
		} else {
			bp_notify_sep('=');
			bp_notify_line("Mat ket noi voi pack PIN");
			bp_notify_sep('=');
			sm_bp_check_reset_sm(impl);
			sm_bp_check_off_all_if(impl);
		}
	}

	if (!impl->m_connect_state) {
		return -1;
	}

	uint8_t start_st = sm_bp_check_start_state(impl);
	if (impl->m_start_state != start_st) {

		impl->m_start_state = start_st;
		impl->m_if->out_start_state_fn_t(start_st);
		sm_bp_check_clear_process_if(impl);

		if (!start_st) {
			impl->m_check_state = SM_CHECK_BP_IDLE;
			impl->m_charge_state = SM_BP_CHARGE_IDLE;
			bp_notify_line("Qua trinh kiem tra da dung");
		} else {
			bp_notify_sep('-');
			bp_notify_line("Bat dau kiem tra pack PIN");
			impl->m_charge_cycle = 0;
			elapsed_timer_resetz(&impl->m_check_vol_timeout, TIME_CHECK_VOL_WAIT);
			impl->m_check_state = SM_CHECK_BP_VOLTAGE;
			bp_notify_line("Kiem tra dien ap cell PIN");
		}
	}

	switch (impl->m_check_state) {
		case SM_CHECK_BP_IDLE:
			break;

		case SM_CHECK_BP_VOLTAGE:
			if (elapsed_timer_get_remain(&impl->m_check_vol_timeout)) break;

			if (impl->min_vol < VOLTAGE_CELL_CHECK_LV1) {
				if (++impl->m_charge_cycle > MAX_CHARGE_CYCLE) {
					bp_notify_line("FAIL: da sac %d lan, cell van < %d mV", MAX_CHARGE_CYCLE, VOLTAGE_CELL_CHECK_LV1);
					bp_notify_line("Cell thap nhat       : %u mV", (unsigned)impl->min_vol);
					sm_bp_charge_fail(impl);
				} else {
					bp_notify_line("Dien ap cell PIN o muc nguy hiem");
					bp_notify_line("Cell thap nhat       : %u mV (< %d)", (unsigned)impl->min_vol, VOLTAGE_CELL_CHECK_LV1);
					impl->m_charge_state = SM_BP_CHARGE_IDLE;
					impl->m_check_state = SM_BP_CHARGE;
				}
			} else {
				bp_notify_line("Dien ap cell PIN o muc an toan");
				bp_notify_line("Cell thap nhat       : %u mV", (unsigned)impl->min_vol);
				impl->m_if->out_cell_votage_ok_fn_t(1);
				elapsed_timer_resetz(&impl->m_check_balance_timeout, TIME_BALANCE_CHECK_WAIT);
				bp_notify_line("Kiem tra lech ap cell PIN");
				impl->m_check_state = SM_CHECK_BP_BALANCE;
			}
			break;

		case SM_BP_CHARGE:
			sm_bp_charger_process(impl);
			break;

		case SM_CHECK_BP_BALANCE:
			if (elapsed_timer_get_remain(&impl->m_check_balance_timeout)) break;

			if (impl->delta_vol < DELTA_VOLTAGE_CELL_CHECK) {
				bp_notify_line("Do lech dien ap cell : %u mV (< %d)", (unsigned)impl->delta_vol, DELTA_VOLTAGE_CELL_CHECK);
				bp_notify_sep('=');
				bp_notify_line("Pack PIN dam bao an toan");
				bp_notify_line("Ket thuc qua trinh kiem tra");
				bp_notify_sep('=');

				impl->m_if->out_balance_ctl_fn_t(0);
				impl->m_if->out_balance_fn_t(0);
				impl->m_if->out_balance_state_fn_t(1);
				sm_bp_check_finish(impl);
			} else {
				bp_notify_line("Do lech dien ap cell : %u mV (>= %d)", (unsigned)impl->delta_vol, DELTA_VOLTAGE_CELL_CHECK);
				impl->m_if->out_balance_state_fn_t(0);
				impl->m_if->out_balance_ctl_fn_t(1);
				elapsed_timer_resetz(&impl->m_balance_timeout, TIME_BALANCE_STOP_DEBOUNCE);
				impl->m_check_state = SM_BP_BALANCE;
				impl->m_if->out_balance_fn_t(1);
				bp_notify_line("Bat dau qua trinh can bang cell");
			}
			break;

		case SM_BP_BALANCE:

			if (impl->delta_vol >= DELTA_VOLTAGE_BALANCE_STOP) {
				elapsed_timer_resetz(&impl->m_balance_timeout, TIME_BALANCE_STOP_DEBOUNCE);
			} else if (!elapsed_timer_get_remain(&impl->m_balance_timeout)) {
				impl->m_if->out_balance_ctl_fn_t(0);
				impl->m_if->out_balance_fn_t(0);
				elapsed_timer_resetz(&impl->m_check_balance_timeout, TIME_BALANCE_RELAX);
				impl->m_check_state = SM_CHECK_BP_BALANCE;
			}
			break;

		default:
			break;
	}

	return 0;
}
