/* DirectInput 8 on Nintendo Switch (libnx).
   Emulates standard gamepad, mouse, and keyboard inputs for Ultimate Spider-Man. */
#include <switch.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>

#include "com.h"
#include "options_menu.h"
#include "stick_response.h"
#include "usm_switch.h"

extern PadState pad;

/* DIK Scan codes */
enum {
    K_ESC    = 1,
    K_1      = 2,
    K_BACK   = 14,
    K_TAB    = 15,
    K_Q      = 16,
    K_W      = 17,
    K_E      = 18,
    K_R      = 19,
    K_Y      = 21,
    K_RETURN = 28,
    K_LCTRL  = 29,
    K_A      = 30,
    K_S      = 31,
    K_D      = 32,
    K_F      = 33,
    K_LSHIFT = 42,
    K_C      = 46,
    K_M      = 50,
    K_RSHIFT = 54,
    K_SPACE  = 57,
    K_UP     = 200,
    K_LEFT   = 203,
    K_RIGHT  = 205,
    K_DOWN   = 208
};

enum { DEV_KEYBOARD = 1, DEV_MOUSE = 2, DEV_PAD = 3 };
#define PAD_GUID 0x53574954u  /* "SWIT": Switch gamepad instance GUID */

static uint8_t g_keys[256], g_prev[256], g_mouse[2], g_mprev[2], g_pad_prev[16];
static uint32_t g_seq = 0;
static int32_t g_min[8] = {0, 0, 0, 0, 0, 0, 0, 0};
static int32_t g_max[8] = {65535, 65535, 65535, 65535, 65535, 65535, 65535, 65535};

static u64 g_buttons = 0;
static HidAnalogStickState g_lstick, g_rstick;

static pthread_mutex_t s_poll_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint64_t s_last_poll_us = 0;
static u64 s_prev_buttons = 0;
static int s_minus_was_down = 0;
/* Buttons held at the moment the overlay closes. While the menu is open the game sees nothing, so a button still
   down on close (A or B for Back, Plus, Minus, L/R from switching tabs) would reach the game as a fresh press: close
   with A and Spidey does the A action, close with Plus and the game pauses. Each stays masked until released. */
static u64 s_swallow = 0;

