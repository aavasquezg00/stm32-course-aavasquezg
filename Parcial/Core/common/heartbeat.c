/*
 * Core/common/heartbeat.c
 * LED de estado (blinky) manejado solo por TIM2 y su interrupción.
 * El LED externo está en PH1, como en la Tarea 1. El LED verde de la Nucleo (LD2, PA5)
 * parpadea igual, para verlo aunque PH1 no esté conectado.
 */
#include "stm32f4xx_hal.h"
#include "heartbeat.h"
#include "system.h"

#define HB_TIM          TIM2
#define HB_TICK_HZ      10000U          /* El contador avanza 10000 veces por segundo */
#define HB_LED_PORT     GPIOH
#define HB_LED_PIN      GPIO_PIN_1      /* LED de estado externo en PH1 */
#define HB_LD2_MIRROR   1U              /* En 1 también parpadea LD2; en 0 solo PH1 */
#define HB_LD2_PORT     GPIOA
#define HB_LD2_PIN      GPIO_PIN_5      /* LED verde LD2 de la Nucleo */

static TIM_HandleTypeDef htim_hb;       /* Datos del timer, solo se usan en este archivo */

/* Calcula el reloj que le llega a TIM2 desde el bus APB1 */
static uint32_t hb_timer_clock_hz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    /* Si APB1 está dividido, el micro le da el doble de reloj a sus timers */
    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {
        return pclk1;
    }
    return 2U * pclk1;
}

/* Configura el pin del LED y TIM2 para que el LED cambie cada toggle_ms */
void heartbeat_init(uint32_t toggle_ms)
{
    GPIO_InitTypeDef gpio = {0};

    /* Paso 1: encender el reloj del puerto H, del puerto A y de TIM2 */
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();

    /* Paso 2: PH1 como salida, empezando apagado.
     * PH1 normalmente es para el cristal HSE, pero aquí no se usa porque el reloj sale del HSI */
    gpio.Pin   = HB_LED_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_WritePin(HB_LED_PORT, HB_LED_PIN, GPIO_PIN_RESET);
    HAL_GPIO_Init(HB_LED_PORT, &gpio);

#if HB_LD2_MIRROR
    /* Paso 2b: PA5 (LD2) igual que PH1 */
    gpio.Pin = HB_LD2_PIN;
    HAL_GPIO_WritePin(HB_LD2_PORT, HB_LD2_PIN, GPIO_PIN_RESET);
    HAL_GPIO_Init(HB_LD2_PORT, &gpio);
#endif

    /* Paso 3: el prescaler deja el conteo en 10000 por segundo y el periodo hace que salte cada toggle_ms */
    htim_hb.Instance           = HB_TIM;
    htim_hb.Init.Prescaler     = (hb_timer_clock_hz() / HB_TICK_HZ) - 1U;
    htim_hb.Init.CounterMode   = TIM_COUNTERMODE_UP;
    htim_hb.Init.Period        = (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U;
    htim_hb.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim_hb.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_Base_Init(&htim_hb) != HAL_OK) {
        Error_Handler();
    }

    /* Paso 4: activar la interrupción de TIM2 (prioridad 3, menos importante que la UART) y arrancar */
    HAL_NVIC_SetPriority(TIM2_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(TIM2_IRQn);
    if (HAL_TIM_Base_Start_IT(&htim_hb) != HAL_OK) {
        Error_Handler();
    }
}

/* Interrupción de TIM2: se la pasa a la HAL */
void TIM2_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim_hb);
}

/* La HAL llama esta función cada vez que TIM2 termina su conteo */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == HB_TIM) {
        HAL_GPIO_TogglePin(HB_LED_PORT, HB_LED_PIN);    /* Prende o apaga PH1 */
#if HB_LD2_MIRROR
        HAL_GPIO_TogglePin(HB_LD2_PORT, HB_LD2_PIN);    /* Y LD2 al mismo tiempo */
#endif
    }
}
