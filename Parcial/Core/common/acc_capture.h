/*
 * Core/common/acc_capture.h
 * Captura de 512 mediciones por eje del acelerómetro (punto 6 del examen).
 * Las mediciones llegan a 800 Hz, avisadas por la interrupción INT1 del sensor.
 */
#ifndef ACC_CAPTURE_H
#define ACC_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACC_CAPTURE_LEN     512U    /* Mediciones por eje */

void     acc_capture_start(void);                    /* Borra la captura anterior y empieza una nueva */
void     acc_capture_add(int32_t x_mg, int32_t y_mg, int32_t z_mg); /* Guarda una medición si hay captura en curso */
bool     acc_capture_busy(void);                     /* true mientras se llenan los arreglos */
bool     acc_capture_done(void);                     /* true cuando los tres arreglos están llenos */
uint16_t acc_capture_count(void);                    /* Cuántas mediciones van guardadas */

bool     acc_capture_dumping(void);                  /* true mientras se está enviando la tabla */
bool     acc_capture_dump_start(void);               /* Prepara el envío de la tabla; false si no hay captura completa */
bool     acc_capture_dump_line(char *buf, size_t size); /* Escribe la siguiente línea de la tabla; false cuando ya terminó */

#endif
