/*
 * Core/App/app.c
 * Programa principal del examen de Taller V. Aquí están:
 *   La consola de comandos por USART2, que recibe y envía con DMA (igual que en la Tarea 3).
 *   La pantalla OLED, que muestra el reloj, el acelerómetro y el LED RGB.
 *   La lectura del acelerómetro cada vez que avisa por INT1.
 *   El envío por partes de la tabla de la captura de 512 mediciones.
 * El LED de estado no está aquí: lo maneja heartbeat.c con TIM2.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "system.h"
#include "cmd_parser.h"
#include "commands.h"
#include "i2c1_bus.h"
#include "oled.h"
#include "ds1307.h"
#include "mco.h"
#include "adxl345.h"
#include "rgb_breath.h"
#include "acc_capture.h"
#include "acc_graph.h"

#define RX_BLOCK_SIZE       32U     /* Tamaño de cada uno de los dos bloques de recepción */
#define TX_BUF_SIZE         2048U   /* Tamaño de la cola de salida */
#define LINE_MAX_LEN        63U     /* Letras máximas de una línea de comando */
#define REPLY_SIZE          2048U   /* Tamaño de la respuesta; el texto de help es el más largo */

#define DISPLAY_PERIOD_MS   250U    /* Cada cuánto se redibuja la pantalla */
#define GRAPH_PERIOD_MS     100U    /* En la página de la gráfica se redibuja más seguido para que se mueva fluido */
#define PAGE_PERIOD_MS      5000U   /* Cada cuánto cambia de página la pantalla */
#define PAGE_COUNT          3U      /* Páginas: reloj, acelerómetro y LED RGB */
#define DUMP_LINE_MAX       48U     /* Largo máximo de una fila de la tabla */

/* Cada uno de los dos bloques de recepción que se van turnando */
typedef struct {
    uint8_t           data[RX_BLOCK_SIZE];  /* Bytes recibidos por el DMA */
    volatile uint16_t size;                 /* Cantidad de bytes válidos en este bloque */
    volatile bool     ready;                /* true cuando está lleno y listo para leer */
} rx_block_t;

static rx_block_t rx_block[2];                  /* Los dos bloques, 0 y 1 */
static volatile uint8_t  rx_dma_index = 0U;     /* Bloque que está llenando el DMA ahora */
static volatile bool     rx_paused = false;     /* true si los dos bloques estaban llenos y el DMA tuvo que parar */
static volatile uint32_t rx_pause_count = 0U;   /* Cuántas veces paró el DMA */

static UART_HandleTypeDef huart2;               /* Datos de la USART2 */
static DMA_HandleTypeDef  hdma_usart2_rx;       /* DMA de recepción */
static DMA_HandleTypeDef  hdma_usart2_tx;       /* DMA de envío */
static volatile uint32_t  rx_error_count = 0U;  /* Cuántos errores de UART hubo */
static volatile uint32_t  rx_last_error = 0U;   /* Código del último error */

/* Dos buffers de salida: mientras el DMA manda tx_dma_buf, el programa sigue escribiendo en tx_fill */
static uint8_t  tx_fill[TX_BUF_SIZE];
static uint16_t tx_fill_len = 0U;               /* Bytes que hay en tx_fill */
static uint8_t  tx_dma_buf[TX_BUF_SIZE];
static volatile bool tx_busy = false;           /* true mientras el DMA está enviando */

static char     line[LINE_MAX_LEN + 1U];        /* Línea que se está escribiendo */
static uint16_t line_len = 0U;                  /* Letras que lleva la línea */
static bool     line_too_long = false;          /* true si se pasó del largo máximo */

static bool oled_ok = false;                    /* true si la pantalla respondió al iniciar */
static bool force_redraw = false;                      /* Redibujar ya, sin esperar los 250 ms */
static volatile uint8_t page_select = APP_PAGE_AUTO;   /* Página fija elegida con el comando page */

