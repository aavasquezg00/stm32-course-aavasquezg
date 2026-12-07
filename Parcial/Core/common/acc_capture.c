/*
 * Core/common/acc_capture.c
 * Guarda 512 mediciones seguidas de cada eje del acelerómetro y después las entrega
 * línea por línea para mandarlas por la consola como una tabla (n, tiempo, x, y, z).
 *
 * Los arreglos son int16_t porque el sensor, con rango de 8 g, da como mucho 8000 mg
 * hacia cada lado, y un int16_t llega hasta 32767. Con int32_t se gastaría el doble
 * de memoria (6 KB en vez de 3 KB) sin ganar nada.
 *
 * El ritmo lo pone el sensor: mide 800 veces por segundo con su propio reloj y avisa
 * por INT1. Como las mediciones esperan en su FIFO, quedan separadas siempre 1.25 ms
 * aunque el bucle principal se demore en leerlas.
 */
#include <stdio.h>
#include "acc_capture.h"
#include "adxl345.h"

/* Un arreglo por eje, como pide el examen */
static int16_t acc_x[ACC_CAPTURE_LEN];
static int16_t acc_y[ACC_CAPTURE_LEN];
static int16_t acc_z[ACC_CAPTURE_LEN];

static uint16_t sample_count = 0U;      /* Mediciones guardadas */
static bool     capturing = false;      /* true mientras se llenan los arreglos */
static bool     complete = false;       /* true cuando los tres arreglos están llenos */
static int32_t  dump_index = -1;        /* Línea de la tabla que sigue: -1 es el encabezado, 0 a 511 las filas y 512 el final */
static bool     dumping = false;        /* true mientras se manda la tabla */

/* Recorta el valor para que quepa en un int16_t */
static int16_t to_i16(int32_t v)
{
    if (v > INT16_MAX) {
        return INT16_MAX;
    }
    if (v < INT16_MIN) {
        return INT16_MIN;
    }
    return (int16_t)v;
}

/* Empieza una captura nueva desde cero */
void acc_capture_start(void)
{
    sample_count = 0U;
    complete = false;
    dumping = false;
    capturing = true;
}

/* Guarda una medición; cuando llega a 512 termina la captura */
void acc_capture_add(int32_t x_mg, int32_t y_mg, int32_t z_mg)
{
    if (!capturing) {
        return;
    }
    acc_x[sample_count] = to_i16(x_mg);
    acc_y[sample_count] = to_i16(y_mg);
    acc_z[sample_count] = to_i16(z_mg);
    sample_count++;
    if (sample_count >= ACC_CAPTURE_LEN) {
        capturing = false;
        complete = true;
    }
}

/* Dice si hay una captura en curso */
bool acc_capture_busy(void)
{
    return capturing;
}

/* Dice si ya hay una captura completa */
bool acc_capture_done(void)
{
    return complete;
}

/* Cuántas mediciones van guardadas */
uint16_t acc_capture_count(void)
{
    return sample_count;
}

/* Dice si se está mandando la tabla */
bool acc_capture_dumping(void)
{
    return dumping;
}

/* Prepara el envío de la tabla desde el encabezado; solo si hay captura completa */
bool acc_capture_dump_start(void)
{
    if (!complete) {
        return false;
    }
    dump_index = -1;
    dumping = true;
    return true;
}

/* Escribe en buf la siguiente línea de la tabla. Devuelve false cuando ya no hay más */
bool acc_capture_dump_line(char *buf, size_t size)
{
    if (!dumping) {
        return false;
    }

    if (dump_index < 0) {
        /* Paso 1: encabezado con el nombre de cada columna */
        (void)snprintf(buf, size, "n,t_ms,x_mg,y_mg,z_mg\r\n");
    } else if (dump_index < (int32_t)ACC_CAPTURE_LEN) {
        /* Paso 2: una fila por medición; el tiempo es n por 1.25 ms */
        uint32_t t_us = ((uint32_t)dump_index * 1000000U) / ADXL345_RATE_HZ;
        (void)snprintf(buf, size, "%ld,%lu.%02lu,%d,%d,%d\r\n",
                       (long)dump_index,
                       (unsigned long)(t_us / 1000U), (unsigned long)((t_us % 1000U) / 10U),
                       acc_x[dump_index], acc_y[dump_index], acc_z[dump_index]);
    } else {
        /* Paso 3: línea final y de nuevo el prompt */
        (void)snprintf(buf, size, "# fin: %u muestras por eje a %u Hz\r\n> ",
                       (unsigned)ACC_CAPTURE_LEN, (unsigned)ADXL345_RATE_HZ);
        dumping = false;
        return true;
    }
    dump_index++;
    return true;
}
