/*
 * Core/Src/main.c
 * Examen Taller V. Igual que en la Tarea 3: inicia la HAL, el reloj a 100 MHz
 * y el LED de estado, y el resto del trabajo lo hacen app_init() y app_loop() en Core/App/app.c.
 */
#include "stm32f4xx_hal.h"
#include "system.h"
#include "heartbeat.h"
#include "app.h"

/* Punto de entrada del programa */
int main(void)
{
    /* Paso 1: iniciar la HAL (también arranca el SysTick de 1 ms) */
    HAL_Init();

    /* Paso 2: subir el reloj del micro a 100 MHz */
    SystemClock_Config();

    /* Paso 3: LED de estado en PH1 parpadeando cada 250 ms con TIM2 */
    heartbeat_init(250U);

    /* Paso 4: iniciar la consola serial, MCO1, RTC, pantalla, acelerómetro y LED RGB */
    app_init();

    /* Paso 5: repetir las tareas del programa para siempre */
    while (1) {
        app_loop();
    }
}