static void uart2_init(void);
static void uart2_start_rx(void);
static void uart2_send_bytes(const uint8_t *data, uint16_t length);
static void uart2_send_text(const char *text);
static void uart2_flush(void);
static void line_add_byte(uint8_t new_byte);
static void line_execute(void);
static void uart_rx_task(void);
static void accel_task(void);
static void display_task(void);
static void dump_task(void);

/* Inicia todo y avisa por la consola qué respondió y qué no */
void app_init(void)
{
    char msg[96];

    /* Paso 1: la consola va primero para poder avisar cómo salió lo demás */
    uart2_init();
    uart2_send_text("\r\nExamen Taller V - consola lista (type help)\r\n");

    /* Paso 2: LED RGB y MCO1 (encender el cristal LSE puede tardar 1 o 2 segundos) */
    rgb_breath_init();
    mco_init();
    (void)snprintf(msg, sizeof msg, "mco1: PA8 -> %s / %u = %lu Hz, lse %s\r\n",
                   mco_source_name(mco_get_source()), (unsigned)mco_get_div(),
                   (unsigned long)mco_output_hz(), mco_lse_ready() ? "ready" : "NOT ready");
    uart2_send_text(msg);

    /* Paso 3: bus I2C1, pantalla y RTC */
    i2c1_bus_init();
    oled_ok = oled_init();
    uart2_send_text(oled_ok ? "oled: ok\r\n" : "oled: NOT responding (I2C1 PB6/PB7)\r\n");
    uart2_send_text(ds1307_init() ? "rtc: ok\r\n" : "rtc: NOT responding (I2C1 PB6/PB7)\r\n");

    /* Paso 4: acelerómetro; si no responde, el LED respira en rojo para avisar */
    if (adxl345_init()) {
        uart2_send_text("acc: ADXL345 ok\r\n");
    } else {
        rgb_breath_set_color(255U, 0U, 0U);
        uart2_send_text("acc: ADXL345 NOT responding (I2C2 PB10/PB9)\r\n");
    }

    uart2_send_text("> ");
    uart2_start_rx();
}

/* Bucle principal: atiende la consola, lee el acelerómetro, dibuja la pantalla,
 * manda la tabla si la pidieron y envía por DMA lo que haya en la cola de salida */
void app_loop(void)
{
    uart_rx_task();
    accel_task();
    display_task();
    dump_task();
    uart2_flush();
}

/* Tareas del bucle principal */

/* Lee el bloque que el DMA ya llenó y avisa si hubo errores en la UART */
static void uart_rx_task(void)
{
    static uint8_t  read_index = 0U;
    static uint32_t reported_errors = 0U;
    static uint32_t reported_pauses = 0U;
    char msg[64];

    /* Paso 1: si el bloque que toca leer está listo, pasar sus bytes a la línea */
    if (rx_block[read_index].ready) {
        bool restart_aux;

        for (uint16_t i = 0U; i < rx_block[read_index].size; i++) {
            line_add_byte(rx_block[read_index].data[i]);
        }

        /* Liberar el bloque con las interrupciones apagadas para que el DMA no lo toque a la vez */
        __disable_irq();
        rx_block[read_index].ready = false;
        restart_aux = rx_paused;
        rx_paused = false;
        __enable_irq();

        /* Si el DMA había parado porque los dos bloques estaban llenos, arrancarlo de nuevo */
        if (restart_aux) {
            rx_dma_index = read_index;
            uart2_start_rx();
        }
        /* La próxima vez toca leer el otro bloque */
        read_index = (uint8_t)(1U - read_index);
    }

    /* Paso 2: avisar en la consola si hubo errores o si el DMA tuvo que parar */
    if (rx_error_count != reported_errors) {
        reported_errors = rx_error_count;
        line_len = 0U;                  /* Lo que se llevaba escrito pudo llegar dañado, se borra */
        line_too_long = false;
        (void)snprintf(msg, sizeof msg, "\r\n[uart error 0x%02lX, reception restarted]\r\n",
                       (unsigned long)rx_last_error);
        uart2_send_text(msg);
    }
    if (rx_pause_count != reported_pauses) {
        reported_pauses = rx_pause_count;
        uart2_send_text("\r\n[reception paused: both blocks busy, data lost]\r\n");
    }
}