void input_poll(void) {
    pthread_mutex_lock(&s_poll_mutex);
    uint64_t now_us = armTicksToNs(armGetSystemTick()) / 1000ull;
    /* Rate limit to at most once per 2ms */
    if (s_last_poll_us != 0 && (now_us - s_last_poll_us < 2000ull)) {
        pthread_mutex_unlock(&s_poll_mutex);
        return;
    }
    s_last_poll_us = now_us;

    padUpdate(&pad);
    u64 cur_buttons = padGetButtons(&pad);
    u64 kDown = padGetButtonsDown(&pad) | (cur_buttons & ~s_prev_buttons);
    s_prev_buttons = cur_buttons;
    g_buttons = cur_buttons;
    g_lstick = padGetStickPos(&pad, 0);
    g_rstick = padGetStickPos(&pad, 1);

    /* Minus alone toggles the overlay. The old L+R+Plus chord is gone: L and R are web zip / web swing, so
       mashing them and reaching for Plus to pause opened the overlay instead, mid-swing. It added no way in
       that Minus does not already give. */
    int was_open = options_menu_is_open();
    int minus_down = (cur_buttons & HidNpadButton_Minus) != 0;
    if (minus_down && !s_minus_was_down) {
        options_menu_toggle();
        vlog("options_menu: Minus pressed, g_open = %d\n", options_menu_is_open());
    } else if (was_open) {
        options_menu_update(kDown, g_buttons, g_lstick.x, g_lstick.y);
    }
    s_minus_was_down = minus_down;
    if (was_open && !options_menu_is_open()) {
        s_swallow = cur_buttons;
        vlog("input: overlay closed, holding back buttons %llx until released\n", (unsigned long long)s_swallow);
    }
    s_swallow &= cur_buttons;  /* a swallowed button is free again once released */
    g_buttons &= ~s_swallow;

    if (options_menu_is_open()) {
        g_buttons = 0;
        g_lstick.x = g_lstick.y = 0;
        g_rstick.x = g_rstick.y = 0;
        memset(g_keys, 0, sizeof g_keys);
        memset(g_mouse, 0, sizeof g_mouse);
        pthread_mutex_unlock(&s_poll_mutex);
        return;
    }

    memset(g_keys, 0, sizeof g_keys);
#define KEY(k, on) do { if (on) g_keys[k] = 0x80; } while (0)
    /* D-pad & Left Stick navigation for menus */
    int up = (g_buttons & (HidNpadButton_Up | HidNpadButton_StickLUp)) || (g_lstick.y > 16000);
    int dn = (g_buttons & (HidNpadButton_Down | HidNpadButton_StickLDown)) || (g_lstick.y < -16000);
    int lf = (g_buttons & (HidNpadButton_Left | HidNpadButton_StickLLeft)) || (g_lstick.x < -16000);
    int rt = (g_buttons & (HidNpadButton_Right | HidNpadButton_StickLRight)) || (g_lstick.x > 16000);

    KEY(K_UP, up);
    KEY(K_DOWN, dn);
    KEY(K_LEFT, lf);
    KEY(K_RIGHT, rt);

    /* Menu escape (Plus button) */
    KEY(K_ESC, g_buttons & HidNpadButton_Plus);

    /* Menu confirm (the Jump button, Swap-aware) also presents as ENTER,
       so keyboard-driven dialogs (e.g. the quit YES/NO) can be confirmed. */
    KEY(K_RETURN, g_buttons & (options_get_swap_ab() ? HidNpadButton_A : HidNpadButton_B));
    KEY(K_Y, g_buttons & (options_get_swap_ab() ? HidNpadButton_A : HidNpadButton_B));

    /* In-game map fallback (Left Stick click) */
    KEY(K_M, g_buttons & HidNpadButton_StickL);
#undef KEY

    /* Mouse buttons: disabled for Joy-Cons so R/ZR and L/ZL operate purely as controller buttons */
    g_mouse[0] = 0;
    g_mouse[1] = 0;

    pthread_mutex_unlock(&s_poll_mutex);
}

/* The game's DirectInput thread reads what input_poll writes, and input_poll also runs on the render thread
   (present_). Readers take a copy under the same mutex: the sticks are two int32 each and g_keys is rebuilt from
   zero on every poll, so an unlocked read could see a new X with an old Y, or a key momentarily released. */
typedef struct {
    u64 buttons;
    HidAnalogStickState l, r;
    uint8_t keys[256], mouse[2];
} InputSnap;

static void poll(InputSnap* s) {
    input_poll();
    pthread_mutex_lock(&s_poll_mutex);
    s->buttons = g_buttons, s->l = g_lstick, s->r = g_rstick;
    memcpy(s->keys, g_keys, sizeof s->keys);
    memcpy(s->mouse, g_mouse, sizeof s->mouse);
    pthread_mutex_unlock(&s_poll_mutex);
}

static int dev_kind(Ctx* c) { return (int)LD32(ARG(0) + 8); }

#define DEADZONE STICK_DEADZONE  /* one band, both sticks (stick_response.h) */
static int32_t axis(int v, int i) {
    /* v: -32768..32767. Inside +/- DEADZONE reads as centred; past it the rest of the travel is stretched back
       over the full range, so output ramps from 0 at the deadzone edge. Without the rescale the stick jumped
       from 0 straight to ~11 % deflection: no slow walk, and the camera started at a minimum speed. */
    if (v > -DEADZONE && v < DEADZONE) v = 0;
    else v = (int)((v > 0 ? v - DEADZONE : v + DEADZONE) * (32768.0 / (32768.0 - DEADZONE)));
    double t = (v + 32768.0) / 65535.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    return g_min[i] + (int32_t)((g_max[i] - g_min[i]) * t + 0.5);
}

