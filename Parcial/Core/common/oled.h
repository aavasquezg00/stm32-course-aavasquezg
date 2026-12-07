/*
 * Core/common/oled.h
 * Pantalla OLED SH1106 de 128x64 por I2C1 (dirección 0x3C o 0x3D).
 * Primero se dibuja en un buffer en RAM y luego oled_update() lo manda completo a la pantalla.
 */
#ifndef OLED_H
#define OLED_H

#include <stdbool.h>
#include <stdint.h>

bool oled_init(void);                                       /* Devuelve false si la pantalla no responde */
void oled_clear(void);                                      /* Borra el buffer en RAM, no la pantalla */
void oled_pixel(int x, int y);                              /* Enciende un punto */
void oled_vline(int x, int y0, int y1);                     /* Línea vertical de y0 a y1 */
void oled_text(int x, int y, const char *s, int scale);     /* Escribe texto en la posición x, y; scale agranda la letra */
void oled_update(void);                                     /* Manda el buffer a la pantalla (tarda unos 25 ms) */

#endif
