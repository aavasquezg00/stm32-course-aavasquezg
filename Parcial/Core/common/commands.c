/*
 * Core/common/commands.c
 * Ejecuta cada comando y arma el texto de respuesta. No manda nada por la UART;
 * eso lo hace app.c.
 *
 * Son 14 comandos:
 *   Ayuda: help
 *   MCO1: mco, mcosrc, mcodiv
 *   RTC: time, date, settime, setdate
 *   Acelerómetro: accrate, capture, dump
 *   LED RGB: rgb, rgbmode
 *   Pantalla: page
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "commands.h"
#include "mco.h"
#include "ds1307.h"
#include "adxl345.h"
#include "acc_capture.h"
#include "app.h"
#include "rgb_breath.h"

static void cmd_help(char *reply, size_t size);
static void cmd_mco(char *reply, size_t size);
static void cmd_mcosrc(const cmd_t *cmd, char *reply, size_t size);
static void cmd_mcodiv(const cmd_t *cmd, char *reply, size_t size);
static void cmd_time(char *reply, size_t size);
static void cmd_date(char *reply, size_t size);
static void cmd_settime(const cmd_t *cmd, char *reply, size_t size);
static void cmd_setdate(const cmd_t *cmd, char *reply, size_t size);
static void cmd_accrate(char *reply, size_t size);
static void cmd_capture(char *reply, size_t size);
static void cmd_dump(char *reply, size_t size);
static void cmd_rgb(const cmd_t *cmd, char *reply, size_t size);
static void cmd_rgbmode(const cmd_t *cmd, char *reply, size_t size);
static void cmd_page(const cmd_t *cmd, char *reply, size_t size);
static bool parse_number(const char *text, long min, long max, long *value);
static bool parse_triplet(const char *text, char sep, long *a, long *b, long *c);

/* Llama a la función de cada comando según su identificador */
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size)
{
    if (cmd->too_many_args) {
        (void)snprintf(reply, reply_size, "error: too many arguments");
        return;
    }

    switch (cmd->id) {
    case CMD_HELP:    cmd_help(reply, reply_size);              break;
    case CMD_MCO:     cmd_mco(reply, reply_size);               break;
    case CMD_MCOSRC:  cmd_mcosrc(cmd, reply, reply_size);       break;
    case CMD_MCODIV:  cmd_mcodiv(cmd, reply, reply_size);       break;
    case CMD_TIME:    cmd_time(reply, reply_size);              break;
    case CMD_DATE:    cmd_date(reply, reply_size);              break;
    case CMD_SETTIME: cmd_settime(cmd, reply, reply_size);      break;
    case CMD_SETDATE: cmd_setdate(cmd, reply, reply_size);      break;
    case CMD_ACCRATE: cmd_accrate(reply, reply_size);           break;
    case CMD_CAPTURE: cmd_capture(reply, reply_size);           break;
    case CMD_DUMP:    cmd_dump(reply, reply_size);              break;
    case CMD_RGB:     cmd_rgb(cmd, reply, reply_size);          break;
    case CMD_RGBMODE: cmd_rgbmode(cmd, reply, reply_size);      break;
    case CMD_PAGE:    cmd_page(cmd, reply, reply_size);         break;
    case CMD_UNKNOWN:
    default:
        (void)snprintf(reply, reply_size,
                       "error: unknown command '%s' (type help)", cmd->name);
        break;
    }
}

/* Comando de ayuda */