static void pad_state(uint32_t out, uint32_t cb) {
    InputSnap in;
    poll(&in);
    const u64 g_buttons = in.buttons;  /* shadow the shared state: everything below reads the snapshot */
    const HidAnalogStickState g_lstick = in.l, g_rstick = in.r;

    int rx = g_rstick.x;
    int ry = g_rstick.y;
    /* No overlay camera-invert flip here: camera invert is owned by the
       game's own Options menu (Brandon's call, §3.4 fallback), so there is
       no overlay invert setting left to read. */

    /* Camera stick sensitivity (stick_response.h): deadzone first, then the
       multiplier, so the centred band is the same at every setting. Above
       1.0x this reaches full deflection sooner; it cannot exceed the guest's
       own maximum camera rate, which is not yet traced. The left stick keeps
       axis() exactly as it was. */
    float sens = options_get_sensitivity();

    int32_t a[6] = {
        axis(g_lstick.x, 0),
        axis(-g_lstick.y, 1),
        stick_axis_value(stick_response(rx, sens), g_min[2], g_max[2]),
        axis(0, 3),
        axis(0, 4),
        stick_axis_value(stick_response(-ry, sens), g_min[5], g_max[5])
    };
    for (int i = 0; i < 6 && 4u * i + 4 <= cb; i++) ST32(out + 4 * i, (uint32_t)a[i]);

    /* POV Hat (D-pad & Left Stick) */
    int up = (g_buttons & (HidNpadButton_Up | HidNpadButton_StickLUp)) || (g_lstick.y > 16000);
    int dn = (g_buttons & (HidNpadButton_Down | HidNpadButton_StickLDown)) || (g_lstick.y < -16000);
    int lf = (g_buttons & (HidNpadButton_Left | HidNpadButton_StickLLeft)) || (g_lstick.x < -16000);
    int rt = (g_buttons & (HidNpadButton_Right | HidNpadButton_StickLRight)) || (g_lstick.x > 16000);
    uint32_t pov = up ? (rt ? 4500 : lf ? 31500 : 0) :
                   dn ? (rt ? 13500 : lf ? 22500 : 18000) :
                   rt ? 9000 : lf ? 27000 : 0xffffffffu;
    if (cb >= 48) {
        ST32(out + 32, pov);
        ST32(out + 36, 0xffffffffu);
        ST32(out + 40, 0xffffffffu);
        ST32(out + 44, 0xffffffffu);
    }

    /* Button mapping (Xbox Controller Standard Layout):
       0: Button 1 (0x15) = Jump (Xbox A / Switch B)
       1: Button 2 (0x16) = Wall Crawl / Web Action (Xbox B / Switch A)
       2: Button 3 (0x17) = Punch (Xbox X / Switch Y)
       3: Button 4 (0x18) = Kick (Xbox Y / Switch X)
       4: Button 5 (0x19) = Web Zip (Xbox LB / Switch L, ZL)
       5: Button 6 (0x1a) = Web Swing (Xbox RB / Switch R, ZR)
       6: Button 7 (0x1b) = Unused
       7: Button 8 (0x1c) = Pause (Xbox Start / Switch Plus)
       8: Button 9 (0x1d) = In-game Map (Xbox Back / Switch StickL click)
       9: Button 10 (0x1e) = Center Camera (Xbox RS click / Switch StickR click)
    */
    u64 btn_jump = options_get_swap_ab() ? HidNpadButton_A : HidNpadButton_B;
    u64 btn_act  = options_get_swap_ab() ? HidNpadButton_B : HidNpadButton_A;

    const u64 map[10] = {
        btn_jump,
        btn_act,
        HidNpadButton_Y,
        HidNpadButton_X,
        HidNpadButton_L | HidNpadButton_ZL,
        HidNpadButton_R | HidNpadButton_ZR,
        0,
        HidNpadButton_Plus,
        HidNpadButton_StickL,
        HidNpadButton_StickR
    };
    for (unsigned i = 0; i < sizeof map / sizeof *map && 48 + i < cb; i++) {
        ST8(out + 48 + i, (map[i] && (g_buttons & map[i])) ? 0x80 : 0);
    }
}

