/*
 * Core/common/oled.c
 * Manejo de la pantalla OLED SH1106. La memoria de la pantalla está dividida en 8 páginas;
 * cada página son 8 filas de alto y 128 columnas, y cada byte es una columna de 8 puntos.
 */
#include <string.h>
#include "stm32f4xx_hal.h"
#include "oled.h"
#include "i2c1_bus.h"

#define OLED_WIDTH      128
#define OLED_HEIGHT     64
#define OLED_PAGES      8U
#define COL_OFF         2U      /* El SH1106 tiene 132 columnas y las 128 visibles empiezan en la 2; con 0 se cortaba la primera letra */
#define I2C_TIMEOUT_MS  50U     /* Tiempo máximo de espera si la pantalla no responde */

static uint16_t oled_addr = (0x3CU << 1);      /* Dirección I2C, se confirma en oled_init() */
static uint8_t  fb[OLED_WIDTH * OLED_PAGES];    /* Copia de la pantalla en RAM: un bit por punto, 1024 bytes */

/* Letras de 5 columnas por 7 filas, desde el espacio hasta la Z. Las minúsculas se dibujan como mayúsculas. El bit 0 es la fila de arriba */
static const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, {0x14,0x7F,0x14,0x7F,0x14}, /*   ! " # */
    {0x00,0x00,0x00,0x00,0x00}, {0x23,0x13,0x08,0x64,0x62}, {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x07,0x00,0x00}, /* $ % & ' */
    {0x00,0x1C,0x22,0x41,0x00}, {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08}, /* ( ) * + */
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, {0x20,0x10,0x08,0x04,0x02}, /* , - . / */
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, /* 0 1 2 3 */
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, /* 4 5 6 7 */
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00}, /* 8 9 : ; */
    {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14}, {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, /* < = > ? */
    {0x00,0x00,0x00,0x00,0x00}, {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22}, /* @ A B C */
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, {0x3E,0x41,0x49,0x49,0x7A}, /* D E F G */
    {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, /* H I J K */
    {0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E}, /* L M N O */
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, {0x46,0x49,0x49,0x49,0x31}, /* P Q R S */
    {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, /* T U V W */
    {0x63,0x14,0x08,0x14,0x63}, {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43},                              /* X Y Z */
};

#define FONT_FIRST  ' '     /* Primer caracter de la tabla */
#define FONT_LAST   'Z'     /* Último caracter de la tabla */

/* Manda un comando a la pantalla (el 0x00 indica que lo que sigue es un comando) */
static void oled_cmd(uint8_t c)
{
    (void)HAL_I2C_Mem_Write(&hi2c1, oled_addr, 0x00U, I2C_MEMADD_SIZE_8BIT, &c, 1U, I2C_TIMEOUT_MS);
}

/* Busca la pantalla, la configura y la deja en blanco */
bool oled_init(void)
{
    /* Comandos de arranque de la pantalla de 128x64 */
    static const uint8_t seq[] = {
        0xAE,               /* Pantalla apagada mientras se configura */
        0xD5, 0x80,         /* Frecuencia del oscilador interno */
        0xA8, 0x3F,         /* 64 filas */
        0xD3, 0x00,         /* Sin desplazamiento vertical */
        0x40,               /* Primera fila = 0 */
        0x8D, 0x14,         /* Encender la bomba de carga (genera el voltaje del panel) */
        0xA1, 0xC8,         /* Voltear columnas y filas para que el texto salga derecho */
        0xDA, 0x12,         /* Distribución de los pines COM */
        0x81, 0xCF,         /* Contraste */
        0xD9, 0xF1,         /* Tiempo de precarga */
        0xDB, 0x40,         /* Nivel VCOMH */
        0xA4, 0xA6,         /* Mostrar la RAM, sin invertir colores */
        0xAF                /* Pantalla encendida */
    };

    /* Paso 1: buscar la pantalla en sus dos direcciones posibles */
    if (HAL_I2C_IsDeviceReady(&hi2c1, (0x3CU << 1), 3U, I2C_TIMEOUT_MS) == HAL_OK) {
        oled_addr = (0x3CU << 1);
    } else if (HAL_I2C_IsDeviceReady(&hi2c1, (0x3DU << 1), 3U, I2C_TIMEOUT_MS) == HAL_OK) {
        oled_addr = (0x3DU << 1);
    } else {
        return false;
    }

    /* Paso 2: enviar la configuración y dejar la pantalla en blanco */
    for (uint32_t i = 0U; i < sizeof seq; i++) {
        oled_cmd(seq[i]);
    }
    oled_clear();
    oled_update();
    return true;
}

/* Borra el buffer en RAM */
void oled_clear(void)
{
    memset(fb, 0, sizeof fb);
}

/* Enciende un punto en el buffer; si está fuera de la pantalla no hace nada */
void oled_pixel(int x, int y)
{
    if ((x < 0) || (x >= OLED_WIDTH) || (y < 0) || (y >= OLED_HEIGHT)) {
        return;
    }
    fb[((y / 8) * OLED_WIDTH) + x] |= (uint8_t)(1U << (y % 8));
}

/* Dibuja una línea vertical en la columna x, desde la fila y0 hasta la y1 */
void oled_vline(int x, int y0, int y1)
{
    if (y0 > y1) {
        int t = y0;
        y0 = y1;
        y1 = t;
    }
    for (int y = y0; y <= y1; y++) {
        oled_pixel(x, y);
    }
}

/* Dibuja un texto en el buffer empezando en x, y. Con scale 2 cada letra sale el doble de grande */
void oled_text(int x, int y, const char *s, int scale)
{
    while (*s != '\0') {
        char c = *s++;
        if ((c >= 'a') && (c <= 'z')) {
            c = (char)(c - ('a' - 'A'));
        }
        if ((c < FONT_FIRST) || (c > FONT_LAST)) {
            c = ' ';
        }
        const uint8_t *g = font5x7[c - FONT_FIRST];

        /* Cada columna de la letra es un byte; por cada bit en 1 se pinta un cuadrito de scale por scale puntos */
        for (int col = 0; col < 5; col++) {
            for (int row = 0; row < 7; row++) {
                if ((g[col] & (1U << row)) != 0U) {
                    for (int dx = 0; dx < scale; dx++) {
                        for (int dy = 0; dy < scale; dy++) {
                            oled_pixel(x + (col * scale) + dx, y + (row * scale) + dy);
                        }
                    }
                }
            }
        }
        x += 6 * scale;     /* 5 columnas de la letra y 1 de espacio */
    }
}

/* Manda el buffer a la pantalla, una página a la vez */
void oled_update(void)
{
    for (uint8_t p = 0U; p < OLED_PAGES; p++) {
        oled_cmd((uint8_t)(0xB0U + p));                 /* Elegir la página */
        oled_cmd((uint8_t)(COL_OFF & 0x0FU));           /* Columna inicial, 4 bits bajos */
        oled_cmd((uint8_t)(0x10U | (COL_OFF >> 4)));    /* Columna inicial, 4 bits altos */
        (void)HAL_I2C_Mem_Write(&hi2c1, oled_addr, 0x40U, I2C_MEMADD_SIZE_8BIT,
                                &fb[p * OLED_WIDTH], OLED_WIDTH, 100U);
    }
}
