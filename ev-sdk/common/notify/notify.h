/*
 * notify.h
 *
 *  Created on: 11 Jun 2026
 *      Author: My PC
 */

#ifndef NOTIFY_NOTIFY_H_
#define NOTIFY_NOTIFY_H_
#ifdef __cplusplus
extern "C"{
#endif
#include "sm_types.h"
#include "sm_hal.h"

typedef struct notify{
    sm_hal_uart_t   *m_uart;
    uint8_t            *m_slot_index;
    uint8_t            *m_slot_num;
} notify_t;

notify_t* sm_notify_create (sm_hal_uart_t *driver);
int32_t sm_notify_set_para(uint8_t *_slot_index, uint8_t *_slot_num);
int32_t sm_notify_send(char* s);
int32_t sm_notify_send_with_slot(char* s);
#ifdef __cplusplus
};
#endif
#endif /* NOTIFY_NOTIFY_H_ */
