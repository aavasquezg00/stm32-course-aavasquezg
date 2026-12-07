/*
 * Core/common/adxl345.c
 * Manejo del acelerómetro ADXL345 por I2C2 (SCL en PB10, SDA en PB9).
 * El sensor mide 800 veces por segundo y guarda las mediciones en su memoria FIFO,
 * que tiene espacio para 32. Cuando junta 16, sube el pin INT1 (PD2). La interrupción
 * solo levanta una bandera y el bucle principal lee todas las mediciones por I2C.
 * Así no se pierde ninguna aunque el bucle esté ocupado unos 25 ms dibujando la pantalla.
 */
#include "stm32f4xx_hal.h"
#include "adxl345.h"

#define ADXL_ADDR_SDO_LOW    (0x53U << 1)   /* Dirección si SDO está a GND */
#define ADXL_ADDR_SDO_HIGH   (0x1DU << 1)   /* Dirección si SDO está a 3V3 */
#define ADXL_DEVID_VALUE     0xE5U          /* Valor fijo del registro DEVID */
#define I2C_TIMEOUT_MS       10U

/* Registros del ADXL345 */
#define REG_DEVID            0x00U
#define REG_BW_RATE          0x2CU
#define REG_POWER_CTL        0x2DU
#define REG_INT_ENABLE       0x2EU
#define REG_INT_MAP          0x2FU
#define REG_DATA_FORMAT      0x31U
#define REG_DATAX0           0x32U
#define REG_FIFO_CTL         0x38U
#define REG_FIFO_STATUS      0x39U

#define FIFO_WATERMARK       16U            /* INT1 avisa cuando hay 16 mediciones (cada 20 ms) */

#define INT1_PORT            GPIOD
#define INT1_PIN             GPIO_PIN_2
#define EXTI2_IRQ_PRIORITY   4U             /* Menos importante que TIM3, así el LED RGB nunca se atrasa */

static I2C_HandleTypeDef hi2c2;                 /* Datos del bus I2C2 */
static uint16_t adxl_addr = ADXL_ADDR_SDO_LOW;  /* Dirección que respondió */
static volatile bool data_flag = false;     /* La sube la interrupción y la baja adxl345_data_ready() */
static bool adxl_ok = false;                    /* true si el sensor respondió al iniciar */
static adxl345_data_t last_data;                /* Última medición leída */
static bool     last_valid = false;             /* true cuando ya hay al menos una medición */
static uint32_t rate_count = 0U;            /* Lecturas en el segundo actual */
static uint32_t rate_last = 0U;             /* Lecturas del segundo anterior, lo que muestra accrate */
static uint32_t rate_start_ms = 0U;             /* Cuándo empezó el segundo actual */

/* Escribe un valor en un registro del sensor */
static bool adxl_write(uint8_t reg, uint8_t value)
{
    return HAL_I2C_Mem_Write(&hi2c2, adxl_addr, reg, I2C_MEMADD_SIZE_8BIT,
                             &value, 1U, I2C_TIMEOUT_MS) == HAL_OK;
}

/*
 * Si el micro se reinicia a mitad de una lectura, el sensor sigue encendido y se queda
 * esperando el resto de los pulsos de reloj, así que no contesta al arrancar. Para soltarlo
 * se dan 9 pulsos en SCL a mano y luego un STOP (igual que en i2c1_bus.c).
 */
static void i2c2_bus_clear(void)
{
    GPIO_InitTypeDef gpio = {0};

    gpio.Pin   = GPIO_PIN_10 | GPIO_PIN_9;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10 | GPIO_PIN_9, GPIO_PIN_SET);

    /* Paso 1: 9 pulsos en SCL (PB10) */
    for (uint8_t i = 0U; i < 9U; i++) {
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, GPIO_PIN_RESET);
        HAL_Delay(1U);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, GPIO_PIN_SET);
        HAL_Delay(1U);
    }

    /* Paso 2: STOP, que es subir SDA (PB9) mientras SCL está en alto */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_RESET);
    HAL_Delay(1U);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET);
    HAL_Delay(1U);
}

