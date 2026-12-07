/*
 * Core/common/i2c1_bus.c
 * Bus I2C1 en PB6 (SCL) y PB7 (SDA), compartido por el RTC y la pantalla.
 */
#include "stm32f4xx_hal.h"
#include "i2c1_bus.h"
#include "system.h"

I2C_HandleTypeDef hi2c1;    /* Es global porque lo usan ds1307.c y oled.c */

/*
 * Si el micro se reinicia a mitad de una lectura, el RTC o la pantalla pueden quedarse
 * con SDA en bajo y trabar el bus. Para soltarlo se dan 9 pulsos de reloj a mano,
 * así el dispositivo termina su byte, y después se manda un STOP.
 */
static void i2c1_bus_clear(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin   = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6 | GPIO_PIN_7, GPIO_PIN_SET);

    /* Paso 1: 9 pulsos en SCL */
    for (uint8_t i = 0U; i < 9U; i++) {
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET);
        HAL_Delay(1U);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET);
        HAL_Delay(1U);
    }

    /* Paso 2: STOP, que es subir SDA mientras SCL está en alto */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET);
    HAL_Delay(1U);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET);
    HAL_Delay(1U);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET);
    HAL_Delay(1U);
}

/* Destraba el bus y configura I2C1 */
void i2c1_bus_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* Paso 1: liberar el bus por si quedó trabado */
    i2c1_bus_clear();

    /* Paso 2: PB6 y PB7 como pines de I2C1, en open-drain como pide el bus I2C */
    __HAL_RCC_I2C1_CLK_ENABLE();
    gpio.Pin       = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode      = GPIO_MODE_AF_OD;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF4_I2C1;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* Paso 3: I2C1 a 400 kHz para que la pantalla se refresque rápido */
    hi2c1.Instance             = I2C1;
    hi2c1.Init.ClockSpeed      = 400000U;
    hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;
    hi2c1.Init.OwnAddress1     = 0U;
    hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
    hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(&hi2c1) != HAL_OK) {
        Error_Handler();
    }
}
