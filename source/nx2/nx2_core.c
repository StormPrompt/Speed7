/*
 * SPDX-License-Identifier: GPL-2.0-only
 * Speed7 integration glue for JmpCallPoo's NX2 Local Updater AIO (https://github.com/JmpCallPoo)
 */
#include "nx2_core.h"
#include "nx2_catalog.h"
#include "nx2_keys.h"
#include "nx2_lcs.h"
#include "nx2_nim.h"
#include "log.h"

#include "ldn_route.h"
#include "local_ap.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <switch.h>

#define NX2_APP_DIR           "sdmc:/switch/nx2-local-updater"
#define NX2_LOG_FILE          "sdmc:/switch/Speed7/nx2_updater.log"
#define QLAUNCH_LOCAL_COMM_ID 0x0100000000001000LL
#define LCS_SCENE_ID          1
#define LCS_COMM_VERSION      1
#define LAN_CTRL_PORT         55555
#define LAN_DISC_REQ          "NX2EXFAT_DISC"

typedef struct __attribute__((packed)) {
    char magic[4];
    u32 version;
    u32 server_ip_be;
    NsSystemDeliveryInfo info;
} LanDiscReply;

typedef struct __attribute__((packed)) {
    char magic[4];
    NsSystemDeliveryInfo info;
} LanReadyPacket;

static const Nx2CarrierPreset kPresets[] = {
    { "Civilization VII (Switch 1)", 0x0100C3601518C000ULL, 983040u, "1.1.0" },
    { "Mario Kart 8 Deluxe",         0x0100152000022000ULL, 0x40000u, "4.0.1" },
    { "Super Mario Odyssey",         0x0100000000010000ULL, 0x30000u, "1.3.0" },
    { "Minecraft",                   0x0100D71004694000ULL, 0x90000u, "1.21.0" },
};

static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thr;
static bool g_thr_valid = false;
static atomic_bool g_stop = false;
static atomic_bool g_trigger = false;

static Nx2Status g_st;
static uint64_t g_carrier_tid = 0x0100C3601518C000ULL;
static uint32_t g_carrier_ver = 983040u;
static char g_carrier_disp[16] = "1.1.0";

static void set_st(const char *msg, bool err) {
    pthread_mutex_lock(&g_mtx);
    snprintf(g_st.status, sizeof(g_st.status), "%s", msg);
    if (err) g_st.has_error = true;
    pthread_mutex_unlock(&g_mtx);
}

static bool dir_has_cnmt(const char *path) {
    DIR *d = opendir(path);
    if (!d) return false;
    bool ok = false;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (l > 5 && strcmp(e->d_name + l - 5, ".cnmt") == 0) { ok = true; break; }
    }
    closedir(d);
    return ok;
}

static bool find_fw_dir(char *out, size_t out_sz, bool exfat_mode) {
    if (exfat_mode) {
        static const char *const kExfatCands[] = {
            "sdmc:/switch/Speed7/exfat",
            "sdmc:/switch/nx2-local-updater/exfat",
            "sdmc:/switch/nx2-exfat-installer/exfat",
            "sdmc:/switch/nx2-local-updater/firmwares/NX2_23_0_1",
            "sdmc:/switch/Speed7/firmwares/NX2_23_0_1",
            "sdmc:/switch/nx2-exfat-installer/firmwares/NX2_23_0_1",
            "sdmc:/NX2_23_0_1"
        };
        for (size_t i = 0; i < sizeof(kExfatCands) / sizeof(kExfatCands[0]); i++) {
            if (dir_has_cnmt(kExfatCands[i])) {
                snprintf(out, out_sz, "%s", kExfatCands[i]);
                return true;
            }
        }
    } else {
        static const char *const kFwCands[] = {
            "sdmc:/switch/nx2-local-updater/firmwares/NX2_23_0_1",
            "sdmc:/switch/Speed7/firmwares/NX2_23_0_1",
            "sdmc:/NX2_23_0_1"
        };
        for (size_t i = 0; i < sizeof(kFwCands) / sizeof(kFwCands[0]); i++) {
            if (dir_has_cnmt(kFwCands[i])) {
                snprintf(out, out_sz, "%s", kFwCands[i]);
                return true;
            }
        }
    }

    const char *roots[3] = {
        "sdmc:/switch/nx2-local-updater/firmwares",
        "sdmc:/switch/Speed7/firmwares",
        "sdmc:/switch/nx2-exfat-installer/firmwares"
    };
    for (int r = 0; r < 3; r++) {
        DIR *d = opendir(roots[r]);
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (e->d_name[0] == '.') continue;
            char cand[512];
            snprintf(cand, sizeof(cand), "%s/%s", roots[r], e->d_name);
            if (dir_has_cnmt(cand)) {
                snprintf(out, out_sz, "%s", cand);
                closedir(d);
                return true;
            }
        }
        closedir(d);
    }
    return false;
}

