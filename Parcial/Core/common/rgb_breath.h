/*
 * Core/common/rgb_breath.h
 * LED RGB que "respira": el brillo sube y baja despacio todo el tiempo.
 * Pines: rojo en PC6 (TIM3 canal 1), verde en PC8 (TIM3 canal 3) y azul en PA11 (TIM1 canal 4).
 * Según el modo, el color y el brillo también cambian con el acelerómetro.
 */
#ifndef RGB_BREATH_H
#define RGB_BREATH_H

#include <stdbool.h>
#include <stdint.h>

/* Modos del LED (comando rgbmode) */
typedef enum {
    RGB_MODE_MOTION,    /* Respira y, al mover la placa, se pone del color del eje que se movió */
    RGB_MODE_BREATH,    /* Solo respira */
    RGB_MODE_TILT,      /* El color depende de hacia dónde se inclina la placa */
    RGB_MODE_VIBE,      /* El brillo depende de qué tan fuerte vibra la placa */
    RGB_MODE_SOLID,     /* Color fijo al máximo brillo */
    RGB_MODE_OFF        /* Apagado */
} rgb_mode_t;

void rgb_breath_init(void);                                 /* Configura los PWM y arranca la respiración */
void rgb_breath_set_color(uint8_t r, uint8_t g, uint8_t b); /* Color de reposo, de 0 a 255 por color */
void rgb_set_mode(rgb_mode_t mode);                         /* Cambia el modo */
rgb_mode_t rgb_get_mode(void);                              /* Modo actual */
void rgb_get_color(uint8_t *r, uint8_t *g, uint8_t *b);     /* Color de reposo actual */
const char *rgb_mode_name(rgb_mode_t mode);                 /* Nombre del modo en texto */
void rgb_motion_update(int32_t x_mg, int32_t y_mg, int32_t z_mg); /* Recibe cada medición del acelerómetro */

#endif