/* Cuando INT1 avisa, lee todas las mediciones del FIFO y se las pasa al LED RGB y a la captura */
static void accel_task(void)
{
    adxl345_data_t acc;

    if (!adxl345_is_ok() || !adxl345_data_ready()) {
        return;
    }
    uint8_t pending = adxl345_fifo_count();
    for (uint8_t i = 0U; i < pending; i++) {
        if (adxl345_read(&acc)) {
            rgb_motion_update(acc.x_mg, acc.y_mg, acc.z_mg);
            acc_capture_add(acc.x_mg, acc.y_mg, acc.z_mg);   /* Solo guarda si hay una captura en curso */
            acc_graph_add(acc.x_mg, acc.y_mg, acc.z_mg);     /* Datos para la gráfica de la pantalla */
        }
    }
}

/* Dibuja la página que toca cada 250 ms. Cambia sola cada PAGE_PERIOD_MS o queda fija con el comando page */
static void display_task(void)
{
    static uint32_t last_draw_ms = 0U;
    char l[24];

    /* Durante la captura no se dibuja, para que nada atrase la lectura del sensor */
    if (!oled_ok || acc_capture_busy()) {
        return;
    }

    /* Si no hay página fija, se calcula cuál toca según el tiempo */
    uint32_t now = HAL_GetTick();
    uint32_t page = page_select;
    if (page >= PAGE_COUNT) {
        page = (now / PAGE_PERIOD_MS) % PAGE_COUNT;
    }

    /* La gráfica se redibuja cada 100 ms y las otras páginas cada 250 ms */
    uint32_t period = (page == APP_PAGE_ACC) ? GRAPH_PERIOD_MS : DISPLAY_PERIOD_MS;
    if (!force_redraw && ((now - last_draw_ms) < period)) {
        return;
    }
    force_redraw = false;
    last_draw_ms = now;

    oled_clear();
    if (page == 0U) {
        /* Página 0: hora grande, fecha y día de la semana */
        ds1307_time_t t;
        bool halted;
        if (ds1307_read(&t, &halted)) {
            (void)snprintf(l, sizeof l, "%02u:%02u:%02u", t.hour, t.min, t.sec);
            oled_text(16, 8, l, 2);
            (void)snprintf(l, sizeof l, "%02u/%02u/20%02u", t.day, t.month, t.year);
            oled_text(34, 34, l, 1);
            oled_text(34, 46, ds1307_dow_name(t.dow), 1);
            if (halted) {
                oled_text(0, 56, "RTC DETENIDO", 1);
            }
        } else {
            oled_text(10, 28, "RTC ERROR", 2);
        }
    } else if (page == 1U) {
        /* Página 1: valores de los tres ejes, frecuencia y la gráfica de los últimos 2.4 s */
        adxl345_data_t a;
        if (adxl345_get_last(&a)) {
            (void)snprintf(l, sizeof l, "X%+05ld Y%+05ld Z%+05ld", (long)a.x_mg, (long)a.y_mg, (long)a.z_mg);
            oled_text(0, 0, l, 1);
            acc_graph_draw(9);
        } else {
            oled_text(0, 28, "SIN SENSOR", 2);
        }
    } else {
        /* Página 2: modo y color del LED RGB, y la señal de MCO1 */
        uint8_t r, g, b;
        rgb_get_color(&r, &g, &b);
        oled_text(0, 0, "LED RGB", 1);
        (void)snprintf(l, sizeof l, "MODO: %s", rgb_mode_name(rgb_get_mode()));
        oled_text(0, 16, l, 1);
        (void)snprintf(l, sizeof l, "R:%3u G:%3u B:%3u", r, g, b);
        oled_text(0, 32, l, 1);
        (void)snprintf(l, sizeof l, "MCO1: %s /%u", mco_source_name(mco_get_source()), (unsigned)mco_get_div());
        oled_text(0, 54, l, 1);
    }
    oled_update();
}

/* Deja fija una página o vuelve al cambio automático, y redibuja enseguida */
void app_set_page(uint8_t page)
{
    page_select = (page < PAGE_COUNT) ? page : APP_PAGE_AUTO;
    force_redraw = true;
}