/* Configura el bus I2C2 en PB10 y PB9 a 400 kHz */
static bool i2c2_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* Paso 1: encender relojes del puerto B y de I2C2 */
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C2_CLK_ENABLE();
    i2c2_bus_clear();                           /* Soltar el sensor por si quedó a mitad de una lectura */

    /* Paso 2: pines en función alterna y open-drain, como pide el bus I2C */
    gpio.Mode      = GPIO_MODE_AF_OD;
    gpio.Pull      = GPIO_PULLUP;               /* Se suma a las resistencias pull-up que ya trae el módulo */
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Pin       = GPIO_PIN_10;
    gpio.Alternate = GPIO_AF4_I2C2;             /* PB10 es SCL de I2C2 */
    HAL_GPIO_Init(GPIOB, &gpio);
    gpio.Pin       = GPIO_PIN_9;
    gpio.Alternate = GPIO_AF9_I2C2;             /* PB9 es SDA de I2C2; en este micro va en AF9, no en AF4 */
    HAL_GPIO_Init(GPIOB, &gpio);

    /* Paso 3: I2C2 a 400 kHz; así leer una medición tarda 0.25 ms, y llega una cada 1.25 ms */
    hi2c2.Instance             = I2C2;
    hi2c2.Init.ClockSpeed      = 400000U;
    hi2c2.Init.DutyCycle       = I2C_DUTYCYCLE_2;
    hi2c2.Init.OwnAddress1     = 0U;
    hi2c2.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
    hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c2.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
    return HAL_I2C_Init(&hi2c2) == HAL_OK;
}

/* PD2 como entrada con interrupción cuando el pin sube (INT1 se activa en alto) */
static void int1_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    gpio.Pin  = INT1_PIN;
    gpio.Mode = GPIO_MODE_IT_RISING;
    gpio.Pull = GPIO_PULLDOWN;                  /* Si INT1 queda desconectado, el pin se queda en 0 */
    HAL_GPIO_Init(INT1_PORT, &gpio);

    HAL_NVIC_SetPriority(EXTI2_IRQn, EXTI2_IRQ_PRIORITY, 0U);
    HAL_NVIC_EnableIRQ(EXTI2_IRQn);
}

/* Configura el bus, busca el sensor y lo programa para medir a 800 Hz con aviso por INT1 */
bool adxl345_init(void)
{
    uint8_t id = 0U;

    /* Paso 1: preparar el bus I2C2 */
    if (!i2c2_init()) {
        return false;
    }

    /* Paso 2: buscar el sensor en sus dos direcciones y confirmar que su DEVID es 0xE5 */
    adxl_addr = ADXL_ADDR_SDO_LOW;
    if (HAL_I2C_Mem_Read(&hi2c2, adxl_addr, REG_DEVID, I2C_MEMADD_SIZE_8BIT, &id, 1U, I2C_TIMEOUT_MS) != HAL_OK) {
        adxl_addr = ADXL_ADDR_SDO_HIGH;
        if (HAL_I2C_Mem_Read(&hi2c2, adxl_addr, REG_DEVID, I2C_MEMADD_SIZE_8BIT, &id, 1U, I2C_TIMEOUT_MS) != HAL_OK) {
            return false;
        }
    }
    if (id != ADXL_DEVID_VALUE) {
        return false;
    }

    /* Paso 3: configurar el sensor; si algún paso falla, ok queda en false */
    bool ok = true;
    ok = ok && adxl_write(REG_POWER_CTL, 0x00U);    /* Modo espera mientras se configura */
    ok = ok && adxl_write(REG_BW_RATE, 0x0DU);      /* 800 mediciones por segundo */
    ok = ok && adxl_write(REG_DATA_FORMAT, 0x0AU);  /* Rango de 8 g en cada sentido, 3.9 mg por paso */
    ok = ok && adxl_write(REG_INT_MAP, 0x00U);      /* Todas las interrupciones salen por INT1 */
    ok = ok && adxl_write(REG_FIFO_CTL, (uint8_t)(0x80U | FIFO_WATERMARK)); /* FIFO siempre guardando, aviso con 16 */
    ok = ok && adxl_write(REG_INT_ENABLE, 0x02U);   /* Solo el aviso de FIFO con 16 mediciones */
    ok = ok && adxl_write(REG_POWER_CTL, 0x08U);    /* Empezar a medir */
    if (!ok) {
        return false;
    }

    /* Paso 4: activar la interrupción de PD2 */
    int1_init();
    adxl_ok = true;
    rate_start_ms = HAL_GetTick();
    return true;
}

