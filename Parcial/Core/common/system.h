/*
 * Core/common/system.h
 * Configuración del reloj del sistema y manejo de errores graves.
 */
#ifndef SYSTEM_H
#define SYSTEM_H

void SystemClock_Config(void);  /* Deja el procesador a 100 MHz usando el PLL */
void Error_Handler(void);       /* Si algo falla al iniciar, apaga las interrupciones y se queda quieto */

#endif
