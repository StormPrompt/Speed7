/*
 * SPDX-License-Identifier: GPL-2.0-only
 * Speed7 integration glue for JmpCallPoo's NX2 Local Updater AIO (https://github.com/JmpCallPoo)
 */
#include "log.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define NX2_LOG_CAP 8192

static pthread_mutex_t g_log_mtx = PTHREAD_MUTEX_INITIALIZER;
static FILE *g_log_fp = NULL;
static char g_log_buf[NX2_LOG_CAP];
static size_t g_log_len = 0;

void LogOpen(const char *path) {
    pthread_mutex_lock(&g_log_mtx);
    if (!g_log_fp && path && path[0]) {
        g_log_fp = fopen(path, "a");
        if (g_log_fp) {
            fprintf(g_log_fp, "\n=== Speed7 NX2 Updater session ===\n");
            fflush(g_log_fp);
        }
    }
    pthread_mutex_unlock(&g_log_mtx);
}

void LogClose(void) {
    pthread_mutex_lock(&g_log_mtx);
    if (g_log_fp) {
        fflush(g_log_fp);
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    pthread_mutex_unlock(&g_log_mtx);
}

void nx2_log_clear(void) {
    pthread_mutex_lock(&g_log_mtx);
    g_log_len = 0;
    g_log_buf[0] = '\0';
    pthread_mutex_unlock(&g_log_mtx);
}

void LogMsg(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    size_t len = (size_t)n;
    if (len >= sizeof(line)) len = sizeof(line) - 1;

    pthread_mutex_lock(&g_log_mtx);
    if (g_log_fp) {
        fwrite(line, 1, len, g_log_fp);
        fflush(g_log_fp);
    }
    if (len >= NX2_LOG_CAP - 1) {
        memcpy(g_log_buf, line + (len - (NX2_LOG_CAP - 1)), NX2_LOG_CAP - 1);
        g_log_len = NX2_LOG_CAP - 1;
    } else {
        if (g_log_len + len >= NX2_LOG_CAP) {
            size_t drop = (g_log_len + len) - (NX2_LOG_CAP - 1);
            memmove(g_log_buf, g_log_buf + drop, g_log_len - drop);
            g_log_len -= drop;
        }
        memcpy(g_log_buf + g_log_len, line, len);
        g_log_len += len;
    }
    g_log_buf[g_log_len] = '\0';
    pthread_mutex_unlock(&g_log_mtx);
}

void nx2_log_copy(char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    pthread_mutex_lock(&g_log_mtx);
    size_t cp = g_log_len < out_sz - 1 ? g_log_len : out_sz - 1;
    memcpy(out, g_log_buf + (g_log_len - cp), cp);
    out[cp] = '\0';
    pthread_mutex_unlock(&g_log_mtx);
}