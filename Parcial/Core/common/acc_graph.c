/*
 * Core/common/acc_graph.c
 * Gráfica y frecuencia del acelerómetro para la pantalla OLED.
 *
 * Gráfica: cada columna junta 16 mediciones (20 ms a 800 Hz) y guarda el valor más bajo
 * y el más alto. Al dibujarla se hace una rayita vertical entre los dos: si la placa se
 * mueve despacio se ve una línea que sube y baja, y si vibra la rayita se hace más alta.
 * A cada eje se le resta la gravedad para que quede centrado en su franja, y el ruido
 * del sensor estando quieta se quita con un margen (NOISE_MARGIN_MG).
 *
 * Frecuencia: se mide en ventanas de 1 segundo (800 mediciones). Se elige el eje que más
 * vibró (el de mayor diferencia entre su valor más alto y el más bajo) y se cuenta cuántas
 * veces su señal cruza hacia arriba: ciclos entre el primer y el último cruce, divididos
 * entre el tiempo que pasó.
 */
#include <stdbool.h>
#include <stdio.h>
#include "acc_graph.h"
#include "adxl345.h"
#include "oled.h"

#define GRAPH_COLS          120U    /* Columnas de la gráfica: 120 x 20 ms = 2.4 s */
#define SAMPLES_PER_COL     16U     /* Mediciones que junta cada columna */
#define BASE_FILTER_DIV     512     /* Filtro lento que sigue la gravedad, unos 0.6 s */
#define STRIP_HEIGHT        16      /* Alto de la franja de cada eje en puntos */
#define STRIP_HALF          7       /* Puntos desde el centro hasta el borde de la franja */
#define GRAPH_X0            8       /* Columna de la pantalla donde empieza la gráfica */
#define NOISE_MARGIN_MG     60      /* Lo que esté entre -60 y 60 mg es ruido y se dibuja como cero */
#define MIN_SCALE_MG        150     /* Escala mínima, para que un movimiento pequeño no llene la franja */

#define WINDOW_SAMPLES      ADXL345_RATE_HZ /* Ventana de 1 segundo para medir la frecuencia */
#define FREQ_MIN_PP_MG      100     /* Vibración mínima de pico a pico para medir frecuencia; menos es ruido */
#define MIN_HYST_MG         30      /* Banda mínima de histéresis, un poco más que el ruido */

static int16_t col_min[3][GRAPH_COLS];  /* Valor más bajo de cada columna, por eje */
static int16_t col_max[3][GRAPH_COLS];  /* Valor más alto de cada columna, por eje */
static uint8_t col_next = 0U;           /* Columna que se va a escribir */
static uint8_t col_filled = 0U;         /* Columnas que ya tienen datos */

static int32_t base[3];                 /* Gravedad de cada eje (multiplicada por BASE_FILTER_DIV) */
static bool    base_ready = false;      /* false hasta la primera medición */
static int32_t cur_min[3];              /* Mínimo de la columna que se está juntando */
static int32_t cur_max[3];              /* Máximo de la columna que se está juntando */
static uint8_t cur_count = 0U;          /* Mediciones que lleva la columna actual */

/* Datos de la ventana de 1 segundo, por eje */
static int32_t  win_min[3];             /* Valor más bajo de la ventana */
static int32_t  win_max[3];             /* Valor más alto de la ventana */
static int32_t  hyst[3] = {MIN_HYST_MG, MIN_HYST_MG, MIN_HYST_MG}; /* Banda de histéresis, sale de la ventana anterior */
static bool     was_low[3];             /* true si la señal ya bajó de la banda */
static uint16_t rises[3];               /* Subidas contadas en la ventana */
static uint16_t first_rise[3];          /* Medición de la primera subida */
static uint16_t last_rise[3];           /* Medición de la última subida */
static uint16_t win_count = 0U;         /* Mediciones que lleva la ventana */

static uint32_t freq_x10 = 0U;          /* Última frecuencia medida, en Hz por 10 (503 es 50.3 Hz) */
static bool     freq_ok = false;        /* false si no hubo vibración clara */
static char     freq_axis = 'z';        /* Eje en el que se midió la frecuencia */

/* Recorta un valor para que quepa en un int16_t */
static int16_t to_i16(int32_t v)
{
    if (v > INT16_MAX) {
        return INT16_MAX;
    }
    if (v < INT16_MIN) {
        return INT16_MIN;
    }
    return (int16_t)v;
}

/* Cuenta las subidas de un eje y guarda su mínimo y máximo de la ventana */
static void window_add(uint8_t a, int32_t d)
{
    if ((win_count == 0U) || (d < win_min[a])) {
        win_min[a] = d;
    }
    if ((win_count == 0U) || (d > win_max[a])) {
        win_max[a] = d;
    }

    /* La señal tiene que bajar de -hyst y luego subir de +hyst para contar una subida;
     * así el ruido cerca del cero no cuenta como cruce */
    if (d < -hyst[a]) {
        was_low[a] = true;
    } else if ((d > hyst[a]) && was_low[a]) {
        was_low[a] = false;
        if (rises[a] == 0U) {
            first_rise[a] = win_count;
        }
        last_rise[a] = win_count;
        rises[a]++;
    }
}