static bool build_delivery_info(const FirmwareCatalog *cat, NsSystemDeliveryInfo *out, bool force_exfat) {
    memset(out, 0, sizeof(*out));
    u8 hmac_key[32] = {0};
    if (!KeyExtractorGetHmacKey(hmac_key, NX2_APP_DIR)) {
        LogMsg("Missing prod.keys! Place Switch 1 prod.keys at:\n");
        LogMsg("  sdmc:/switch/prod.keys (or sdmc:/switch/Speed7/prod.keys)\n");
        return false;
    }
    out->data.system_delivery_protocol_version = 1;
    out->data.application_delivery_protocol_version = 1;
    out->data.has_exfat = force_exfat ? 1u : (cat->has_exfat ? 1u : 0u);
    out->data.system_update_version = cat->sysupdate_version;
    out->data.old_system_update_id = 0x0100000000000816ULL;
    out->data.firmware_variation_id = 12;
    out->data.updatable_firmware_group_id = 8;
    out->data.platform_region = 0;
    out->data.system_delivery_info_platform = 1;
    out->data.system_update_id_flag = 1;
    out->data.system_update_id = cat->sysupdate_id;
    hmacSha256CalculateMac(out->hmac, hmac_key, sizeof(hmac_key), &out->data, sizeof(out->data));
    memset(hmac_key, 0, sizeof(hmac_key));
    return true;
}

