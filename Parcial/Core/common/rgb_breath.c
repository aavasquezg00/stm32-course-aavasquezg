/*
 * Core/common/rgb_breath.c
 * LED RGB con efecto de respiración usando PWM.
 * TIM3 hace el PWM del rojo (PC6, canal 1) y del verde (PC8, canal 3), y su interrupción
 * de cada 1 ms calcula el brillo. TIM1 hace el PWM del azul (PA11, canal 4).
 * Como el brillo se calcula en la interrupción, la respiración sigue suave aunque
 * el programa principal esté ocupado con la pantalla o el I2C.
 *
 * rgb_motion_update() recibe cada medición del acelerómetro y le quita la gravedad.
 * En el modo motion, si la placa se movió, el LED se pone del color del eje que más
 * se movió (X rojo, Y verde, Z azul), más brillante entre más fuerte el movimiento.
 * Ese color se va apagando solo y el LED vuelve a respirar.
 */
#include "stm32f4xx_hal.h"
#include "rgb_breath.h"
#include "system.h"

#define RGB_COMMON_ANODE    0U      /* 0 si el LED es de cátodo común (pata larga a GND), 1 si es de ánodo común */
#define PWM_TICK_HZ         1000000U /* Los timers cuentan un millón de veces por segundo */
#define PWM_PERIOD          999U    /* 1000 pasos por ciclo, o sea PWM de 1 kHz; el ojo no ve el parpadeo */
#define BREATH_PERIOD_MS    4000U   /* Cuánto dura una respiración completa, subir y bajar */
#define BREATH_HALF_MS      (BREATH_PERIOD_MS / 2U)    /* Mitad subiendo, mitad bajando */
#define LEVEL_MAX           1000U   /* El brillo se maneja de 0 a 1000 */
#define TIM3_IRQ_PRIORITY   3U      /* Igual que TIM2; la interrupción es muy corta */

#define MOTION_DEADZONE_MG  30      /* Menos que esto es ruido del sensor y se toma como quieto */
#define MOTION_FULL_MG      350     /* Con esta aceleración el brillo llega al máximo (un movimiento normal con la mano) */
#define GRAVITY_FILTER_DIV  512     /* Filtro lento que sigue la gravedad, unos 0.6 s; así también cuentan los movimientos lentos */
#define NOISE_FILTER_DIV    8       /* Promedio corto de unas 8 mediciones (10 ms) para quitar el ruido */
#define TILT_FILTER_DIV     64      /* Filtro más rápido para la inclinación, unos 80 ms */
#define TILT_DEADZONE_MG    90      /* Unos 5 grados; menos que eso se toma como placa acostada */
#define TILT_FULL_MG        707     /* Seno de 45 grados por 1000; a 45 grados el brillo llega al máximo */
#define VIBE_FILTER_DIV     64      /* El RMS se promedia en unos 80 ms, suficiente para vibraciones de 10 a 100 Hz */
#define VIBE_DEADZONE_MG    30      /* Quieta, la placa marca de 16 a 20 mg solo por ruido */
#define VIBE_FULL_MG        300     /* Con esta vibración el brillo llega al máximo */
#define VIBE_CLAMP_MG       4000    /* Límite por eje para que al elevar al cuadrado no se pase del tamaño de la variable */
#define MOTION_DECAY_SHIFT  10U     /* Cada 1 ms el color de movimiento baja una parte en 1024; tarda como 1 s en apagarse */
#define MOTION_FX_SHIFT     16U     /* El brillo de movimiento se guarda multiplicado por 65536 para que baje sin saltos */

static TIM_HandleTypeDef htim3;     /* PWM del rojo y el verde, y la interrupción de cada 1 ms */
static TIM_HandleTypeDef htim1;     /* PWM del azul */

static volatile uint8_t  color_r = 255U;   /* Color de reposo, blanco al encender */
static volatile uint8_t  color_g = 255U;
static volatile uint8_t  color_b = 255U;
static volatile rgb_mode_t rgb_mode = RGB_MODE_MOTION;     /* Modo actual */
static volatile uint32_t breath_ms = 0U;   /* En qué milisegundo de la respiración va */

static volatile uint8_t  motion_r = 0U;    /* Color que se muestra por el movimiento */
static volatile uint8_t  motion_g = 0U;
static volatile uint8_t  motion_b = 0U;
static volatile uint32_t motion_fx = 0U;   /* Brillo del color de movimiento (0 a 1000, multiplicado por 65536) */