/* help: lista de comandos con lo que hace cada uno */
static void cmd_help(char *reply, size_t size)
{
    /* Sin tildes ni eñes para que se vea bien en cualquier terminal */
    (void)snprintf(reply, size,
        "comandos:\r\n"
        "  help                    muestra esta lista\r\n"
        "  mco                     muestra la fuente, el divisor y la frecuencia de MCO1 (PA8)\r\n"
        "  mcosrc <hsi|lse|pll>    elige la senal que sale por MCO1\r\n"
        "  mcodiv <1..5>           elige el divisor (prescaler) de MCO1\r\n"
        "  time                    lee la hora del RTC\r\n"
        "  date                    lee la fecha del RTC\r\n"
        "  settime <hh:mm:ss>      ajusta la hora del RTC (formato 24 h)\r\n"
        "  setdate <dd/mm/aa>      ajusta la fecha del RTC\r\n"
        "  accrate                 mediciones por segundo del acelerometro\r\n"
        "  capture                 captura 512 muestras por eje a 800 Hz (0.64 s)\r\n"
        "  dump                    muestra la captura como tabla CSV (n,t_ms,x,y,z)\r\n"
        "  rgb <r> <g> <b>         color de reposo del LED RGB (0 a 255 cada uno)\r\n"
        "  rgbmode <modo>          modo del LED RGB:\r\n"
        "      motion              respira y destella con el color del eje que se mueve\r\n"
        "      tilt                color segun hacia donde se inclina la placa\r\n"
        "      vibe                brillo segun la intensidad de la vibracion\r\n"
        "      breath              solo respira\r\n"
        "      solid               color fijo\r\n"
        "      off                 apagado\r\n"
        "  page <modo>             pantalla de la OLED:\r\n"
        "      auto                rota sola cada 5 s\r\n"
        "      clock / acc / rgb   deja fija la pagina del reloj, acelerometro o LED RGB");
}

/* Comandos de MCO1 */

/* mco: señal, divisor y frecuencia de MCO1 */
static void cmd_mco(char *reply, size_t size)
{
    (void)snprintf(reply, size, "mco1 (PA8): source %s, div %u -> %lu Hz, lse %s",
                   mco_source_name(mco_get_source()),
                   (unsigned)mco_get_div(),
                   (unsigned long)mco_output_hz(),
                   mco_lse_ready() ? "ready" : "not ready");
}

/* mcosrc: cambia la señal de MCO1 (hsi, lse o pll) */
static void cmd_mcosrc(const cmd_t *cmd, char *reply, size_t size)
{
    mco_src_t src;

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: mcosrc <hsi|lse|pll>");
        return;
    }
    if (strcmp(cmd->argv[0], "hsi") == 0) {
        src = MCO_SRC_HSI;
    } else if (strcmp(cmd->argv[0], "lse") == 0) {
        src = MCO_SRC_LSE;
    } else if (strcmp(cmd->argv[0], "pll") == 0) {
        src = MCO_SRC_PLL;
    } else {
        (void)snprintf(reply, size, "error: source must be hsi, lse or pll");
        return;
    }
    if (!mco_set_source(src)) {
        (void)snprintf(reply, size, "error: LSE crystal is not running");
        return;
    }
    (void)snprintf(reply, size, "ok: mco1 source %s -> %lu Hz",
                   mco_source_name(src), (unsigned long)mco_output_hz());
}

/* mcodiv: cambia el divisor de MCO1 (1 a 5) */
static void cmd_mcodiv(const cmd_t *cmd, char *reply, size_t size)
{
    long div;

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: mcodiv <1..5>");
    } else if (!parse_number(cmd->argv[0], 1L, 5L, &div)) {
        (void)snprintf(reply, size, "error: prescaler must be 1 to 5");
    } else {
        (void)mco_set_div((uint8_t)div);
        (void)snprintf(reply, size, "ok: mco1 div %ld -> %lu Hz",
                       div, (unsigned long)mco_output_hz());
    }
}

/* Comandos del RTC */

/* time: lee la hora del RTC */
static void cmd_time(char *reply, size_t size)
{
    ds1307_time_t t;
    bool halted;

    if (!ds1307_read(&t, &halted)) {
        (void)snprintf(reply, size, "error: RTC not responding");
        return;
    }
    (void)snprintf(reply, size, "time %02u:%02u:%02u%s",
                   t.hour, t.min, t.sec, halted ? " (oscillator halted!)" : "");
}