static void run_host_ldn(void) {
    ldn_route_stop();
    local_ap_stop();

    if (appletGetAppletType() == AppletType_Application) {
        LogMsg("Warning: Title Override detected! Launch Speed7 from Album (Applet Mode) to avoid LDN error 0xc2cb.\n");
    }

    char fw_dir[512];
    if (!find_fw_dir(fw_dir, sizeof(fw_dir), false)) {
        LogMsg("Missing NX2_23_0_1 firmware folder!\n");
        LogMsg("Expected: sdmc:/switch/nx2-local-updater/firmwares/NX2_23_0_1/\n");
        LogMsg("      or: sdmc:/switch/Speed7/firmwares/NX2_23_0_1/\n");
        set_st("Missing NX2_23_0_1 firmware folder", true);
        return;
    }

    pthread_mutex_lock(&g_mtx); g_st.verifying = true; pthread_mutex_unlock(&g_mtx);
    set_st("Verifying full NX2_23_0_1 SHA-256...", false);
    FirmwareCatalog cat;
    CatalogInit(&cat);
    bool cat_ok = CatalogLoad(&cat, fw_dir, false);
    pthread_mutex_lock(&g_mtx); g_st.verifying = false; pthread_mutex_unlock(&g_mtx);
    if (!cat_ok) {
        set_st("Firmware verification failed (check log)", true);
        CatalogFree(&cat);
        return;
    }

    NsSystemDeliveryInfo info;
    if (!build_delivery_info(&cat, &info, false)) {
        set_st("Missing prod.keys (dump with Lockpick_RCM_PRO)", true);
        CatalogFree(&cat);
        return;
    }

    u8 lcs_pass[16] = {0};
    if (!KeyExtractorGetLcsPassphrase(lcs_pass, NX2_APP_DIR)) {
        set_st("Failed extracting LCS passphrase (check prod.keys)", true);
        CatalogFree(&cat);
        return;
    }

    Result rc_ldn = ldnInitialize(LdnServiceType_System);
    if (R_FAILED(rc_ldn)) rc_ldn = ldnInitialize(LdnServiceType_User);
    if (R_FAILED(rc_ldn)) {
        memset(lcs_pass, 0, sizeof(lcs_pass));
        set_st("LDN init failed (launch from Album / Applet Mode)", true);
        CatalogFree(&cat);
        return;
    }

    bool ap_open = false, net_created = false;
    ldnSetProtocol(LdnProtocol_NX);
    ldnSetOperationMode(LdnOperationMode_HighSpeed);

    Result rc = ldnOpenAccessPoint();
    if (R_FAILED(rc)) {
        memset(lcs_pass, 0, sizeof(lcs_pass));
        set_st("ldnOpenAccessPoint failed (check Airplane Mode)", true);
        goto ldn_done;
    }
    ap_open = true;

    u32 tok = (u32)(armGetSystemTick() & 0xffffffffu);
    u8 adv[256];
    BuildLcsAdvertiseData(adv, "NX2Updater", tok, true, 1, 8, 0, true, g_carrier_tid, 0, g_carrier_disp);
    ldnSetAdvertiseData(adv, sizeof(adv));

    LdnSecurityConfig sec = {0};
    sec.security_mode = LdnSecurityMode_Product;
    sec.passphrase_size = sizeof(lcs_pass);
    memcpy(sec.passphrase, lcs_pass, sizeof(lcs_pass));
    memset(lcs_pass, 0, sizeof(lcs_pass));

    LdnUserConfig ucfg = {0};
    snprintf(ucfg.user_name, sizeof(ucfg.user_name), "LcsHost");

    LdnNetworkConfig ncfg = {0};
    ncfg.intent_id.local_communication_id = QLAUNCH_LOCAL_COMM_ID;
    ncfg.intent_id.scene_id = LCS_SCENE_ID;
    ncfg.node_count_max = 8;
    ncfg.local_communication_version = LCS_COMM_VERSION;

    rc = ldnCreateNetwork(&sec, &ucfg, &ncfg);
    if (R_FAILED(rc)) {
        if (rc == 0xc2cb) LogMsg("Error 0xc2cb: Launch Speed7 from ALBUM (Applet Mode), not Title Override!\n");
        set_st(rc == 0xc2cb ? "Error 0xc2cb: Reopen Speed7 from Album (Applet Mode)" : "ldnCreateNetwork failed", true);
        goto ldn_done;
    }
    net_created = true;

    BuildLcsAdvertiseData(adv, "NX2Updater", tok, true, 1, 8, 0, true, g_carrier_tid, 0x122189000ULL, g_carrier_disp);
    ldnSetAdvertiseData(adv, sizeof(adv));

    LdnNetworkInfo ni = {0};
    ldnGetNetworkInfo(&ni);
    u32 host_ip = ni.nodes[0].ip_addr.addr;

    NimServerState nim_st;
    LcsServerState lcs_st;
    if (!NimServerStart(&nim_st, &cat, false, true)) {
        set_st("Failed starting nim server on TCP 55556", true);
        goto ldn_done;
    }
    if (!LcsServerStart(&lcs_st, host_ip, &info, "NX2Updater", false)) {
        NimServerStop(&nim_st);
        set_st("Failed starting LCS lobby server on TCP 55555", true);
        goto ldn_done;
    }

    set_st("LDN Lobby Live (NX2Updater) - Join on Switch 2", false);
    bool adv_join = false, adv_xfer = false;

    while (!atomic_load(&g_stop)) {
        if (atomic_exchange(&g_trigger, false)) {
            LcsServerTriggerUpdate(&lcs_st);
        }
        bool joined = atomic_load(&lcs_st.client_joined);
        bool sent = atomic_load(&lcs_st.trigger_sent);
        bool cdone = atomic_load(&lcs_st.client_done);

        if (joined && !adv_join) {
            adv_join = true;
            BuildLcsAdvertiseData(adv, "NX2Updater", tok, true, 2, 8, 0, true, g_carrier_tid, 0x122189000ULL, g_carrier_disp);
            ldnSetAdvertiseData(adv, sizeof(adv));
            set_st("Switch 2 joined! Press [A] to trigger update", false);
        }
        if (adv_join && !joined && !cdone) {
            adv_join = false;
            adv_xfer = false;
            BuildLcsAdvertiseData(adv, "NX2Updater", tok, true, 1, 8, 0, true, g_carrier_tid, 0x122189000ULL, g_carrier_disp);
            ldnSetAdvertiseData(adv, sizeof(adv));
            set_st("LDN Lobby Live (NX2Updater) - Join on Switch 2", false);
        }
        if (sent && !adv_xfer) {
            adv_xfer = true;
            BuildLcsAdvertiseData(adv, "NX2Updater", tok, false, 2, 8, 2, true, g_carrier_tid, 0x122189000ULL, g_carrier_disp);
            ldnSetAdvertiseData(adv, sizeof(adv));
            set_st("Streaming 23.0.1 firmware to Switch 2...", false);
        }
        if (cdone) {
            pthread_mutex_lock(&g_mtx); g_st.done_ok = true; pthread_mutex_unlock(&g_mtx);
            set_st("Update transfer complete! Switch 2 will reboot to 23.0.1.", false);
        }

        pthread_mutex_lock(&g_mtx);
        g_st.ready_to_trigger = joined && !sent;
        g_st.client_connected = joined || atomic_load(&nim_st.client_connected);
        g_st.bytes_done = atomic_load(&nim_st.bytes_streamed);
        g_st.bytes_total = atomic_load(&nim_st.total_reported);
        g_st.metas_served = atomic_load(&nim_st.meta_served);
        g_st.files_served = atomic_load(&nim_st.content_served);
        pthread_mutex_unlock(&g_mtx);

        svcSleepThread(50000000ULL);
    }

    LcsServerStop(&lcs_st);
    NimServerStop(&nim_st);

ldn_done:
    if (net_created) ldnDestroyNetwork();
    if (ap_open) ldnCloseAccessPoint();
    ldnExit();
    CatalogFree(&cat);
}