static void dev_GetDeviceState(Ctx* c) {
    uint32_t cb = ARG(1), out = ARG(2);
    memset(H(out), 0, cb);
    InputSnap in;
    if (dev_kind(c) == DEV_PAD) pad_state(out, cb);
    else if (dev_kind(c) == DEV_KEYBOARD) poll(&in), memcpy(H(out), in.keys, cb < 256 ? cb : 256);
    else if (dev_kind(c) == DEV_MOUSE && cb >= 14) poll(&in), ST8(out + 12, in.mouse[0]), ST8(out + 13, in.mouse[1]);
    c->eax = 0;
}

static void dev_GetDeviceData(Ctx* c) {
    uint32_t sz = ARG(1), out = ARG(2), pn = ARG(3), flags = ARG(4);
    uint32_t max = pn ? LD32(pn) : 0, n = 0;
    int peek = (flags & 1) != 0;
    InputSnap in;
    poll(&in);
    const uint8_t* g_keys = in.keys;  /* shadow the shared state: the loops below read the snapshot */
    const uint8_t* g_mouse = in.mouse;
    const u64 g_buttons = in.buttons;

    if (dev_kind(c) == DEV_KEYBOARD) {
        for (int k = 0; k < 256; k++) {
            if (g_keys[k] == g_prev[k]) continue;
            if (out && n < max) {
                uint32_t o = out + n * sz;
                memset(H(o), 0, sz);
                ST32(o, (uint32_t)k);
                ST32(o + 4, g_keys[k]);
                ST32(o + 12, ++g_seq);
            }
            if (!peek && (n < max || !out)) g_prev[k] = g_keys[k];
            n++;
        }
    } else if (dev_kind(c) == DEV_PAD) {
        u64 btn_jump = options_get_swap_ab() ? HidNpadButton_A : HidNpadButton_B;
        u64 btn_act  = options_get_swap_ab() ? HidNpadButton_B : HidNpadButton_A;
        const u64 map[10] = {
            btn_jump,
            btn_act,
            HidNpadButton_Y,
            HidNpadButton_X,
            HidNpadButton_L | HidNpadButton_ZL,
            HidNpadButton_R | HidNpadButton_ZR,
            0,
            HidNpadButton_Plus,
            HidNpadButton_StickL,
            HidNpadButton_StickR
        };
        for (unsigned i = 0; i < 10; i++) {
            uint8_t state = (map[i] && (g_buttons & map[i])) ? 0x80 : 0;
            if (state == g_pad_prev[i]) continue;
            if (out && n < max) {
                uint32_t o = out + n * sz;
                memset(H(o), 0, sz);
                ST32(o, 48u + i);       /* DIJOFS_BUTTON0 + i */
                ST32(o + 4, state);     /* 0x80 or 0x00 */
                ST32(o + 12, ++g_seq);
            }
            if (!peek && (n < max || !out)) g_pad_prev[i] = state;
            n++;
        }
    } else if (dev_kind(c) == DEV_MOUSE) {
        for (int k = 0; k < 2; k++) {
            if (g_mouse[k] == g_mprev[k]) continue;
            if (out && n < max) {
                uint32_t o = out + n * sz;
                memset(H(o), 0, sz);
                ST32(o, 12u + k);
                ST32(o + 4, g_mouse[k]);
                ST32(o + 12, ++g_seq);
            }
            if (!peek && (n < max || !out)) g_mprev[k] = g_mouse[k];
            n++;
        }
    }
    if (pn) ST32(pn, out ? (n < max ? n : max) : n);
    c->eax = 0;
}

/* DIPROP_RANGE (4): DIPROPRANGE {size, headersize, obj, how, min, max} */
static void dev_SetProperty(Ctx* c) {
    uint32_t prop = ARG(1), p = ARG(2);
    if (prop == 4 && p) {
        uint32_t obj = LD32(p + 8), how = LD32(p + 12);
        int lo = 0, hi = 7;
        if (how == 1) lo = hi = (int)(obj / 4);
        else if (how == 2) lo = hi = (int)((obj >> 8) & 0xff);
        for (int i = lo; i <= hi && i < 8; i++) {
            g_min[i] = (int32_t)LD32(p + 16);
            g_max[i] = (int32_t)LD32(p + 20);
        }
        vlog("SetProperty DIPROP_RANGE: how=%u obj=%u [%d..%d] min=%d max=%d\n",
             how, obj, lo, hi, (int32_t)LD32(p + 16), (int32_t)LD32(p + 20));
    }
    c->eax = 0;
}

