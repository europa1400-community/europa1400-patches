/* Scrollable notification settings; behaviour and interfaces are specified in README.md. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "e1400patch/patch_api.h"
#include "wheel.h"
#include "notifications.h"

#define EXTRA_COUNT MF_FILTER_COUNT
#define ROW_HEIGHT 28
static const E1400PatchApi *g_api;
static unsigned char *g_base;
static int (__cdecl *g_pump)(void *, unsigned);
static void (__cdecl *g_panel)(void);
static BOOL (WINAPI *g_get_message)(LPMSG, HWND, UINT, UINT);
static int (__cdecl *g_image)(int, int, int, int);
static void (__cdecl *g_label)(int, const char *);
static void (__cdecl *g_set_value)(int, int);
static int (__cdecl *g_get_value)(int);
static int (__cdecl *g_select)(int, int);
static int (__cdecl *g_arrows)(int, int, int, int, int, int *, int *, int *);
static void (__cdecl *g_scroll)(int, int, int);
static void *g_panel_identity;
static int g_open, g_ready, g_attempted, g_list, g_depth, g_wheel;
static int g_controls[EXTRA_COUNT];
static const char *g_labels[EXTRA_COUNT] = {
    "Master deaths", "Worker injuries (master-managed)",
    "Worker deaths (master-managed)", "Worker notices (player-managed)"
};
static int *data(unsigned va) { return (int *)(g_base + (va - 0x400000)); }
static int *window(int id) { return data(0x1015f40) + id * (0x3cc / 4); }
static int *control(int id) { return (int *)((unsigned char *)(uintptr_t)*data(0x1015ea0) + id * 0x2f4); }

static int top_is_filter(void)
{
    int depth = *data(0x774650);
    return depth == g_depth && depth >= 0 && depth < 128 &&
        *(void **)(data(0x7e35c0) + depth * 2) == g_panel_identity;
}

static void add_rows(void)
{
    int i, form = *data(0x772534), parent, down, up, count;
    g_attempted = 1;
    g_list = *data(0x772514);
    if (g_list < 0 || g_list >= 97) return;
    for (i = 0; i < EXTRA_COUNT; ++i) {
        int id = g_image(8, 10 + ROW_HEIGHT * (9 + i), 0x60a, g_list);
        g_controls[i] = id;
        if (id < 0 || id >= 1024) return;
        /* Native image-control interface: selectable toggle and adjacent label. */
        control(id)[0x58 / 4] = 1;
        control(id)[0x5c / 4] = 1;
        control(id)[0x84 / 4] = 0x55; /* Native filter-row font definition (ui_ctrl_set_color interface). */
        control(id)[0x1d4 / 4] = 120; /* Preserve the original label layout parameter. */
        control(id)[0x1dc / 4] = 30;
        control(id)[0x1e0 / 4] = 3;
        g_label(id, g_labels[i]);
        g_set_value(id, mf_notifications_shown(i));
    }
    g_select(form, 0);
    parent = *data(0x772514);
    if (parent >= 0 && parent < 97) {
        int *frame = window(parent), *list = window(g_list);
        g_arrows(frame[3] - 26, list[2] - frame[2] + 8, parent,
                 g_list, ROW_HEIGHT, &down, &up, &count);
    }
    g_select(form, 2);
    g_ready = 1;
}

static void save_rows(void)
{
    int i;
    for (i = 0; i < EXTRA_COUNT; ++i) {
        if (!mf_notifications_set(i, g_get_value(g_controls[i]) != 0))
            g_api->log(g_api, "Cannot save notification setting %d (error %lu)", i, GetLastError());
    }
}

static int __cdecl pump(void *identity, unsigned flags)
{
    int result;
    if (g_open && identity == g_panel_identity && !g_attempted) add_rows();
    result = g_pump(identity, flags);
    if (g_open && identity == g_panel_identity) {
        g_depth = *data(0x774650);
        if (!result) {
            if (g_ready) save_rows();
            g_ready = 0;
            g_wheel = 0;
        }
    }
    return result;
}

static void __cdecl panel(void)
{
    if (g_open) return;
    g_open = 1;
    g_ready = 0;
    g_attempted = 0;
    g_wheel = 0;
    g_depth = -1;
    g_panel();
    g_open = g_ready = 0;
    g_wheel = 0;
}

static BOOL WINAPI get_message(LPMSG msg, HWND hwnd, UINT first, UINT last)
{
    BOOL result = g_get_message(msg, hwnd, first, last);
    if (result > 0 && msg->message == WM_MOUSEWHEEL && g_open && g_ready && top_is_filter()) {
        POINT point = {(short)LOWORD(msg->lParam), (short)HIWORD(msg->lParam)};
        int *list = window(g_list);
        if (msg->hwnd && GetForegroundWindow() == GetAncestor(msg->hwnd, GA_ROOT) &&
            ScreenToClient(msg->hwnd, &point) && point.x >= list[1] && point.y >= list[2] &&
            point.x < list[1] + list[3] && point.y < list[2] + list[4]) {
            int notches;
            notches = messagefilter_wheel_rows(&g_wheel, (short)HIWORD(msg->wParam));
            if (notches) g_scroll(0, notches * ROW_HEIGHT, g_list);
            /* Preserve GetMessage's success result, but prevent a second consumer. */
            msg->message = WM_NULL;
            msg->wParam = msg->lParam = 0;
        } else g_wheel = 0;
    }
    return result;
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const E1400TargetInfo *info;
    if (target != E1400_TARGET_GAME || api->api_version < 2 || api->struct_size < sizeof(*api)) return 1;
    info = api->target(target);
    if (!info || !info->build_id || strcmp(info->build_id, "game-de-2.06")) return 1;
    g_api = api;
    g_base = info->base;
    if (mf_notifications_install(api, target)) return 1;
#define RESOLVE(slot, name) do { *(void **)(&(slot)) = api->symbol(target, name); if (!(slot)) return 1; } while (0)
    RESOLVE(g_panel_identity, "message_filter_panel");
    RESOLVE(g_image, "ui_create_image");
    RESOLVE(g_label, "ui_set_label");
    RESOLVE(g_set_value, "d2_SetElementValue");
    RESOLVE(g_get_value, "d2_GetElementValue");
    RESOLVE(g_select, "d2_SetForm");
    RESOLVE(g_arrows, "ui_scrollbar_create");
    RESOLVE(g_scroll, "ui_window_scroll_by");
#undef RESOLVE
    if (api->hook(api, target, "message_filter_panel", (void *)panel, (void **)&g_panel) ||
        api->hook(api, target, "ui_pump", (void *)pump, (void **)&g_pump) ||
        api->hook_import(api, target, "USER32.dll", "GetMessageA", (void *)get_message, (void **)&g_get_message)) return 1;
    api->log(api, "Extended notification filters registered (runtime validation pending)");
    return 0;
}