static int32_t grav_x = 0;                 /* Gravedad calculada en cada eje (multiplicada por GRAVITY_FILTER_DIV) */
static int32_t grav_y = 0;
static int32_t grav_z = 0;
static bool    grav_ready = false;         /* false hasta que llega la primera medición */

static int32_t dyn_x = 0;                  /* Movimiento sin gravedad y sin ruido (multiplicado por NOISE_FILTER_DIV) */
static int32_t dyn_y = 0;
static int32_t dyn_z = 0;

static int32_t tilt_x = 0;                 /* Gravedad con el filtro rápido, para la inclinación */
static int32_t tilt_y = 0;
static int32_t vibe_ms = 0;                /* Promedio de la vibración al cuadrado */
static volatile uint32_t vibe_rms_mg = 0U; /* Vibración RMS en mg, la que usa el modo vibe */

/* Reloj que le llega a un timer según su bus (APB1 o APB2) */
static uint32_t timer_clock_hz(bool apb2)
{
    uint32_t pclk = apb2 ? HAL_RCC_GetPCLK2Freq() : HAL_RCC_GetPCLK1Freq();
    uint32_t ppre = apb2 ? (RCC->CFGR & RCC_CFGR_PPRE2) : (RCC->CFGR & RCC_CFGR_PPRE1);
    uint32_t div1 = apb2 ? RCC_CFGR_PPRE2_DIV1 : RCC_CFGR_PPRE1_DIV1;
    /* Si el bus está dividido, el micro le da el doble de reloj a sus timers */
    return (ppre == div1) ? pclk : (2U * pclk);
}

/* Configura un timer para PWM de 1 kHz */
static void pwm_timer_init(TIM_HandleTypeDef *htim, TIM_TypeDef *instance, bool apb2)
{
    htim->Instance               = instance;
    htim->Init.Prescaler         = (timer_clock_hz(apb2) / PWM_TICK_HZ) - 1U;
    htim->Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim->Init.Period            = PWM_PERIOD;
    htim->Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim->Init.RepetitionCounter = 0U;  /* Solo aplica a TIM1 */
    htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(htim) != HAL_OK) {
        Error_Handler();
    }
}

/* Configura un canal en PWM, empezando apagado */
static void pwm_channel_init(TIM_HandleTypeDef *htim, uint32_t channel)
{
    TIM_OC_InitTypeDef oc = {0};

    oc.OCMode       = TIM_OCMODE_PWM1;
    oc.Pulse        = 0U;
    oc.OCPolarity   = (RGB_COMMON_ANODE != 0U) ? TIM_OCPOLARITY_LOW : TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity  = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode   = TIM_OCFAST_DISABLE;
    oc.OCIdleState  = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
    if (HAL_TIM_PWM_ConfigChannel(htim, &oc, channel) != HAL_OK) {
        Error_Handler();
    }
}

/* Curva de la respiración: según el milisegundo del ciclo devuelve un brillo de 0 a 1000
 * que sube y baja de forma suave */
static uint32_t breath_level(uint32_t ms)
{
    /* Paso 1: subir de 0 a 1000 en la primera mitad y bajar en la segunda, en línea recta */
    uint32_t x = (ms < BREATH_HALF_MS) ? ms : (BREATH_PERIOD_MS - ms);
    x = (x * LEVEL_MAX) / BREATH_HALF_MS;

    /* Paso 2: redondear la curva (fórmula smoothstep) para que no cambie de golpe arriba ni abajo */
    uint32_t s = (x * x * ((3U * LEVEL_MAX) - (2U * x))) / (LEVEL_MAX * LEVEL_MAX);

    /* Paso 3: elevar al cuadrado, porque el ojo nota más los cambios cuando el LED está bajito */
    return (s * s) / LEVEL_MAX;
}

/* Pone el brillo de los tres colores (cada uno de 0 a 1000) en los registros del PWM */
static void rgb_apply(uint32_t r, uint32_t g, uint32_t b)
{
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, (r * PWM_PERIOD) / LEVEL_MAX);   /* Rojo, PC6 */
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_3, (g * PWM_PERIOD) / LEVEL_MAX);   /* Verde, PC8 */
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, (b * PWM_PERIOD) / LEVEL_MAX);   /* Azul, PA11 */
}

