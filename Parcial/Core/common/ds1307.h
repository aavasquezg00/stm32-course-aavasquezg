/*
 * Core/common/ds1307.h
 * Reloj de tiempo real DS1307 por I2C1 (dirección 0x68), con batería de respaldo.
 */
#ifndef DS1307_H
#define DS1307_H

#include <stdbool.h>
#include <stdint.h>

/* Hora y fecha ya convertidas a números normales */
typedef struct {
    uint8_t sec;    /* Segundos, de 0 a 59 */
    uint8_t min;    /* Minutos, de 0 a 59 */
    uint8_t hour;   /* Hora, de 0 a 23 */
    uint8_t dow;    /* Día de la semana, de 1 a 7 (1 es domingo) */
    uint8_t day;    /* Día del mes, de 1 a 31 */
    uint8_t month;  /* Mes, de 1 a 12 */
    uint8_t year;   /* Año sin el 20, de 0 a 99 */
} ds1307_time_t;

bool        ds1307_init(void);                              /* Si el reloj estaba detenido, lo pone en marcha con la hora de compilación */
bool        ds1307_read(ds1307_time_t *t, bool *halted);    /* Lee hora y fecha; halted indica si el reloj está detenido */
bool        ds1307_set_time(uint8_t h, uint8_t m, uint8_t s); /* Cambia la hora */
bool        ds1307_set_date(uint8_t d, uint8_t mo, uint8_t y); /* Cambia la fecha y calcula el día de la semana */
const char *ds1307_dow_name(uint8_t dow);                   /* Nombre del día de la semana */

#endif
