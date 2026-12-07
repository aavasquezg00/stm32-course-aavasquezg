/*
 * Core/common/ds1307.c
 * Manejo del reloj DS1307. Sus primeros 7 registros guardan segundos, minutos, horas,
 * día de la semana, día, mes y año en formato BCD (cada dígito decimal ocupa 4 bits).
 * El bit 7 del registro de segundos se llama CH: si vale 1, el reloj está detenido.
 */
#include <string.h>
#include "stm32f4xx_hal.h"
#include "ds1307.h"
#include "i2c1_bus.h"

#define DS1307_ADDR     (0x68U << 1)    /* La HAL pide la dirección corrida un bit a la izquierda */
#define REG_SECONDS     0x00U           /* Primer registro de la hora */
#define REG_DOW         0x03U           /* Primer registro de la fecha */
#define I2C_TIMEOUT_MS  50U             /* Tiempo máximo de espera si el RTC no responde */

/* Pasa de BCD a número normal, por ejemplo 0x45 a 45 */
static uint8_t bcd2bin(uint8_t v)
{
    return (uint8_t)(((v >> 4) * 10U) + (v & 0x0FU));
}

/* Pasa de número normal a BCD, por ejemplo 45 a 0x45 */
static uint8_t bin2bcd(uint8_t v)
{
    return (uint8_t)(((v / 10U) << 4) | (v % 10U));
}

/* Calcula el día de la semana con el método de Sakamoto. Devuelve de 1 a 7 (1 es domingo), como lo guarda el DS1307 */
static uint8_t day_of_week(uint16_t year, uint8_t month, uint8_t day)
{
    static const uint8_t t[12] = {0U, 3U, 2U, 5U, 0U, 3U, 5U, 1U, 4U, 6U, 2U, 4U};
    if (month < 3U) {
        year--;
    }
    return (uint8_t)(((year + (year / 4U) - (year / 100U) + (year / 400U) + t[month - 1U] + day) % 7U) + 1U);
}

/* Días que tiene el mes; febrero tiene 29 en años bisiestos */
static uint8_t days_in_month(uint8_t month, uint8_t year)
{
    static const uint8_t days[12] = {31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U};
    if ((month == 2U) && ((year % 4U) == 0U)) {
        return 29U;
    }
    return days[month - 1U];
}

/* Saca la fecha y hora en que se compiló el programa, que vienen como texto ("Dec  6 2026" y "13:45:07") */
static void time_from_compile(ds1307_time_t *t)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *date = __DATE__;
    const char *time = __TIME__;

    t->month = 1U;
    for (uint8_t i = 0U; i < 12U; i++) {
        if (strncmp(date, &months[3U * i], 3U) == 0) {
            t->month = (uint8_t)(i + 1U);
        }
    }
    t->day  = (uint8_t)(((date[4] == ' ') ? 0 : ((date[4] - '0') * 10)) + (date[5] - '0'));
    t->year = (uint8_t)(((date[9] - '0') * 10) + (date[10] - '0'));
    t->hour = (uint8_t)(((time[0] - '0') * 10) + (time[1] - '0'));
    t->min  = (uint8_t)(((time[3] - '0') * 10) + (time[4] - '0'));
    t->sec  = (uint8_t)(((time[6] - '0') * 10) + (time[7] - '0'));
    t->dow  = day_of_week((uint16_t)(2000U + t->year), t->month, t->day);
}

/* Escribe hora y fecha completas de una vez, con CH en 0 para que el reloj corra */
static bool ds1307_write_all(const ds1307_time_t *t)
{
    uint8_t b[7] = {
        (uint8_t)(bin2bcd(t->sec) & 0x7FU),     /* CH en 0 */
        bin2bcd(t->min),
        (uint8_t)(bin2bcd(t->hour) & 0x3FU),    /* Bit 6 en 0 es modo 24 horas */
        t->dow,
        bin2bcd(t->day),
        bin2bcd(t->month),
        bin2bcd(t->year)
    };
    return HAL_I2C_Mem_Write(&hi2c1, DS1307_ADDR, REG_SECONDS, I2C_MEMADD_SIZE_8BIT,
                             b, 7U, I2C_TIMEOUT_MS) == HAL_OK;
}

/* Revisa que el RTC responda y, si estaba detenido, lo arranca con la hora de compilación */
bool ds1307_init(void)
{
    ds1307_time_t t;
    bool halted = false;

    if (!ds1307_read(&t, &halted)) {
        return false;
    }
    /* El reloj solo está detenido la primera vez o si se quitó la batería */
    if (halted) {
        time_from_compile(&t);
        return ds1307_write_all(&t);
    }
    return true;
}

/* Lee los 7 registros y los pasa a números normales. Las máscaras quitan bits que no son parte del dato */
bool ds1307_read(ds1307_time_t *t, bool *halted)
{
    uint8_t b[7];

    if (HAL_I2C_Mem_Read(&hi2c1, DS1307_ADDR, REG_SECONDS, I2C_MEMADD_SIZE_8BIT,
                         b, 7U, I2C_TIMEOUT_MS) != HAL_OK) {
        return false;
    }
    *halted  = ((b[0] & 0x80U) != 0U);
    t->sec   = bcd2bin(b[0] & 0x7FU);
    t->min   = bcd2bin(b[1] & 0x7FU);
    t->hour  = bcd2bin(b[2] & 0x3FU);
    t->dow   = b[3] & 0x07U;
    t->day   = bcd2bin(b[4] & 0x3FU);
    t->month = bcd2bin(b[5] & 0x1FU);
    t->year  = bcd2bin(b[6]);
    return true;
}

/* Cambia solo la hora; rechaza valores fuera de rango */
bool ds1307_set_time(uint8_t h, uint8_t m, uint8_t s)
{
    uint8_t b[3];

    if ((h > 23U) || (m > 59U) || (s > 59U)) {
        return false;
    }
    b[0] = (uint8_t)(bin2bcd(s) & 0x7FU);     /* CH en 0 para que el reloj siga corriendo */
    b[1] = bin2bcd(m);
    b[2] = (uint8_t)(bin2bcd(h) & 0x3FU);     /* Modo 24 horas */
    return HAL_I2C_Mem_Write(&hi2c1, DS1307_ADDR, REG_SECONDS, I2C_MEMADD_SIZE_8BIT,
                             b, 3U, I2C_TIMEOUT_MS) == HAL_OK;
}

/* Cambia solo la fecha; rechaza días que no existen, como el 30 de febrero */
bool ds1307_set_date(uint8_t d, uint8_t mo, uint8_t y)
{
    uint8_t b[4];

    if ((mo < 1U) || (mo > 12U) || (y > 99U) || (d < 1U) || (d > days_in_month(mo, y))) {
        return false;
    }
    b[0] = day_of_week((uint16_t)(2000U + y), mo, d);   /* El día de la semana se calcula solo */
    b[1] = bin2bcd(d);
    b[2] = bin2bcd(mo);
    b[3] = bin2bcd(y);
    return HAL_I2C_Mem_Write(&hi2c1, DS1307_ADDR, REG_DOW, I2C_MEMADD_SIZE_8BIT,
                             b, 4U, I2C_TIMEOUT_MS) == HAL_OK;
}

/* Nombre del día de la semana (sin tildes para que se vea bien en la terminal) */
const char *ds1307_dow_name(uint8_t dow)
{
    static const char *names[8] = {"?", "domingo", "lunes", "martes", "miercoles", "jueves", "viernes", "sabado"};
    return (dow <= 7U) ? names[dow] : names[0];
}
