#ifndef GTS2_OS_UPDATE_H
#define GTS2_OS_UPDATE_H

#include <stdint.h>
#include "update_format.h"

void update_init(void);           /* console commands */
void update_start(void);          /* timers: trial confirmation, watchdog (after the scheduler starts) */
void update_ui_alive(void);       /* the UI task answers the watchdog ping */
int update_running_from_slot(void);
const char *update_state_name(uint32_t s);
const char *update_result_name(uint32_t r);

#endif
