/* zf-shutter — native v4 Fenestra 1.0 shutter-count page for Nikon Zf C3.01.
 *
 * Single EL1 resident module (no EL0 loader, no embedded companion blob):
 *   - fenestra_native_entry resolves rtos.task.* / rtos.memory.*, allocates a
 *     16 KiB stack and starts one owned RTOS task, then returns to Core.
 *   - The task reads the camera's two release counters through the stock
 *     CaptureData getter (0x40e89f84):
 *       ID 0x4805 = total shutter releases (EXIF MakerNote 0x00A7 ShutterCount)
 *       ID 0x4804 = mechanical shutter releases
 *     Electronic = total - mechanical (computed, shown invalid if either side
 *     is invalid or mechanical > total).
 *   - The task publishes one WonderLantern page ("zf shutter count") with three
 *     rows: Total / Mechanical / Electronic.  Each row is an ACTION control:
 *     pressing OK re-reads the counters immediately; a 1 s poll refreshes them.
 *
 * Zf C3.01 stock firmware addresses only.  No firmware writes, no property
 * setters, no card files.
 */
#include <stdint.h>
#include <stddef.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"

#define PTR(a) ((void *)(uintptr_t)(a))
#define FN(a,t) ((t)(uintptr_t)(a))
typedef uint32_t (*CaptureDataGet)(uint32_t);

/* Zf C3.01 CaptureDataControl getter (CaptureDataControl.c): looks up the
 * (group<<8)|index cell and returns its u32 value (0 when unknown). */
#define FN_CAPTURE_DATA_GET    0x40e89f84u
#define CAPDATA_SHUTTER_TOTAL  0x4805u /* EXIF MakerNote 0x00A7 ShutterCount */
#define CAPDATA_SHUTTER_MECH   0x4804u /* mechanical release counter */
#define CAPDATA_INVALID        0x80000000u
#define CAPDATA_MAX            100000000u

typedef struct {
    uint32_t total, mech;      /* last accepted values */
    uint32_t total_ok, mech_ok;
    uint32_t ui_pending, ui_error;
} ShutterState;
static ShutterState g_state;

enum { UI_ROOT=1u<<0, UI_TOTAL=1u<<1, UI_MECH=1u<<2, UI_ELEC=1u<<3 };

#define TASK_PERIOD_TICKS 10u   /* 10 ms task delay */
#define POLL_TICKS        100u  /* 1 s between counter reads */
#define TASK_STACK_BYTES  16384u

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static void *(*g_alloc)(uint32_t, uint32_t);
static void (*g_free)(void *);
static volatile uint32_t g_stop;
static FxUiControl g_ctrl;