/* Página elegida actualmente */
uint8_t app_get_page(void)
{
    return page_select;
}

/* Nombre de la página para el comando page */
const char *app_page_name(uint8_t page)
{
    switch (page) {
    case APP_PAGE_CLOCK: return "clock";
    case APP_PAGE_ACC:   return "acc";
    case APP_PAGE_RGB:   return "rgb";
    default:             return "auto";
    }
}

/* Manda la tabla de la captura por partes. La tabla ocupa unos 12 KB y la cola de salida
 * solo 2 KB, así que en cada vuelta se agregan las filas que quepan mientras el DMA va enviando */
static void dump_task(void)
{
    char row[DUMP_LINE_MAX];

    while ((TX_BUF_SIZE - tx_fill_len) >= DUMP_LINE_MAX) {
        if (!acc_capture_dump_line(row, sizeof row)) {
            return;
        }
        uart2_send_text(row);
    }
}

/* Interrupciones de la consola */

/* Interrupción de USART2: línea en silencio (IDLE), errores y fin de envío */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

/* Interrupción del DMA de recepción */
void DMA1_Stream5_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);
}

/* Interrupción del DMA de envío */
void DMA1_Stream6_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_tx);
}

/* HAL_UART_Init llama esta función para preparar todo lo que usa la USART2:
 * relojes, pines PA2 y PA3, los dos DMA y las interrupciones */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio = {0};

    if (huart->Instance != USART2) {
        return;
    }

    /* Paso 1: relojes de USART2, puerto A y DMA1 */
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();

    /* Paso 2: pines PA2 (TX) y PA3 (RX) en función alterna AF7 */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* Paso 3a: DMA de recepción, DMA1 Stream 5 canal 4 según la tabla del manual */
    hdma_usart2_rx.Instance                 = DMA1_Stream5;
    hdma_usart2_rx.Init.Channel             = DMA_CHANNEL_4;
    hdma_usart2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_usart2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_usart2_rx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_usart2_rx.Init.Mode                = DMA_NORMAL;
    hdma_usart2_rx.Init.Priority            = DMA_PRIORITY_HIGH;
    hdma_usart2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx);

    /* Paso 3b: DMA de envío, DMA1 Stream 6 canal 4 */
    hdma_usart2_tx.Instance                 = DMA1_Stream6;
    hdma_usart2_tx.Init.Channel             = DMA_CHANNEL_4;
    hdma_usart2_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    hdma_usart2_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_usart2_tx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_usart2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart2_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_usart2_tx.Init.Mode                = DMA_NORMAL;
    hdma_usart2_tx.Init.Priority            = DMA_PRIORITY_LOW;
    hdma_usart2_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_usart2_tx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmatx, hdma_usart2_tx);

    /* Paso 4: activar las interrupciones de los dos DMA y de la USART2 */
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    HAL_NVIC_SetPriority(DMA1_Stream6_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn);
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}

/* La HAL llama esta función cuando la línea queda en silencio (IDLE) o el bloque se llena.
 * Marca el bloque como listo y, si el otro está libre, sigue recibiendo ahí */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if ((huart->Instance == USART2) &&
        (HAL_UARTEx_GetRxEventType(huart) != HAL_UART_RXEVENT_HT)) {
        uint8_t filled_index = rx_dma_index;
        uint8_t other_index  = (uint8_t)(1U - filled_index);

        rx_block[filled_index].size  = Size;
        rx_block[filled_index].ready = true;
        if (!rx_block[other_index].ready) {
            /* El otro bloque está libre, seguir recibiendo ahí */
            rx_dma_index = other_index;
            uart2_start_rx();
        } else {
            /* Los dos están llenos, el DMA para hasta que se lea uno */
            rx_paused = true;
            rx_pause_count++;
        }
    }
}

/* La HAL llama esta función cuando termina de enviar; el DMA queda libre */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        tx_busy = false;
    }
}