/* Mezcla la respiración con el color de movimiento. Entre más grande es m (el brillo
 * del movimiento), más se ve su color y menos la respiración */
static uint32_t mix_channel(uint32_t breath, uint8_t rest_c, uint32_t m, uint8_t motion_c)
{
    uint32_t rest = (breath * rest_c) / 255U;
    return ((rest * (LEVEL_MAX - m)) / LEVEL_MAX) + ((m * motion_c) / 255U);
}

/* Raíz cuadrada con números enteros */
static uint32_t isqrt(uint32_t v)
{
    uint32_t root = 0U;
    uint32_t bit = 1UL << 30;
    while (bit > v) {
        bit >>= 2;
    }
    while (bit != 0U) {
        if (v >= root + bit) {
            v -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

/* Valor absoluto */
static int32_t abs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

/* Configura los pines, los dos timers y la interrupción de 1 ms */
void rgb_breath_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* Paso 1: encender el reloj de los puertos A y C y de TIM1 y TIM3 */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_TIM1_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();

    /* Paso 2: PC6 y PC8 como salidas de TIM3 (AF2) */
    gpio.Pin       = GPIO_PIN_6 | GPIO_PIN_8;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* Paso 3: PA11 como salida de TIM1 (AF1) */
    gpio.Pin       = GPIO_PIN_11;
    gpio.Alternate = GPIO_AF1_TIM1;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* Paso 4: los dos timers a 1 kHz y los tres canales en PWM */
    pwm_timer_init(&htim3, TIM3, false);    /* TIM3 está en APB1 */
    pwm_timer_init(&htim1, TIM1, true);     /* TIM1 está en APB2 */
    pwm_channel_init(&htim3, TIM_CHANNEL_1);
    pwm_channel_init(&htim3, TIM_CHANNEL_3);
    pwm_channel_init(&htim1, TIM_CHANNEL_4);

    /* Paso 5: arrancar los PWM. En TIM1 la HAL también activa el bit MOE, sin el cual no sale nada */
    if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1) != HAL_OK) Error_Handler();
    if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_3) != HAL_OK) Error_Handler();
    if (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_4) != HAL_OK) Error_Handler();

    /* Paso 6: activar la interrupción de TIM3, que llega cada 1 ms, para mover la respiración */
    __HAL_TIM_CLEAR_FLAG(&htim3, TIM_FLAG_UPDATE);
    __HAL_TIM_ENABLE_IT(&htim3, TIM_IT_UPDATE);
    HAL_NVIC_SetPriority(TIM3_IRQn, TIM3_IRQ_PRIORITY, 0U);
    HAL_NVIC_EnableIRQ(TIM3_IRQn);

    rgb_set_mode(RGB_MODE_MOTION);     /* Empieza en modo motion */
}

/* Cambia el color de reposo (comando rgb) */
void rgb_breath_set_color(uint8_t r, uint8_t g, uint8_t b)
{
    color_r = r;
    color_g = g;
    color_b = b;
}

/* Cambia el modo (comando rgbmode) */
void rgb_set_mode(rgb_mode_t mode)
{
    breath_ms = 0U;         /* La respiración vuelve a empezar desde apagado para que prenda suave */
    motion_fx = 0U;         /* Se borra el color de movimiento anterior */
    rgb_mode  = mode;
}

/* Modo actual */
rgb_mode_t rgb_get_mode(void)
{
    return rgb_mode;
}

/* Color de reposo actual */
void rgb_get_color(uint8_t *r, uint8_t *g, uint8_t *b)
{
    *r = color_r;
    *g = color_g;
    *b = color_b;
}

/* Nombre del modo para la consola y la pantalla */
const char *rgb_mode_name(rgb_mode_t mode)
{
    switch (mode) {
    case RGB_MODE_BREATH: return "breath";
    case RGB_MODE_SOLID:  return "solid";
    case RGB_MODE_TILT:   return "tilt";
    case RGB_MODE_VIBE:   return "vibe";
    case RGB_MODE_OFF:    return "off";
    case RGB_MODE_MOTION:
    default:              return "motion";
    }
}

/* Guarda el color de movimiento que la interrupción de TIM3 mezcla con la respiración */
static void overlay_set(uint8_t r, uint8_t g, uint8_t b, uint32_t level)
{
    __disable_irq();            /* Se apagan las interrupciones un momento para que TIM3 no lea medio color nuevo y medio viejo */
    motion_r  = r;
    motion_g  = g;
    motion_b  = b;
    motion_fx = level << MOTION_FX_SHIFT;
    __enable_irq();
}

