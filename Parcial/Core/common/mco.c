/*
 * Core/common/mco.c
 * Salida de reloj MCO1 en el pin PA8.
 * En el registro RCC_CFGR hay dos campos para MCO1: uno elige qué señal sale
 * (HSI, LSE, HSE o PLL) y el otro entre cuánto se divide (de 1 a 5).
 * HAL_RCC_MCOConfig() escribe esos dos campos y también configura el pin PA8.
 */
#include "stm32f4xx_hal.h"
#include "mco.h"

static mco_src_t mco_src = MCO_SRC_PLL;    /* Señal que está saliendo */
static uint8_t   mco_div = 5U;             /* Divisor actual */
static bool      lse_ok = false;           /* true si el cristal LSE arrancó */

/* Valor que pide la HAL para cada divisor, del 1 al 5 */
static const uint32_t div_table[5] = {
    RCC_MCODIV_1, RCC_MCODIV_2, RCC_MCODIV_3, RCC_MCODIV_4, RCC_MCODIV_5
};

/* Aplica la señal y el divisor guardados */
static void mco_apply(void)
{
    uint32_t source = RCC_MCO1SOURCE_PLLCLK;

    if (mco_src == MCO_SRC_HSI) {
        source = RCC_MCO1SOURCE_HSI;
    } else if (mco_src == MCO_SRC_LSE) {
        source = RCC_MCO1SOURCE_LSE;
    }
    HAL_RCC_MCOConfig(RCC_MCO1, source, div_table[mco_div - 1U]);
}

/* Enciende el cristal LSE y deja MCO1 funcionando desde el arranque */
void mco_init(void)
{
    RCC_OscInitTypeDef osc = {0};

    /* Paso 1: el LSE está en la zona de respaldo del micro, que viene protegida; hay que permitir escribir en ella */
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();

    /* Paso 2: encender el cristal de 32768 Hz sin tocar el PLL, que ya está funcionando */
    osc.OscillatorType = RCC_OSCILLATORTYPE_LSE;
    osc.LSEState       = RCC_LSE_ON;
    osc.PLL.PLLState   = RCC_PLL_NONE;
    lse_ok = (HAL_RCC_OscConfig(&osc) == HAL_OK);   /* El cristal puede tardar hasta 2 segundos en arrancar */

    /* Paso 3: arrancar con PLL entre 5, o sea 20 MHz, que se ve bien en el osciloscopio */
    mco_src = MCO_SRC_PLL;
    mco_div = 5U;
    mco_apply();
}

/* Cambia la señal de MCO1; no deja elegir LSE si el cristal no está funcionando */
bool mco_set_source(mco_src_t src)
{
    if ((src == MCO_SRC_LSE) && !mco_lse_ready()) {
        return false;
    }
    mco_src = src;
    mco_apply();
    return true;
}

/* Cambia el divisor de MCO1 (de 1 a 5) */
bool mco_set_div(uint8_t div)
{
    if ((div < 1U) || (div > 5U)) {
        return false;
    }
    mco_div = div;
    mco_apply();
    return true;
}

/* Señal actual */
mco_src_t mco_get_source(void)
{
    return mco_src;
}

/* Divisor actual */
uint8_t mco_get_div(void)
{
    return mco_div;
}

/* Dice si el cristal LSE está funcionando */
bool mco_lse_ready(void)
{
    /* Se mira la bandera LSERDY cada vez, por si el cristal arrancó tarde */
    lse_ok = (__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) != RESET);
    return lse_ok;
}

/* Nombre de la señal para mostrarlo en la consola y la pantalla */
const char *mco_source_name(mco_src_t src)
{
    switch (src) {
    case MCO_SRC_HSI: return "hsi";
    case MCO_SRC_LSE: return "lse";
    case MCO_SRC_PLL:
    default:          return "pll";
    }
}

/* Frecuencia que debería medirse en PA8: la de la señal entre el divisor */
uint32_t mco_output_hz(void)
{
    uint32_t base = HAL_RCC_GetSysClockFreq();      /* El PLL es el reloj del sistema, 100 MHz */

    if (mco_src == MCO_SRC_HSI) {
        base = HSI_VALUE;
    } else if (mco_src == MCO_SRC_LSE) {
        base = LSE_VALUE;
    }
    return base / mco_div;
}
