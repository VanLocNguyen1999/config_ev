/*
 * sm_bp_check.h
 *
 *  Created on: Dec 8, 2026
 *      Author: vanlo
 */

#ifndef SM_BP_CHECK_H_
#define SM_BP_CHECK_H_
#include "sm_bp.h"

typedef void sm_bp_check_t;

typedef struct {

    int32_t (*in_start_fn_t)();
    int32_t (*out_start_state_fn_t)(uint8_t);
    int32_t (*out_conn_state_fn_t)(uint8_t);
    int32_t (*out_cell_fail_fn_t)(uint8_t);
    int32_t (*out_cell_votage_ok_fn_t)(uint8_t);

    int32_t (*out_balance_state_fn_t)(uint8_t);
    int32_t (*out_balance_fn_t)(uint8_t);
    int32_t (*out_balance_ctl_fn_t)(uint8_t);
    int32_t (*out_charge_state_fn_t)(uint8_t);
    int32_t (*out_charge_finish_fn_t)(uint8_t);
    int32_t (*out_charge_ctl_fn_t)(uint8_t);
} sm_bp_check_if_t;
sm_bp_check_t* sm_bp_check_init(sm_bp_t* bp, sm_bp_check_if_t *_if, void* drive_notify);
int32_t sm_bp_check_process(sm_bp_check_t* _this);
#endif /* SM_BP_CHECK_H_ */
