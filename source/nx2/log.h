/*
 * SPDX-License-Identifier: GPL-2.0-only
 * Speed7 integration glue for JmpCallPoo's NX2 Local Updater AIO (https://github.com/JmpCallPoo)
 */
#pragma once
#include <stddef.h>
#include <switch.h>

#define ANSI_RESET   ""
#define ANSI_RED     ""
#define ANSI_GREEN   ""
#define ANSI_YELLOW  ""
#define ANSI_CYAN    ""

void LogOpen(const char *path);
void LogClose(void);
void LogMsg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void nx2_log_clear(void);
void nx2_log_copy(char *out, size_t out_sz);