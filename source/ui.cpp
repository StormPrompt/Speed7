#include <switch.h>

#include <algorithm>
#include <cfloat>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "imgui_compat.h"
#include "gfx.h"
#include "logo_data.h"

extern "C" {
#include "app.h"
#include "seedsow.h"
#include "carry.h"
#include "seed7.h"
#include "debuglog.h"
#include "httpd.h"
#include "ldn_route.h"
#include "library.h"
#include "local_ap.h"
#include "remote_js.h"
#include "live.h"
#include "record.h"
#include "settings.h"
#include "temp_ftp.h"
#include "update.h"
#include "switch_init.h"
#include "usb_composite.h"
#include "usb_worker.h"
#include "nx2_core.h"

extern "C" const char *seed7_preview_text(void);
}

extern "C" {
extern const unsigned char font_regular_ttf[];
extern const unsigned long font_regular_ttf_size;
extern const unsigned char font_bold_ttf[];
extern const unsigned long font_bold_ttf_size;
extern const unsigned char font_mono_ttf[];
extern const unsigned long font_mono_ttf_size;
}

namespace platform {
ImFont *font_regular = nullptr;
ImFont *font_bold = nullptr;
ImFont *font_mono = nullptr;
bool g_windowed = false;
float g_density = 1.0f;
}  // namespace platform

namespace {

constexpr float W = 1920.0f;
constexpr float H = 1080.0f;
constexpr float MARGIN = 36.0f;
constexpr float GAP = 24.0f;
constexpr float TOP = 104.0f;
constexpr float BOTTOM = 92.0f;
constexpr float LIST_X = MARGIN;
constexpr float LIST_Y = TOP + 14.0f;
constexpr float LIST_W = 1120.0f;
constexpr float LIST_H = H - BOTTOM - LIST_Y - 14.0f;
constexpr float SIDE_X = LIST_X + LIST_W + GAP;
constexpr float SIDE_W = W - MARGIN - SIDE_X;
constexpr float SIDE_Y = LIST_Y;
constexpr float SIDE_H = LIST_H;
constexpr float ROW_H = 88.0f;
constexpr float ROW_GAP = 12.0f;
constexpr float ROW_TOP = 96.0f;

enum Action {
    ACT_NONE,
    ACT_UP,
    ACT_DOWN,
    ACT_LEFT,
    ACT_RIGHT,
    ACT_CROSS,
    ACT_CIRCLE,
    ACT_SQUARE,
    ACT_TRIANGLE,
    ACT_L1,
    ACT_L2,
    ACT_R1,
    ACT_R2,
    ACT_OPTIONS,
    ACT_TOUCHPAD,
};

namespace draw {
// Lifted + slightly warmed from the original near-black navy so the warm Speed7
// mark no longer sits on a cold black hole, while staying dark enough for the
// light text/accents to keep their contrast.
const ImU32 BG = IM_COL32(26, 28, 38, 255);
const ImU32 PANEL = IM_COL32(34, 38, 54, 255);
const ImU32 PANEL2 = IM_COL32(46, 52, 72, 255);
const ImU32 LINE = IM_COL32(58, 66, 92, 255);
const ImU32 TEXT = IM_COL32(232, 237, 245, 255);
const ImU32 MUTED = IM_COL32(142, 154, 179, 255);
const ImU32 ACCENT = IM_COL32(47, 140, 255, 255);
const ImU32 ACCENT2 = IM_COL32(255, 196, 64, 255);
const ImU32 OK = IM_COL32(60, 207, 145, 255);
const ImU32 ERR = IM_COL32(255, 107, 107, 255);
const ImU32 SEL = IM_COL32(36, 70, 122, 255);
const ImU32 RED = IM_COL32(227, 38, 54, 255);
const ImU32 RED_HOT = IM_COL32(255, 64, 82, 255);
const ImU32 GOLD = IM_COL32(217, 182, 94, 255);
const ImU32 WHITE = IM_COL32(255, 255, 255, 255);

ImDrawList *dl() { return ImGui::GetBackgroundDrawList(); }

ImFont *pick(bool bold) { return bold ? platform::font_bold : platform::font_regular; }

ImVec2 text_size(float size, const char *t, bool bold = false) {
    return pick(bold)->CalcTextSizeA(size, FLT_MAX, 0, t);
}

void text(float x, float y, float size, ImU32 col, const char *t, bool bold = false) {
    dl()->AddText(pick(bold), size, ImVec2(x, y), col, t);
}

// Draw text centred on a point using the glyph INK bounds (not the em box), so
// single letters/labels sit truly centred -- the fix for A/B/X/Y badges riding
// high inside their circles.
void text_centered(float cx, float cy, float size, ImU32 col, const char *t, bool bold = false) {
    float x0, y0, x1, y1;
    gfx::text_ink_box(pick(bold)->id, size, t, &x0, &y0, &x1, &y1);
    dl()->AddText(pick(bold), size, ImVec2(cx - (x0 + x1) * 0.5f, cy - (y0 + y1) * 0.5f), col, t);
}

// Left-aligned at x, but vertically centred on cy via ink bounds (for chips/tags).
void text_vcenter(float x, float cy, float size, ImU32 col, const char *t, bool bold = false) {
    float x0, y0, x1, y1;
    gfx::text_ink_box(pick(bold)->id, size, t, &x0, &y0, &x1, &y1);
    dl()->AddText(pick(bold), size, ImVec2(x, cy - (y0 + y1) * 0.5f), col, t);
}

void text_clip(float x, float y, float size, ImU32 col, const char *t, float max_w,
               bool bold = false) {
    ImFont *f = pick(bold);
    if (f->CalcTextSizeA(size, FLT_MAX, 0, t).x <= max_w) {
        dl()->AddText(f, size, ImVec2(x, y), col, t);
        return;
    }
    float ell = f->CalcTextSizeA(size, FLT_MAX, 0, "...").x;
    const char *end = t + strlen(t);
    while (end > t && f->CalcTextSizeA(size, FLT_MAX, 0, t, end).x + ell > max_w) {
        end--;
        while (end > t && ((unsigned char)*end & 0xC0) == 0x80) end--;
    }
    dl()->AddText(f, size, ImVec2(x, y), col, t, end);
    float w = f->CalcTextSizeA(size, FLT_MAX, 0, t, end).x;
    dl()->AddText(f, size, ImVec2(x + w, y), col, "...");
}

void rect(float x, float y, float w, float h, ImU32 col, float rounding = 0) {
    dl()->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), col, rounding);
}

void frame(float x, float y, float w, float h, ImU32 col, float rounding = 0, float thick = 2) {
    dl()->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), col, rounding, ImDrawFlags_None, thick);
}

void checkmark(float cx, float cy, float sz, ImU32 col, float thick = 3.0f) {
    ImDrawList *d = dl();
    ImVec2 p0(cx - sz * 0.36f, cy + sz * 0.04f);
    ImVec2 p1(cx - sz * 0.08f, cy + sz * 0.32f);
    ImVec2 p2(cx + sz * 0.38f, cy - sz * 0.28f);
    d->AddLine(p0, p1, col, thick);
    d->AddLine(p1, p2, col, thick);
}

float button(float x, float y, float s, Action a) {
    ImDrawList *d = dl();
    const float r = s / 2;
    const ImVec2 c(x + r, y + r);
    const char *label = nullptr;
    switch (a) {
        case ACT_CROSS:
        case ACT_CIRCLE:
        case ACT_SQUARE:
        case ACT_TRIANGLE: {
            const char *letter = a == ACT_CROSS ? "A" : a == ACT_CIRCLE ? "B" : a == ACT_SQUARE ? "Y" : "X";
            ImU32 col = a == ACT_CROSS   ? IM_COL32(124, 168, 255, 255)
                        : a == ACT_CIRCLE ? IM_COL32(255, 107, 129, 255)
                        : a == ACT_SQUARE ? IM_COL32(241, 154, 222, 255)
                                          : IM_COL32(63, 224, 181, 255);
            d->AddCircleFilled(c, r, IM_COL32(32, 44, 70, 255), 32);
            d->AddCircle(c, r - 1.5f, col, 32, 2.0f);
            float fs = s * 0.58f;
            text_centered(c.x, c.y, fs, col, letter, true);
            return s;
        }
        case ACT_OPTIONS:
        case ACT_TOUCHPAD: {
            const float bar = s * 0.12f, arm = s * 0.25f;
            d->AddCircle(c, r - 2.0f, MUTED, 28, 2.0f);
            d->AddRectFilled(ImVec2(c.x - arm, c.y - bar / 2), ImVec2(c.x + arm, c.y + bar / 2), MUTED,
                             bar * 0.35f);
            if (a == ACT_OPTIONS) {
                d->AddRectFilled(ImVec2(c.x - bar / 2, c.y - arm), ImVec2(c.x + bar / 2, c.y + arm), MUTED,
                                 bar * 0.35f);
            }
            return s;
        }
        case ACT_L1: label = "L"; break;
        case ACT_L2: label = "ZL"; break;
        case ACT_R1: label = "R"; break;
        case ACT_R2: label = "ZR"; break;
        case ACT_UP:
        case ACT_DOWN:
        case ACT_LEFT:
        case ACT_RIGHT: {
            // Switch 1 4-button D-pad + Left Thumbstick
            float off = s * 0.30f, br = s * 0.165f;
            ImU32 fill = IM_COL32(46, 56, 82, 255), rim = IM_COL32(206, 216, 232, 255);
            ImVec2 pts[4] = {
                ImVec2(c.x, c.y - off), ImVec2(c.x, c.y + off),
                ImVec2(c.x - off, c.y), ImVec2(c.x + off, c.y)
            };
            for (int i = 0; i < 4; i++) {
                d->AddCircleFilled(pts[i], br, fill, 20);
                d->AddCircle(pts[i], br, rim, 20, 1.8f);
            }
            float gap = 8.0f;
            ImVec2 lc(x + s + gap + r, c.y);
            d->AddCircle(lc, r - 1.5f, MUTED, 28, 1.8f);
            d->AddCircleFilled(lc, r * 0.72f, fill, 28);
            d->AddCircle(lc, r * 0.72f, rim, 28, 1.8f);
            text_centered(lc.x, lc.y, s * 0.38f, TEXT, "L", true);
            return s * 2.0f + gap;
        }
        default: return 0;
    }
    float fs = s * 0.48f;
    ImVec2 ts = text_size(fs, label, true);
    float w = ts.x + s * 0.60f;
    if (w < s * 0.92f) w = s * 0.92f;
    d->AddRect(ImVec2(x, y + s * 0.14f), ImVec2(x + w, y + s * 0.86f),
               MUTED, s * 0.28f, ImDrawFlags_None, 2.0f);
    text_centered(x + w * 0.5f, y + s * 0.5f, fs, MUTED, label, true);
    return w;
}

float hint(float x, float y, Action a, const char *caption) {
    const float s = 44;
    float w = button(x, y, s, a);
    if (w <= 0) return 0;
    text(x + w + 12, y + (s - 30) / 2 - 1, 30, MUTED, caption);
    return w + 10 + text_size(30, caption).x + 24;
}


float wordmark(float x, float y, float size) {
    // Speedy Seed icon: forward-slanted emblem + motion trails + speed streaks + bolt.
    static gfx::Color *speedy_rgba = nullptr;
    static int speedy_w = 0, speedy_h = 0;
    if (!speedy_rgba && seed7_logo_w > 0 && seed7_logo_h > 0) {
        int sw = seed7_logo_w, sh = seed7_logo_h;
        int pad_l = sh / 3;
        int shear_max = (int)(sh * 0.24f) + 2;
        speedy_w = sw + pad_l + shear_max;
        speedy_h = sh;
        speedy_rgba = (gfx::Color *)calloc((size_t)speedy_w * (size_t)speedy_h, sizeof(gfx::Color));
        if (speedy_rgba) {
            auto blend_px = [&](int dx, int dy, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
                if (dx < 0 || dx >= speedy_w || dy < 0 || dy >= speedy_h || a == 0) return;
                gfx::Color &dst = speedy_rgba[(size_t)dy * (size_t)speedy_w + (size_t)dx];
                uint8_t dr = (uint8_t)(dst & 0xFFu);
                uint8_t dg = (uint8_t)((dst >> 8) & 0xFFu);
                uint8_t db = (uint8_t)((dst >> 16) & 0xFFu);
                uint8_t da = (uint8_t)((dst >> 24) & 0xFFu);
                unsigned ia = 255u - a;
                uint8_t nr = (uint8_t)((r * a + dr * ia) / 255u);
                uint8_t ng = (uint8_t)((g * a + dg * ia) / 255u);
                uint8_t nb = (uint8_t)((b * a + db * ia) / 255u);
                unsigned oa = a + (da * ia) / 255u;
                uint8_t na = (uint8_t)(oa > 255u ? 255u : oa);
                dst = (gfx::Color)nr | ((gfx::Color)ng << 8) | ((gfx::Color)nb << 16) | ((gfx::Color)na << 24);
            };
            const int trails[2][4] = {
                { -pad_l + 2,  56, 186, 255 },
                { -pad_l / 2, 255, 196,  64 },
            };
            const int t_alpha[2] = { 95, 145 };
            for (int t = 0; t < 2; t++) {
                for (int sy = 0; sy < sh; sy++) {
                    int shear = (int)((float)(sh - 1 - sy) * 0.24f);
                    for (int sx = 0; sx < sw; sx++) {
                        gfx::Color sp = seed7_logo_rgba[(size_t)sy * (size_t)sw + (size_t)sx];
                        uint8_t sa = (uint8_t)((sp >> 24) & 0xFFu);
                        if (sa < 20) continue;
                        uint8_t a = (uint8_t)((sa * t_alpha[t]) / 255);
                        blend_px(sx + pad_l + shear + trails[t][0], sy,
                                 (uint8_t)trails[t][1], (uint8_t)trails[t][2], (uint8_t)trails[t][3], a);
                    }
                }
            }
            for (int sy = 0; sy < sh; sy++) {
                int shear = (int)((float)(sh - 1 - sy) * 0.24f);
                for (int sx = 0; sx < sw; sx++) {
                    gfx::Color sp = seed7_logo_rgba[(size_t)sy * (size_t)sw + (size_t)sx];
                    blend_px(sx + pad_l + shear, sy,
                             (uint8_t)(sp & 0xFFu),
                             (uint8_t)((sp >> 8) & 0xFFu),
                             (uint8_t)((sp >> 16) & 0xFFu),
                             (uint8_t)((sp >> 24) & 0xFFu));
                }
            }
        }
    }

    ImDrawList *d = dl();
    float mh = size * 1.24f;
    float my = y - (mh - size) * 0.5f;
    float streak_w = size * 0.36f;

    const float ly[3] = { my + mh * 0.24f, my + mh * 0.50f, my + mh * 0.76f };
    const float ll[3] = { streak_w * 0.78f, streak_w * 1.05f, streak_w * 0.65f };
    const ImU32 lc[3] = { IM_COL32(255, 196, 64, 230), IM_COL32(80, 195, 255, 240), IM_COL32(255, 196, 64, 190) };
    for (int i = 0; i < 3; i++) {
        float x1 = x + streak_w + 4.0f - (float)i * 2.5f;
        float x0 = x1 - ll[i];
        d->AddLine(ImVec2(x0, ly[i]), ImVec2(x1, ly[i]), lc[i], i == 1 ? 3.4f : 2.6f);
    }

    float ix = x + streak_w * 0.65f;
    float mw = speedy_rgba ? (mh * (float)speedy_w / (float)speedy_h)
                           : (mh * (float)seed7_logo_w / (float)seed7_logo_h);
    if (speedy_rgba)
        gfx::blit_rgba(ix, my, mw, mh, speedy_rgba, speedy_w, speedy_h);
    else
        gfx::blit_rgba(ix, my, mw, mh, seed7_logo_rgba, seed7_logo_w, seed7_logo_h);

    float tx = ix + mw + 12.0f;
    ImFont *f = platform::font_bold;
    const ImU32 cream = IM_COL32(240, 236, 228, 255), ochre = IM_COL32(181, 101, 29, 255);
    d->AddText(f, size, ImVec2(tx, y), cream, "Speed");
    float w1 = f->CalcTextSizeA(size, FLT_MAX, 0, "Speed").x;
    d->AddText(f, size, ImVec2(tx + w1, y), ochre, "7");
    float w2 = f->CalcTextSizeA(size, FLT_MAX, 0, "7").x;
    return (tx + w1 + w2) - x;
}

void panel(float x, float y, float w, float h) {
    rect(x, y, w, h, PANEL, 16);
    frame(x, y, w, h, LINE, 16, 1.5f);
}

float pill(float x, float y, const char *label, ImU32 dot) {
    ImVec2 ts = text_size(22, label, true);
    const float w = ts.x + 50, h = 40;
    rect(x, y, w, h, PANEL2, 20);
    frame(x, y, w, h, LINE, 20, 1.0f);
    dl()->AddCircleFilled(ImVec2(x + 20, y + h / 2), 6, dot, 12);
    text(x + 34, y + (h - ts.y) / 2 - 1, 22, TEXT, label, true);
    return w;
}

void red_button(float x, float y, float w, float h, const char *label, bool focused) {
    ImDrawList *d = dl();
    if (focused) d->AddRectFilled(ImVec2(x - 6, y - 6), ImVec2(x + w + 6, y + h + 6),
                                  IM_COL32(255, 255, 255, 26), h * 0.18f);
    d->AddRectFilled(ImVec2(x, y + 6), ImVec2(x + w, y + h + 6), IM_COL32(0, 0, 0, 90), h * 0.16f);
    d->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), RED, h * 0.16f);
    if (focused) d->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(255, 255, 255, 210),
                            h * 0.16f, ImDrawFlags_None, 3.0f);
    ImVec2 ts = text_size(48, label, true);
    d->AddText(platform::font_bold, 48, ImVec2(x + (w - ts.x) / 2, y + (h - ts.y) / 2 - 2), WHITE,
               label);
}

void accent_button(float x, float y, float w, float h, const char *label, bool focused) {
    rect(x, y, w, h, focused ? ACCENT : PANEL2, 12);
    frame(x, y, w, h, focused ? WHITE : LINE, 12, focused ? 2.5f : 1.5f);
    ImVec2 ts = text_size(30, label, true);
    text(x + (w - ts.x) / 2, y + (h - ts.y) / 2, 30, focused ? WHITE : TEXT, label, true);
}

void file_icon(float x, float y, float s, ImU32 col) {
    ImDrawList *d = dl();
    float w = s * 0.72f;
    float fold = s * 0.24f;
    float x0 = x + (s - w) / 2;
    d->AddRectFilled(ImVec2(x0, y + s * 0.08f), ImVec2(x0 + w - fold, y + s * 0.92f), col, 2);
    d->AddRectFilled(ImVec2(x0, y + s * 0.08f + fold), ImVec2(x0 + w, y + s * 0.92f), col, 2);
    d->AddTriangleFilled(ImVec2(x0 + w - fold, y + s * 0.08f), ImVec2(x0 + w, y + s * 0.08f + fold),
                         ImVec2(x0 + w - fold, y + s * 0.08f + fold), IM_COL32(200, 210, 228, 255));
}

void spinner(float cx, float cy, float r, ImU32 col) {
    float t = (float)ImGui::GetTime() * 6.0f;
    ImDrawList *d = dl();
    d->PathClear();
    d->PathArcTo(ImVec2(cx, cy), r, t, t + 4.2f, 24);
    d->PathStroke(col, ImDrawFlags_None, 4.0f);
}
}  // namespace draw

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool hit(float tx, float ty) const { return w > 0 && h > 0 && tx >= x && tx <= x + w && ty >= y && ty <= y + h; }
};

struct Input {
    bool up = false, down = false, left = false, right = false;
    bool a = false, b = false, x = false, y = false, plus = false, minus = false;
    bool l = false, r = false, zl = false, zr = false;
    bool plus_held = false;
    bool minus_held = false;
    bool touch = false;
    bool touch_down = false, touch_up = false, touch_held = false;
    float tx = 0, ty = 0;
};

struct Hint {
    Action a;
    const char *text;
};

// ---- layout ----
constexpr float TABS_Y = 28.0f;
constexpr float CONTENT_Y = TOP + 24.0f;
constexpr float CONTENT_H = H - BOTTOM - CONTENT_Y - 24.0f;
constexpr float COL_GAP = 24.0f;
constexpr float SEND_LIST_W = 1120.0f;

enum Tab { TAB_SEND = 0, TAB_LIVE = 1, TAB_LDN = 2, TAB_JS = 3, TAB_ARTEMIS_LOADER = 4, TAB_WIZARD = 5, TAB_NX2_FW = 6, TAB_NX2_EXFAT = 7 };
enum Overlay { OV_NONE, OV_RUNNING, OV_RESULT };
enum Mode { MODE_TEXT, MODE_SCRIPT, MODE_CHAT, MODE_JS, MODE_ARTEMIS, MODE_UNKNOWN };

NWindow *g_win = nullptr;
Framebuffer g_fb;
bool g_fb_ready = false;
// The UI renders DIRECTLY into the framebuffer back-buffer each frame (acquired
// in frame_begin, presented in frame_end) -- no separate offscreen canvas. That
// avoids a second full-screen buffer (several MB), which matters because on an
// hbmenu relaunch the process memory is tight and the nvInitialize allocation can
// otherwise fail. g_fb_cur holds the buffer acquired for the current frame.
uint32_t *g_fb_cur = nullptr;
int g_render_w = (int)W;
int g_render_h = (int)H;
float g_render_scale = 1.0f;
PadState g_pad;
bool g_touch_ready = false;
uint64_t g_last_frame = 0;
uint64_t g_prev_buttons = 0;
bool g_prev_touch = false;
uint64_t g_plus_start = 0;

Tab g_tab = TAB_WIZARD;
Overlay g_overlay = OV_NONE;

Seed7Entry g_entries[64];
Mode g_modes[64];
int g_count = 0;
int g_cursor = 0;
int g_first = 0;
uint64_t g_last_refresh = 0;
bool g_quit = false;
char g_toast[192] = {0};
uint64_t g_toast_until = 0;

char g_preview[8][160];
int g_preview_count = 0;
char g_preview_name[160] = {0};


static unsigned g_pre_seen = 0;
static int  g_pre_modal = 0;      /* 1 LDN, 2 JS(net), 3 Seedsow(net) */
static bool g_js_wifi_banner = false;
static bool g_js_auto_scan = false;
static bool g_js_auto_paused = false;
static uint64_t g_js_auto_next = 0;
static uint64_t g_js_ap_client_since = 0;
static int  g_pre_guide_doc = -1; /* HELP_DOCS index the popup's "open guide" button jumps to */
static bool g_usb_modal = false;
static bool g_airplane_modal = false;
static bool g_disclaimer_modal = false;
static bool g_disclaimer_dont_show = false;
static Rect g_disc_chk_rect;
static Rect g_disc_btn_rects[2];

enum WizardStep { WIZ_CONNECT = 0, WIZ_INJECT = 1, WIZ_RECONNECT = 2, WIZ_SEND = 3 };
static WizardStep g_wiz_step = WIZ_CONNECT;
static bool     g_wiz_ap_attempted = false;
static bool     g_wiz_ldn_started = false;
static bool     g_wiz_ldn_join_sent = false;
static bool     g_wiz_ldn_inject_sent = false;
static uint64_t g_wiz_ldn_next_scan = 0;
static uint64_t g_wiz_ldn_done_at = 0;
static bool     g_wiz_ldn_auto_paused = false;
static int      g_wiz_ldn_sel = 0;
static bool     g_wiz_ap_restarted = false;
static uint64_t g_wiz_probe_next = 0;
static uint64_t g_wiz_recon_ap_at = 0;
static uint64_t g_wiz_recon_cli_at = 0;
static bool     g_wiz_recon_auto_paused = false;
static bool     g_wiz_send_ack = true;
static constexpr int WIZ_PREV_COUNT = 20;
static int      g_wiz_preview_idx = -1;
static constexpr int NX2_FW_PREV_COUNT = 6;
static constexpr int NX2_EXFAT_PREV_COUNT = 5;
static int      g_nx2_fw_preview = -1;
static int      g_nx2_exfat_preview = -1;
static int      g_nx2_carrier_idx = 0;
static int      g_wiz_js_scroll = 0;
static Rect     g_wiz_primary_rect;
static Rect     g_wiz_sec_rect;
static Rect     g_wiz_help_rect;
static Rect     g_wiz_list_rects[12];

static bool     g_tools_intro_skip = false;
static bool     g_tools_intro_modal = false;
static bool     g_tools_intro_chk = false;
static bool     g_tools_intro_seen = false;
static int      g_tools_intro_sel = 0;
static Rect     g_tools_intro_card_rects[7];
static Rect     g_tools_intro_chk_rect;
static Rect     g_tools_intro_close_rect;
static const Tab kOrigToolTabs[7] = {
    TAB_LDN, TAB_JS, TAB_ARTEMIS_LOADER, TAB_SEND, TAB_LIVE, TAB_NX2_FW, TAB_NX2_EXFAT
};

static bool tools_intro_load_skip(void) {
    char path[512];
    snprintf(path, sizeof(path), "%s/.skip_tools_intro", SEED7_DIR);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

static void tools_intro_save_skip(bool skip) {
    char path[512];
    snprintf(path, sizeof(path), "%s/.skip_tools_intro", SEED7_DIR);
    g_tools_intro_skip = skip;
    if (skip) {
        FILE *f = fopen(path, "wb");
        if (f) { fputc('1', f); fclose(f); }
    } else {
        remove(path);
    }
}

static bool     g_explain_modal = false;
static int      g_explain_page = 0;   /* 0 = This Step, 1 = How Speed7 Works */
static Rect     g_explain_tab_rects[2];
static Rect     g_explain_close_rect;
static inline bool is_wireless_enabled(void) {
    bool on = true;
    Result rc = nifmIsWirelessCommunicationEnabled(&on);
    return R_FAILED(rc) || on;
}

/* Per-payload confirmation popup (set from the .Speed7 file's ---POPUP block).
 * When pending != 0, the modal is shown and A/B dispatches to the right sender. */
enum PayloadLaunch { PL_NONE = 0, PL_USB = 1, PL_JS = 2, PL_ARTEMIS = 3 };
static int  g_launch_popup_pending = PL_NONE;
static char g_launch_popup_text[SEED7_POPUP_MAX] = {0};
static char g_launch_popup_name[160] = {0};
static int  g_launch_popup_sel = 0; /* 0 = Cancel, 1 = Confirm (A) */
static Rect g_launch_popup_rects[2];
static bool launch_popup_gate(int action, const char *name);
static void launch_popup_clear(void);
void launch_popup_commit(void);
void draw_launch_popup(void);
static Rect g_modal_close;
static inline bool usb_link_ready(const UsbCompositeStatus *u) {
    return u && u->initialized && u->pad_ready && u->kbd_ready;
}
Rect g_ldn_scan_rect;
Rect g_ldn_send_rect;
Rect g_ldn_test_rect;
Rect g_ldn_js_rect;    // stage 3: jump to the CIV 7 Payload tab
Rect g_ldn_row_rects[24];
int g_ldn_row_ent[24];   // network row -> scan item index
int g_ldn_row_count = 0;
int g_ldn_selected = 0;
Rect g_ldn_pay_rects[64];
int g_ldn_pay_ent[64];   // payload row -> g_entries index
int g_ldn_pay_count = 0;
int g_ldn_pay_sel = 0;   // focused payload row (d-pad)
char g_ldn_pay_name[128] = {0};  // selected payload file name

// ---- LDN / JS redesign: focus + modal state ----
// Which column holds the d-pad focus: the file/lobby list, or the action
// buttons on the right. Left/Right toggles it; Up/Down moves within it.
enum ColFocus { COL_LIST = 0, COL_ACTIONS = 1 };
int g_ldn_focus = COL_LIST;
int g_ldn_act = 0;             // focused action-button index
int g_ldn_act_count = 0;
Rect g_ldn_act_rects[4];
enum LdnModal { LM_NONE = 0, LM_LEAVE = 1 };
int g_ldn_modal = LM_NONE;
int g_ldn_modal_sel = 0;       // 0 = Stay, 1 = Leave
int g_ldn_pending_tab = -1;    // tab to open after confirming leave (-1 = stay)
int g_ldn_err_sel = 0;         // join-failed overlay: 0 = Try again, 1 = Back
Rect g_ldn_err_rects[2];
Rect g_ldn_modal_rects[2];
uint64_t g_ldn_scan_at = 0;    // when the last scan completed (for "N s ago")

// ---- CIV 7 Payload tab ----
Rect g_js_scan_rect;
Rect g_js_reset_rect;
Rect g_js_send_rect;
Rect g_js_row_rects[64];
char g_js_names[64][128];
char g_js_descs[64][128];
bool g_js_favs[64];
bool g_js_is_last[64];
int g_js_count = 0;
int g_js_selected = 0;
static int g_js_finder_sel = 0;
static Rect g_js_finder_rects[16];
static Rect g_js_rescan_rect;    // "Rescan" chip in the finder's list header
static Rect g_js_act_rects[4];   // the right column's stacked action buttons
static int g_js_act = 0;         // focused action button
int g_js_first = 0;
int g_js_focus = COL_LIST;       // list vs the action column
uint64_t g_js_refresh_at = 0;    // throttle directory listing
uint64_t g_js_persist_armed = 0; // when a persist write was armed (0 = not armed)
uint64_t g_js_scan_at = 0;       // when the last loader scan finished
bool g_js_done_ack = false;      // user has moved on from the Done panel

Rect g_menu_item_rects[8];
int g_menu_item_count = 0;
int g_menu_sel = 0;
static int g_help_sel = 0;
#define DOC_MAX_LINES 1400
// Per-line storage. Must be large enough to hold the longest width-wrapped line,
// or lines get truncated mid-sentence (and the dropped text never wraps). The
// wrap loop also caps lines to this byte budget so a very narrow line can't
// overflow it.
#define DOC_LINE_CAP 256
// The guide reader fills ~90% of the 1920x1080 screen; wrapping happens at load
// time so it must match the reader's content width.
#define DOC_PANEL_W 1728
#define DOC_PANEL_H 972
#define DOC_CONTENT_W (DOC_PANEL_W - 80)
// A rendered guide is a flat list of visual lines, each tagged with a block
// kind (so the drawer can give it a size/weight/colour), an x offset for the
// text, and a marker (bullet dot / quote bar) drawn only on its first line.
enum DocKind { DK_BLANK = 0, DK_H1, DK_H2, DK_H3, DK_BODY, DK_BULLET, DK_NUM, DK_QUOTE, DK_RULE };
static char          g_doc_lines[DOC_MAX_LINES][DOC_LINE_CAP];
static unsigned char g_doc_kind[DOC_MAX_LINES];
static short         g_doc_x[DOC_MAX_LINES];    // text x, px from content-left
static unsigned char g_doc_mark[DOC_MAX_LINES]; // 0 none, 1 bullet dot, 2 quote bar
static int g_doc_count = 0;
static int g_doc_scroll = 0;
static const char *HELP_DOCS[4] = {"CIV7-CivSwitch-tutorial.md", "CIV7-RemoteJs-tutorial.md", "Seedsow-Artemis-Tutorial.md", "90dns-tutorial.md"};
static const char *HELP_TITLES[4] = {"Civ 7 - CivSwitch LDN", "Civ 7 - Remote JS Loader", "Seedsow - Artemis Loader", "90DNS on Switch 2"};
static const int HELP_DOC_COUNT = (int)(sizeof(HELP_DOCS) / sizeof(HELP_DOCS[0]));

// Font size + weight for a block kind (also used to wrap at load time so the
// wrap width matches what actually gets drawn).
static void doc_style(int kind, float *size, bool *bold, ImU32 *col) {
    switch (kind) {
        case DK_H1:     *size = 52; *bold = true;  *col = draw::ACCENT2; break;
        case DK_H2:     *size = 44; *bold = true;  *col = draw::TEXT;    break;
        case DK_H3:     *size = 36; *bold = true;  *col = draw::ACCENT;  break;
        case DK_QUOTE:  *size = 34; *bold = false; *col = draw::GOLD;    break;
        case DK_BULLET:
        case DK_NUM:
        case DK_BODY:   *size = 34; *bold = false; *col = draw::TEXT;    break;
        default:        *size = 34; *bold = false; *col = draw::MUTED;   break;
    }
}

// Fold the handful of non-ASCII code points these guides use (curly quotes,
// non-breaking hyphens, en/em dashes, ellipsis, arrows, nbsp) down to ASCII so
// the bitmap font never renders a tofu box. Unknown multibyte runs are dropped.
static void doc_unicode(const char *src, char *dst, size_t dstsz) {
    const unsigned char *s = (const unsigned char *)src;
    size_t o = 0;
    while (*s && o + 4 < dstsz) {
        unsigned char c = *s;
        if (c < 0x80) { dst[o++] = (char)c; s++; continue; }
        if (c == 0xC2 && s[1] == 0xA0) { dst[o++] = ' '; s += 2; continue; }
        if (c == 0xE2 && s[1] == 0x80) {
            const char *rep = "";
            switch (s[2]) {
                case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0xA2: rep = "-"; break;
                case 0x98: case 0x99: rep = "'"; break;
                case 0x9C: case 0x9D: rep = "\""; break;
                case 0xA6: rep = "..."; break;
                default: rep = ""; break;
            }
            for (const char *r = rep; *r && o + 1 < dstsz; r++) dst[o++] = *r;
            s += 3; continue;
        }
        if (c == 0xE2 && s[1] == 0x86 && s[2] == 0x92) { // right arrow
            if (o + 2 < dstsz) { dst[o++] = '-'; dst[o++] = '>'; }
            s += 3; continue;
        }
        if (c >= 0xF0) s += 4; else if (c >= 0xE0) s += 3; else if (c >= 0xC0) s += 2; else s++;
    }
    dst[o] = 0;
}

// Strip inline markdown from an ASCII block body: **bold**, `code`, and
// [text](url) -> text.
static void doc_inline(const char *src, char *dst, size_t dstsz) {
    const char *s = src;
    size_t o = 0;
    while (*s && o + 1 < dstsz) {
        if (s[0] == '*') { s++; continue; }              // * / ** emphasis
        if (s[0] == '`') { s++; continue; }              // `code`
        if (s[0] == '<') {                               // <https://autolink>
            const char *close = s + 1;
            while (*close && *close != '>' && *close != ' ') close++;
            if (*close == '>') {
                s++;
                while (*s != '>' && *s && o + 1 < dstsz) dst[o++] = *s++;
                if (*s == '>') s++;
                continue;
            }
        }
        if (s[0] == '[') {
            const char *close = s + 1;
            while (*close && *close != ']') close++;
            if (close[0] == ']' && close[1] == '(') {
                s++;
                while (*s && *s != ']' && o + 1 < dstsz) dst[o++] = *s++;
                if (*s == ']') s++;
                if (*s == '(') { while (*s && *s != ')') s++; if (*s == ')') s++; }
                continue;
            }
        }
        dst[o++] = *s++;
    }
    dst[o] = 0;
}

static bool doc_is_rule(const char *t) {
    int n = 0;
    for (const char *p = t; *p; p++) {
        if (*p == '-' || *p == '*' || *p == '_') n++;
        else if (*p != ' ') return false;
    }
    return n >= 3;
}

// Word-wrap one block body into g_doc_* arrays at the block's real font size.
static void doc_emit(const char *text, int kind, float textX, float contX, int mark) {
    float size; bool bold; ImU32 col; doc_style(kind, &size, &bold, &col);
    float wrapW = (float)DOC_CONTENT_W - textX;
    const char *p = text;
    bool first = true;
    while (*p && g_doc_count < DOC_MAX_LINES) {
        while (*p == ' ') p++;
        if (!*p) break;
        char line[DOC_LINE_CAP]; line[0] = 0;
        const char *next = p;
        float avail = wrapW - (first ? 0 : (textX - contX));
        while (*next) {
            const char *ws = next;
            while (*next && *next != ' ') next++;
            size_t wl = (size_t)(next - ws);
            // Overflow if the candidate would exceed the line's byte budget OR its
            // rendered width -- either one must force a wrap, or text is lost.
            size_t candlen = line[0] ? strlen(line) + 1 + wl : wl;
            char cand[DOC_LINE_CAP];
            bool over = candlen >= (size_t)DOC_LINE_CAP;
            if (!over) {
                if (line[0]) snprintf(cand, sizeof(cand), "%s %.*s", line, (int)wl, ws);
                else snprintf(cand, sizeof(cand), "%.*s", (int)wl, ws);
                over = draw::text_size(size, cand, bold).x > avail;
            }
            if (over) {
                if (line[0]) { next = ws; break; }  // defer this word to the next line
                // First word alone overflows (too wide, or too long to store):
                // hard-break it by characters (UTF-8 aware) so long URLs/IPs/paths
                // wrap instead of running off the panel or being truncated. The
                // remainder continues on the next iteration.
                size_t bo = 0;
                const char *q = ws;
                while (q < next) {
                    size_t cl = 1;
                    unsigned char c0 = (unsigned char)*q;
                    if (c0 >= 0xF0) cl = 4; else if (c0 >= 0xE0) cl = 3; else if (c0 >= 0xC0) cl = 2;
                    if (q + cl > next) cl = (size_t)(next - q);
                    if (bo + cl >= sizeof(line) - 1) break;  // byte cap
                    char test[DOC_LINE_CAP];
                    memcpy(test, line, bo); memcpy(test + bo, q, cl); test[bo + cl] = 0;
                    if (bo > 0 && draw::text_size(size, test, bold).x > avail) break;
                    memcpy(line + bo, q, cl); bo += cl; q += cl;
                }
                line[bo] = 0;
                next = q;
                break;
            }
            snprintf(line, sizeof(line), "%s", cand);
            if (*next == ' ') next++;
        }
        if (!line[0]) {  // safety: take at least one codepoint so we always advance
            size_t cl = 1; unsigned char c0 = (unsigned char)*p;
            if (c0 >= 0xF0) cl = 4; else if (c0 >= 0xE0) cl = 3; else if (c0 >= 0xC0) cl = 2;
            snprintf(line, sizeof(line), "%.*s", (int)cl, p); next = p + cl;
        }
        snprintf(g_doc_lines[g_doc_count], sizeof(g_doc_lines[0]), "%s", line);
        g_doc_kind[g_doc_count] = (unsigned char)kind;
        g_doc_x[g_doc_count] = (short)(first ? textX : contX);
        g_doc_mark[g_doc_count] = (unsigned char)(first ? mark : (kind == DK_QUOTE ? 2 : 0));
        g_doc_count++;
        first = false;
        p = next;
    }
}

static void help_open_doc(int idx) {
    g_doc_count = 0; g_doc_scroll = 0;
    if (idx < 0 || idx >= HELP_DOC_COUNT) return;
    char path[1024];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, HELP_DOCS[idx]) >= (int)sizeof(path)) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 200000) { fclose(f); return; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return; }
    size_t rd = fread(buf, 1, (size_t)sz, f); fclose(f);
    if (rd != (size_t)sz) { free(buf); return; }
    buf[sz] = 0;
    bool in_fence = false;
    // The guides hard-wrap prose at ~78 columns. Markdown joins consecutive
    // non-blank lines into one paragraph (and lazily continues list items), so
    // we accumulate a pending block and only wrap/emit it on a flush. This is
    // what lets prose reflow to the panel instead of double-wrapping into ragged
    // short lines.
    char para[2048]; para[0] = 0;
    int   pk = DK_BODY, pm = 0;
    float ptx = 0, pcx = 0;
#define DOC_FLUSH() do { if (para[0]) { doc_emit(para, pk, ptx, pcx, pm); para[0] = 0; } } while (0)
#define DOC_APPEND(txt) do { \
        size_t _l = strlen(para); \
        if (_l && _l + 1 < sizeof(para)) para[_l++] = ' '; \
        snprintf(para + _l, sizeof(para) - _l, "%s", (txt)); \
    } while (0)
#define DOC_STRUCT(KIND) do { \
        DOC_FLUSH(); \
        g_doc_lines[g_doc_count][0] = 0; g_doc_kind[g_doc_count] = (KIND); \
        g_doc_x[g_doc_count] = 0; g_doc_mark[g_doc_count] = 0; g_doc_count++; \
    } while (0)
    char *p = buf;
    while (*p && g_doc_count < DOC_MAX_LINES) {
        char *nl = strchr(p, '\n');
        size_t ll = nl ? (size_t)(nl - p) : strlen(p);
        char raw[512];
        if (ll > sizeof(raw) - 1) ll = sizeof(raw) - 1;
        memcpy(raw, p, ll); raw[ll] = 0;
        if (ll && raw[ll - 1] == '\r') raw[--ll] = 0;

        char norm[512];
        doc_unicode(raw, norm, sizeof(norm));

        // Count leading indent, then work on the trimmed remainder.
        int lead = 0;
        while (norm[lead] == ' ' || norm[lead] == '\t') lead++;
        const char *t = norm + lead;
        float indent = (lead >= 2) ? 28.0f : 0.0f;

        char body[512];
        if (t[0] == '`' && t[1] == '`' && t[2] == '`') { DOC_FLUSH(); in_fence = !in_fence; }
        else if (in_fence) { DOC_FLUSH(); doc_emit(t, DK_BODY, indent + 14, indent + 14, 0); }
        else if (t[0] == 0) { DOC_FLUSH(); DOC_STRUCT(DK_BLANK); }
        else if (doc_is_rule(t)) { DOC_STRUCT(DK_RULE); }
        else if (t[0] == '#' && t[1] == '#' && t[2] == '#' && t[3] == ' ') {
            DOC_FLUSH(); doc_inline(t + 4, body, sizeof(body)); doc_emit(body, DK_H3, indent, indent, 0);
        } else if (t[0] == '#' && t[1] == '#' && t[2] == ' ') {
            DOC_FLUSH(); doc_inline(t + 3, body, sizeof(body)); doc_emit(body, DK_H2, indent, indent, 0);
        } else if (t[0] == '#' && t[1] == ' ') {
            DOC_FLUSH(); doc_inline(t + 2, body, sizeof(body)); doc_emit(body, DK_H1, indent, indent, 0);
        } else if (t[0] == '>') {
            const char *q = t + 1; if (*q == ' ') q++;
            doc_inline(q, body, sizeof(body));
            if (para[0] && pk == DK_QUOTE) DOC_APPEND(body);
            else { DOC_FLUSH(); snprintf(para, sizeof(para), "%s", body); pk = DK_QUOTE; ptx = indent + 22; pcx = indent + 22; pm = 2; }
        } else if ((t[0] == '-' || t[0] == '*' || t[0] == '+') && t[1] == ' ') {
            DOC_FLUSH(); doc_inline(t + 2, body, sizeof(body));
            snprintf(para, sizeof(para), "%s", body); pk = DK_BULLET; ptx = indent + 30; pcx = indent + 30; pm = 1;
        } else {
            int d = 0; while (t[d] >= '0' && t[d] <= '9') d++;
            if (d > 0 && t[d] == '.' && t[d + 1] == ' ') {
                DOC_FLUSH(); doc_inline(t, body, sizeof(body));
                snprintf(para, sizeof(para), "%s", body); pk = DK_NUM; ptx = indent + 6; pcx = indent + 36; pm = 0;
            } else {
                // Plain line: lazily continue the open paragraph / list item, or
                // start a fresh body paragraph.
                doc_inline(t, body, sizeof(body));
                if (para[0]) DOC_APPEND(body);
                else { snprintf(para, sizeof(para), "%s", body); pk = DK_BODY; ptx = indent; pcx = indent; pm = 0; }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    DOC_FLUSH();
#undef DOC_FLUSH
#undef DOC_APPEND
#undef DOC_STRUCT
    free(buf);
}

// Load a guide and jump straight into the reader (used from the Help list and
// from the pre-flight popups' "open guide" buttons).
static void open_help_doc(int idx) {
    if (idx < 0 || idx >= HELP_DOC_COUNT) return;
    g_help_sel = idx;
    help_open_doc(idx);
}
enum MenuPage { MENU_NONE, MENU_ROOT, MENU_ABOUT, MENU_HELP, MENU_DOC };
MenuPage g_menu = MENU_NONE;
Rect g_row_rects[64];
Rect g_start_rect;
Rect g_refresh_rect;
Rect g_cancel_rect;
Rect g_back_rect;
Rect g_again_rect;
Rect g_port_rect;
Rect g_ktest_rect;
Rect g_kbdtab_rect;
Rect g_padtab_rect;

enum LiveKind { LK_KEY, LK_MOD, LK_PAD, LK_HAT, LK_SHORTCUT, LK_CARRY, LK_RELEASE, LK_RECORD };
struct LiveKey {
    Rect r;
    const char *label;
    LiveKind kind;
    uint8_t mod;
    uint8_t key;
    uint16_t bit;
    uint8_t hat;
};
LiveKey g_live_keys[128];
int g_live_key_count = 0;
int g_live_active = -1;
uint8_t g_live_mods = 0;
Seed7PadReport g_live_pad;

uint64_t ticks_ms() { return armTicksToNs(armGetSystemTick()) / 1000000ull; }

void set_toast(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(g_toast, sizeof(g_toast), fmt, args);
    va_end(args);
    g_toast_until = ticks_ms() + 3500;
}

bool gfx_init() {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    hidInitializeTouchScreen();
    g_touch_ready = true;

    g_win = nwindowGetDefault();
    if (!g_win) return false;

    // Render at the panel's native resolution so the compositor does no scaling:
    // 1280x720 in handheld, 1920x1080 docked. Glyphs then bake at their true
    // displayed pixel size (crisp); a 1080p buffer on a 720p panel would be
    // hardware-downscaled and soften everything.
    AppletOperationMode mode = appletGetOperationMode();
    if (mode == AppletOperationMode_Console) {
        g_render_w = 1920; g_render_h = 1080;
    } else {
        g_render_w = 1280; g_render_h = 720;
    }
    g_render_scale = (float)g_render_w / W;  // W == 1920 logical

    if (R_FAILED(framebufferCreate(&g_fb, g_win, (u32)g_render_w, (u32)g_render_h, PIXEL_FORMAT_RGBA_8888, 2))) return false;
    if (R_FAILED(framebufferMakeLinear(&g_fb))) {
        framebufferClose(&g_fb);
        return false;
    }
    g_fb_ready = true;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(W, H);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.BackendRendererName = "seed7-raster";

    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    // The software rasterizer samples glyph textures nearest-neighbour (no
    // bilinear filtering), so oversampling — which bakes glyphs wider and
    // relies on minification at draw time — just drops texels and smears the
    // text. Bake 1 texel per pixel; the dynamic font atlas re-bakes at each
    // requested size, so every size stays crisp.
    cfg.OversampleH = cfg.OversampleV = 1;
    platform::font_regular = io.Fonts->AddFontFromMemoryTTF((void *)font_regular_ttf, (int)font_regular_ttf_size, 40.0f, &cfg);
    platform::font_bold = io.Fonts->AddFontFromMemoryTTF((void *)font_bold_ttf, (int)font_bold_ttf_size, 52.0f, &cfg);
    platform::font_mono = io.Fonts->AddFontFromMemoryTTF((void *)font_mono_ttf, (int)font_mono_ttf_size, 52.0f, &cfg);
    g_last_frame = ticks_ms();
    return platform::font_regular && platform::font_bold && platform::font_mono;
}

void gfx_shutdown() {
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
    if (g_fb_ready) {
        framebufferClose(&g_fb);
        g_fb_ready = false;
    }
    g_fb_cur = nullptr;
    g_win = nullptr;
}

void frame_begin() {
    g_last_frame = ticks_ms();
    // Acquire the framebuffer back-buffer and render straight into it (scaled from
    // the 1920x1080 logical space). If the acquire fails, bind an empty canvas so
    // all primitives no-op safely for this frame.
    u32 stride = 0;
    g_fb_cur = (uint32_t *)framebufferBegin(&g_fb, &stride);
    if (g_fb_cur)
        gfx::begin(gfx::Canvas{(gfx::Color *)g_fb_cur, g_render_w, g_render_h, (int)(stride / 4)}, g_render_scale);
    else
        gfx::begin(gfx::Canvas{nullptr, 0, 0, 0}, g_render_scale);
    gfx::fill_rect(0, 0, W, H, draw::BG);
}

void frame_end() {
    if (g_fb_cur) {
        framebufferEnd(&g_fb);
        g_fb_cur = nullptr;
    }
}

Input poll_input() {
    Input in;
    if (!appletMainLoop()) {
        g_quit = true;
        return in;
    }
    padUpdate(&g_pad);
    uint64_t cur = padGetButtons(&g_pad);
    uint64_t down = cur & ~g_prev_buttons;
    g_prev_buttons = cur;

    in.up = (down & HidNpadButton_AnyUp) != 0;
    in.down = (down & HidNpadButton_AnyDown) != 0;
    in.left = (down & HidNpadButton_AnyLeft) != 0;
    in.right = (down & HidNpadButton_AnyRight) != 0;
    in.a = (down & HidNpadButton_A) != 0;
    in.b = (down & HidNpadButton_B) != 0;
    in.x = (down & HidNpadButton_X) != 0;
    in.y = (down & HidNpadButton_Y) != 0;
    in.l = (down & HidNpadButton_L) != 0;
    in.r = (down & HidNpadButton_R) != 0;
    in.zl = (down & HidNpadButton_ZL) != 0;
    in.zr = (down & HidNpadButton_ZR) != 0;
    in.plus = (down & HidNpadButton_Plus) != 0;
    in.plus_held = (cur & HidNpadButton_Plus) != 0;
    in.minus = (down & HidNpadButton_Minus) != 0;
    in.minus_held = (cur & HidNpadButton_Minus) != 0;

    HidTouchScreenState ts{};
    bool has_touch = g_touch_ready && hidGetTouchScreenStates(&ts, 1) && ts.count > 0;
    if (has_touch) {
        in.touch = !g_prev_touch;
        in.touch_down = in.touch;
        in.touch_held = true;
        in.tx = (float)ts.touches[0].x * (W / 1280.0f);
        in.ty = (float)ts.touches[0].y * (H / 720.0f);
    } else {
        in.touch_up = g_prev_touch;
    }
    g_prev_touch = has_touch;
    carry_update_pad(&g_pad);
    return in;
}

// Primary mode shown as the list tag. A file can carry two types; for the
// single tag we surface Script > Civ7LDN > Text.
Mode mode_from_types(int types) {
    if (types & SEED7_TYPE_ARTEMIS) return MODE_ARTEMIS;
    if (types & SEED7_TYPE_JS) return MODE_JS;
    if (types & SEED7_TYPE_SCRIPT) return MODE_SCRIPT;
    if (types & SEED7_TYPE_CIV7LDN) return MODE_CHAT;
    if (types & SEED7_TYPE_TEXT) return MODE_TEXT;
    return MODE_UNKNOWN;
}
Mode mode_of(const char *path, const Seed7Entry &e) {
    (void)path;
    return mode_from_types(e.types);
}

void refresh_preview() {
    g_preview_count = 0;
    g_preview_name[0] = 0;
    if (g_count <= 0 || g_cursor < 0 || g_cursor >= g_count) return;
    const Seed7Entry &e = g_entries[g_cursor];
    char path[512];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, e.name) >= (int)sizeof(path)) return;
    snprintf(g_preview_name, sizeof(g_preview_name), "%s", e.name);
    Seed7Payload p;
    if (!seed7_parse_file(path, &p)) return;
    int n = p.line_count < 8 ? p.line_count : 8;
    for (int i = 0; i < n; i++) {
        snprintf(g_preview[i], sizeof(g_preview[i]), "%s", p.lines[i] ? p.lines[i] : "");
        g_preview[i][sizeof(g_preview[i]) - 1] = 0;
    }
    g_preview_count = n;
    seed7_free(&p);
}

void refresh_entries(bool prefer_selected) {
    char keep[128] = {0};
    if (g_count > 0 && g_cursor >= 0 && g_cursor < g_count) snprintf(keep, sizeof(keep), "%s", g_entries[g_cursor].name);

    Seed7Entry fresh[64];
    int n = seed7_list(fresh, 64);
    memcpy(g_entries, fresh, sizeof(Seed7Entry) * (size_t)n);
    g_count = n;
    for (int i = 0; i < n; i++) {
        char path[512];
        if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, g_entries[i].name) < (int)sizeof(path)) g_modes[i] = mode_of(path, g_entries[i]);
        else g_modes[i] = MODE_UNKNOWN;
    }

    char wanted[128] = {0};
    if (prefer_selected) {
        char app_sel[128];
        app_get_selected(app_sel, sizeof(app_sel));
        if (app_sel[0]) snprintf(wanted, sizeof(wanted), "%s", app_sel);
        else if (keep[0]) snprintf(wanted, sizeof(wanted), "%s", keep);
    } else if (keep[0]) {
        snprintf(wanted, sizeof(wanted), "%s", keep);
    }

    if (g_count == 0) {
        g_cursor = 0;
        g_first = 0;
    } else {
        if (wanted[0]) {
            for (int i = 0; i < g_count; i++) {
                if (strcmp(g_entries[i].name, wanted) == 0) {
                    g_cursor = i;
                    break;
                }
            }
        }
        if (g_cursor >= g_count) g_cursor = g_count - 1;
        if (g_cursor < 0) g_cursor = 0;
    }
    g_last_refresh = ticks_ms();
    refresh_preview();
}

// ---------- shared widgets ----------
ImU32 mode_icon_col(Mode m) {
    return m == MODE_TEXT ? IM_COL32(143, 193, 255, 255)
           : m == MODE_SCRIPT ? IM_COL32(126, 230, 184, 255)
           : m == MODE_CHAT ? IM_COL32(236, 210, 145, 255)
           : m == MODE_JS ? IM_COL32(196, 166, 255, 255)
           : m == MODE_ARTEMIS ? IM_COL32(150, 220, 255, 255)
                            : IM_COL32(255, 176, 176, 255);
}
// Draws every type tag a file carries (same labels as the web). Returns width.
float draw_type_tags(float x, float y, int types) {
    struct Def { int bit; const char *label; ImU32 fg; ImU32 bg; };
    static const Def defs[] = {
        {SEED7_TYPE_TEXT, "Chat Payload", IM_COL32(143, 193, 255, 255), IM_COL32(47, 140, 255, 40)},
        {SEED7_TYPE_CIV7LDN, "Civ 7 LDN", IM_COL32(236, 210, 145, 255), IM_COL32(217, 182, 94, 40)},
        {SEED7_TYPE_SCRIPT, "Script", IM_COL32(126, 230, 184, 255), IM_COL32(60, 207, 145, 38)},
        {SEED7_TYPE_JS, "CIV 7 Payload", IM_COL32(196, 166, 255, 255), IM_COL32(140, 90, 255, 38)},
        {SEED7_TYPE_ARTEMIS, "Artemis Payload", IM_COL32(150, 220, 255, 255), IM_COL32(60, 150, 220, 40)},
    };
    float x0 = x;
    int drawn = 0;
    for (const Def &d : defs) {
        if (!(types & d.bit)) continue;
        ImVec2 ts = draw::text_size(23, d.label, true);
        float w = ts.x + 24, h = 30;
        draw::rect(x, y, w, h, d.bg, 7);
        draw::frame(x, y, w, h, (d.fg & 0x00FFFFFFu) | (80u << 24), 7, 1.5f);
        draw::text_vcenter(x + 12, y + h * 0.5f, 23, d.fg, d.label, true);
        x += w + 8;
        drawn++;
    }
    if (!drawn) {
        ImVec2 ts = draw::text_size(23, "UNREADABLE", true);
        float w = ts.x + 24;
        draw::rect(x, y, w, 30, IM_COL32(255, 107, 107, 38), 7);
        draw::frame(x, y, w, 30, IM_COL32(255, 176, 176, 80), 7, 1.5f);
        draw::text_vcenter(x + 12, y + 15, 23, IM_COL32(255, 176, 176, 255), "UNREADABLE", true);
        x += w + 8;
    }
    return x - x0;
}
float type_tags_w(int types) {
    const char *labels[5] = {"Chat Payload", "Civ 7 LDN", "Script", "CIV 7 Payload", "Artemis Payload"};
    int bits[5] = {SEED7_TYPE_TEXT, SEED7_TYPE_CIV7LDN, SEED7_TYPE_SCRIPT, SEED7_TYPE_JS, SEED7_TYPE_ARTEMIS};
    float w = 0;
    int n = 0;
    for (int i = 0; i < 5; i++)
        if (types & bits[i]) { w += draw::text_size(23, labels[i], true).x + 24 + 8; n++; }
    if (!n) w = draw::text_size(23, "UNREADABLE", true).x + 24 + 8;
    return w;
}

void toggle_switch(float x, float y, bool on) {
    float w = 64, h = 36;
    draw::rect(x, y, w, h, on ? draw::OK : draw::LINE, h / 2);
    float r = h / 2 - 5;
    float cx = on ? x + w - h / 2 : x + h / 2;
    draw::dl()->AddCircleFilled(ImVec2(cx, y + h / 2), r, draw::WHITE, 20);
}

static bool ldn_over_foreign_title(void);  // defined with the LDN tab below
void draw_top(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    draw::wordmark(MARGIN, 26, 48);

    bool wifi = s.ip[0] && strcmp(s.ip, "unknown") != 0 && strcmp(s.ip, "0.0.0.0") != 0;
    const char *chip_txt; ImU32 dot;
    char prev_chip[32];
    if (g_tab == TAB_LDN) {
        bool ldn_blocked = ldn_over_foreign_title();
        chip_txt = !ldn_blocked ? "LDN ready" : "Run in applet mode";
        dot = !ldn_blocked ? draw::OK : draw::ERR;
    } else if (g_tab == TAB_WIZARD) {
        if (g_wiz_preview_idx >= 0) {
            snprintf(prev_chip, sizeof(prev_chip), "Preview %d/%d", g_wiz_preview_idx + 1, WIZ_PREV_COUNT);
            chip_txt = prev_chip;
            dot = draw::ACCENT2;
        } else if (g_wiz_step == WIZ_INJECT) {
            bool ldn_blocked = ldn_over_foreign_title();
            chip_txt = ldn_blocked ? "Run in applet mode" : (ldn_route_joined() ? "Lobby joined" : "Local Wireless");
            dot = ldn_blocked ? draw::ERR : (ldn_route_joined() ? draw::OK : draw::ACCENT2);
        } else if (g_wiz_step == WIZ_SEND && remote_js_have_loader()) {
            chip_txt = "Loader ready";
            dot = draw::OK;
        } else if (local_ap_active()) {
            chip_txt = local_ap_client_count() > 0 ? "Switch 2 connected" : "Hotspot active";
            dot = local_ap_client_count() > 0 ? draw::OK : draw::ACCENT2;
        } else if (local_ap_starting()) {
            chip_txt = "Starting hotspot";
            dot = draw::ACCENT2;
        } else {
            chip_txt = "SpeedUI";
            dot = draw::ACCENT;
        }
    } else if (g_tab == TAB_JS && (local_ap_active() || local_ap_starting())) {
        chip_txt = local_ap_active() ? "Local AP active" : "Starting AP";
        dot = local_ap_active() ? draw::OK : draw::ACCENT2;
    } else if (g_tab == TAB_NX2_FW) {
        Nx2Status nxs;
        nx2_get_status(&nxs);
        if (g_nx2_fw_preview >= 0) {
            snprintf(prev_chip, sizeof(prev_chip), "Preview %d/%d", g_nx2_fw_preview + 1, NX2_FW_PREV_COUNT);
            chip_txt = prev_chip; dot = draw::ACCENT2;
        } else if (nxs.running && nxs.mode == NX2_MODE_HOST_LDN) {
            chip_txt = nxs.ready_to_trigger ? "Switch 2 joined" : "LDN live";
            dot = draw::OK;
        } else if (appletGetAppletType() == AppletType_Application) {
            chip_txt = "Run in applet mode"; dot = draw::ERR;
        } else {
            chip_txt = "FW Updater"; dot = draw::ACCENT;
        }
    } else if (g_tab == TAB_NX2_EXFAT) {
        Nx2Status nxs;
        nx2_get_status(&nxs);
        if (g_nx2_exfat_preview >= 0) {
            snprintf(prev_chip, sizeof(prev_chip), "Preview %d/%d", g_nx2_exfat_preview + 1, NX2_EXFAT_PREV_COUNT);
            chip_txt = prev_chip; dot = draw::ACCENT2;
        } else if (nxs.running && nxs.mode == NX2_MODE_HOST_AP_EXFAT) {
            chip_txt = nxs.client_connected ? "Switch 2 connected" : "exFAT AP live";
            dot = draw::OK;
        } else {
            chip_txt = "exFAT Installer"; dot = draw::ACCENT;
        }
    } else if (g_tab == TAB_JS || g_tab == TAB_ARTEMIS_LOADER) {
        chip_txt = wifi ? "Wi-Fi connected" : "Wi-Fi off";
        dot = wifi ? draw::OK : draw::ERR;
    } else {
        bool usb_ok = u && u->initialized && u->pad_ready && u->kbd_ready;
        chip_txt = (!u || !u->initialized) ? "Plug in USB" : usb_ok ? "Switch 2 linked" : "USB waiting";
        dot = (!u || !u->initialized) ? draw::ERR : usb_ok ? draw::OK : draw::ACCENT2;
    }
    float right_edge = W - MARGIN;
    if (g_tab != TAB_SEND) {
        float cw = draw::text_size(22, chip_txt, true).x + 50;
        float cx = right_edge - cw;
        draw::pill(cx, 34, chip_txt, dot);
        right_edge = cx - 14;

        if (record_active()) {
            const char *rc = "REC";
            float rw = draw::text_size(22, rc, true).x + 50;
            draw::pill(right_edge - rw, 34, rc, draw::RED_HOT);
            right_edge -= (rw + 14);
        }
    }
}

void draw_bottom(const Hint *hints, int n) {
    draw::rect(0, H - BOTTOM, W, BOTTOM, draw::PANEL, 0);
    draw::rect(0, H - BOTTOM, W, 1.5f, draw::LINE, 0);
    float x = MARGIN;
    float y = H - BOTTOM + (BOTTOM - 44) / 2 - 2;
    Hint list[8];
    int m = 0;
    for (int i = 0; i < n && m < 7; i++) {
        if (hints[i].a == ACT_NONE) continue;
        if (!hints[i].text || !hints[i].text[0]) continue;
        if ((hints[i].a == ACT_L1 || hints[i].a == ACT_R1) && strcmp(hints[i].text, "Switch tab") == 0) continue;
        list[m++] = hints[i];
    }
    bool no_modal = g_pre_modal == 0 && !g_usb_modal && !g_airplane_modal && !g_disclaimer_modal && !g_explain_modal && !g_tools_intro_modal && g_overlay == OV_NONE && g_launch_popup_pending == PL_NONE;
    if (g_tab == TAB_LDN && g_ldn_modal != LM_NONE) no_modal = false;
    bool has_b = false;
    for (int i = 0; i < m; i++) if (list[i].a == ACT_CIRCLE) has_b = true;
    bool allow_b = g_tab != TAB_WIZARD && no_modal;
    if (allow_b && !has_b && m < 8) list[m++] = Hint{ACT_CIRCLE, "SpeedUI"};
    for (int i = 0; i < m; i++) x += draw::hint(x, y, list[i].a, list[i].text);
    float ty = H - BOTTOM + (BOTTOM - 30) / 2 - 1;
    float cy = H - BOTTOM + BOTTOM * 0.5f - 1;
    auto draw_pair = [&](Action a1, const char *lbl, Action a2) {
        x += 6;
        x += draw::button(x, y + 2, 40, a1) + 8;
        draw::text(x, ty, 30, draw::MUTED, lbl);
        x += draw::text_size(30, lbl).x + 8;
        x += draw::button(x, y + 2, 40, a2) + 18;
    };
    if (no_modal && (g_tab == TAB_WIZARD || g_tab == TAB_NX2_FW || g_tab == TAB_NX2_EXFAT)) {
        draw_pair(ACT_L1, "Preview", ACT_R1);
    }
    if (no_modal) {
        draw_pair(ACT_L2, "Tools", ACT_R2);
    }
    float ir = 15.0f;
    auto draw_sym = [&](float cx, bool plus) {
        draw::dl()->AddCircle(ImVec2(cx, cy), ir, draw::MUTED, 24, 2.0f);
        draw::dl()->AddRectFilled(ImVec2(cx - 7, cy - 1.8f), ImVec2(cx + 7, cy + 1.8f), draw::MUTED, 1.5f);
        if (plus)
            draw::dl()->AddRectFilled(ImVec2(cx - 1.8f, cy - 7), ImVec2(cx + 1.8f, cy + 7), draw::MUTED, 1.5f);
    };
    float rx_end = W - MARGIN;
    if (g_tab == TAB_WIZARD) {
        const char *t2 = "to exit";
        const char *t1 = "Hold";
        float w2 = draw::text_size(30, t2).x, w1 = draw::text_size(30, t1).x;
        rx_end -= w2;
        draw::text(rx_end, ty, 30, draw::MUTED, t2);
        rx_end -= (8 + ir * 2);
        draw_sym(rx_end + ir, true);
        rx_end -= (8 + w1);
        draw::text(rx_end, ty, 30, draw::MUTED, t1);
    } else {
        const char *t2 = "exit";
        const char *t1 = "SpeedUI  /  Hold";
        float w2 = draw::text_size(30, t2).x, w1 = draw::text_size(30, t1).x;
        rx_end -= w2;
        draw::text(rx_end, ty, 30, draw::MUTED, t2);
        rx_end -= (8 + ir * 2);
        draw_sym(rx_end + ir, true);
        rx_end -= (8 + w1);
        draw::text(rx_end, ty, 30, draw::MUTED, t1);
        rx_end -= (8 + ir * 2);
        draw_sym(rx_end + ir, true);
    }
    const char *mlbl = "Settings";
    float mlw = draw::text_size(30, mlbl).x;
    rx_end -= (28 + mlw);
    draw::text(rx_end, ty, 30, draw::MUTED, mlbl);
    rx_end -= (8 + ir * 2);
    draw_sym(rx_end + ir, false);
}

void draw_toast() {
    if (!g_toast[0] || ticks_ms() >= g_toast_until) return;
    ImVec2 ts = draw::text_size(28, g_toast, true);
    float w = ts.x + 56, h = 64;
    float x = (W - w) / 2, y = TOP + 12;
    draw::rect(x, y, w, h, draw::PANEL2, 14);
    draw::frame(x, y, w, h, draw::ACCENT, 14, 2);
    draw::text(x + 28, y + (h - ts.y) / 2, 28, draw::TEXT, g_toast, true);
}

void format_size(long long n, char *buf, size_t len) {
    if (n < 1024) snprintf(buf, len, "%lld B", n);
    else if (n < 1024 * 1024) snprintf(buf, len, "%.1f KB", (double)n / 1024.0);
    else snprintf(buf, len, "%.1f MB", (double)n / (1024.0 * 1024.0));
}

// ---------- SEND ----------
void draw_send(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)s;
    float lx = MARGIN, ly = CONTENT_Y, lw = SEND_LIST_W, lh = CONTENT_H;
    draw::panel(lx, ly, lw, lh);
    draw::text(lx + 28, ly + 22, 26, draw::MUTED, "SCRIPTS ON SD CARD", true);

    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d files", g_count);
    float cntw = draw::text_size(24, cnt).x;
    g_refresh_rect = {lx + lw - 170, ly + 18, 150, 44};
    draw::rect(g_refresh_rect.x, g_refresh_rect.y, g_refresh_rect.w, g_refresh_rect.h, draw::PANEL2, 10);
    draw::frame(g_refresh_rect.x, g_refresh_rect.y, g_refresh_rect.w, g_refresh_rect.h, draw::LINE, 10, 1.5f);
    ImVec2 rts = draw::text_size(24, "Refresh", true);
    draw::text(g_refresh_rect.x + (g_refresh_rect.w - rts.x) / 2, g_refresh_rect.y + (g_refresh_rect.h - rts.y) / 2, 24, draw::TEXT, "Refresh", true);
    draw::text(g_refresh_rect.x - 20 - cntw, ly + 24, 24, draw::MUTED, cnt);

    const float row_top = 86.0f, row_h = 104.0f, row_gap = 12.0f;
    int visible = (int)((lh - row_top - 16) / (row_h + row_gap));
    if (visible < 1) visible = 1;
    if (g_cursor < g_first) g_first = g_cursor;
    if (g_cursor >= g_first + visible) g_first = g_cursor - visible + 1;
    if (g_first < 0) g_first = 0;

    for (int i = 0; i < 64; i++) g_row_rects[i] = Rect{};

    if (g_count == 0) {
        const char *a = "No scripts yet";
        const char *b = "Copy a .Speed7 to sdmc:/switch/Speed7/, or record one from Live input.";
        ImVec2 ta = draw::text_size(36, a, true);
        ImVec2 tb = draw::text_size(26, b);
        float cx = lx + lw / 2, cy = ly + lh / 2 - 40;
        draw::text(cx - ta.x / 2, cy, 36, draw::TEXT, a, true);
        draw::text(cx - tb.x / 2, cy + 52, 26, draw::MUTED, b);
    }

    for (int i = 0; i < visible; i++) {
        int idx = g_first + i;
        if (idx >= g_count) break;
        Seed7Entry &e = g_entries[idx];
        Rect r{lx + 16, ly + row_top + i * (row_h + row_gap), lw - 32, row_h};
        g_row_rects[idx] = r;
        bool sel = idx == g_cursor;
        draw::rect(r.x, r.y, r.w, r.h, sel ? draw::SEL : draw::PANEL2, 14);
        draw::frame(r.x, r.y, r.w, r.h, sel ? draw::ACCENT : draw::LINE, 14, sel ? 2.5f : 1.2f);

        draw::file_icon(r.x + 20, r.y + 28, 48, mode_icon_col(g_modes[idx]));
        float tx = r.x + 84;
        float tagw = type_tags_w(e.types);
        char sz[32];
        format_size(e.size, sz, sizeof(sz));
        float szw = draw::text_size(22, sz).x;
        float right_pad = tagw + szw + 48;
        draw::text_clip(tx, r.y + 22, 32, draw::TEXT, e.name, r.w - 84 - right_pad, true);
        char meta[220];
        if (e.header) snprintf(meta, sizeof(meta), "%s - %d lines", e.title, e.lines);
        else snprintf(meta, sizeof(meta), "no header - %d lines", e.lines);
        draw::text_clip(tx, r.y + 60, 23, draw::MUTED, meta, r.w - 84 - right_pad);

        float tagx = r.x + r.w - 20 - szw - 16 - tagw;
        draw_type_tags(tagx, r.y + (r.h - 30) / 2, e.types);
        draw::text(r.x + r.w - 20 - szw, r.y + (r.h - 24) / 2, 22, draw::MUTED, sz);
    }

    if (g_first > 0) draw::text(lx + lw / 2 - 6, ly + row_top - 24, 22, draw::MUTED, "^");
    if (g_first + visible < g_count) draw::text(lx + lw / 2 - 6, ly + lh - 28, 22, draw::MUTED, "v");

    // detail panel
    float dx = lx + lw + COL_GAP, dy = CONTENT_Y, dw = W - MARGIN - dx, dh = CONTENT_H;
    draw::panel(dx, dy, dw, dh);
    draw::text(dx + 28, dy + 22, 26, draw::MUTED, "SELECTED", true);
    g_start_rect = Rect{};

    if (g_count == 0) {
        draw::text(dx + 28, dy + 70, 28, draw::MUTED, "Nothing to send yet.");
        draw::text(dx + 28, dy + 120, 24, draw::MUTED, "Copy .Speed7 files to:");
        draw::dl()->AddText(platform::font_mono, 24, ImVec2(dx + 28, dy + 156), draw::TEXT, "sdmc:/switch/Speed7/");
    } else {
        Seed7Entry &e = g_entries[g_cursor];
        Mode m = mode_from_types(e.types);
        float x = dx + 28, y = dy + 62;
        draw_type_tags(x, y, e.types);
        y += 44;
        draw::text_clip(x, y, 38, draw::TEXT, e.name, dw - 56, true);
        y += 50;
        char sz[32];
        format_size(e.size, sz, sizeof(sz));
        char factline[256];
        if (e.header) snprintf(factline, sizeof(factline), "%d lines    %s    \"%s\"", e.lines, sz, e.title);
        else snprintf(factline, sizeof(factline), "%d lines    %s", e.lines, sz);
        draw::text_clip(x, y, 24, draw::MUTED, factline, dw - 56);
        y += 34;
        if (e.desc[0]) {
            char dline[300];
            snprintf(dline, sizeof(dline), "\"%s\"", e.desc);
            draw::text_clip(x, y, 22, draw::MUTED, dline, dw - 56);
            y += 28;
        }
        y += 6;

        // preview box
        float pbx = x, pby = y, pbw = dw - 56, pbh = 240;
        draw::rect(pbx, pby, pbw, pbh, IM_COL32(10, 16, 28, 255), 12);
        draw::frame(pbx, pby, pbw, pbh, draw::LINE, 12, 1.2f);
        float py = pby + 14;
        draw::dl()->PushClipRect(ImVec2(pbx + 2, pby + 2), ImVec2(pbx + pbw - 2, pby + pbh - 2), true);
        for (int i = 0; i < g_preview_count && py < pby + pbh - 24; i++) {
            char num[8];
            snprintf(num, sizeof(num), "%d", i + 1);
            draw::dl()->AddText(platform::font_mono, 22, ImVec2(pbx + 14, py), draw::MUTED, num);
            draw::dl()->AddText(platform::font_mono, 22, ImVec2(pbx + 54, py), IM_COL32(185, 197, 217, 255), g_preview[i]);
            py += 30;
        }
        draw::dl()->PopClipRect();
        y = pby + pbh + 22;

        const char *expl = m == MODE_TEXT ? "Types each line, then presses Enter."
                           : m == MODE_CHAT ? "Opens Civ 7 chat with the gamepad, types each line, and sends it."
                           : m == MODE_SCRIPT ? "Replays the recorded key and button timings."
                           : m == MODE_ARTEMIS ? "Push it from the Seedsow - Artemis Loader tab."
                           : m == MODE_JS ? "Use the Civ 7 - Remote JS Loader tab to send this over Wi-Fi."
                                              : "This file could not be parsed.";
        draw::text_clip(x, y, 24, draw::MUTED, expl, dw - 56);

        float bw = dw - 56, bh = 112;
        float bx = dx + 28, by = dy + dh - 28 - bh;
        bool usb_ok = u && u->initialized && u->pad_ready && u->kbd_ready;
        bool js_payload = (e.types & SEED7_TYPE_JS) != 0;
        bool artemis = (e.types & SEED7_TYPE_ARTEMIS) != 0;
        bool remote = js_payload || artemis;
        bool can_usb = !remote && usb_ok;
        ImU32 bg = remote ? draw::PANEL2 : can_usb ? draw::ACCENT : IM_COL32(58, 44, 20, 255);
        ImU32 border = remote ? draw::LINE : can_usb ? draw::ACCENT : draw::GOLD;
        ImU32 fg = remote ? draw::TEXT : can_usb ? draw::WHITE : draw::GOLD;
        draw::rect(bx, by, bw, bh, bg, 18);
        draw::frame(bx, by, bw, bh, border, 18, (can_usb || remote) ? 2.0f : 1.5f);
        draw::button(bx + 28, by + (bh - 56) / 2, 56, ACT_CROSS);
        float tx = bx + 104;
        draw::text(tx, by + 22, 38, fg, remote ? (artemis ? "Open in Artemis Loader" : "Open in Remote JS Loader") : "Send to Switch 2 via USB", true);
        const char *sub;
        if (remote) sub = "Sent over Wi-Fi from its tool tab.";
        else if (!usb_ok) sub = "USB interface not ready. Connect the USB link to Switch 2.";
        else sub = "USB link ready. Press A or click to send.";
        draw::text_clip(tx, by + 70, 22, can_usb ? draw::MUTED : fg, sub, bw - 132);
        g_start_rect = {bx, by, bw, bh};
    }

    Hint hints[] = {{ACT_CROSS, "Send"}, {ACT_TRIANGLE, "Refresh"}, {ACT_L1, ""}, {ACT_R1, "Switch tab"}};
    draw_bottom(hints, 4);
}

// ---------- RUNNING / RESULT overlays ----------
void draw_running(const Seed7AppSnapshot &s) {
    draw::dl()->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 8, 16, 200));
    bool counting = s.total <= 0;
    const float cw = 1200, ch = 620;
    const float cx = (W - cw) / 2, cy = (H - ch) / 2;
    draw::panel(cx, cy, cw, ch);

    if (counting) {
        draw::text(cx + 48, cy + 44, 28, draw::MUTED, "STARTING", true);
        const char *big = "Switch to the Switch 2 now";
        ImVec2 bt = draw::text_size(52, big, true);
        draw::text(cx + (cw - bt.x) / 2, cy + 180, 52, draw::TEXT, big, true);
        const char *sub = "Open the chat or text field you want to type into.";
        ImVec2 st = draw::text_size(30, sub);
        draw::text(cx + (cw - st.x) / 2, cy + 256, 30, draw::MUTED, sub);
        char line[220];
        snprintf(line, sizeof(line), "Sending %s", s.selected[0] ? s.selected : "payload");
        ImVec2 lt = draw::text_size(28, line, true);
        draw::text(cx + (cw - lt.x) / 2, cy + 300, 28, draw::ACCENT, line, true);
        draw::spinner(cx + cw / 2, cy + 110, 26, draw::ACCENT);
    } else {
        draw::text(cx + 48, cy + 44, 28, draw::MUTED, "SENDING TO SWITCH 2", true);
        draw::text_clip(cx + 48, cy + 84, 44, draw::TEXT, s.selected[0] ? s.selected : "payload", cw - 96, true);
        float pct = s.total > 0 ? (float)s.step / (float)s.total : 0;
        if (pct > 1) pct = 1;
        char big[32];
        snprintf(big, sizeof(big), "%d%%", (int)(pct * 100));
        draw::text(cx + 48, cy + 200, 90, draw::TEXT, big, true);
        char stp[64];
        snprintf(stp, sizeof(stp), "step %d / %d", s.step, s.total);
        draw::text(cx + 260, cy + 244, 32, draw::MUTED, stp);
        float bx = cx + 48, by = cy + 330, bw = cw - 96, bh = 26;
        draw::rect(bx, by, bw, bh, draw::PANEL2, bh / 2);
        if (pct > 0) draw::rect(bx, by, bw * pct, bh, draw::ACCENT, bh / 2);

        const char *pv = seed7_preview_text();
        if (pv && pv[0]) {
            char pb[256];
            snprintf(pb, sizeof(pb), "%s", pv);
            size_t pl = strlen(pb);
            while (pl > 0 && pb[pl - 1] == '\n') pb[--pl] = '\0';
            char *l2 = pb, *l1 = NULL;
            char *nl = strrchr(pb, '\n');
            if (nl) {
                *nl = '\0';
                l2 = nl + 1;
                l1 = pb;
                char *nl2 = strrchr(pb, '\n');
                if (nl2) l1 = nl2 + 1;
            }
            if (l1 && l1[0]) draw::text_clip(cx + 48, cy + 368, 22, draw::MUTED, l1, cw - 96);
            if (l2 && l2[0]) draw::text_clip(cx + 48, cy + 394, 22, draw::TEXT, l2, cw - 96);
        }
        draw::text(cx + 48, cy + 436, 24, draw::MUTED, "Leave both consoles alone and keep the cable plugged in.");
    }

    float bw = 360, bh = 92;
    float bx = cx + (cw - bw) / 2, by = cy + ch - 48 - bh;
    draw::red_button(bx, by, bw, bh, "STOP", true);
    g_cancel_rect = {bx, by, bw, bh};

    Hint hints[] = {{ACT_CIRCLE, "Stop"}};
    draw_bottom(hints, 1);
}

void draw_result(const Seed7AppSnapshot &s) {
    draw::dl()->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 8, 16, 200));
    const float cw = 1000, ch = 540;
    const float cx = (W - cw) / 2, cy = (H - ch) / 2;
    draw::panel(cx, cy, cw, ch);

    float orbr = 72;
    float ocx = cx + cw / 2, ocy = cy + 150;
    // "Stopped" is a user-initiated cancel, not a failure -- amber, not red.
    draw::dl()->AddCircleFilled(ImVec2(ocx, ocy), orbr, s.ok ? IM_COL32(60, 207, 145, 40) : IM_COL32(255, 196, 64, 40), 32);
    const char *big = s.ok ? "Sent" : "Stopped";
    ImVec2 bt = draw::text_size(54, big, true);
    draw::text(cx + (cw - bt.x) / 2, cy + 250, 54, s.ok ? draw::OK : draw::ACCENT2, big, true);
    ImVec2 mt = draw::text_size(28, s.message);
    draw::text_clip(cx + (cw - mt.x) / 2 < cx + 40 ? cx + 40 : cx + (cw - mt.x) / 2, cy + 322, 28, draw::MUTED, s.message, cw - 80);
    ImVec2 nt = draw::text_size(26, s.selected);
    draw::text_clip(cx + (cw - nt.x) / 2 < cx + 40 ? cx + 40 : cx + (cw - nt.x) / 2, cy + 360, 26, draw::MUTED, s.selected, cw - 80);

    float bw = 300, bh = 86, gap = 28;
    float totw = bw * 2 + gap;
    float bx = cx + (cw - totw) / 2, by = cy + ch - 48 - bh;
    draw::accent_button(bx, by, bw, bh, "Back", false);
    g_back_rect = {bx, by, bw, bh};
    draw::accent_button(bx + bw + gap, by, bw, bh, "Send again", true);
    g_again_rect = {bx + bw + gap, by, bw, bh};

    Hint hints[] = {{ACT_CIRCLE, "Back"}, {ACT_CROSS, "Send again"}};
    draw_bottom(hints, 2);
}

// Pop the Switch software keyboard for a line of text. Returns false if
// cancelled or empty. Blocks while the overlay is up (that's fine).
bool ask_text(const char *header, const char *guide, const char *initial,
              char *out, size_t outlen) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_Normal);
    if (header) swkbdConfigSetHeaderText(&kbd, header);
    if (guide) swkbdConfigSetGuideText(&kbd, guide);
    if (initial && initial[0]) swkbdConfigSetInitialText(&kbd, initial);
    swkbdConfigSetStringLenMax(&kbd, (u32)(outlen > 1 ? outlen - 1 : 1));
    swkbdConfigSetReturnButtonFlag(&kbd, 0);  // OK/Enter submits a single line
    out[0] = '\0';
    Result rc = swkbdShow(&kbd, out, outlen);
    swkbdClose(&kbd);
    padUpdate(&g_pad);
    g_prev_buttons = padGetButtons(&g_pad);
    return R_SUCCEEDED(rc) && out[0];
}

void kv_row(float x, float y, float w, const char *k, const char *v, ImU32 vcol) {
    draw::text(x, y, 26, draw::MUTED, k);
    ImVec2 vt = draw::text_size(26, v, true);
    draw::text(x + w - vt.x, y, 26, vcol, v, true);
    draw::rect(x, y + 44, w, 1.2f, draw::LINE, 0);
}

// ---------- LIVE ----------
void live_neutral() {
    memset(&g_live_pad, 0, sizeof(g_live_pad));
    g_live_pad.hat = SWITCH_HAT_NOTHING;
    g_live_pad.lx = g_live_pad.ly = g_live_pad.rx = g_live_pad.ry = SWITCH_STICK_MID;
}

void live_add(float x, float y, float w, float h, const char *label, LiveKind kind, uint8_t mod = 0, uint8_t key = 0, uint16_t bit = 0, uint8_t hat = SWITCH_HAT_NOTHING) {
    if (g_live_key_count >= (int)(sizeof(g_live_keys) / sizeof(g_live_keys[0]))) return;
    g_live_keys[g_live_key_count++] = LiveKey{Rect{x, y, w, h}, label, kind, mod, key, bit, hat};
}

void leave_live() {
    if (carry_enabled()) carry_set_enabled(false);
    live_release_all();
    live_set_enabled(false);
    g_live_mods = 0;
    g_live_active = -1;
}

void enter_live() {
    live_set_enabled(true);
    live_release_all();
    g_live_mods = 0;
    g_live_active = -1;
    live_neutral();
    live_set_pad(&g_live_pad);
}

void live_key_release() {
    if (g_live_active < 0) return;
    const LiveKey &k = g_live_keys[g_live_active];
    if (k.kind == LK_KEY || k.kind == LK_SHORTCUT) {
        live_set_key(g_live_mods, 0);
    } else if (k.kind == LK_PAD) {
        g_live_pad.buttons &= (uint16_t)~k.bit;
        live_set_pad(&g_live_pad);
    } else if (k.kind == LK_HAT) {
        g_live_pad.hat = SWITCH_HAT_NOTHING;
        live_set_pad(&g_live_pad);
    }
    g_live_active = -1;
}

void live_key_press(int i) {
    const LiveKey &k = g_live_keys[i];
    switch (k.kind) {
        case LK_KEY:
            g_live_active = i;
            live_set_key(g_live_mods, k.key);
            break;
        case LK_MOD:
            g_live_mods ^= k.mod;
            live_set_key(g_live_mods, 0);
            break;
        case LK_PAD:
            g_live_active = i;
            g_live_pad.buttons |= k.bit;
            live_set_pad(&g_live_pad);
            break;
        case LK_HAT:
            g_live_active = i;
            g_live_pad.hat = k.hat;
            live_set_pad(&g_live_pad);
            break;
        case LK_SHORTCUT:
            g_live_active = i;
            live_set_key(k.mod, k.key);
            break;
        case LK_CARRY:
            carry_set_enabled(!carry_enabled());
            break;
        case LK_RELEASE:
            live_release_all();
            g_live_mods = 0;
            live_neutral();
            live_set_pad(&g_live_pad);
            g_live_active = -1;
            break;
        case LK_RECORD:
            set_toast(record_toggle() ? "Recording... tap Stop to save"
                                      : "Saved - find it in Scripts");
            break;
    }
}

// Does the physical controller currently hold the button this on-screen key
// represents? Lets a real Joy-Con press light up the drawn gamepad.
bool phys_live_active(const LiveKey &k) {
    // Only reflect the physical controller when its input is actually being
    // passed through; otherwise the Joy-Con is driving this app's menus, not
    // the virtual pad, and lighting it up would be misleading. With
    // pass-through off, only touchscreen presses light the buttons.
    if (!carry_enabled()) return false;
    uint64_t h = padGetButtons(&g_pad);
    if (k.kind == LK_PAD) {
        switch (k.bit) {
            case SWITCH_BTN_A: return (h & HidNpadButton_A) != 0;
            case SWITCH_BTN_B: return (h & HidNpadButton_B) != 0;
            case SWITCH_BTN_X: return (h & HidNpadButton_X) != 0;
            case SWITCH_BTN_Y: return (h & HidNpadButton_Y) != 0;
            case SWITCH_BTN_L: return (h & HidNpadButton_L) != 0;
            case SWITCH_BTN_R: return (h & HidNpadButton_R) != 0;
            case SWITCH_BTN_ZL: return (h & HidNpadButton_ZL) != 0;
            case SWITCH_BTN_ZR: return (h & HidNpadButton_ZR) != 0;
            case SWITCH_BTN_MINUS: return (h & HidNpadButton_Minus) != 0;
            case SWITCH_BTN_PLUS: return (h & HidNpadButton_Plus) != 0;
            case SWITCH_BTN_L3: return (h & HidNpadButton_StickL) != 0;
            case SWITCH_BTN_R3: return (h & HidNpadButton_StickR) != 0;
            default: return false;
        }
    }
    if (k.kind == LK_HAT) {
        switch (k.hat) {
            case SWITCH_HAT_UP: return (h & HidNpadButton_Up) != 0;
            case SWITCH_HAT_DOWN: return (h & HidNpadButton_Down) != 0;
            case SWITCH_HAT_LEFT: return (h & HidNpadButton_Left) != 0;
            case SWITCH_HAT_RIGHT: return (h & HidNpadButton_Right) != 0;
            default: return false;
        }
    }
    return false;
}

void draw_live_key(const LiveKey &k, int i) {
    bool active = (i == g_live_active) || (k.kind == LK_MOD && (g_live_mods & k.mod) != 0) || phys_live_active(k);
    bool round = (k.kind == LK_PAD && (k.bit == SWITCH_BTN_A || k.bit == SWITCH_BTN_B || k.bit == SWITCH_BTN_X || k.bit == SWITCH_BTN_Y));
    float rounding = round ? k.r.h / 2 : 12;
    draw::rect(k.r.x, k.r.y, k.r.w, k.r.h, active ? draw::ACCENT : draw::PANEL2, rounding);
    draw::frame(k.r.x, k.r.y, k.r.w, k.r.h, active ? draw::WHITE : draw::LINE, rounding, active ? 2.0f : 1.2f);
    float fs = strlen(k.label) > 6 ? 22.0f : 30.0f;
    ImVec2 ts = draw::text_size(fs, k.label, true);
    if (ts.x > k.r.w - 10) {
        draw::text_clip(k.r.x + 6, k.r.y + (k.r.h - ts.y) / 2, fs, active ? draw::WHITE : draw::TEXT, k.label, k.r.w - 10, true);
    } else {
        draw::text(k.r.x + (k.r.w - ts.x) / 2, k.r.y + (k.r.h - ts.y) / 2, fs, active ? draw::WHITE : draw::TEXT, k.label, true);
    }
}

void draw_live(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)s; (void)u;
    g_live_key_count = 0;
    float px = MARGIN, py = CONTENT_Y, pw = W - 2 * MARGIN;
    float live_bottom = H - 24.0f;
    float ty = py, segh = 72;

    draw::text(px, ty + (segh - 32) / 2, 32, draw::TEXT, "Keyboard + Gamepad", true);

    // right-aligned controls
    float rel_w = 190, rec_w = 210, carry_w = 420;
    float cx = px + pw - rel_w;
    live_add(cx, ty, rel_w, segh, "Release all", LK_RELEASE);
    cx -= rec_w + 14;
    live_add(cx, ty, rec_w, segh, record_active() ? "Stop recording" : "Record", LK_RECORD);
    cx -= carry_w + 14;
    live_add(cx, ty, carry_w, segh, "", LK_CARRY);

    float body_y = ty + segh + 20;
    if (carry_enabled()) {
        float bh = 60;
        draw::rect(px, body_y, pw, bh, IM_COL32(217, 182, 94, 32), 12);
        draw::frame(px, body_y, pw, bh, IM_COL32(217, 182, 94, 140), 12, 1.5f);
        draw::text(px + 20, body_y + (bh - 27) / 2, 27, draw::GOLD,
                   "Joy-Con pass-through is on - use the touchscreen to control this app.", true);
        body_y += bh + 16;
    }

    float body_h = live_bottom - body_y;
    float gap = 16;
    float game_h = body_h * 0.38f;
    if (game_h < 240) game_h = 240;
    float kbd_h = body_h - game_h - gap;

    // ---------- gamepad (top) ----------
    draw::panel(px, body_y, pw, game_h);
    draw::text(px + 18, body_y + 10, 22, draw::MUTED, "GAMEPAD", true);

    float sh_y = body_y + 34, sh_w = 132, sh_h = 52, sh_g = 14;
    const char *shl[] = {"L", "ZL", "R", "ZR"};
    uint16_t shb[] = {SWITCH_BTN_L, SWITCH_BTN_ZL, SWITCH_BTN_R, SWITCH_BTN_ZR};
    float sh_total = 4 * sh_w + 3 * sh_g;
    float sh_x = px + pw / 2 - sh_total / 2;
    for (int i = 0; i < 4; i++) live_add(sh_x + i * (sh_w + sh_g), sh_y, sh_w, sh_h, shl[i], LK_PAD, 0, 0, shb[i]);

    float mid_y = body_y + game_h * 0.52f;
    float dcx = px + 180, db = 60;
    live_add(dcx - db / 2, mid_y - db - 4, db, db, "Up", LK_HAT, 0, 0, 0, SWITCH_HAT_UP);
    live_add(dcx - db - 4 - db / 2, mid_y, db, db, "Lt", LK_HAT, 0, 0, 0, SWITCH_HAT_LEFT);
    live_add(dcx + 4 + db / 2, mid_y, db, db, "Rt", LK_HAT, 0, 0, 0, SWITCH_HAT_RIGHT);
    live_add(dcx - db / 2, mid_y + db + 4, db, db, "Dn", LK_HAT, 0, 0, 0, SWITCH_HAT_DOWN);

    float fcx = px + pw - 180, fb = 72;
    live_add(fcx - fb / 2, mid_y - fb - 4, fb, fb, "X", LK_PAD, 0, 0, SWITCH_BTN_X);
    live_add(fcx - fb - 4 - fb / 2, mid_y, fb, fb, "Y", LK_PAD, 0, 0, SWITCH_BTN_Y);
    live_add(fcx + 4 + fb / 2, mid_y, fb, fb, "A", LK_PAD, 0, 0, SWITCH_BTN_A);
    live_add(fcx - fb / 2, mid_y + fb + 4, fb, fb, "B", LK_PAD, 0, 0, SWITCH_BTN_B);

    float sy_y = body_y + game_h - 62, sy_w = 132, sy_h = 48, sy_g = 14;
    const char *syl[] = {"-", "+", "L3", "R3"};
    uint16_t syb[] = {SWITCH_BTN_MINUS, SWITCH_BTN_PLUS, SWITCH_BTN_L3, SWITCH_BTN_R3};
    float sy_total = 4 * sy_w + 3 * sy_g;
    float sy_x = px + pw / 2 - sy_total / 2;
    for (int i = 0; i < 4; i++) live_add(sy_x + i * (sy_w + sy_g), sy_y, sy_w, sy_h, syl[i], LK_PAD, 0, 0, syb[i]);

    // ---------- keyboard (below) ----------
    float ky0 = body_y + game_h + gap;
    draw::panel(px, ky0, pw, kbd_h);
    draw::text(px + 18, ky0 + 10, 22, draw::MUTED, "KEYBOARD", true);
    const char *modhint = "Ctrl / Alt / Shift latch until tapped again - Release all clears everything";
    draw::text(px + pw - 18 - draw::text_size(20, modhint).x, ky0 + 12, 20, draw::MUTED, modhint);

    float kx = px + 20, ky = ky0 + 40;
    float kw = (pw - 40 - 13 * 10) / 14.0f;
    float kg = 8;
    float kh = (kbd_h - 56 - 4 * kg) / 5.0f;
    if (kh < 44) kh = 44;

    static const char *r1l[] = {"`", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", "Back"};
    static const uint8_t r1k[] = {53, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 45, 46, 42};
    static const char *r2l[] = {"Tab", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "[", "]", "\\"};
    static const uint8_t r2k[] = {43, 20, 26, 8, 21, 23, 28, 24, 12, 18, 19, 47, 48, 49};
    static const char *r3l[] = {"Esc", "a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "'", "Enter", ""};
    static const uint8_t r3k[] = {41, 4, 22, 7, 9, 10, 11, 13, 14, 15, 51, 52, 40, 0};
    static const char *r4l[] = {"z", "x", "c", "v", "b", "n", "m", ",", ".", "/", "Up", "Left", "Down", "Right"};
    static const uint8_t r4k[] = {29, 27, 6, 25, 5, 17, 16, 54, 55, 56, 82, 80, 81, 79};

    auto row = [&](const char *labels[], const uint8_t keys[], int n, float y) {
        for (int i = 0; i < n; i++) {
            if (!labels[i][0]) continue;
            live_add(kx + i * (kw + kg), y, kw, kh, labels[i], LK_KEY, 0, keys[i]);
        }
    };
    row(r1l, r1k, 14, ky);
    row(r2l, r2k, 14, ky + (kh + kg));
    row(r3l, r3k, 13, ky + 2 * (kh + kg));
    row(r4l, r4k, 14, ky + 3 * (kh + kg));

    float y5 = ky + 4 * (kh + kg);
    live_add(kx, y5, kw * 2 + kg, kh, "Ctrl", LK_MOD, 1);
    live_add(kx + 2 * (kw + kg), y5, kw * 2 + kg, kh, "Alt", LK_MOD, 4);
    live_add(kx + 4 * (kw + kg), y5, kw * 2 + kg, kh, "Shift", LK_MOD, 2);
    live_add(kx + 6 * (kw + kg), y5, kw * 4 + 3 * kg, kh, "Space", LK_KEY, 0, 44);
    live_add(kx + 10 * (kw + kg), y5, kw * 2 + kg, kh, "Alt+Enter", LK_SHORTCUT, 4, 40);
    live_add(kx + 12 * (kw + kg), y5, kw * 2 + kg, kh, "Alt+Esc", LK_SHORTCUT, 4, 41);

    for (int i = 0; i < g_live_key_count; i++) draw_live_key(g_live_keys[i], i);
    for (int i = 0; i < g_live_key_count; i++) {
        const LiveKey &k = g_live_keys[i];
        if ((k.kind == LK_CARRY && carry_enabled()) || (k.kind == LK_RECORD && record_active())) {
            draw::frame(k.r.x, k.r.y, k.r.w, k.r.h,
                        k.kind == LK_RECORD ? draw::RED_HOT : draw::ACCENT, 16, 2.5f);
        }
        if (k.kind == LK_CARRY) {
            toggle_switch(k.r.x + 16, k.r.y + (k.r.h - 36) / 2, carry_enabled());
            ImVec2 lt = draw::text_size(27, "Pass through Joy-Con", true);
            draw::text(k.r.x + 92, k.r.y + (k.r.h - lt.y) / 2, 27, draw::TEXT, "Pass through Joy-Con", true);
        }
    }
}


static bool name_is_seed7(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    return strcasecmp(dot, ".speed7") == 0 || strcasecmp(dot, ".seed7") == 0 || strcasecmp(dot, ".c7s") == 0;
}

// ============================================================================
//  LDN + JS tabs (redesign)
//  A four-step wizard (Find lobby -> Join -> Inject loader -> Done) with
//  USB-Macros-style payload rows, roomy lobby cards, and a single always-
//  visible focus ring so the whole thing is usable with the d-pad alone.
//  Everything drawn here maps to real ldn_route_* / remote_js_* state.
// ============================================================================

void ldn_select_payload(int ent_idx);  // fwd
void ldn_prompt_test_chat();            // fwd

namespace ldnui {
const ImU32 SEL2 = IM_COL32(22, 41, 74, 255);   // "selected but not focused" fill
const ImU32 FOCUS_GLOW = IM_COL32(255, 255, 255, 30);

// A list row with the focus/selected/normal treatment shared by every list.
void row_frame(const Rect &r, bool focus, bool sel) {
    if (focus) draw::dl()->AddRectFilled(ImVec2(r.x - 6, r.y - 6), ImVec2(r.x + r.w + 6, r.y + r.h + 6),
                                         FOCUS_GLOW, 18);
    ImU32 bg = focus ? draw::SEL : sel ? SEL2 : draw::PANEL2;
    ImU32 br = focus ? draw::WHITE : sel ? draw::ACCENT : draw::LINE;
    draw::rect(r.x, r.y, r.w, r.h, bg, 14);
    draw::frame(r.x, r.y, r.w, r.h, br, 14, focus ? 3.0f : sel ? 2.0f : 1.2f);
}

// A roomy file row (icon + name + meta + type tags + size), like USB Macros.
void file_row(const Rect &r, const Seed7Entry &e, bool focus, bool sel) {
    row_frame(r, focus, sel);
    draw::file_icon(r.x + 20, r.y + (r.h - 48) / 2, 48, mode_icon_col(mode_from_types(e.types)));
    float tx = r.x + 84;
    float tagw = type_tags_w(e.types);
    char sz[32];
    format_size(e.size, sz, sizeof(sz));
    float szw = draw::text_size(22, sz).x;
    float right_pad = tagw + szw + 48;
    draw::text_clip(tx, r.y + 22, 32, draw::TEXT, e.name, r.w - 84 - right_pad, true);
    char meta[220];
    if (e.header) snprintf(meta, sizeof(meta), "%s - %d lines", e.title, e.lines);
    else snprintf(meta, sizeof(meta), "no header - %d lines", e.lines);
    draw::text_clip(tx, r.y + 60, 23, draw::MUTED, meta, r.w - 84 - right_pad);
    float tagx = r.x + r.w - 20 - szw - 16 - tagw;
    draw_type_tags(tagx, r.y + (r.h - 30) / 2, e.types);
    draw::text(r.x + r.w - 20 - szw, r.y + (r.h - 24) / 2, 22, draw::MUTED, sz);
}

// Signal-strength bars (0..4).
void bars(float x, float cy, int level, ImU32 col) {
    int lv = level < 0 ? 0 : level > 4 ? 4 : level;
    const float bw = 8, gap = 5;
    for (int i = 0; i < 4; i++) {
        float bh = 10.0f + i * 6.0f;
        draw::rect(x + i * (bw + gap), cy - bh, bw, bh, (i < lv) ? col : draw::LINE, 2);
    }
}

// Player-count pips.
void pips(float x, float y, int n, int max) {
    if (max < 1) max = 1;
    if (max > 8) max = 8;
    float r = 9, g = 7;
    for (int i = 0; i < max; i++) {
        float cx = x + r + i * (2 * r + g), cy = y + r;
        if (i < n) draw::dl()->AddCircleFilled(ImVec2(cx, cy), r, draw::OK, 16);
        else draw::dl()->AddCircle(ImVec2(cx, cy), r, draw::MUTED, 16, 2.0f);
    }
}

// A lobby card. `letter` is A, B, C... from the row index.
void lobby_row(const Rect &r, const LdnLobbyInfo *li, char letter, bool focus, bool sel) {
    bool full = !li->joinable;
    row_frame(r, focus, sel);
    // avatar
    float av = 64, ax = r.x + 20, ay = r.y + (r.h - av) / 2;
    draw::rect(ax, ay, av, av, IM_COL32(217, 182, 94, 36), 14);
    draw::frame(ax, ay, av, av, IM_COL32(217, 182, 94, 110), 14, 1.5f);
    char ls[2] = {letter, 0};
    ImVec2 lt = draw::text_size(30, ls, true);
    draw::dl()->AddText(platform::font_mono, 30, ImVec2(ax + (av - lt.x) / 2, ay + (av - lt.y) / 2), draw::GOLD, ls);
    // title + ssid
    float tx = ax + av + 18;
    ImU32 tc = full ? draw::MUTED : draw::TEXT;
    char title[64];
    snprintf(title, sizeof(title), "Civ 7 lobby - channel %d", (int)li->channel);
    draw::text_clip(tx, r.y + 24, 30, tc, title, 360, true);
    draw::dl()->AddText(platform::font_mono, 20, ImVec2(tx, r.y + 60), draw::MUTED,
                        li->ssid[0] ? li->ssid : "(hidden network)");
    // players
    float colx = r.x + r.w - 150 - 130 - 250;
    pips(colx, r.y + 24, li->node_count, li->node_count_max);
    char pc[24];
    snprintf(pc, sizeof(pc), "%d/%d players", (int)li->node_count, (int)li->node_count_max);
    draw::text(colx, r.y + 58, 20, draw::MUTED, pc);
    // signal
    float sigx = r.x + r.w - 150 - 130;
    bars(sigx, r.y + 44, li->link_level, full ? draw::MUTED : draw::TEXT);
    draw::text(sigx, r.y + 58, 20, draw::MUTED, "signal");
    // badge
    const char *bt = full ? "Full" : "Joinable";
    ImU32 bfg = full ? IM_COL32(255, 176, 176, 255) : IM_COL32(126, 230, 184, 255);
    ImU32 bbg = full ? IM_COL32(255, 107, 107, 36) : IM_COL32(60, 207, 145, 36);
    ImVec2 bts = draw::text_size(20, bt, true);
    float bw = bts.x + 24, bx = r.x + r.w - 20 - bw;
    draw::rect(bx, r.y + (r.h - 30) / 2, bw, 30, bbg, 8);
    draw::text(bx + 12, r.y + (r.h - bts.y) / 2, 20, bfg, bt, true);
}

// The wizard header, for 2..5 steps. Draws a numbered chip per step: done
// steps get a green check, the current one an accent ring + fill, later ones
// stay muted. Returns its bottom Y.
float stepper_n(float x, float y, float w, int n, const char *const *labels,
                const char *const *subs, int cur) {
    if (n < 2) n = 2;
    if (n > 5) n = 5;
    float gap = 10, aw = (w - (n - 1) * gap) / n, h = 60;
    for (int i = 0; i < n; i++) {
        int num = i + 1;
        bool cur_s = num == cur, done = num < cur;
        float bx = x + i * (aw + gap);
        ImU32 fr = cur_s ? draw::ACCENT : done ? draw::OK : draw::LINE;
        ImU32 bg = cur_s ? SEL2 : draw::PANEL;
        draw::rect(bx, y, aw, h, bg, 14);
        draw::frame(bx, y, aw, h, fr, 14, cur_s ? 2.0f : 1.3f);
        // number badge (completed pills keep their step number in green)
        float bd = 36, bdx = bx + 22, bdy = y + (h - bd) / 2;
        char ns[2] = {(char)('0' + num), 0};
        if (done) {
            draw::dl()->AddCircleFilled(ImVec2(bdx + bd / 2, bdy + bd / 2), bd / 2, draw::OK, 20);
            draw::text_centered(bdx + bd / 2, bdy + bd / 2, 20, draw::BG, ns, true);
        } else {
            ImU32 c = cur_s ? draw::ACCENT : draw::MUTED;
            if (cur_s) draw::dl()->AddCircleFilled(ImVec2(bdx + bd / 2, bdy + bd / 2), bd / 2, draw::ACCENT, 20);
            else draw::dl()->AddCircle(ImVec2(bdx + bd / 2, bdy + bd / 2), bd / 2, c, 20, 2.0f);
            draw::text_centered(bdx + bd / 2, bdy + bd / 2, 20, cur_s ? draw::WHITE : c, ns, true);
        }
        ImU32 tc = cur_s ? draw::TEXT : done ? draw::OK : draw::MUTED;
        float tlx = bdx + bd + 14, subw = 0;
        if (subs && subs[i] && subs[i][0]) subw = draw::text_size(20, subs[i]).x + 14;
        draw::text_clip(tlx, y + (h - 26) / 2, 26, tc, labels[i], aw - (tlx - bx) - 18 - subw, true);
        if (subw > 0) {
            ImVec2 st = draw::text_size(20, subs[i]);
            draw::text(bx + aw - 18 - st.x, y + (h - st.y) / 2, 20, draw::MUTED, subs[i]);
        }
    }
    return y + h;
}

// The LDN tab's four-step header. Returns its bottom Y.
float stepper(float x, float y, float w, int cur, const char *sub2, const char *sub3) {
    static const char *labels[4] = {"Find lobby", "Join", "Inject loader", "Done"};
    const char *subs[4] = {nullptr, sub2, sub3, nullptr};
    return stepper_n(x, y, w, 4, labels, subs, cur);
}
// A stacked action button. Returns its rect for hit-testing.
Rect action(float x, float y, float w, float h, Action glyph, const char *title,
            const char *sub, bool primary, bool focus, bool danger, bool disabled) {
    ImU32 bg = primary ? (disabled ? draw::PANEL2 : draw::ACCENT) : draw::PANEL2;
    ImU32 br = focus ? draw::WHITE : primary && !disabled ? draw::ACCENT : draw::LINE;
    if (focus) draw::dl()->AddRectFilled(ImVec2(x - 6, y - 6), ImVec2(x + w + 6, y + h + 6), FOCUS_GLOW, 18);
    draw::rect(x, y, w, h, bg, 16);
    draw::frame(x, y, w, h, br, 16, focus ? 3.0f : 1.6f);
    draw::button(x + 26, y + (h - (sub ? 56 : 48)) / 2, sub ? 56 : 48, glyph);
    float tx = x + 26 + (sub ? 56 : 48) + 22;
    ImU32 fg = disabled ? draw::MUTED : primary ? draw::WHITE : danger ? IM_COL32(255, 154, 154, 255) : draw::TEXT;
    draw::text(tx, y + (sub ? 22 : (h - 32) / 2), sub ? 34 : 32, fg, title, true);
    if (sub) {
        ImU32 sc = primary ? IM_COL32(255, 255, 255, 210) : draw::MUTED;
        draw::text_clip(tx, y + 68, 21, sc, sub, w - (tx - x) - 24);
    }
    return {x, y, w, h};
}

// Dim scrim behind a modal/overlay card.
void scrim(float a = 200) {
    draw::dl()->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 8, 16, (int)a));
}

// A checklist row used in the joining overlay. state: 0 todo, 1 now, 2 done.
void check(float x, float y, float w, int state, const char *label, const char *right) {
    float c = 44, cy = y + (48 - c) / 2;
    if (state == 2) {
        draw::dl()->AddCircleFilled(ImVec2(x + c / 2, cy + c / 2), c / 2, draw::OK, 20);
        draw::checkmark(x + c / 2, cy + c / 2, c * 0.60f, draw::BG, 3.2f);
    } else if (state == 1) {
        draw::dl()->AddCircle(ImVec2(x + c / 2, cy + c / 2), c / 2, draw::ACCENT, 20, 3.0f);
        draw::spinner(x + c / 2, cy + c / 2, c / 2 - 3, draw::ACCENT);
    } else {
        draw::dl()->AddCircle(ImVec2(x + c / 2, cy + c / 2), c / 2, draw::MUTED, 20, 2.5f);
    }
    ImU32 tc = state == 0 ? draw::MUTED : draw::TEXT;
    draw::text(x + c + 20, y + (48 - 32) / 2, 32, tc, label, false);
    if (right && right[0]) {
        ImVec2 rt = draw::text_size(24, right);
        draw::text(x + w - rt.x, y + (48 - rt.y) / 2, 24, draw::MUTED, right);
    }
}

// Placeholder rows for a list that is still filling in, so a scan reads as
// "loading" rather than "empty".
void skeleton_rows(float x, float y, float w, int n) {
    for (int i = 0; i < n; i++) {
        float ry = y + i * 116;
        draw::rect(x, ry, w, 104, draw::PANEL2, 14);
        draw::rect(x + 20, ry + 28, 64, 64, draw::LINE, 12);
        draw::rect(x + 104, ry + 30, 360 - i * 40, 26, draw::LINE, 6);
        draw::rect(x + 104, ry + 66, 520 - i * 60, 18, draw::LINE, 6);
    }
}

// A roomy card for something found on the network (a RemoteJS loader, an
// Artemis HTTP server) -- same shape as the LDN lobby card: letter avatar,
// address, mono sub-line, state badge on the right.
void net_row(const Rect &r, char letter, const char *addr, const char *sub,
             const char *badge, ImU32 bfg, ImU32 bbg, bool focus, bool sel) {
    row_frame(r, focus, sel);
    float av = 64, ax = r.x + 20, ay = r.y + (r.h - av) / 2;
    draw::rect(ax, ay, av, av, IM_COL32(47, 140, 255, 36), 14);
    draw::frame(ax, ay, av, av, IM_COL32(47, 140, 255, 110), 14, 1.5f);
    char ls[2] = {letter, 0};
    ImVec2 lt = draw::text_size(30, ls, true);
    draw::dl()->AddText(platform::font_mono, 30,
                        ImVec2(ax + (av - lt.x) / 2, ay + (av - lt.y) / 2), draw::ACCENT, ls);
    float bx = r.x + r.w - 20;
    if (badge && badge[0]) {
        ImVec2 bts = draw::text_size(20, badge, true);
        float bw = bts.x + 24;
        bx -= bw;
        draw::rect(bx, r.y + (r.h - 30) / 2, bw, 30, bbg, 8);
        draw::text(bx + 12, r.y + (r.h - bts.y) / 2, 20, bfg, badge, true);
    }
    float tx = ax + av + 18, tmax = bx - 20 - tx;
    if (tmax < 120) tmax = 120;
    draw::text_clip(tx, r.y + 24, 32, focus ? draw::WHITE : draw::TEXT, addr, tmax, true);
    if (sub && sub[0])
        draw::dl()->AddText(platform::font_mono, 20, ImVec2(tx, r.y + 62), draw::MUTED, sub);
}

// A numbered "set this up first" list for an empty list panel, matching the
// LDN tab's first-run how-to.
void howto(float x, float y, float w, const char *title, const char *lead,
           const char *const steps[][2], int n) {
    draw::text_clip(x, y, 44, draw::TEXT, title, w, true);
    if (lead && lead[0]) draw::text_clip(x, y + 56, 29, draw::MUTED, lead, w);
    for (int i = 0; i < n; i++) {
        float ry = y + 128 + i * 86;
        draw::text_clip(x, ry, 30, draw::TEXT, steps[i][0], w, true);
        draw::text_clip(x + 40, ry + 38, 25, draw::MUTED, steps[i][1], w - 40);
    }
}

// The green "it worked" block that closes out every tool. Returns the Y just
// below the last line it drew.
float done_block(float x, float y, float w, const char *title, const char *line,
                 const char *b1, const char *b2) {
    draw::dl()->AddCircleFilled(ImVec2(x + 42, y + 42), 42, IM_COL32(60, 207, 145, 40), 24);
    draw::checkmark(x + 42, y + 42, 44.0f, draw::OK, 4.5f);
    draw::text_clip(x + 100, y + 8, 36, draw::OK, title, w - 100, true);
    if (line && line[0]) draw::text_clip(x + 100, y + 54, 24, draw::MUTED, line, w - 100);
    float cy = y + 124;
    if (b1 && b1[0]) { draw::text_clip(x, cy, 24, draw::MUTED, b1, w); cy += 34; }
    if (b2 && b2[0]) { draw::text_clip(x, cy, 24, draw::MUTED, b2, w); cy += 34; }
    return cy;
}

// A slim connection strip: state dot (or spinner while busy), headline, live
// status line, and an optional button chip on the right. Returns the chip's
// rect so the caller can hit-test it (zero-sized when there is no chip).
Rect conn_strip(float x, float y, float w, float h, ImU32 dot, bool spin,
                const char *head, const char *status, Action chip_glyph, const char *chip) {
    draw::panel(x, y, w, h);
    float cx = x + 46, cy = y + h / 2;
    draw::dl()->AddCircleFilled(ImVec2(cx, cy), 18, IM_COL32(255, 255, 255, 14), 20);
    if (spin) draw::spinner(cx, cy, 13, draw::ACCENT);
    else draw::dl()->AddCircleFilled(ImVec2(cx, cy), 8, dot, 16);
    Rect cr{};
    float right = x + w - 28;
    if (chip && chip[0]) {
        ImVec2 ts = draw::text_size(24, chip, true);
        float cw = ts.x + 76, chh = 52;
        cr = {right - cw, y + (h - chh) / 2, cw, chh};
        draw::rect(cr.x, cr.y, cr.w, cr.h, draw::PANEL2, 12);
        draw::frame(cr.x, cr.y, cr.w, cr.h, draw::LINE, 12, 1.4f);
        draw::button(cr.x + 12, cr.y + (chh - 40) / 2, 40, chip_glyph);
        draw::text(cr.x + 64, cr.y + (chh - ts.y) / 2, 24, draw::TEXT, chip, true);
        right = cr.x - 20;
    }
    float tx = x + 76;
    draw::text_clip(tx, y + 14, 28, draw::TEXT, head, right - tx, true);
    if (status && status[0]) draw::text_clip(tx, y + 48, 22, draw::MUTED, status, right - tx);
    return cr;
}

// The tail of a worker's log, newest last -- the reassurance that a long
// multi-request job is still moving.
void log_tail(float x, float y, float w, const char *lg, int rows) {
    if (!lg || !lg[0] || rows < 1) return;
    if (rows > 6) rows = 6;
    size_t L = strlen(lg);
    const char *tail = L > 1600 ? lg + L - 1600 : lg;
    char copy[1664];
    snprintf(copy, sizeof(copy), "%s", tail);
    const char *ring[6];
    int ri = 0, rc = 0;
    char *p = copy;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        if (*p) {
            ring[ri] = p;
            ri = (ri + 1) % rows;
            if (rc < rows) rc++;
        }
        if (!nl) break;
        p = nl + 1;
    }
    int first = (ri - rc + rows) % rows;
    for (int i = 0; i < rc; i++) {
        draw::text_clip(x, y, 20, draw::MUTED, ring[(first + i) % rows], w);
        y += 24;
    }
}
}  // namespace ldnui

// ----- payload list helpers (Civ7LDN files from the SD card) -----
void ldn_rebuild_payloads() {
    g_ldn_pay_count = 0;
    for (int i = 0; i < g_count && g_ldn_pay_count < 64; i++) {
        if (!(g_entries[i].types & SEED7_TYPE_CIV7LDN)) continue;
        g_ldn_pay_ent[g_ldn_pay_count++] = i;
    }
    if (g_ldn_pay_sel >= g_ldn_pay_count) g_ldn_pay_sel = g_ldn_pay_count > 0 ? g_ldn_pay_count - 1 : 0;
    if (g_ldn_pay_sel < 0) g_ldn_pay_sel = 0;
    // Keep the route's selected payload in sync with the focused row, defaulting
    // to the RemoteJSLoader when nothing is chosen yet.
    if (g_ldn_pay_count > 0) {
        if (!g_ldn_pay_name[0]) {
            int pick = 0;
            for (int i = 0; i < g_ldn_pay_count; i++)
                if (strstr(g_entries[g_ldn_pay_ent[i]].name, "RemoteJSLoader")) { pick = i; break; }
            g_ldn_pay_sel = pick;
            ldn_select_payload(g_ldn_pay_ent[pick]);
        }
    }
}

// ---- LDN availability ------------------------------------------------------
// LDN injection borrows Civ 7's local-wireless identity, so it only works when
// Speed7 runs either in applet mode (launched from the Album) or as a title
// take-over of Civ 7 itself. Launched over any OTHER title, the LDN stack is
// unavailable and the LDN tab shows a disabled notice instead of the wizard.
//
// Civ 7 (Sid Meier's Civilization VII, Switch) base program ID, from the eShop
// app URL ec.nintendo.com/apps/0100C3601518C000. The Switch 2 Edition is a
// different ID; confirm this against your own title-ID utility if unsure.
static const u64 CIV7_PROGRAM_ID = 0x0100C3601518C000ULL;

// Program (title) ID of the process Speed7 is running inside. In applet mode
// that is the Album applet; as a title take-over it is the hosting game. Fixed
// for the process lifetime, so it is queried once and cached.
static u64 ldn_host_pid(void) {
    static u64 pid = 0;
    static bool got = false;
    if (!got) { got = true; svcGetInfo(&pid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0); }
    return pid;
}

// True only when Speed7 was launched over an application that is NOT Civ 7.
// Applet mode and running over Civ 7 both return false (LDN allowed).
static bool ldn_over_foreign_title(void) {
    if (appletGetAppletType() != AppletType_Application) return false;  // applet mode
    u64 pid = ldn_host_pid();
    return pid != 0 && pid != CIV7_PROGRAM_ID;
}

// ============================ LDN TAB =======================================
void draw_ldn(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)s; (void)u;
    using namespace ldnui;

    // Launched over a non-Civ 7 title: LDN can't run. Show a disabled notice
    // (same amber banner language as the Wi-Fi strip) in place of the wizard.
    if (ldn_over_foreign_title()) {
        float bx = MARGIN, bw = W - 2 * MARGIN, by = CONTENT_Y, bh = 64;
        draw::rect(bx, by, bw, bh, IM_COL32(255, 196, 64, 28), 14);
        draw::frame(bx, by, bw, bh, draw::ACCENT2, 14, 1.4f);
        draw::dl()->AddCircleFilled(ImVec2(bx + 36, by + bh / 2), 15, IM_COL32(255, 196, 64, 46), 20);
        draw::text_centered(bx + 36, by + bh / 2 - 1, 30, draw::ACCENT2, "!", true);
        draw::text(bx + 70, by + (bh - 28) / 2, 28, draw::ACCENT2,
                   "Speed7 opened over a title - LDN feature disabled, reopen in applet", true);

        float py = by + bh + 16;
        draw::panel(bx, py, bw, H - BOTTOM - py - 16);
        float tx = bx + 32;
        draw::text(tx, py + 30, 32, draw::TEXT, "LDN injection needs Civ 7's local wireless", true);
        const char *why[] = {
            "Speed7 is running as a take-over of another game, which can't open Civ 7 LDN lobbies.",
            "Close Speed7 and reopen it one of these ways:",
        };
        draw::text(tx, py + 84, 25, draw::MUTED, why[0], true);
        draw::text(tx, py + 124, 25, draw::MUTED, why[1], true);
        draw::text(tx + 20, py + 168, 26, draw::TEXT, "- In applet mode, from the Album", true);
        draw::text(tx + 20, py + 206, 26, draw::TEXT, "- Held over Civilization VII on this console", true);
        char dbg[64];
        snprintf(dbg, sizeof(dbg), "Detected host title: %016llX", (unsigned long long)ldn_host_pid());
        draw::text(tx, H - BOTTOM - 54, 22, draw::MUTED, dbg, true);

        Hint hints[] = {{ACT_CIRCLE, "SpeedUI"}};
        draw_bottom(hints, 1);
        return;
    }

    bool scanning = ldn_route_scanning();
    // Remember when the last scan finished, for the "N s ago" label.
    static bool was_scanning = false;
    if (was_scanning && !scanning) g_ldn_scan_at = ticks_ms();
    was_scanning = scanning;

    bool connected = ldn_route_connected();
    bool joined = ldn_route_joined();
    bool injecting = ldn_route_injecting();
    bool loader_sent = ldn_route_loader_sent();
    bool join_failed = ldn_route_join_failed();
    int ncount = ldn_route_scan_count();

    int step = 1;
    if (loader_sent) step = 4;
    else if (joined) step = 3;
    else if (connected || (!scanning && ncount > 0)) step = 2;

    char sub2[32] = {0}, sub3[32] = {0};
    if (scanning) {}
    if (connected && !joined) snprintf(sub2, sizeof(sub2), "attempt %d/3", ldn_route_join_attempt());
    if (injecting) snprintf(sub3, sizeof(sub3), "%d / %d", ldn_route_chat_sent(), ldn_route_chat_total());
    else if (joined && loader_sent) snprintf(sub3, sizeof(sub3), "sent");

    float sx = MARGIN, sy = CONTENT_Y, sw = W - 2 * MARGIN;
    float sbot = stepper(sx, sy, sw, step, sub2, sub3);
    float py0 = sbot + 18;
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1120, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;

    // reset hit rects for this frame
    g_ldn_row_count = 0;
    g_ldn_act_count = 0;
    for (int i = 0; i < 24; i++) g_ldn_row_rects[i] = Rect{};
    for (int i = 0; i < 64; i++) g_ldn_pay_rects[i] = Rect{};
    for (int i = 0; i < 4; i++) g_ldn_act_rects[i] = Rect{};
    g_ldn_scan_rect = g_ldn_send_rect = g_ldn_test_rect = g_ldn_js_rect = Rect{};

    // ---------------- SCANNING ----------------
    if (scanning) {
        draw::panel(lx, py0, lw, ph);
        draw::text(lx + 28, py0 + 22, 22, draw::MUTED, "CIV 7 LOBBIES NEARBY", true);
        draw::spinner(lx + lw - 40, py0 + 36, 13, draw::ACCENT);
        // skeleton rows
        for (int i = 0; i < 3; i++) {
            float ry = py0 + 70 + i * 116;
            draw::rect(lx + 16, ry, lw - 32, 104, draw::PANEL2, 14);
            draw::rect(lx + 36, ry + 28, 64, 64, draw::LINE, 12);
            draw::rect(lx + 120, ry + 30, 360 - i * 40, 26, draw::LINE, 6);
            draw::rect(lx + 120, ry + 66, 520 - i * 60, 18, draw::LINE, 6);
        }
        ImVec2 lt = draw::text_size(27, "Listening on all local wireless channels...");
        draw::text(lx + (lw - lt.x) / 2, py0 + ph - 70, 27, draw::MUTED, "Listening on all local wireless channels...");

        draw::panel(rx, py0, rw, ph);
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "SCANNING", true);
        draw::spinner(rx + 60, py0 + 120, 34, draw::ACCENT);
        draw::text(rx + 120, py0 + 96, 34, draw::TEXT, "Looking for lobbies", true);
        draw::text(rx + 120, py0 + 140, 24, draw::MUTED, "The screen stays responsive while it works");
        g_ldn_scan_rect = {rx + 28, py0 + ph - 84, rw - 56, 56};
        draw::red_button(g_ldn_scan_rect.x, g_ldn_scan_rect.y, g_ldn_scan_rect.w, g_ldn_scan_rect.h, "Cancel scan", true);

        Hint hints[] = {{ACT_CIRCLE, "Cancel"}};
        draw_bottom(hints, 1);
        return;
    }

    // ---------------- STAGE 3/4: payload list (joined) ----------------
    if (joined) {
        ldn_rebuild_payloads();
        draw::panel(lx, py0, lw, ph);
        draw::text(lx + 28, py0 + 22, 22, draw::MUTED, "LOADER PAYLOADS ON SD CARD", true);
        char cnt[24];
        snprintf(cnt, sizeof(cnt), "%d file%s", g_ldn_pay_count, g_ldn_pay_count == 1 ? "" : "s");
        float cw = draw::text_size(24, cnt).x;
        draw::text(lx + lw - 28 - cw, py0 + 22, 24, draw::MUTED, cnt);

        const float rtop = 82, rh = 104, rg = 12;
        for (int i = 0; i < g_ldn_pay_count; i++) {
            float ry = py0 + rtop + i * (rh + rg);
            if (ry + rh > py0 + ph - 12) break;
            Rect r{lx + 16, ry, lw - 32, rh};
            g_ldn_pay_rects[i] = r;
            bool focus = (g_ldn_focus == COL_LIST) && i == g_ldn_pay_sel && !loader_sent && !injecting;
            bool sel = i == g_ldn_pay_sel;
            file_row(r, g_entries[g_ldn_pay_ent[i]], focus, sel);
        }
        if (g_ldn_pay_count == 0) {
            const char *a = "No Civ 7 LDN payloads yet";
            const char *b = "Copy a Civ7LDN .Speed7 to sdmc:/switch/Speed7/, then come back.";
            ImVec2 ta = draw::text_size(34, a, true), tb = draw::text_size(26, b);
            draw::text(lx + (lw - ta.x) / 2, py0 + ph / 2 - 40, 34, draw::TEXT, a, true);
            draw::text(lx + (lw - tb.x) / 2, py0 + ph / 2 + 10, 26, draw::MUTED, b);
        }

        // ---- right: detail + actions, or DONE ----
        draw::panel(rx, py0, rw, ph);
        if (loader_sent) {
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "DONE", true);
            float oy = py0 + 70;
            draw::dl()->AddCircleFilled(ImVec2(rx + 28 + 42, oy + 42), 42, IM_COL32(60, 207, 145, 40), 24);
            draw::checkmark(rx + 28 + 42, oy + 42, 44.0f, draw::OK, 4.5f);
            draw::text(rx + 28 + 100, oy + 8, 36, draw::OK, "Loader injected", true);
            char l1[64];
            snprintf(l1, sizeof(l1), "%d of %d lines sent", ldn_route_chat_sent(), ldn_route_chat_total());
            draw::text(rx + 28 + 100, oy + 54, 24, draw::MUTED, l1);
            const char *b1 = "The Switch 2 now runs the Remote JS Loader";
            const char *b2 = "and is waiting for network. Set up the Local AP";
            const char *b3 = "and connect to its Wi-Fi with the next tool.";
            draw::text(rx + 28, oy + 116, 24, draw::MUTED, b1);
            draw::text(rx + 28, oy + 150, 24, draw::MUTED, b2);
            draw::text(rx + 28, oy + 184, 24, draw::MUTED, b3);

            float aw = rw - 56, ax = rx + 28, bh = 104, g = 14;
            float aby = py0 + ph - 28 - bh - g - 84;
            g_ldn_act_count = 3;
            g_ldn_act_rects[0] = action(ax, aby, aw, bh, ACT_CROSS, "Continue & Start Local AP",
                                        "Leaves the lobby and boots Local AP for Switch 2", true,
                                        g_ldn_act == 0, false, false);
            float hw = (aw - g) / 2;
            g_ldn_act_rects[1] = action(ax, aby + bh + g, hw, 84, ACT_TRIANGLE, "Inject again",
                                        nullptr, false, g_ldn_act == 1, false, false);
            g_ldn_act_rects[2] = action(ax + hw + g, aby + bh + g, hw, 84, ACT_CIRCLE, "Leave lobby",
                                        nullptr, false, g_ldn_act == 2, true, false);
            Hint hints[] = {{ACT_CROSS, "Continue & Start AP"}, {ACT_TRIANGLE, "Inject again"}, {ACT_CIRCLE, "Leave lobby"}};
            draw_bottom(hints, 3);
        } else {
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "SELECTED", true);
            if (g_ldn_pay_count > 0) {
                const Seed7Entry &e = g_entries[g_ldn_pay_ent[g_ldn_pay_sel]];
                float x = rx + 28, y = py0 + 60;
                draw_type_tags(x, y, e.types);
                y += 44;
                draw::text_clip(x, y, 34, draw::TEXT, e.name, rw - 56, true);
                y += 46;
                char sz[32];
                format_size(e.size, sz, sizeof(sz));
                char facts[256];
                if (e.header) snprintf(facts, sizeof(facts), "%d chat lines - %s - \"%s\"", e.lines, sz, e.title);
                else snprintf(facts, sizeof(facts), "%d chat lines - %s", e.lines, sz);
                draw::text_clip(x, y, 24, draw::MUTED, facts, rw - 56);
                y += 36;
                draw::text_clip(x, y, 23, draw::MUTED, "Sends every line into the Civ 7 lobby chat.", rw - 56);
            }
            float aw = rw - 56, ax = rx + 28, bh = 112, g = 14;
            float aby = py0 + ph - 28 - bh - g - 84;
            bool can = g_ldn_pay_count > 0;
            g_ldn_act_count = 3;
            g_ldn_act_rects[0] = action(ax, aby, aw, bh, ACT_CROSS, "Inject into chat",
                                        can ? "Sends every line into the Civ 7 lobby chat"
                                            : "Pick a Civ 7 LDN payload first",
                                        true, g_ldn_focus == COL_ACTIONS && g_ldn_act == 0, false, !can);
            float hw = (aw - g) / 2;
            g_ldn_act_rects[1] = action(ax, aby + bh + g, hw, 84, ACT_TRIANGLE, "Test message",
                                        nullptr, false, g_ldn_focus == COL_ACTIONS && g_ldn_act == 1, false, false);
            g_ldn_act_rects[2] = action(ax + hw + g, aby + bh + g, hw, 84, ACT_CIRCLE, "Leave lobby",
                                        nullptr, false, g_ldn_focus == COL_ACTIONS && g_ldn_act == 2, true, false);
            g_ldn_send_rect = g_ldn_act_rects[0];
            g_ldn_test_rect = g_ldn_act_rects[1];
            Hint hints[] = {{ACT_UP, "Move"}, {ACT_CROSS, "Inject"}, {ACT_TRIANGLE, "Test message"}, {ACT_CIRCLE, "Leave lobby"}};
            draw_bottom(hints, 4);
        }

        // ---- INJECTING overlay ----
        if (injecting) {
            scrim(150);
            float cw = 1200, ch = 420, cx = (W - cw) / 2, cy = (H - ch) / 2;
            draw::panel(cx, cy, cw, ch);
            draw::text(cx + 48, cy + 40, 22, draw::MUTED, "INJECTING INTO THE LOBBY CHAT", true);
            draw::text_clip(cx + 48, cy + 76, 40, draw::TEXT, g_ldn_pay_name[0] ? g_ldn_pay_name : "payload", cw - 96, true);
            int sent = ldn_route_chat_sent(), total = ldn_route_chat_total();
            float pct = total > 0 ? (float)sent / (float)total : 0;
            if (pct > 1) pct = 1;
            char big[16];
            snprintf(big, sizeof(big), "%d%%", (int)(pct * 100));
            draw::text(cx + 48, cy + 150, 80, draw::TEXT, big, true);
            char line[48];
            snprintf(line, sizeof(line), "line %d of %d", sent, total);
            draw::text(cx + 230, cy + 188, 30, draw::MUTED, line);
            float bx = cx + 48, by = cy + 250, bw = cw - 96, bh = 24;
            draw::rect(bx, by, bw, bh, draw::PANEL2, bh / 2);
            if (pct > 0) draw::rect(bx, by, bw * pct, bh, draw::ACCENT, bh / 2);
            draw::text(cx + 48, cy + 300, 24, draw::MUTED, "Keep the Switch 2 in the lobby until this finishes.");
            float sbw = 300, sbh = 80;
            g_ldn_scan_rect = {cx + (cw - sbw) / 2, cy + ch - 40 - sbh, sbw, sbh};
            draw::red_button(g_ldn_scan_rect.x, g_ldn_scan_rect.y, sbw, sbh, "Stop", true);
            Hint hints[] = {{ACT_CIRCLE, "Stop"}};
            draw_bottom(hints, 1);
        }
        if (g_ldn_modal == LM_LEAVE) {
            scrim();
            float cw = 800, ch = 420, cx = (W - cw) / 2, cy = (H - ch) / 2;
            draw::panel(cx, cy, cw, ch);
            draw::text(cx + 48, cy + 48, 44, draw::TEXT, "Leave this lobby?", true);
            draw::text(cx + 48, cy + 120, 26, draw::MUTED, "You'll disconnect from the Civ 7 lobby.");
            draw::text(cx + 48, cy + 156, 26, draw::MUTED, "Wi-Fi turns back on when switching tools.");
            float bw = (cw - 96 - 18) / 2, bh = 86, by = cy + ch - 44 - bh;
            g_ldn_modal_rects[0] = action(cx + 48, by, bw, bh, ACT_CIRCLE, "Stay", nullptr, false, g_ldn_modal_sel == 0, false, false);
            g_ldn_modal_rects[1] = action(cx + 48 + bw + 18, by, bw, bh, ACT_CROSS, "Leave", nullptr, true, g_ldn_modal_sel == 1, true, false);
            Hint hints[] = {{ACT_CIRCLE, "Stay"}, {ACT_CROSS, "Leave"}};
            draw_bottom(hints, 2);
        }
        return;
    }

    // ---------------- STAGE 1: find / pick a lobby ----------------
    draw::panel(lx, py0, lw, ph);
    draw::text(lx + 28, py0 + 22, 22, draw::MUTED, "CIV 7 LOBBIES NEARBY", true);

    if (ncount > 0) {
        char hdr[48];
        uint64_t ago = g_ldn_scan_at ? (ticks_ms() - g_ldn_scan_at) / 1000 : 0;
        snprintf(hdr, sizeof(hdr), "%d found - %llus ago", ncount, (unsigned long long)ago);
        float hw = draw::text_size(24, hdr).x;
        g_ldn_test_rect = {lx + lw - 28 - 130, py0 + 18, 130, 44};  // reuse as rescan btn
        draw::rect(g_ldn_test_rect.x, g_ldn_test_rect.y, 130, 44, draw::PANEL2, 10);
        draw::frame(g_ldn_test_rect.x, g_ldn_test_rect.y, 130, 44, draw::LINE, 10, 1.4f);
        draw::button(g_ldn_test_rect.x + 10, py0 + 18 + 4, 36, ACT_SQUARE);
        draw::text(g_ldn_test_rect.x + 54, py0 + 18 + 10, 22, draw::TEXT, "Rescan", true);
        draw::text(g_ldn_test_rect.x - 20 - hw, py0 + 24, 24, draw::MUTED, hdr);

        const float rtop = 82, rh = 104, rg = 12;
        int shown = 0;
        if (g_ldn_selected >= ncount) g_ldn_selected = ncount - 1;
        if (g_ldn_selected < 0) g_ldn_selected = 0;
        for (int i = 0; i < ncount && shown < 24; i++) {
            const LdnLobbyInfo *li = ldn_route_scan_item(i);
            if (!li) break;
            float ry = py0 + rtop + shown * (rh + rg);
            if (ry + rh > py0 + ph - 60) break;
            Rect r{lx + 16, ry, lw - 32, rh};
            g_ldn_row_rects[shown] = r;
            g_ldn_row_ent[shown] = i;
            bool focus = (g_ldn_focus == COL_LIST) && i == g_ldn_selected;
            lobby_row(r, li, (char)('A' + i), focus, i == g_ldn_selected);
            shown++;
        }
        g_ldn_row_count = shown;
        draw::text(lx + 28, py0 + ph - 40, 23, draw::MUTED,
                   "Full lobbies can't be joined. Press A on a lobby to join it.");
    } else {
        // empty / first-run how-to (matches the 4 top stepper pills)
        static const char *const steps[4][2] = {
            {"1  Create the lobby (with the Switch 2)", "Open Civ 7 -> Multiplayer -> Wireless -> Create Game -> Host Lobby"},
            {"2  Join the lobby (with the Switch 1)", "Press A to scan, then pick your Switch 2's lobby and press A to join"},
            {"3  Inject loader (with the Switch 1)", "Select CIV7-RemoteJSLoader.Speed7 and press A to inject into chat"},
            {"4  Done", "Press A to jump to RemoteJSLoader and start Local AP automatically"},
        };
        howto(lx + 40, py0 + 50, lw - 80, "Find a Civ 7 lobby",
              "Host a local wireless lobby in Civ 7 on Switch 2, then scan here.", steps, 4);
    }

    // right: lobby detail (or "Next" when empty)
    draw::panel(rx, py0, rw, ph);
    if (ncount > 0 && g_ldn_row_count > 0) {
        const LdnLobbyInfo *li = ldn_route_scan_item(g_ldn_selected);
        char cap[32];
        snprintf(cap, sizeof(cap), "LOBBY %c", (char)('A' + g_ldn_selected));
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, cap, true);
        float x = rx + 28, y = py0 + 64, kw = rw - 56;
        bool full = li && !li->joinable;
        draw::text(x, y, 36, full ? draw::MUTED : draw::TEXT, "Civ 7 lobby", true);
        draw::text(x, y + 44, 24, draw::MUTED, full ? (li->problem[0] ? li->problem : "Can't join") : "Ready to join");
        y += 96;
        char v[32];
        snprintf(v, sizeof(v), "%d of %d", li ? (int)li->node_count : 0, li ? (int)li->node_count_max : 0);
        kv_row(x, y, kw, "Players", v, draw::TEXT); y += 56;
        snprintf(v, sizeof(v), "%d", li ? (int)li->channel : 0);
        kv_row(x, y, kw, "Channel", v, draw::TEXT); y += 56;
        snprintf(v, sizeof(v), "v%d", li ? (int)li->version : 0);
        kv_row(x, y, kw, "Game version", v, draw::TEXT); y += 56;
        kv_row(x, y, kw, "Joinable", full ? "No" : "Yes", full ? draw::ERR : draw::OK); y += 56;

        char jl[48];
        snprintf(jl, sizeof(jl), "Join lobby %c", (char)('A' + g_ldn_selected));
        g_ldn_send_rect = action(x, py0 + ph - 28 - 112, kw, 112, ACT_CROSS, jl,
                                 full ? "This lobby is full" : "Joins as a player - nothing is sent yet",
                                 true, g_ldn_focus == COL_ACTIONS, false, full);
        g_ldn_act_count = 1;
        Hint hints[] = {{ACT_UP, "Choose lobby"}, {ACT_CROSS, "Join"}, {ACT_SQUARE, "Rescan"}, {ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 4);
    } else {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "NEXT", true);
        draw::text(rx + 28, py0 + 70, 26, draw::MUTED, "Scanning takes about 2 seconds.");
        draw::text(rx + 28, py0 + 106, 26, draw::MUTED, "Lobbies show player count and signal");
        draw::text(rx + 28, py0 + 142, 26, draw::MUTED, "so you can pick the right one.");
        g_ldn_scan_rect = action(rx + 28, py0 + ph - 28 - 112, rw - 56, 112, ACT_CROSS,
                                 "Scan for lobbies", "Local wireless (LDN)", true, true, false, false);
        Hint hints[] = {{ACT_CROSS, "Scan"}, {ACT_L1, ""}, {ACT_R1, "Switch tab"}};
        draw_bottom(hints, 3);
    }

    // ---------------- JOINING overlay ----------------
    if (connected && !joined) {
        scrim();
        float cw = 1000, ch = 560, cx = (W - cw) / 2, cy = (H - ch) / 2;
        draw::panel(cx, cy, cw, ch);
        char cap[32];
        snprintf(cap, sizeof(cap), "JOINING LOBBY %c", (char)('A' + g_ldn_selected));
        draw::text(cx + 48, cy + 40, 22, draw::ERR, cap, true);
        draw::text(cx + 48, cy + 72, 44, draw::TEXT, "Connecting to the host", true);
        draw::text(cx + 48, cy + 128, 25, draw::MUTED, "Keep the Switch 2 on the lobby screen.");
        int attempt = ldn_route_join_attempt();
        char at[24];
        snprintf(at, sizeof(at), "attempt %d of 3", attempt < 1 ? 1 : attempt);
        float cly = cy + 190;
        check(cx + 48, cly, cw - 96, 2, "Connect to local wireless", nullptr);
        check(cx + 48, cly + 64, cw - 96, 1, "Say hello to the host", at);
        check(cx + 48, cly + 128, cw - 96, 0, "Register as a player", nullptr);
        float sbw = 340, sbh = 80;
        g_ldn_scan_rect = {cx + (cw - sbw) / 2, cy + ch - 40 - sbh, sbw, sbh};
        draw::red_button(g_ldn_scan_rect.x, g_ldn_scan_rect.y, sbw, sbh, "Cancel", true);
        Hint hints[] = {{ACT_CIRCLE, "Cancel"}};
        draw_bottom(hints, 1);
    }

    // ---------------- JOIN-FAILED overlay ----------------
    if (join_failed) {
        scrim();
        float cw = 1000, ch = 640, cx = (W - cw) / 2, cy = (H - ch) / 2;
        draw::panel(cx, cy, cw, ch);
        draw::frame(cx, cy, cw, ch, IM_COL32(255, 107, 107, 130), 16, 1.5f);
        draw::text(cx + 48, cy + 40, 22, draw::ERR, "COULD NOT JOIN THE LOBBY", true);
        draw::text(cx + 48, cy + 74, 44, draw::TEXT,
                   ldn_route_join_error()[0] ? ldn_route_join_error() : "The host didn't answer", true);
        draw::text(cx + 48, cy + 132, 25, draw::MUTED, "No reply after 3 attempts.");
        draw::text(cx + 48, cy + 190, 22, draw::MUTED, "USUALLY THIS MEANS", true);
        const char *why[3] = {
            "- The lobby was closed or the game already started",
            "- The Switch 2 is too far away",
            "- The game version does not match (needs hold-R launch over Civ 7)",
        };
        for (int i = 0; i < 3; i++) draw::text(cx + 48, cy + 230 + i * 40, 25, draw::TEXT, why[i]);
        float bw = (cw - 96 - 18) / 2, bh = 86, by = cy + ch - 44 - bh;
        g_ldn_err_rects[0] = action(cx + 48, by, bw, bh, ACT_CROSS, "Try again", nullptr, true, g_ldn_err_sel == 0, false, false);
        g_ldn_err_rects[1] = action(cx + 48 + bw + 18, by, bw, bh, ACT_CIRCLE, "Back to lobbies", nullptr, false, g_ldn_err_sel == 1, false, false);
        Hint hints[] = {{ACT_CROSS, "Try again"}, {ACT_CIRCLE, "Back to lobbies"}};
        draw_bottom(hints, 2);
    }

    // ---------------- LEAVE confirm modal ----------------
    if (g_ldn_modal == LM_LEAVE) {
        scrim();
        float cw = 800, ch = 420, cx = (W - cw) / 2, cy = (H - ch) / 2;
        draw::panel(cx, cy, cw, ch);
        draw::text(cx + 48, cy + 48, 44, draw::TEXT, "Leave this lobby?", true);
        draw::text(cx + 48, cy + 120, 26, draw::MUTED, "You'll need to scan and join again to inject.");
        draw::text(cx + 48, cy + 156, 26, draw::MUTED, "Wi-Fi turns back on.");
        float bw = (cw - 96 - 18) / 2, bh = 86, by = cy + ch - 44 - bh;
        g_ldn_modal_rects[0] = action(cx + 48, by, bw, bh, ACT_CIRCLE, "Stay", nullptr, false, g_ldn_modal_sel == 0, false, false);
        g_ldn_modal_rects[1] = action(cx + 48 + bw + 18, by, bw, bh, ACT_CROSS, "Leave", nullptr, true, g_ldn_modal_sel == 1, true, false);
        Hint hints[] = {{ACT_CIRCLE, "Stay"}, {ACT_CROSS, "Leave"}};
        draw_bottom(hints, 2);
    }
}

void ldn_select_payload(int ent_idx) {
    if (ent_idx < 0 || ent_idx >= g_count) return;
    snprintf(g_ldn_pay_name, sizeof(g_ldn_pay_name), "%s", g_entries[ent_idx].name);
    ldn_route_set_payload(g_ldn_pay_name);
}
void ldn_prompt_test_chat() {
    char text[480] = {0};
    if (ask_text("Civ 7 chat", "Type a line, then OK to send", "", text, sizeof(text)))
        ldn_route_send_chat(text);
}

// ============================ JS TAB ========================================
void js_refresh_list() {
    char prev[128] = {0};
    if (g_js_count > 0 && g_js_selected >= 0 && g_js_selected < g_js_count)
        snprintf(prev, sizeof(prev), "%s", g_js_names[g_js_selected]);

    char old_names[64][128];
    char old_descs[64][128];
    int old_count = g_js_count;
    if (old_count > 0) {
        memcpy(old_names, g_js_names, (size_t)old_count * sizeof(old_names[0]));
        memcpy(old_descs, g_js_descs, (size_t)old_count * sizeof(old_descs[0]));
    }

    g_js_count = remote_js_list(g_js_names, 64);
    char last_js[128] = {0};
    settings_load_last_js(last_js, sizeof(last_js));

    int found_prev = -1;
    for (int i = 0; i < g_js_count; i++) {
        g_js_favs[i] = settings_is_fav_js(g_js_names[i]);
        g_js_is_last[i] = (last_js[0] && strcasecmp(g_js_names[i], last_js) == 0);
        int cached = -1;
        for (int j = 0; j < old_count; j++) {
            if (strcmp(old_names[j], g_js_names[i]) == 0) { cached = j; break; }
        }
        if (cached >= 0) {
            snprintf(g_js_descs[i], sizeof(g_js_descs[i]), "%s", old_descs[cached]);
        } else if (!remote_js_desc(g_js_names[i], g_js_descs[i], sizeof(g_js_descs[i]))) {
            g_js_descs[i][0] = '\0';
        }
        if (prev[0] && strcasecmp(g_js_names[i], prev) == 0) found_prev = i;
    }
    if (found_prev >= 0) g_js_selected = found_prev;
    if (g_js_selected >= g_js_count) g_js_selected = g_js_count > 0 ? g_js_count - 1 : 0;
    if (g_js_selected < 0) g_js_selected = 0;
}

static void js_toggle_favorite(void) {
    if (g_js_count <= 0 || g_js_selected < 0 || g_js_selected >= g_js_count) return;
    char target[128];
    snprintf(target, sizeof(target), "%s", g_js_names[g_js_selected]);
    bool pinned = settings_toggle_fav_js(target);
    js_refresh_list();
    set_toast(pinned ? "Pinned to favorites" : "Removed from favorites");
}

void js_send_selected() {
    if (g_js_count <= 0 || remote_js_busy()) return;
    if (!remote_js_have_loader()) { remote_js_scan(); return; }
    const char *name = g_js_names[g_js_selected];
    if (remote_js_is_persist(name)) {
        uint64_t now = ticks_ms();
        if (g_js_persist_armed == 0 || now - g_js_persist_armed > 6000) {
            g_js_persist_armed = now;   // first press: arm + show the inline warning
            return;
        }
        g_js_persist_armed = 0;         // second press within 6s: commit
    }
    if (launch_popup_gate(PL_JS, name)) return;
    remote_js_send(name);
}

// A plain .js row (combined .Speed7 files already show in the SD list too).
static void js_row(const Rect &r, const char *name, const char *desc, bool fav, bool last, bool focus, bool sel) {
    ldnui::row_frame(r, focus, sel);
    bool persist = remote_js_is_persist(name);
    bool chain = remote_js_is_chain(name);
    draw::file_icon(r.x + 20, r.y + (r.h - 48) / 2, 48,
                    fav     ? draw::GOLD
                    : persist ? IM_COL32(255, 150, 140, 255)
                    : chain ? IM_COL32(255, 198, 120, 255)
                            : IM_COL32(196, 166, 255, 255));
    bool combined = name_is_seed7(name);

    // Tag pills. A kaihen persist file is BOTH a save write (PERSIST) and an
    // FS/kaiHEN chain, so show both.
    struct Tag { const char *label; ImU32 fg, bg; } tags[5];
    int nt = 0;
    if (fav)     tags[nt++] = {"FAV", draw::GOLD, IM_COL32(255, 209, 102, 38)};
    if (last)    tags[nt++] = {"LAST", draw::ACCENT, IM_COL32(114, 174, 255, 36)};
    if (persist) tags[nt++] = {"PERSIST", IM_COL32(255, 150, 140, 255), IM_COL32(255, 107, 107, 38)};
    if (chain)   tags[nt++] = {"FS/kaiHEN", IM_COL32(255, 198, 120, 255), IM_COL32(255, 150, 50, 38)};
    if (!persist && !chain) tags[nt++] = {"CIV 7 Payload", IM_COL32(196, 166, 255, 255), IM_COL32(140, 90, 255, 38)};
    float tagW = 0;
    for (int i = 0; i < nt; i++) tagW += draw::text_size(20, tags[i].label, true).x + 24 + 6;
    if (nt) tagW -= 6;

    char meta[128];
    if (desc && desc[0]) snprintf(meta, sizeof(meta), "%s", desc);
    else if (persist && chain) snprintf(meta, sizeof(meta), "CivSwitchFS + kaiHEN - writes Civ 7 save");
    else if (persist) snprintf(meta, sizeof(meta), "Writes Civ 7 save (one-time)");
    else if (chain) snprintf(meta, sizeof(meta), "CivSwitchFS + kaiHEN chain");
    else snprintf(meta, sizeof(meta), combined ? "CIV 7 Payload + save template" : "plain .js file");

    float textRight = 20 + tagW + 16;
    draw::text_clip(r.x + 84, r.y + 22, 32, draw::TEXT, name, r.w - 84 - textRight, true);
    draw::text_clip(r.x + 84, r.y + 60, 23, draw::MUTED, meta, r.w - 84 - textRight);

    float tx = r.x + r.w - 20 - tagW;
    for (int i = 0; i < nt; i++) {
        ImVec2 ts = draw::text_size(20, tags[i].label, true);
        float tw = ts.x + 24;
        draw::rect(tx, r.y + (r.h - 30) / 2, tw, 30, tags[i].bg, 7);
        draw::text(tx + 12, r.y + (r.h - ts.y) / 2, 20, tags[i].fg, tags[i].label, true);
        tx += tw + 6;
    }
}


// A full-width amber bar shown while infrastructure Wi-Fi is still coming back
// (right after leaving LDN) or otherwise not connected. Returns the vertical
// space it consumed, so callers can push their content down; 0 when hidden, so
// the normal layout is unchanged. Drawn at CONTENT_Y.
static float draw_wifi_banner(const Seed7AppSnapshot &s) {
    // Visibility keys off "do we have a usable IP", not off the LDN stopper:
    // the moment infrastructure Wi-Fi is back (IP refreshed above) the banner
    // clears, even if the stopper thread is still finishing its httpd restart.
    // ldn_route_stopping() only picks the wording.

    bool wifi = s.ip[0] && strcmp(s.ip, "unknown") != 0 && strcmp(s.ip, "0.0.0.0") != 0;
    if (wifi) { g_js_wifi_banner = false; return 0.0f; }
    if (g_tab == TAB_JS && (!g_js_wifi_banner || local_ap_active() || local_ap_starting())) return 0.0f;
    bool stopping = ldn_route_stopping();

    float x = MARGIN, w = W - 2 * MARGIN, y = CONTENT_Y, h = 60;
    draw::rect(x, y, w, h, IM_COL32(255, 196, 64, 28), 14);
    draw::frame(x, y, w, h, draw::ACCENT2, 14, 1.4f);
    draw::spinner(x + 34, y + h / 2, 18, draw::ACCENT2);
    const char *msg = stopping
        ? "Leaving LDN - waiting for Wi-Fi connectivity to resume..."
        : "Waiting for Wi-Fi connectivity to resume...";
    draw::text(x + 72, y + (h - 26) / 2, 26, draw::ACCENT2, msg, true);
    return h + 16;  // bar + gap below it
}

void set_tab(Tab t);  // fwd: the finder offers a jump to the LDN tab

static void js_ask_ip(void) {
    char buf[64];
    if (ask_text("Loader IP", "Switch 2 address (port 9026), e.g. 192.168.0.2",
                 remote_js_loader_ip_str(), buf, sizeof(buf)))
        remote_js_set_loader_ip(buf);
}

static void js_toggle_local_ap(void) {
    g_js_ap_client_since = 0;
    if (local_ap_active() || local_ap_starting()) {
        g_js_auto_scan = false;
        g_js_auto_paused = false;
        local_ap_stop();
        set_toast("Local AP stopped");
    } else {
        g_js_wifi_banner = false;
        g_js_auto_scan = false;
        g_js_auto_paused = false;
        g_js_auto_next = 0;
        local_ap_start();
        set_toast("Starting Local AP...");
    }
}

static void ldn_continue_to_ap(void) {
    set_tab(TAB_JS);
    if (!local_ap_active() && !local_ap_starting()) js_toggle_local_ap();
}

// Runs finder action `i`.
static void js_finder_act(int i, int n) {
    if (n > 0) {
        if (i == 0) {
            remote_js_select_loader(g_js_finder_sel);
            g_js_focus = COL_LIST;
            g_js_act = 0;
            set_toast("Using the loader at %s", remote_js_loader_at(g_js_finder_sel));
        } else if (i == 1) {
            g_js_auto_scan = false;
            g_js_auto_paused = false;
            if (!local_ap_active()) g_js_wifi_banner = true;
            remote_js_scan();
        } else {
            js_ask_ip();
        }
        return;
    }
    bool ap_on = local_ap_active() || local_ap_starting();
    if (ap_on) {
        if (i == 0) { g_js_auto_scan = false; g_js_auto_paused = false; remote_js_scan(); }
        else if (i == 1) js_toggle_local_ap();
        else js_ask_ip();
    } else {
        if (i == 0) js_toggle_local_ap();
        else if (i == 1) { g_js_auto_scan = false; g_js_wifi_banner = true; remote_js_scan(); }
        else js_ask_ip();
    }
}

// ---- step 1: find the Switch 2's RemoteJS loader on the Wi-Fi -------------
void draw_js_finder(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)u;
    using namespace ldnui;

    bool busy = remote_js_busy();
    int n = remote_js_loader_count();
    // Remember when the last scan finished, for the "N s ago" label.
    static bool was_busy = false;
    if (was_busy && !busy) g_js_scan_at = ticks_ms();
    was_busy = busy;

    if (n <= 0) g_js_focus = COL_ACTIONS;   // no list to move through yet
    if (g_js_finder_sel >= n) g_js_finder_sel = n > 0 ? n - 1 : 0;
    if (g_js_finder_sel < 0) g_js_finder_sel = 0;
    int max_act = 2;
    if (g_js_act > max_act) g_js_act = max_act;
    if (g_js_act < 0) g_js_act = 0;

    static const char *labels[4] = {"Find console", "Pick payload", "Send", "Done"};
    char st1[24] = {0};
    if (busy) snprintf(st1, sizeof(st1), "scanning");
    else if (n > 0) snprintf(st1, sizeof(st1), "%d found", n);
    const char *subs[4] = {st1, nullptr, nullptr, nullptr};

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float sy = CONTENT_Y + draw_wifi_banner(s);
    float py0 = stepper_n(sx, sy, sw, 4, labels, subs, 1) + 18;
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1120, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;

    for (int i = 0; i < 16; i++) g_js_finder_rects[i] = Rect{};
    for (int i = 0; i < 4; i++) g_js_act_rects[i] = Rect{};
    g_js_rescan_rect = g_js_scan_rect = g_js_send_rect = Rect{};

    bool ap_on = local_ap_active();
    bool ap_boot = local_ap_starting();
    if (!busy) g_js_auto_scan = false;
    if (ap_on && n == 1 && !busy && !g_js_auto_paused) {
        remote_js_select_loader(0);
    }
    bool ap_ready_client = ap_on && local_ap_client_count() > 0;
    if (ap_ready_client && n == 0) {
        if (g_js_ap_client_since == 0) g_js_ap_client_since = ticks_ms();
    } else {
        g_js_ap_client_since = 0;
    }
    bool ap_port_timeout = ap_ready_client && n == 0 && g_js_ap_client_since > 0 &&
                           (ticks_ms() - g_js_ap_client_since >= 15000);
    if (ap_ready_client && n == 0 && !busy && !g_js_auto_paused && ticks_ms() >= g_js_auto_next) {
        g_js_auto_scan = true;
        g_js_auto_next = ticks_ms() + 300;
        remote_js_scan();
        busy = true;
    }
    bool show_busy = busy && !(g_js_auto_scan && ap_on && n == 0);

    // ---- left: what is on the network ----
    draw::panel(lx, py0, lw, ph);
    draw::text(lx + 28, py0 + 22, 24, draw::MUTED,
               ap_on ? "LOCAL ACCESS POINT (SWITCH 2)" : "REMOTE JS LOADERS ON YOUR WI-FI", true);
    int shown = 0;
    if (show_busy) {
        draw::spinner(lx + lw - 40, py0 + 36, 13, draw::ACCENT);
        skeleton_rows(lx + 16, py0 + 82, lw - 32, 3);
        const char *l = "Knocking on port 9026 across your subnet...";
        ImVec2 lt = draw::text_size(27, l);
        draw::text(lx + (lw - lt.x) / 2, py0 + ph - 70, 27, draw::MUTED, l);
    } else if (n > 0) {
        char hdr[48];
        uint64_t ago = g_js_scan_at ? (ticks_ms() - g_js_scan_at) / 1000 : 0;
        snprintf(hdr, sizeof(hdr), "%d found - %llus ago", n, (unsigned long long)ago);
        float hw = draw::text_size(24, hdr).x;
        draw::text(lx + lw - 28 - hw, py0 + 24, 24, draw::MUTED, hdr);

        const float rtop = 82, rh = 104, rg = 12;
        for (int i = 0; i < n && i < 16; i++) {
            float ry = py0 + rtop + shown * (rh + rg);
            if (ry + rh > py0 + ph - 60) break;
            Rect r{lx + 16, ry, lw - 32, rh};
            g_js_finder_rects[i] = r;
            bool focus = (g_js_focus == COL_LIST) && i == g_js_finder_sel;
            net_row(r, (char)('A' + i), remote_js_loader_at(i), "port 9026 - Civ 7 RemoteJSLoader",
                    "Answering", IM_COL32(126, 230, 184, 255), IM_COL32(60, 207, 145, 36),
                    focus, i == g_js_finder_sel);
            shown++;
        }
        draw::text(lx + 28, py0 + ph - 40, 23, draw::MUTED,
                   "Press A on a console to use it for the rest of this session.");
    } else if (ap_on || ap_boot) {
        float px = lx + 40, pw = lw - 80, py = py0 + 54;
        if (ap_boot) {
            draw::spinner(px + 22, py + 20, 20, draw::ACCENT2);
            draw::text(px + 60, py + 2, 36, draw::ACCENT2, "Starting Local AP...", true);
        } else {
            char ready_hdr[80];
            snprintf(ready_hdr, sizeof(ready_hdr), "Local AP ready for Switch 2 (2.4 GHz Ch %d)", local_ap_channel());
            draw::text_clip(px, py, 36, draw::OK, ready_hdr, pw, true);
        }
        draw::text_clip(px, py + 46, 23, draw::MUTED,
                        local_ap_dhcp_active()
                            ? "DHCP is active (try Auto IP/DNS first, or enter these Manual settings in order)."
                            : "Change these settings on Switch 2 in order (Nintendo servers are blocked automatically).",
                        pw);
        unsigned o1 = 192, o2 = 168, o3 = 0, o4 = 1;
        if (local_ap_ip_str()[0]) sscanf(local_ap_ip_str(), "%u.%u.%u.%u", &o1, &o2, &o3, &o4);
        char gw_ip[32], s2_ip[32];
        snprintf(gw_ip, sizeof(gw_ip), "%03u.%03u.%03u.%03u", o1, o2, o3, o4);
        snprintf(s2_ip, sizeof(s2_ip), "%03u.%03u.%03u.%03u", o1, o2, o3, (o4 < 254 ? o4 + 1 : 2));
        float ky = py + 84, step_y = 56;
        kv_row(px, ky, pw, "SSID", local_ap_ssid(), draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "Enter Password", local_ap_pass(), draw::ACCENT2); ky += step_y;
        kv_row(px, ky, pw, "IPv4 Address Settings", "Manual", draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "IP Address (IPv4)", s2_ip, draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "Subnet Mask", "255.255.255.000", draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "Gateway (IPv4)", gw_ip, draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "DNS Settings", "Manual", draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "Primary DNS (IPv4)", gw_ip, draw::TEXT); ky += step_y;
        kv_row(px, ky, pw, "Secondary DNS (IPv4)", gw_ip, draw::TEXT);

        draw::text_clip(px, py0 + ph - 48, 24,
                        ap_port_timeout ? draw::ACCENT2 : (ap_ready_client ? draw::ACCENT : draw::TEXT),
                        ap_port_timeout ? "Port 9026 isn't answering - check Civ 7 is open and the loader was injected."
                        : ap_ready_client ? "Switch 2 connected - waiting for Civ 7 RemoteJSLoader on port 9026..."
                                          : "Once Switch 2 connects and Civ 7 is open, Speed7 will advance automatically.",
                        pw, true);
    } else {
        float hx = lx + 40, hy = py0 + 50, hw = lw - 80;
        draw::text_clip(hx, hy, 44, draw::TEXT, "Find the console", hw, true);
        draw::text_clip(hx, hy + 56, 29, draw::MUTED,
                        "Prerequisite: inject RemoteJSLoader via LDN and keep Civ 7 open.", hw);
        float ry = hy + 124;
        draw::text_clip(hx, ry, 30, draw::TEXT, "1  Find Console", hw, true);
        draw::text_clip(hx + 40, ry + 38, 25, draw::MUTED,
                        "Press A to start the Local AP then connect the Switch 2.", hw - 40);
        draw::text_clip(hx + 40, ry + 70, 25, draw::MUTED,
                        "Speed7 advances automatically once the Switch 2 answers on port 9026.", hw - 40);
        ry += 118;
        static const char *const rest[3][2] = {
            {"2  Pick Payload", "Choose a Civ 7 Payload on your SD-Card and press A to send it."},
            {"3  Sending the Payload", "Watch both Consoles for the Payload to finish."},
            {"4  Done", "Check that everything went well."},
        };
        for (int i = 0; i < 3; i++) {
            draw::text_clip(hx, ry, 30, draw::TEXT, rest[i][0], hw, true);
            draw::text_clip(hx + 40, ry + 38, 25, draw::MUTED, rest[i][1], hw - 40);
            ry += 86;
        }
    }

    // ---- right: detail for the focused loader, or what to do next ----
    draw::panel(rx, py0, rw, ph);
    float ax = rx + 28, aw = rw - 56;
    float bh1 = 102, bh2 = 66, g = 10;
    if (show_busy) {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "SCANNING", true);
        draw::spinner(rx + 60, py0 + 120, 34, draw::ACCENT);
        draw::text(rx + 120, py0 + 96, 34, draw::TEXT, "Looking for the console", true);
        draw::text_clip(rx + 120, py0 + 140, 24, draw::MUTED, "The screen stays responsive", rw - 150);
        draw::text_clip(ax, py0 + 220, 24, draw::MUTED, remote_js_status(), aw);
        Hint hints[] = {{ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 1);
    } else if (n > 0) {
        char cap[32];
        snprintf(cap, sizeof(cap), "CONSOLE %c", (char)('A' + g_js_finder_sel));
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, cap, true);
        draw::text(ax, py0 + 64, 36, draw::TEXT, "Civ 7 RemoteJSLoader", true);
        draw::text(ax, py0 + 108, 24, draw::MUTED, "Answered the scan - ready to use");
        float ky = py0 + 164;
        kv_row(ax, ky, aw, "Address", remote_js_loader_at(g_js_finder_sel), draw::TEXT); ky += 56;
        kv_row(ax, ky, aw, "Port", "9026", draw::TEXT); ky += 56;
        kv_row(ax, ky, aw, "Transport", ap_on ? "Local AP (TCP)" : "Wi-Fi (TCP)", draw::TEXT);
        float aby3 = py0 + ph - 24 - (bh1 + 2 * (bh2 + g));
        g_js_act_rects[0] = action(ax, aby3, aw, bh1, ACT_CROSS, "Use this console",
                                   "Payloads go to this address", true,
                                   g_js_focus == COL_ACTIONS && g_js_act == 0, false, false);
        g_js_act_rects[1] = action(ax, aby3 + bh1 + g, aw, bh2, ACT_SQUARE, "Rescan", nullptr,
                                   false, g_js_focus == COL_ACTIONS && g_js_act == 1, false, false);
        g_js_act_rects[2] = action(ax, aby3 + bh1 + g + bh2 + g, aw, bh2, ACT_TRIANGLE,
                                   "Enter IP manually", nullptr, false,
                                   g_js_focus == COL_ACTIONS && g_js_act == 2, false, false);
        Hint hints[] = {{ACT_UP, "Move"}, {ACT_CROSS, "Use console"},
                        {ACT_SQUARE, "Rescan"}, {ACT_TRIANGLE, "Enter IP"}, {ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 5);
    } else {
        float aby3 = py0 + ph - 24 - (bh1 + 2 * (bh2 + g));
        if (ap_on || ap_boot) {
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "CONNECTION STATUS", true);
            int cc = local_ap_client_count();
            char cbuf[96];
            char c0[24] = "";
            local_ap_client_ip_at(0, c0, sizeof(c0));
            if (cc <= 0) snprintf(cbuf, sizeof(cbuf), "Waiting...");
            else if (cc == 1) snprintf(cbuf, sizeof(cbuf), "1 (%s)", c0);
            else snprintf(cbuf, sizeof(cbuf), "%d (%s, ...)", cc, c0);
            kv_row(ax, py0 + 74, aw, "Clients", cbuf, cc > 0 ? draw::OK : draw::MUTED);
            char chk[96];
            snprintf(chk, sizeof(chk), "HTTP %u | DNS %u | Blocks %u",
                     (unsigned)local_ap_http_hits(), (unsigned)local_ap_dns_allowed(),
                     (unsigned)local_ap_dns_blocked());
            kv_row(ax, py0 + 136, aw, "Switch 2 Checks", chk,
                   local_ap_http_hits() > 0 ? draw::OK : draw::MUTED);
            char dhcp_s[48];
            if (local_ap_dhcp_active())
                snprintf(dhcp_s, sizeof(dhcp_s), "Active (%u lease%s)",
                         (unsigned)local_ap_dhcp_leases(), local_ap_dhcp_leases() == 1 ? "" : "s");
            else
                snprintf(dhcp_s, sizeof(dhcp_s), "Manual IP/DNS");
            kv_row(ax, py0 + 196, aw, "DHCP Server", dhcp_s,
                   local_ap_dhcp_active() ? draw::OK : draw::MUTED);
            draw::text_clip(ax, py0 + 258, 22, draw::MUTED, local_ap_status(), aw);
            draw::text_clip(ax, py0 + 290, 22, ap_port_timeout ? draw::ACCENT2 : draw::MUTED,
                            ap_port_timeout ? "Waiting >15s: verify Civ 7 is open & injected."
                                            : "Auto-detects port 9026 once connected.", aw);
        } else {
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "NEXT", true);
            draw::text(ax, py0 + 70, 26, draw::MUTED, "Start Local AP with no router,");
            draw::text(ax, py0 + 104, 26, draw::MUTED, "or scan your special Wi-Fi.");
            draw::text_clip(ax, py0 + 160, 22, draw::MUTED,
                            (strcmp(local_ap_status(), "Off") != 0) ? local_ap_status() : remote_js_status(), aw);
        }
        if (ap_on || ap_boot) {
            g_js_act_rects[0] = action(ax, aby3, aw, bh1, ACT_CROSS,
                                       "Scan Local AP", "Looks for port 9026 on connected Switch 2", true,
                                       g_js_act == 0, false, false);
            g_js_act_rects[1] = action(ax, aby3 + bh1 + g, aw, bh2, ACT_SQUARE,
                                       "Stop Local AP", nullptr, false, g_js_act == 1, true, false);
            g_js_act_rects[2] = action(ax, aby3 + bh1 + g + bh2 + g, aw, bh2, ACT_TRIANGLE,
                                       "Enter IP manually", nullptr, false, g_js_act == 2, false, false);
            Hint hints[] = {{ACT_UP, "Move"}, {ACT_CROSS, "Scan AP"},
                            {ACT_SQUARE, "Stop AP"}, {ACT_TRIANGLE, "Enter IP"}, {ACT_CIRCLE, "Back"}};
            draw_bottom(hints, 5);
        } else {
            g_js_act_rects[0] = action(ax, aby3, aw, bh1, ACT_CROSS,
                                       "Start Local AP", "Hosts an offline Switch 2 AP from Switch 1", true,
                                       g_js_act == 0, false, false);
            g_js_act_rects[1] = action(ax, aby3 + bh1 + g, aw, bh2, ACT_SQUARE,
                                       "Scan Wi-Fi", nullptr, false, g_js_act == 1, false, false);
            g_js_act_rects[2] = action(ax, aby3 + bh1 + g + bh2 + g, aw, bh2, ACT_TRIANGLE,
                                       "Enter IP manually", nullptr, false, g_js_act == 2, false, false);
            Hint hints[] = {{ACT_UP, "Move"}, {ACT_CROSS, "Start AP"},
                            {ACT_SQUARE, "Scan Wi-Fi"}, {ACT_TRIANGLE, "Enter IP"}};
            draw_bottom(hints, 4);
        }
    }
}

// ---- steps 2-4: pick a payload, send it, see it land --------------------
void draw_js(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    if (!remote_js_have_loader()) { draw_js_finder(s, u); return; }
    using namespace ldnui;

    uint64_t now = ticks_ms();
    if (now - g_js_refresh_at > 1000) { g_js_refresh_at = now; js_refresh_list(); }

    RjsPhase rp = remote_js_phase();
    bool busy = remote_js_busy();
    bool sending = busy && rp == RJS_SENDING;

    // The Done panel is shown once per send and steps aside as soon as the
    // user moves through the list again (handle_input sets the ack).
    static RjsPhase last_ph = RJS_IDLE;
    if (rp != last_ph) { if (rp == RJS_DONE) g_js_done_ack = false; last_ph = rp; }
    bool show_done = (rp == RJS_DONE && !busy && !g_js_done_ack);

    static const char *labels[4] = {"Find console", "Pick payload", "Send", "Done"};
    char st2[24] = {0}, st3[24] = {0};
    snprintf(st2, sizeof(st2), "%d file%s", g_js_count, g_js_count == 1 ? "" : "s");
    if (sending) snprintf(st3, sizeof(st3), "working");
    const char *subs[4] = {remote_js_loader_ip_str(), st2, st3, show_done ? "sent" : nullptr};
    int step = show_done ? 4 : sending ? 3 : 2;

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float sy = CONTENT_Y + draw_wifi_banner(s);
    float py0 = stepper_n(sx, sy, sw, 4, labels, subs, step) + 14;

    // ---- loader strip: who we are talking to, and how to change it ----
    char head[120];
    if (local_ap_active()) {
        if (rp == RJS_ERROR)
            snprintf(head, sizeof(head), "Local AP - Lost loader at %s", remote_js_loader_ip_str());
        else
            snprintf(head, sizeof(head), "Local AP (%s) -> Loader at %s", local_ap_ssid(), remote_js_loader_ip_str());
    } else {
        snprintf(head, sizeof(head), rp == RJS_ERROR ? "Lost the loader at %s" : "Loader at %s",
                 remote_js_loader_ip_str());
    }
    g_js_scan_rect = conn_strip(sx, py0, sw, 84,
                                rp == RJS_ERROR ? draw::ERR : draw::OK, busy,
                                head, remote_js_status(), ACT_SQUARE, "Change loader");
    py0 += 84 + 16;

    float ph_h = H - BOTTOM - py0 - 16;
    float lw = 1120, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;
    for (int i = 0; i < 64; i++) g_js_row_rects[i] = Rect{};
    for (int i = 0; i < 3; i++) g_js_act_rects[i] = Rect{};
    g_js_send_rect = Rect{};   // the empty-list panel has no Send button

    // ---- left: payloads on the SD card ----
    draw::panel(lx, py0, lw, ph_h);
    draw::text(lx + 28, py0 + 22, 22, draw::MUTED, "CIV 7 PAYLOADS ON SD CARD", true);
    char cnt[24];
    snprintf(cnt, sizeof(cnt), "%d file%s", g_js_count, g_js_count == 1 ? "" : "s");
    float cw2 = draw::text_size(24, cnt).x;
    draw::text(lx + lw - 28 - cw2, py0 + 22, 24, draw::MUTED, cnt);

    const float rtop = 82, rh = 104, rg = 12;
    int vis = (int)((ph_h - rtop - 16) / (rh + rg));
    if (vis < 1) vis = 1;
    if (g_js_selected < g_js_first) g_js_first = g_js_selected;
    if (g_js_selected >= g_js_first + vis) g_js_first = g_js_selected - vis + 1;
    if (g_js_first < 0) g_js_first = 0;
    for (int i = 0; i < vis; i++) {
        int idx = g_js_first + i;
        if (idx >= g_js_count) break;
        Rect r{lx + 16, py0 + rtop + i * (rh + rg), lw - 32, rh};
        g_js_row_rects[idx] = r;
        bool focus = (g_js_focus == COL_LIST) && idx == g_js_selected && !sending;
        js_row(r, g_js_names[idx], g_js_descs[idx], g_js_favs[idx], g_js_is_last[idx], focus, idx == g_js_selected);
    }
    if (g_js_first > 0) draw::text(lx + lw / 2 - 6, py0 + rtop - 24, 22, draw::MUTED, "^");
    if (g_js_first + vis < g_js_count) draw::text(lx + lw / 2 - 6, py0 + ph_h - 28, 22, draw::MUTED, "v");

    if (g_js_count == 0) {
        const char *a = "No Civ 7 payloads yet";
        ImVec2 ta = draw::text_size(38, a, true);
        draw::text(lx + (lw - ta.x) / 2, py0 + ph_h / 2 - 50, 38, draw::TEXT, a, true);
        const char *b = "Add a .js file or a CIV 7 Payload .Speed7 to the SD card.";
        ImVec2 tb = draw::text_size(26, b);
        draw::text(lx + (lw - tb.x) / 2, py0 + ph_h / 2 + 4, 26, draw::MUTED, b);
    }

    // ---- right: Done, the selected payload, or how to add one ----
    draw::panel(rx, py0, rw, ph_h);
    float dx = rx + 28, aw = rw - 56, bh = 120;
    float aby = py0 + ph_h - 28 - bh;
    if (show_done) {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "DONE", true);
        char l1[160];
        snprintf(l1, sizeof(l1), "%s", g_js_count > 0 ? g_js_names[g_js_selected] : "payload");
        float cy = done_block(dx, py0 + 70, aw, "Sent to the Switch 2", l1,
                              "The loader evaluated it on the console.",
                              "Watch Civilization VII for the result.");
        draw::text_clip(dx, cy + 12, 23, draw::MUTED, remote_js_status(), aw);
        const char *rlog = remote_js_log();
        if (rlog && rlog[0] && aby - (cy + 52) >= 96) {
            float lby = cy + 50;
            float lbh = aby - lby - 14;
            if (lbh > 190) lbh = 190;
            draw::rect(dx, lby, aw, lbh, draw::PANEL2, 12);
            draw::frame(dx, lby, aw, lbh, draw::LINE, 12, 1.0f);
            draw::text(dx + 16, lby + 10, 18, draw::ACCENT2, "LOADER OUTPUT", true);
            int lrows = (int)((lbh - 42) / 24);
            if (lrows < 1) lrows = 1;
            if (lrows > 6) lrows = 6;
            log_tail(dx + 16, lby + 36, aw - 32, rlog, lrows);
        }
        g_js_send_rect = action(dx, aby, aw, bh, ACT_CROSS, "Send it again",
                                "Runs the same payload once more", true,
                                g_js_focus == COL_ACTIONS, false, false);
        g_js_act_rects[0] = g_js_send_rect;
        Hint hints[] = {{ACT_UP, "Pick another"}, {ACT_CROSS, "Send again"},
                        {ACT_SQUARE, "Change loader"}, {ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 4);
    } else if (g_js_count > 0) {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "SELECTED", true);
        const char *name = g_js_names[g_js_selected];
        const char *desc = g_js_descs[g_js_selected];
        bool fav = g_js_favs[g_js_selected];
        bool combined = name_is_seed7(name);
        bool chain = remote_js_is_chain(name);
        bool persist = remote_js_is_persist(name);
        float dy = py0 + 64;
        struct Tag { const char *label; ImU32 fg, bg; } tags[4];
        int nt = 0;
        if (fav)     tags[nt++] = {"FAVORITE", draw::GOLD, IM_COL32(255, 209, 102, 38)};
        if (persist) tags[nt++] = {"PERSIST - Civ 7 save", IM_COL32(255, 150, 140, 255), IM_COL32(255, 107, 107, 38)};
        if (chain)   tags[nt++] = {"FS/kaiHEN - CivSwitchFS", IM_COL32(255, 198, 120, 255), IM_COL32(255, 150, 50, 38)};
        if (!persist && !chain) tags[nt++] = {combined ? "CIV 7 Payload + save template" : "CIV 7 Payload", IM_COL32(196, 166, 255, 255), IM_COL32(140, 90, 255, 38)};
        float px = dx;
        for (int i = 0; i < nt; i++) {
            ImVec2 tts = draw::text_size(20, tags[i].label, true);
            draw::rect(px, dy, tts.x + 24, 30, tags[i].bg, 7);
            draw::text(px + 12, dy + (30 - tts.y) / 2, 20, tags[i].fg, tags[i].label, true);
            px += tts.x + 24 + 8;
        }
        dy += 44;
        draw::text_clip(dx, dy, 34, draw::TEXT, name, aw, true);
        dy += 48;
        if (desc && desc[0]) {
            draw::text_clip(dx, dy, 24, draw::TEXT, desc, aw);
            dy += 34;
        }
        draw::text_clip(dx, dy, 23, draw::MUTED,
                        (persist && chain)
                            ? "Installs the save-resident CivSwitchFS + kaiHEN chain once; Civ 7 then runs kaiHEN on every launch."
                          : persist ? "Installs the save-resident chain once; afterwards Civ 7 runs kaiHEN on every launch."
                          : chain ? "Promotion + kaiHEN in one eval. Needs kaiHEN files on the Switch 2 SD; takes minutes."
                          : combined ? "Uploads a save template, then runs the installer."
                                     : "Evaluated by the loader on the Switch 2.", aw);

        // Persist is a one-time, irreversible save write: a first Send "arms"
        // it and this stays true (showing a loud banner) until a second Send
        // within 6s commits, or the window lapses.
        uint64_t now2 = ticks_ms();
        bool armed = persist && g_js_persist_armed && (now2 - g_js_persist_armed <= 6000);
        if (g_js_persist_armed && (!persist || now2 - g_js_persist_armed > 6000))
            g_js_persist_armed = 0;
        const char *sl = armed ? "Confirm: write save now"
                       : persist ? "Write persistence to save" : "Send to Switch 2";
        const char *sub = busy ? "Working..."
                        : armed ? "Press Send again to confirm the one-time write"
                        : persist ? "Writes the Civ 7 save - asks twice"
                                  : "Sends over Wi-Fi to the loader";
        g_js_send_rect = action(dx, aby, aw, bh, ACT_CROSS, sl, sub, true,
                                g_js_focus == COL_ACTIONS, false, busy);
        g_js_act_rects[0] = g_js_send_rect;

        // Banners above the button. An armed persist write wins -- it is the
        // one thing the user must not miss.
        float by = aby - 16 - 92;
        if (armed) {
            draw::rect(dx, by, aw, 92, IM_COL32(255, 107, 107, 32), 12);
            draw::frame(dx, by, aw, 92, draw::ERR, 12, 2.0f);
            draw::text(dx + 20, by + 14, 28, draw::ERR, "This writes the Civ 7 save", true);
            draw::text_clip(dx + 20, by + 52, 22, draw::TEXT,
                            "One-time and irreversible. Press Send again to confirm.", aw - 40);
        } else if (rp == RJS_DONE && !busy) {
            draw::rect(dx, by, aw, 92, IM_COL32(60, 207, 145, 26), 12);
            draw::frame(dx, by, aw, 92, IM_COL32(60, 207, 145, 120), 12, 1.4f);
            draw::text(dx + 20, by + 16, 30, draw::OK, "Last send landed", true);
            draw::text_clip(dx + 20, by + 54, 22, draw::MUTED, remote_js_status(), aw - 40);
        } else if (rp == RJS_ERROR && !busy) {
            const char *rlog = remote_js_log();
            if (rlog && rlog[0] && by - (dy + 40) >= 72) {
                log_tail(dx, by - 62, aw, rlog, 2);
            }
            draw::rect(dx, by, aw, 92, IM_COL32(255, 107, 107, 24), 12);
            draw::frame(dx, by, aw, 92, IM_COL32(255, 107, 107, 120), 12, 1.4f);
            draw::text(dx + 20, by + 16, 30, draw::ERR, "Last send failed", true);
            draw::text_clip(dx + 20, by + 54, 22, draw::MUTED, remote_js_status(), aw - 40);
        }
        Hint hints[] = {{ACT_CROSS, "Send"}, {ACT_R1, fav ? "Unfav" : "Fav"},
                        {ACT_SQUARE, "Loader"}, {ACT_TRIANGLE, "IP"},
                        {ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 5);
    } else {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "ADD PAYLOADS ON SD CARD", true);
        draw::text(dx, py0 + 70, 26, draw::MUTED, "Copy .js or .Speed7 files to:");
        draw::dl()->AddText(platform::font_mono, 24, ImVec2(dx, py0 + 114), draw::TEXT, "sdmc:/switch/Speed7/");        Hint hints[] = {{ACT_SQUARE, "Change loader"}, {ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 2);
    }

    // ---- SENDING overlay ----
    static uint64_t g_js_send_started = 0;
    if (sending) {
        if (g_js_send_started == 0) g_js_send_started = ticks_ms();
        scrim(150);
        float cw = 1100, ch = 460, cx = (W - cw) / 2, cy = (H - ch) / 2;
        draw::panel(cx, cy, cw, ch);
        char cap[96];
        snprintf(cap, sizeof(cap), "STEP 3 OF 4 - SENDING TO %s", remote_js_loader_ip_str());
        draw::text(cx + 48, cy + 44, 22, draw::ACCENT2, cap, true);
        // Elapsed clock, top-right -- reassurance that a multi-minute chain
        // is still working rather than hung.
        char el[32];
        unsigned long secs = (unsigned long)((ticks_ms() - g_js_send_started) / 1000);
        snprintf(el, sizeof(el), "%lu:%02lu", secs / 60, secs % 60);
        ImVec2 et = draw::text_size(30, el, true);
        draw::text(cx + cw - 48 - et.x, cy + 44, 30, draw::MUTED, el, true);
        draw::text_clip(cx + 48, cy + 80, 42, draw::TEXT,
                        g_js_count > 0 ? g_js_names[g_js_selected] : "payload",
                        cw - 96 - et.x - 24, true);
        draw::spinner(cx + 72, cy + 200, 34, draw::ACCENT);
        draw::text_clip(cx + 130, cy + 176, 30, draw::TEXT, remote_js_status(), cw - 200, true);
        draw::text(cx + 130, cy + 218, 24, draw::MUTED,
                   "Keep Civ 7 open - a kaiHEN chain can take a few minutes.");
        log_tail(cx + 48, cy + 272, cw - 96, remote_js_log(), 5);
        Hint hints[] = {{ACT_NONE, ""}};
        draw_bottom(hints, 0);
    } else {
        g_js_send_started = 0;  // reset the elapsed clock for the next send
    }
}

// ========================== ARTEMIS LOADER TAB (pushes to the Seedsow server; backend = seedsow_*) ==
//  Same four-step wizard as the LDN tab: find the console, connect to it, pick
//  a payload and push it, then see it land. Everything here maps to real
//  seedsow_* state.
static int g_seed_sel = 0;             // focused row in the discovered-server list
static char g_seed_ip[64] = "";
static Rect g_seed_rects[16];
static bool g_seed_connected = false;
static int g_seed_list_sel = 0;        // focused payload row
static int g_seed_first = 0;           // first payload row drawn (scrolling)
static Seed7Entry g_seed_ents[16];
static int g_seed_payload_count = 0;
static uint64_t g_seed_payload_at = 0;
static int g_seed_focus = COL_LIST;    // list vs the action column
static int g_seed_act = 0;
static Rect g_seed_act_rects[3];
static Rect g_seed_rescan_rect;        // "Rescan" chip in the finder header
static Rect g_seed_change_rect;        // "Change loader" chip in the strip
static uint64_t g_seed_scan_at = 0;    // when the last scan finished
static uint64_t g_seed_send_at = 0;    // when the current push started
static bool g_seed_done_ack = false;   // user has moved on from the Done panel
static char g_seed_pushed[128] = {0};  // last file pushed, for the Done panel

// Artemis Payload .Speed7 files on the SD card, refreshed once a second.
static void seed_refresh_payloads(void) {
    if (g_seed_payload_at && ticks_ms() - g_seed_payload_at <= 1000) return;
    g_seed_payload_at = ticks_ms();
    Seed7Entry list[64];
    int n = seed7_list(list, 64);
    int k = 0;
    for (int i = 0; i < n && k < 16; i++)
        if (list[i].types & SEED7_TYPE_ARTEMIS) g_seed_ents[k++] = list[i];
    g_seed_payload_count = k;
    if (g_seed_list_sel >= k) g_seed_list_sel = k > 0 ? k - 1 : 0;
    if (g_seed_list_sel < 0) g_seed_list_sel = 0;
}

static void seed_use_ip(const char *ip) {
    if (!ip || !ip[0]) return;
    snprintf(g_seed_ip, sizeof(g_seed_ip), "%s", ip);
    g_seed_connected = true;
    g_seed_focus = COL_LIST;
    g_seed_act = 0;
    g_seed_done_ack = false;
    set_toast("Connected to %s", g_seed_ip);
}

// Manual address. seedsow_probe() is a short blocking GET /status, so a typo
// says so here instead of failing halfway through a push.
static void seed_ask_ip(void) {
    char o[64];
    if (!ask_text("Seedsow console IP", "The Artemis launcher prints <ip>:8080", g_seed_ip, o, sizeof(o)))
        return;
    if (seedsow_probe(o)) seed_use_ip(o);
    else {
        snprintf(g_seed_ip, sizeof(g_seed_ip), "%s", o);
        set_toast("No Artemis server at %s:8080", o);
    }
}

static void seed_change_loader(void) {
    g_seed_connected = false;
    g_seed_focus = COL_LIST;
    g_seed_act = 0;
    g_seed_done_ack = false;
    seedsow_scan_start();
}

static void seed_push_selected(void) {
    if (seedsow_busy()) return;
    if (g_seed_payload_count <= 0 || g_seed_list_sel < 0 || g_seed_list_sel >= g_seed_payload_count) return;
    const char *name = g_seed_ents[g_seed_list_sel].name;
    if (launch_popup_gate(PL_ARTEMIS, name)) return;
    snprintf(g_seed_pushed, sizeof(g_seed_pushed), "%s", name);
    g_seed_send_at = ticks_ms();
    g_seed_done_ack = false;
    seedsow_upload_file_start(g_seed_pushed, g_seed_ip);
}

// Runs finder action `i`. The set depends on whether a scan turned anything
// up, so index 0 is always "the main thing to do here".
static void seed_finder_act(int i, int n) {
    if (n > 0) {
        if (i == 0) seed_use_ip(seedsow_scan_at(g_seed_sel));
        else if (i == 1) seedsow_scan_start();
        else seed_ask_ip();
        return;
    }
    if (i == 0) seedsow_scan_start();
    else seed_ask_ip();
}

void draw_artemis_loader(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)u;
    using namespace ldnui;
    seed_refresh_payloads();

    SeedPhase sp = seedsow_phase();
    bool busy = seedsow_busy();
    bool scanning = seedsow_scan_busy();
    int n = seedsow_scan_count();
    // Remember when the last scan finished, for the "N s ago" label.
    static bool was_scanning = false;
    if (was_scanning && !scanning) g_seed_scan_at = ticks_ms();
    was_scanning = scanning;

    if (!g_seed_connected && n <= 0) g_seed_focus = COL_ACTIONS;  // no list yet
    if (g_seed_sel >= n) g_seed_sel = n > 0 ? n - 1 : 0;
    if (g_seed_sel < 0) g_seed_sel = 0;
    int nact = g_seed_connected ? 1 : (n > 0 ? 3 : 2);
    if (g_seed_act >= nact) g_seed_act = nact - 1;
    if (g_seed_act < 0) g_seed_act = 0;

    bool show_done = g_seed_connected && sp == SEED_DONE && !busy && !g_seed_done_ack;
    int step = !g_seed_connected ? (n > 0 && !scanning ? 2 : 1) : show_done ? 4 : 3;

    static const char *labels[4] = {"Find console", "Connect", "Push payload", "Done"};
    char st1[24] = {0}, st3[24] = {0};
    if (scanning) snprintf(st1, sizeof(st1), "scanning");
    else if (n > 0) snprintf(st1, sizeof(st1), "%d found", n);
    if (busy) snprintf(st3, sizeof(st3), "%d / %d", seedsow_index(), seedsow_op_count());
    const char *subs[4] = {st1, g_seed_connected ? g_seed_ip : nullptr, st3,
                           show_done ? "pushed" : nullptr};

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float sy = CONTENT_Y + draw_wifi_banner(s);
    float py0 = stepper_n(sx, sy, sw, 4, labels, subs, step) + 14;

    for (int i = 0; i < 16; i++) g_seed_rects[i] = Rect{};
    for (int i = 0; i < 3; i++) g_seed_act_rects[i] = Rect{};
    g_seed_rescan_rect = g_seed_change_rect = Rect{};

    // ---- connected: a slim strip names the console we are talking to ----
    if (g_seed_connected) {
        char head[140];
        snprintf(head, sizeof(head), sp == SEED_ERROR ? "Artemis loader at %s:8080 - last push failed"
                                                      : "Artemis loader at %s:8080", g_seed_ip);
        g_seed_change_rect = conn_strip(sx, py0, sw, 84,
                                        sp == SEED_ERROR ? draw::ERR : draw::OK, busy,
                                        head, seedsow_status(), ACT_SQUARE, "Change loader");
        py0 += 84 + 16;
    }
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1120, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;
    float ax = rx + 28, aw = rw - 56, g = 12;

    // ====================== STAGE 1/2: find + connect ======================
    if (!g_seed_connected) {
        draw::panel(lx, py0, lw, ph);
        draw::text(lx + 28, py0 + 22, 24, draw::MUTED, "ARTEMIS SERVERS ON YOUR WI-FI", true);
        if (scanning) {
            draw::spinner(lx + lw - 40, py0 + 36, 13, draw::ACCENT);
            skeleton_rows(lx + 16, py0 + 82, lw - 32, 3);
            const char *l = "Knocking on port 8080 across your subnet...";
            ImVec2 lt = draw::text_size(27, l);
            draw::text(lx + (lw - lt.x) / 2, py0 + ph - 70, 27, draw::MUTED, l);
        } else if (n > 0) {
            char hdr[48];
            uint64_t ago = g_seed_scan_at ? (ticks_ms() - g_seed_scan_at) / 1000 : 0;
            snprintf(hdr, sizeof(hdr), "%d found - %llus ago", n, (unsigned long long)ago);
            float hw = draw::text_size(24, hdr).x;
            draw::text(lx + lw - 28 - hw, py0 + 24, 24, draw::MUTED, hdr);

            const float rtop = 82, rh = 104, rg = 12;
            int shown = 0;
            for (int i = 0; i < n && i < 16; i++) {
                float ry = py0 + rtop + shown * (rh + rg);
                if (ry + rh > py0 + ph - 60) break;
                Rect r{lx + 16, ry, lw - 32, rh};
                g_seed_rects[i] = r;
                bool focus = (g_seed_focus == COL_LIST) && i == g_seed_sel;
                net_row(r, (char)('A' + i), seedsow_scan_at(i), "port 8080 - Seedsow Artemis server",
                        "Answering", IM_COL32(126, 230, 184, 255), IM_COL32(60, 207, 145, 36),
                        focus, i == g_seed_sel);
                shown++;
            }
            draw::text(lx + 28, py0 + ph - 40, 23, draw::MUTED,
                       "Press A on a console to connect. Nothing is sent yet.");
        } else {
            static const char *const steps[4][2] = {
                {"1  Open Seedsow Lullaby on the Switch 2", "Its save must already carry Alula's Artemis Launcher"},
                {"2  Launch the Artemis Launcher slot", "Pick it from the Lua Editor's slot list"},
                {"3  Press Y on the launcher", "That starts its HTTP server on port 8080"},
                {"4  Press A to scan", "Or press + to type the console's address by hand"},
            };
            howto(lx + 40, py0 + 50, lw - 80, "Find the console",
                  "Speed7 looks for a Switch 2 answering on port 8080.", steps, 4);
        }

        // ---- right: the focused console, or what to do next ----
        draw::panel(rx, py0, rw, ph);
        float bh1 = 112, bh2 = 76;
        float aby = py0 + ph - 28 - (bh1 + g + bh2 + g + bh2);
        if (scanning) {
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "SCANNING", true);
            draw::spinner(rx + 60, py0 + 120, 34, draw::ACCENT);
            draw::text(rx + 120, py0 + 96, 34, draw::TEXT, "Looking for the console", true);
            draw::text_clip(rx + 120, py0 + 140, 24, draw::MUTED, "The screen stays responsive", rw - 150);
            Hint hints[] = {{ACT_CIRCLE, "SpeedUI"}};
            draw_bottom(hints, 1);
        } else if (n > 0) {
            char cap[32];
            snprintf(cap, sizeof(cap), "CONSOLE %c", (char)('A' + g_seed_sel));
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, cap, true);
            draw::text(ax, py0 + 64, 36, draw::TEXT, "Seedsow Artemis server", true);
            draw::text(ax, py0 + 108, 24, draw::MUTED, "Answered the scan - ready to connect");
            float ky = py0 + 164;
            kv_row(ax, ky, aw, "Address", seedsow_scan_at(g_seed_sel), draw::TEXT); ky += 56;
            kv_row(ax, ky, aw, "Port", "8080", draw::TEXT); ky += 56;
            kv_row(ax, ky, aw, "Transport", "Wi-Fi (HTTP)", draw::TEXT);
            g_seed_act_rects[0] = action(ax, aby, aw, bh1, ACT_CROSS, "Connect to this console",
                                         "Opens the payload list - nothing is sent yet", true,
                                         g_seed_focus == COL_ACTIONS && g_seed_act == 0, false, false);
            g_seed_act_rects[1] = action(ax, aby + bh1 + g, aw, bh2, ACT_CROSS, "Scan again", nullptr,
                                         false, g_seed_focus == COL_ACTIONS && g_seed_act == 1, false, false);
            g_seed_act_rects[2] = action(ax, aby + bh1 + g + bh2 + g, aw, bh2, ACT_TRIANGLE,
                                         "Enter IP manually", nullptr, false,
                                         g_seed_focus == COL_ACTIONS && g_seed_act == 2, false, false);
            Hint hints[] = {{ACT_UP, "Move"}, {ACT_CROSS, "Connect"},
                            {ACT_TRIANGLE, "Enter IP"}};
            draw_bottom(hints, 3);
        } else {
            draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "NEXT", true);
            draw::text(ax, py0 + 70, 28, draw::MUTED, "A scan takes a few seconds and");
            draw::text(ax, py0 + 108, 28, draw::MUTED, "checks every address on your subnet.");
            draw::text(ax, py0 + 164, 25, draw::MUTED, "Nothing answering? Press Y on the");
            draw::text(ax, py0 + 196, 25, draw::MUTED, "Artemis Launcher to start its server.");
            draw::text_clip(ax, py0 + 250, 23, draw::MUTED, seedsow_status(), aw);
            // Only two actions here: there is no console to connect to yet.
            g_seed_act_rects[0] = action(ax, aby + bh2 + g, aw, bh1, ACT_CROSS, "Scan Wi-Fi",
                                         "Looks for port 8080 on your subnet", true,
                                         g_seed_act == 0, false, false);
            g_seed_act_rects[1] = action(ax, aby + bh2 + g + bh1 + g, aw, bh2, ACT_TRIANGLE,
                                         "Enter IP manually", nullptr, false, g_seed_act == 1, false, false);
            Hint hints[] = {{ACT_UP, "Move"}, {ACT_CROSS, "Scan Wi-Fi"},
                            {ACT_TRIANGLE, "Enter IP"}};
            draw_bottom(hints, 3);
        }
        return;
    }

    // ====================== STAGE 3/4: pick + push ======================
    draw::panel(lx, py0, lw, ph);
    draw::text(lx + 28, py0 + 22, 22, draw::MUTED, "ARTEMIS PAYLOADS ON SD CARD", true);
    char cnt[24];
    snprintf(cnt, sizeof(cnt), "%d file%s", g_seed_payload_count, g_seed_payload_count == 1 ? "" : "s");
    float cw2 = draw::text_size(24, cnt).x;
    draw::text(lx + lw - 28 - cw2, py0 + 22, 24, draw::MUTED, cnt);

    const float rtop = 82, rh = 104, rg = 12;
    int vis = (int)((ph - rtop - 16) / (rh + rg));
    if (vis < 1) vis = 1;
    if (g_seed_list_sel < g_seed_first) g_seed_first = g_seed_list_sel;
    if (g_seed_list_sel >= g_seed_first + vis) g_seed_first = g_seed_list_sel - vis + 1;
    if (g_seed_first < 0) g_seed_first = 0;
    for (int i = 0; i < vis; i++) {
        int idx = g_seed_first + i;
        if (idx >= g_seed_payload_count) break;
        Rect r{lx + 16, py0 + rtop + i * (rh + rg), lw - 32, rh};
        g_seed_rects[idx] = r;
        bool focus = (g_seed_focus == COL_LIST) && idx == g_seed_list_sel && !busy;
        file_row(r, g_seed_ents[idx], focus, idx == g_seed_list_sel);
    }
    if (g_seed_first > 0) draw::text(lx + lw / 2 - 6, py0 + rtop - 24, 22, draw::MUTED, "^");
    if (g_seed_first + vis < g_seed_payload_count)
        draw::text(lx + lw / 2 - 6, py0 + ph - 28, 22, draw::MUTED, "v");
    if (g_seed_payload_count == 0) {
        const char *a = "No Artemis payloads yet";
        const char *b = "Copy an Artemis Payload .Speed7 to sdmc:/switch/Speed7/, then come back.";
        ImVec2 ta = draw::text_size(34, a, true), tb = draw::text_size(26, b);
        draw::text(lx + (lw - ta.x) / 2, py0 + ph / 2 - 40, 34, draw::TEXT, a, true);
        draw::text(lx + (lw - tb.x) / 2, py0 + ph / 2 + 10, 26, draw::MUTED, b);
    }

    // ---- right: Done, or the selected payload + the push button ----
    draw::panel(rx, py0, rw, ph);
    float bh = 120;
    float aby = py0 + ph - 28 - bh;
    if (show_done) {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "DONE", true);
        // seedsow_op_count() falls back to the built-in chain once the worker
        // has freed the parsed payload, so report the index it actually
        // reached instead of a total that no longer belongs to this push.
        char l1[96];
        snprintf(l1, sizeof(l1), "%d requests - %llu bytes", seedsow_index(),
                 (unsigned long long)seedsow_bytes());
        done_block(ax, py0 + 70, aw, "Pushed to the console", l1,
                   "Close Seedsow and reopen it to run the payload.",
                   "Press A at the launcher once it is back up.");
        draw::text_clip(ax, py0 + 246, 23, draw::MUTED,
                        g_seed_pushed[0] ? g_seed_pushed : seedsow_status(), aw);
        g_seed_act_rects[0] = action(ax, aby, aw, bh, ACT_CROSS, "Push it again",
                                     "Replays the same payload", true,
                                     g_seed_focus == COL_ACTIONS, false, false);
        Hint hints[] = {{ACT_UP, "Pick another"}, {ACT_CROSS, "Push again"},
                        {ACT_SQUARE, "Change loader"}, {ACT_CIRCLE, "SpeedUI"}};
        draw_bottom(hints, 4);
    } else {
        draw::text(rx + 28, py0 + 22, 22, draw::MUTED, "SELECTED", true);
        bool can = g_seed_payload_count > 0;
        if (can) {
            const Seed7Entry &e = g_seed_ents[g_seed_list_sel];
            float dy = py0 + 60;
            draw_type_tags(ax, dy, e.types);
            dy += 44;
            draw::text_clip(ax, dy, 34, draw::TEXT, e.name, aw, true);
            dy += 46;
            char sz[32];
            format_size(e.size, sz, sizeof(sz));
            char facts[256];
            if (e.header) snprintf(facts, sizeof(facts), "%d lines - %s - \"%s\"", e.lines, sz, e.title);
            else snprintf(facts, sizeof(facts), "%d lines - %s", e.lines, sz);
            draw::text_clip(ax, dy, 24, draw::MUTED, facts, aw);
            dy += 36;
            draw::text_clip(ax, dy, 23, draw::MUTED,
                            "Replayed as HTTP requests against the launcher on port 8080.", aw);
        } else {
            draw::text(ax, py0 + 70, 26, draw::MUTED, "Add an Artemis Payload .Speed7");
            draw::text(ax, py0 + 106, 26, draw::MUTED, "to the SD card, then come back.");
        }
        g_seed_act_rects[0] = action(ax, aby, aw, bh, ACT_CROSS, "Push to the console",
                                     can ? "Writes the Seedsow save over Wi-Fi"
                                         : "Pick an Artemis Payload first",
                                     true, g_seed_focus == COL_ACTIONS, false, !can || busy);
        if (sp == SEED_ERROR && !busy) {
            float by = aby - 16 - 92;
            draw::rect(ax, by, aw, 92, IM_COL32(255, 107, 107, 24), 12);
            draw::frame(ax, by, aw, 92, IM_COL32(255, 107, 107, 120), 12, 1.4f);
            draw::text(ax + 20, by + 16, 30, draw::ERR, "Last push failed", true);
            draw::text_clip(ax + 20, by + 54, 22, draw::MUTED, seedsow_status(), aw - 40);
        }
        Hint hints[] = {{ACT_UP, "Choose payload"}, {ACT_CROSS, "Push"},
                        {ACT_SQUARE, "Change loader"}, {ACT_CIRCLE, "SpeedUI"}};
        draw_bottom(hints, 4);
    }

    // ---- PUSHING overlay ----
    if (busy) {
        scrim(150);
        float cw = 1200, ch = 500, cx = (W - cw) / 2, cy = (H - ch) / 2;
        draw::panel(cx, cy, cw, ch);
        draw::text(cx + 48, cy + 40, 22, draw::ACCENT2, "STEP 3 OF 4 - PUSHING TO THE CONSOLE", true);
        char el[32];
        uint64_t nowms = ticks_ms();
        unsigned long secs = (unsigned long)((g_seed_send_at && nowms > g_seed_send_at)
                                             ? (nowms - g_seed_send_at) / 1000 : 0);
        snprintf(el, sizeof(el), "%lu:%02lu", secs / 60, secs % 60);
        ImVec2 et = draw::text_size(30, el, true);
        draw::text(cx + cw - 48 - et.x, cy + 40, 30, draw::MUTED, el, true);
        draw::text_clip(cx + 48, cy + 76, 40, draw::TEXT,
                        g_seed_pushed[0] ? g_seed_pushed : "payload", cw - 96 - et.x - 24, true);

        int done_n = seedsow_index(), total_n = seedsow_op_count();
        float pct = total_n > 0 ? (float)done_n / (float)total_n : 0;
        if (pct > 1) pct = 1;
        char big[16];
        snprintf(big, sizeof(big), "%d%%", (int)(pct * 100));
        draw::text(cx + 48, cy + 142, 80, draw::TEXT, big, true);
        char line[64];
        snprintf(line, sizeof(line), "request %d of %d", done_n, total_n);
        draw::text(cx + 230, cy + 180, 30, draw::MUTED, line);
        char bs[64];
        snprintf(bs, sizeof(bs), "%llu / %llu bytes", (unsigned long long)seedsow_bytes(),
                 (unsigned long long)seedsow_total_bytes());
        ImVec2 bts = draw::text_size(24, bs);
        draw::text(cx + cw - 48 - bts.x, cy + 186, 24, draw::MUTED, bs);
        float bx = cx + 48, by = cy + 240, bw = cw - 96, bh2 = 24;
        draw::rect(bx, by, bw, bh2, draw::PANEL2, bh2 / 2);
        if (pct > 0) draw::rect(bx, by, bw * pct, bh2, draw::ACCENT, bh2 / 2);
        draw::text_clip(cx + 48, cy + 282, 24, draw::MUTED, seedsow_status(), cw - 96);
        draw::text(cx + 48, cy + 316, 23, draw::ACCENT2,
                   "Seedsow can hang for a minute or two. Leave both consoles alone.", true);
        log_tail(cx + 48, cy + 360, cw - 96, seedsow_log(), 5);
        Hint hints[] = {{ACT_NONE, ""}};
        draw_bottom(hints, 0);
    }
}

// ============================ PREFLIGHT + MODALS ===========================
static void modal_close_button(float cx, float cy) {
    g_modal_close = {cx - 22, cy - 22, 44, 44};
    draw::dl()->AddCircleFilled(ImVec2(cx, cy), 22, IM_COL32(40, 52, 74, 255), 24);
    draw::dl()->AddCircle(ImVec2(cx, cy), 22, draw::LINE, 24, 1.5f);
    ImVec2 xs = draw::text_size(26, "x", true);
    draw::text(cx - xs.x / 2, cy - xs.y / 2, 26, draw::TEXT, "x", true);
}

static float draw_wrapped(float x, float y, float size, ImU32 col, const char *text, float maxw, float lh, int max_lines) {
    const char *p = text;
    float cy = y;
    int lines = 0;
    while (*p && lines < max_lines) {
        while (*p == ' ') p++;
        if (!*p) break;
        char line[256]; line[0] = 0;
        const char *next = p;
        while (*next) {
            const char *ws = next;
            while (*next && *next != ' ') next++;
            size_t wl = (size_t)(next - ws);
            char cand[256];
            if (line[0]) snprintf(cand, sizeof(cand), "%s %.*s", line, (int)wl, ws);
            else snprintf(cand, sizeof(cand), "%.*s", (int)wl, ws);
            if (line[0] && draw::text_size(size, cand).x > maxw) { next = ws; break; }
            snprintf(line, sizeof(line), "%s", cand);
            if (*next == ' ') next++;
        }
        if (!line[0]) break;
        draw::text(x, cy, size, col, line);
        cy += lh;
        lines++;
        p = next;
    }
    return cy;
}

// Pre-flight popup "open guide" buttons; wired in handle_input's g_pre_modal
// branch so the popup can hand the user straight to the right help doc.
static Rect g_pre_guide_btn, g_pre_dns_btn;

static void modal_action_btn(const Rect &r, Action glyph, const char *label, bool primary) {
    draw::rect(r.x, r.y, r.w, r.h, primary ? IM_COL32(40, 86, 150, 255) : draw::PANEL2, 12);
    draw::frame(r.x, r.y, r.w, r.h, primary ? draw::ACCENT : draw::LINE, 12, 1.5f);
    draw::button(r.x + 16, r.y + (r.h - 40) / 2, 40, glyph);
    draw::text(r.x + 70, r.y + (r.h - 23) / 2, 23, draw::TEXT, label, true);
}

void draw_pre_modal(const Seed7AppSnapshot &s) {
    (void)s;
    ldnui::scrim(180);
    int kind = g_pre_modal;
    bool net = (kind == 2 || kind == 3);
    float cw = 1080, ch = kind == 1 ? 470 : 540;
    float cx = (W - cw) / 2, cy = (H - ch) / 2;
    draw::panel(cx, cy, cw, ch);
    const char *title = kind == 1 ? "LDN injection"
                      : kind == 2 ? "Civ 7 - Remote JS Loader" : "Seedsow - Artemis Loader";
    draw::text(cx + 40, cy + 26, 32, draw::TEXT, title, true);
    g_pre_guide_btn = {0, 0, 0, 0};
    g_pre_dns_btn = {0, 0, 0, 0};
    if (kind == 1) {
        draw_wrapped(cx + 40, cy + 90, 26, draw::TEXT,
            "Important: To use this feature, make sure to run this app in Applet mode or over Civilization 7 on your Switch 1.", cw - 80, 34, 3);
        draw_wrapped(cx + 40, cy + 200, 24, draw::MUTED, "LDN is local wireless; no router or 90DNS needed.", cw - 80, 30, 2);
        g_pre_guide_btn = {cx + 40, cy + ch - 104, cw - 80, 72};
        modal_action_btn(g_pre_guide_btn, ACT_SQUARE, "Open the Civ 7 LDN guide", true);
    } else {
        const char *l1 = kind == 2
            ? "To use this tool, make sure your Switch 2 is on the same network as your Switch 1, and that you opened Civilization 7 and started the RemoteJSLoader."
            : "To use this feature, make sure your Seedsow Lullaby savefile includes Artemis Loader, and that your Switch 2 is on the same network as your Switch 1.";
        draw_wrapped(cx + 40, cy + 84, 24, draw::TEXT, l1, cw - 80, 30, 5);
        draw_wrapped(cx + 40, cy + 240, 24, draw::GOLD,
            "Important: make sure your Switch 2 is on a network where 90DNS is configured, to avoid being 'nagged' by Nintendo's servers.", cw - 80, 30, 4);
        draw::text(cx + 40, cy + 372, 22, draw::MUTED, "Open a step-by-step guide:", true);
        float bw = (cw - 80 - 20) / 2, by = cy + 404, bh = 76;
        g_pre_guide_btn = {cx + 40, by, bw, bh};
        g_pre_dns_btn = {cx + 40 + bw + 20, by, bw, bh};
        modal_action_btn(g_pre_guide_btn, ACT_SQUARE,
                         kind == 2 ? "Civ 7 LDN guide" : "Seedsow install guide", false);
        modal_action_btn(g_pre_dns_btn, ACT_TRIANGLE, "90DNS setup guide", true);
    }
    modal_close_button(cx + cw - 44, cy + 44);
    if (net) {
        Hint hints[] = {{ACT_SQUARE, "Guide"}, {ACT_TRIANGLE, "90DNS"}, {ACT_CROSS, "Close"}, {ACT_CIRCLE, "Close"}};
        draw_bottom(hints, 4);
    } else {
        Hint hints[] = {{ACT_SQUARE, "Open guide"}, {ACT_CROSS, "Close"}, {ACT_CIRCLE, "Close"}};
        draw_bottom(hints, 3);
    }
}
void draw_usb_modal(const UsbCompositeStatus *u) {
    ldnui::scrim(200);
    float cw = 1120, ch = 640, cx = (W - cw) / 2, cy = (H - ch) / 2;
    draw::panel(cx, cy, cw, ch);
    draw::text(cx + 40, cy + 26, 32, draw::TEXT, "USB connection", true);
    draw_wrapped(cx + 40, cy + 90, 26, draw::TEXT, "Make sure the Switch 2 is connected to your Switch 1 properly.", cw - 80, 34, 2);
    draw_wrapped(cx + 40, cy + 160, 24, draw::MUTED,
        "Plug the cable into the bottom USB C port of your Switch 2, then plug it into your Switch 1 while both are powered on.", cw - 80, 30, 4);
    draw_wrapped(cx + 40, cy + 280, 24, draw::MUTED,
        "Make sure the cable is compatible; feel free to retry with different USB C 3.1 cables.", cw - 80, 30, 3);
    bool ready = usb_link_ready(u);
    char st[96];
    snprintf(st, sizeof(st), "Current status: %s", ready ? "Connected" : "Disconnected");
    draw::text(cx + 40, cy + 400, 28, ready ? draw::OK : draw::ERR, st, true);
    modal_close_button(cx + cw - 44, cy + 44);
    Hint hints[] = {{ACT_CROSS, "Close"}, {ACT_CIRCLE, "Close"}};
    draw_bottom(hints, 2);
}
void draw_airplane_modal(void) {
    ldnui::scrim(200);
    float cw = 1120, ch = 560, cx = (W - cw) / 2, cy = (H - ch) / 2;
    draw::panel(cx, cy, cw, ch);
    draw::frame(cx, cy, cw, ch, draw::ACCENT2, 16, 2.0f);
    draw::text(cx + 40, cy + 28, 34, draw::ACCENT2, "Airplane Mode is on", true);
    draw_wrapped(cx + 40, cy + 92, 26, draw::TEXT,
        "Wireless communication is currently disabled on this Switch 1.", cw - 80, 34, 2);
    draw_wrapped(cx + 40, cy + 162, 24, draw::MUTED,
        "Both Civ 7 LDN Chat Injection (LDNCI) and Local Access Point (Local AP) require Switch 1's Wi-Fi radio to be enabled.", cw - 80, 32, 3);
    draw_wrapped(cx + 40, cy + 266, 24, draw::TEXT,
        "Hold the HOME button to open Quick Settings, turn Airplane Mode off, and this notice will close automatically.", cw - 80, 32, 3);
    bool on = is_wireless_enabled();
    char st[96];
    snprintf(st, sizeof(st), "Wireless status: %s", on ? "Enabled" : "Disabled (Airplane Mode)");
    draw::text(cx + 40, cy + 390, 26, on ? draw::OK : draw::ERR, st, true);
    modal_close_button(cx + cw - 44, cy + 44);
    Hint hints[] = {{ACT_CROSS, "Continue anyway"}, {ACT_CIRCLE, "Close"}};
    draw_bottom(hints, 2);
}
static void draw_big_btn(const Rect &r, Action glyph, const char *label, bool primary, bool green = false) {
    ImU32 fill = primary ? (green ? draw::OK : draw::ACCENT) : draw::PANEL2;
    ImU32 border = primary ? fill : draw::LINE;
    ImU32 ink = primary ? draw::BG : draw::TEXT;
    draw::rect(r.x, r.y, r.w, r.h, fill, 16);
    draw::frame(r.x, r.y, r.w, r.h, border, 16, 2.0f);
    float bsz = 44.0f;
    ImVec2 ts = draw::text_size(30, label, true);
    float total = bsz + 14.0f + ts.x;
    float sx = r.x + (r.w - total) * 0.5f;
    if (sx < r.x + 20.0f) sx = r.x + 20.0f;
    draw::button(sx, r.y + (r.h - bsz) * 0.5f, bsz, glyph);
    draw::text_clip(sx + bsz + 14.0f, r.y + (r.h - ts.y) * 0.5f, 30, ink, label, r.x + r.w - (sx + bsz + 26.0f), true);
}

void draw_disclaimer_modal(void) {
    draw::rect(0, 0, W, H, draw::BG, 0);
    float cx = 44, cy = 28, cw = W - 88, ch = H - BOTTOM - 52;
    draw::panel(cx, cy, cw, ch);
    draw::frame(cx, cy, cw, ch, draw::ACCENT2, 20, 2.8f);

    draw::text(cx + 56, cy + 40, 52, draw::RED_HOT, "Speed7 Disclaimer!", true);
    draw::rect(cx + 56, cy + 114, cw - 112, 2, draw::LINE, 0);

    float py = cy + 138;
    const float gap = 24.0f;
    py = draw_wrapped(cx + 56, py, 36, draw::WHITE,
        "Speed7 sends local wireless data and JavaScript payloads to another console.",
        cw - 112, 48, 2) + gap;
    py = draw_wrapped(cx + 56, py, 36, draw::WHITE,
        "By continuing, you confirm that you understand and accept all risks.",
        cw - 112, 48, 2) + gap;
    py = draw_wrapped(cx + 56, py, 36, draw::WHITE,
        "Homebrew and exploit tools can cause crashes, save-data corruption, or console bans if connected to Nintendo servers.",
        cw - 112, 48, 3) + gap;
    py = draw_wrapped(cx + 56, py, 36, draw::WHITE,
        "Only run payloads you trust on hardware that you personally own.",
        cw - 112, 48, 2) + gap;
    draw_wrapped(cx + 56, py, 36, draw::WHITE,
        "Provided as-is with no warranty or liability. You can reset this notice anytime in Settings (-).",
        cw - 112, 48, 3);
    // Large checkbox row: "Don't show this again"
    float chky = cy + ch - 236;
    g_disc_chk_rect = {cx + 56, chky, 700, 74};
    draw::rect(g_disc_chk_rect.x, g_disc_chk_rect.y, g_disc_chk_rect.w, g_disc_chk_rect.h, draw::PANEL2, 14);
    draw::frame(g_disc_chk_rect.x, g_disc_chk_rect.y, g_disc_chk_rect.w, g_disc_chk_rect.h,
                g_disclaimer_dont_show ? draw::ACCENT : draw::LINE, 14, 2.0f);
    float bx = cx + 78, by = chky + 18, bs = 38;
    draw::rect(bx, by, bs, bs, g_disclaimer_dont_show ? draw::ACCENT : draw::BG, 8);
    draw::frame(bx, by, bs, bs, g_disclaimer_dont_show ? draw::ACCENT : draw::MUTED, 8, 2.2f);
    if (g_disclaimer_dont_show) {
        ImDrawList *dl = draw::dl();
        dl->AddLine(ImVec2(bx + 8, by + 20), ImVec2(bx + 16, by + 29), draw::BG, 4.2f);
        dl->AddLine(ImVec2(bx + 16, by + 29), ImVec2(bx + 30, by + 10), draw::BG, 4.2f);
    }
    draw::text(bx + bs + 20, chky + 19, 34, draw::WHITE, "Don't show this again (Y)", true);

    // Large action buttons
    float btny = cy + ch - 130, btnh = 88;
    float bw1 = 380, bw2 = 560;
    g_disc_btn_rects[0] = {cx + 56, btny, bw1, btnh};
    g_disc_btn_rects[1] = {cx + cw - 56 - bw2, btny, bw2, btnh};
    draw_big_btn(g_disc_btn_rects[0], ACT_CIRCLE, "Exit Speed7", false);
    draw_big_btn(g_disc_btn_rects[1], ACT_CROSS, "I Understand & Agree", true, true);

    Hint hints[] = {{ACT_CROSS, "Agree"}, {ACT_SQUARE, "Don't show again"}, {ACT_CIRCLE, "Exit"}};
    draw_bottom(hints, 3);
}

void draw_explain_modal(void) {
    ldnui::scrim(225);
    float cx = 56, cy = 36, cw = W - 112, ch = H - BOTTOM - 64;
    draw::panel(cx, cy, cw, ch);
    draw::frame(cx, cy, cw, ch, draw::ACCENT, 20, 2.4f);

    const char *exp_title = (g_tab == TAB_NX2_FW) ? "Switch 2 Firmware Updater - Guide"
                          : (g_tab == TAB_NX2_EXFAT) ? "Switch 2 exFAT Installer - Guide"
                                                     : "Speed7 Guide & Explanation";
    draw::text(cx + 48, cy + 32, 42, draw::TEXT, exp_title, true);

    // Two page tabs
    const char *ptabs[2] = {
        "This Step",
        (g_tab == TAB_NX2_FW || g_tab == TAB_NX2_EXFAT) ? "Setup & Safety" : "How Speed7 Works"
    };
    float tx = cx + 48, ty = cy + 96, tw = 340, th = 58;
    for (int i = 0; i < 2; i++) {
        Rect r{tx + i * (tw + 16), ty, tw, th};
        g_explain_tab_rects[i] = r;
        bool on = (g_explain_page == i);
        draw::rect(r.x, r.y, r.w, r.h, on ? draw::ACCENT : draw::PANEL2, 12);
        draw::frame(r.x, r.y, r.w, r.h, on ? draw::ACCENT : draw::LINE, 12, 1.8f);
        ImVec2 ts = draw::text_size(28, ptabs[i], true);
        draw::text(r.x + (r.w - ts.x) * 0.5f, r.y + (r.h - ts.y) * 0.5f, 28, on ? draw::BG : draw::TEXT, ptabs[i], true);
    }
    g_explain_close_rect = {cx + cw - 48 - 220, ty, 220, th};
    draw::rect(g_explain_close_rect.x, g_explain_close_rect.y, g_explain_close_rect.w, g_explain_close_rect.h, draw::PANEL2, 12);
    draw::frame(g_explain_close_rect.x, g_explain_close_rect.y, g_explain_close_rect.w, g_explain_close_rect.h, draw::LINE, 12, 1.5f);
    ImVec2 cs = draw::text_size(26, "Close (B)", true);
    draw::text(g_explain_close_rect.x + (g_explain_close_rect.w - cs.x) * 0.5f,
               g_explain_close_rect.y + (g_explain_close_rect.h - cs.y) * 0.5f, 26, draw::TEXT, "Close (B)", true);

    draw::rect(cx + 48, ty + th + 20, cw - 96, 2, draw::LINE, 0);
    float body_y = ty + th + 42, body_w = cw - 96;

    if (g_tab == TAB_NX2_FW) {
        int fw_stage = 1;
        if (g_nx2_fw_preview >= 0) {
            fw_stage = (g_nx2_fw_preview == 0) ? 1
                     : (g_nx2_fw_preview == 1 || g_nx2_fw_preview == 5) ? 2
                     : (g_nx2_fw_preview == 2 || g_nx2_fw_preview == 3) ? 3 : 4;
        } else {
            Nx2Status nxs; nx2_get_status(&nxs);
            if (nxs.mode == NX2_MODE_HOST_LDN && (nxs.running || nxs.done_ok || nxs.has_error)) {
                if (nxs.verifying || nxs.has_error) fw_stage = 2;
                else if (nxs.bytes_total > 0 || nxs.done_ok) fw_stage = 4;
                else fw_stage = 3;
            }
        }
        if (g_explain_page == 0) {
            if (fw_stage == 1) {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 1: Prepare & Pick Carrier Game", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Check the auto-detected Switch 1 requirements on the right (Applet Mode, prod.keys, and the NX2_23_0_1 firmware folder).",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 168, 28, draw::WHITE,
                    "2. Pick a Carrier Game that is installed on your Switch 2 (e.g. Civilization VII, MK8D, Odyssey, Minecraft, or press Y for a custom Title ID).",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 276, 28, draw::WHITE,
                    "3. Switch 1 does NOT need that game installed. When everything is green, press A to start.",
                    body_w, 38, 3);
            } else if (fw_stage == 2) {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 2: Verifying 23.0.1 Firmware", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Speed7 checks every .cnmt and .nca file in NX2_23_0_1/ against its expected SHA-256 hash so a corrupt dump can never be sent.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 168, 28, draw::WHITE,
                    "2. It extracts the HMAC signing key and LDN passphrase into RAM from your Switch 1 NAND using prod.keys.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 276, 28, draw::GOLD,
                    "Missing files or SHA-256 error? Check the path in the log, copy your files to Switch 1 SD, and press B to go back.",
                    body_w, 38, 3);
            } else if (fw_stage == 3) {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 3: LDN Lobby Live (NX2Updater)", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Switch 1 is now advertising an offline Local Version Matching lobby named NX2Updater.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 160, 28, draw::WHITE,
                    "2. On Switch 2 HOME Menu: highlight your carrier game -> press + -> Software Update -> Match Version with Local Users -> Join NX2Updater.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 272, 28, draw::WHITE,
                    "3. As soon as Switch 1 says Switch 2 joined, press A on Switch 1 to trigger the update, then confirm the popup on Switch 2.",
                    body_w, 38, 3);
            } else {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 4: Streaming 23.0.1 Update", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Switch 2 is downloading the signed 23.0.1 firmware directly from Switch 1 over local wireless (TCP 55556).",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 168, 28, draw::WHITE,
                    "2. Phase 1 stays at 0% for ~65-70 seconds while metadata is prepared, then Phase 2 takes ~4-6 minutes.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 276, 28, draw::WHITE,
                    "3. Keep both consoles close together and untouched until Switch 2 finishes flashing and reboots onto 23.0.1.",
                    body_w, 38, 3);
            }
        } else {
            draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Switch 2 & Switch 1 Setup + Safety", true);
            draw_wrapped(cx + 48, body_y + 56, 26, draw::WHITE,
                "- Stock Switch 2 (<23.0.1): No kaiHEN, no homebrew, no prod.keys, and no firmware files needed on Switch 2.",
                body_w, 35, 2);
            draw_wrapped(cx + 48, body_y + 134, 26, draw::WHITE,
                "- Air-Gap Switch 2 First: Open Internet Settings and delete ALL saved Wi-Fi networks, then turn Airplane Mode OFF.",
                body_w, 35, 2);
            draw_wrapped(cx + 48, body_y + 212, 26, draw::WHITE,
                "- Switch 1 Applet Mode: Launch Speed7 from ALBUM (not R + Game) with prod.keys (Lockpick_RCM_PRO on HOS 20+) and NX2_23_0_1/.",
                body_w, 35, 2);
            draw_wrapped(cx + 48, body_y + 294, 26, draw::GOLD,
                "- Error 2211-0525? Boot Switch 2 into Maintenance Mode (Vol+ & Vol- + Power) and power off without resetting to clear stuck tasks.",
                body_w, 35, 3);
        }
        Hint hints[] = {{ACT_LEFT, "Switch page"}, {ACT_CIRCLE, "Close"}};
        draw_bottom(hints, 2);
        return;
    }
    if (g_tab == TAB_NX2_EXFAT) {
        int ex_stage = 1;
        if (g_nx2_exfat_preview >= 0) {
            ex_stage = (g_nx2_exfat_preview == 0) ? 1
                     : (g_nx2_exfat_preview == 1) ? 2
                     : (g_nx2_exfat_preview == 2) ? 3 : 4;
        } else {
            Nx2Status nxs; nx2_get_status(&nxs);
            if (nxs.mode == NX2_MODE_HOST_AP_EXFAT && (nxs.running || nxs.done_ok || nxs.has_error)) {
                if (nxs.verifying || nxs.has_error) ex_stage = 2;
                else if (nxs.bytes_total > 0 || nxs.done_ok) ex_stage = 4;
                else ex_stage = 3;
            }
        }
        if (g_explain_page == 0) {
            if (ex_stage == 1) {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 1: Prepare Switch 1 exFAT Host", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Check the auto-detected Switch 1 requirements on the right: prod.keys plus EITHER the ~5 MB exfat/ folder OR your full NX2_23_0_1/ folder.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 172, 28, draw::WHITE,
                    "2. Your Switch 2 (already on 23.0.1 running kaiHEN) only needs nx2-exfat-installer.nro on its temporary FAT32 card.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 280, 28, draw::WHITE,
                    "3. Press A to verify the ~5 MB exFAT package and start Speed7's private Local AP.",
                    body_w, 38, 3);
            } else if (ex_stage == 2) {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 2: Fast ~5 MB exFAT Check", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Speed7 verifies only the SystemUpdate meta and BootImagePackageExFat (040000000000081b, ~5.04 MB) instead of hashing 800 MB.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 172, 28, draw::WHITE,
                    "2. It signs the delivery packet in RAM using your Switch 1 prod.keys so Switch 2's official updater trusts it.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 280, 28, draw::WHITE,
                    "3. This usually finishes in about 1 second and immediately brings up the Local AP.",
                    body_w, 38, 3);
            } else if (ex_stage == 3) {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 3: Local AP Live (Connect Switch 2)", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. On Switch 2 (23.0.1), connect to the Speed7 Wi-Fi network shown on screen (password: speed7ap, Auto IP & DNS).",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 172, 28, draw::WHITE,
                    "2. Launch nx2-exfat-installer.nro under kaiHEN on Switch 2 and press X (Install exFAT via LAN).",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 280, 28, draw::WHITE,
                    "3. Switch 2 discovers Switch 1 automatically over the Local AP and begins downloading.",
                    body_w, 38, 3);
            } else {
                draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 4: Stream & Apply exFAT", true);
                draw_wrapped(cx + 48, body_y + 60, 28, draw::WHITE,
                    "1. Switch 1 streams the ~5.04 MB signed exFAT driver directly to Switch 2 over TCP 55556 (takes only a few seconds).",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 172, 28, draw::WHITE,
                    "2. When Transfer OK! appears on Switch 2, press A on Switch 2 to flash BootImagePackageExFat via the official updater.",
                    body_w, 38, 3);
                draw_wrapped(cx + 48, body_y + 280, 28, draw::WHITE,
                    "3. Reboot Switch 2 and your exFAT microSD Express cards will now work offline.",
                    body_w, 38, 3);
            }
        } else {
            draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Switch 2 & Switch 1 Setup + Safety", true);
            draw_wrapped(cx + 48, body_y + 56, 26, draw::WHITE,
                "- Switch 2 (23.0.1 kaiHEN): Boot from a temporary FAT32 card with only sdmc:/switch/nx2-exfat-installer.nro (no keys or firmware).",
                body_w, 35, 2);
            draw_wrapped(cx + 48, body_y + 138, 26, draw::WHITE,
                "- Switch 1 Host Files: prod.keys (Lockpick_RCM_PRO on HOS 20+) + EITHER sdmc:/switch/Speed7/exfat/ (~5 MB) OR NX2_23_0_1/.",
                body_w, 35, 2);
            draw_wrapped(cx + 48, body_y + 220, 26, draw::WHITE,
                "- Nintendo Blocked Automatically: Speed7's Local AP has no internet uplink and blocks Nintendo domains while passing connection checks.",
                body_w, 35, 2);
            draw_wrapped(cx + 48, body_y + 302, 26, draw::WHITE,
                "- Official Updater Path: BootImagePackageExFat (040000000000081b) is Nintendo-signed and installed cleanly through ns:su.",
                body_w, 35, 2);
        }
        Hint hints[] = {{ACT_LEFT, "Switch page"}, {ACT_CIRCLE, "Close"}};
        draw_bottom(hints, 2);
        return;
    }
    WizardStep exp_step = g_wiz_step;
    if (g_wiz_preview_idx >= 0) {
        exp_step = (g_wiz_preview_idx < 4) ? WIZ_CONNECT
                 : (g_wiz_preview_idx < 12) ? WIZ_INJECT
                 : (g_wiz_preview_idx < 16) ? WIZ_RECONNECT : WIZ_SEND;
    }

    if (g_explain_page == 0) {
        if (exp_step == WIZ_CONNECT) {
            draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 1: Connect Switch 2 to Switch 1 Hotspot", true);
            draw_wrapped(cx + 48, body_y + 56, 28, draw::TEXT,
                "1. Switch 1 creates its own private Wi-Fi network (Hotspot) that automatically blocks Nintendo servers while answering the console connection check.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 158, 28, draw::TEXT,
                "2. On Switch 2, open System Settings -> Internet -> Internet Settings, pick the Speed7 Wi-Fi name, enter the password, and leave IP & DNS on Automatic.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 260, 28, draw::TEXT,
                "3. Connecting BEFORE opening Civilization VII avoids long internet timeouts during game boot (saving ~2 minutes).",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 362, 28, draw::TEXT,
                "4. Launch Civ 7 -> Multiplayer -> Local Wireless -> Create Game. As soon as the lobby opens, press A on Switch 1 to start Step 2.",
                body_w, 38, 3);
        } else if (exp_step == WIZ_INJECT) {
            draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 2: Local Wireless (LDN) Injection", true);
            draw_wrapped(cx + 48, body_y + 56, 28, draw::TEXT,
                "1. Switch 1 pauses its Wi-Fi Hotspot and switches its radio to Local Wireless (LDN) so it can join your Switch 2's Civ 7 lobby.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 158, 28, draw::TEXT,
                "2. Speed7 automatically scans for your lobby, joins it, and sends the chat lines that start RemoteJSLoader inside Civ 7.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 260, 28, draw::TEXT,
                "3. Keep Switch 2 sitting inside the Civ 7 Local Wireless lobby until the progress bar finishes.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 362, 28, draw::MUTED,
                "Tip: If no lobby appears, make sure Civ 7 is hosting a Local Wireless game and Speed7 was opened in Applet Mode (Album).",
                body_w, 38, 3);
        } else if (exp_step == WIZ_RECONNECT) {
            draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 3: Reconnect & Find RemoteJSLoader", true);
            draw_wrapped(cx + 48, body_y + 56, 28, draw::TEXT,
                "1. Speed7 turns off Local Wireless and restarts the exact same Speed7 Hotspot.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 148, 28, draw::TEXT,
                "2. Because Switch 2 already saved the Speed7 Wi-Fi in Step 1, it reconnects automatically and grabs a fresh IP.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 240, 28, draw::TEXT,
                "3. Speed7 probes Switch 2 directly on TCP port 9026 every half second and jumps straight to your payloads the instant it replies.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 342, 28, draw::MUTED,
                "Stuck waiting? Exit the Civ 7 lobby back to the main menu, or press HOME -> Settings -> Internet on Switch 2 to nudge Wi-Fi reconnect.",
                body_w, 38, 3);
        } else {
            draw::text(cx + 48, body_y, 34, draw::ACCENT2, "Step 4: Pick & Send JavaScript Payloads", true);
            draw_wrapped(cx + 48, body_y + 56, 28, draw::TEXT,
                "1. Choose any .js or .Speed7 payload from sdmc:/switch/Speed7/ (favorites and your last-used file stay pinned at the top).",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 158, 28, draw::TEXT,
                "2. Press A to send the payload over port 9026 directly to Switch 2.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 248, 28, draw::TEXT,
                "3. Press Y to favorite/unfavorite a payload so it stays at the very top for future runs.",
                body_w, 38, 3);
            draw_wrapped(cx + 48, body_y + 338, 28, draw::MUTED,
                "Tip: After a payload finishes, you can press A to send another right away without reconnecting.",
                body_w, 38, 3);
        }
    } else {
        draw::text(cx + 48, body_y, 34, draw::ACCENT2, "How Speed7 Works", true);
        float hy = body_y + 56;
        const float hgap = 26.0f;
        hy = draw_wrapped(cx + 48, hy, 27, draw::TEXT,
            "Why Hotspot First? Starting the Hotspot before launching Civ 7 prevents the game from stalling on external internet checks and avoids switching Wi-Fi networks mid-run.",
            body_w, 36, 3) + hgap;
        hy = draw_wrapped(cx + 48, hy, 27, draw::TEXT,
            "Why Does the Hotspot Pause in Step 2? Switch 1 has one Wi-Fi radio: Local Wireless (LDN) and Local Hotspot cannot run at the exact same time, so Speed7 automatically hands the radio back and forth.",
            body_w, 36, 3) + hgap;
        hy = draw_wrapped(cx + 48, hy, 27, draw::TEXT,
            "Built-in DNS Protection: While connected to Speed7's Hotspot, Nintendo telemetry/update domains are blocked automatically while connection-test checks pass locally.",
            body_w, 36, 3) + hgap;
        draw_wrapped(cx + 48, hy, 27, draw::TEXT,
            "Controls & Other Tools: Press L or R to preview all stages of every SpeedUI step (read-only). Press ZL or ZR to open Additional Tools and cycle through them.",
            body_w, 36, 4);
    }
    Hint hints[] = {{ACT_LEFT, "Switch page"}, {ACT_CIRCLE, "Close"}};
    draw_bottom(hints, 2);
}

void draw_tools_intro_modal(void) {
    ldnui::scrim(225);
    float cx = 48, cy = 28, cw = W - 96, ch = H - BOTTOM - 52;
    draw::panel(cx, cy, cw, ch);
    draw::frame(cx, cy, cw, ch, draw::ACCENT, 20, 2.4f);

    draw::text(cx + 48, cy + 30, 46, draw::ACCENT2, "Additional Tools", true);
    draw::text(cx + 48, cy + 84, 25, draw::MUTED,
               "Select or tap a tool to open it, or press ZL / ZR to cycle tools.");
    draw::rect(cx + 48, cy + 124, cw - 96, 2, draw::LINE, 0);

    struct ToolInfo { const char *name; const char *badge; const char *desc; ImU32 accent; };
    static const ToolInfo tools[7] = {
        {"Civ 7 - LDN Chat Injection", "Local Wireless",
         "Manually scan for a Civ 7 lobby, join it, and inject RemoteJSLoader into chat.",
         IM_COL32(217, 182, 94, 255)},
        {"Civ 7 - RemoteJSLoader", "Local AP / Wi-Fi",
         "Host a Local AP or scan Wi-Fi for port 9026 to send .js and .Speed7 payloads.",
         IM_COL32(196, 166, 255, 255)},
        {"Seedsow - Artemis Loader", "Wi-Fi (Port 8080)",
         "Find a Switch 2 running the Seedsow Artemis Launcher and push save payloads.",
         IM_COL32(150, 220, 255, 255)},
        {"Scripts (SD Card)", "USB Cable",
         "Browse, preview, and replay .Speed7 text and macro scripts over USB.",
         IM_COL32(60, 207, 145, 255)},
        {"Live Input", "USB Cable",
         "On-screen keyboard and gamepad, Joy-Con pass-through, and script recording.",
         IM_COL32(47, 140, 255, 255)},
        {"Switch 2 Firmware Updater", "LDN Host (23.0.1)",
         "Update a stock Switch 2 (<23.0.1 -> 23.0.1) offline via Local Version Matching.",
         IM_COL32(255, 196, 64, 255)},
        {"Switch 2 exFAT Installer", "Local AP Host",
         "Host an offline Local AP to stream the ~5 MB 23.0.1 exFAT driver to Switch 2.",
         IM_COL32(255, 130, 90, 255)},
    };

    float gx = cx + 48, gy = cy + 136, gapX = 24, gapY = 12;
    float innerW = cw - 96;
    float cardW = (innerW - gapX) * 0.5f, cardH = 156;
    for (int i = 0; i < 7; i++) {
        int col = i % 2, row = i / 2;
        float x = (i == 6) ? (gx + (innerW - cardW) * 0.5f) : (gx + col * (cardW + gapX));
        float y = gy + row * (cardH + gapY);
        const ToolInfo &t = tools[i];
        bool sel = (i == g_tools_intro_sel);
        g_tools_intro_card_rects[i] = {x, y, cardW, cardH};

        draw::rect(x, y, cardW, cardH, sel ? draw::SEL : draw::PANEL2, 16);
        draw::frame(x, y, cardW, cardH, sel ? t.accent : draw::LINE, 16, sel ? 2.6f : 1.5f);
        draw::dl()->AddRectFilled(ImVec2(x + 2, y + 16), ImVec2(x + 7, y + cardH - 16), t.accent, 2);

        ImVec2 bs = draw::text_size(19, t.badge, true);
        float bw = bs.x + 22, bx = x + cardW - 20 - bw;
        draw::rect(bx, y + 16, bw, 30, (t.accent & 0x00FFFFFFu) | (40u << 24), 8);
        draw::text(bx + 11, y + 20, 19, t.accent, t.badge, true);

        draw::text_clip(x + 26, y + 16, 28, sel ? draw::WHITE : draw::TEXT, t.name, bx - (x + 36), true);
        draw_wrapped(x + 26, y + 58, 21, sel ? draw::TEXT : draw::MUTED, t.desc, cardW - 52, 27, 2);

        const char *openLbl = "Open >";
        float ow = draw::text_size(21, openLbl, true).x;
        draw::text(x + cardW - 22 - ow, y + cardH - 32, 21, sel ? t.accent : draw::MUTED, openLbl, true);
    }

    float rowY = cy + ch - 110, rowH = 74;
    g_tools_intro_chk_rect = {cx + 48, rowY, 720, rowH};
    draw::rect(g_tools_intro_chk_rect.x, g_tools_intro_chk_rect.y, g_tools_intro_chk_rect.w, rowH, draw::PANEL2, 14);
    draw::frame(g_tools_intro_chk_rect.x, g_tools_intro_chk_rect.y, g_tools_intro_chk_rect.w, rowH,
                g_tools_intro_chk ? draw::ACCENT : draw::LINE, 14, 2.0f);
    float cbx = cx + 70, cby = rowY + 18, cbs = 38;
    draw::rect(cbx, cby, cbs, cbs, g_tools_intro_chk ? draw::ACCENT : draw::BG, 8);
    draw::frame(cbx, cby, cbs, cbs, g_tools_intro_chk ? draw::ACCENT : draw::MUTED, 8, 2.2f);
    if (g_tools_intro_chk) {
        ImDrawList *dl = draw::dl();
        dl->AddLine(ImVec2(cbx + 8, cby + 20), ImVec2(cbx + 16, cby + 29), draw::BG, 4.2f);
        dl->AddLine(ImVec2(cbx + 16, cby + 29), ImVec2(cbx + 30, cby + 10), draw::BG, 4.2f);
    }
    draw::text(cbx + cbs + 20, rowY + 19, 30, draw::TEXT, "Don't show this again (Y)", true);

    g_tools_intro_close_rect = {cx + cw - 48 - 280, rowY, 280, rowH};
    draw_big_btn(g_tools_intro_close_rect, ACT_CIRCLE, "Close", false);

    Hint hints[] = {{ACT_CROSS, "Open"}, {ACT_L2, "Prev"}, {ACT_R2, "Next"}, {ACT_SQUARE, "Don't show again"}, {ACT_CIRCLE, "Close"}};
    draw_bottom(hints, 5);
}
static void wiz_enter_connect(void) {
    if (ldn_route_active() || ldn_route_scanning()) ldn_route_stop_async();
    g_wiz_step = WIZ_CONNECT;
    g_wiz_preview_idx = -1;
    g_wiz_ap_attempted = false;
}

static void wiz_enter_inject(void) {
    if (local_ap_active() || local_ap_starting()) local_ap_stop();
    if (ldn_route_active() || ldn_route_scanning()) ldn_route_stop_async();
    ldn_route_clear_join_error();
    ldn_route_clear_scan();
    refresh_entries(false);
    ldn_rebuild_payloads();
    g_wiz_step = WIZ_INJECT;
    g_wiz_preview_idx = -1;
    g_wiz_ldn_started = false;
    g_wiz_ldn_join_sent = false;
    g_wiz_ldn_inject_sent = false;
    g_wiz_ldn_next_scan = ticks_ms() + 300;
    g_wiz_ldn_done_at = 0;
    g_wiz_ldn_auto_paused = false;
    g_wiz_ldn_sel = 0;
}

static void wiz_enter_reconnect(void) {
    if (ldn_route_active() || ldn_route_scanning()) ldn_route_stop_async();
    remote_js_reset();
    g_wiz_step = WIZ_RECONNECT;
    g_wiz_preview_idx = -1;
    g_wiz_ap_restarted = false;
    g_wiz_probe_next = 0;
    g_wiz_recon_ap_at = 0;
    g_wiz_recon_cli_at = 0;
    g_wiz_recon_auto_paused = false;
}

static void wiz_enter_send(void) {
    g_wiz_step = WIZ_SEND;
    g_wiz_preview_idx = -1;
    g_wiz_send_ack = true;
    js_refresh_list();
}

static void draw_wizard_preview(int idx) {
    using namespace ldnui;
    if (idx < 0 || idx >= WIZ_PREV_COUNT) idx = 0;

    int step = (idx < 4) ? 0 : (idx < 12) ? 1 : (idx < 16) ? 2 : 3;
    int sub_i = (step == 0) ? idx : (step == 1) ? (idx - 4) : (step == 2) ? (idx - 12) : (idx - 16);
    int sub_n = (step == 0) ? 4 : (step == 1) ? 8 : (step == 2) ? 4 : 4;

    static const char *labels[4] = {"1. Connect", "2. Inject", "3. Reconnect", "4. Send"};
    char tag[24];
    snprintf(tag, sizeof(tag), "stage %d/%d", sub_i + 1, sub_n);
    const char *subs[4] = {
        step == 0 ? tag : nullptr,
        step == 1 ? tag : nullptr,
        step == 2 ? tag : nullptr,
        step == 3 ? tag : nullptr
    };

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float py0 = stepper_n(sx, CONTENT_Y, sw, 4, labels, subs, step + 1) + 18;
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1140, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;

    g_wiz_primary_rect = g_wiz_sec_rect = g_wiz_help_rect = Rect{};
    for (int i = 0; i < 12; i++) g_wiz_list_rects[i] = Rect{};

    auto draw_preview_badge = [&](const char *stage_name) {
        char btxt[96];
        snprintf(btxt, sizeof(btxt), "PREVIEW (%d/%d): %s", idx + 1, WIZ_PREV_COUNT, stage_name);
        ImVec2 ts = draw::text_size(20, btxt, true);
        float bw = ts.x + 28, bx = lx + lw - 32 - bw;
        draw::rect(bx, py0 + 28, bw, 36, IM_COL32(66, 52, 22, 255), 10);
        draw::frame(bx, py0 + 28, bw, 36, draw::ACCENT2, 10, 1.5f);
        draw::text(bx + 14, py0 + 34, 20, draw::ACCENT2, btxt, true);
    };

    draw::panel(lx, py0, lw, ph);
    draw::panel(rx, py0, rw, ph);

    if (step == 0) {
        static const char *snames[4] = {"Starting Hotspot", "Waiting for Switch 2", "Switch 2 Connected", "Hotspot Off"};
        bool ap_boot = (sub_i == 0);
        bool ap_on   = (sub_i == 1 || sub_i == 2);
        int  cc      = (sub_i == 2) ? 1 : 0;

        draw::text(lx + 36, py0 + 28, 36, draw::TEXT, "Step 1: Connect Switch 2 to Hotspot", true);
        draw_preview_badge(snames[sub_i]);

        float bx = lx + 36, by = py0 + 92, bw = lw - 72, bh = 216;
        draw::rect(bx, by, bw, bh, draw::PANEL2, 18);
        draw::frame(bx, by, bw, bh, ap_on ? (cc > 0 ? draw::OK : draw::ACCENT) : draw::LINE, 18, 2.2f);
        draw::text(bx + 32, by + 24, 24, draw::MUTED, "WI-FI NAME (SSID)", true);
        draw::text(bx + 32, by + 56, 44, draw::WHITE, local_ap_ssid()[0] ? local_ap_ssid() : "Speed7-AP", true);
        draw::text(bx + 470, by + 24, 24, draw::MUTED, "PASSWORD", true);
        draw::text(bx + 470, by + 56, 44, draw::ACCENT2, local_ap_pass()[0] ? local_ap_pass() : "speed7ap", true);
        draw::rect(bx + 32, by + 132, bw - 64, 1.5f, draw::LINE, 0);

        if (ap_boot) {
            draw::spinner(bx + 52, by + 174, 14, draw::ACCENT2);
            draw::text(bx + 82, by + 158, 28, draw::ACCENT2, "Starting Switch 1 Wi-Fi Hotspot...", true);
        } else if (ap_on && cc > 0) {
            draw::dl()->AddCircleFilled(ImVec2(bx + 48, by + 174), 10, draw::OK, 20);
            draw::text(bx + 74, by + 158, 30, draw::OK, "Switch 2 Connected!  (IP: 192.168.0.2)", true);
        } else if (ap_on) {
            draw::spinner(bx + 52, by + 174, 14, draw::ACCENT);
            draw::text(bx + 82, by + 158, 28, draw::TEXT, "Waiting for Switch 2 to join this Wi-Fi...", true);
        } else {
            draw::text(bx + 32, by + 158, 28, draw::ERR, "Hotspot is off. Press Y to start or restart.", true);
        }

        float iy = by + bh + 32;
        draw::text(lx + 36, iy, 28, draw::ACCENT2, "What to do on Switch 2:", true);
        draw_wrapped(lx + 36, iy + 48, 26, draw::TEXT,
            "1. Connect Switch 2 to the Wi-Fi above (keep IP & DNS on Automatic).", lw - 72, 36, 2);
        draw_wrapped(lx + 36, iy + 114, 26, draw::TEXT,
            "2. Launch Civilization VII -> Multiplayer -> Local Wireless -> Create Game.", lw - 72, 36, 2);
        draw_wrapped(lx + 36, iy + 180, 26, draw::TEXT,
            "3. As soon as your Civ 7 lobby is open, press A on Switch 1 to inject.", lw - 72, 36, 2);

        draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Next Action", true);
        draw_wrapped(rx + 32, py0 + 76, 23, draw::MUTED,
            cc > 0 ? "Switch 2 is on the Hotspot! Open a Civ 7 Local Wireless lobby, then press A."
                   : "Connect Switch 2 first for the fastest boot, or press A once your Civ 7 lobby is open.",
            rw - 64, 32, 4);
        draw_big_btn({rx + 32, py0 + 230, rw - 64, 96}, ACT_CROSS, "Start Injection", true, cc > 0);
        draw_big_btn({rx + 32, py0 + 346, rw - 64, 78}, ACT_SQUARE, "Restart Hotspot", false);
        g_wiz_help_rect = {rx + 32, py0 + 444, rw - 64, 78};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

    } else if (step == 1) {
        static const char *snames[8] = {
            "Searching Lobby", "Multiple Lobbies", "Joining Lobby", "Injecting Loader",
            "Injection Complete", "Join Failed", "No Payload Found", "LDN Blocked"
        };
        draw::text(lx + 36, py0 + 28, 36, draw::TEXT, "Step 2: Inject Civ 7 Lobby", true);
        draw_preview_badge(snames[sub_i]);

        if (sub_i == 0) {
            draw::spinner(lx + 62, py0 + 138, 18, draw::ACCENT);
            draw::text(lx + 96, py0 + 118, 34, draw::TEXT, "Searching for your Civ 7 Local Wireless lobby...", true);
            draw_wrapped(lx + 36, py0 + 200, 26, draw::MUTED,
                "Keep Switch 2 open on the Civ 7 Local Wireless lobby screen. Speed7 will automatically join and inject as soon as it appears.",
                lw - 72, 36, 3);
            draw::text(lx + 36, py0 + 324, 24, draw::MUTED, "Scanning local wireless channels...");
        } else if (sub_i == 1) {
            draw::text(lx + 36, py0 + 90, 28, draw::ACCENT2, "Multiple lobbies found - pick your Switch 2:", true);
            const char *mocks[2] = {"Civ7_Lobby_A  (1/4 players, ch 6)", "Civ7_Lobby_B  (1/2 players, ch 11)"};
            for (int i = 0; i < 2; i++) {
                Rect r{lx + 36, py0 + 144 + i * 92, lw - 72, 80};
                draw::rect(r.x, r.y, r.w, r.h, i == 0 ? draw::SEL : draw::PANEL2, 14);
                draw::frame(r.x, r.y, r.w, r.h, i == 0 ? draw::ACCENT : draw::LINE, 14, 2.0f);
                draw::text_clip(r.x + 24, r.y + 22, 28, draw::TEXT, mocks[i], r.w - 48, true);
            }
        } else if (sub_i == 2) {
            draw::spinner(lx + 62, py0 + 138, 18, draw::ACCENT2);
            draw::text(lx + 96, py0 + 118, 34, draw::TEXT, "Connecting to Switch 2 lobby...", true);
            draw::text(lx + 36, py0 + 190, 26, draw::MUTED, "Joining Civ 7 lobby (attempt 1/3)...");
        } else if (sub_i == 3) {
            draw::spinner(lx + 62, py0 + 138, 18, draw::ACCENT);
            draw::text(lx + 96, py0 + 118, 34, draw::TEXT, "Sending RemoteJSLoader to Civ 7...", true);
            float barx = lx + 36, bary = py0 + 210, barw = lw - 72, barh = 36;
            draw::rect(barx, bary, barw, barh, draw::PANEL2, 18);
            draw::rect(barx, bary, barw * 0.58f, barh, draw::OK, 18);
            draw::text(barx, bary + 52, 28, draw::MUTED, "Progress: 14 / 24 lines", true);
        } else if (sub_i == 4) {
            draw::rect(lx + 36, py0 + 104, lw - 72, 220, IM_COL32(36, 92, 70, 255), 18);
            draw::frame(lx + 36, py0 + 104, lw - 72, 220, draw::OK, 18, 2.4f);
            draw::text(lx + 68, py0 + 136, 40, draw::OK, "Injection Complete!", true);
            draw_wrapped(lx + 68, py0 + 198, 28, draw::TEXT,
                "RemoteJSLoader is running on Switch 2. Switching back to Hotspot automatically...",
                lw - 136, 38, 3);
        } else if (sub_i == 5) {
            draw::rect(lx + 36, py0 + 104, lw - 72, 200, IM_COL32(90, 36, 44, 255), 18);
            draw::frame(lx + 36, py0 + 104, lw - 72, 200, draw::ERR, 18, 2.2f);
            draw::text(lx + 64, py0 + 130, 34, draw::ERR, "Could not join the Civ 7 lobby", true);
            draw_wrapped(lx + 64, py0 + 184, 26, draw::TEXT, "The host did not answer after 3 attempts.", lw - 128, 36, 3);
        } else if (sub_i == 6) {
            draw::rect(lx + 36, py0 + 104, lw - 72, 220, IM_COL32(90, 36, 44, 255), 18);
            draw::frame(lx + 36, py0 + 104, lw - 72, 220, draw::ERR, 18, 2.2f);
            draw::text(lx + 64, py0 + 130, 34, draw::ERR, "No Civ7LDN Payload Found", true);
            draw_wrapped(lx + 64, py0 + 186, 26, draw::TEXT,
                "Place a Civ7LDN .Speed7 file (such as RemoteJSLoader) in sdmc:/switch/Speed7/, then press A to retry.",
                lw - 128, 36, 3);
        } else {
            draw_wrapped(lx + 36, py0 + 110, 30, draw::ERR,
                "Local Wireless (LDN) is unavailable while running over a game title. Please launch Speed7 from Album (Applet Mode).",
                lw - 72, 42, 4);
        }

        draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Status & Controls", true);
        draw_wrapped(rx + 32, py0 + 76, 23, draw::MUTED,
            sub_i == 4 ? "Injection succeeded! Moving to Step 3 to reconnect the Hotspot."
                       : "This step runs automatically. You only need to press a button if you want to retry or go back.",
            rw - 64, 32, 4);
        const char *pl = (sub_i == 4) ? "Continue to Step 3" : (sub_i == 5) ? "Retry Scan & Join"
                       : (sub_i == 1) ? "Join Selected" : "Rescan Now";
        draw_big_btn({rx + 32, py0 + 230, rw - 64, 96}, ACT_CROSS, pl, (sub_i == 4 || sub_i == 5 || sub_i == 1), sub_i == 4);
        draw_big_btn({rx + 32, py0 + 346, rw - 64, 78}, ACT_CIRCLE, "Back to Step 1", false);
        g_wiz_help_rect = {rx + 32, py0 + 444, rw - 64, 78};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

    } else if (step == 2) {
        static const char *snames[4] = {"Starting Hotspot", "Waiting for Switch 2", "Probing Port 9026", "Timeout Warning"};
        draw::text(lx + 36, py0 + 28, 36, draw::TEXT, "Step 3: Reconnecting Switch 2", true);
        draw_preview_badge(snames[sub_i]);

        auto step_row = [&](float y, bool ok, bool active, const char *title, const char *detail) {
            draw::rect(lx + 36, y, lw - 72, 92, draw::PANEL2, 16);
            draw::frame(lx + 36, y, lw - 72, 92, ok ? draw::OK : (active ? draw::ACCENT : draw::LINE), 16, 2.0f);
            if (ok) draw::dl()->AddCircleFilled(ImVec2(lx + 72, y + 46), 12, draw::OK, 20);
            else if (active) draw::spinner(lx + 72, y + 46, 13, draw::ACCENT);
            else draw::dl()->AddCircle(ImVec2(lx + 72, y + 46), 11, draw::MUTED, 20, 2.2f);
            draw::text(lx + 104, y + 18, 28, ok ? draw::OK : draw::TEXT, title, true);
            draw::text_clip(lx + 104, y + 54, 22, draw::MUTED, detail, lw - 160);
        };

        step_row(py0 + 104, sub_i >= 1, sub_i == 0,
                 "1. Closing Local Wireless", sub_i >= 1 ? "Done" : "Releasing Wi-Fi radio...");
        step_row(py0 + 212, sub_i >= 1, sub_i == 0,
                 "2. Restarting Speed7 Hotspot", sub_i >= 1 ? "Broadcasting Speed7-AP (192.168.0.1)" : "Starting Speed7-AP...");
        step_row(py0 + 320, sub_i >= 2, sub_i == 1,
                 "3. Switch 2 Reconnected", sub_i >= 2 ? "Switch 2 IP: 192.168.0.2" : "Waiting for Switch 2 to auto-rejoin...");
        step_row(py0 + 428, false, sub_i >= 2,
                 "4. Connecting to RemoteJSLoader (port 9026)",
                 sub_i == 3 ? "Not listening on :9026! Backing up to Step 2 in 4s..."
                 : sub_i == 2 ? "Probing Switch 2 directly every 0.35s - advances automatically."
                              : "Waiting for Switch 2 IP...");

        draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Automatic Handoff", true);
        draw_wrapped(rx + 32, py0 + 76, 23, sub_i == 3 ? draw::ACCENT2 : draw::MUTED,
            sub_i == 3 ? "Switch 2 is connected but port 9026 is closed. Backing up to re-inject, or press Y to restart Hotspot."
                       : "No need to tap anything - Speed7 jumps straight to your payloads the moment port 9026 answers.",
            rw - 64, 32, 4);
        draw_big_btn({rx + 32, py0 + 230, rw - 64, 88}, ACT_SQUARE, "Restart Hotspot", false);
        draw_big_btn({rx + 32, py0 + 338, rw - 64, 78}, ACT_CIRCLE, "Back to Step 2", false);
        g_wiz_help_rect = {rx + 32, py0 + 436, rw - 64, 78};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

    } else {
        static const char *snames[4] = {"Ready to Send", "Sending Payload", "Payload Sent", "Send Failed"};
        draw::text(lx + 36, py0 + 28, 34, draw::TEXT, "Step 4: Send Payload  (192.168.0.2)", true);
        draw_preview_badge(snames[sub_i]);

        static const char *pnames[3] = {
            "* CIV7-civswitch-kaihen-start.Speed7  [Top / Newest]",
            "CIV7-civswitch-kaihen-persist.Speed7  [Last]",
            "custom-payload.js"
        };
        static const char *pdescs[3] = {
            "Starts CivSwitchFS + kaiHEN chain on Switch 2",
            "Writes save-resident persistence (one-time)",
            "Plain JavaScript payload evaluated on port 9026"
        };
        for (int k = 0; k < 3; k++) {
            Rect r{lx + 24, py0 + 88 + k * 86, lw - 48, 76};
            bool on = (k == 0);
            draw::rect(r.x, r.y, r.w, r.h, on ? draw::SEL : draw::PANEL2, 14);
            draw::frame(r.x, r.y, r.w, r.h, on ? draw::ACCENT2 : draw::LINE, 14, on ? 2.8f : 1.2f);
            draw::text_clip(r.x + 22, r.y + 10, 28, on ? draw::WHITE : draw::TEXT, pnames[k], r.w - 44, true);
            draw::text_clip(r.x + 22, r.y + 44, 20, draw::MUTED, pdescs[k], r.w - 44);
        }

        if (sub_i == 1) {
            draw::spinner(rx + 60, py0 + 72, 18, draw::ACCENT);
            draw::text(rx + 94, py0 + 52, 32, draw::TEXT, "Sending Payload...", true);
            draw_wrapped(rx + 32, py0 + 124, 24, draw::MUTED, "Uploading payload to 192.168.0.2:9026...", rw - 64, 34, 4);
        } else if (sub_i == 2) {
            draw::rect(rx + 28, py0 + 28, rw - 56, 176, IM_COL32(36, 92, 70, 255), 16);
            draw::frame(rx + 28, py0 + 28, rw - 56, 176, draw::OK, 16, 2.2f);
            draw::text(rx + 48, py0 + 48, 36, draw::OK, "Payload Sent!", true);
            draw_wrapped(rx + 48, py0 + 102, 23, draw::TEXT, "Loader evaluated payload cleanly.", rw - 96, 32, 3);
            draw_big_btn({rx + 32, py0 + 230, rw - 64, 92}, ACT_CROSS, "Send Another", true, true);
        } else if (sub_i == 3) {
            draw::rect(rx + 28, py0 + 28, rw - 56, 176, IM_COL32(90, 36, 44, 255), 16);
            draw::frame(rx + 28, py0 + 28, rw - 56, 176, draw::ERR, 16, 2.2f);
            draw::text(rx + 48, py0 + 48, 34, draw::ERR, "Send Failed", true);
            draw_wrapped(rx + 48, py0 + 100, 23, draw::TEXT, "Connection reset while talking to port 9026.", rw - 96, 32, 3);
            draw_big_btn({rx + 32, py0 + 230, rw - 64, 92}, ACT_CROSS, "Retry Send", true);
        } else {
            draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Ready to Send", true);
            draw::text_clip(rx + 32, py0 + 76, 26, draw::ACCENT2, "CIV7-civswitch-kaihen-start.Speed7", rw - 64, true);
            draw_wrapped(rx + 32, py0 + 116, 22, draw::MUTED,
                "Starts CivSwitchFS + kaiHEN chain on Switch 2.", rw - 64, 30, 3);
            draw_big_btn({rx + 32, py0 + 230, rw - 64, 96}, ACT_CROSS, "Send Payload", true, true);
        }
        draw_big_btn({rx + 32, py0 + 346, rw - 64, 76}, ACT_SQUARE, "Unfavorite", false);
        g_wiz_help_rect = {rx + 32, py0 + 440, rw - 64, 76};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);
    }

    draw::text_clip(rx + 32, py0 + ph - 52, 20, draw::ACCENT2,
                    "Preview mode - press X to explain this step", rw - 64, true);

    Hint hints[] = {{ACT_TRIANGLE, "Explain"}, {ACT_CIRCLE, "Exit preview"}};
    draw_bottom(hints, 2);
}

static Rect g_nx2_preset_rects[4];
static Rect g_nx2_primary_rect;
static Rect g_nx2_sec_rect;
static Rect g_nx2_help_rect;

static void nx2_select_preset(int idx) {
    int n = nx2_carrier_count();
    if (idx < 0) idx = n - 1;
    if (idx >= n) idx = 0;
    g_nx2_carrier_idx = idx;
    const Nx2CarrierPreset *p = nx2_carrier_get(idx);
    nx2_set_carrier(p->title_id, p->version, p->display_ver);
}

static void nx2_prompt_custom_tid(void) {
    char buf[32] = "0100C3601518C000";
    if (ask_text("Custom Carrier Title ID", "16-char hex Title ID (e.g. 0100C3601518C000)", buf, buf, sizeof(buf))) {
        uint64_t tid = strtoull(buf, NULL, 16);
        if (tid != 0) {
            nx2_set_carrier(tid, 983040u, "1.1.0");
            set_toast("Carrier TID set to %016llX", (unsigned long long)tid);
        }
    }
}

static void draw_nx2_preview_badge(float lx, float lw, float py0, int idx, int total, const char *stage_name) {
    char btxt[96];
    snprintf(btxt, sizeof(btxt), "PREVIEW (%d/%d): %s", idx + 1, total, stage_name);
    ImVec2 ts = draw::text_size(20, btxt, true);
    float bw = ts.x + 28, bx = lx + lw - 32 - bw;
    draw::rect(bx, py0 + 24, bw, 36, IM_COL32(66, 52, 22, 255), 10);
    draw::frame(bx, py0 + 24, bw, 36, draw::ACCENT2, 10, 1.5f);
    draw::text(bx + 14, py0 + 30, 20, draw::ACCENT2, btxt, true);
}

static void draw_nx2_fw_view(const Nx2Status &st, bool is_preview, int prev_idx) {
    using namespace ldnui;
    static const char *labels[4] = {"1. Prepare", "2. Verify", "3. LDN Lobby", "4. Update"};
    static const char *pnames[6] = {
        "Ready & Carrier", "Verifying SHA-256", "LDN Lobby Live",
        "Switch 2 Joined", "Streaming 23.0.1", "Missing Files Error"
    };

    bool active_view = st.running || st.done_ok || st.has_error;
    int step = 1;
    if (active_view) {
        if (st.verifying) step = 2;
        else if (st.bytes_total > 0 || st.done_ok) step = 4;
        else if (!st.has_error) step = 3;
        else step = 2;
    }

    const char *subs[4] = {nullptr, nullptr, nullptr, nullptr};
    if (is_preview && prev_idx >= 0 && prev_idx < NX2_FW_PREV_COUNT) {
        static const int kSubI[NX2_FW_PREV_COUNT] = {1, 1, 1, 2, 1, 2};
        static const int kSubN[NX2_FW_PREV_COUNT] = {1, 2, 2, 2, 1, 2};
        static char ptag[24];
        snprintf(ptag, sizeof(ptag), "stage %d/%d", kSubI[prev_idx], kSubN[prev_idx]);
        subs[step - 1] = ptag;
    }

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float py0 = stepper_n(sx, CONTENT_Y, sw, 4, labels, subs, step) + 18;
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1140, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;

    for (int i = 0; i < 4; i++) g_nx2_preset_rects[i] = Rect{};
    g_nx2_primary_rect = g_nx2_sec_rect = g_nx2_help_rect = Rect{};

    draw::panel(lx, py0, lw, ph);
    draw::panel(rx, py0, rw, ph);

    if (!active_view) {
        draw::text(lx + 32, py0 + 24, 34, draw::TEXT, "Switch 2 Firmware Updater", true);
        if (is_preview) draw_nx2_preview_badge(lx, lw, py0, prev_idx, NX2_FW_PREV_COUNT, pnames[prev_idx]);

        bool title_override = (!is_preview && appletGetAppletType() == AppletType_Application);
        float by = py0 + 78;
        draw::rect(lx + 28, by, lw - 56, 62, title_override ? IM_COL32(90, 36, 44, 255) : IM_COL32(28, 66, 52, 255), 12);
        draw::frame(lx + 28, by, lw - 56, 62, title_override ? draw::ERR : draw::OK, 12, 1.8f);
        draw::text_clip(lx + 48, by + 17, 24, title_override ? draw::ERR : draw::OK,
                        title_override ? "Title Override detected - reopen Speed7 from Album (Applet Mode) to avoid 0xc2cb."
                                       : "Applet Mode OK - ready to host offline 23.0.1 LDN update (NX2Updater).",
                        lw - 96, true);

        draw::text(lx + 32, by + 84, 24, draw::ACCENT2, "SELECT CARRIER GAME (INSTALLED ON SWITCH 2):", true);
        uint64_t cur_tid = 0; uint32_t cur_ver = 0; char cur_disp[16] = "";
        nx2_get_carrier(&cur_tid, &cur_ver, cur_disp, sizeof(cur_disp));

        int n = nx2_carrier_count();
        bool matched_preset = false;
        for (int i = 0; i < n && i < 4; i++) {
            const Nx2CarrierPreset *p = nx2_carrier_get(i);
            bool sel = (p->title_id == cur_tid);
            if (sel) matched_preset = true;
            Rect r{lx + 28, by + 124 + i * 86, lw - 56, 74};
            g_nx2_preset_rects[i] = r;
            row_frame(r, sel, sel);
            char tidstr[32];
            snprintf(tidstr, sizeof(tidstr), "%016llX", (unsigned long long)p->title_id);
            float tw = draw::text_size(22, tidstr, true).x;
            draw::text_clip(r.x + 24, r.y + 21, 28, sel ? draw::WHITE : draw::TEXT, p->name, r.w - tw - 68, true);
            draw::dl()->AddText(platform::font_mono, 22, ImVec2(r.x + r.w - 24 - tw, r.y + 24),
                                sel ? draw::ACCENT2 : draw::MUTED, tidstr);
        }

        char cnote[160];
        if (!matched_preset) {
            snprintf(cnote, sizeof(cnote), "Active Custom Title ID: %016llX  (Switch 1 does NOT need this game installed)",
                     (unsigned long long)cur_tid);
        } else {
            snprintf(cnote, sizeof(cnote), "Switch 1 does NOT need the carrier game installed. Press Y for a custom Title ID.");
        }
        draw::text_clip(lx + 32, py0 + ph - 48, 22, matched_preset ? draw::MUTED : draw::ACCENT2, cnote, lw - 64, true);

        static Nx2Prereqs fw_pr = {};
        static uint64_t fw_pr_at = 0;
        if (!is_preview && (fw_pr_at == 0 || ticks_ms() - fw_pr_at > 1500)) {
            nx2_check_prereqs(false, &fw_pr);
            fw_pr_at = ticks_ms();
        }
        bool ok_app = is_preview ? true : !title_override;
        bool ok_key = is_preview ? true : fw_pr.has_prod_keys;
        bool ok_fw  = is_preview ? true : fw_pr.has_fw_dir;

        draw::text(rx + 28, py0 + 24, 28, draw::ACCENT2, "SWITCH 1 REQUIREMENTS", true);
        auto req_row = [&](float y, bool ok, const char *name, const char *path_hint) {
            draw::rect(rx + 28, y, rw - 56, 76, draw::PANEL2, 12);
            draw::frame(rx + 28, y, rw - 56, 76, ok ? draw::OK : draw::ERR, 12, 1.8f);
            const char *badge = ok ? "OK" : "MISSING";
            float bw = draw::text_size(20, badge, true).x + 22;
            draw::rect(rx + rw - 42 - bw, y + 12, bw, 28, ok ? IM_COL32(36, 92, 70, 255) : IM_COL32(96, 34, 42, 255), 7);
            draw::text(rx + rw - 31 - bw, y + 15, 20, ok ? draw::OK : draw::ERR, badge, true);
            draw::text(rx + 42, y + 10, 25, draw::WHITE, name, true);
            draw::text_clip(rx + 42, y + 44, 19, ok ? draw::OK : draw::MUTED, path_hint, rw - 84);
        };
        req_row(py0 + 70,  ok_app, "Applet Mode (Album)", ok_app ? "Running in Applet Mode" : "Reopen from Album (not R + Game)");
        req_row(py0 + 158, ok_key, "Switch 1 prod.keys",  ok_key ? (is_preview ? "sdmc:/switch/prod.keys" : fw_pr.keys_path) : "Place in sdmc:/switch/prod.keys");
        req_row(py0 + 246, ok_fw,  "23.0.1 Firmware",     ok_fw  ? (is_preview ? "sdmc:/switch/Speed7/firmwares/NX2_23_0_1" : fw_pr.fw_path) : "Place in Speed7/firmwares/NX2_23_0_1/");

        draw_wrapped(rx + 28, py0 + 340, 22, draw::WHITE,
            "Switch 2 (<23.0.1): clear saved Wi-Fi, Airplane Mode OFF.", rw - 56, 30, 2);

        g_nx2_primary_rect = {rx + 28, py0 + ph - 304, rw - 56, 94};
        draw_big_btn(g_nx2_primary_rect, ACT_CROSS, "Start Firmware Server", true, ok_app && ok_key && ok_fw);
        g_nx2_sec_rect = {rx + 28, py0 + ph - 194, rw - 56, 76};
        draw_big_btn(g_nx2_sec_rect, ACT_SQUARE, "Custom Title ID", false);
        g_nx2_help_rect = {rx + 28, py0 + ph - 102, rw - 56, 76};
        draw_big_btn(g_nx2_help_rect, ACT_TRIANGLE, "Explain This Step", false);

        if (is_preview) {
            Hint hints[] = {{ACT_TRIANGLE, "Explain"}, {ACT_CIRCLE, "Exit preview"}};
            draw_bottom(hints, 2);
        } else {
            Hint hints[] = {{ACT_UP, "Carrier"}, {ACT_CROSS, "Start"}, {ACT_SQUARE, "Custom TID"}, {ACT_TRIANGLE, "Explain"}};
            draw_bottom(hints, 4);
        }
        return;
    }

    // Active / Result / Error view
    draw::text(lx + 32, py0 + 24, 34, draw::TEXT, "Switch 2 Firmware Updater", true);
    if (is_preview) draw_nx2_preview_badge(lx, lw, py0, prev_idx, NX2_FW_PREV_COUNT, pnames[prev_idx]);

    ImU32 scol = st.has_error ? draw::ERR : (st.done_ok || st.ready_to_trigger) ? draw::OK : draw::ACCENT2;
    draw::rect(lx + 28, py0 + 78, lw - 56, 86, draw::PANEL2, 14);
    draw::frame(lx + 28, py0 + 78, lw - 56, 86, scol, 14, 2.0f);
    if (st.running && !st.done_ok) draw::spinner(lx + 62, py0 + 121, 16, scol);
    else draw::dl()->AddCircleFilled(ImVec2(lx + 62, py0 + 121), 11, scol, 20);
    draw::text_clip(lx + 96, py0 + 106, 27, scol, st.status, lw - 136, true);

    float logy = py0 + 186;
    if (st.bytes_total > 0) {
        float pct = (float)st.bytes_done / (float)st.bytes_total;
        if (pct > 1.0f) pct = 1.0f;
        draw::rect(lx + 28, logy, lw - 56, 28, draw::PANEL2, 14);
        draw::rect(lx + 28, logy, (lw - 56) * pct, 28, draw::OK, 14);
        char pb[96];
        snprintf(pb, sizeof(pb), "%.1f / %.1f MB (%.1f%%)  |  %u files sent",
                 st.bytes_done / (1024.0 * 1024.0), st.bytes_total / (1024.0 * 1024.0),
                 pct * 100.0f, (unsigned)st.files_served);
        draw::text(lx + 32, logy + 38, 22, draw::MUTED, pb, true);
        logy += 80;
    }

    static char fw_log[4096];
    if (is_preview) {
        snprintf(fw_log, sizeof(fw_log),
                 prev_idx == 1 ? "Checking SHA-256: 64/142 NCAs (342.5 / 812.0 MB)...\n"
                 : prev_idx == 2 ? "Firmware VALIDATED: 142 NCAs SHA-256 OK!\nLDN AP LIVE! Host IP=169.254.1.1 (NX2Updater)\nlcs: LcsHost TCP server listening on port 55555\n"
                 : prev_idx == 3 ? "lcs: Switch 2 connected (169.254.1.2)\nlcs: JOIN nick='Switch2' client ver=0x16050000\nlcs: Lobby ready! Press [A] to trigger Switch 2 update.\n"
                 : prev_idx == 4 ? "lcs: Sent msg 0x10 (SystemUpdate trigger -> 169.254.1.1:55556)!\nnim: Switch 2 connected (169.254.1.2)\nnim: [78] sent 4194304 B (462.4 / 812.0 MB)\n"
                                 : "Missing NX2_23_0_1 firmware folder!\nExpected: sdmc:/switch/nx2-local-updater/firmwares/NX2_23_0_1/\n      or: sdmc:/switch/Speed7/firmwares/NX2_23_0_1/\n");
    } else {
        nx2_get_log(fw_log, sizeof(fw_log));
    }
    draw::rect(lx + 28, logy, lw - 56, (py0 + ph - 24) - logy, IM_COL32(10, 16, 28, 255), 12);
    draw::frame(lx + 28, logy, lw - 56, (py0 + ph - 24) - logy, draw::LINE, 12, 1.2f);
    log_tail(lx + 42, logy + 18, lw - 84, fw_log, 6);

    draw::text(rx + 28, py0 + 24, 28, draw::ACCENT2, "ON SWITCH 2", true);
    if (st.ready_to_trigger) {
        float sy2 = py0 + 74;
        sy2 = draw_wrapped(rx + 28, sy2, 27, draw::OK, "Switch 2 is in the lobby!", rw - 56, 38, 2) + 16;
        draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "Press A below to trigger the update, then confirm the popup on Switch 2.", rw - 56, 38, 4);
    } else if (st.has_error) {
        draw_wrapped(rx + 28, py0 + 74, 27, draw::WHITE,
            "Check the missing path in the log on the left, copy the files to your Switch 1 SD card, and press B to return.",
            rw - 56, 38, 6);
    } else {
        float sy2 = py0 + 74;
        sy2 = draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "1. Highlight your carrier game on Switch 2 HOME Menu.", rw - 56, 37, 3) + 16;
        sy2 = draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "2. Press + -> Software Update -> Match Version with Local Users.", rw - 56, 37, 3) + 16;
        draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "3. Join NX2Updater.", rw - 56, 37, 2);
    }

    if (st.ready_to_trigger) {
        g_nx2_primary_rect = {rx + 28, py0 + ph - 304, rw - 56, 94};
        draw_big_btn(g_nx2_primary_rect, ACT_CROSS, "Trigger Switch 2 Update", true, true);
    }
    g_nx2_help_rect = {rx + 28, py0 + ph - 194, rw - 56, 76};
    draw_big_btn(g_nx2_help_rect, ACT_TRIANGLE, "Explain This Step", false);
    g_nx2_sec_rect = {rx + 28, py0 + ph - 102, rw - 56, 76};
    draw_big_btn(g_nx2_sec_rect, ACT_CIRCLE, st.running ? "Stop Server" : "Back", false);

    if (is_preview) {
        Hint hints[] = {{ACT_TRIANGLE, "Explain"}, {ACT_CIRCLE, "Exit preview"}};
        draw_bottom(hints, 2);
    } else {
        Hint hints[] = {
            {st.ready_to_trigger ? ACT_CROSS : ACT_NONE, st.ready_to_trigger ? "Trigger Update" : ""},
            {ACT_TRIANGLE, "Explain"},
            {ACT_CIRCLE, st.running ? "Stop" : "Back"}
        };
        draw_bottom(hints, 3);
    }
}

void draw_nx2_fw(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)s; (void)u;
    if (g_nx2_fw_preview >= 0) {
        Nx2Status mock = {};
        mock.mode = NX2_MODE_HOST_LDN;
        if (g_nx2_fw_preview == 1) {
            mock.running = true; mock.verifying = true;
            snprintf(mock.status, sizeof(mock.status), "Verifying full NX2_23_0_1 SHA-256...");
        } else if (g_nx2_fw_preview == 2) {
            mock.running = true;
            snprintf(mock.status, sizeof(mock.status), "LDN Lobby Live (NX2Updater) - Join on Switch 2");
        } else if (g_nx2_fw_preview == 3) {
            mock.running = true; mock.ready_to_trigger = true; mock.client_connected = true;
            snprintf(mock.status, sizeof(mock.status), "Switch 2 joined! Press [A] to trigger update");
        } else if (g_nx2_fw_preview == 4) {
            mock.running = true; mock.client_connected = true;
            mock.bytes_done = 484861542ULL; mock.bytes_total = 851443712ULL; mock.files_served = 78;
            snprintf(mock.status, sizeof(mock.status), "Streaming 23.0.1 firmware to Switch 2...");
        } else if (g_nx2_fw_preview == 5) {
            mock.has_error = true;
            snprintf(mock.status, sizeof(mock.status), "Missing NX2_23_0_1 firmware folder");
        }
        draw_nx2_fw_view(mock, true, g_nx2_fw_preview);
        return;
    }
    Nx2Status st;
    nx2_get_status(&st);
    if (st.mode != NX2_MODE_HOST_LDN && st.mode != NX2_MODE_IDLE) memset(&st, 0, sizeof(st));
    draw_nx2_fw_view(st, false, -1);
}

static void draw_nx2_exfat_view(const Nx2Status &st, bool is_preview, int prev_idx) {
    using namespace ldnui;
    static const char *labels[4] = {"1. Prepare", "2. Verify (~5 MB)", "3. Local AP", "4. Stream"};
    static const char *pnames[5] = {
        "Ready to Start", "Fast exFAT Check", "Local AP Live", "Streaming exFAT", "Transfer Complete"
    };

    bool active_view = st.running || st.done_ok || st.has_error;
    int step = 1;
    if (active_view) {
        if (st.verifying) step = 2;
        else if (st.bytes_total > 0 || st.done_ok) step = 4;
        else if (!st.has_error) step = 3;
        else step = 2;
    }

    const char *subs[4] = {nullptr, nullptr, nullptr, nullptr};
    if (is_preview && prev_idx >= 0 && prev_idx < NX2_EXFAT_PREV_COUNT) {
        static const int kSubI[NX2_EXFAT_PREV_COUNT] = {1, 1, 1, 1, 2};
        static const int kSubN[NX2_EXFAT_PREV_COUNT] = {1, 1, 1, 2, 2};
        static char ptag[24];
        snprintf(ptag, sizeof(ptag), "stage %d/%d", kSubI[prev_idx], kSubN[prev_idx]);
        subs[step - 1] = ptag;
    }

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float py0 = stepper_n(sx, CONTENT_Y, sw, 4, labels, subs, step) + 18;
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1140, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;

    g_nx2_primary_rect = g_nx2_sec_rect = g_nx2_help_rect = Rect{};

    draw::panel(lx, py0, lw, ph);
    draw::panel(rx, py0, rw, ph);

    if (!active_view) {
        draw::text(lx + 32, py0 + 24, 34, draw::TEXT, "Switch 2 exFAT Installer", true);
        if (is_preview) draw_nx2_preview_badge(lx, lw, py0, prev_idx, NX2_EXFAT_PREV_COUNT, pnames[prev_idx]);

        draw::text(lx + 32, py0 + 78, 25, draw::ACCENT2, "Offline Local AP Helper (No Wi-Fi Router Needed)", true);
        draw_wrapped(lx + 32, py0 + 124, 25, draw::TEXT,
            "1. Switch 1 runs a fast ~1-second check on only the ~5 MB exFAT driver (BootImagePackageExFat).",
            lw - 64, 34, 2);
        draw_wrapped(lx + 32, py0 + 206, 25, draw::TEXT,
            "2. Switch 1 creates its private Speed7 Local AP that blocks Nintendo servers automatically.",
            lw - 64, 34, 2);
        draw_wrapped(lx + 32, py0 + 288, 25, draw::TEXT,
            "3. Connect your 23.0.1 Switch 2 to the Local AP, open nx2-exfat-installer.nro under kaiHEN, and press X.",
            lw - 64, 34, 2);

        float cy = py0 + 382;
        draw::rect(lx + 28, cy, lw - 56, 128, IM_COL32(28, 66, 52, 255), 16);
        draw::frame(lx + 28, cy, lw - 56, 128, draw::OK, 16, 1.8f);
        draw::text(lx + 52, cy + 20, 26, draw::OK, "No Firmware or Keys Needed on Switch 2!", true);
        draw_wrapped(lx + 52, cy + 58, 22, draw::TEXT,
            "Your Switch 2 only needs nx2-exfat-installer.nro on its FAT32 SD card. Switch 1 signs and streams the ~5 MB exFAT driver directly over the Local AP.",
            lw - 104, 30, 2);

        static Nx2Prereqs ex_pr = {};
        static uint64_t ex_pr_at = 0;
        if (!is_preview && (ex_pr_at == 0 || ticks_ms() - ex_pr_at > 1500)) {
            nx2_check_prereqs(true, &ex_pr);
            ex_pr_at = ticks_ms();
        }
        bool ok_key = is_preview ? true : ex_pr.has_prod_keys;
        bool ok_ex  = is_preview ? true : ex_pr.has_fw_dir;

        draw::text(rx + 28, py0 + 24, 28, draw::ACCENT2, "SWITCH 1 REQUIREMENTS", true);
        auto ex_req_row = [&](float y, bool ok, const char *name, const char *path_hint) {
            draw::rect(rx + 28, y, rw - 56, 92, draw::PANEL2, 12);
            draw::frame(rx + 28, y, rw - 56, 92, ok ? draw::OK : draw::ERR, 12, 1.8f);
            const char *badge = ok ? "OK" : "MISSING";
            float bw = draw::text_size(20, badge, true).x + 22;
            draw::rect(rx + rw - 42 - bw, y + 14, bw, 28, ok ? IM_COL32(36, 92, 70, 255) : IM_COL32(96, 34, 42, 255), 7);
            draw::text(rx + rw - 31 - bw, y + 17, 20, ok ? draw::OK : draw::ERR, badge, true);
            draw::text(rx + 42, y + 12, 26, draw::WHITE, name, true);
            draw::text_clip(rx + 42, y + 52, 20, ok ? draw::OK : draw::MUTED, path_hint, rw - 84);
        };
        ex_req_row(py0 + 76,  ok_key, "Switch 1 prod.keys",
                   ok_key ? (is_preview ? "sdmc:/switch/prod.keys" : ex_pr.keys_path) : "Place in sdmc:/switch/prod.keys");
        ex_req_row(py0 + 186, ok_ex,  "exFAT or 23.0.1 Folder",
                   ok_ex  ? (is_preview ? "sdmc:/switch/Speed7/exfat" : ex_pr.fw_path) : "Speed7/exfat/ (~5 MB) or NX2_23_0_1/");

        draw_wrapped(rx + 28, py0 + 300, 24, draw::WHITE,
            "Switch 2 (23.0.1 kaiHEN) only needs nx2-exfat-installer.nro on its FAT32 card.",
            rw - 56, 34, 3);

        g_nx2_primary_rect = {rx + 28, py0 + ph - 214, rw - 56, 94};
        draw_big_btn(g_nx2_primary_rect, ACT_CROSS, "Start exFAT Local AP", true, ok_key && ok_ex);
        g_nx2_help_rect = {rx + 28, py0 + ph - 102, rw - 56, 76};
        draw_big_btn(g_nx2_help_rect, ACT_TRIANGLE, "Explain This Step", false);

        if (is_preview) {
            Hint hints[] = {{ACT_TRIANGLE, "Explain"}, {ACT_CIRCLE, "Exit preview"}};
            draw_bottom(hints, 2);
        } else {
            Hint hints[] = {{ACT_CROSS, "Start Local AP"}, {ACT_TRIANGLE, "Explain"}};
            draw_bottom(hints, 2);
        }
        return;
    }

    // Active / Result / Error view
    draw::text(lx + 32, py0 + 24, 34, draw::TEXT, "Switch 2 exFAT Installer", true);
    if (is_preview) draw_nx2_preview_badge(lx, lw, py0, prev_idx, NX2_EXFAT_PREV_COUNT, pnames[prev_idx]);

    ImU32 scol = st.has_error ? draw::ERR : st.done_ok ? draw::OK : draw::ACCENT2;
    draw::rect(lx + 28, py0 + 76, lw - 56, 82, draw::PANEL2, 14);
    draw::frame(lx + 28, py0 + 76, lw - 56, 82, scol, 14, 2.0f);
    if (st.running && !st.done_ok) draw::spinner(lx + 62, py0 + 117, 15, scol);
    else draw::dl()->AddCircleFilled(ImVec2(lx + 62, py0 + 117), 11, scol, 20);
    draw::text_clip(lx + 96, py0 + 103, 26, scol, st.status, lw - 136, true);

    float cy = py0 + 174;
    if (st.ap_ssid[0]) {
        draw::rect(lx + 28, cy, lw - 56, 126, draw::PANEL2, 14);
        draw::frame(lx + 28, cy, lw - 56, 126, st.client_connected ? draw::OK : draw::ACCENT, 14, 2.0f);
        draw::text(lx + 52, cy + 16, 20, draw::MUTED, "LOCAL AP WI-FI (SSID)", true);
        draw::text(lx + 52, cy + 44, 36, draw::WHITE, st.ap_ssid, true);
        draw::text(lx + 420, cy + 16, 20, draw::MUTED, "PASSWORD", true);
        draw::text(lx + 420, cy + 44, 36, draw::ACCENT2, st.ap_pass, true);
        draw::text(lx + 770, cy + 16, 20, draw::MUTED, "HOST IP", true);
        draw::text(lx + 770, cy + 48, 30, draw::OK, st.ap_ip, true);
        cy += 142;
    }
    if (st.bytes_total > 0) {
        float pct = (float)st.bytes_done / (float)st.bytes_total;
        if (pct > 1.0f) pct = 1.0f;
        draw::rect(lx + 28, cy, lw - 56, 26, draw::PANEL2, 13);
        draw::rect(lx + 28, cy, (lw - 56) * pct, 26, draw::OK, 13);
        char pb[96];
        snprintf(pb, sizeof(pb), "%.2f / %.2f MB (%.1f%%)",
                 st.bytes_done / (1024.0 * 1024.0), st.bytes_total / (1024.0 * 1024.0), pct * 100.0f);
        draw::text(lx + 32, cy + 34, 22, draw::MUTED, pb, true);
        cy += 74;
    }

    static char ex_log[4096];
    if (is_preview) {
        snprintf(ex_log, sizeof(ex_log),
                 prev_idx == 1 ? "Verifying exFAT integrity (2 metas, 2 content NCAs, 5.04 MB)...\nChecking SHA-256: 2/2 NCAs (5.0 / 5.0 MB)...\n"
                 : prev_idx == 2 ? "exFAT package VALIDATED: 2 sub-metas + 2 content NCAs (5.04 MB) SHA-256 OK!\nLocal AP exFAT Server live on 192.168.0.1 (Speed7 / speed7ap)\n"
                 : prev_idx == 3 ? "ap-exfat: discovery reply sent to Switch 2\nap-exfat: Switch 2 handshake OK -> RDY0 sent\nnim: Switch 2 connected (192.168.0.2)\n"
                                 : "nim: Exit received (metas=2 files=2 bytes=5284823)\nTransfer OK! Confirm apply on Switch 2.\n");
    } else {
        nx2_get_log(ex_log, sizeof(ex_log));
    }
    draw::rect(lx + 28, cy, lw - 56, (py0 + ph - 24) - cy, IM_COL32(10, 16, 28, 255), 12);
    draw::frame(lx + 28, cy, lw - 56, (py0 + ph - 24) - cy, draw::LINE, 12, 1.2f);
    log_tail(lx + 42, cy + 16, lw - 84, ex_log, 5);

    draw::text(rx + 28, py0 + 24, 28, draw::ACCENT2, "ON SWITCH 2 (23.0.1)", true);
    if (st.done_ok) {
        float sy2 = py0 + 76;
        sy2 = draw_wrapped(rx + 28, sy2, 27, draw::OK, "Transfer complete!", rw - 56, 38, 2) + 18;
        draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "Press A on Switch 2 to flash the exFAT driver, then reboot Switch 2.", rw - 56, 38, 4);
    } else if (st.has_error) {
        draw_wrapped(rx + 28, py0 + 76, 27, draw::WHITE,
            "Copy prod.keys and either exfat/ (~5 MB) or NX2_23_0_1/ to your Switch 1 SD card, then press B to return.",
            rw - 56, 38, 6);
    } else {
        float sy2 = py0 + 74;
        sy2 = draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "1. Connect Switch 2 to the Speed7 Wi-Fi on the left (Auto IP & DNS).",
            rw - 56, 37, 3) + 18;
        sy2 = draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "2. Launch nx2-exfat-installer.nro under kaiHEN and press X (Install via LAN).",
            rw - 56, 37, 3) + 18;
        draw_wrapped(rx + 28, sy2, 27, draw::WHITE,
            "3. When Transfer OK! appears, press A on Switch 2 to apply and reboot.",
            rw - 56, 37, 3);
    }

    g_nx2_help_rect = {rx + 28, py0 + ph - 194, rw - 56, 76};
    draw_big_btn(g_nx2_help_rect, ACT_TRIANGLE, "Explain This Step", false);
    g_nx2_sec_rect = {rx + 28, py0 + ph - 102, rw - 56, 76};
    draw_big_btn(g_nx2_sec_rect, ACT_CIRCLE, st.running ? "Stop Local AP" : "Back", false);

    if (is_preview) {
        Hint hints[] = {{ACT_TRIANGLE, "Explain"}, {ACT_CIRCLE, "Exit preview"}};
        draw_bottom(hints, 2);
    } else {
        Hint hints[] = {{ACT_TRIANGLE, "Explain"}, {ACT_CIRCLE, st.running ? "Stop" : "Back"}};
        draw_bottom(hints, 2);
    }
}

void draw_nx2_exfat(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    (void)s; (void)u;
    if (g_nx2_exfat_preview >= 0) {
        Nx2Status mock = {};
        mock.mode = NX2_MODE_HOST_AP_EXFAT;
        if (g_nx2_exfat_preview == 1) {
            mock.running = true; mock.verifying = true;
            snprintf(mock.status, sizeof(mock.status), "Fast SHA-256 check on exFAT package (~5 MB)...");
        } else if (g_nx2_exfat_preview == 2) {
            mock.running = true;
            snprintf(mock.ap_ssid, sizeof(mock.ap_ssid), "Speed7");
            snprintf(mock.ap_pass, sizeof(mock.ap_pass), "speed7ap");
            snprintf(mock.ap_ip, sizeof(mock.ap_ip), "192.168.0.1");
            snprintf(mock.status, sizeof(mock.status), "Local AP Live - Connect Switch 2 & press [X] in exFAT Installer");
        } else if (g_nx2_exfat_preview == 3) {
            mock.running = true; mock.client_connected = true;
            snprintf(mock.ap_ssid, sizeof(mock.ap_ssid), "Speed7");
            snprintf(mock.ap_pass, sizeof(mock.ap_pass), "speed7ap");
            snprintf(mock.ap_ip, sizeof(mock.ap_ip), "192.168.0.1");
            mock.bytes_done = 3145728ULL; mock.bytes_total = 5284823ULL;
            snprintf(mock.status, sizeof(mock.status), "Switch 2 connected - streaming exFAT driver...");
        } else if (g_nx2_exfat_preview == 4) {
            mock.running = true; mock.client_connected = true; mock.done_ok = true;
            snprintf(mock.ap_ssid, sizeof(mock.ap_ssid), "Speed7");
            snprintf(mock.ap_pass, sizeof(mock.ap_pass), "speed7ap");
            snprintf(mock.ap_ip, sizeof(mock.ap_ip), "192.168.0.1");
            mock.bytes_done = 5284823ULL; mock.bytes_total = 5284823ULL;
            snprintf(mock.status, sizeof(mock.status), "Transfer OK! Press [A] on Switch 2 to apply & reboot.");
        }
        draw_nx2_exfat_view(mock, true, g_nx2_exfat_preview);
        return;
    }
    Nx2Status st;
    nx2_get_status(&st);
    if (st.mode != NX2_MODE_HOST_AP_EXFAT && st.mode != NX2_MODE_IDLE) memset(&st, 0, sizeof(st));
    draw_nx2_exfat_view(st, false, -1);
}
void draw_wizard(const Seed7AppSnapshot &s, const UsbCompositeStatus *u) {
    if (g_wiz_preview_idx >= 0) {
        draw_wizard_preview(g_wiz_preview_idx);
        return;
    }
    (void)s; (void)u;
    using namespace ldnui;

    static const char *labels[4] = {"1. Connect", "2. Inject", "3. Reconnect", "4. Send"};
    char sub0[28] = "", sub1[28] = "", sub2[28] = "", sub3[28] = "";
    if (local_ap_active() && local_ap_client_count() > 0) snprintf(sub0, sizeof(sub0), "connected");
    else if (local_ap_active()) snprintf(sub0, sizeof(sub0), "waiting");
    if (g_wiz_step == WIZ_INJECT) {
        if (ldn_route_injecting()) snprintf(sub1, sizeof(sub1), "%d/%d", ldn_route_chat_sent(), ldn_route_chat_total());
        else if (g_wiz_ldn_inject_sent && ldn_route_loader_sent()) snprintf(sub1, sizeof(sub1), "done");
        else if (ldn_route_joined()) snprintf(sub1, sizeof(sub1), "joined");
        else if (ldn_route_scanning()) snprintf(sub1, sizeof(sub1), "scanning");
    }
    if (g_wiz_step == WIZ_RECONNECT) {
        if (remote_js_busy()) snprintf(sub2, sizeof(sub2), "probing");
        else if (local_ap_active() && local_ap_client_count() > 0) snprintf(sub2, sizeof(sub2), "checking 9026");
        else snprintf(sub2, sizeof(sub2), "waiting");
    }
    if (g_wiz_step == WIZ_SEND && remote_js_have_loader())
        snprintf(sub3, sizeof(sub3), "%s", remote_js_loader_ip_str());

    const char *subs[4] = {sub0[0] ? sub0 : nullptr, sub1[0] ? sub1 : nullptr,
                           sub2[0] ? sub2 : nullptr, sub3[0] ? sub3 : nullptr};

    float sx = MARGIN, sw = W - 2 * MARGIN;
    float py0 = stepper_n(sx, CONTENT_Y, sw, 4, labels, subs, (int)g_wiz_step + 1) + 18;
    float ph = H - BOTTOM - py0 - 16;
    float lw = 1140, lx = MARGIN, rx = MARGIN + lw + COL_GAP, rw = W - MARGIN - rx;

    g_wiz_primary_rect = g_wiz_sec_rect = g_wiz_help_rect = Rect{};
    for (int i = 0; i < 12; i++) g_wiz_list_rects[i] = Rect{};

    // ---- Automatic state progression ----
    bool modals_clear = !g_disclaimer_modal && !g_airplane_modal && !g_explain_modal && g_menu == MENU_NONE;
    if (modals_clear) {
        if (g_wiz_step == WIZ_CONNECT) {
            if (is_wireless_enabled() && !g_wiz_ap_attempted &&
                !local_ap_active() && !local_ap_starting() && !ldn_route_active() && !ldn_route_stopping()) {
                g_wiz_ap_attempted = true;
                local_ap_start();
            }
        } else if (g_wiz_step == WIZ_INJECT && !ldn_over_foreign_title()) {
            if (!local_ap_active() && !local_ap_starting() && !ldn_route_stopping()) {
                if (!g_wiz_ldn_started && ticks_ms() >= g_wiz_ldn_next_scan) {
                    ldn_route_clear_join_error();
                    ldn_route_scan_async();
                    g_wiz_ldn_started = true;
                    g_wiz_ldn_next_scan = ticks_ms() + 3000;
                } else {
                    bool wiz_inj_done = g_wiz_ldn_inject_sent && ldn_route_loader_sent() &&
                                        !ldn_route_injecting() && ldn_route_chat_total() > 0 &&
                                        ldn_route_chat_sent() >= ldn_route_chat_total();
                    if (wiz_inj_done) {
                        if (g_wiz_ldn_done_at == 0) g_wiz_ldn_done_at = ticks_ms();
                        if (!g_wiz_ldn_auto_paused && ticks_ms() - g_wiz_ldn_done_at >= 1500) {
                            wiz_enter_reconnect();
                        }
                    } else if (ldn_route_joined() && !ldn_route_injecting() && !g_wiz_ldn_inject_sent) {
                        if (ldn_route_payload_lines() <= 0) ldn_rebuild_payloads();
                        if (ldn_route_payload_lines() > 0) {
                            g_wiz_ldn_inject_sent = true;
                            ldn_route_send_loader();
                        }
                    } else if (!ldn_route_joined() && !ldn_route_connected() && !ldn_route_scanning() && !ldn_route_join_failed()) {
                        if (g_wiz_ldn_join_sent && !ldn_route_active()) {
                            g_wiz_ldn_join_sent = false;
                            g_wiz_ldn_inject_sent = false;
                            ldn_route_clear_scan();
                            g_wiz_ldn_next_scan = ticks_ms() + 1500;
                        }
                        int nc = ldn_route_scan_count();
                        if (nc == 0 && ticks_ms() >= g_wiz_ldn_next_scan) {
                            ldn_route_scan_async();
                            g_wiz_ldn_next_scan = ticks_ms() + 2500;
                        } else if (nc > 0 && !g_wiz_ldn_join_sent) {
                            int jcount = 0, jidx = -1;
                            for (int i = 0; i < nc; i++) {
                                const LdnLobbyInfo *it = ldn_route_scan_item(i);
                                if (it && it->joinable) { jcount++; jidx = i; }
                            }
                            if (jcount == 1 && jidx >= 0) {
                                g_wiz_ldn_join_sent = true;
                                if (ldn_route_join(jidx) != 0) {
                                    g_wiz_ldn_join_sent = false;
                                    ldn_route_clear_scan();
                                    g_wiz_ldn_next_scan = ticks_ms() + 1500;
                                }
                            }
                        }
                    }
                }
            }
        } else if (g_wiz_step == WIZ_RECONNECT) {
            uint64_t now = ticks_ms();
            if (!ldn_route_stopping() && !ldn_route_active()) {
                if (!g_wiz_ap_restarted && !local_ap_active() && !local_ap_starting()) {
                    g_wiz_ap_restarted = true;
                    local_ap_start();
                }
            }
            if (local_ap_active()) {
                if (g_wiz_recon_ap_at == 0) g_wiz_recon_ap_at = now;
                if (local_ap_client_count() > 0) {
                    if (g_wiz_recon_cli_at == 0) g_wiz_recon_cli_at = now;
                    if (!remote_js_busy() && remote_js_loader_count() > 0) {
                        remote_js_select_loader(0);
                        wiz_enter_send();
                    } else if (!remote_js_busy() && !remote_js_have_loader() && now >= g_wiz_probe_next) {
                        g_wiz_probe_next = now + 350;
                        remote_js_scan();
                    }
                    if (!g_wiz_recon_auto_paused && !remote_js_have_loader() && (now - g_wiz_recon_cli_at >= 23000)) {
                        set_toast("Switch 2 not listening on :9026 - backed up to Step 2");
                        wiz_enter_inject();
                    }
                } else {
                    g_wiz_recon_cli_at = 0;
                    if (!g_wiz_recon_auto_paused && (now - g_wiz_recon_ap_at >= 25000)) {
                        set_toast("Switch 2 did not get IP - backed up to Step 1");
                        wiz_enter_connect();
                    }
                }
            } else if (remote_js_have_loader()) {
                wiz_enter_send();
            }
        } else if (g_wiz_step == WIZ_SEND) {
            if (!remote_js_busy() && local_ap_active() && local_ap_client_count() == 0) {
                set_toast("Lost connection to Switch 2 - returning to Step 3");
                wiz_enter_reconnect();
            }
        }
    }

    // ---- Draw Left Main Panel ----
    draw::panel(lx, py0, lw, ph);

    if (g_wiz_step == WIZ_CONNECT) {
        bool ap_on = local_ap_active();
        bool ap_boot = local_ap_starting();
        int cc = ap_on ? local_ap_client_count() : 0;
        char c0[32] = "";
        if (cc > 0) local_ap_client_ip_at(0, c0, sizeof(c0));

        draw::text(lx + 36, py0 + 28, 36, draw::TEXT, "Step 1: Connect Switch 2 to Hotspot", true);

        // Big Wi-Fi Credentials Box
        float bx = lx + 36, by = py0 + 92, bw = lw - 72, bh = 216;
        draw::rect(bx, by, bw, bh, draw::PANEL2, 18);
        draw::frame(bx, by, bw, bh, ap_on ? (cc > 0 ? draw::OK : draw::ACCENT) : draw::LINE, 18, 2.2f);

        draw::text(bx + 32, by + 24, 24, draw::MUTED, "WI-FI NAME (SSID)", true);
        draw::text(bx + 32, by + 56, 44, draw::WHITE, local_ap_ssid(), true);

        draw::text(bx + 470, by + 24, 24, draw::MUTED, "PASSWORD", true);
        draw::text(bx + 470, by + 56, 44, draw::ACCENT2, local_ap_pass(), true);

        draw::rect(bx + 32, by + 132, bw - 64, 1.5f, draw::LINE, 0);
        if (ap_boot) {
            draw::spinner(bx + 52, by + 174, 14, draw::ACCENT2);
            draw::text(bx + 82, by + 158, 28, draw::ACCENT2, "Starting Switch 1 Wi-Fi Hotspot...", true);
        } else if (ap_on && cc > 0) {
            char st[96];
            snprintf(st, sizeof(st), "Switch 2 Connected!  (IP: %s)", c0[0] ? c0 : "leased");
            draw::dl()->AddCircleFilled(ImVec2(bx + 48, by + 174), 10, draw::OK, 20);
            draw::text(bx + 74, by + 158, 30, draw::OK, st, true);
        } else if (ap_on) {
            draw::spinner(bx + 52, by + 174, 14, draw::ACCENT);
            draw::text(bx + 82, by + 158, 28, draw::TEXT, "Waiting for Switch 2 to join this Wi-Fi...", true);
        } else {
            draw::text(bx + 32, by + 158, 28, draw::ERR, "Hotspot is off. Press Y to start or restart.", true);
        }

        // Plain-English beginner steps
        float iy = by + bh + 32;
        draw::text(lx + 36, iy, 28, draw::ACCENT2, "What to do on Switch 2:", true);
        draw_wrapped(lx + 36, iy + 48, 26, draw::TEXT,
            "1. Connect Switch 2 to the Wi-Fi above (keep IP & DNS on Automatic).", lw - 72, 36, 2);
        draw_wrapped(lx + 36, iy + 114, 26, draw::TEXT,
            "2. Launch Civilization VII -> Multiplayer -> Local Wireless -> Create Game.", lw - 72, 36, 2);
        draw_wrapped(lx + 36, iy + 180, 26, draw::TEXT,
            "3. As soon as your Civ 7 lobby is open, press A on Switch 1 to inject.", lw - 72, 36, 2);

        // Right Action Panel
        draw::panel(rx, py0, rw, ph);
        draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Next Action", true);
        draw_wrapped(rx + 32, py0 + 76, 23, draw::MUTED,
            cc > 0 ? "Switch 2 is on the Hotspot! Open a Civ 7 Local Wireless lobby, then press A."
                   : "Connect Switch 2 first for the fastest boot, or press A once your Civ 7 lobby is open.",
            rw - 64, 32, 4);

        g_wiz_primary_rect = {rx + 32, py0 + 230, rw - 64, 96};
        draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Start Injection", true, cc > 0);

        g_wiz_sec_rect = {rx + 32, py0 + 346, rw - 64, 78};
        draw_big_btn(g_wiz_sec_rect, ACT_SQUARE, "Restart Hotspot", false);

        g_wiz_help_rect = {rx + 32, py0 + 444, rw - 64, 78};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

        Hint hints[] = {{ACT_CROSS, "Start Injection"}, {ACT_SQUARE, "Restart AP"}, {ACT_TRIANGLE, "Explain"}};
        draw_bottom(hints, 3);

    } else if (g_wiz_step == WIZ_INJECT) {
        draw::text(lx + 36, py0 + 28, 36, draw::TEXT, "Step 2: Inject Civ 7 Lobby", true);

        bool blocked = ldn_over_foreign_title();
        bool joined = ldn_route_joined();
        bool injecting = ldn_route_injecting();
        bool done = g_wiz_ldn_inject_sent && ldn_route_loader_sent() && !injecting &&
                    ldn_route_chat_total() > 0 && ldn_route_chat_sent() >= ldn_route_chat_total();
        bool failed = ldn_route_join_failed();
        bool no_payload = (joined && !injecting && !done && ldn_route_payload_lines() <= 0);
        int nc = ldn_route_scan_count();

        if (blocked) {
            draw_wrapped(lx + 36, py0 + 110, 30, draw::ERR,
                "Local Wireless (LDN) is unavailable while running over a game title. Please launch Speed7 from Album (Applet Mode).",
                lw - 72, 42, 4);
        } else if (no_payload) {
            draw::rect(lx + 36, py0 + 104, lw - 72, 220, IM_COL32(90, 36, 44, 255), 18);
            draw::frame(lx + 36, py0 + 104, lw - 72, 220, draw::ERR, 18, 2.2f);
            draw::text(lx + 64, py0 + 130, 34, draw::ERR, "No Civ7LDN Payload Found", true);
            draw_wrapped(lx + 64, py0 + 186, 26, draw::TEXT,
                "Place a Civ7LDN .Speed7 file (such as RemoteJSLoader) in sdmc:/switch/Speed7/, then press A to retry.",
                lw - 128, 36, 3);
        } else if (done) {
            draw::rect(lx + 36, py0 + 104, lw - 72, 220, IM_COL32(36, 92, 70, 255), 18);
            draw::frame(lx + 36, py0 + 104, lw - 72, 220, draw::OK, 18, 2.4f);
            draw::text(lx + 68, py0 + 136, 40, draw::OK, "Injection Complete!", true);
            draw_wrapped(lx + 68, py0 + 198, 28, draw::TEXT,
                g_wiz_ldn_auto_paused
                    ? "RemoteJSLoader is running on Switch 2. Press A to reconnect Hotspot and send payloads."
                    : "RemoteJSLoader is running on Switch 2. Switching back to Hotspot automatically...",
                lw - 136, 38, 3);
        } else if (injecting) {
            int sent = ldn_route_chat_sent();
            int tot = ldn_route_chat_total();
            if (tot < 1) tot = 1;
            float frac = (float)sent / (float)tot;
            if (frac > 1.0f) frac = 1.0f;
            draw::spinner(lx + 62, py0 + 138, 18, draw::ACCENT);
            draw::text(lx + 96, py0 + 118, 34, draw::TEXT, "Sending RemoteJSLoader to Civ 7...", true);
            float barx = lx + 36, bary = py0 + 210, barw = lw - 72, barh = 36;
            draw::rect(barx, bary, barw, barh, draw::PANEL2, 18);
            draw::rect(barx, bary, barw * frac, barh, draw::OK, 18);
            char pbuf[64];
            snprintf(pbuf, sizeof(pbuf), "Progress: %d / %d lines", sent, tot);
            draw::text(barx, bary + 52, 28, draw::MUTED, pbuf, true);
        } else if (failed) {
            draw::rect(lx + 36, py0 + 104, lw - 72, 200, IM_COL32(90, 36, 44, 255), 18);
            draw::frame(lx + 36, py0 + 104, lw - 72, 200, draw::ERR, 18, 2.2f);
            draw::text(lx + 64, py0 + 130, 34, draw::ERR, "Could not join the Civ 7 lobby", true);
            draw_wrapped(lx + 64, py0 + 184, 26, draw::TEXT, ldn_route_join_error(), lw - 128, 36, 3);
        } else if (joined || ldn_route_connected()) {
            draw::spinner(lx + 62, py0 + 138, 18, draw::ACCENT2);
            draw::text(lx + 96, py0 + 118, 34, draw::TEXT, joined ? "Lobby joined! Starting injection..." : "Connecting to Switch 2 lobby...", true);
            draw::text(lx + 36, py0 + 190, 26, draw::MUTED, ldn_route_status());
        } else if (nc > 1) {
            draw::text(lx + 36, py0 + 90, 28, draw::ACCENT2, "Multiple lobbies found - pick your Switch 2:", true);
            if (g_wiz_ldn_sel >= nc) g_wiz_ldn_sel = nc - 1;
            if (g_wiz_ldn_sel < 0) g_wiz_ldn_sel = 0;
            for (int i = 0; i < nc && i < 6; i++) {
                const LdnLobbyInfo *it = ldn_route_scan_item(i);
                if (!it) continue;
                Rect r{lx + 36, py0 + 144 + i * 92, lw - 72, 80};
                g_wiz_list_rects[i] = r;
                bool on = (i == g_wiz_ldn_sel);
                draw::rect(r.x, r.y, r.w, r.h, on ? draw::SEL : draw::PANEL2, 14);
                draw::frame(r.x, r.y, r.w, r.h, on ? draw::ACCENT : draw::LINE, 14, 2.0f);
                char line[128];
                snprintf(line, sizeof(line), "%s  (%u/%u players, ch %d)", it->ssid[0] ? it->ssid : "Civ 7 Lobby",
                         (unsigned)it->node_count, (unsigned)it->node_count_max, (int)it->channel);
                draw::text_clip(r.x + 24, r.y + 22, 28, draw::TEXT, line, r.w - 48, true);
            }
        } else {
            draw::spinner(lx + 62, py0 + 138, 18, draw::ACCENT);
            draw::text(lx + 96, py0 + 118, 34, draw::TEXT,
                       (local_ap_active() || local_ap_starting()) ? "Switching radio from Hotspot to Local Wireless..."
                                                                  : "Searching for your Civ 7 Local Wireless lobby...",
                       true);
            draw_wrapped(lx + 36, py0 + 200, 26, draw::MUTED,
                "Keep Switch 2 open on the Civ 7 Local Wireless lobby screen. Speed7 will automatically join and inject as soon as it appears.",
                lw - 72, 36, 3);
            draw::text(lx + 36, py0 + 324, 24, draw::MUTED, ldn_route_status());
        }

        // Right Action Panel
        draw::panel(rx, py0, rw, ph);
        draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Status & Controls", true);
        draw_wrapped(rx + 32, py0 + 76, 23, draw::MUTED,
            done ? "Injection succeeded! Moving to Step 3 to reconnect the Hotspot."
                 : "This step runs automatically. You only need to press a button if you want to retry or go back.",
            rw - 64, 32, 4);

        g_wiz_primary_rect = {rx + 32, py0 + 230, rw - 64, 96};
        if (done) draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Continue to Step 3", true, true);
        else if (failed) draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Retry Scan & Join", true);
        else if (nc > 1 && !joined) draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Join Selected", true);
        else draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Rescan Now", false);

        g_wiz_sec_rect = {rx + 32, py0 + 346, rw - 64, 78};
        draw_big_btn(g_wiz_sec_rect, ACT_CIRCLE, "Back to Step 1", false);

        g_wiz_help_rect = {rx + 32, py0 + 444, rw - 64, 78};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

        Hint hints[] = {{ACT_CROSS, done ? "Continue" : "Rescan / Join"}, {ACT_CIRCLE, "Back"}, {ACT_TRIANGLE, "Explain"}};
        draw_bottom(hints, 3);

    } else if (g_wiz_step == WIZ_RECONNECT) {
        draw::text(lx + 36, py0 + 28, 36, draw::TEXT, "Step 3: Reconnecting Switch 2", true);

        bool ldn_off = !ldn_route_active() && !ldn_route_stopping();
        bool ap_on = local_ap_active();
        int cc = ap_on ? local_ap_client_count() : 0;
        char c0[32] = "";
        if (cc > 0) local_ap_client_ip_at(0, c0, sizeof(c0));

        auto step_row = [&](float y, bool ok, bool active, const char *title, const char *detail) {
            draw::rect(lx + 36, y, lw - 72, 92, draw::PANEL2, 16);
            draw::frame(lx + 36, y, lw - 72, 92, ok ? draw::OK : (active ? draw::ACCENT : draw::LINE), 16, 2.0f);
            if (ok) draw::dl()->AddCircleFilled(ImVec2(lx + 72, y + 46), 12, draw::OK, 20);
            else if (active) draw::spinner(lx + 72, y + 46, 13, draw::ACCENT);
            else draw::dl()->AddCircle(ImVec2(lx + 72, y + 46), 11, draw::MUTED, 20, 2.2f);
            draw::text(lx + 104, y + 18, 28, ok ? draw::OK : draw::TEXT, title, true);
            draw::text_clip(lx + 104, y + 54, 22, draw::MUTED, detail, lw - 160);
        };

        step_row(py0 + 104, ldn_off, !ldn_off,
                 "1. Closing Local Wireless", ldn_off ? "Done" : "Releasing Wi-Fi radio...");
        char ap_det[96];
        snprintf(ap_det, sizeof(ap_det), ap_on ? "Broadcasting %s (%s)" : "Starting %s...", local_ap_ssid(), local_ap_ip_str());
        step_row(py0 + 212, ap_on, ldn_off && !ap_on, "2. Restarting Speed7 Hotspot", ap_det);

        char cli_det[96];
        if (cc > 0) snprintf(cli_det, sizeof(cli_det), "Switch 2 IP: %s", c0[0] ? c0 : "connected");
        else snprintf(cli_det, sizeof(cli_det), "Waiting for Switch 2 to auto-rejoin %s...", local_ap_ssid());
        step_row(py0 + 320, cc > 0, ap_on && cc == 0, "3. Switch 2 Reconnected", cli_det);

        uint64_t now_r = ticks_ms();
        uint64_t ap_wait = (ap_on && g_wiz_recon_ap_at > 0 && cc == 0) ? (now_r - g_wiz_recon_ap_at) : 0;
        uint64_t cli_wait = (cc > 0 && g_wiz_recon_cli_at > 0) ? (now_r - g_wiz_recon_cli_at) : 0;
        char probe_det[128];
        if (cc > 0 && cli_wait >= 18000 && !g_wiz_recon_auto_paused) {
            int rem = (int)((23000 - (cli_wait > 23000 ? 23000 : cli_wait) + 999) / 1000);
            snprintf(probe_det, sizeof(probe_det), "Not listening on :9026! Backing up to Step 2 in %ds...", rem);
        } else if (ap_wait >= 20000 && !g_wiz_recon_auto_paused) {
            int rem = (int)((25000 - (ap_wait > 25000 ? 25000 : ap_wait) + 999) / 1000);
            snprintf(probe_det, sizeof(probe_det), "No Switch 2 IP yet! Backing up to Step 1 in %ds...", rem);
        } else if (cc > 0) {
            snprintf(probe_det, sizeof(probe_det), "Probing Switch 2 directly every 0.35s — advances automatically.");
        } else {
            snprintf(probe_det, sizeof(probe_det), "Waiting for Switch 2 IP...");
        }
        step_row(py0 + 428, remote_js_have_loader(), cc > 0,
                 "4. Connecting to RemoteJSLoader (port 9026)", probe_det);

        draw::panel(rx, py0, rw, ph);
        draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Automatic Handoff", true);
        draw_wrapped(rx + 32, py0 + 76, 23, (cli_wait >= 18000 || ap_wait >= 20000) ? draw::ACCENT2 : draw::MUTED,
            (cli_wait >= 18000) ? "Switch 2 is connected but port 9026 is closed. Backing up to re-inject, or press Y to restart Hotspot."
            : (ap_wait >= 20000) ? "Switch 2 did not receive an IP yet. Backing up to Step 1, or press Y to restart Hotspot."
            : "No need to tap anything — Speed7 jumps straight to your payloads the moment port 9026 answers.",
            rw - 64, 32, 4);

        g_wiz_primary_rect = {rx + 32, py0 + 230, rw - 64, 88};
        draw_big_btn(g_wiz_primary_rect, ACT_SQUARE, "Restart Hotspot", false);

        g_wiz_sec_rect = {rx + 32, py0 + 338, rw - 64, 78};
        draw_big_btn(g_wiz_sec_rect, ACT_CIRCLE, "Back to Step 2", false);

        g_wiz_help_rect = {rx + 32, py0 + 436, rw - 64, 78};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

        Hint hints[] = {{ACT_SQUARE, "Restart AP"}, {ACT_CIRCLE, "Back"}, {ACT_TRIANGLE, "Explain"}};
        draw_bottom(hints, 3);

    } else {
        // ---- Step 4: WIZ_SEND ----
        RjsPhase rp = remote_js_phase();
        bool sending = (rp == RJS_SENDING) || remote_js_busy();
        bool done_banner = (rp == RJS_DONE && !sending && !g_wiz_send_ack);
        bool err_banner = (rp == RJS_ERROR && !sending);

        char hdr[96];
        snprintf(hdr, sizeof(hdr), "Step 4: Send Payload  (%s)", remote_js_loader_ip_str());
        draw::text(lx + 36, py0 + 28, 34, draw::TEXT, hdr, true);

        if (g_js_count <= 0) {
            draw_wrapped(lx + 36, py0 + 110, 28, draw::MUTED,
                "No .js or .Speed7 payload files found in sdmc:/switch/Speed7/.", lw - 72, 38, 3);
        } else {
            if (g_js_selected >= g_js_count) g_js_selected = g_js_count - 1;
            if (g_js_selected < 0) g_js_selected = 0;
            int vis = (int)((ph - 110) / 86);
            if (vis < 1) vis = 1;
            if (vis > 12) vis = 12;
            if (g_js_selected < g_wiz_js_scroll) g_wiz_js_scroll = g_js_selected;
            if (g_js_selected >= g_wiz_js_scroll + vis) g_wiz_js_scroll = g_js_selected - vis + 1;
            if (g_wiz_js_scroll < 0) g_wiz_js_scroll = 0;

            for (int k = 0; k < vis && (g_wiz_js_scroll + k) < g_js_count; k++) {
                int idx = g_wiz_js_scroll + k;
                Rect r{lx + 24, py0 + 88 + k * 86, lw - 48, 76};
                g_wiz_list_rects[k] = r;
                bool on = (idx == g_js_selected);
                draw::rect(r.x, r.y, r.w, r.h, on ? draw::SEL : draw::PANEL2, 14);
                draw::frame(r.x, r.y, r.w, r.h, on ? (idx == 0 ? draw::ACCENT2 : draw::ACCENT) : draw::LINE, 14, on ? 2.8f : 1.2f);
                char title[160];
                const char *tag = (idx == 0) ? "  [Top / Newest]" : (g_js_is_last[idx] ? "  [Last]" : "");
                snprintf(title, sizeof(title), "%s%s%s",
                         g_js_favs[idx] ? "* " : "",
                         g_js_names[idx],
                         tag);
                draw::text_clip(r.x + 22, r.y + (g_js_descs[idx][0] ? 10 : 22), 28, on ? draw::WHITE : draw::TEXT, title, r.w - 44, true);
                if (g_js_descs[idx][0])
                    draw::text_clip(r.x + 22, r.y + 44, 20, draw::MUTED, g_js_descs[idx], r.w - 44);
            }
        }

        // Right Action Panel
        draw::panel(rx, py0, rw, ph);
        if (sending) {
            draw::spinner(rx + 60, py0 + 72, 18, draw::ACCENT);
            draw::text(rx + 94, py0 + 52, 32, draw::TEXT, "Sending Payload...", true);
            draw_wrapped(rx + 32, py0 + 124, 24, draw::MUTED, remote_js_status(), rw - 64, 34, 4);
        } else if (done_banner) {
            draw::rect(rx + 28, py0 + 28, rw - 56, 176, IM_COL32(36, 92, 70, 255), 16);
            draw::frame(rx + 28, py0 + 28, rw - 56, 176, draw::OK, 16, 2.2f);
            draw::text(rx + 48, py0 + 48, 36, draw::OK, "Payload Sent!", true);
            draw_wrapped(rx + 48, py0 + 102, 23, draw::TEXT, remote_js_status(), rw - 96, 32, 3);

            g_wiz_primary_rect = {rx + 32, py0 + 230, rw - 64, 92};
            draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Send Another", true, true);
        } else if (err_banner) {
            draw::rect(rx + 28, py0 + 28, rw - 56, 176, IM_COL32(90, 36, 44, 255), 16);
            draw::frame(rx + 28, py0 + 28, rw - 56, 176, draw::ERR, 16, 2.2f);
            draw::text(rx + 48, py0 + 48, 34, draw::ERR, "Send Failed", true);
            draw_wrapped(rx + 48, py0 + 100, 23, draw::TEXT, remote_js_status(), rw - 96, 32, 3);

            g_wiz_primary_rect = {rx + 32, py0 + 230, rw - 64, 92};
            draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Retry Send", true);
        } else {
            draw::text(rx + 32, py0 + 28, 30, draw::TEXT, "Ready to Send", true);
            if (g_js_count > 0) {
                draw::text_clip(rx + 32, py0 + 76, 26, draw::ACCENT2, g_js_names[g_js_selected], rw - 64, true);
                draw_wrapped(rx + 32, py0 + 116, 22, draw::MUTED,
                    g_js_descs[g_js_selected][0] ? g_js_descs[g_js_selected] : "Press A to send this payload to Switch 2.",
                    rw - 64, 30, 3);
            }
            g_wiz_primary_rect = {rx + 32, py0 + 230, rw - 64, 96};
            draw_big_btn(g_wiz_primary_rect, ACT_CROSS, "Send Payload", true, true);
        }

        bool is_fav = (g_js_count > 0 && g_js_favs[g_js_selected]);
        g_wiz_sec_rect = {rx + 32, py0 + 346, rw - 64, 76};
        draw_big_btn(g_wiz_sec_rect, ACT_SQUARE, is_fav ? "Unfavorite" : "Favorite", false);

        g_wiz_help_rect = {rx + 32, py0 + 440, rw - 64, 76};
        draw_big_btn(g_wiz_help_rect, ACT_TRIANGLE, "Explain This Step", false);

        Hint hints[] = {{ACT_UP, "Pick"}, {ACT_CROSS, done_banner ? "Again" : "Send"}, {ACT_SQUARE, is_fav ? "Unfav" : "Fav"}, {ACT_CIRCLE, "Back"}};
        draw_bottom(hints, 4);
    }
}
/* Per-payload confirmation popup. If the .Speed7 at `name` carries a ---POPUP
 * body, store it and park the pending launch action; the caller bails and the
 * modal takes over. Returns true when the launch is intercepted. */
static bool launch_popup_gate(int action, const char *name) {
    if (!name || !name[0]) return false;
    char path[1024];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, name) >= (int)sizeof(path)) return false;
    Seed7Payload p;
    if (!seed7_parse_file(path, &p)) return false;
    bool has = p.popup[0] != '\0';
    if (has) {
        snprintf(g_launch_popup_text, sizeof(g_launch_popup_text), "%s", p.popup);
        snprintf(g_launch_popup_name, sizeof(g_launch_popup_name), "%s", name);
        g_launch_popup_pending = action;
        g_launch_popup_sel = 0;
    }
    seed7_free(&p);
    return has;
}

static void launch_popup_clear(void) {
    g_launch_popup_pending = PL_NONE;
    g_launch_popup_text[0] = '\0';
    g_launch_popup_name[0] = '\0';
    g_launch_popup_sel = 0;
}

void draw_launch_popup(void) {
    using namespace ldnui;
    scrim(210);
    float cw = 1180, ch = 720, cx = (W - cw) / 2, cy = (H - ch) / 2;
    draw::panel(cx, cy, cw, ch);
    draw::text(cx + 40, cy + 26, 32, draw::TEXT, "Confirm launch", true);
    draw::text_clip(cx + 40, cy + 72, 22, draw::MUTED, g_launch_popup_name, cw - 80);
    /* Split the popup on newlines and recognise the same markdown subset as
     * the help-doc reader so the file author can write `#`/`##`/`###` for
     * headings, `- ` for bullets, `---` for a rule, and plain text for body.
     * doc_style() gives the matching colour + font size, so headings land in
     * accent colours exactly like the readme viewer. */
    float ty = cy + 130;
    const char *p = g_launch_popup_text;
    while (*p) {
        const char *nl = p;
        while (*nl && *nl != '\n') nl++;
        char line[SEED7_POPUP_MAX];
        size_t ll = (size_t)(nl - p);
        if (ll >= sizeof(line)) ll = sizeof(line) - 1;
        memcpy(line, p, ll);
        line[ll] = '\0';
        /* Skip leading whitespace for kind detection but preserve the trimmed
         * text for rendering. */
        char *t = line;
        while (*t == ' ' || *t == '\t') t++;
        int kind = DK_BODY;
        const char *body = t;
        float bullet_x = 0;
        if (ll == 0) { ty += 20; p = *nl ? nl + 1 : nl; continue; }
        if (t[0] == '#' && t[1] == '#' && t[2] == '#' && t[3] == ' ') { kind = DK_H3; body = t + 4; }
        else if (t[0] == '#' && t[1] == '#' && t[2] == ' ') { kind = DK_H2; body = t + 3; }
        else if (t[0] == '#' && t[1] == ' ') { kind = DK_H1; body = t + 2; }
        else if ((t[0] == '-' || t[0] == '*' || t[0] == '+') && t[1] == ' ') {
            kind = DK_BULLET; body = t + 2; bullet_x = 30;
        } else if (t[0] == '-' && t[1] == '-' && t[2] == '-' && (t[3] == '\0' || t[3] == ' ')) {
            /* Horizontal rule */
            draw::rect(cx + 56, ty + 10, cw - 112, 2, draw::LINE, 0);
            ty += 28;
            p = *nl ? nl + 1 : nl;
            continue;
        }
        float fsize; bool bold; ImU32 col;
        doc_style(kind, &fsize, &bold, &col);
        /* Popup has less headroom than the full doc reader; scale body/bullet
         * down a touch so a 5-6 bullet popup fits without overflowing. */
        if (kind == DK_BODY || kind == DK_BULLET) fsize = 30;
        float adv = fsize * 1.34f;
        if (kind == DK_BULLET) {
            draw::rect(cx + 40 + bullet_x - 22, ty + fsize * 0.4f, 8, 8, draw::ACCENT, 4);
        }
        /* draw::text doesn't word-wrap, so use draw_wrapped for body/bullet
         * (which can overflow); headings stay as one line. */
        if (kind == DK_H1 || kind == DK_H2 || kind == DK_H3) {
            draw::text(cx + 40, ty, fsize, col, body, bold);
            ty += adv + 6;
        } else {
            draw_wrapped(cx + 40 + bullet_x, ty, fsize, col, body, cw - 80 - bullet_x, adv, 3);
            ty += adv;
        }
        p = *nl ? nl + 1 : nl;
    }
    float bw = (cw - 80 - 24) / 2, by = cy + ch - 108, bh = 76;
    g_launch_popup_rects[0] = action(cx + 40, by, bw, bh, ACT_CIRCLE, "Cancel",
                                     nullptr, false, g_launch_popup_sel == 0, true, false);
    g_launch_popup_rects[1] = action(cx + 40 + bw + 24, by, bw, bh, ACT_CROSS, "Confirm",
                                     nullptr, true, g_launch_popup_sel == 1, false, false);
    Hint hints[] = {{ACT_CROSS, "Confirm"}, {ACT_CIRCLE, "Cancel"}};
    draw_bottom(hints, 2);
}

/* Fire the actual launch deferred by launch_popup_gate(). Mirrors the three
 * send paths exactly as if the popup had not been in the way. */
void launch_popup_commit(void) {
    int action = g_launch_popup_pending;
    char name[160];
    snprintf(name, sizeof(name), "%s", g_launch_popup_name);
    launch_popup_clear();
    if (action == PL_USB) {
        if (!usb_link_ready(usb_composite_status())) { g_usb_modal = true; return; }
        app_request_start(name);
        set_toast("Starting in 5s - focus the target text field");
        g_overlay = OV_RUNNING;
    } else if (action == PL_JS) {
        /* Persist arm/confirm handling already happened before the popup gate;
         * the second A-press committed, so send directly. */
        remote_js_send(name);
    } else if (action == PL_ARTEMIS) {
        snprintf(g_seed_pushed, sizeof(g_seed_pushed), "%s", name);
        g_seed_send_at = ticks_ms();
        g_seed_done_ack = false;
        seedsow_upload_file_start(g_seed_pushed, g_seed_ip);
    }
}

void open_menu() {
    g_menu = MENU_ROOT;
    g_menu_sel = 0;
}

// Root menu rows (chiral-ftp style: a single list, some with a < value >).
enum { MI_AP_CH = 0, MI_DISCLAIMER, MI_TOOLS_INTRO, MI_LANG, MI_ABOUT, MI_HELP, MI_COUNT };

static void menu_cycle_ap_channel(int dir) {
    static const int kCh[3] = {1, 6, 11};
    int cur = settings_load_ap_channel();
    int idx = (cur == 6) ? 1 : (cur == 11) ? 2 : 0;
    idx = (idx + (dir < 0 ? 2 : 1)) % 3;
    settings_save_ap_channel(kCh[idx]);
    if (local_ap_active() || local_ap_starting())
        set_toast("Local AP channel set to %d (restart AP to apply)", kCh[idx]);
    else
        set_toast("Local AP channel set to %d (2.4 GHz)", kCh[idx]);
}

void draw_menu() {
    draw::rect(0, 0, W, H, IM_COL32(0, 0, 0, 180), 0);
    bool doc = (g_menu == MENU_DOC);
    float mw = doc ? (float)DOC_PANEL_W : 820, mh = doc ? (float)DOC_PANEL_H : 700;
    float mx = (W - mw) / 2, my = (H - mh) / 2;
    draw::panel(mx, my, mw, mh);
    g_menu_item_count = 0;

    if (g_menu == MENU_ROOT) {
        draw::text(mx + 40, my + 32, 42, draw::TEXT, "Speed7 Settings", true);
        char chv[24];
        snprintf(chv, sizeof(chv), "< Ch %d >", settings_load_ap_channel());
        const char *discv = settings_load_skip_disclaimer() ? "< Hidden >" : "< Shown >";
        const char *toolv = g_tools_intro_skip ? "< Hidden >" : "< Shown >";
        struct Row { const char *label; const char *value; const char *hint; };
        const Row rows[MI_COUNT] = {
            {"Local AP Channel", chv, "2.4 GHz Wi-Fi channel (1, 6, or 11) for Switch 1 Local AP."},
            {"Startup Disclaimer", discv, "Show the risk & agreement prompt when Speed7 launches."},
            {"Additional Tools Popup", toolv, "Show the Additional Tools popup on the first ZL/ZR press."},
            {"Language", "English", "Only English is available right now."},
            {"About Speed7", "", "What this app is and who it's for."},
            {"Help", "", "How to use Speed7."},
        };
        float ry = my + 98, rh = 62, rg = 8;
        for (int i = 0; i < MI_COUNT; i++) {
            g_menu_item_rects[g_menu_item_count++] = {mx + 40, ry, mw - 80, rh};
            bool on = i == g_menu_sel;
            draw::rect(mx + 40, ry, mw - 80, rh, on ? IM_COL32(33, 45, 72, 255) : draw::PANEL2, 14);
            draw::frame(mx + 40, ry, mw - 80, rh, on ? draw::ACCENT : draw::LINE, 14, on ? 2.0f : 1.2f);
            draw::text(mx + 68, ry + (rh - 30) / 2, 30, on ? draw::WHITE : draw::TEXT, rows[i].label, true);
            if (rows[i].value[0]) {
                ImVec2 vt = draw::text_size(28, rows[i].value, true);
                draw::text(mx + mw - 68 - vt.x, ry + (rh - vt.y) / 2, 28, draw::ACCENT2, rows[i].value, true);
            } else {
                draw::text(mx + mw - 68 - 14, ry + (rh - 28) / 2, 28, draw::MUTED, ">", true);
            }
            ry += rh + rg;
        }
        draw::text(mx + 40, my + mh - 104, 22, draw::MUTED, rows[g_menu_sel].hint, true);
    } else if (g_menu == MENU_ABOUT) {
        draw::text(mx + 40, my + 32, 40, draw::TEXT, "About Speed7", true);
        const char *lines[] = {
            "A Switch 1 homebrew for getting you as fast as possible",
            "from Stock SW2 to kaiHEN.",
            "And some other features that are nice to have.",
            "",
            "This is a LLM assisted build by StormPrompt.",
            "",
            "Credits:",
            "Fork of Herbrax's Seed7.",
            "Gezine, s8n, alula, JmpCallPoo, and many others.",
            "",
            "Unofficial and unaffiliated. Trademarks belong to their owners.",
            "",
            "Just a cherry on top of other people's incredible work.",
        };
        int nlines = (int)(sizeof(lines) / sizeof(lines[0]));
        for (int i = 0; i < nlines; i++) {
            draw::text_clip(mx + 40, my + 108 + i * 39, 24, draw::MUTED, lines[i], mw - 80, true);
        }
        float by = my + mh - 68;
        draw::button(mx + 40, by, 44, ACT_CIRCLE);
        draw::text(mx + 96, by + 7, 28, draw::TEXT, "Back", true);    } else if (g_menu == MENU_HELP) {
        draw::text(mx + 40, my + 32, 40, draw::TEXT, "Help", true);
        draw::text(mx + 40, my + 84, 22, draw::MUTED, "Pick a guide:", true);
        static const char *HELP_DESCS[4] = {
            "Set up Civ 7 LDN chat injection (CivSwitch).",
            "Send scripts to Civ 7's RemoteJSLoader over Wi-Fi.",
            "Push Artemis payloads to Seedsow over Wi-Fi.",
            "Point the Switch 2 at 90DNS so Nintendo can't nag you.",
        };
        float ry = my + 130, rh = 96, rg = 12;
        for (int i = 0; i < 4; i++) {
            g_menu_item_rects[g_menu_item_count++] = {mx + 40, ry, mw - 80, rh};
            bool on = (i == g_help_sel);
            draw::rect(mx + 40, ry, mw - 80, rh, on ? IM_COL32(33,45,72,255) : draw::PANEL2, 14);
            draw::frame(mx + 40, ry, mw - 80, rh, on ? draw::ACCENT : draw::LINE, 14, on ? 2.0f : 1.2f);
            draw::text(mx + 68, ry + 22, 30, on ? draw::WHITE : draw::TEXT, HELP_TITLES[i], true);
            draw::text(mx + 68, ry + 58, 22, draw::MUTED, HELP_DESCS[i], true);
            draw::text(mx + mw - 68 - 14, ry + (rh - 28) / 2, 28, on ? draw::ACCENT : draw::MUTED, ">", true);
            ry += rh + rg;
        }
    } else if (g_menu == MENU_DOC) {
        draw::text(mx + 40, my + 26, 32, draw::ACCENT2, HELP_TITLES[g_help_sel], true);
        draw::rect(mx + 40, my + 70, mw - 80, 2, draw::LINE, 0);
        float top = my + 90, bottom = my + mh - 44;
        if (g_doc_scroll < 0) g_doc_scroll = 0;
        // Deepest useful scroll: the start index that lands the last line at the
        // bottom, so Down stops at the end instead of scrolling into blank space.
        // Must use the SAME per-line height (pad + advance) as the render loop
        // below, or the last lines never reach the viewport.
        {
            float budget = bottom - top, used = 0; int ms = 0;
            for (int j = g_doc_count - 1; j >= 0; j--) {
                int k = g_doc_kind[j];
                float size; bool bold; ImU32 col; doc_style(k, &size, &bold, &col);
                float pad = (k == DK_H1) ? 16 : (k == DK_H2 || k == DK_H3) ? 12 : 0;
                float a = (k == DK_BLANK) ? 14 : (k == DK_RULE) ? 24 : size * 1.34f;
                used += pad + a;
                if (used > budget) { ms = j + 1; break; }
                ms = j;
            }
            if (g_doc_scroll > ms) g_doc_scroll = ms;
        }
        // Variable-height layout: lay lines out from the scroll index until the
        // next one would spill past the reading area.
        float y = top;
        int i = g_doc_scroll, last = g_doc_scroll;
        for (; i < g_doc_count; i++) {
            int kind = g_doc_kind[i];
            float size; bool bold; ImU32 col; doc_style(kind, &size, &bold, &col);
            float pad = (kind == DK_H1) ? 16 : (kind == DK_H2 || kind == DK_H3) ? 12 : 0;
            // Line advance tracks the font size so larger body/heading text never
            // overlaps (BLANK/RULE keep small fixed gaps).
            float adv = (kind == DK_BLANK) ? 14 : (kind == DK_RULE) ? 24 : size * 1.34f;
            if (y + pad + adv > bottom) break;
            y += pad;
            float tx = mx + 40 + g_doc_x[i];
            if (kind == DK_RULE) {
                draw::rect(mx + 56, y + 9, mw - 112, 2, draw::LINE, 0);
            } else if (kind != DK_BLANK) {
                if (g_doc_mark[i] == 1)
                    draw::rect(tx - 22, y + size * 0.4f, 8, 8, draw::ACCENT, 4);
                else if (g_doc_mark[i] == 2)
                    draw::rect(mx + 40 + g_doc_x[i] - 16, y + 2, 4, adv - 6, draw::GOLD, 2);
                draw::text(tx, y, size, col, g_doc_lines[i], bold);
            }
            y += adv;
            last = i;
        }
        // Scroll affordance: a track + thumb on the right edge.
        if (g_doc_count > 1) {
            float tkx = mx + mw - 26, tky = top, tkh = bottom - top;
            draw::rect(tkx, tky, 4, tkh, draw::LINE, 2);
            float frac = (float)(last - g_doc_scroll + 1) / (float)g_doc_count;
            if (frac > 1) frac = 1;
            float th = tkh * frac; if (th < 24) th = 24;
            float ty = tky + tkh * ((float)g_doc_scroll / (float)g_doc_count);
            if (ty + th > tky + tkh) ty = tky + tkh - th;
            draw::rect(tkx, ty, 4, th, draw::ACCENT, 2);
        }
        char pg[64];
        snprintf(pg, sizeof(pg), "%d-%d / %d", g_doc_scroll + 1, last + 1, g_doc_count > 0 ? g_doc_count : 1);
        draw::text(mx + mw - 64 - draw::text_size(20, pg).x, my + mh - 34, 20, draw::MUTED, pg);
    }
}

void set_tab(Tab t);

static void menu_activate(int item) {
    switch (item) {
        case MI_AP_CH: menu_cycle_ap_channel(1); break;
        case MI_DISCLAIMER: {
            bool skip = !settings_load_skip_disclaimer();
            settings_save_skip_disclaimer(skip);
            set_toast(skip ? "Startup Disclaimer hidden" : "Startup Disclaimer will show on launch");
            break;
        }
        case MI_TOOLS_INTRO: {
            bool skip = !g_tools_intro_skip;
            tools_intro_save_skip(skip);
            if (!skip) g_tools_intro_seen = false;
            set_toast(skip ? "Additional Tools Popup hidden" : "Additional Tools Popup will show on ZL/ZR");
            break;
        }
        case MI_LANG: set_toast("Only English is available right now"); break;
        case MI_ABOUT: g_menu = MENU_ABOUT; break;
        case MI_HELP: g_menu = MENU_HELP; g_help_sel = 0; break;
    }
}

void menu_input(Input &in) {
    if (g_menu == MENU_ROOT) {
        if (in.up) g_menu_sel = (g_menu_sel + MI_COUNT - 1) % MI_COUNT;
        if (in.down) g_menu_sel = (g_menu_sel + 1) % MI_COUNT;
        if (g_menu_sel == MI_AP_CH && in.left) menu_cycle_ap_channel(-1);
        if (g_menu_sel == MI_AP_CH && in.right) menu_cycle_ap_channel(1);
        if (g_menu_sel == MI_DISCLAIMER && (in.left || in.right)) menu_activate(MI_DISCLAIMER);
        if (g_menu_sel == MI_TOOLS_INTRO && (in.left || in.right)) menu_activate(MI_TOOLS_INTRO);
        if (in.a) menu_activate(g_menu_sel);
        if (in.b) g_menu = MENU_NONE;
        if (in.touch) {
            for (int i = 0; i < g_menu_item_count; i++)
                if (g_menu_item_rects[i].hit(in.tx, in.ty)) { g_menu_sel = i; menu_activate(i); break; }
        }
    } else if (g_menu == MENU_HELP) {
        if (in.up) g_help_sel = (g_help_sel + 3) % 4;
        if (in.down) g_help_sel = (g_help_sel + 1) % 4;
        if (in.a) { help_open_doc(g_help_sel); g_menu = MENU_DOC; }
        if (in.b) g_menu = MENU_ROOT;
        if (in.touch) {
            for (int i = 0; i < g_menu_item_count; i++)
                if (g_menu_item_rects[i].hit(in.tx, in.ty)) { g_help_sel = i; help_open_doc(i); g_menu = MENU_DOC; break; }
        }
    } else if (g_menu == MENU_DOC) {
        if (in.up) g_doc_scroll -= 3;
        if (in.down) g_doc_scroll += 3;
        if (g_doc_scroll < 0) g_doc_scroll = 0;
        if (in.b) g_menu = MENU_HELP;
    } else {  // MENU_ABOUT
        if (in.b) g_menu = MENU_ROOT;
    }
}

void set_tab(Tab t);

void start_selected() {
    if (g_count <= 0 || g_cursor < 0 || g_cursor >= g_count) return;
    if (g_entries[g_cursor].types & SEED7_TYPE_JS) {
        set_tab(TAB_JS);
        set_toast("Opened in Remote JS Loader - sent over Wi-Fi, not USB");
        return;
    }
    if (g_entries[g_cursor].types & SEED7_TYPE_ARTEMIS) {
        set_tab(TAB_ARTEMIS_LOADER);
        set_toast("Opened in Artemis Loader - sent over Wi-Fi, not USB");
        return;
    }
    if (launch_popup_gate(PL_USB, g_entries[g_cursor].name)) return;
    if (!usb_link_ready(usb_composite_status())) { g_usb_modal = true; return; }
    app_request_start(g_entries[g_cursor].name);
    set_toast("Starting in 5s - focus the target text field");
    g_overlay = OV_RUNNING;
}

void set_tab(Tab t) {
    if (t == g_tab) return;
    if (g_tab == TAB_LIVE) leave_live();
    if (g_tab == TAB_LDN) ldn_route_stop_async();
    if (g_tab == TAB_JS) {
        if (local_ap_active() || local_ap_starting()) local_ap_stop();
        g_js_wifi_banner = false;
        g_js_done_ack = true;
        if (remote_js_phase() == RJS_DONE && !remote_js_busy()) remote_js_reset();
    }
    if (g_tab == TAB_WIZARD) {
        if (local_ap_active() || local_ap_starting()) local_ap_stop();
        if (ldn_route_active() || ldn_route_scanning()) ldn_route_stop_async();
        g_explain_modal = false;
        g_wiz_preview_idx = -1;
    }
    if (g_tab == TAB_ARTEMIS_LOADER) g_seed_done_ack = true;
    if (g_tab == TAB_NX2_FW || g_tab == TAB_NX2_EXFAT) { nx2_stop(); g_explain_modal = false; g_nx2_fw_preview = -1; g_nx2_exfat_preview = -1; }
    g_tab = t;
    g_ldn_focus = COL_LIST;
    g_ldn_act = 0;
    g_js_focus = COL_LIST;
    g_js_act = 0;
    g_seed_focus = COL_LIST;
    g_seed_act = 0;
    g_ldn_modal = LM_NONE;
    g_ldn_pending_tab = -1;
    if (g_tab == TAB_WIZARD) {
        wiz_enter_connect();
        g_tools_intro_seen = false;
    }
    if (g_tab == TAB_JS) {
        g_js_wifi_banner = false;
        g_js_auto_scan = false;
        g_js_auto_paused = false;
        g_js_auto_next = 0;
        g_js_ap_client_since = 0;
        g_js_done_ack = true;
        if (remote_js_phase() == RJS_DONE && !remote_js_busy()) remote_js_reset();
    }
    if (g_tab == TAB_LIVE) enter_live();
    if (g_tab == TAB_LDN && appletGetAppletType() == AppletType_Application && !(g_pre_seen & 1u)) {
        g_pre_seen |= 1u; g_pre_modal = 1; g_pre_guide_doc = 0;
    }
}

// Switch tabs, but if we're inside a live lobby, ask before leaving it.
static void request_tab(Tab target) {
    if (g_tab == TAB_LDN && ldn_route_connected() && !ldn_route_join_failed()) {
        g_ldn_modal = LM_LEAVE;
        g_ldn_modal_sel = 0;
        g_ldn_pending_tab = (int)target;
    } else {
        set_tab(target);
    }
}

static const char *tab_name(Tab t) {
    switch (t) {
        case TAB_WIZARD:         return "SpeedUI";
        case TAB_LDN:            return "Civ 7 - LDN";
        case TAB_JS:             return "Civ 7 - RemoteJSLoader";
        case TAB_ARTEMIS_LOADER: return "Seedsow - Artemis";
        case TAB_SEND:           return "Scripts";
        case TAB_LIVE:           return "Live Input";
        case TAB_NX2_FW:         return "Switch 2 Firmware Updater";
        case TAB_NX2_EXFAT:      return "Switch 2 exFAT Installer";
    }
    return "SpeedUI";
}

static void cycle_tool(int dir) {
    static const Tab order[] = {
        TAB_WIZARD, TAB_LDN, TAB_JS, TAB_ARTEMIS_LOADER, TAB_SEND, TAB_LIVE, TAB_NX2_FW, TAB_NX2_EXFAT
    };
    static const int N = (int)(sizeof(order) / sizeof(order[0]));
    int cur = 0;
    for (int i = 0; i < N; i++) if (order[i] == g_tab) { cur = i; break; }
    Tab next = order[(cur + (dir > 0 ? 1 : N - 1)) % N];
    request_tab(next);
    if (g_tab == next) set_toast("%s", tab_name(next));
}


// Attempt a join and surface the outcome. ldn_route_join() returns 0 and moves to
// the "joining" view on success, but on failure (a full lobby, the guard, or an
// ldnConnect error such as 0xc2cb LocalCommunicationId mismatch) it only set a
// quiet status line -- so A/touch looked dead. Show the reason instead.
static void ldn_try_join(int idx) {
    if (ldn_route_join(idx) != 0) {
        const char *st = ldn_route_status();
        if (st && st[0]) set_toast("%s", st);
        else set_toast("Couldn't join lobby %c", (char)('A' + idx));
    }
}

// Returns true if the input was consumed by an LDN overlay/modal.
static bool ldn_capture_input(const Input &in) {
    if (g_tab != TAB_LDN) return false;

    // Leave-lobby confirmation. A (cross) = Leave, B (circle) = Stay, matching
    // the glyphs on the buttons; Left/Right just moves the cosmetic focus ring.
    if (g_ldn_modal == LM_LEAVE) {
        if (in.left || in.right) g_ldn_modal_sel ^= 1;
        bool leave = false, stay = false;
        if (in.a) leave = true;
        if (in.b) stay = true;
        if (in.touch) {
            if (g_ldn_modal_rects[0].hit(in.tx, in.ty)) stay = true;
            else if (g_ldn_modal_rects[1].hit(in.tx, in.ty)) leave = true;
        }
        if (leave) {
            int pend = g_ldn_pending_tab;
            g_ldn_modal = LM_NONE;
            g_ldn_pending_tab = -1;
            // set_tab tears LDN down on a worker; if we're not switching tabs
            // (pend < 0) do the async teardown ourselves so the UI stays live.
            if (pend >= 0 && pend != TAB_LDN) set_tab((Tab)pend);
            else ldn_route_leave_lobby_async();
        } else if (stay) {
            g_ldn_modal = LM_NONE;
            g_ldn_pending_tab = -1;
        }
        return true;
    }

    // Join-failed error card.
    if (ldn_route_join_failed()) {
        if (in.left || in.right) g_ldn_err_sel ^= 1;
        bool retry = false, back = false;
        if (in.a) retry = true;   // A = Try again
        if (in.b) back = true;    // B = Back to lobbies
        if (in.touch) {
            if (g_ldn_err_rects[0].hit(in.tx, in.ty)) retry = true;
            else if (g_ldn_err_rects[1].hit(in.tx, in.ty)) back = true;
        }
        if (retry) {
            int idx = g_ldn_selected;
            ldn_route_clear_join_error();
            ldn_route_join(idx);
            g_ldn_err_sel = 0;
        } else if (back) {
            ldn_route_clear_join_error();
            g_ldn_err_sel = 0;
        }
        return true;
    }

    // Busy states: scanning / joining / injecting -> only cancel (B) is live.
    if (ldn_route_scanning() || (ldn_route_connected() && !ldn_route_joined()) ||
        ldn_route_injecting()) {
        if (in.b || (in.touch && g_ldn_scan_rect.hit(in.tx, in.ty))) ldn_route_stop_async();
        return true;
    }
    return false;
}

void handle_input(const Input &in, const Seed7AppSnapshot &s) {
    (void)s;
    // USB-send overlays first.
    if (g_overlay == OV_RUNNING) {
        if (in.b) app_request_cancel();
        if (in.touch && g_cancel_rect.hit(in.tx, in.ty)) app_request_cancel();
        return;
    }
    if (g_overlay == OV_RESULT) {
        if (in.a || (in.touch && g_again_rect.hit(in.tx, in.ty))) {
            g_overlay = OV_NONE;
            refresh_entries(false);
            start_selected();
        } else if (in.b || (in.touch && g_back_rect.hit(in.tx, in.ty))) {
            g_overlay = OV_NONE;
            refresh_entries(false);
        }
        return;
    }

    // Modals swallow input first.
    if (g_disclaimer_modal) {
        if (in.y) g_disclaimer_dont_show = !g_disclaimer_dont_show;
        if (in.touch) {
            if (g_disc_chk_rect.hit(in.tx, in.ty)) {
                g_disclaimer_dont_show = !g_disclaimer_dont_show;
                return;
            }
            if (g_disc_btn_rects[0].hit(in.tx, in.ty)) { g_quit = true; return; }
            if (g_disc_btn_rects[1].hit(in.tx, in.ty)) {
                if (g_disclaimer_dont_show) settings_save_skip_disclaimer(true);
                g_disclaimer_modal = false;
                return;
            }
        }
        if (in.a) {
            if (g_disclaimer_dont_show) settings_save_skip_disclaimer(true);
            g_disclaimer_modal = false;
            return;
        }
        if (in.b) { g_quit = true; return; }
        return;
    }
    if (g_tools_intro_modal) {
        auto open_orig_tool = [&](int idx) {
            if (idx < 0 || idx >= 7) return;
            if (g_tools_intro_chk) tools_intro_save_skip(true);
            g_tools_intro_modal = false;
            Tab target = kOrigToolTabs[idx];
            request_tab(target);
            if (g_tab == target) set_toast("%s", tab_name(target));
        };
        if (in.left || in.right) {
            if (g_tools_intro_sel < 6) g_tools_intro_sel ^= 1;
            return;
        }
        if (in.up) {
            if (g_tools_intro_sel == 6) g_tools_intro_sel = 4;
            else if (g_tools_intro_sel >= 2) g_tools_intro_sel -= 2;
            else g_tools_intro_sel = 6;
            return;
        }
        if (in.down) {
            if (g_tools_intro_sel < 4) g_tools_intro_sel += 2;
            else if (g_tools_intro_sel < 6) g_tools_intro_sel = 6;
            else g_tools_intro_sel = 0;
            return;
        }
        if (in.a) {
            open_orig_tool(g_tools_intro_sel);
            return;
        }
        if (in.y) {
            g_tools_intro_chk = !g_tools_intro_chk;
            return;
        }
        if (in.touch) {
            if (g_tools_intro_chk_rect.hit(in.tx, in.ty)) {
                g_tools_intro_chk = !g_tools_intro_chk;
                return;
            }
            if (g_tools_intro_close_rect.hit(in.tx, in.ty)) {
                if (g_tools_intro_chk) tools_intro_save_skip(true);
                g_tools_intro_modal = false;
                if (!g_tools_intro_skip) g_tools_intro_seen = false;
                return;
            }
            for (int i = 0; i < 7; i++) {
                if (g_tools_intro_card_rects[i].hit(in.tx, in.ty)) {
                    g_tools_intro_sel = i;
                    open_orig_tool(i);
                    return;
                }
            }
            return;
        }
        if (in.zl || in.zr) {
            if (g_tools_intro_chk) tools_intro_save_skip(true);
            g_tools_intro_modal = false;
            cycle_tool(in.zr ? 1 : -1);
            return;
        }
        if (in.b) {
            if (g_tools_intro_chk) tools_intro_save_skip(true);
            g_tools_intro_modal = false;
            if (!g_tools_intro_skip) g_tools_intro_seen = false;
            return;
        }
        return;
    }
    if (g_explain_modal) {
        if (in.left || in.right || in.l || in.r) g_explain_page ^= 1;
        if (in.b || in.x || in.a) { g_explain_modal = false; return; }
        if (in.touch) {
            if (g_explain_tab_rects[0].hit(in.tx, in.ty)) { g_explain_page = 0; return; }
            if (g_explain_tab_rects[1].hit(in.tx, in.ty)) { g_explain_page = 1; return; }
            if (g_explain_close_rect.hit(in.tx, in.ty)) { g_explain_modal = false; return; }
        }
        return;
    }
    if (g_launch_popup_pending) {
        if (in.left || in.right) g_launch_popup_sel ^= 1;
        bool confirm = false, cancel = false;
        if (in.a) confirm = true;
        if (in.b) cancel = true;
        if (in.touch) {
            if (g_launch_popup_rects[0].hit(in.tx, in.ty)) cancel = true;
            else if (g_launch_popup_rects[1].hit(in.tx, in.ty)) confirm = true;
        }
        if (confirm) launch_popup_commit();
        else if (cancel) launch_popup_clear();
        return;
    }
    if (g_usb_modal) {
        // Close itself the moment the cable is actually ready, so the modal
        // tracks the task instead of needing a dismiss press that lands the
        // user back where they started.
        if (usb_link_ready(usb_composite_status()) || in.a || in.b || in.touch) g_usb_modal = false;
        return;
    }
    if (g_airplane_modal) {
        if (is_wireless_enabled() || in.a || in.b || in.touch) g_airplane_modal = false;
        return;
    }
    if (g_pre_modal) {
        if (in.zl || in.zr) { g_pre_modal = 0; cycle_tool(in.zr ? 1 : -1); return; }
        bool net = (g_pre_modal == 2 || g_pre_modal == 3);
        // Y jumps to the tool's guide; X (net popups) jumps to the 90DNS guide.
        if (in.y && g_pre_guide_doc >= 0) { open_help_doc(g_pre_guide_doc); g_menu = MENU_DOC; g_pre_modal = 0; return; }
        if (net && in.x) { open_help_doc(3); g_menu = MENU_DOC; g_pre_modal = 0; return; }
        if (in.touch) {
            if (g_pre_guide_btn.hit(in.tx, in.ty) && g_pre_guide_doc >= 0) { open_help_doc(g_pre_guide_doc); g_menu = MENU_DOC; g_pre_modal = 0; return; }
            if (net && g_pre_dns_btn.hit(in.tx, in.ty)) { open_help_doc(3); g_menu = MENU_DOC; g_pre_modal = 0; return; }
            g_pre_modal = 0; return;
        }
        if (in.a || in.b) g_pre_modal = 0;
        return;
    }

    // LDN overlays/modals swallow everything else.
    if (ldn_capture_input(in)) return;

    bool busy_lock = seedsow_busy() || nx2_is_running() ||
                     (g_tab == TAB_JS && remote_js_busy() && remote_js_phase() == RJS_SENDING) ||
                     (g_tab == TAB_WIZARD && g_wiz_preview_idx < 0 &&
                      (ldn_route_injecting() || (remote_js_busy() && remote_js_phase() == RJS_SENDING)));
    if (!busy_lock && (in.zl || in.zr)) {
        if (g_tab == TAB_WIZARD && g_wiz_preview_idx >= 0) g_wiz_preview_idx = -1;
        if (g_tab == TAB_WIZARD && !g_tools_intro_skip && !g_tools_intro_seen) {
            g_tools_intro_modal = true;
            g_tools_intro_sel = 0;
            g_tools_intro_chk = false;
            g_tools_intro_seen = true;
            return;
        }
        cycle_tool(in.zr ? 1 : -1);
        return;
    }

    // B is handled per-tab below so multi-step tools can step back cleanly.

    switch (g_tab) {
        case TAB_WIZARD: {
            if (g_wiz_preview_idx >= 0) {
                if (in.l) g_wiz_preview_idx = (g_wiz_preview_idx + WIZ_PREV_COUNT - 1) % WIZ_PREV_COUNT;
                else if (in.r) g_wiz_preview_idx = (g_wiz_preview_idx + 1) % WIZ_PREV_COUNT;
                else if (in.x || (in.touch && g_wiz_help_rect.hit(in.tx, in.ty))) {
                    g_explain_page = 0;
                    g_explain_modal = true;
                }
                else if (in.b) g_wiz_preview_idx = -1;
                break;
            }
            bool wiz_busy = ldn_route_injecting() || (remote_js_busy() && remote_js_phase() == RJS_SENDING);
            if (!wiz_busy && (in.l || in.r)) {
                g_wiz_preview_idx = in.r ? 0 : (WIZ_PREV_COUNT - 1);
                break;
            }
            if (in.x || (in.touch && g_wiz_help_rect.hit(in.tx, in.ty))) {
                g_explain_page = 0;
                g_explain_modal = true;
                break;
            }
            if (g_wiz_step == WIZ_CONNECT) {
                if (in.a || (in.touch && g_wiz_primary_rect.hit(in.tx, in.ty))) {
                    wiz_enter_inject();
                } else if (in.y || (in.touch && g_wiz_sec_rect.hit(in.tx, in.ty))) {
                    if (local_ap_active() || local_ap_starting()) local_ap_stop();
                    g_wiz_ap_attempted = false;
                    set_toast("Restarting Hotspot...");
                }
            } else if (g_wiz_step == WIZ_INJECT) {
                bool done = g_wiz_ldn_inject_sent && ldn_route_loader_sent() && !ldn_route_injecting() &&
                            ldn_route_chat_total() > 0 && ldn_route_chat_sent() >= ldn_route_chat_total();
                bool failed = ldn_route_join_failed();
                int nc = ldn_route_scan_count();
                if (in.b || (in.touch && g_wiz_sec_rect.hit(in.tx, in.ty))) {
                    wiz_enter_connect();
                } else if (nc > 1 && !ldn_route_joined()) {
                    if (in.up) g_wiz_ldn_sel = (g_wiz_ldn_sel + nc - 1) % nc;
                    if (in.down) g_wiz_ldn_sel = (g_wiz_ldn_sel + 1) % nc;
                    if (in.touch) {
                        for (int i = 0; i < nc && i < 6; i++)
                            if (g_wiz_list_rects[i].hit(in.tx, in.ty)) { g_wiz_ldn_sel = i; g_wiz_ldn_join_sent = true; ldn_route_join(i); break; }
                    }
                    if (in.a || (in.touch && g_wiz_primary_rect.hit(in.tx, in.ty))) {
                        g_wiz_ldn_join_sent = true;
                        ldn_route_join(g_wiz_ldn_sel);
                    }
                } else if (in.a || (in.touch && g_wiz_primary_rect.hit(in.tx, in.ty))) {
                    if (done) {
                        wiz_enter_reconnect();
                    } else if (failed || !ldn_route_scanning()) {
                        ldn_route_clear_join_error();
                        g_wiz_ldn_join_sent = false;
                        g_wiz_ldn_inject_sent = false;
                        ldn_route_clear_scan();
                        ldn_rebuild_payloads();
                        ldn_route_scan_async();
                        g_wiz_ldn_next_scan = ticks_ms() + 2500;
                    }
                }
            } else if (g_wiz_step == WIZ_RECONNECT) {
                if (in.b || (in.touch && g_wiz_sec_rect.hit(in.tx, in.ty))) {
                    wiz_enter_inject();
                } else if (in.y || (in.touch && g_wiz_primary_rect.hit(in.tx, in.ty))) {
                    if (local_ap_active() || local_ap_starting()) local_ap_stop();
                    g_wiz_ap_restarted = false;
                    g_wiz_recon_ap_at = 0;
                    g_wiz_recon_cli_at = 0;
                    set_toast("Restarting Hotspot...");
                } else if (in.a) {
                    g_wiz_recon_ap_at = ticks_ms();
                    if (g_wiz_recon_cli_at > 0) g_wiz_recon_cli_at = ticks_ms();
                    if (!remote_js_busy()) {
                        g_wiz_probe_next = ticks_ms() + 350;
                        remote_js_scan();
                    }
                }
            } else {
                // Step 4: WIZ_SEND
                RjsPhase rp = remote_js_phase();
                bool sending = (rp == RJS_SENDING) || remote_js_busy();
                if (sending) break;
                bool done_banner = (rp == RJS_DONE && !g_wiz_send_ack);
                if (in.b) {
                    wiz_enter_reconnect();
                    break;
                }
                if (g_js_count > 0) {
                    if (in.up) { g_js_selected = (g_js_selected + g_js_count - 1) % g_js_count; g_wiz_send_ack = true; }
                    if (in.down) { g_js_selected = (g_js_selected + 1) % g_js_count; g_wiz_send_ack = true; }
                    if (in.y || (in.touch && g_wiz_sec_rect.hit(in.tx, in.ty))) {
                        bool fav = settings_toggle_fav_js(g_js_names[g_js_selected]);
                        js_refresh_list();
                        set_toast(fav ? "Pinned to favorites" : "Removed from favorites");
                    }
                    if (in.touch) {
                        for (int k = 0; k < 12; k++) {
                            if (g_wiz_list_rects[k].hit(in.tx, in.ty)) {
                                int idx = g_wiz_js_scroll + k;
                                if (idx < g_js_count) { g_js_selected = idx; g_wiz_send_ack = true; }
                                break;
                            }
                        }
                    }
                    if (in.a || (in.touch && g_wiz_primary_rect.hit(in.tx, in.ty))) {
                        if (done_banner) {
                            g_wiz_send_ack = true;
                        } else {
                            g_wiz_send_ack = false;
                            remote_js_send(g_js_names[g_js_selected]);
                        }
                    }
                }
            }
            break;
        }
        case TAB_NX2_FW: {
            if (g_nx2_fw_preview >= 0) {
                if (in.l) g_nx2_fw_preview = (g_nx2_fw_preview + NX2_FW_PREV_COUNT - 1) % NX2_FW_PREV_COUNT;
                else if (in.r) g_nx2_fw_preview = (g_nx2_fw_preview + 1) % NX2_FW_PREV_COUNT;
                else if (in.x || (in.touch && g_nx2_help_rect.hit(in.tx, in.ty))) { g_explain_page = 0; g_explain_modal = true; }
                else if (in.b) g_nx2_fw_preview = -1;
                break;
            }
            if (in.x || (in.touch && g_nx2_help_rect.hit(in.tx, in.ty))) { g_explain_page = 0; g_explain_modal = true; break; }
            Nx2Status st;
            nx2_get_status(&st);
            if (!st.running && (in.l || in.r)) {
                g_nx2_fw_preview = in.r ? 0 : (NX2_FW_PREV_COUNT - 1);
                break;
            }
            if (!st.running && !st.done_ok && !st.has_error) {
                if (in.b) { set_tab(TAB_WIZARD); break; }
                if (in.up) nx2_select_preset(g_nx2_carrier_idx - 1);
                if (in.down) nx2_select_preset(g_nx2_carrier_idx + 1);
                if (in.y || (in.touch && g_nx2_sec_rect.hit(in.tx, in.ty))) nx2_prompt_custom_tid();
                if (in.a || (in.touch && g_nx2_primary_rect.hit(in.tx, in.ty))) nx2_start(NX2_MODE_HOST_LDN);
                if (in.touch) {
                    for (int i = 0; i < 4; i++)
                        if (g_nx2_preset_rects[i].hit(in.tx, in.ty)) { nx2_select_preset(i); break; }
                }
            } else {
                if (st.ready_to_trigger && (in.a || (in.touch && g_nx2_primary_rect.hit(in.tx, in.ty))))
                    nx2_trigger_update();
                else if (in.b || (in.touch && g_nx2_sec_rect.hit(in.tx, in.ty)))
                    nx2_stop();
            }
            break;
        }
        case TAB_NX2_EXFAT: {
            if (g_nx2_exfat_preview >= 0) {
                if (in.l) g_nx2_exfat_preview = (g_nx2_exfat_preview + NX2_EXFAT_PREV_COUNT - 1) % NX2_EXFAT_PREV_COUNT;
                else if (in.r) g_nx2_exfat_preview = (g_nx2_exfat_preview + 1) % NX2_EXFAT_PREV_COUNT;
                else if (in.x || (in.touch && g_nx2_help_rect.hit(in.tx, in.ty))) { g_explain_page = 0; g_explain_modal = true; }
                else if (in.b) g_nx2_exfat_preview = -1;
                break;
            }
            if (in.x || (in.touch && g_nx2_help_rect.hit(in.tx, in.ty))) { g_explain_page = 0; g_explain_modal = true; break; }
            Nx2Status st;
            nx2_get_status(&st);
            if (!st.running && (in.l || in.r)) {
                g_nx2_exfat_preview = in.r ? 0 : (NX2_EXFAT_PREV_COUNT - 1);
                break;
            }
            if (!st.running && !st.done_ok && !st.has_error) {
                if (in.b) { set_tab(TAB_WIZARD); break; }
                if (in.a || (in.touch && g_nx2_primary_rect.hit(in.tx, in.ty))) nx2_start(NX2_MODE_HOST_AP_EXFAT);
            } else {
                if (in.b || (in.touch && g_nx2_sec_rect.hit(in.tx, in.ty))) nx2_stop();
            }
            break;
        }
        case TAB_SEND:
            if (in.b) { set_tab(TAB_WIZARD); break; }
            if (g_count > 0) {
                if (in.up) g_cursor = (g_cursor + g_count - 1) % g_count, refresh_preview();
                if (in.down) g_cursor = (g_cursor + 1) % g_count, refresh_preview();
            }
            if (in.a && g_count > 0) start_selected();
            if (in.x) refresh_entries(false);
            if (in.touch) {
                for (int i = 0; i < g_count; i++)
                    if (g_row_rects[i].hit(in.tx, in.ty)) { g_cursor = i; refresh_preview(); }
                if (g_start_rect.hit(in.tx, in.ty) && g_count > 0) start_selected();
                if (g_refresh_rect.hit(in.tx, in.ty)) refresh_entries(false);
            }
            break;
        case TAB_LIVE:
            if (in.b) { set_tab(TAB_WIZARD); break; }
            if (in.touch_down) {
                for (int i = 0; i < g_live_key_count; i++)
                    if (g_live_keys[i].r.hit(in.tx, in.ty)) { live_key_press(i); break; }
            }
            if (in.touch_up) live_key_release();
            break;
        case TAB_LDN: {
            if (ldn_over_foreign_title()) { if (in.b) set_tab(TAB_WIZARD); break; }
            bool joined = ldn_route_joined();
            bool loader_sent = ldn_route_loader_sent();

            if (!joined) {
                // ---- STAGE 1: find / pick a lobby ----
                int nc = ldn_route_scan_count();
                if (nc <= 0) {
                    if (in.b) { set_tab(TAB_WIZARD); break; }
                    if (in.a || in.x || in.y || (in.touch && g_ldn_scan_rect.hit(in.tx, in.ty))) {
                        ldn_route_scan_async();
                        g_ldn_selected = 0;
                    }
                    break;
                }
                if (in.b) { ldn_route_clear_scan(); g_ldn_selected = 0; g_ldn_focus = COL_LIST; break; }
                if (g_ldn_selected >= nc) g_ldn_selected = nc - 1;
                if (g_ldn_selected < 0) g_ldn_selected = 0;
                if (g_ldn_focus == COL_LIST) {
                    if (in.up) g_ldn_selected = (g_ldn_selected + nc - 1) % nc;
                    if (in.down) g_ldn_selected = (g_ldn_selected + 1) % nc;
                    if (in.right) g_ldn_focus = COL_ACTIONS;
                } else {
                    if (in.left) g_ldn_focus = COL_LIST;
                }
                if (in.a) ldn_try_join(g_ldn_selected);
                if (in.x || in.y) { ldn_route_scan_async(); g_ldn_selected = 0; }
                if (in.touch) {
                    if (g_ldn_test_rect.hit(in.tx, in.ty)) {        // rescan chip
                        ldn_route_scan_async();
                        g_ldn_selected = 0;
                    } else if (g_ldn_send_rect.hit(in.tx, in.ty)) { // Join button
                        ldn_try_join(g_ldn_selected);
                    } else {
                        for (int i = 0; i < g_ldn_row_count; i++)
                            if (g_ldn_row_rects[i].hit(in.tx, in.ty)) {
                                g_ldn_selected = g_ldn_row_ent[i];
                                ldn_try_join(g_ldn_selected);
                                break;
                            }
                    }
                }
                break;
            }

            if (loader_sent) {
                // ---- STAGE 4: done ----  actions: Continue to JS / Inject again / Leave
                int na = 3;
                if (in.up) g_ldn_act = (g_ldn_act + na - 1) % na;
                if (in.down) g_ldn_act = (g_ldn_act + 1) % na;
                if (in.a) {
                    if (g_ldn_act == 0) { ldn_continue_to_ap(); }
                    else if (g_ldn_act == 1) ldn_route_send_loader();
                    else ldn_route_leave_lobby_async();
                }
                if (in.x) ldn_route_send_loader();
                if (in.b) ldn_route_leave_lobby_async();
                if (in.touch) {
                    if (g_ldn_act_rects[0].hit(in.tx, in.ty)) { ldn_continue_to_ap(); }
                    else if (g_ldn_act_rects[1].hit(in.tx, in.ty)) ldn_route_send_loader();
                    else if (g_ldn_act_rects[2].hit(in.tx, in.ty)) ldn_route_leave_lobby_async();
                }
                break;
            }

            // ---- STAGE 3: pick payload + inject ----
            int pc = g_ldn_pay_count;
            if (g_ldn_focus == COL_LIST) {
                if (pc > 0 && in.up) { g_ldn_pay_sel = (g_ldn_pay_sel + pc - 1) % pc; ldn_select_payload(g_ldn_pay_ent[g_ldn_pay_sel]); }
                if (pc > 0 && in.down) { g_ldn_pay_sel = (g_ldn_pay_sel + 1) % pc; ldn_select_payload(g_ldn_pay_ent[g_ldn_pay_sel]); }
                if (in.right) { g_ldn_focus = COL_ACTIONS; g_ldn_act = 0; }
                if (in.a && pc > 0) ldn_route_send_loader();
            } else {
                int na = 3;
                if (in.up) g_ldn_act = (g_ldn_act + na - 1) % na;
                if (in.down) g_ldn_act = (g_ldn_act + 1) % na;
                if (in.left) g_ldn_focus = COL_LIST;
                if (in.a) {
                    if (g_ldn_act == 0) ldn_route_send_loader();
                    else if (g_ldn_act == 1) ldn_prompt_test_chat();
                    else ldn_route_leave_lobby_async();
                }
            }
            if (in.x) ldn_prompt_test_chat();
            if (in.b) ldn_route_leave_lobby_async();
            if (in.touch) {
                if (g_ldn_send_rect.hit(in.tx, in.ty)) ldn_route_send_loader();
                else if (g_ldn_test_rect.hit(in.tx, in.ty)) ldn_prompt_test_chat();
                else if (g_ldn_act_rects[2].hit(in.tx, in.ty)) ldn_route_leave_lobby_async();
                else
                    for (int i = 0; i < g_ldn_pay_count; i++)
                        if (g_ldn_pay_rects[i].hit(in.tx, in.ty)) {
                            g_ldn_pay_sel = i;
                            ldn_select_payload(g_ldn_pay_ent[i]);
                            break;
                        }
            }
            break;
        }
        case TAB_JS: {
            // Manual IP must work in every state, including when a scan found
            // nothing: it used to sit after the finder's early-return, so +
            // did nothing there.
            if (in.x) { js_ask_ip(); break; }
            if (!remote_js_have_loader()) {
                // ---- STEP 1: the loader finder ----
                int fcount = remote_js_loader_count();
                int nact = 3;
                if (in.b) {
                    if (fcount > 0) { g_js_auto_paused = true; remote_js_reset(); g_js_focus = COL_ACTIONS; g_js_act = 0; }
                    else if (local_ap_active() || local_ap_starting()) { js_toggle_local_ap(); }
                    else set_tab(TAB_WIZARD);
                    break;
                }
                if (in.y) {
                    if (fcount > 0) {
                        g_js_auto_scan = false;
                        g_js_auto_paused = false;
                        if (!local_ap_active()) g_js_wifi_banner = true;
                        remote_js_scan();
                    } else if (local_ap_active() || local_ap_starting()) {
                        js_toggle_local_ap();
                    } else {
                        g_js_auto_scan = false;
                        g_js_wifi_banner = true;
                        remote_js_scan();
                    }
                    break;
                }
                if (fcount <= 0) g_js_focus = COL_ACTIONS;
                if (g_js_act >= nact) g_js_act = nact - 1;
                if (g_js_focus == COL_LIST) {
                    if (fcount > 0 && in.up) g_js_finder_sel = (g_js_finder_sel + fcount - 1) % fcount;
                    if (fcount > 0 && in.down) g_js_finder_sel = (g_js_finder_sel + 1) % fcount;
                    if (in.right) { g_js_focus = COL_ACTIONS; g_js_act = 0; }
                    if (in.a && fcount > 0) js_finder_act(0, fcount);
                } else {
                    if (in.up) g_js_act = (g_js_act + nact - 1) % nact;
                    if (in.down) g_js_act = (g_js_act + 1) % nact;
                    if (in.left && fcount > 0) g_js_focus = COL_LIST;
                    if (in.a) js_finder_act(g_js_act, fcount);
                }
                if (in.touch) {
                    if (g_js_rescan_rect.hit(in.tx, in.ty)) {
                        if (!local_ap_active()) g_js_wifi_banner = true;
                        remote_js_scan();
                    } else {
                        bool hit = false;
                        for (int i = 0; i < nact; i++)
                            if (g_js_act_rects[i].hit(in.tx, in.ty)) {
                                g_js_focus = COL_ACTIONS;
                                g_js_act = i;
                                js_finder_act(i, fcount);
                                hit = true;
                                break;
                            }
                        if (!hit)
                            for (int i = 0; i < fcount && i < 16; i++)
                                if (g_js_finder_rects[i].hit(in.tx, in.ty)) {
                                    g_js_focus = COL_LIST;
                                    g_js_finder_sel = i;
                                    js_finder_act(0, fcount);
                                    break;
                                }
                    }
                }
                break;
            }
            // The sending overlay is modal; the loader has no cancel path.
            if (remote_js_busy() && remote_js_phase() == RJS_SENDING) break;

            // ---- STEPS 2-4: pick a payload, send it ----
            int n = g_js_count;
            if (in.r && n > 0) { js_toggle_favorite(); g_js_done_ack = true; break; }
            if (g_js_focus == COL_LIST) {
                if (n > 0 && in.up) { g_js_selected = (g_js_selected + n - 1) % n; g_js_done_ack = true; }
                if (n > 0 && in.down) { g_js_selected = (g_js_selected + 1) % n; g_js_done_ack = true; }
                if (in.right && n > 0) g_js_focus = COL_ACTIONS;
                if (in.a && n > 0) js_send_selected();
            } else {
                if (in.left) g_js_focus = COL_LIST;
                if (in.a) js_send_selected();
            }
            if (in.b) { g_js_auto_paused = true; remote_js_reset(); g_js_focus = COL_ACTIONS; g_js_act = 0; break; }
            // Y drops the loader and looks again -- "Change loader" on the strip.
            if (in.y) { remote_js_reset(); remote_js_scan(); g_js_focus = COL_LIST; g_js_act = 0; }
            if (in.touch) {
                if (g_js_scan_rect.hit(in.tx, in.ty)) {
                    remote_js_reset();
                    remote_js_scan();
                    g_js_focus = COL_LIST;
                    g_js_act = 0;
                } else if (g_js_send_rect.hit(in.tx, in.ty)) {
                    g_js_focus = COL_ACTIONS;
                    js_send_selected();
                } else {
                    for (int i = 0; i < g_js_count; i++)
                        if (g_js_row_rects[i].hit(in.tx, in.ty)) {
                            g_js_focus = COL_LIST;
                            g_js_selected = i;
                            g_js_done_ack = true;
                            break;
                        }
                }
            }
            break;
        }
        case TAB_ARTEMIS_LOADER: {
            if (seedsow_busy()) break;        // the pushing overlay is modal
            if (in.x) { seed_ask_ip(); break; }
            if (!g_seed_connected) {
                if (in.b) { set_tab(TAB_WIZARD); break; }
                // ---- STEPS 1-2: find a console, connect to it ----
                int sn = seedsow_scan_count();
                int nact = sn > 0 ? 3 : 2;
                // Scanning is explicit (A on the Scan button or touch); X/Y
                // no longer trigger a scan.
                if (sn <= 0) g_seed_focus = COL_ACTIONS;
                if (g_seed_focus == COL_LIST) {
                    if (sn > 0 && in.up) g_seed_sel = (g_seed_sel + sn - 1) % sn;
                    if (sn > 0 && in.down) g_seed_sel = (g_seed_sel + 1) % sn;
                    if (in.right) { g_seed_focus = COL_ACTIONS; g_seed_act = 0; }
                    if (in.a && sn > 0) seed_finder_act(0, sn);
                } else {
                    if (in.up) g_seed_act = (g_seed_act + nact - 1) % nact;
                    if (in.down) g_seed_act = (g_seed_act + 1) % nact;
                    if (in.left && sn > 0) g_seed_focus = COL_LIST;
                    if (in.a) seed_finder_act(g_seed_act, sn);
                }
                if (in.touch) {
                    if (g_seed_rescan_rect.hit(in.tx, in.ty)) {
                        seedsow_scan_start();
                    } else {
                        bool hit = false;
                        for (int i = 0; i < nact; i++)
                            if (g_seed_act_rects[i].hit(in.tx, in.ty)) {
                                g_seed_focus = COL_ACTIONS;
                                g_seed_act = i;
                                seed_finder_act(i, sn);
                                hit = true;
                                break;
                            }
                        if (!hit)
                            for (int i = 0; i < sn && i < 16; i++)
                                if (g_seed_rects[i].hit(in.tx, in.ty)) {
                                    g_seed_focus = COL_LIST;
                                    g_seed_sel = i;
                                    seed_finder_act(0, sn);
                                    break;
                                }
                    }
                }
                break;
            }
            // ---- STEPS 3-4: pick a payload, push it ----
            if (in.b || in.y) { seed_change_loader(); break; }
            int pc = g_seed_payload_count;
            if (g_seed_focus == COL_LIST) {
                if (pc > 0 && in.up) { g_seed_list_sel = (g_seed_list_sel + pc - 1) % pc; g_seed_done_ack = true; }
                if (pc > 0 && in.down) { g_seed_list_sel = (g_seed_list_sel + 1) % pc; g_seed_done_ack = true; }
                if (in.right) { g_seed_focus = COL_ACTIONS; g_seed_act = 0; }
                if (in.a && pc > 0) seed_push_selected();
            } else {
                if (in.left) g_seed_focus = COL_LIST;
                if (in.a) seed_push_selected();
            }
            if (in.touch) {
                // Touching a payload row only selects it; the push needs the
                // big button, so a stray tap can't write the Seedsow save.
                if (g_seed_change_rect.hit(in.tx, in.ty)) {
                    seed_change_loader();
                } else if (g_seed_act_rects[0].hit(in.tx, in.ty)) {
                    g_seed_focus = COL_ACTIONS;
                    seed_push_selected();
                } else {
                    for (int i = 0; i < pc && i < 16; i++)
                        if (g_seed_rects[i].hit(in.tx, in.ty)) {
                            g_seed_focus = COL_LIST;
                            g_seed_list_sel = i;
                            g_seed_done_ack = true;
                            break;
                        }
                }
            }
            break;
        }
    }
}

}  // namespace

extern "C" void chiral_imgui_check_failed(const char *expr, const char *file, int line) {
    fprintf(stderr, "ImGui check failed: %s (%s:%d)\n", expr, file, line);
}

extern "C" int seed7_ui_run(void) {
    if (!gfx_init()) {
        gfx_shutdown();
        return 1;
    }
    refresh_entries(true);
    g_tab = TAB_WIZARD;
    wiz_enter_connect();
    g_tools_intro_skip = tools_intro_load_skip();
    g_tools_intro_seen = false;
    g_disclaimer_modal = !settings_load_skip_disclaimer();
    g_disclaimer_dont_show = false;
    g_airplane_modal = !is_wireless_enabled();

    while (!g_quit) {
        if (!appletMainLoop()) {
            g_quit = true;
            break;
        }
        unsigned short new_port;
        if (app_take_restart(&new_port)) {
            httpd_stop();
            httpd_start(new_port);
            set_toast("Web server on port %u", (unsigned)new_port);
        }

        if (app_take_update()) {
            frame_begin();
            draw::rect(0, 0, W, H, draw::BG, 0);
            ImVec2 ts = draw::text_size(42, "Applying update...", true);
            draw::text((W - ts.x) / 2, (H - ts.y) / 2, 42, draw::TEXT, "Applying update...", true);
            frame_end();
            for (int i = 0; i < 90; i++) svcSleepThread(10000000ull);
            httpd_stop();
            char err[192] = {0};
            if (update_apply(err, sizeof(err))) {
                g_quit = true;
                break;
            }
            set_toast("Update failed: %s", err);
            httpd_start(httpd_port());
        }

        // Refresh the IP every 3s regardless of httpd: nifm stays up the whole
        // session, and after an LDN teardown the web server is briefly down
        // while Wi-Fi reconnects -- gating on httpd meant the IP (and the
        // "Wi-Fi back" state the RemoteJS banner keys off) never updated until
        // something else restarted httpd, so the banner stuck on forever.
        static uint64_t last_ip_refresh = 0;
        if (ticks_ms() - last_ip_refresh > 3000) {
            char ip[64];
            local_ip(ip, sizeof(ip));
            app_set_ip(ip);
            last_ip_refresh = ticks_ms();
        }

        Seed7AppSnapshot s;
        app_snapshot(&s);
        const UsbCompositeStatus *u = usb_composite_status();

        if (s.running && g_overlay != OV_RUNNING) g_overlay = OV_RUNNING;
        if (g_overlay == OV_RUNNING && !s.running && s.finished) g_overlay = OV_RESULT;
        if (ticks_ms() - g_last_refresh > 2000 && g_overlay == OV_NONE) refresh_entries(false);

        Input in = poll_input();
        if (carry_enabled()) {
            in.up = in.down = in.left = in.right = false;
            in.a = in.b = in.x = in.y = false;
            in.l = in.r = in.zl = in.zr = false;
            in.minus = false;
        }
        // Minus toggles the app menu. Placed after the carry mask so that while
        // Joy-Con pass-through is on, Minus goes to the Switch 2 instead.
        if (!g_disclaimer_modal && in.minus) {
            if (g_menu == MENU_NONE) open_menu();
            else g_menu = MENU_NONE;
            in.minus = false;
        }
        static bool g_plus_consumed = false;
        if (g_menu != MENU_NONE) {
            g_plus_start = 0;
            g_plus_consumed = false;
            menu_input(in);
        } else {
            if (in.plus_held) {
                if (g_plus_start == 0 && !g_plus_consumed) {
                    g_plus_start = ticks_ms();
                } else if (g_plus_start != 0 && ticks_ms() - g_plus_start >= 2000) {
                    g_plus_start = 0;
                    g_plus_consumed = true;
                    if (s.running) app_request_cancel();
                    g_quit = true;
                }
            } else {
                if (g_plus_start != 0 && !g_plus_consumed) {
                    g_pre_modal = 0;
                    g_usb_modal = false;
                    g_launch_popup_pending = PL_NONE;
                    g_ldn_modal = LM_NONE;
                    g_explain_modal = false;
                    g_tools_intro_modal = false;
                    g_wiz_preview_idx = -1;
                    g_nx2_fw_preview = -1;
                    g_nx2_exfat_preview = -1;
                    if (g_tab != TAB_WIZARD && g_overlay != OV_RUNNING) set_tab(TAB_WIZARD);
                }
                g_plus_start = 0;
                g_plus_consumed = false;
            }
            handle_input(in, s);
        }

        frame_begin();
        draw::rect(0, 0, W, H, draw::BG, 0);
        draw_top(s, u);
        switch (g_tab) {
            case TAB_WIZARD: draw_wizard(s, u); break;
            case TAB_SEND: draw_send(s, u); break;
            case TAB_LIVE: draw_live(s, u); break;
            case TAB_LDN: draw_ldn(s, u); break;
            case TAB_JS: draw_js(s, u); break;
            case TAB_ARTEMIS_LOADER: draw_artemis_loader(s, u); break;
            case TAB_NX2_FW: draw_nx2_fw(s, u); break;
            case TAB_NX2_EXFAT: draw_nx2_exfat(s, u); break;
        }
        if (g_overlay == OV_RUNNING) draw_running(s);
        else if (g_overlay == OV_RESULT) draw_result(s);
        if (g_menu != MENU_NONE) draw_menu();
        if (g_usb_modal) draw_usb_modal(u);
        if (g_airplane_modal) draw_airplane_modal();
        if (g_pre_modal) draw_pre_modal(s);
        if (g_launch_popup_pending) draw_launch_popup();
        if (g_explain_modal) draw_explain_modal();
        if (g_tools_intro_modal) draw_tools_intro_modal();
        if (g_disclaimer_modal) draw_disclaimer_modal();
        draw_toast();
        frame_end();
        svcSleepThread(16000000ull);
    }

    // Graceful shutdown (chiral-ftp style): returning from main hands control
    // to libnx, which runs userAppExit and tears down the socket driver. Any
    // thread still holding a socket or USB handle at that point makes the
    // process fall over on the way out instead of returning to hbmenu. So ask
    // the web server to stop, then keep the applet pumped and the frame
    // repainting while it actually comes down -- bounded, then exit anyway.
    app_exit_trace("ui: closing");
    // Ask every network thread to come down (all non-blocking: they set a
    // stop flag and shut down their sockets so a parked accept()/recv()
    // returns). ldn_route_shutdown() joins the LDN worker, which honours
    // its stop flag within ~100ms, so it is quick when idle.
    ldn_route_shutdown();
    // Join the on-demand worker threads too. These are spawned when you use the
    // JS loader / Artemis / Seedsow tabs; if one is still finishing when we exit,
    // a detached thread would outlive the process and corrupt the heap that
    // hbloader hands to the next launch -- the reopen crash. Now they are joined.
    remote_js_shutdown();
    seedsow_stop();
    nx2_stop();
    local_ap_shutdown();
    httpd_request_stop();
    temp_ftp_stop();
    // Keep the applet pumped and the frame repainting while they actually
    // go down -- by the clock, bounded, then exit anyway. socketExit() in
    // userAppExit must not run while any of these still hold a socket.
    for (uint64_t until = ticks_ms() + 4000; ticks_ms() < until; ) {
        if (!httpd_running() && !temp_ftp_running()) break;
        if (!appletMainLoop()) break;
        frame_begin();
        draw::rect(0, 0, W, H, draw::BG, 0);
        ImVec2 cts = draw::text_size(42, "Closing...", true);
        draw::text((W - cts.x) / 2, (H - cts.y) / 2, 42, draw::TEXT, "Closing...", true);
        frame_end();
        svcSleepThread(40000000ull);
    }
    app_exit_trace("ui: after wait httpd=%d ftp=%d", httpd_running(), temp_ftp_running());
    httpd_stop();
    app_exit_trace("ui: httpd stopped");
    // Cancels any running payload (which now releases held keys), drains the
    // USB endpoints and exits the gadget, then joins the worker thread.
    usb_worker_stop();
    app_exit_trace("ui: worker stopped");
    gfx_shutdown();
    app_exit_trace("ui: gfx shutdown");
    return 0;
}
