/*
 * Core/common/app.h
 * Funciones principales del programa, las que llama main.c.
 */
#ifndef APP_H
#define APP_H

#include <stdint.h>

void app_init(void);    /* Se llama una sola vez al encender, después del reloj y del LED de estado */
void app_loop(void);    /* Se repite sin parar dentro del while (1) de main() */

/* Páginas de la pantalla OLED */
#define APP_PAGE_CLOCK  0U      /* Hora y fecha */
#define APP_PAGE_ACC    1U      /* Acelerómetro */
#define APP_PAGE_RGB    2U      /* LED RGB y MCO1 */
#define APP_PAGE_AUTO   0xFFU   /* Cambia sola de página cada 5 segundos (PAGE_PERIOD_MS en app.c) */

void        app_set_page(uint8_t page);     /* Deja fija una página o vuelve al cambio automático */
uint8_t     app_get_page(void);             /* Página elegida actualmente */
const char *app_page_name(uint8_t page);    /* Nombre de la página en texto */

#endif