/* Al terminar la ventana de 1 segundo: elige el eje que más vibró y calcula su frecuencia */
static void window_end(void)
{
    /* Paso 1: el eje con más diferencia entre el valor más alto y el más bajo */
    uint8_t best = 0U;
    for (uint8_t a = 1U; a < 3U; a++) {
        if ((win_max[a] - win_min[a]) > (win_max[best] - win_min[best])) {
            best = a;
        }
    }
    int32_t pp = win_max[best] - win_min[best];
    freq_axis  = (char)('x' + best);

    /* Paso 2: frecuencia = ciclos / tiempo. Hace falta vibración clara y al menos dos subidas */
    if ((pp >= FREQ_MIN_PP_MG) && (rises[best] >= 2U) && (last_rise[best] > first_rise[best])) {
        freq_x10 = ((uint32_t)(rises[best] - 1U) * ADXL345_RATE_HZ * 10U) /
                   (uint32_t)(last_rise[best] - first_rise[best]);
        freq_ok = true;
    } else {
        freq_ok = false;
    }

    /* Paso 3: la banda de la próxima ventana es la cuarta parte de esta vibración */
    for (uint8_t a = 0U; a < 3U; a++) {
        int32_t h = (win_max[a] - win_min[a]) / 4;
        hyst[a] = (h > MIN_HYST_MG) ? h : MIN_HYST_MG;
        rises[a] = 0U;
    }
    win_count = 0U;
}

/* Recibe cada medición: le quita la gravedad, la suma a la gráfica y a la ventana de frecuencia */
void acc_graph_add(int32_t x_mg, int32_t y_mg, int32_t z_mg)
{
    int32_t v[3] = {x_mg, y_mg, z_mg};

    /* Paso 1: con la primera medición se arranca el filtro de la gravedad */
    if (!base_ready) {
        for (uint8_t a = 0U; a < 3U; a++) {
            base[a] = v[a] * BASE_FILTER_DIV;
        }
        base_ready = true;
    }

    for (uint8_t a = 0U; a < 3U; a++) {
        /* Paso 2: seguir la gravedad despacio y restarla */
        base[a] += v[a] - (base[a] / BASE_FILTER_DIV);
        int32_t d = v[a] - (base[a] / BASE_FILTER_DIV);

        /* Paso 3: mínimo y máximo de la columna actual de la gráfica */
        if ((cur_count == 0U) || (d < cur_min[a])) {
            cur_min[a] = d;
        }
        if ((cur_count == 0U) || (d > cur_max[a])) {
            cur_max[a] = d;
        }

        /* Paso 4: datos para la frecuencia */
        window_add(a, d);
    }

    /* Paso 5: cuando la columna junta sus 16 mediciones, se guarda y se empieza otra */
    cur_count++;
    if (cur_count >= SAMPLES_PER_COL) {
        for (uint8_t a = 0U; a < 3U; a++) {
            col_min[a][col_next] = to_i16(cur_min[a]);
            col_max[a][col_next] = to_i16(cur_max[a]);
        }
        col_next = (uint8_t)((col_next + 1U) % GRAPH_COLS);
        if (col_filled < GRAPH_COLS) {
            col_filled++;
        }
        cur_count = 0U;
    }

    /* Paso 6: cada 800 mediciones (1 segundo) se calcula la frecuencia */
    win_count++;
    if (win_count >= WINDOW_SAMPLES) {
        window_end();
    }
}

/* Quita el margen de ruido: dentro del margen da 0 y afuera se le resta el margen,
 * así la gráfica sube desde cero sin saltos */
static int32_t remove_noise(int32_t mg)
{
    if (mg > NOISE_MARGIN_MG) {
        return mg - NOISE_MARGIN_MG;
    }
    if (mg < -NOISE_MARGIN_MG) {
        return mg + NOISE_MARGIN_MG;
    }
    return 0;
}

/* Pasa un valor en mg a la fila de la pantalla dentro de la franja */
static int to_row(int32_t mg, int center, int32_t scale)
{
    int32_t r = center - ((remove_noise(mg) * STRIP_HALF) / scale);
    if (r < (center - STRIP_HALF)) {
        r = center - STRIP_HALF;
    }
    if (r > (center + STRIP_HALF)) {
        r = center + STRIP_HALF;
    }
    return (int)r;
}

/* Dibuja la línea de frecuencia y debajo una franja por eje con la gráfica */
void acc_graph_draw(int top)
{
    static const char *names[3] = {"X", "Y", "Z"};
    char l[32];

    /* Paso 1: frecuencia y eje, o -- si no hay vibración clara */
    if (freq_ok) {
        (void)snprintf(l, sizeof l, "F %3lu.%luHZ  EJE %c", (unsigned long)(freq_x10 / 10U),
                       (unsigned long)(freq_x10 % 10U), freq_axis);
    } else {
        (void)snprintf(l, sizeof l, "F  --.-HZ");
    }
    oled_text(0, top, l, 1);

    for (uint8_t a = 0U; a < 3U; a++) {
        int center = top + 8 + (a * STRIP_HEIGHT) + STRIP_HALF;

        /* Paso 2: escala automática, según el valor más grande que hay en pantalla */
        int32_t scale = MIN_SCALE_MG;
        for (uint8_t i = 0U; i < col_filled; i++) {
            int32_t hi = remove_noise(col_max[a][i]);
            int32_t lo = -remove_noise(col_min[a][i]);
            if (hi > scale) {
                scale = hi;
            }
            if (lo > scale) {
                scale = lo;
            }
        }

        /* Paso 3: letra del eje y línea del cero (un punto cada 4 columnas) */
        oled_text(0, center - 3, names[a], 1);
        for (int x = GRAPH_X0; x < (GRAPH_X0 + (int)GRAPH_COLS); x += 4) {
            oled_pixel(x, center);
        }

        /* Paso 4: columnas de la más vieja a la más nueva; la más nueva queda a la derecha */
        for (uint8_t i = 0U; i < col_filled; i++) {
            uint8_t c = (uint8_t)((col_next + GRAPH_COLS - col_filled + i) % GRAPH_COLS);
            int x = GRAPH_X0 + (int)(GRAPH_COLS - col_filled) + i;
            oled_vline(x, to_row(col_max[a][c], center, scale), to_row(col_min[a][c], center, scale));
        }
    }
}