/* Enumerates the pad's axes: DIDEVICEOBJECTINSTANCEA */
static void dev_EnumObjects(Ctx* c) {
    if (dev_kind(c) != DEV_PAD) { c->eax = 0; return; }
    static const uint32_t guid1[] = {0xa36d02e0u, 0xa36d02e1u, 0xa36d02e2u, 0, 0, 0xa36d02e3u};
    static const char* names[] = {"X Axis", "Y Axis", "Z Axis", "", "", "Z Rotation"};
    static uint32_t o;
    if (!o) o = G(guest_alloc(316));
    uint32_t cb = ARG(1), ref = ARG(2), flags = ARG(3);
    static const uint8_t tail[8] = {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00};
    int enumerated = 0;
    for (int i = 0; i < 6; i++) {
        if (!guid1[i] || !(flags == 0 || (flags & 3))) continue;
        memset(H(o), 0, 316);
        ST32(o, 316);
        ST32(o + 4, guid1[i]);
        ST16(o + 8, 0xc9f3);
        ST16(o + 10, 0x11cf);
        memcpy(H(o + 12), tail, 8);
        ST32(o + 20, 4u * i);
        ST32(o + 24, 2u | ((uint32_t)i << 8));
        strcpy((char*)H(o + 32), names[i]);
        uint32_t args[2] = {o, ref};
        enumerated++;
        if (!guest_call(cb, 2, args)) break;
    }
    vlog("EnumObjects DEV_PAD: enumerated %d axes\n", enumerated);
    c->eax = 0;
}

static void dev_GetCapabilities(Ctx* c) {
    uint32_t p = ARG(1), k = (uint32_t)dev_kind(c);
    ST32(p + 4, 1);  /* DIDC_ATTACHED */
    ST32(p + 8, k == DEV_PAD ? 0x0215 : k == DEV_KEYBOARD ? 0x13 : 0x12);
    ST32(p + 12, k == DEV_PAD ? 4 : k == DEV_MOUSE ? 2 : 0);
    ST32(p + 16, k == DEV_PAD ? 10 : k == DEV_MOUSE ? 3 : 128);
    ST32(p + 20, k == DEV_PAD ? 1 : 0);
    vlog("GetCapabilities dev %u: type=0x%x axes=%u buttons=%u attached=1\n",
         k, LD32(p + 8), LD32(p + 12), LD32(p + 16));
    c->eax = 0;
}

static uint32_t pad_instance(void);

static void dev_GetDeviceInfo(Ctx* c) {
    uint32_t out = ARG(1), size = LD32(out) ? LD32(out) : 0x244;
    if (dev_kind(c) == DEV_PAD) {
        memcpy(H(out), H(pad_instance()), size < 0x244 ? size : 0x244);
        ST32(out, size);
    } else {
        memset(H(out) + 4, 0, (size < 0x244 ? size : 0x244) - 4);
        ST32(out + 4, dev_kind(c) == DEV_KEYBOARD ? 0x6f1d2b61u : 0x6f1d2b60u);
        ST32(out + 36, dev_kind(c) == DEV_KEYBOARD ? 0x13 : 0x12);
        strcpy((char*)H(out + 40), dev_kind(c) == DEV_KEYBOARD ? "Keyboard" : "Mouse");
    }
    c->eax = 0;
}

static void dev_GetProperty(Ctx* c) {
    uint32_t prop = ARG(1), p = ARG(2);
    if (prop == 4 && p) {
        uint32_t obj = LD32(p + 8), how = LD32(p + 12);
        int i = how == 1 ? obj / 4 : how == 2 ? (obj >> 8) & 0xff : 0;
        ST32(p + 16, (uint32_t)g_min[i & 7]);
        ST32(p + 20, (uint32_t)g_max[i & 7]);
    } else if (p && LD32(p) >= 20) {
        ST32(p + 16, 0);
    }
    c->eax = 0;
}

