/*
 * Core/common/adxl345.h
 * Acelerómetro ADXL345 (módulo GY-291) por I2C2.
 * Pines: SCL en PB10 (AF4), SDA en PB9 (AF9) e INT1 en PD2.
 * INT1 avisa cuando el sensor ya juntó 16 mediciones en su memoria interna (FIFO).
 */
#ifndef ADXL345_H
#define ADXL345_H

#include <stdbool.h>
#include <stdint.h>

#define ADXL345_RATE_HZ     800U    /* Mediciones por segundo que hace el sensor */

/* Una medición de los tres ejes en miligravedades (1000 mg = 1 g) */
typedef struct {
    int32_t x_mg;
    int32_t y_mg;
    int32_t z_mg;
} adxl345_data_t;

bool adxl345_init(void);                      /* Configura el sensor; false si no responde */
bool adxl345_data_ready(void);                /* true si INT1 avisó que hay mediciones para leer */
uint8_t adxl345_fifo_count(void);             /* Cuántas mediciones hay guardadas en el FIFO (hasta 32) */
bool adxl345_read(adxl345_data_t *out);       /* Saca la medición más vieja del FIFO */
bool adxl345_is_ok(void);                     /* true si el sensor respondió al iniciar */
bool adxl345_get_last(adxl345_data_t *out);   /* Última medición leída; false si todavía no hay */
uint32_t adxl345_get_rate(void);              /* Mediciones leídas en el último segundo */

#endif