static bool send_all_nb(int fd, const void *buf, size_t len) {
    const u8 *p = (const u8 *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n <= 0) {
            if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                svcSleepThread(1000000ULL);
                continue;
            }
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static void run_host_ap_exfat(void) {
    char fw_dir[512];
    if (!find_fw_dir(fw_dir, sizeof(fw_dir), true)) {
        LogMsg("Missing 23.0.1 exFAT package folder!\n");
        LogMsg("Place either the ~5 MB exfat/ files OR full NX2_23_0_1/ at:\n");
        LogMsg("  sdmc:/switch/Speed7/exfat/\n");
        LogMsg("  or sdmc:/switch/nx2-local-updater/firmwares/NX2_23_0_1/\n");
        set_st("Missing exfat/ or NX2_23_0_1/ folder on Switch 1 SD", true);
        return;
    }

    pthread_mutex_lock(&g_mtx); g_st.verifying = true; pthread_mutex_unlock(&g_mtx);
    set_st("Fast SHA-256 check on exFAT package (~5 MB)...", false);
    FirmwareCatalog cat;
    CatalogInit(&cat);
    bool cat_ok = CatalogLoad(&cat, fw_dir, true);
    pthread_mutex_lock(&g_mtx); g_st.verifying = false; pthread_mutex_unlock(&g_mtx);
    if (!cat_ok) {
        set_st("exFAT package check failed (check log)", true);
        CatalogFree(&cat);
        return;
    }

    NsSystemDeliveryInfo info;
    if (!build_delivery_info(&cat, &info, true)) {
        set_st("Missing prod.keys (dump with Lockpick_RCM_PRO)", true);
        CatalogFree(&cat);
        return;
    }

    set_st("Starting Speed7 Local AP...", false);
    if (!local_ap_start()) {
        set_st("Failed starting Local AP (check Airplane Mode)", true);
        CatalogFree(&cat);
        return;
    }

    uint32_t ap_ip_be = 0, ap_mask_be = 0;
    for (int i = 0; i < 160 && !atomic_load(&g_stop); i++) {
        if (local_ap_ip_mask(&ap_ip_be, &ap_mask_be)) break;
        svcSleepThread(50000000ULL);
    }
    if (ap_ip_be == 0) {
        set_st("Local AP did not come up (check Wi-Fi)", true);
        local_ap_stop();
        CatalogFree(&cat);
        return;
    }

    pthread_mutex_lock(&g_mtx);
    snprintf(g_st.ap_ssid, sizeof(g_st.ap_ssid), "%s", local_ap_ssid());
    snprintf(g_st.ap_pass, sizeof(g_st.ap_pass), "%s", local_ap_pass());
    snprintf(g_st.ap_ip, sizeof(g_st.ap_ip), "%s", local_ap_ip_str());
    pthread_mutex_unlock(&g_mtx);

    NimServerState nim_st;
    if (!NimServerStart(&nim_st, &cat, false, false)) {
        set_st("Failed starting nim server on TCP 55556", true);
        local_ap_stop();
        CatalogFree(&cat);
        return;
    }

    int udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    int tcp_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(udp_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(tcp_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    fcntl(udp_fd, F_SETFL, fcntl(udp_fd, F_GETFL, 0) | O_NONBLOCK);
    fcntl(tcp_fd, F_SETFL, fcntl(tcp_fd, F_GETFL, 0) | O_NONBLOCK);

    struct sockaddr_in baddr = {0};
    baddr.sin_family = AF_INET;
    baddr.sin_addr.s_addr = htonl(INADDR_ANY);
    baddr.sin_port = htons(LAN_CTRL_PORT);

    if (udp_fd < 0 || tcp_fd < 0 ||
        bind(udp_fd, (struct sockaddr *)&baddr, sizeof(baddr)) < 0 ||
        bind(tcp_fd, (struct sockaddr *)&baddr, sizeof(baddr)) < 0 ||
        listen(tcp_fd, 4) < 0) {
        set_st("Failed binding UDP/TCP 55555", true);
        if (udp_fd >= 0) close(udp_fd);
        if (tcp_fd >= 0) close(tcp_fd);
        NimServerStop(&nim_st);
        local_ap_stop();
        CatalogFree(&cat);
        return;
    }

    LogMsg("Local AP exFAT Server live on %s (%s / %s)\n", local_ap_ip_str(), local_ap_ssid(), local_ap_pass());
    set_st("Local AP Live - Connect Switch 2 & press [X] in exFAT Installer", false);

    while (!atomic_load(&g_stop)) {
        char req[64] = {0};
        struct sockaddr_in peer = {0};
        socklen_t plen = sizeof(peer);
        ssize_t n = recvfrom(udp_fd, req, sizeof(req) - 1, 0, (struct sockaddr *)&peer, &plen);
        if (n >= (ssize_t)strlen(LAN_DISC_REQ) && memcmp(req, LAN_DISC_REQ, strlen(LAN_DISC_REQ)) == 0) {
            LanDiscReply rep = {0};
            memcpy(rep.magic, "NX2E", 4);
            rep.version = 1;
            rep.server_ip_be = ap_ip_be;
            rep.info = info;
            sendto(udp_fd, &rep, sizeof(rep), 0, (struct sockaddr *)&peer, plen);
            LogMsg("ap-exfat: discovery reply sent to Switch 2\n");
        }

        struct sockaddr_in tpeer = {0};
        socklen_t tlen = sizeof(tpeer);
        int cli = accept(tcp_fd, (struct sockaddr *)&tpeer, &tlen);
        if (cli >= 0) {
            LanReadyPacket rdy = {0};
            memcpy(rdy.magic, "RDY0", 4);
            rdy.info = info;
            send_all_nb(cli, &rdy, sizeof(rdy));
            close(cli);
            LogMsg("ap-exfat: Switch 2 handshake OK -> RDY0 sent\n");
            set_st("Switch 2 connected - streaming exFAT driver...", false);
        }

        uint64_t bdone = atomic_load(&nim_st.bytes_streamed);
        uint64_t btot = atomic_load(&nim_st.total_reported);
        bool done_now = (btot > 0 && bdone >= btot);
        if (done_now) {
            set_st("Transfer OK! Press [A] on Switch 2 to apply & reboot.", false);
        }

        pthread_mutex_lock(&g_mtx);
        g_st.client_connected = (local_ap_client_count() > 0) || atomic_load(&nim_st.client_connected);
        g_st.bytes_done = bdone;
        g_st.bytes_total = btot;
        g_st.metas_served = atomic_load(&nim_st.meta_served);
        g_st.files_served = atomic_load(&nim_st.content_served);
        if (done_now) g_st.done_ok = true;
        pthread_mutex_unlock(&g_mtx);

        svcSleepThread(50000000ULL);
    }

    close(udp_fd);
    close(tcp_fd);
    NimServerStop(&nim_st);
    local_ap_stop();
    CatalogFree(&cat);
}

static void *nx2_worker(void *arg) {
    Nx2Mode mode = (Nx2Mode)(uintptr_t)arg;
    LogOpen(NX2_LOG_FILE);
    if (mode == NX2_MODE_HOST_LDN)           run_host_ldn();
    else if (mode == NX2_MODE_HOST_AP_EXFAT) run_host_ap_exfat();
    LogClose();

    pthread_mutex_lock(&g_mtx);
    g_st.running = false;
    g_st.verifying = false;
    g_st.ready_to_trigger = false;
    pthread_mutex_unlock(&g_mtx);
    return NULL;
}

int nx2_carrier_count(void) { return (int)(sizeof(kPresets) / sizeof(kPresets[0])); }
const Nx2CarrierPreset *nx2_carrier_get(int idx) {
    if (idx < 0 || idx >= nx2_carrier_count()) return &kPresets[0];
    return &kPresets[idx];
}

void nx2_set_carrier(uint64_t tid, uint32_t ver, const char *display_ver) {
    pthread_mutex_lock(&g_mtx);
    g_carrier_tid = tid;
    g_carrier_ver = ver;
    snprintf(g_carrier_disp, sizeof(g_carrier_disp), "%s", (display_ver && display_ver[0]) ? display_ver : "1.0.0");
    pthread_mutex_unlock(&g_mtx);
}

void nx2_get_carrier(uint64_t *tid, uint32_t *ver, char *display_ver, size_t disp_sz) {
    pthread_mutex_lock(&g_mtx);
    if (tid) *tid = g_carrier_tid;
    if (ver) *ver = g_carrier_ver;
    if (display_ver && disp_sz) snprintf(display_ver, disp_sz, "%s", g_carrier_disp);
    pthread_mutex_unlock(&g_mtx);
}

bool nx2_start(Nx2Mode mode) {
    nx2_stop();
    nx2_log_clear();

    pthread_mutex_lock(&g_mtx);
    memset(&g_st, 0, sizeof(g_st));
    g_st.mode = mode;
    g_st.running = true;
    snprintf(g_st.status, sizeof(g_st.status), "Starting...");
    pthread_mutex_unlock(&g_mtx);

    atomic_store(&g_stop, false);
    atomic_store(&g_trigger, false);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    int rc = pthread_create(&g_thr, &attr, nx2_worker, (void *)(uintptr_t)mode);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        set_st("Failed creating worker thread", true);
        pthread_mutex_lock(&g_mtx);
        g_st.running = false;
        pthread_mutex_unlock(&g_mtx);
        return false;
    }
    g_thr_valid = true;
    return true;
}

void nx2_stop(void) {
    atomic_store(&g_stop, true);
    if (g_thr_valid) {
        pthread_join(g_thr, NULL);
        g_thr_valid = false;
    }
    pthread_mutex_lock(&g_mtx);
    memset(&g_st, 0, sizeof(g_st));
    pthread_mutex_unlock(&g_mtx);
}

bool nx2_is_running(void) {
    pthread_mutex_lock(&g_mtx);
    bool r = g_st.running;
    pthread_mutex_unlock(&g_mtx);
    return r;
}

void nx2_trigger_update(void) { atomic_store(&g_trigger, true); }

void nx2_get_status(Nx2Status *out) {
    if (!out) return;
    pthread_mutex_lock(&g_mtx);
    *out = g_st;
    pthread_mutex_unlock(&g_mtx);
}

void nx2_get_log(char *out, size_t out_sz) { nx2_log_copy(out, out_sz); }

void nx2_check_prereqs(bool exfat_mode, Nx2Prereqs *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    static const char *const kKeyPaths[] = {
        "sdmc:/switch/nx2-local-updater/prod.keys",
        "sdmc:/switch/Speed7/prod.keys",
        "sdmc:/switch/prod.keys"
    };
    for (size_t i = 0; i < sizeof(kKeyPaths) / sizeof(kKeyPaths[0]); i++) {
        if (access(kKeyPaths[i], R_OK) == 0) {
            out->has_prod_keys = true;
            snprintf(out->keys_path, sizeof(out->keys_path), "%s", kKeyPaths[i]);
            break;
        }
    }

    char fdir[512];
    if (find_fw_dir(fdir, sizeof(fdir), exfat_mode)) {
        out->has_fw_dir = true;
        snprintf(out->fw_path, sizeof(out->fw_path), "%s", fdir);
    }
}