/* date: lee la fecha del RTC */
static void cmd_date(char *reply, size_t size)
{
    ds1307_time_t t;
    bool halted;

    if (!ds1307_read(&t, &halted)) {
        (void)snprintf(reply, size, "error: RTC not responding");
        return;
    }
    (void)snprintf(reply, size, "date %02u/%02u/20%02u (%s)",
                   t.day, t.month, t.year, ds1307_dow_name(t.dow));
}

/* settime: cambia la hora, con formato hh:mm:ss */
static void cmd_settime(const cmd_t *cmd, char *reply, size_t size)
{
    long h, m, s;

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: settime <hh:mm:ss>");
    } else if (!parse_triplet(cmd->argv[0], ':', &h, &m, &s) ||
               (h < 0L) || (h > 23L) || (m < 0L) || (m > 59L) || (s < 0L) || (s > 59L)) {
        (void)snprintf(reply, size, "error: invalid time '%s' (use hh:mm:ss, 24 h)", cmd->argv[0]);
    } else if (!ds1307_set_time((uint8_t)h, (uint8_t)m, (uint8_t)s)) {
        (void)snprintf(reply, size, "error: RTC not responding");
    } else {
        (void)snprintf(reply, size, "ok: time set to %02ld:%02ld:%02ld", h, m, s);
    }
}

/* setdate: cambia la fecha, con formato dd/mm/aa */
static void cmd_setdate(const cmd_t *cmd, char *reply, size_t size)
{
    long d, mo, y;

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: setdate <dd/mm/aa>");
    } else if (!parse_triplet(cmd->argv[0], '/', &d, &mo, &y) ||
               (d < 1L) || (d > 31L) || (mo < 1L) || (mo > 12L) || (y < 0L) || (y > 99L)) {
        (void)snprintf(reply, size, "error: invalid date '%s' (use dd/mm/aa)", cmd->argv[0]);
    } else if (!ds1307_set_date((uint8_t)d, (uint8_t)mo, (uint8_t)y)) {
        (void)snprintf(reply, size, "error: day %02ld does not exist in month %02ld (or RTC not responding)", d, mo);
    } else {
        (void)snprintf(reply, size, "ok: date set to %02ld/%02ld/20%02ld", d, mo, y);
    }
}

/* Comandos del acelerómetro */

/* accrate: cuántas mediciones llegan por segundo */
static void cmd_accrate(char *reply, size_t size)
{
    if (!adxl345_is_ok()) {
        (void)snprintf(reply, size, "error: accelerometer not available");
        return;
    }
    (void)snprintf(reply, size, "acc rate %lu samples/s",
                   (unsigned long)adxl345_get_rate());
}

/* capture: empieza a llenar los tres arreglos de 512 mediciones */
static void cmd_capture(char *reply, size_t size)
{
    if (!adxl345_is_ok()) {
        (void)snprintf(reply, size, "error: accelerometer not available");
        return;
    }
    acc_capture_start();
    (void)snprintf(reply, size, "ok: capturing %u samples per axis at %u Hz (%u ms), then type dump",
                   (unsigned)ACC_CAPTURE_LEN, (unsigned)ADXL345_RATE_HZ,
                   (unsigned)((ACC_CAPTURE_LEN * 1000U) / ADXL345_RATE_HZ));
}

/* dump: revisa que haya una captura completa y deja lista la tabla; app.c la va mandando por partes */
static void cmd_dump(char *reply, size_t size)
{
    if (acc_capture_busy()) {
        (void)snprintf(reply, size, "error: capture in progress (%u/%u)",
                       (unsigned)acc_capture_count(), (unsigned)ACC_CAPTURE_LEN);
    } else if (!acc_capture_dump_start()) {
        (void)snprintf(reply, size, "error: no capture yet (type capture first)");
    } else {
        (void)snprintf(reply, size, "# captura ADXL345: %u muestras por eje, %u Hz, int16_t en mg",
                       (unsigned)ACC_CAPTURE_LEN, (unsigned)ADXL345_RATE_HZ);
    }
}

