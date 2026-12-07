/*
 * Core/common/cmd_parser.h
 * Define cómo se representa un comando ya separado y la función que lo analiza.
 */
#ifndef CMD_PARSER_H
#define CMD_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#define CMD_MAX_ARGS 4U     /* Máximo de argumentos que acepta un comando */

/* Un identificador para cada comando */
typedef enum {
    CMD_HELP,
    CMD_MCO,
    CMD_MCOSRC,
    CMD_MCODIV,
    CMD_TIME,
    CMD_DATE,
    CMD_SETTIME,
    CMD_SETDATE,
    CMD_ACCRATE,
    CMD_CAPTURE,
    CMD_DUMP,
    CMD_RGB,
    CMD_RGBMODE,
    CMD_PAGE,
    CMD_UNKNOWN
} cmd_id_t;

/* Comando ya separado en palabras */
typedef struct {
    cmd_id_t    id;                     /* Identificador del comando (o CMD_UNKNOWN si no existe) */
    const char *name;                   /* Primera palabra escrita por el usuario */
    uint8_t     argc;                   /* Cantidad de argumentos que siguen al comando */
    const char *argv[CMD_MAX_ARGS];     /* Lista de apuntadores a cada argumento */
    bool        too_many_args;          /* Se activa si se pasan más argumentos de los permitidos */
} cmd_t;

/* Separa el texto de 'line' en palabras (cambiando espacios por '\0'). Devuelve false si está vacía. */
bool cmd_parse(char *line, cmd_t *cmd);

#endif