/* Pasa un valor a brillo de 0 a 1000: debajo de dead da 0 y desde full da 1000 */
static uint32_t to_level(int32_t value, int32_t dead, int32_t full)
{
    if (value <= dead) {
        return 0U;
    }
    if (value > full) {
        value = full;
    }
    return ((uint32_t)(value - dead) * LEVEL_MAX) / (uint32_t)(full - dead);
}

/* Modo motion: prende el color del eje que más se movió, hacia cualquier lado, y se apaga solo */
static void motion_mode_update(void)
{
    int32_t dx = abs32(dyn_x / NOISE_FILTER_DIV);
    int32_t dy = abs32(dyn_y / NOISE_FILTER_DIV);
    int32_t dz = abs32(dyn_z / NOISE_FILTER_DIV);

    /* Paso 1: qué tanto se movió en total; si es poco es ruido y no se hace nada */
    int32_t mag = (int32_t)isqrt((uint32_t)((dx * dx) + (dy * dy) + (dz * dz)));
    uint32_t level = to_level(mag, MOTION_DEADZONE_MG, MOTION_FULL_MG);
    if (level == 0U) {
        return;
    }

    /* Paso 2: color del eje que más se movió: X rojo, Y verde, Z azul */
    uint8_t r = 0U;
    uint8_t g = 0U;
    uint8_t b = 0U;
    if ((dx >= dy) && (dx >= dz)) {
        r = 255U;
    } else if (dy >= dz) {
        g = 255U;
    } else {
        b = 255U;
    }

    /* Paso 3: solo se cambia si este movimiento es más fuerte que el que se está mostrando */
    if ((level << MOTION_FX_SHIFT) >= motion_fx) {
        overlay_set(r, g, b, level);
    }
}

/* Modo tilt: el color dice hacia dónde se inclina la placa y el brillo cuánto.
 * Derecha rojo, izquierda cian, adelante verde y atrás magenta; en diagonal se mezclan.
 * Si está acostada, solo respira */
static void tilt_mode_update(void)
{
    int32_t gx = tilt_x / TILT_FILTER_DIV;
    int32_t gy = tilt_y / TILT_FILTER_DIV;

    /* Paso 1: entre más gravedad cae en X y Y, más inclinada está la placa */
    int32_t t = (int32_t)isqrt((uint32_t)((gx * gx) + (gy * gy)));
    uint32_t level = to_level(t, TILT_DEADZONE_MG, TILT_FULL_MG);
    if (level == 0U) {
        overlay_set(0U, 0U, 0U, 0U);
        return;
    }

    /* Paso 2: separar cada eje en su lado positivo y negativo */
    int32_t px = (gx > 0) ? gx : 0;
    int32_t nx = (gx < 0) ? -gx : 0;
    int32_t py = (gy > 0) ? gy : 0;
    int32_t ny = (gy < 0) ? -gy : 0;

    /* Paso 3: sumar los colores de cada lado y dejar el más fuerte en 255 */
    int32_t r = px + ny;
    int32_t g = nx + py;
    int32_t b = nx + ny;
    int32_t cmax = r;
    if (g > cmax) cmax = g;
    if (b > cmax) cmax = b;

    overlay_set((uint8_t)((r * 255) / cmax), (uint8_t)((g * 255) / cmax),
                (uint8_t)((b * 255) / cmax), level);
}

/* Modo vibe: el brillo sigue qué tan fuerte vibra la placa, por ejemplo sobre un parlante.
 * Azul si es suave y rojo si es fuerte */
static void vibe_mode_update(void)
{
    uint32_t level = to_level((int32_t)vibe_rms_mg, VIBE_DEADZONE_MG, VIBE_FULL_MG);
    uint8_t  red   = (uint8_t)((level * 255U) / LEVEL_MAX);

    overlay_set(red, 0U, (uint8_t)(255U - red), level);
}

/* Recorta un eje a VIBE_CLAMP_MG para que su cuadrado quepa en la variable */
static int32_t clamp_axis(int32_t v)
{
    if (v > VIBE_CLAMP_MG) return VIBE_CLAMP_MG;
    if (v < -VIBE_CLAMP_MG) return -VIBE_CLAMP_MG;
    return v;
}

