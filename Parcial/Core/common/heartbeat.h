/*
 * Core/common/heartbeat.h
 * LED de estado (PH1) que parpadea con TIM2 para mostrar que el programa sigue vivo.
 */
#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdint.h>

void     heartbeat_init(uint32_t toggle_ms);         /* Configura TIM2 y arranca el parpadeo */

#endif
