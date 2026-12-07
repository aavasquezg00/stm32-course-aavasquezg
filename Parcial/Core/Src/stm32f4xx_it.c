/*
 * Core/Src/stm32f4xx_it.c
 * Aquí solo está la interrupción del SysTick, que lleva la cuenta de milisegundos de la HAL.
 * Las demás interrupciones están en el archivo de su periférico:
 *   TIM2_IRQHandler en heartbeat.c (LED de estado)
 *   TIM3_IRQHandler en rgb_breath.c (brillo del LED RGB)
 *   EXTI2_IRQHandler en adxl345.c (aviso INT1 del acelerómetro)
 *   USART2_IRQHandler, DMA1_Stream5_IRQHandler y DMA1_Stream6_IRQHandler en app.c (consola serial)
 */

#include "stm32f4xx_hal.h"

/* Se ejecuta cada 1 ms y suma uno al contador que usan HAL_GetTick() y HAL_Delay() */
void SysTick_Handler(void)
{
    HAL_IncTick();
}
