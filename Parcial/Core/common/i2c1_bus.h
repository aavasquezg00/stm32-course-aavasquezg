/*
 * Core/common/i2c1_bus.h
 * Bus I2C1 que comparten el RTC DS1307 (dirección 0x68) y la pantalla OLED SH1106 (dirección 0x3C).
 * Pines: SCL en PB6 y SDA en PB7, los dos en AF4.
 */
#ifndef I2C1_BUS_H
#define I2C1_BUS_H

#include "stm32f4xx_hal.h"

extern I2C_HandleTypeDef hi2c1;     /* Lo usan ds1307.c y oled.c */

void i2c1_bus_init(void);           /* Destraba el bus si hace falta y configura I2C1 a 400 kHz */

#endif