static uint32_t put_str(char *d, uint32_t n, uint32_t cap, const char *s) {
    while (*s && n + 1u < cap) d[n++] = *s++;
    d[n] = 0;
    return n;
}
static uint32_t put_u32(char *d, uint32_t n, uint32_t cap, uint32_t v) {
    char tmp[12];
    uint32_t k = 0u;
    if (v == 0u) tmp[k++] = '0';
    while (v > 0u && k < sizeof(tmp)) { tmp[k++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (k > 0u && n + 1u < cap) d[n++] = tmp[--k];
    d[n] = 0;
    return n;
}

static uint32_t cam_get(uint32_t id) {
    return FN(FN_CAPTURE_DATA_GET, CaptureDataGet)(id);
}

static void refresh_counts(void) {
    ShutterState *s = &g_state;
    uint32_t t = cam_get(CAPDATA_SHUTTER_TOTAL);
    uint32_t c = cam_get(CAPDATA_SHUTTER_MECH);
    s->total_ok = (t != CAPDATA_INVALID && t < CAPDATA_MAX) ? 1u : 0u;
    s->mech_ok = (c != CAPDATA_INVALID && c < CAPDATA_MAX) ? 1u : 0u;
    if (s->total_ok) s->total = t;
    if (s->mech_ok) s->mech = c;
}

static void ctrl_zero(FxUiControl *c) {
    uint8_t *p = (uint8_t *)c;
    for (uint32_t i = 0u; i < sizeof(*c); ++i) p[i] = 0;
}
static void ctrl_text(char *d, const char *s) {
    uint32_t i = 0u;
    while (i < 127u && s[i]) { d[i] = s[i]; ++i; }
    d[i] = 0;
}
static void format_value(char *out, uint32_t cap, uint32_t value, uint32_t ok) {
    if (ok) (void)put_u32(out, 0u, cap, value);
    else (void)put_str(out, 0u, cap, "n/a");
}

static FxResult put_control(uint32_t bit) {
    FxUiControl *c = &g_ctrl;
    ShutterState *s = &g_state;
    char buf[24];
    ctrl_zero(c);
    c->abi = FX_UI_CONTROL_ABI;
    c->bytes = (uint32_t)sizeof(*c);
    c->flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    if (bit == UI_ROOT) {
        c->id = 1u;
        c->kind = FX_UI_PAGE;
        c->flags |= FX_UI_ROOT;
        ctrl_text(c->label, "zf shutter count");
        return fx_native_ui_put(g_api, c);
    }
    c->parent = 1u;
    if (bit == UI_TOTAL) {
        c->id = 2u;
        c->kind = FX_UI_ACTION;
        ctrl_text(c->label, "Total");
        format_value(buf, sizeof(buf), s->total, s->total_ok);
        ctrl_text(c->text, buf);
    } else if (bit == UI_MECH) {
        c->id = 3u;
        c->kind = FX_UI_ACTION;
        ctrl_text(c->label, "Mechanical");
        format_value(buf, sizeof(buf), s->mech, s->mech_ok);
        ctrl_text(c->text, buf);
    } else {
        uint32_t ok = (s->total_ok && s->mech_ok) ? 1u : 0u;
        uint32_t elec = (ok && s->total >= s->mech) ? (s->total - s->mech) : 0u;
        if (ok && s->total < s->mech) ok = 0u;
        c->id = 4u;
        c->kind = FX_UI_ACTION;
        ctrl_text(c->label, "Electronic");
        format_value(buf, sizeof(buf), elec, ok);
        ctrl_text(c->text, buf);
    }
    return fx_native_ui_put(g_api, c);
}

static void publish_pending_ui(void) {
    for (uint32_t n = 0u; n < 6u && g_state.ui_pending; ++n) {
        uint32_t bit;
        if (g_state.ui_pending & UI_ROOT) bit = UI_ROOT;
        else if (g_state.ui_pending & UI_TOTAL) bit = UI_TOTAL;
        else if (g_state.ui_pending & UI_MECH) bit = UI_MECH;
        else bit = UI_ELEC;
        FxResult r = put_control(bit);
        if (r == FX_BUSY || r == FX_STATE) return;
        if (r == FX_OK) { g_state.ui_pending &= ~bit; continue; }
        if (!g_state.ui_error) g_state.ui_error = (uint32_t)r;
        g_state.ui_pending &= ~bit;
    }
}

static void handle_event(const FxUiEvent *ev) {
    if ((ev->control == 2u || ev->control == 3u || ev->control == 4u) &&
        ev->event == FX_INPUT_ACTIVATE) {
        refresh_counts();
        g_state.ui_pending |= UI_TOTAL | UI_MECH | UI_ELEC;
    }
}

static void poll_ui_events(void) {
    for (uint32_t n = 0u; n < 8u; ++n) {
        FxServiceReply reply;
        const uint64_t args[4] = { FX_UI_POLL, 0u, 0u, 0u };
        FxResult r = fx_native_request(g_api, FX_S_UI, args, 0, 0u, &reply);
        if (r == FX_EMPTY) return;
        if (r != FX_OK) return;
        if (reply.bytes != sizeof(FxUiEvent)) continue;
        FxUiEvent ev;
        uint8_t *dst = (uint8_t *)&ev;
        const uint8_t *src = (const uint8_t *)reply.data;
        for (uint32_t i = 0u; i < sizeof(ev); ++i) dst[i] = src[i];
        handle_event(&ev);
    }
}

static void shutter_task(void *arg) {
    (void)arg;
    ShutterState *s = &g_state;
    refresh_counts();
    g_state.ui_pending = UI_ROOT | UI_TOTAL | UI_MECH | UI_ELEC;
    uint64_t last_sig = ~0ull;
    uint32_t poll = 0u;
    for (;;) {
        if (g_stop) { (void)g_task_delay(100u); continue; }
        publish_pending_ui();
        poll_ui_events();
        if (poll == 0u) {
            refresh_counts();
            uint64_t sig = (uint64_t)s->total |
                           ((uint64_t)s->mech << 28) |
                           ((uint64_t)s->total_ok << 56) |
                           ((uint64_t)s->mech_ok << 57);
            if (sig != last_sig) {
                last_sig = sig;
                g_state.ui_pending |= UI_TOTAL | UI_MECH | UI_ELEC;
            }
            poll = POLL_TICKS;
        } else {
            --poll;
        }
        (void)g_task_delay(TASK_PERIOD_TICKS);
    }
}

static FxResult notify_shutdown(void *context, uint32_t event) {
    (void)context;
    (void)event;
    g_stop = 1u;
    return FX_OK;
}

static int resolve_addr(const char *name, uintptr_t *out) {
    FxBindingInfo info;
    if (!g_api || !out) return 0;
    FxResult r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || !info.address) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

static int same_bytes(const uint8_t *a, const uint8_t *b, uint32_t n) {
    for (uint32_t i = 0u; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

static const uint8_t target_identity[32] = {
    0x68,0x91,0xed,0xd2,0x2d,0x9a,0x40,0x04,0x2e,0x47,0x18,0x48,0x0d,0x29,0x08,0x26,
    0x82,0xbb,0xd1,0x2a,0xea,0x17,0x2c,0x51,0xf4,0xf1,0x64,0xb9,0x7f,0x74,0xfe,0x08
};

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports) {
    if (!api || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) || !exports)
        return FX_CAPABILITY;
    if (!same_bytes(api->target, target_identity, 32u)) return FX_INTEGRITY;
    g_api = api;
    uintptr_t create = 0, resume = 0, delay = 0, alloc = 0, release = 0;
    if (!resolve_addr("rtos.task.create", &create) ||
        !resolve_addr("rtos.task.resume", &resume) ||
        !resolve_addr("rtos.task.delay", &delay) ||
        !resolve_addr("rtos.memory.allocate", &alloc) ||
        !resolve_addr("rtos.memory.release", &release)) return FX_CAPABILITY;
    g_task_create = (int32_t (*)(const FxRtosNativeTask *))create;
    g_task_resume = (int32_t (*)(int32_t))resume;
    g_task_delay = (int32_t (*)(uint32_t))delay;
    g_alloc = (void *(*)(uint32_t, uint32_t))alloc;
    g_free = (void (*)(void *))release;
    void *raw = g_alloc(TASK_STACK_BYTES + 16u, 0u);
    if (!raw) return FX_BUDGET;
    uintptr_t stack = ((uintptr_t)raw + 15u) & ~(uintptr_t)15u;
    FxRtosNativeTask task = { 0u, 0u, 0u, (uintptr_t)&shutter_task, 28u, 0u,
                              TASK_STACK_BYTES, stack, 1u, UINT32_MAX };
    int32_t id = g_task_create(&task);
    if (id < 1) { g_free(raw); return FX_BUDGET; }
    if (g_task_resume(id) != 0) return FX_STATE;
    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(FxNativeExports);
    exports->purpose = FX_MODULE_SERVICE;
    exports->flags = 0u;
    exports->context = 0;
    exports->notify = notify_shutdown;
    return 0;
}