static void dev_CreateEffect(Ctx* c) { ST32(ARG(3), 0); c->eax = 0x80004001u; }
static void dev_Ok(Ctx* c) { c->eax = 0; }
static void dev_NotFound(Ctx* c) { c->eax = 0x80070002u; }
static void dev_NoImpl(Ctx* c) { c->eax = 0x80004001u; }

static const ShimDef dev_impl[] = {
    {"GetDeviceState", dev_GetDeviceState}, {"GetDeviceData", dev_GetDeviceData},
    {"SetProperty", dev_SetProperty}, {"EnumObjects", dev_EnumObjects},
    {"GetCapabilities", dev_GetCapabilities}, {"GetDeviceInfo", dev_GetDeviceInfo},
    {"GetProperty", dev_GetProperty}, {"CreateEffect", dev_CreateEffect},
    {"SetDataFormat", dev_Ok}, {"SetCooperativeLevel", dev_Ok}, {"Acquire", dev_Ok},
    {"Unacquire", dev_Ok}, {"Poll", dev_Ok}, {"SetEventNotification", dev_Ok},
    {"GetObjectInfo", dev_NotFound}, {"EnumEffects", dev_Ok},
    {"GetEffectInfo", dev_NotFound}, {"GetForceFeedbackState", dev_NoImpl},
    {"EnumCreatedEffectObjects", dev_Ok}, {"EnumEffectsInFile", dev_Ok},
    {"GetImageInfo", dev_NoImpl}, {NULL, NULL}
};

static uint32_t vt_di, vt_dev;

static uint32_t pad_instance(void) {
    static uint32_t inst;
    if (inst) return inst;
    inst = G(guest_alloc(0x244));
    ST32(inst, 0x244);
    ST32(inst + 4, PAD_GUID);
    ST32(inst + 20, PAD_GUID + 1);
    ST32(inst + 36, 0x0215);
    strcpy((char*)H(inst + 40), "Nintendo Switch Controller");
    strcpy((char*)H(inst + 300), "Nintendo Switch Controller");
    return inst;
}

static void di_EnumDevices(Ctx* c) {
    uint32_t type = ARG(1);
    if (type == 0 || type == 4) {
        uint32_t args[2] = {pad_instance(), ARG(3)};
        guest_call(ARG(2), 2, args);
    }
    c->eax = 0;
}

static void di_CreateDevice(Ctx* c) {
    uint32_t g = LD32(ARG(1));
    int kind = g == 0x6f1d2b61u ? DEV_KEYBOARD : g == 0x6f1d2b60u ? DEV_MOUSE : g == PAD_GUID ? DEV_PAD : 0;
    if (!kind) { ST32(ARG(2), 0); c->eax = 0x80040154u; return; }
    uint32_t d = com_new(vt_dev, 16);
    ST32(d + 8, (uint32_t)kind);
    ST32(ARG(2), d);
    vlog("DirectInput device %d created\n", kind);
    c->eax = 0;
}

static void di_GetDeviceStatus(Ctx* c) { c->eax = 0; }
static void di_FindDevice(Ctx* c) { c->eax = 0x80040154u; }

static const ShimDef di_impl[] = {
    {"CreateDevice", di_CreateDevice}, {"EnumDevices", di_EnumDevices},
    {"GetDeviceStatus", di_GetDeviceStatus}, {"FindDevice", di_FindDevice},
    {"EnumDevicesBySemantics", di_GetDeviceStatus}, {NULL, NULL}
};

static void DirectInput8Create_(Ctx* c) {
    if (!vt_di) {
        vt_di = com_vtable("IDirectInput8A", di_impl);
        vt_dev = com_vtable("IDirectInputDevice8A", dev_impl);
    }
    ST32(ARG(3), com_new(vt_di, 16));
    vlog("DirectInput8Create on Switch\n");
    c->eax = 0;
}

const ShimDef shims_dinput8[] = {{"DirectInput8Create", DirectInput8Create_}, {NULL, NULL}};