/* Dice si hay mediciones esperando en el FIFO */
bool adxl345_data_ready(void)
{
    /* También se mira el pin: si INT1 ya estaba en alto al activar la interrupción,
     * no hay subida que la dispare y sin esto nunca se volvería a leer */
    if (data_flag || (HAL_GPIO_ReadPin(INT1_PORT, INT1_PIN) == GPIO_PIN_SET)) {
        data_flag = false;
        return true;
    }
    return false;
}

/* Pregunta al sensor cuántas mediciones tiene guardadas */
uint8_t adxl345_fifo_count(void)
{
    uint8_t status = 0U;

    /* Los 6 bits bajos de FIFO_STATUS dicen cuántas hay */
    if (HAL_I2C_Mem_Read(&hi2c2, adxl_addr, REG_FIFO_STATUS, I2C_MEMADD_SIZE_8BIT,
                         &status, 1U, I2C_TIMEOUT_MS) != HAL_OK) {
        return 0U;
    }
    return (uint8_t)(status & 0x3FU);
}

/* Lee la medición más vieja del FIFO y la pasa a mg */
bool adxl345_read(adxl345_data_t *out)
{
    uint8_t raw[6];

    /* Se leen los 6 bytes juntos para que X, Y y Z sean de la misma medición */
    if (HAL_I2C_Mem_Read(&hi2c2, adxl_addr, REG_DATAX0, I2C_MEMADD_SIZE_8BIT, raw, 6U, I2C_TIMEOUT_MS) != HAL_OK) {
        return false;
    }

    /* Cada eje viene en 2 bytes, primero el bajo. Cada paso vale 3.9 mg, por eso se multiplica por 39 y se divide entre 10 */
    int16_t x = (int16_t)((uint16_t)raw[1] << 8 | raw[0]);
    int16_t y = (int16_t)((uint16_t)raw[3] << 8 | raw[2]);
    int16_t z = (int16_t)((uint16_t)raw[5] << 8 | raw[4]);
    out->x_mg = ((int32_t)x * 39) / 10;
    out->y_mg = ((int32_t)y * 39) / 10;
    out->z_mg = ((int32_t)z * 39) / 10;

    /* Guardar la última medición y contar cuántas llegan en cada segundo */
    last_data  = *out;
    last_valid = true;
    rate_count++;
    uint32_t now = HAL_GetTick();
    if ((now - rate_start_ms) >= 1000U) {
        rate_last     = rate_count;
        rate_count    = 0U;
        rate_start_ms = now;
    }
    return true;
}

/* Dice si el sensor respondió al iniciar */
bool adxl345_is_ok(void)
{
    return adxl_ok;
}

/* Copia la última medición; false si todavía no hay ninguna */
bool adxl345_get_last(adxl345_data_t *out)
{
    if (!last_valid) {
        return false;
    }
    *out = last_data;
    return true;
}

/* Mediciones leídas en el último segundo */
uint32_t adxl345_get_rate(void)
{
    return rate_last;
}

/* Interrupción de PD2 (INT1). Solo borra el aviso y sube la bandera; la lectura
 * por I2C se hace en el bucle principal porque dentro de una interrupción no conviene esperar */
void EXTI2_IRQHandler(void)
{
    if (__HAL_GPIO_EXTI_GET_IT(INT1_PIN) != RESET) {
        __HAL_GPIO_EXTI_CLEAR_IT(INT1_PIN);
        data_flag = true;
    }
}
