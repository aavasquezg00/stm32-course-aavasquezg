/*
 * Core/common/cmd_parser.c
 * Separa la línea escrita en la consola en comando y argumentos. No usa ningún periférico.
 */
#include <string.h>
#include "cmd_parser.h"

/* Una fila de la tabla de comandos */
typedef struct {
    const char *name;   /* Lo que escribe el usuario */
    cmd_id_t    id;     /* Identificador del comando */
} cmd_entry_t;

/* Nombre de cada comando y su identificador */
static const cmd_entry_t cmd_table[] = {
    { "help",    CMD_HELP    },
    { "mco",     CMD_MCO     },
    { "mcosrc",  CMD_MCOSRC  },
    { "mcodiv",  CMD_MCODIV  },
    { "time",    CMD_TIME    },
    { "date",    CMD_DATE    },
    { "settime", CMD_SETTIME },
    { "setdate", CMD_SETDATE },
    { "accrate", CMD_ACCRATE },
    { "capture", CMD_CAPTURE },
    { "dump",    CMD_DUMP    },
    { "rgb",     CMD_RGB     },
    { "rgbmode", CMD_RGBMODE },
    { "page",    CMD_PAGE    },
};

#define CMD_TABLE_LEN (sizeof cmd_table / sizeof cmd_table[0])    /* Cantidad de comandos en la tabla */

static bool is_separator(char c);

/* Parte la línea en palabras cambiando cada espacio por un fin de texto ('\0').
 * La primera palabra se busca en la tabla y las demás quedan como argumentos */
bool cmd_parse(char *line, cmd_t *cmd)
{
    const char *words[CMD_MAX_ARGS + 1U];
    uint8_t word_count = 0U;
    char *cursor = line;

    cmd->too_many_args = false;

    /* Paso 1: recorrer la línea buscando el inicio y fin de cada palabra */
    while (*cursor != '\0') {
        if (is_separator(*cursor)) {
            *cursor = '\0';             /* Cortar la palabra anterior si había una */
            cursor++;
        } else if (word_count == (CMD_MAX_ARGS + 1U)) {
            cmd->too_many_args = true;  /* Ya no caben más palabras */
            break;
        } else {
            words[word_count] = cursor; /* Guardar dónde empieza esta palabra */
            word_count++;
            while ((*cursor != '\0') && !is_separator(*cursor)) {
                cursor++;
            }
        }
    }

    if (word_count == 0U) {
        return false;                   /* La línea solo tenía espacios o estaba vacía */
    }

    /* Paso 2: comparar la primera palabra contra la tabla de comandos */
    cmd->name = words[0];
    cmd->id   = CMD_UNKNOWN;
    for (size_t i = 0U; i < CMD_TABLE_LEN; i++) {
        if (strcmp(words[0], cmd_table[i].name) == 0) {
            cmd->id = cmd_table[i].id;
            break;
        }
    }

    /* Paso 3: guardar las palabras restantes como argumentos del comando */
    cmd->argc = (uint8_t)(word_count - 1U);
    for (uint8_t i = 0U; i < cmd->argc; i++) {
        cmd->argv[i] = words[i + 1U];
    }

    return true;
}

/* Devuelve true si el carácter sirve para separar palabras */
static bool is_separator(char c)
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n');
}
