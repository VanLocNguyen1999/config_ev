/*
 * notify.c
 *
 *  Created on: Dec 10, 2026
 *      Author: vanlo
 */
/*
 * notify.c
 *
 *  Created on: 11 Jun 2026
 *      Author: My PC
 */
#include "notify.h"
#include "stdio.h"
static notify_t g_notify = {

                                    .m_uart = NULL,
                                    .m_slot_index = NULL,
                                    .m_slot_num = NULL
};
notify_t* sm_notify_create (sm_hal_uart_t *driver){

    if(!driver) return NULL;
    g_notify.m_uart = driver;
    return &g_notify;
}
int32_t sm_notify_set_para(uint8_t *_slot_index, uint8_t *_slot_num){

    if(!_slot_index || !_slot_num) return -1;
    g_notify.m_slot_num = _slot_num;
    g_notify.m_slot_index = _slot_index;
    return 0;
}
int32_t sm_notify_send(char* s) {
    if (!s) return -1;

    return sm_hal_uart_write(g_notify.m_uart, (uint8_t*)s, (uint32_t)strlen(s));
}

int32_t sm_notify_send_with_slot(char* s){

    if (!s) return -1;
    char buf[64] = {0};
    int32_t slot_index = (!g_notify.m_slot_index)? 0 : *g_notify.m_slot_index;
    int32_t slot_num =  (!g_notify.m_slot_num)? 0 : *g_notify.m_slot_num;;
    snprintf (buf, sizeof(buf), "[Slot: %d/%d]: ", (int)slot_index, (int)slot_num);
    sm_notify_send(buf);
    return sm_notify_send(s);
}