/* La HAL llama esta función si hay un error en la UART; se cuenta y se vuelve a recibir */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        rx_last_error = HAL_UART_GetError(huart);
        rx_error_count++;
        if (huart->gState == HAL_UART_STATE_READY) {
            tx_busy = false;
        }
        if (!rx_paused) {
            uart2_start_rx();
        }
    }
}

/* Funciones de la consola */

/* Configura la USART2 a 115200 baudios, 8 bits, sin paridad, 1 bit de parada */
static void uart2_init(void)
{
    huart2.Instance          = USART2;
    huart2.Init.BaudRate     = 115200U;
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;
    huart2.Init.StopBits     = UART_STOPBITS_1;
    huart2.Init.Parity       = UART_PARITY_NONE;
    huart2.Init.Mode         = UART_MODE_TX_RX;
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart2) != HAL_OK) {
        Error_Handler();
    }
}

/* Arranca la recepción por DMA en el bloque que toca, sin el aviso de mitad de bloque */
static void uart2_start_rx(void)
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_block[rx_dma_index].data,
                                     RX_BLOCK_SIZE) == HAL_OK) {
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT);
    }
}

/* Agrega bytes a la cola de salida sin esperar; si no caben, se pierden */
static void uart2_send_bytes(const uint8_t *data, uint16_t length)
{
    if (length > (TX_BUF_SIZE - tx_fill_len)) {
        return;
    }
    memcpy(&tx_fill[tx_fill_len], data, length);
    tx_fill_len = (uint16_t)(tx_fill_len + length);
}

/* Agrega un texto a la cola de salida */
static void uart2_send_text(const char *text)
{
    uart2_send_bytes((const uint8_t *)text, (uint16_t)strlen(text));
}

/* Si el DMA está libre y hay algo en la cola, lo copia a tx_dma_buf y lo manda */
static void uart2_flush(void)
{
    if ((!tx_busy) && (tx_fill_len > 0U)) {
        memcpy(tx_dma_buf, tx_fill, tx_fill_len);
        tx_busy = true;                 /* Se marca antes por si el envío termina muy rápido */
        if (HAL_UART_Transmit_DMA(&huart2, tx_dma_buf, tx_fill_len) == HAL_OK) {
            tx_fill_len = 0U;
        } else {
            tx_busy = false;
        }
    }
}

/* Agrega una tecla a la línea, la devuelve para que se vea en la terminal y con Enter ejecuta el comando */
static void line_add_byte(uint8_t new_byte)
{
    static uint8_t previous_byte = 0U;

    /* Si llega \r y luego \n, se cuenta como un solo Enter */
    if ((new_byte == '\n') && (previous_byte == '\r')) {
        previous_byte = new_byte;
        return;
    }
    previous_byte = new_byte;

    if ((new_byte == '\r') || (new_byte == '\n')) {
        uart2_send_text("\r\n");
        line_execute();
        if (!acc_capture_dumping()) {
            uart2_send_text("> ");      /* Si se está mandando la tabla, el > sale al final */
        }
    } else if ((new_byte == 0x08U) || (new_byte == 0x7FU)) {
        /* Retroceso: borrar la última letra de la línea y de la pantalla de la terminal */
        if (line_len > 0U) {
            line_len--;
            uart2_send_text("\b \b");
        }
    } else if (line_len < LINE_MAX_LEN) {
        line[line_len] = (char)new_byte;
        line_len++;
        uart2_send_bytes(&new_byte, 1U);
    } else {
        line_too_long = true;
    }
}

/* Separa la línea en palabras, ejecuta el comando, manda la respuesta y deja la línea vacía */
static void line_execute(void)
{
    cmd_t cmd;
    static char reply[REPLY_SIZE];      /* static porque es grande y no conviene ponerla en la pila */

    if (line_too_long) {
        uart2_send_text("error: line too long\r\n");
    } else {
        line[line_len] = '\0';
        if (cmd_parse(line, &cmd)) {
            commands_execute(&cmd, reply, sizeof reply);
            uart2_send_text(reply);
            uart2_send_text("\r\n");
        }
    }
    line_len = 0U;
    line_too_long = false;
}