/* Comandos del LED RGB */

/* rgb: cambia el color de reposo del LED (0 a 255 cada color) */
static void cmd_rgb(const cmd_t *cmd, char *reply, size_t size)
{
    long r, g, b;

    if (cmd->argc != 3U) {
        (void)snprintf(reply, size, "usage: rgb <r> <g> <b>");
    } else if (!parse_number(cmd->argv[0], 0L, 255L, &r) ||
               !parse_number(cmd->argv[1], 0L, 255L, &g) ||
               !parse_number(cmd->argv[2], 0L, 255L, &b)) {
        (void)snprintf(reply, size, "error: each color must be 0 to 255");
    } else {
        rgb_breath_set_color((uint8_t)r, (uint8_t)g, (uint8_t)b);
        (void)snprintf(reply, size, "ok: rgb %ld %ld %ld", r, g, b);
    }
}

/* rgbmode: cambia el modo del LED */
static void cmd_rgbmode(const cmd_t *cmd, char *reply, size_t size)
{
    static const rgb_mode_t modes[] = {RGB_MODE_MOTION, RGB_MODE_TILT, RGB_MODE_VIBE,
                                       RGB_MODE_BREATH, RGB_MODE_SOLID, RGB_MODE_OFF};

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: rgbmode <motion|tilt|vibe|breath|solid|off>");
        return;
    }
    for (size_t i = 0U; i < (sizeof modes / sizeof modes[0]); i++) {
        if (strcmp(cmd->argv[0], rgb_mode_name(modes[i])) == 0) {
            rgb_set_mode(modes[i]);
            (void)snprintf(reply, size, "ok: rgb mode %s", rgb_mode_name(modes[i]));
            return;
        }
    }
    (void)snprintf(reply, size, "error: mode must be motion, tilt, vibe, breath, solid or off");
}

/* Funciones de ayuda para leer números */

/* Convierte texto a número entero en base 10 y revisa que esté entre min y max */
static bool parse_number(const char *text, long min, long max, long *value)
{
    char *end = NULL;
    long v = strtol(text, &end, 10);

    /* Si end no quedó al final del texto, es porque había letras u otros caracteres */
    if ((end == text) || (*end != '\0') || (v < min) || (v > max)) {
        return false;
    }
    *value = v;
    return true;
}

/* Lee tres números separados por 'sep', por ejemplo "12:30:05" o "06/12/26" */
static bool parse_triplet(const char *text, char sep, long *a, long *b, long *c)
{
    char *end = NULL;

    *a = strtol(text, &end, 10);
    if ((end == text) || (*end != sep)) {
        return false;
    }
    text = end + 1;
    *b = strtol(text, &end, 10);
    if ((end == text) || (*end != sep)) {
        return false;
    }
    text = end + 1;
    *c = strtol(text, &end, 10);
    return (end != text) && (*end == '\0');
}

/* Comando de la pantalla */

/* page: deja fija una página de la pantalla o vuelve al cambio automático */
static void cmd_page(const cmd_t *cmd, char *reply, size_t size)
{
    static const struct {
        const char *name;
        uint8_t     page;
    } pages[] = {
        { "auto",  APP_PAGE_AUTO  },
        { "clock", APP_PAGE_CLOCK },
        { "acc",   APP_PAGE_ACC   },
        { "rgb",   APP_PAGE_RGB   },
    };

    if (cmd->argc == 0U) {
        (void)snprintf(reply, size, "oled page: %s", app_page_name(app_get_page()));
        return;
    }
    for (uint32_t i = 0U; i < (sizeof pages / sizeof pages[0]); i++) {
        if (strcmp(cmd->argv[0], pages[i].name) == 0) {
            app_set_page(pages[i].page);
            (void)snprintf(reply, size, "ok: oled page %s", pages[i].name);
            return;
        }
    }
    (void)snprintf(reply, size, "usage: page <auto|clock|acc|rgb>");
}
