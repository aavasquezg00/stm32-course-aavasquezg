/*
 * Core/common/system.c
 * Reloj del sistema a 100 MHz usando el PLL, y la función que detiene todo si algo falla.
 */
#include "stm32f4xx_hal.h"
#include "system.h"

/*
 * Deja el micro trabajando a 100 MHz. Las cuentas son:
 *   16 MHz del HSI entre 8 (PLLM) da 2 MHz, que es lo que entra al PLL.
 *   2 MHz por 100 (PLLN) da 200 MHz dentro del PLL.
 *   200 MHz entre 2 (PLLP) da los 100 MHz del sistema, el máximo de este micro.
 * El bus APB1 queda en 50 MHz porque ese es su límite; AHB y APB2 quedan en 100 MHz.
 */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    /* Paso 1: para ir a 100 MHz el regulador interno tiene que estar en escala 1 */
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    /* Paso 2: encender el HSI y el PLL con los valores de arriba */
    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
    RCC_OscInitStruct.PLL.PLLM            = 8U;
    RCC_OscInitStruct.PLL.PLLN            = 100U;
    RCC_OscInitStruct.PLL.PLLP            = RCC_PLLP_DIV2;
    RCC_OscInitStruct.PLL.PLLQ            = 4U;     /* Salida para USB, no se usa */
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        Error_Handler();
    }

    /* Paso 3: usar el PLL como reloj principal y repartirlo a los buses */
    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK |
                                       RCC_CLOCKTYPE_HCLK   |
                                       RCC_CLOCKTYPE_PCLK1  |
                                       RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;   /* AHB a 100 MHz */
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;     /* APB1 a 50 MHz (sus timers reciben 100 MHz) */
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;     /* APB2 a 100 MHz */

    /* La memoria Flash es más lenta que el procesador: a 100 MHz necesita 3 ciclos de espera */
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK) {
        Error_Handler();
    }
}

/* Se llama cuando falla una inicialización importante */
void Error_Handler(void)
{
    /* Sin interrupciones el LED de estado deja de parpadear y así se nota el fallo */
    __disable_irq();
    while (1) {
        /* Se queda aquí para poder revisarlo con el depurador */
    }
}
