//
// Created by vnbk on 24/05/2024.
//
#include "sm_logger.h"
#include "sm_pmu_app.h"
#include "sm_sv_pms.h"
#include "sm_pmu_stm.h"
#include "sm_pmu_co.c"
#include "sm_pmu_co_sdo.h"
#include "sm_pmu_bpm_handle.h"
#include "sm_pmu_flash_config.h"
#include "sm_core_sch.h"
#include "sm_ev_mc_module.h"
#include "sm_ev_pmu_module.h"
#include "sm_bsp_pmu.h"
#include "sm_ev_data.h"

#define TAG "SM_PMU_APP"

#define _impl(x) ((sm_pmu_app_t*)x)

#define	ERR_NONE					0
#define	OVER_VOLTAGE_CHARGER		04
#define	ERR_PMU_POWER_LIMIT_1		30
#define	ERR_PMU_POWER_LIMIT_2		31

static uint8_t g_software_version[4] = {0, 0, 2, 0x00};

static sm_pmu_app_t g_pmu_app_default = {
        .m_sch_task = NULL,
        .m_co = NULL,
        .m_co_interface = NULL,
        .m_bp_service = NULL,
        .m_sw_version = g_software_version,
        .m_driver = {
                .m_nodeid_controller = NULL,
        },
};

sm_pmu_app_t* g_pmu_app = NULL;

void sm_co_if_proc(void* _arg){
    if(!_arg){
        return;
    }
    sm_co_if_process(_impl(_arg)->m_co_interface);
}
void sm_bp_service_proc(void *_arg) {
	if (!_arg) {
		return;
	}
	sm_sv_bp_process(_impl(_arg)->m_bp_service);
}
static void sm_pmu_system_reset(void *_arg){
    if(!_arg && _impl(_arg)->m_system_reboot_request.m_reboot){
        if(!elapsed_timer_get_remain(&_impl(_arg)->m_system_reboot_request.m_time)){
        	sm_pmu_bsp_reboot();
        }
    }
}

static int32_t sm_pmu_co_create(sm_pmu_app_t* _this){
    if(!sm_bsp_pmu_get_can_port()){
        LOG_ERR(TAG, "CanBus could NOT created");
        return -1;
    }

    _this->m_co_interface = sm_co_if_create_default(0,
                                                    NULL,
                                                    0,
                                                    sm_bsp_pmu_get_can_port());

    /// Create CanOpen Core
    _this->m_co = sm_co_create(2, true, _this->m_co_interface);
//    sm_co_set_self_version(_this->m_co, _this->m_sw_version);

//    sm_pmu_co_sdo_setting();

    return 0;
}
static sm_bp_check_if_t g_bp_check_if = {

		.in_start_fn_t = sm_bsp_pmu_get_start_input,
		.out_balance_ctl_fn_t = sm_bsp_pmu_set_balance,
		.out_balance_state_fn_t = sm_bsp_pmu_set_balance_state,
		.out_balance_fn_t = sm_bsp_pmu_set_balance_proc,
		.out_cell_fail_fn_t =  sm_bsp_pmu_set_cell_fail,
		.out_cell_votage_ok_fn_t = sm_bsp_pmu_set_cell_votage_ok,
		.out_charge_ctl_fn_t = sm_bsp_pmu_set_charge,
		.out_charge_finish_fn_t = sm_bsp_pmu_set_charge_finish,
		.out_charge_state_fn_t = sm_bsp_pmu_set_charge_state,
		.out_conn_state_fn_t = sm_bsp_pmu_set_connect_state,
		.out_start_state_fn_t = sm_bsp_pmu_set_start_state
};
static int32_t sm_bpm_service_create(sm_pmu_app_t* _this){
    sm_bp_node_id_controller_t* node_id_controller = sm_pmu_get_node_id_if();
    if(!node_id_controller){
        LOG_ERR(TAG, "Node ID controller could NOT initialized");
        return -1;
    }
    _this->m_driver.m_nodeid_controller = node_id_controller;
    sm_hal_uart_t* uart_notify = sm_bsp_pmu_get_uart_port();
    sm_sv_bp_t* bpm = sm_sv_bp_create(SM_BP_NUMBER_DEFAULT, _this->m_co, true, _this->m_driver.m_nodeid_controller, &g_bp_check_if,uart_notify);
    if(!bpm){
        return -1;
    }

    _this->m_bp_service = bpm;
    return 0;
}

static int32_t sm_sch_task_create(sm_pmu_app_t* _this){
    _this->m_sch_task = sm_sch_create_default();


    if(_this->m_bp_service){
        sm_sch_start_task(_this->m_sch_task, 0, SM_SCH_REPEAT_FOREVER, sm_bp_service_proc, _this);
    }

	sm_sch_start_task(_this->m_sch_task, 0,SM_SCH_REPEAT_FOREVER, sm_pmu_system_reset, _this);
    return 0;
}

sm_pmu_app_t* sm_pmu_app_create(){
    LOG_INF(TAG, "PMU Application start initializing........");
    sm_pmu_app_t* pmu_app = &g_pmu_app_default;

    g_pmu_app = &g_pmu_app_default;

    if(sm_pmu_co_create(pmu_app) < 0){
        LOG_ERR(TAG, "CanOpen PMU initialized FAILURE");
        return NULL;
    }
    if(sm_bpm_service_create(pmu_app) < 0){
        LOG_ERR(TAG, "BPM service initialized FAILURE");
        return NULL;
    }
    sm_sch_task_create(pmu_app);

    LOG_INF(TAG, "PMU Application start SUCCESS !!!");
    return pmu_app;
}

int32_t sm_pmu_app_process(sm_pmu_app_t* _app){
    sm_pmu_app_t* pmu_app = _app;

    if(pmu_app){
        sm_sch_process(pmu_app->m_sch_task);
    }
    return 0;
}
