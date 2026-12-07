/*
 * Core/common/acc_graph.h
 * Gráfica del acelerómetro para la pantalla OLED, como un osciloscopio pequeño.
 * Muestra la frecuencia medida cada segundo y los últimos 2.4 segundos
 * de cada eje sin la gravedad.
 */
#ifndef ACC_GRAPH_H
#define ACC_GRAPH_H

#include <stdint.h>

void acc_graph_add(int32_t x_mg, int32_t y_mg, int32_t z_mg);   /* Recibe cada medición del acelerómetro */
void acc_graph_draw(int top);                                    /* Dibuja la frecuencia y las tres franjas desde la fila top */

#endif
