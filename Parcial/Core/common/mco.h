/*
 * Core/common/mco.h
 * Salida de reloj MCO1 en PA8 (pin D7) para ver con el osciloscopio
 * las señales internas del micro: HSI, LSE o PLL, divididas entre 1 y 5.
 */
#ifndef MCO_H
#define MCO_H

#include <stdbool.h>
#include <stdint.h>

/* Señales que se pueden sacar por MCO1 */
typedef enum {
    MCO_SRC_HSI,    /* Oscilador interno de 16 MHz */
    MCO_SRC_LSE,    /* Cristal externo de 32768 Hz (X2 de la Nucleo) */
    MCO_SRC_PLL     /* Salida del PLL, 100 MHz */
} mco_src_t;

void        mco_init(void);                 /* Enciende el LSE y deja MCO1 sacando PLL / 5 = 20 MHz */
bool        mco_set_source(mco_src_t src);  /* Cambia la señal; false si se pide LSE y el cristal no arrancó */
bool        mco_set_div(uint8_t div);       /* Cambia el divisor (1 a 5); false si está fuera de rango */
mco_src_t   mco_get_source(void);           /* Señal actual */
uint8_t     mco_get_div(void);              /* Divisor actual */
bool        mco_lse_ready(void);            /* true si el cristal LSE está funcionando */
const char *mco_source_name(mco_src_t src); /* Nombre de la señal en texto */
uint32_t    mco_output_hz(void);            /* Frecuencia que debería verse en PA8 */

#endif
