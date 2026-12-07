/*
 * Core/common/commands.h
 * Ejecuta un comando que ya fue separado por cmd_parser.
 */
#ifndef COMMANDS_H
#define COMMANDS_H

#include <stddef.h>
#include "cmd_parser.h"

/* Ejecuta el comando y deja el texto de respuesta en reply (sin salto de línea al final) */
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size);

#endif
