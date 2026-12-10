/*
 * SPDX-License-Identifier: GPL-2.0-only
 * Speed7 integration glue for JmpCallPoo's NX2 Local Updater AIO (https://github.com/JmpCallPoo)
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NX2_MODE_IDLE = 0,
    NX2_MODE_HOST_LDN = 1,       /* Switch 2 Firmware Updater (<23.0.1 -> 23.0.1 LDN Host) */
    NX2_MODE_HOST_AP_EXFAT = 2   /* Switch 2 exFAT Installer (Local AP Host) */
} Nx2Mode;

typedef struct {
    const char *name;
    uint64_t title_id;
    uint32_t version;
    const char *display_ver;
} Nx2CarrierPreset;

typedef struct {
    Nx2Mode mode;
    bool running;
    bool verifying;
    bool ready_to_trigger;
    bool client_connected;
    bool done_ok;
    bool has_error;
    uint64_t bytes_done;
    uint64_t bytes_total;
    uint32_t metas_served;
    uint32_t files_served;
    char status[160];
    char ap_ssid[48];
    char ap_pass[32];
    char ap_ip[32];
} Nx2Status;

int nx2_carrier_count(void);
const Nx2CarrierPreset *nx2_carrier_get(int idx);
void nx2_set_carrier(uint64_t tid, uint32_t ver, const char *display_ver);
void nx2_get_carrier(uint64_t *tid, uint32_t *ver, char *display_ver, size_t disp_sz);

bool nx2_start(Nx2Mode mode);
void nx2_stop(void);
bool nx2_is_running(void);
void nx2_trigger_update(void);
void nx2_get_status(Nx2Status *out);
void nx2_get_log(char *out, size_t out_sz);

typedef struct {
    bool has_prod_keys;
    bool has_fw_dir;
    char keys_path[128];
    char fw_path[160];
} Nx2Prereqs;

void nx2_check_prereqs(bool exfat_mode, Nx2Prereqs *out);

#ifdef __cplusplus
}
#endif