/* Recibe cada medición del acelerómetro, actualiza los filtros y calcula el color del modo actual */
void rgb_motion_update(int32_t x_mg, int32_t y_mg, int32_t z_mg)
{
    /* Paso 1: con la primera medición se inician los filtros (por eso la placa debe estar quieta al encender) */
    if (!grav_ready) {
        grav_x = x_mg * GRAVITY_FILTER_DIV;
        grav_y = y_mg * GRAVITY_FILTER_DIV;
        grav_z = z_mg * GRAVITY_FILTER_DIV;
        tilt_x = x_mg * TILT_FILTER_DIV;
        tilt_y = y_mg * TILT_FILTER_DIV;
        grav_ready = true;
        return;
    }

    /* Paso 2: filtro lento que sigue la gravedad, aunque la placa quede inclinada */
    grav_x += x_mg - (grav_x / GRAVITY_FILTER_DIV);
    grav_y += y_mg - (grav_y / GRAVITY_FILTER_DIV);
    grav_z += z_mg - (grav_z / GRAVITY_FILTER_DIV);

    /* Paso 3: el movimiento es la medición menos la gravedad */
    int32_t ax = clamp_axis(x_mg - (grav_x / GRAVITY_FILTER_DIV));
    int32_t ay = clamp_axis(y_mg - (grav_y / GRAVITY_FILTER_DIV));
    int32_t az = clamp_axis(z_mg - (grav_z / GRAVITY_FILTER_DIV));

    /* Paso 4: los filtros de los tres modos se calculan siempre, así al cambiar de modo ya están listos */
    dyn_x  += ax - (dyn_x / NOISE_FILTER_DIV);              /* motion: quita el ruido */
    dyn_y  += ay - (dyn_y / NOISE_FILTER_DIV);
    dyn_z  += az - (dyn_z / NOISE_FILTER_DIV);
    tilt_x += x_mg - (tilt_x / TILT_FILTER_DIV);            /* tilt: gravedad con filtro rápido */
    tilt_y += y_mg - (tilt_y / TILT_FILTER_DIV);
    vibe_ms += ((ax * ax) + (ay * ay) + (az * az) - vibe_ms) / VIBE_FILTER_DIV;   /* vibe: promedio del cuadrado */
    vibe_rms_mg = isqrt((uint32_t)vibe_ms);

    /* Paso 5: calcular el color según el modo */
    switch (rgb_mode) {
    case RGB_MODE_MOTION: motion_mode_update(); break;
    case RGB_MODE_TILT:   tilt_mode_update();   break;
    case RGB_MODE_VIBE:   vibe_mode_update();   break;
    default:              break;
    }
}

/* Interrupción de TIM3, cada 1 ms. Se atiende aquí directo y no con la HAL porque
 * HAL_TIM_PeriodElapsedCallback ya la usa heartbeat.c para el LED de estado */
void TIM3_IRQHandler(void)
{
    if (__HAL_TIM_GET_FLAG(&htim3, TIM_FLAG_UPDATE) != RESET) {
        __HAL_TIM_CLEAR_FLAG(&htim3, TIM_FLAG_UPDATE);

        /* Paso 1: brillo de fondo según el modo: respirando, fijo o apagado */
        rgb_mode_t mode = rgb_mode;
        uint32_t breath = 0U;
        if (mode == RGB_MODE_SOLID) {
            breath = LEVEL_MAX;
        } else if (mode != RGB_MODE_OFF) {
            breath_ms++;
            if (breath_ms >= BREATH_PERIOD_MS) {
                breath_ms = 0U;     /* Vuelve a empezar la respiración */
            }
            breath = breath_level(breath_ms);
        }

        /* Paso 2: el color de movimiento se va apagando poco a poco */
        bool uses_acc = (mode == RGB_MODE_MOTION) || (mode == RGB_MODE_TILT) || (mode == RGB_MODE_VIBE);
        uint32_t m = uses_acc ? (motion_fx >> MOTION_FX_SHIFT) : 0U;
        motion_fx -= motion_fx >> MOTION_DECAY_SHIFT;

        /* Paso 3: mezclar respiración y movimiento y ponerlo en los PWM */
        rgb_apply(mix_channel(breath, color_r, m, motion_r),
                  mix_channel(breath, color_g, m, motion_g),
                  mix_channel(breath, color_b, m, motion_b));
    }
}
