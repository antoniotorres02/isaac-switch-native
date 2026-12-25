/* Nintendo Switch entry for the native host of the browsing-of-isaac lift.
 *
 * Layout on the console:
 *   romfs:/isaac.segs.bin                      memory image (embedded)
 *   romfs:/instance_index.json                 files the web build mounts
 *   sdmc:/switch/isaac-recomp/guest/           the PC install (resources/...)
 *   sdmc:/switch/isaac-recomp/saves/           saves (saves-autotest/ for tests)
 *   sdmc:/switch/isaac-recomp/guest/mods/      mods, mounted when playing (--mods in tests)
 * Installed as a title (installer/, an NSO instead of an NRO) the game's
 * files are the title's own, romfs:/guest/, and the mods move to
 *   sdmc:/switch/isaac-recomp/mods/
 *
 * Interactive: a launch screen first (the Steam Cloud pull and a Play button,
 * native_launcher.c; settings.ini launcher=0 skips it), then the game runs
 * until it exits or HOME closes it; each controller is reported to the
 * game's own XInput path as one player (local co-op, see "players"). Face buttons go by position in play
 * (the top one is Xbox Y, so shooting follows the layout) and by label in the
 * menus (A accepts, B goes back; settings.ini a_accepts=0 keeps them by
 * position); holding + in play restarts the run. settings.ini switch_glyphs
 * draws Switch buttons instead of Xbox ones (native_glyphs.c).
 *
 * --autotest --run-id <32 hex> [--return-to-sphaira] [--frames N]
 * [--no-script]: the tools/run_switch_tests.py protocol. stdout/stderr go to
 * nxlink; scripted keys start a run (--no-script leaves it to the pad);
 * begin/end SWITCH_TEST receipts report the result:
 *   synthetic  PASS when the game's tick counter shows a running game
 *   graphics   PASS when the EGL context drew every budgeted frame
 *   audio      PASS when an OpenAL device was opened
 *
 * --bench <room|horde|swarm|tears> [--bench-from N] [--bench-to N]
 * [--profile-hz N] [--vsync] [--game-core C], with --autotest: the bench mod
 * from RomFS instead of the player's mods, no vsync (unless --vsync), and a
 * BENCH line for frames N..M (native_bench.c); --profile-hz samples the game
 * thread (native_prof_switch.c); --game-core pins it; --env K=V sets an
 * environment variable (a driver option, say) before anything starts.
 * tools/bench_native.py drives it. */
#ifdef __SWITCH__
#include <switch.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "native_gamefiles.h"
#include "native_launcher.h"
#ifndef ISAAC_NO_STEAM
#include "native_qr.h"
#include "native_steamauth.h"
#include "native_steamsync.h"
#endif

int isaac_native_main(int argc, char **argv);
uint32_t isaac_native_game_tick_max(void);
void isaac_native_request_quit(void);
int isaac_native_gl_state(void);
int isaac_native_gl_frame_count(void);
int isaac_native_audio_state(void);
void isaac_native_gl_shutdown(void);
void isaac_native_gl_release_thread(void);
void isaac_native_audio_shutdown(void);
void isaac_native_prof_config(int hz, int game_core);
void isaac_native_prof_game_thread(void);

#define ROOT "sdmc:/switch/isaac-recomp"

/* Where the game's files are: the SD card for the NRO, the RomFS once
 * installed as a title (installer/payload.py puts them in romfs:/guest). */
static const char *g_guest = ROOT "/guest";

/* Whether `dir` holds at least one folder (a mod is a folder). */
static int has_subdir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    int found = 0;
    struct dirent *e;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[512];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        found = stat(path, &st) == 0 && S_ISDIR(st.st_mode);
    }
    closedir(d);
    return found;
}
static int g_installed;
const char *isaac_switch_game_files_label(void) {
    return g_installed ? "inside the installed title" : ROOT "/guest";
}

/* ---- pads -> XINPUT_STATE -------------------------------------------------- */

static PadState g_pad;              /* the launch screen's: handheld + player 1 */
static int g_pad_ready;

/* When HOME -> Close asked the game to quit (see appletLockExit in main). */
static uint64_t g_exit_tick;

static void players_update(void);
static void vpads_frame(unsigned frame);

void isaac_native_frame_hook(unsigned n) {
    if (!appletMainLoop()) {
        if (!g_exit_tick) g_exit_tick = armGetSystemTick();
        isaac_native_request_quit();
    }
    if (g_pad_ready) {
        padUpdate(&g_pad);
        players_update();
        vpads_frame(n);
    }
}

/* Milliseconds since HOME -> Close, 0 when it was not used. */
static unsigned since_exit_request(void) {
    return g_exit_tick ? (unsigned)(armTicksToNs(armGetSystemTick() - g_exit_tick) / 1000000u) : 0;
}

/* Menus or play: the game's tick only advances in an unpaused run (measured:
 * it holds still while paused and reads 0 in the menus). Mod Config Menu
 * draws over a running game, so it is asked for separately
 * (native_lua_state.c). */
uint32_t isaac_native_game_tick(void);
int isaac_native_input_key(const char *name, int down);
int isaac_native_mod_menu_open(void);
static uint64_t now_ms(void) { return armTicksToNs(armGetSystemTick()) / 1000000u; }
static int in_play(uint32_t tick, uint64_t now) {
    static uint32_t last;
    static uint64_t moved;
    if (tick != last) { last = tick; moved = now; }
    return tick && now - moved < 250;
}

/* Face buttons. In play they keep their place, since they shoot in four
 * directions (bottom shoots down like Xbox A); in the menus they go by label,
 * so A accepts and B goes back as on the console. A held button keeps the
 * meaning it had when pressed, so pausing or resuming mid-press does not turn
 * it into another action.
 *
 * Mod Config Menu selects with the game's button 4 and goes back with 5,
 * which it calls A and B. The game numbers an Xbox pad X 4, B 5, Y 6, A 7
 * (a PC's inputconfigs.dat for an Xbox 360 pad; on the console Switch A, sent
 * as Xbox A, reached MCM's rebind screen as its "Y", 7), so with an Xbox pad
 * MCM selects with X, on PC too. While MCM is open, A goes as Xbox X (4,
 * select) and B as Xbox B (5, back); with a_accepts=0, by position, the
 * bottom button selects and the right one goes back. */
static const struct { u64 sw; uint16_t play, menu, mcm_label, mcm_place; } FACE[] = {
    { HidNpadButton_B, 0x1000, 0x2000, 0x2000, 0x4000 },   /* bottom: A / B (back)   */
    { HidNpadButton_A, 0x2000, 0x1000, 0x4000, 0x2000 },   /* right:  B / A (accept) */
    { HidNpadButton_Y, 0x4000, 0x8000, 0x1000, 0x1000 },   /* left:   X / Y          */
    { HidNpadButton_X, 0x8000, 0x4000, 0x8000, 0x8000 },   /* top:    Y / X          */
};

/* + in play: a tap pauses (START, sent on release), holding it restarts the
 * run through the game's own restart key, R held (measured on PC: a restart
 * after ~70 frames, and another if R stays down, so R goes up as soon as the
 * tick starts over). Outside play + is START as usual. */
static struct { int held, play, r_down, restarted; uint64_t since, start_until; uint32_t tick; } g_plus;

/* ---- settings.ini ---------------------------------------------------------- */
/* sdmc:/switch/isaac-recomp/settings.ini, written with the defaults when it
 * is missing; edit it to change them (key=0 or key=1). */
static int g_switch_glyphs = 1;   /* Switch button glyphs (native_glyphs.c)  */
static int g_a_accepts = 1;       /* menus by label: A accepts, B goes back */
static int g_frame_skip = 1;      /* in play: 0 every frame, 1 when late, 2 always (ISAAC_RENDER_GATE) */
static int g_render_thread = 1;   /* GL on its own core (native_glq.c, ISAAC_NATIVE_GLQ) */
#ifndef ISAAC_NO_STEAM
static int g_steam_sync = 1;      /* sync the saves with Steam Cloud          */
static int g_sync_prompt = 1;     /* ask on a conflict instead of newest-wins */
static int g_auto_upload = 1;     /* upload the saves when the game closes    */
#endif
static int g_launcher = 1;        /* the launch screen, with its Play button  */
static int g_pad_debug, g_pad_setup;
static int g_check_files = 1;     /* no Play while the game's files are incomplete */
static int g_zoom = 100;          /* full screen's zoom, 0..100 (patch 0008)  */
static int g_zoom_new;            /* settings.ini had no zoom line: first start with it */
/* Also in the panel (hold - and press +), whose X writes it back here. */
#define AUTO_UPLOAD_TEXT \
    "# Upload the saves to Steam Cloud when the game closes. In the game,\n" \
    "# hold - and press + for the Steam Cloud panel: it uploads at once (A)\n" \
    "# and turns this on or off (X).\n" \
    "auto_upload=1\n"
static const char SETTINGS_DEFAULT[] =
    "# ISAAC REPENTANCE+ NS1 RECOMP. 1 = on, 0 = off.\n"
    "\n"
    "# Draw Nintendo Switch buttons instead of the Xbox ones.\n"
    "switch_glyphs=1\n"
    "\n"
    "# In menus A accepts and B goes back. 0: by position like an Xbox pad\n"
    "# (the bottom button, B, accepts). In play the buttons always shoot by\n"
    "# position.\n"
    "a_accepts=1\n"
    "\n"
    "# The game updates 30 times a second and draws a second frame between\n"
    "# two updates. Where that does not fit in the time (heavy rooms, the\n"
    "# water floors) the whole game slows down. 1: skip the in-between frame\n"
    "# only then, so the game keeps its speed. 2: always skip it (30 fps,\n"
    "# the most headroom). 0: always draw it.\n"
    "frame_skip=1\n"
    "\n"
    "# Feed the GPU from a second CPU core while the game runs on the first.\n"
    "# 0: everything on one core, as older builds did.\n"
    "render_thread=1\n"
    "\n"
    "# Before the game, a check that its files are on the card and none was\n"
    "# cut short by a copy; Play stays off when they are not. 0: no check.\n"
    "check_game_files=1\n"
    "\n"
    "# Options -> Fullscreen in the game zooms in on the room, as the\n"
    "# console releases do; Fullscreen off is the PC view. How much: 100\n"
    "# shows 426x240 points of the room instead of 480x270, the most the\n"
    "# game allows; 0 makes Fullscreen look like the PC view.\n"
    "zoom=100\n"
    "\n"
#ifndef ISAAC_NO_STEAM
    "# Save sync with Steam Cloud, straight from the console. The launch\n"
    "# screen signs in with a QR code and keeps steam-token.txt next to this\n"
    "# file.\n"
    "steam_sync=1\n"
    "\n"
    "# When the console and the cloud both changed a save, ask on screen.\n"
    "# 0: the newest copy wins without asking.\n"
    "sync_prompt=1\n"
    "\n"
    AUTO_UPLOAD_TEXT
    "\n"
    "# Before the game, a screen with the Steam Cloud sync and a Play button.\n"
    "# 0: sync without a screen (the newest copy wins a conflict) and start\n"
    "# the game straight away.\n"
#else
    "# Before the game, a screen with the file check and a Play button.\n"
    "# 0: start the game straight away.\n"
#endif
    "launcher=1\n"
    "# Log controller changes and join buttons for one short test.\n"
    "pad_debug=0\n"
    "# Open system controller setup before Play (external pads only).\n"
    "pad_setup=0\n";

static const char SETTINGS_ZOOM[] =
    "\n"
    "# Options -> Fullscreen in the game zooms in on the room, as the\n"
    "# console releases do; Fullscreen off is the PC view. How much: 100\n"
    "# shows 426x240 points of the room instead of 480x270, the most the\n"
    "# game allows; 0 makes Fullscreen look like the PC view.\n"
    "zoom=100\n"
;

static void load_settings(void) {
    FILE *f = fopen(ROOT "/settings.ini", "r");
    if (!f) {
        if ((f = fopen(ROOT "/settings.ini", "w"))) { fputs(SETTINGS_DEFAULT, f); fclose(f); }
        return;
    }
    char line[256];
    int has_zoom = 0, has_auto = 0;
    while (fgets(line, sizeof line, f)) {
        char *v = strchr(line, '=');
        if (line[0] == '#' || !v) continue;
        *v++ = 0;
        char *k = line + strspn(line, " \t");
        k[strcspn(k, " \t")] = 0;
        if (!strcmp(k, "switch_glyphs")) g_switch_glyphs = atoi(v) != 0;
        else if (!strcmp(k, "a_accepts")) g_a_accepts = atoi(v) != 0;
        else if (!strcmp(k, "frame_skip")) g_frame_skip = atoi(v);
        else if (!strcmp(k, "render_thread")) g_render_thread = atoi(v) != 0;
#ifndef ISAAC_NO_STEAM
        else if (!strcmp(k, "steam_sync")) g_steam_sync = atoi(v) != 0;
        else if (!strcmp(k, "sync_prompt")) g_sync_prompt = atoi(v) != 0;
        else if (!strcmp(k, "auto_upload")) { g_auto_upload = atoi(v) != 0; has_auto = 1; }
#endif
        else if (!strcmp(k, "check_game_files")) g_check_files = atoi(v) != 0;
        else if (!strcmp(k, "launcher")) g_launcher = atoi(v) != 0;
        else if (!strcmp(k, "pad_debug")) g_pad_debug = atoi(v) != 0;
        else if (!strcmp(k, "pad_setup")) g_pad_setup = atoi(v) != 0;
        else if (!strcmp(k, "zoom")) { g_zoom = atoi(v); has_zoom = 1; }
    }
    fclose(f);
    if (g_zoom < 0) g_zoom = 0;
    if (g_zoom > 100) g_zoom = 100;
    /* A settings.ini from before the zoom: add its line, and turn the game's
     * Fullscreen on this once so the default is the console's view. */
    if (!has_zoom && (f = fopen(ROOT "/settings.ini", "a"))) {
        fputs(SETTINGS_ZOOM, f);
        fclose(f);
        g_zoom_new = 1;
    }
#ifndef ISAAC_NO_STEAM
    if (!has_auto && (f = fopen(ROOT "/settings.ini", "a"))) {
        fputs("\n" AUTO_UPLOAD_TEXT, f);
        fclose(f);
    }
#else
    (void)has_auto;
#endif
}

/* Rewrites one `key=value` line of settings.ini, the comments kept; added at
 * the end when it is not there. */
static void settings_set(const char *key, int value) {
    FILE *f = fopen(ROOT "/settings.ini", "r");
    char *text = NULL;
    size_t len = 0, cap = 0;
    char line[512];
    int done = 0;
    size_t klen = strlen(key);
    while (f && fgets(line, sizeof line, f)) {
        char out[540];
        const char *k = line + strspn(line, " \t");
        if (!done && line[0] != '#' && !strncmp(k, key, klen) && (k[klen] == '=' || k[klen] == ' ')) {
            snprintf(out, sizeof out, "%s=%d\n", key, value);
            done = 1;
        } else {
            snprintf(out, sizeof out, "%s", line);
        }
        size_t n = strlen(out);
        if (len + n + 1 > cap) {
            cap = (len + n + 1) * 2;
            char *t = realloc(text, cap);
            if (!t) { free(text); fclose(f); return; }
            text = t;
        }
        memcpy(text + len, out, n + 1);
        len += n;
    }
    if (f) fclose(f);
    if ((f = fopen(ROOT "/settings.ini", "w"))) {
        if (text) fputs(text, f);
        if (!done) fprintf(f, "%s=%d\n", key, value);
        fclose(f);
    }
    free(text);
}
#define PLUS_TAP_MS 400

/* ---- players ----------------------------------------------------------------
 * Local co-op: the game polls XInput slots 0..3 and a second, third or fourth
 * controller joins a run with + (START, the game's JoinMultiplayer). Each slot
 * is one Switch controller (npad): the handheld console, a Pro Controller, a
 * pair of Joy-Con or a single Joy-Con held sideways.
 *
 * The four slots are plugged in from the start, idle until a controller takes
 * one: the game only sets up a pad it finds when it starts (measured on PC: a
 * slot that appears later logs "Gamepad Connected:" and nothing else, and its
 * buttons never reach a menu or a run). A controller keeps its slot while it
 * is connected; a new one takes first a slot whose controller went away (so
 * pulling the Joy-Con off the console, handheld -> pair, stays player 1, and
 * a controller that comes back is its player again) and else the lowest
 * unused one.
 *
 * Detached Joy-Con start as a pair, one player, as on the console. SL+SR on
 * one of them splits the pair into two players, each holding one Joy-Con
 * sideways (the gesture of the console's own controller screen); holding L
 * (or ZL) on a single left one and R (or ZR) on a single right one together
 * joins them again. Pairs split here are joined back when the game closes. */
#define MAX_PLAYERS 4
#define NPADS 5
#define MERGE_HOLD_MS 600
static const HidNpadIdType NPAD_IDS[NPADS] = {
    HidNpadIdType_Handheld, HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4,
};
static PadState g_npad[NPADS];
static u64 g_npad_latch[NPADS];     /* held when it took a slot: ignored until let go */
static struct player {
    int npad;                       /* index in NPAD_IDS, -1: nobody */
    uint64_t lost;                  /* when its controller went away, 0 while there */
    uint16_t face[4];
    uint32_t packet;
    uint64_t joining;               /* + pressed in a run: the join wheel, until A or B */
    int plus_down;
    uint16_t logged_join;
} g_player[MAX_PLAYERS] = { {.npad = -1}, {.npad = -1}, {.npad = -1}, {.npad = -1} };
static struct { HidNpadIdType a, b; } g_split[MAX_PLAYERS];
static int g_nsplit;
static uint64_t g_gesture_quiet, g_merge_since;
static int g_vpads;                 /* ISAAC_VPADS: 1 on, -1 hiddbg failed */

static uint64_t now_ms(void);
void isaac_native_stage(const char *fmt, ...);

static int npad_index(HidNpadIdType id) {
    for (int i = 0; i < NPADS; ++i) if (NPAD_IDS[i] == id) return i;
    return -1;
}

static const char *style_name(u32 st) {
    if (st & HidNpadStyleTag_NpadHandheld) return "handheld";
    if (st & HidNpadStyleTag_NpadFullKey) return "Pro Controller";
    if (st & HidNpadStyleTag_NpadJoyDual) return "Joy-Con pair";
    if (st & HidNpadStyleTag_NpadJoyLeft) return "left Joy-Con (sideways)";
    if (st & HidNpadStyleTag_NpadJoyRight) return "right Joy-Con (sideways)";
    return "controller";
}

#ifndef ISAAC_PAD_BUILD
#define ISAAC_PAD_BUILD "manual"
#endif

/* Observe the same per-ID state in the launcher and in play. Never assign
 * players or run SL+SR gestures while the launcher owns the input. */
static void pad_trace(const char *phase, int i, int force) {
    static u32 last_style[NPADS], last_attr[NPADS], last_raw[NPADS];
    static u64 last_buttons[NPADS];
    static unsigned changes;
    if (!g_pad_debug || changes >= 160) return;
    PadState *pad = &g_npad[i];
    u32 raw = hidGetNpadStyleSet(NPAD_IDS[i]);
    u32 st = padGetStyleSet(pad), attr = padGetAttributes(pad);
    u64 b = padGetButtons(pad) & (HidNpadButton_Plus | HidNpadButton_Minus |
        HidNpadButton_A | HidNpadButton_B | HidNpadButton_X | HidNpadButton_Y |
        HidNpadButton_LeftSL | HidNpadButton_LeftSR | HidNpadButton_RightSL | HidNpadButton_RightSR);
    if (!force && raw == last_raw[i] && st == last_style[i] && attr == last_attr[i] && b == last_buttons[i]) return;
    last_raw[i] = raw;
    last_style[i] = st;
    last_attr[i] = attr;
    last_buttons[i] = b;
    isaac_native_stage("pads: %llu %s id=%d rawStyle=%x style=%x attr=%x connected=%d buttons=%llx focus=%d",
        (unsigned long long)now_ms(), phase, (int)NPAD_IDS[i], raw, st, attr, (int)padIsConnected(pad),
        (unsigned long long)b, (int)appletGetFocusState());
    if (++changes == 160) isaac_native_stage("pads: HID trace limit reached");
}

static void pads_snapshot(const char *phase, int force) {
    if (!g_pad_debug) return;
    for (int i = 0; i < NPADS; ++i) {
        padUpdate(&g_npad[i]);
        pad_trace(phase, i, force);
    }
}

static void pads_init(void) {
    isaac_native_stage("pads: coop-probe-1 build=%s slots=%d type=%d mode=%d debug=%d setup=%d",
        ISAAC_PAD_BUILD, MAX_PLAYERS, (int)appletGetAppletType(), (int)appletGetOperationMode(),
        g_pad_debug, g_pad_setup);
    /* A pre-activation zero is inconclusive. Only compare with later samples. */
    if (g_pad_debug && hidGetSharedmemAddr()) {
        u32 raw[NPADS];
        for (int i = 0; i < NPADS; ++i) raw[i] = hidGetNpadStyleSet(NPAD_IDS[i]);
        isaac_native_stage("pads: before_config rawStyle HH,No1..4=%x,%x,%x,%x,%x",
            raw[0], raw[1], raw[2], raw[3], raw[4]);
    }
    padConfigureInput(MAX_PLAYERS, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    for (int i = 0; i < NPADS; ++i) padInitialize(&g_npad[i], NPAD_IDS[i]);
    pads_snapshot("configured", 1);
    Result rc = hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
    u32 styles = 0;
    Result sr = hidGetSupportedNpadStyleSet(&styles);
    isaac_native_stage("pads: hold_rc=%x styles_rc=%x styles=%x", rc, sr, styles);
    pads_snapshot("hold", 1);
    g_pad_ready = 1;
}

/* Explicit opt-in before the launcher's framebuffer and workers. Multiplayer
 * ControllerSupport excludes handheld mode. Cancel/failure is non-fatal. */
static void pads_setup_external(void) {
    HidLaControllerSupportArg arg;
    HidLaControllerSupportResultInfo info = {0};
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min = 1;
    arg.hdr.player_count_max = MAX_PLAYERS;
    arg.hdr.enable_take_over_connection = 1;
    arg.hdr.enable_permit_joy_dual = 1;
    arg.hdr.enable_single_mode = 0;
    pads_snapshot("before_setup", 1);
    Result rc = hidLaShowControllerSupport(&info, &arg);
    isaac_native_stage("pads: setup rc=%x count=%d", rc, R_SUCCEEDED(rc) ? (int)info.player_count : -1);
    pads_snapshot("after_setup", 1);
    /* A used to confirm the applet must not also select Play. */
    padUpdate(&g_pad);
}

/* SL+SR on a Joy-Con of a pair: the pair becomes two players. The one that
 * pressed moves to a new controller number, the other keeps this player. */
static void gesture_split(int i, u64 b, uint64_t now) {
    const u64 lsl = HidNpadButton_LeftSL | HidNpadButton_LeftSR;
    const u64 rsl = HidNpadButton_RightSL | HidNpadButton_RightSR;
    int left = (b & lsl) == lsl, right = (b & rsl) == rsl;
    if (!left && !right) return;
    HidNpadIdType id = NPAD_IDS[i], dest = id;
    bool moved = false;
    Result rc = hidSetNpadJoyAssignmentModeSingleWithDestination(
        id, left ? HidNpadJoyDeviceType_Right : HidNpadJoyDeviceType_Left, &moved, &dest);
    isaac_native_stage("pads: SL+SR on the %s Joy-Con of npad %d: split rc=0x%x moved=%d to npad %d",
                       left ? "left" : "right", (int)id, rc, (int)moved, (int)dest);
    fprintf(stderr, "[pads] split npad %d (%s pressed) rc=0x%x moved=%d dest=%d\n",
            (int)id, left ? "left" : "right", rc, (int)moved, (int)dest);
    g_gesture_quiet = now + 1000;
    if (R_SUCCEEDED(rc) && moved) {
        /* the half that moved lands on a number still in pair mode, a pair
         * with one Joy-Con (measured with hiddbg): make it single too */
        Result rc2 = hidSetNpadJoyAssignmentModeSingle(dest, left ? HidNpadJoyDeviceType_Left
                                                                  : HidNpadJoyDeviceType_Right);
        isaac_native_stage("pads: npad %d single rc=0x%x", (int)dest, rc2);
        fprintf(stderr, "[pads] npad %d single rc=0x%x\n", (int)dest, rc2);
        if (g_nsplit < MAX_PLAYERS) {
            g_split[g_nsplit].a = id;
            g_split[g_nsplit].b = dest;
            ++g_nsplit;
        }
    }
    /* what is held now reaches the game only once let go */
    g_npad_latch[i] = ~0ull;
    int d = npad_index(dest);
    if (d >= 0) g_npad_latch[d] = ~0ull;
}

/* L/ZL on a single left Joy-Con and R/ZR on a single right one, both held
 * MERGE_HOLD_MS: one pair again, on the lower player's controller. */
static void gesture_merge(uint64_t now) {
    int l = -1, r = -1;
    for (int i = 1; i < NPADS; ++i) {
        if (!padIsConnected(&g_npad[i])) continue;
        u32 st = padGetStyleSet(&g_npad[i]);
        u64 b = padGetButtons(&g_npad[i]);
        if ((st & HidNpadStyleTag_NpadJoyLeft) && !(st & HidNpadStyleTag_NpadJoyDual) &&
            (b & (HidNpadButton_L | HidNpadButton_ZL))) l = i;
        if ((st & HidNpadStyleTag_NpadJoyRight) && !(st & HidNpadStyleTag_NpadJoyDual) &&
            (b & (HidNpadButton_R | HidNpadButton_ZR))) r = i;
    }
    if (l < 0 || r < 0) { g_merge_since = 0; return; }
    if (!g_merge_since) { g_merge_since = now; return; }
    if (now - g_merge_since < MERGE_HOLD_MS) return;
    g_merge_since = 0;
    int pl = MAX_PLAYERS, pr = MAX_PLAYERS;
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        if (g_player[p].npad == l) pl = p;
        if (g_player[p].npad == r) pr = p;
    }
    HidNpadIdType a = NPAD_IDS[pl <= pr ? l : r], b = NPAD_IDS[pl <= pr ? r : l];
    Result rc = hidMergeSingleJoyAsDualJoy(a, b);
    isaac_native_stage("pads: L+R on single Joy-Con npads %d and %d: joined rc=0x%x", (int)a, (int)b, rc);
    fprintf(stderr, "[pads] merge npads %d+%d rc=0x%x\n", (int)a, (int)b, rc);
    g_gesture_quiet = now + 1000;
    g_npad_latch[l] = g_npad_latch[r] = ~0ull;
}

static void players_update(void) {
    uint64_t now = now_ms();
    static int first = 1;
    for (int i = 0; i < NPADS; ++i) {
        padUpdate(&g_npad[i]);
        pad_trace("game", i, first);
        g_npad_latch[i] &= padGetButtons(&g_npad[i]);
    }
    first = 0;
    int taken[NPADS] = {0};
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        struct player *pl = &g_player[p];
        if (pl->npad < 0) continue;
        if (padIsConnected(&g_npad[pl->npad])) {
            if (pl->lost) {
                g_npad_latch[pl->npad] = padGetButtons(&g_npad[pl->npad]);
                isaac_native_stage("pads: player %d back on npad %d", p + 1, (int)NPAD_IDS[pl->npad]);
            }
            pl->lost = 0;
            taken[pl->npad] = 1;
        } else if (!pl->lost) {
            pl->lost = now ? now : 1;
            pl->joining = 0;
            pl->plus_down = 0;
            pl->logged_join = 0;
            memset(pl->face, 0, sizeof pl->face);
            if (p == 0) {
                int release = g_plus.r_down;
                memset(&g_plus, 0, sizeof g_plus);
                g_plus.r_down = release;
            }
            isaac_native_stage("pads: player %d lost npad %d", p + 1, (int)NPAD_IDS[pl->npad]);
            fprintf(stderr, "[pads] player %d lost npad %d\n", p + 1, (int)NPAD_IDS[pl->npad]);
        }
    }
    for (int i = 0; i < NPADS; ++i) {
        if (taken[i] || !padIsConnected(&g_npad[i])) continue;
        /* a slot whose controller went away first, else the lowest unused one */
        int slot = -1;
        for (int p = 0; p < MAX_PLAYERS && slot < 0; ++p) if (g_player[p].npad >= 0 && g_player[p].lost) slot = p;
        for (int p = 0; p < MAX_PLAYERS && slot < 0; ++p) if (g_player[p].npad < 0) slot = p;
        if (slot < 0) continue;
        g_player[slot].npad = i;
        g_player[slot].lost = 0;
        memset(g_player[slot].face, 0, sizeof g_player[slot].face);
        g_npad_latch[i] = padGetButtons(&g_npad[i]);
        taken[i] = 1;
        u32 st = padGetStyleSet(&g_npad[i]);
        isaac_native_stage("pads: player %d is npad %d, %s", slot + 1, (int)NPAD_IDS[i], style_name(st));
        fprintf(stderr, "[pads] player %d = npad %d (%s)\n", slot + 1, (int)NPAD_IDS[i], style_name(st));
    }
    if (g_player[0].lost && g_plus.r_down && isaac_native_input_key("r", 0)) g_plus.r_down = 0;
    if (now < g_gesture_quiet) return;
    for (int i = 1; i < NPADS; ++i) {
        if (!padIsConnected(&g_npad[i])) continue;
        if (padGetStyleSet(&g_npad[i]) & HidNpadStyleTag_NpadJoyDual) {
            gesture_split(i, padGetButtons(&g_npad[i]), now);
            if (now < g_gesture_quiet) return;
        }
    }
    gesture_merge(now);
}

/* ---- virtual controllers for tests (ISAAC_VPADS) -----------------------------
 * Joy-Con and Pro Controllers that exist only on the console's debug HID
 * service (hiddbg), for testing co-op without the controllers, say on a Switch
 * Lite. They go through the system like real ones (npad numbers, pairs, the
 * horizontal hold), so the players code above sees what it would see.
 *   ISAAC_VPADS="frame:dev:what[:hold],..."   dev 0..3
 * what: left / right / pro plugs a device in, unplug takes it away; a button
 * (a b x y l r zl zr plus minus ls rs up down dleft dright sl sr, SL/SR on
 * that Joy-Con's own rail) or its stick pushed (sup sdown sleft sright, the
 * Joy-Con's own axes) is held `hold` frames (default 6); split does what SL+SR
 * does to a pair (hiddbg cannot press SL/SR: measured, they never reach the
 * npad). ISAAC_VPADS=@<file> reads the items from a file, one per line, where
 * a line shots=... sets ISAAC_NATIVE_SHOTS (a launch's arguments are cut at a
 * few hundred bytes). Every npad's state is printed when it changes. Needs
 * hid:dbg (homebrew through hbloader has it). */
#define VPADS 4
static struct vpad_ev { int frame, dev, to; int what; u64 bits; s32 sx, sy; } *g_vev;
static size_t g_nvev;
static struct { HiddbgHdlsHandle h; int type; int on; HiddbgHdlsState last; } g_vdev[VPADS];
static HiddbgHdlsSessionId g_vsess;
static void *g_vwork;
enum { VP_LEFT = 1, VP_RIGHT, VP_PRO, VP_UNPLUG, VP_BUTTON, VP_STICK, VP_SPLIT };
#define VP_SL (1ull << 63)               /* that Joy-Con's own SL / SR */
#define VP_SR (1ull << 62)

static void vpads_init(const char *spec) {
    static const struct { const char *name; int what; u64 bits; s32 sx, sy; } N[] = {
        {"left", VP_LEFT, 0, 0, 0}, {"right", VP_RIGHT, 0, 0, 0}, {"pro", VP_PRO, 0, 0, 0},
        {"unplug", VP_UNPLUG, 0, 0, 0},
        {"a", VP_BUTTON, HidNpadButton_A, 0, 0}, {"b", VP_BUTTON, HidNpadButton_B, 0, 0},
        {"x", VP_BUTTON, HidNpadButton_X, 0, 0}, {"y", VP_BUTTON, HidNpadButton_Y, 0, 0},
        {"l", VP_BUTTON, HidNpadButton_L, 0, 0}, {"r", VP_BUTTON, HidNpadButton_R, 0, 0},
        {"zl", VP_BUTTON, HidNpadButton_ZL, 0, 0}, {"zr", VP_BUTTON, HidNpadButton_ZR, 0, 0},
        {"plus", VP_BUTTON, HidNpadButton_Plus, 0, 0}, {"minus", VP_BUTTON, HidNpadButton_Minus, 0, 0},
        {"ls", VP_BUTTON, HidNpadButton_StickL, 0, 0}, {"rs", VP_BUTTON, HidNpadButton_StickR, 0, 0},
        {"up", VP_BUTTON, HidNpadButton_Up, 0, 0}, {"down", VP_BUTTON, HidNpadButton_Down, 0, 0},
        {"dleft", VP_BUTTON, HidNpadButton_Left, 0, 0}, {"dright", VP_BUTTON, HidNpadButton_Right, 0, 0},
        {"sl", VP_BUTTON, VP_SL, 0, 0}, {"sr", VP_BUTTON, VP_SR, 0, 0}, {"split", VP_SPLIT, 0, 0, 0},
        {"sup", VP_STICK, 0, 0, JOYSTICK_MAX}, {"sdown", VP_STICK, 0, 0, JOYSTICK_MIN},
        {"sleft", VP_STICK, 0, JOYSTICK_MIN, 0}, {"sright", VP_STICK, 0, JOYSTICK_MAX, 0},
    };
    /* @file: the items one per line or comma-separated (a launch's arguments
     * are short); a line shots=... sets ISAAC_NATIVE_SHOTS */
    char *copy = NULL, *save = NULL;
    if (spec[0] == '@') {
        FILE *fp = fopen(spec + 1, "r");
        char line[512];
        size_t len = 0;
        copy = calloc(1, 1);
        while (fp && copy && fgets(line, sizeof line, fp)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "shots=", 6)) { setenv("ISAAC_NATIVE_SHOTS", line + 6, 1); continue; }
            if (line[0] == '#' || !line[0]) continue;
            char *t = realloc(copy, len + strlen(line) + 2);
            if (!t) break;
            copy = t;
            len += (size_t)sprintf(copy + len, "%s,", line);
        }
        if (fp) fclose(fp);
        else fprintf(stderr, "[vpads] cannot open %s\n", spec + 1);
    } else {
        copy = strdup(spec);
    }
    if (!copy) return;
    for (char *item = strtok_r(copy, ",", &save); item; item = strtok_r(NULL, ",", &save)) {
        char *f[4] = {0}, *s2 = NULL;
        int n = 0;
        for (char *q = strtok_r(item, ":", &s2); q && n < 4; q = strtok_r(NULL, ":", &s2)) f[n++] = q;
        size_t k = 0;
        while (n >= 3 && k < sizeof N / sizeof N[0] && strcmp(N[k].name, f[2])) ++k;
        int dev = n >= 3 ? atoi(f[1]) : -1;
        if (dev < 0 || dev >= VPADS || k == sizeof N / sizeof N[0]) {
            fprintf(stderr, "[vpads] bad item '%s'\n", item);
            continue;
        }
        struct vpad_ev *t = realloc(g_vev, (g_nvev + 1) * sizeof *g_vev);
        if (!t) break;
        g_vev = t;
        int hold = f[3] ? atoi(f[3]) : 6;
        g_vev[g_nvev++] = (struct vpad_ev){ atoi(f[0]), dev, atoi(f[0]) + (hold < 1 ? 1 : hold),
                                            N[k].what, N[k].bits, N[k].sx, N[k].sy };
    }
    free(copy);
    Result rc = hiddbgInitialize();
    if (R_SUCCEEDED(rc)) {
        g_vwork = aligned_alloc(0x1000, 0x1000);
        rc = g_vwork ? hiddbgAttachHdlsWorkBuffer(&g_vsess, g_vwork, 0x1000) : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    }
    /* the console keeps Joy-Con assignments between programs: start from pairs */
    for (int i = 1; i < NPADS; ++i) hidSetNpadJoyAssignmentModeDual(NPAD_IDS[i]);
    isaac_native_stage("vpads: %zu events, hiddbg rc=0x%x", g_nvev, rc);
    fprintf(stderr, "[vpads] %zu events, hiddbg rc=0x%x\n", g_nvev, rc);
    g_vpads = R_SUCCEEDED(rc) ? 1 : -1;
}

static void vpads_plug(int d, int what) {
    HiddbgHdlsDeviceInfo info = {0};
    info.deviceType = what == VP_LEFT ? HidDeviceType_JoyLeft2 : what == VP_RIGHT ? HidDeviceType_JoyRight1
                                                                                  : HidDeviceType_FullKey3;
    info.npadInterfaceType = HidNpadInterfaceType_Bluetooth;
    info.singleColorBody = what == VP_LEFT ? 0xFFFFC80A : what == VP_RIGHT ? 0xFF3C5AFF : 0xFF323232;
    info.singleColorButtons = 0xFF000000;
    info.colorLeftGrip = info.colorRightGrip = info.singleColorBody;
    Result rc = hiddbgAttachHdlsVirtualDevice(&g_vdev[d].h, &info);
    g_vdev[d].type = what;
    g_vdev[d].on = R_SUCCEEDED(rc);
    memset(&g_vdev[d].last, 0xff, sizeof g_vdev[d].last);
    isaac_native_stage("vpads: device %d plugged in as %s rc=0x%x", d,
                       what == VP_LEFT ? "left Joy-Con" : what == VP_RIGHT ? "right Joy-Con" : "Pro Controller", rc);
    fprintf(stderr, "[vpads] device %d type %d rc=0x%x\n", d, what, rc);
}

static void vpads_frame(unsigned frame) {
    if (g_vpads <= 0) return;
    HiddbgHdlsState st[VPADS];
    memset(st, 0, sizeof st);
    for (size_t i = 0; i < g_nvev; ++i) {
        struct vpad_ev *e = &g_vev[i];
        if ((e->what == VP_LEFT || e->what == VP_RIGHT || e->what == VP_PRO) && (int)frame == e->frame) {
            if (!g_vdev[e->dev].on) vpads_plug(e->dev, e->what);
        } else if (e->what == VP_UNPLUG && (int)frame == e->frame && g_vdev[e->dev].on) {
            Result rc = hiddbgDetachHdlsVirtualDevice(g_vdev[e->dev].h);
            g_vdev[e->dev].on = 0;
            isaac_native_stage("vpads: device %d unplugged rc=0x%x", e->dev, rc);
        } else if (e->what == VP_SPLIT && (int)frame == e->frame) {
            /* hiddbg drops SL/SR (bits 20-27 of its state are masked): do what
             * SL+SR on this pair's left Joy-Con does */
            for (int i = 1; i < NPADS; ++i)
                if (padIsConnected(&g_npad[i]) && (padGetStyleSet(&g_npad[i]) & HidNpadStyleTag_NpadJoyDual)) {
                    gesture_split(i, HidNpadButton_LeftSL | HidNpadButton_LeftSR, now_ms());
                    break;
                }
        } else if ((int)frame >= e->frame && (int)frame < e->to) {
            HiddbgHdlsState *s = &st[e->dev];
            if (e->what == VP_BUTTON) {
                u64 b = e->bits;
                int left = g_vdev[e->dev].type == VP_LEFT;
                if (b == VP_SL) b = left ? HidNpadButton_LeftSL : HidNpadButton_RightSL;
                if (b == VP_SR) b = left ? HidNpadButton_LeftSR : HidNpadButton_RightSR;
                s->buttons |= b;
            } else if (e->what == VP_STICK) {
                HidAnalogStickState *a = g_vdev[e->dev].type == VP_RIGHT ? &s->analog_stick_r : &s->analog_stick_l;
                if (e->sx) a->x = e->sx;
                if (e->sy) a->y = e->sy;
            }
        }
    }
    for (int d = 0; d < VPADS; ++d) {
        if (!g_vdev[d].on) continue;
        st[d].battery_level = 4;
        st[d].flags = 1;                               /* powered */
        if (!memcmp(&st[d], &g_vdev[d].last, sizeof st[d])) continue;
        Result rc = hiddbgSetHdlsState(g_vdev[d].h, &st[d]);
        g_vdev[d].last = st[d];
        fprintf(stderr, "[vpads] frame %u device %d buttons 0x%llx stick %d,%d/%d,%d rc=0x%x\n", frame, d,
                (unsigned long long)st[d].buttons, st[d].analog_stick_l.x, st[d].analog_stick_l.y,
                st[d].analog_stick_r.x, st[d].analog_stick_r.y, rc);
    }
    /* what the npads read: style, buttons, both sticks, on every change */
    static struct { u32 st; u64 b; s32 v[4]; int c; } seen[NPADS];
    for (int i = 0; i < NPADS; ++i) {
        PadState *pad = &g_npad[i];
        HidAnalogStickState l = padGetStickPos(pad, 0), r = padGetStickPos(pad, 1);
        int c = padIsConnected(pad);
        u32 sty = c ? padGetStyleSet(pad) : 0;
        u64 b = c ? padGetButtons(pad) & ~(u64)0xff0000 : 0;   /* without the stick-as-button bits */
        s32 v[4] = { l.x / 8192, l.y / 8192, r.x / 8192, r.y / 8192 };
        if (seen[i].c == c && seen[i].st == sty && seen[i].b == b && !memcmp(seen[i].v, v, sizeof v)) continue;
        seen[i].c = c; seen[i].st = sty; seen[i].b = b; memcpy(seen[i].v, v, sizeof v);
        fprintf(stderr, "[npad] frame %u npad %d %s style 0x%x mode %d buttons 0x%llx sticks %d,%d/%d,%d\n",
                frame, (int)NPAD_IDS[i], c ? "on" : "off", sty, (int)hidGetNpadJoyAssignment(NPAD_IDS[i]),
                (unsigned long long)b, l.x, l.y, r.x, r.y);
    }
}

static void vpads_exit(void) {
    if (g_vpads <= 0) return;
    for (int d = 0; d < VPADS; ++d) if (g_vdev[d].on) hiddbgDetachHdlsVirtualDevice(g_vdev[d].h);
    hiddbgReleaseHdlsWorkBuffer(g_vsess);
    hiddbgExit();
    g_vpads = 0;
}

/* Pairs split during the game are joined back for whatever runs next. */
static void pads_restore(void) {
    for (int k = 0; k < g_nsplit; ++k) {
        Result rc = hidMergeSingleJoyAsDualJoy(g_split[k].a, g_split[k].b);
        isaac_native_stage("pads: rejoin npads %d+%d rc=0x%x", (int)g_split[k].a, (int)g_split[k].b, rc);
    }
    g_nsplit = 0;
}

/* A Joy-Con on its own, held sideways with SL and SR on top: its buttons as
 * the buttons in the same place on a full controller (the right one is A, the
 * bottom one B, the left one Y, the top one X), + or - as + (pause, join), SL
 * as L (bomb), SR as R (active item) and the stick click as ZL (pill/card);
 * dropping (ZR) has no button left. The console reports a single Joy-Con's
 * buttons and stick as they sit on it, the horizontal hold notwithstanding
 * (measured with hiddbg Joy-Con: A came as A, the stick's +x as +x), so both
 * are turned here: the left one a quarter turn anticlockwise, the right one
 * clockwise. */
static u64 sideways(u64 b, u32 st) {
    static const struct { u64 from, to; } LEFT[] = {
        { HidNpadButton_Down, HidNpadButton_A }, { HidNpadButton_Left, HidNpadButton_B },
        { HidNpadButton_Up, HidNpadButton_Y }, { HidNpadButton_Right, HidNpadButton_X },
        { HidNpadButton_Minus, HidNpadButton_Plus }, { HidNpadButton_StickL, HidNpadButton_ZL },
        { HidNpadButton_LeftSL, HidNpadButton_L }, { HidNpadButton_LeftSR, HidNpadButton_R },
    }, RIGHT[] = {
        { HidNpadButton_X, HidNpadButton_A }, { HidNpadButton_A, HidNpadButton_B },
        { HidNpadButton_B, HidNpadButton_Y }, { HidNpadButton_Y, HidNpadButton_X },
        { HidNpadButton_Plus, HidNpadButton_Plus }, { HidNpadButton_StickR, HidNpadButton_ZL },
        { HidNpadButton_RightSL, HidNpadButton_L }, { HidNpadButton_RightSR, HidNpadButton_R },
    };
    int left = (st & HidNpadStyleTag_NpadJoyLeft) != 0;
    const __typeof__(LEFT[0]) *m = left ? LEFT : RIGHT;
    u64 o = 0;
    for (int k = 0; k < 8; ++k) if (b & m[k].from) o |= m[k].to;
    return o;
}

/* Player `slot`'s buttons and sticks, in the layout of a full controller.
 * 1: a controller; 0: none (the slot stays plugged in, idle). */
static int player_input(int slot, u64 *b, HidAnalogStickState *l, HidAnalogStickState *r) {
    const struct player *pl = &g_player[slot];
    *b = 0;
    memset(l, 0, sizeof *l);
    memset(r, 0, sizeof *r);
    if (pl->npad < 0 || pl->lost) return 0;
    PadState *pad = &g_npad[pl->npad];
    u32 st = padGetStyleSet(pad);
    u64 raw = padGetButtons(pad) & ~g_npad_latch[pl->npad];
    if ((st & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight)) &&
        !(st & (HidNpadStyleTag_NpadJoyDual | HidNpadStyleTag_NpadHandheld | HidNpadStyleTag_NpadFullKey))) {
        int left = (st & HidNpadStyleTag_NpadJoyLeft) != 0;
        HidAnalogStickState p = padGetStickPos(pad, left ? 0 : 1);
        *b = sideways(raw, st);
        l->x = left ? -p.y : p.y;          /* left: up is the stick's right; right: its left */
        l->y = left ? p.x : -p.x;
    } else {
        *b = raw;
        *l = padGetStickPos(pad, 0);
        *r = padGetStickPos(pad, 1);
    }
    return 1;
}

#ifndef ISAAC_NO_STEAM
static int panel_pad(u64 b, int play, uint64_t now);
#endif

int isaac_native_script_pad(int slot, uint8_t *out);

int isaac_native_pad_state(int slot, uint8_t *out) {
    if (isaac_native_script_pad(slot, out)) return 1;
    if (slot < 0 || slot >= MAX_PLAYERS || !g_pad_ready) return 0;
    u64 b;
    HidAnalogStickState l, r;
    struct player *pl = &g_player[slot];
    if (g_pad_debug) {
        static unsigned polled;
        if (!(polled & (1u << slot))) {
            isaac_native_stage("pads: first XInput poll slot=%d", slot);
            polled |= 1u << slot;
        }
    }
    if (!player_input(slot, &b, &l, &r)) {     /* idle: plugged in, nothing pressed */
        ++pl->packet;
        memset(out, 0, 16);
        memcpy(out, &pl->packet, 4);
        return 1;
    }
    uint64_t now = now_ms();
    uint32_t tick = isaac_native_game_tick();
    int play = in_play(tick, now), mcm = isaac_native_mod_menu_open();
    if (mcm) play = 0;
    uint16_t w = 0;
#ifndef ISAAC_NO_STEAM
    /* The Steam Cloud panel has the pad while it is up: the game gets a
     * neutral one (and START once, to pause a run, when it opens). */
    if (slot == 0 && panel_pad(b, play, now)) {
        if (now < g_plus.start_until) w |= 0x0010;
        ++pl->packet;
        memset(out, 0, 16);
        memcpy(out + 0, &pl->packet, 4);
        memcpy(out + 4, &w, 2);
        return 1;
    }
#endif
    if (b & HidNpadButton_Up) w |= 0x0001;
    if (b & HidNpadButton_Down) w |= 0x0002;
    if (b & HidNpadButton_Left) w |= 0x0004;
    if (b & HidNpadButton_Right) w |= 0x0008;
    if (b & HidNpadButton_Minus) w |= 0x0020;     /* BACK */
    if (b & HidNpadButton_StickL) w |= 0x0040;
    if (b & HidNpadButton_StickR) w |= 0x0080;
    if (b & HidNpadButton_L) w |= 0x0100;
    if (b & HidNpadButton_R) w |= 0x0200;
    /* A player joining a run picks a character on a wheel while the run goes
     * on: by position, A (right) would be Xbox B and leave the wheel. From
     * their + until A or B (accept or back), their buttons go by label. */
    if (pl->joining && now - pl->joining > 30000) pl->joining = 0;
    int wheel = pl->joining != 0;
    for (int i = 0; i < 4; ++i) {
        if (!(b & FACE[i].sw)) { pl->face[i] = 0; continue; }
        if (!pl->face[i]) {
            pl->face[i] = mcm ? (g_a_accepts ? FACE[i].mcm_label : FACE[i].mcm_place)
                        : (play && !wheel) || !g_a_accepts ? FACE[i].play : FACE[i].menu;
            if (wheel && (FACE[i].sw & (HidNpadButton_A | HidNpadButton_B))) pl->joining = 0;
        }
        w |= pl->face[i];
    }

    if (slot != 0) {
        /* + pauses for everyone (and joins); holding it restarts only for player 1 */
        int plus = (b & HidNpadButton_Plus) != 0;
        if (plus && !pl->plus_down && play) pl->joining = now ? now : 1;
        pl->plus_down = plus;
        if (plus) w |= 0x0010;
    } else if (b & HidNpadButton_Plus) {
        if (!g_plus.held) {
            g_plus.held = 1;
            g_plus.play = play;
            g_plus.since = now;
            g_plus.tick = tick;
            g_plus.restarted = 0;
        }
        if (!g_plus.play) {
            w |= 0x0010;                              /* START */
        } else if (!g_plus.restarted) {
            if (!g_plus.r_down && isaac_native_input_key("r", 1)) g_plus.r_down = 1;
            if (tick < g_plus.tick) g_plus.restarted = 1;  /* a new run */
            else g_plus.tick = tick;
        }
    } else if (g_plus.held) {
        g_plus.held = 0;
        if (g_plus.play && !g_plus.restarted && now - g_plus.since < PLUS_TAP_MS)
            g_plus.start_until = now + 100;
    }
    if (slot == 0) {
        if (g_plus.r_down && (!g_plus.held || g_plus.restarted) && isaac_native_input_key("r", 0))
            g_plus.r_down = 0;
        if (now < g_plus.start_until) w |= 0x0010;
    }

    if (g_pad_debug && slot != 0) {
        static unsigned events;
        uint16_t join = w & 0x3010;
        if (events < 64 && join != pl->logged_join) {
            isaac_native_stage("pads: %llu xinput slot=%d id=%d w=%04x play=%d wheel=%d",
                (unsigned long long)now, slot, (int)NPAD_IDS[pl->npad], (unsigned)w, play, wheel);
            if (++events == 64) isaac_native_stage("pads: XInput trace limit reached");
        }
        pl->logged_join = join;
    }
    if (g_vpads > 0) {                  /* test runs: what the game is sent */
        static uint16_t last[MAX_PLAYERS];
        if (w != last[slot]) fprintf(stderr, "[xinput] slot %d buttons 0x%04x\n", slot, w);
        last[slot] = w;
    }
    ++pl->packet;
    memcpy(out + 0, &pl->packet, 4);
    memcpy(out + 4, &w, 2);
    out[6] = (b & HidNpadButton_ZL) ? 255 : 0;
    out[7] = (b & HidNpadButton_ZR) ? 255 : 0;
    s32 v[4] = { l.x, l.y, r.x, r.y };
    int16_t s[4];
    for (int k = 0; k < 4; ++k) s[k] = (int16_t)(v[k] > 32767 ? 32767 : v[k] < -32768 ? -32768 : v[k]);
    memcpy(out + 8, s, 8);
    return 1;
}

/* ---- stage log ------------------------------------------------------------- */
/* sdmc:/switch/isaac-recomp/browsing-last-run.txt: one line per stage,
 * closed after each, so an exit before the nxlink channel opens still says
 * where it happened. */
#include <stdarg.h>
void isaac_native_stage(const char *fmt, ...);
#define stage isaac_native_stage
void isaac_native_stage(const char *fmt, ...) {
    mkdir(ROOT, 0777);
    FILE *f = fopen(ROOT "/browsing-last-run.txt", "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

/* ---- launch screen ---------------------------------------------------------- */
/* Before the game creates its EGL context the NRO draws its own screen
 * (native_launcher.c) on a libnx framebuffer: the Steam Cloud pull runs on a
 * thread while the screen shows each step and save file, a conflict is asked
 * there, and the game starts only when the player presses A on Play.
 * framebufferClose hands the window back, which is why this runs before
 * run_game(). The push after the game draws nothing: the game's EGL context
 * still owns the window then, and the stage log keeps what came of it. */
static pthread_mutex_t g_ln_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ln_cond = PTHREAD_COND_INITIALIZER;
static isaac_launcher_view g_ln;    /* under g_ln_lock */
#ifndef ISAAC_NO_STEAM
static int g_ln_on;                 /* a screen is up: the sync reports to it */
static int g_ln_busy;               /* the sync thread is running */
static int g_ln_answer = -1;        /* the conflict answer, from the pad */
static int g_ln_quit;               /* leaving: a pending question keeps the console's copy */
static int g_ln_cancel;             /* the sign-in dialog was closed */
static int g_ln_has_token;          /* steam-token.txt is on the card */
static int g_ln_token_bad;          /* ...but it is unusable, or Steam turned it down */
static int g_ln_start_pull;         /* signed in: the screen starts the pull */
#endif

static void ln_reset(int phase) {
    pthread_mutex_lock(&g_ln_lock);
    g_ln.phase = phase;
    for (int i = 0; i < ISAAC_LAUNCHER_STEPS; ++i) {
        g_ln.step[i] = phase == ISAAC_LAUNCHER_OFF ? ISAAC_STEP_SKIP : ISAAC_STEP_WAIT;
        g_ln.step_detail[i][0] = 0;
    }
    for (int i = 0; i < ISAAC_STEAMSYNC_SLOTS; ++i) g_ln.slot[i] = ISAAC_LAUNCHER_SLOT_PENDING;
    if (phase == ISAAC_LAUNCHER_SIGNED_OUT) g_ln.step[ISAAC_LAUNCHER_STEP_TOKEN] = ISAAC_STEP_SKIP;
    g_ln.error[0] = 0;
    g_ln.conflict = 0;
    pthread_mutex_unlock(&g_ln_lock);
}

/* ---- the game's files ------------------------------------------------------- */
/* Runs with or without a screen and in every build: Steam or not, the game
 * cannot start from an incomplete copy. */
static void check_game_files(void) {
    if (!g_check_files) {
        stage("game files: check off");
        return;
    }
    isaac_gamefiles f;
    if (isaac_gamefiles_check("romfs:/instance_index.json", g_guest, &f) != 0) {
        stage("game files: this build's list could not be read, not checked");
        return;
    }
    stage("game files: %d listed, %d missing, %d cut short, %d of another size", f.total, f.missing, f.truncated,
          f.different);
    for (int i = 0; i < ISAAC_GAMEFILES_NAMES && f.bad[i][0]; ++i) stage("game files: %s", f.bad[i]);
    pthread_mutex_lock(&g_ln_lock);
    if (isaac_gamefiles_blocking(&f)) {
        int bad = f.missing + f.truncated, shown = 0;
        g_ln.files = ISAAC_FILES_BAD;
        g_ln.files_total = f.total;
        g_ln.files_found = f.total - bad;
        snprintf(g_ln.files_summary, sizeof g_ln.files_summary, "%d of %d %s", bad, f.total,
                 f.missing ? "missing" : "cut short");
        int n = 0;
        for (int i = 0; i < ISAAC_GAMEFILES_NAMES && f.bad[i][0] && i < 2; ++i, ++shown) {
            const char *base = strrchr(f.bad[i], '/');
            n += snprintf(g_ln.files_detail + n, sizeof g_ln.files_detail - n, "%s%s", i ? ", " : "",
                          base ? base + 1 : f.bad[i]);
        }
        if (bad > shown) n += snprintf(g_ln.files_detail + n, sizeof g_ln.files_detail - n, " and %d more", bad - shown);
        snprintf(g_ln.files_detail + n, sizeof g_ln.files_detail - n, "%s",
                 g_installed ? ". Install the game again with the installer."
                             : ". Copy them from your PC install to sdmc:/switch/isaac-recomp/guest.");
    } else {
        g_ln.files = ISAAC_FILES_OK;
        g_ln.files_found = g_ln.files_total = f.total;
        snprintf(g_ln.files_summary, sizeof g_ln.files_summary, "%d of %d found", f.total, f.total);
    }
    pthread_mutex_unlock(&g_ln_lock);
}

#ifndef ISAAC_NO_STEAM
/* One step's state, with a detail on the right when `fmt` is given. */
static void ln_step(int step, int state, const char *fmt, ...) {
    if (!g_ln_on) return;
    pthread_mutex_lock(&g_ln_lock);
    g_ln.step[step] = state;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(g_ln.step_detail[step], sizeof g_ln.step_detail[step], fmt, ap);
        va_end(ap);
    }
    pthread_mutex_unlock(&g_ln_lock);
}

static void ln_error(const char *fmt, ...) {
    if (!g_ln_on) return;
    pthread_mutex_lock(&g_ln_lock);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_ln.error, sizeof g_ln.error, fmt, ap);
    va_end(ap);
    pthread_mutex_unlock(&g_ln_lock);
}

/* ---- Steam Cloud save sync ------------------------------------------------- */
/* The token file comes from the launch screen's QR sign-in, or from the PC
 * provisioning step (host/steam_cloud_cm.py token-file).
 * Pull runs before the game opens its saves, push after it closed them; any
 * failure is logged and the game runs anyway. */
#define TOKEN_PATH ROOT "/steam-token.txt"
#define SIGNED_OUT_TEXT "Not signed in to Steam: your saves stay on this console and nothing is uploaded."

/* The last thing the sync said that was not progress: why it stopped. */
static char g_sync_last[160];

/* A pull of this run that ran to the end. The push needs it: the pull marker
 * on the SD can be left by an earlier run (one that never played, say), and
 * after "Play anyway" this run compared nothing. */
static int g_pulled;

/* Every line goes to the stage log; with a screen up, the lines native_steamcm.c
 * writes as it gets through the connection also move the steps along. */
static void panel_log(const char *line);
static char g_push_done[96];         /* "push done, N uploaded, M failed" */
static void sync_log(void *user, const char *line) {
    (void)user;
    stage("%s", line);
    panel_log(line);
    const char *done = strstr(line, "push done, ");
    if (done) snprintf(g_push_done, sizeof g_push_done, "%s", done);
    if (!g_ln_on) {
        const char *s = !strncmp(line, "steam sync: ", 12) ? line + 12 : line;
        if (strncmp(s, "downloaded ", 11) && strncmp(s, "uploaded ", 9) && !strstr(s, ": downloaded ") &&
            !strstr(s, ": uploaded ") && strncmp(s, "push", 4) && strncmp(s, "CM list", 7) &&
            strncmp(s, "websocket", 9) && strncmp(s, "logged on", 9) && strncmp(s, "cloud: ", 7))
            snprintf(g_sync_last, sizeof g_sync_last, "%s", s);
        return;
    }
    const char *s = !strncmp(line, "steam sync: ", 12) ? line + 12 : line;
    int n, cell;
    char host[96];
    pthread_mutex_lock(&g_ln_lock);
    snprintf(g_ln.activity, sizeof g_ln.activity, "%s", s);
    pthread_mutex_unlock(&g_ln_lock);
    if (sscanf(s, "CM list: %d host", &n) == 1) {
        ln_step(ISAAC_LAUNCHER_STEP_CONNECT, ISAAC_STEP_RUN, "%d server%s", n, n == 1 ? "" : "s");
    } else if (sscanf(s, "websocket + TLS to %95s", host) == 1) {
        ln_step(ISAAC_LAUNCHER_STEP_CONNECT, ISAAC_STEP_OK, "%s", host);
        ln_step(ISAAC_LAUNCHER_STEP_LOGON, ISAAC_STEP_RUN, NULL);
    } else if (sscanf(s, "logged on (cell %d", &cell) == 1) {
        ln_step(ISAAC_LAUNCHER_STEP_LOGON, ISAAC_STEP_OK, "cell %d", cell);
        ln_step(ISAAC_LAUNCHER_STEP_OWNED, ISAAC_STEP_RUN, NULL);
    } else if (sscanf(s, "cloud: %d file", &n) == 1) {
        ln_step(ISAAC_LAUNCHER_STEP_COMPARE, ISAAC_STEP_RUN, "%d file%s in the cloud", n, n == 1 ? "" : "s");
    } else if (strncmp(s, "downloaded ", 11) && strncmp(s, "uploaded ", 9) && !strstr(s, ": downloaded ")) {
        snprintf(g_sync_last, sizeof g_sync_last, "%s", s);
    }
}

static void sync_slot(void *user, int slot, int status) {
    (void)user;
    pthread_mutex_lock(&g_ln_lock);
    g_ln.slot[slot] = status;
    pthread_mutex_unlock(&g_ln_lock);
}

/* What Steam said the account owns: a warning on the page, never a reason to
 * stop the game. Without the game itself the sync stops (the pull returns
 * ISAAC_STEAMSYNC_NOT_OWNED). */
static int g_own_status;
static char g_own_missing[128];

static void sync_owned(void *user, int status, const char *missing) {
    (void)user;
    g_own_status = status;
    snprintf(g_own_missing, sizeof g_own_missing, "%s", missing);
    if (status == ISAAC_OWN_ALL)
        ln_step(ISAAC_LAUNCHER_STEP_OWNED, ISAAC_STEP_OK, "game and all expansions");
    else if (status == ISAAC_OWN_PART)
        ln_step(ISAAC_LAUNCHER_STEP_OWNED, ISAAC_STEP_WARN, "not all expansions");
    else if (status == ISAAC_OWN_NONE)
        ln_step(ISAAC_LAUNCHER_STEP_OWNED, ISAAC_STEP_FAIL, "not on this account");
    else
        ln_step(ISAAC_LAUNCHER_STEP_OWNED, ISAAC_STEP_WARN, "not verified");
    if (status != ISAAC_OWN_NONE) ln_step(ISAAC_LAUNCHER_STEP_COMPARE, ISAAC_STEP_RUN, NULL);
}

/* Conflict: both copies moved since the last sync. The dialog on the launch
 * screen answers it (0 keeps this console's copy, 1 Steam's); the sync thread
 * waits here for the pad. */
static int ask_conflict(void *user, const char *slot, const char *local_desc, const char *cloud_desc) {
    (void)user;
    int n = 0, choice;
    pthread_mutex_lock(&g_ln_lock);
    if (sscanf(slot, "persistentgamedata%d", &n) == 1)
        snprintf(g_ln.conflict_slot, sizeof g_ln.conflict_slot, "Slot %d (progress)", n);
    else if (sscanf(slot, "gamestate%d", &n) == 1)
        snprintf(g_ln.conflict_slot, sizeof g_ln.conflict_slot, "Slot %d (run in progress)", n);
    else
        snprintf(g_ln.conflict_slot, sizeof g_ln.conflict_slot, "%s", slot);
    snprintf(g_ln.conflict_local, sizeof g_ln.conflict_local, "%s", local_desc);
    snprintf(g_ln.conflict_cloud, sizeof g_ln.conflict_cloud, "%s", cloud_desc);
    g_ln.conflict_choice = 0;
    g_ln_answer = -1;
    g_ln.conflict = 1;
    while (g_ln_answer < 0 && !g_ln_quit) pthread_cond_wait(&g_ln_cond, &g_ln_lock);
    choice = g_ln_answer > 0;
    g_ln.conflict = 0;
    pthread_mutex_unlock(&g_ln_lock);
    return choice;
}

/* The account the token names, for the panel ("Steam · …1234567"). */
static char g_account[32];

/* 0 when the pull or push ran to the end. `push`: 0 pull, 1 the push when
 * the game closes, 2 an upload from the panel (it keeps the pull marker, so
 * the session can upload again). */
static int steam_sync_do(int push) {
    if (!isaac_steamcm_available()) {
        stage("steam sync: this build has no Steam transport");
        ln_step(ISAAC_LAUNCHER_STEP_TOKEN, ISAAC_STEP_FAIL, NULL);
        ln_error("This build has no Steam transport.");
        return -1;
    }
    char token[1024];
    char err[160];
    uint64_t steamid = 0;
    ln_step(ISAAC_LAUNCHER_STEP_TOKEN, ISAAC_STEP_RUN, NULL);
    if (isaac_steamsync_read_token(TOKEN_PATH, &steamid, token, sizeof token, err, sizeof err) != 0) {
        stage("steam sync: %s", err);
        ln_step(ISAAC_LAUNCHER_STEP_TOKEN, ISAAC_STEP_FAIL, "no token");
        if (!strncmp(err, "no token file", 13)) {
            ln_error(SIGNED_OUT_TEXT);
        } else {
            g_ln_token_bad = 1;
            ln_error("steam-token.txt is not usable: %s. X signs in again.", err);
        }
        return -1;
    }
    snprintf(g_account, sizeof g_account, "Steam \xc2\xb7 \xe2\x80\xa6%07llu",
             (unsigned long long)(steamid % 10000000u));
    if (g_ln_on) {
        pthread_mutex_lock(&g_ln_lock);
        snprintf(g_ln.account, sizeof g_ln.account, "Steam \xc2\xb7 \xe2\x80\xa6%07llu",
                 (unsigned long long)(steamid % 10000000u));
        pthread_mutex_unlock(&g_ln_lock);
    }
    ln_step(ISAAC_LAUNCHER_STEP_TOKEN, ISAAC_STEP_OK, "steamid \xe2\x80\xa6%07llu",
            (unsigned long long)(steamid % 10000000u));
    /* TLS verifies certificates against the console's clock: without a real
     * date every handshake would fail, so say so instead of trying. */
    time_t now = time(NULL);
    if (now < 1735689600) {
        stage("steam sync: the clock is not set, skipping");
        ln_step(ISAAC_LAUNCHER_STEP_CLOCK, ISAAC_STEP_FAIL, "not set");
        ln_error("The console's clock is not set, and Steam's certificates are checked "
                 "against it. Set the date in System Settings.");
        return -1;
    }
    char when[32];
    struct tm tm;
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
    ln_step(ISAAC_LAUNCHER_STEP_CLOCK, ISAAC_STEP_OK, "%s", when);
    ln_step(ISAAC_LAUNCHER_STEP_CONNECT, ISAAC_STEP_RUN, NULL);
    if (R_FAILED(socketInitializeDefault())) {
        stage("steam sync: socketInitializeDefault failed");
        ln_step(ISAAC_LAUNCHER_STEP_CONNECT, ISAAC_STEP_FAIL, "no network");
        ln_error("The network could not be started (socketInitializeDefault).");
        return -1;
    }
    isaac_steamsync_cfg cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.save_dir = ROOT "/saves";
    cfg.steamid = steamid;
    cfg.token = token;
    cfg.prompt = g_sync_prompt;
    cfg.timeout_ms = 15000;
    cfg.keep_pull_marker = push == 2;
    g_sync_last[0] = 0;
    isaac_steamsync_set_log(sync_log, NULL);
    isaac_steamcm_set_log(sync_log, NULL);
    isaac_steamsync_set_slot_fn(g_ln_on ? sync_slot : NULL, NULL);
    g_own_status = ISAAC_OWN_UNKNOWN;
    g_own_missing[0] = 0;
    isaac_steamsync_set_own_fn(sync_owned, NULL);
    /* Without a screen there is nobody to ask: the newest copy wins. */
    isaac_steamsync_set_ask(g_sync_prompt && g_ln_on ? ask_conflict : NULL, NULL);
    stage("steam sync: %s", push ? "push" : "pull");
    int rc = push ? isaac_steamsync_push(&cfg) : isaac_steamsync_pull(&cfg);
    stage("steam sync: %s %s", push ? "push" : "pull", rc == 0 ? "done" : "skipped");
    socketExit();
    if (!push) g_pulled = rc == 0;
    if (rc == 0) {
        ln_step(ISAAC_LAUNCHER_STEP_COMPARE, ISAAC_STEP_OK, NULL);
        if (!push && g_own_status == ISAAC_OWN_PART)
            ln_error("This Steam account does not have %s. Saves sync, but this console runs Repentance+.",
                     g_own_missing);
    } else if (rc == ISAAC_STEAMSYNC_NOT_OWNED) {
        ln_error("This Steam account does not have %s, so nothing syncs. "
                 "You can still play with the files on the SD card.", g_own_missing);
    } else if (g_ln_on) {
        /* the step that was running is the one that failed */
        pthread_mutex_lock(&g_ln_lock);
        for (int i = 0; i < ISAAC_LAUNCHER_STEPS; ++i)
            if (g_ln.step[i] == ISAAC_STEP_RUN) g_ln.step[i] = ISAAC_STEP_FAIL;
        pthread_mutex_unlock(&g_ln_lock);
        if (!push && isaac_steamcm_token_refused()) {
            g_ln_token_bad = 1;
            ln_error("Steam no longer accepts this console's sign-in: it was removed or has expired. "
                     "X signs in again. Your saves stay on this console.");
        } else {
            ln_error("%s. Your saves stay on this console and nothing is uploaded at exit.",
                     g_sync_last[0] ? g_sync_last : "The sync could not finish");
        }
    }
    return rc;
}

static void panel_finish(void);

/* What the last upload when the game closed came to: the panel shows it at
 * the next start, so a failure there is not silent. */
#define LAST_PUSH_PATH ROOT "/saves/steam-sync-last-exit-upload.txt"

/* Without the screen (launcher=0), and for the push after the game. */
static void steam_sync_run(int push) {
    if (push) panel_finish();
    if (!g_steam_sync) return;
    if (push && !g_auto_upload) {
        stage("steam sync: auto_upload=0, not uploading at exit");
        return;
    }
    if (push && !g_pulled) {
        stage("steam sync: no pull completed in this run, not uploading");
        return;
    }
    int rc = steam_sync_do(push);
    if (push) {
        FILE *f = fopen(LAST_PUSH_PATH, "w");
        if (f) {
            time_t now = time(NULL);
            char when[32];
            struct tm tm;
            strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
            if (rc == 0) fprintf(f, "ok %s\n", when);
            else fprintf(f, "failed %s %s\n", when, g_sync_last[0] ? g_sync_last : "the upload did not finish");
            fclose(f);
        }
    }
}

static void *sync_thread(void *p) {
    (void)p;
    int rc = steam_sync_do(0);
    pthread_mutex_lock(&g_ln_lock);
    g_ln.phase = rc == 0 ? ISAAC_LAUNCHER_DONE : ISAAC_LAUNCHER_FAILED;
    g_ln_busy = 0;
    pthread_mutex_unlock(&g_ln_lock);
    return NULL;
}

/* The network has one user at a time: the pull, the sign-in or the sign-out
 * runs on this thread, and g_ln_busy keeps the others from starting. */
static int worker_start(pthread_t *t, void *(*fn)(void *)) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1u << 20);
    g_ln_busy = 1;
    if (pthread_create(t, &attr, fn, NULL) == 0) return 0;
    g_ln_busy = 0;
    return -1;
}

static int sync_thread_start(pthread_t *t) {
    ln_reset(ISAAC_LAUNCHER_SYNCING);
    if (worker_start(t, sync_thread) == 0) return 0;
    ln_reset(ISAAC_LAUNCHER_FAILED);
    ln_error("The sync thread could not be started.");
    return -1;
}

/* ---- Steam sign-in and sign-out ----------------------------------------------- */

static int signin_stopped(void) {
    pthread_mutex_lock(&g_ln_lock);
    int stop = g_ln_cancel || g_ln_quit;
    pthread_mutex_unlock(&g_ln_lock);
    return stop;
}

static void signin_failed(const char *fmt, ...) {
    pthread_mutex_lock(&g_ln_lock);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_ln.signin_error, sizeof g_ln.signin_error, fmt, ap);
    va_end(ap);
    if (g_ln.signin != ISAAC_SIGNIN_NONE) g_ln.signin = ISAAC_SIGNIN_FAILED;
    pthread_mutex_unlock(&g_ln_lock);
}

/* Puts the session's URL on screen. 0 when it fits in a code. */
static int signin_show_code(const char *url) {
    static uint8_t modules[ISAAC_QR_MAX_SIZE * ISAAC_QR_MAX_SIZE];
    int size = isaac_qr_encode(url, strlen(url), -1, modules);
    if (!size) return -1;
    pthread_mutex_lock(&g_ln_lock);
    memcpy(g_ln.qr, modules, sizeof modules);
    g_ln.qr_size = size;
    if (g_ln.signin != ISAAC_SIGNIN_NONE) g_ln.signin = ISAAC_SIGNIN_SCAN;
    pthread_mutex_unlock(&g_ln_lock);
    return 0;
}

/* Sessions until one is approved, the dialog closes or something fails. The
 * polls keep going through a brief network fault: only three in a row stop it. */
static void signin_run(void) {
    static isaac_steamauth_session session;
    static isaac_steamauth_result result;
    char err[160] = "";
    int misses = 0;
    while (!signin_stopped()) {
        if (isaac_steamauth_begin(isaac_steamcm_webapi, NULL, "Isaac on Switch (NRO)", &session,
                                  err, sizeof err) != 0) {
            stage("steam sign-in: %s", err);
            signin_failed("%s.", err);
            return;
        }
        stage("steam sign-in: code ready, polling every %d ms", session.interval_ms);
        if (signin_show_code(session.url) != 0) {
            signin_failed("Steam's code is too long to draw.");
            return;
        }
        for (;;) {
            for (int waited = 0; waited < session.interval_ms; waited += 100) {
                if (signin_stopped()) return;
                usleep(100000);
            }
            int state = isaac_steamauth_poll(isaac_steamcm_webapi, NULL, &session, &result, err, sizeof err);
            if (state == ISAAC_STEAMAUTH_ERROR) {
                stage("steam sign-in: %s", err);
                if (++misses < 3) continue;
                signin_failed("%s.", err);
                return;
            }
            misses = 0;
            if (state == ISAAC_STEAMAUTH_EXPIRED) break;
            if (state == ISAAC_STEAMAUTH_NEW_CODE && signin_show_code(session.url) != 0) {
                signin_failed("Steam's code is too long to draw.");
                return;
            }
            if (state != ISAAC_STEAMAUTH_APPROVED) continue;
            if (signin_stopped()) return;
            if (isaac_steamsync_write_token(TOKEN_PATH, result.steamid, result.token, err, sizeof err) != 0) {
                stage("steam sign-in: %s", err);
                signin_failed("Approved, but %s.", err);
                return;
            }
            isaac_steamsync_forget(ROOT "/saves");
            g_pulled = 0;
            stage("steam sign-in: signed in, steamid ...%07llu", (unsigned long long)(result.steamid % 10000000u));
            pthread_mutex_lock(&g_ln_lock);
            g_ln.signin = ISAAC_SIGNIN_NONE;
            g_ln_has_token = 1;
            g_ln_token_bad = 0;
            g_ln_start_pull = 1;
            pthread_mutex_unlock(&g_ln_lock);
            return;
        }
    }
}

static int clock_is_set(void) {
    return time(NULL) >= 1735689600;
}

static void *signin_thread(void *p) {
    (void)p;
    char err[160] = "";
    if (!clock_is_set()) {
        signin_failed("The console's clock is not set, and Steam's certificates are checked against it. "
                      "Set the date in System Settings.");
    } else if (R_FAILED(socketInitializeDefault())) {
        signin_failed("The network could not be started.");
    } else {
        if (isaac_steamcm_web_open(err, sizeof err) != 0) signin_failed("%s.", err);
        else signin_run();
        isaac_steamcm_web_close();
        socketExit();
    }
    pthread_mutex_lock(&g_ln_lock);
    g_ln_busy = 0;
    pthread_mutex_unlock(&g_ln_lock);
    return NULL;
}

static void signin_open(pthread_t *t, int *joinable) {
    if (*joinable) pthread_join(*t, NULL);
    pthread_mutex_lock(&g_ln_lock);
    g_ln_cancel = 0;
    g_ln.signin = ISAAC_SIGNIN_WAIT;
    g_ln.signin_error[0] = 0;
    g_ln.qr_size = 0;
    pthread_mutex_unlock(&g_ln_lock);
    *joinable = worker_start(t, signin_thread) == 0;
    if (!*joinable) signin_failed("The sign-in thread could not be started.");
}

/* Steam is told first, while the token still works; the console forgets it
 * either way, so signing out works without a network. */
static void *signout_thread(void *p) {
    (void)p;
    static char token[1024];
    char err[160] = "", when_failed[160] = "";
    uint64_t steamid = 0;
    int told = 0;
    if (isaac_steamsync_read_token(TOKEN_PATH, &steamid, token, sizeof token, err, sizeof err) != 0) {
        told = 1;                       /* nothing there that Steam would take */
    } else if (!clock_is_set()) {
        snprintf(when_failed, sizeof when_failed, "the console's clock is not set");
    } else if (R_FAILED(socketInitializeDefault())) {
        snprintf(when_failed, sizeof when_failed, "the network could not be started");
    } else {
        isaac_steamcm_set_log(sync_log, NULL);
        int rc = isaac_steamcm_revoke(steamid, token, 15000, err, sizeof err);
        socketExit();
        told = rc >= 0;
        stage("steam sign-out: revoke %s%s", rc == 0 ? "done" : rc == 1 ? "already refused" : "failed: ",
              rc < 0 ? err : "");
        if (rc < 0) snprintf(when_failed, sizeof when_failed, "%s", err);
    }
    memset(token, 0, sizeof token);
    int removed = remove(TOKEN_PATH) == 0;
    if (removed) {
        isaac_steamsync_forget(ROOT "/saves");
        g_pulled = 0;
    }
    stage("steam sign-out: token %s", removed ? "removed" : "NOT removed");
    ln_reset(removed ? ISAAC_LAUNCHER_SIGNED_OUT : ISAAC_LAUNCHER_FAILED);
    if (!removed)
        ln_error("Could not delete " TOKEN_PATH ": this console is still signed in.");
    else if (told)
        ln_error("Signed out. " SIGNED_OUT_TEXT);
    else
        ln_error("Signed out here, but Steam was not told (%.60s). Remove the device in Steam's security settings.",
                 when_failed);
    pthread_mutex_lock(&g_ln_lock);
    if (removed) {
        g_ln.account[0] = 0;
        g_ln_has_token = 0;
        g_ln_token_bad = 0;
    }
    g_ln.signout = ISAAC_SIGNOUT_NONE;
    g_ln_busy = 0;
    pthread_mutex_unlock(&g_ln_lock);
    return NULL;
}

/* ---- the in-game Steam Cloud panel ------------------------------------------
 * Hold - and press + anywhere in the game: a panel over the game (native_gl.c
 * draws it, native_launcher.c paints it) uploads the saves now (A), turns the
 * upload when the game closes on or off (X, written to settings.ini), and
 * closes with B or - and + again. A run is paused when it opens. The upload
 * runs on its own thread and keeps the pull marker, so the session can upload
 * again and still upload when it closes. */
void isaac_native_overlay_set(const uint32_t *px, int w, int h);

static pthread_mutex_t g_pn_lock = PTHREAD_MUTEX_INITIALIZER;
static isaac_panel_view g_pn;          /* under g_pn_lock */
static int g_pn_open, g_pn_latch, g_pn_busy, g_pn_thread_live, g_pn_dirty;
static u64 g_pn_prev;
static pthread_t g_pn_thread;
static uint32_t *g_pn_px;
static void *g_pn_font;
static int g_pn_font_ok = -1;          /* -1 not tried, 0 failed, 1 loaded */
static unsigned g_pn_frames;

/* The progress lines of a panel upload, as the footer of the launch screen shows them. */
static void panel_log(const char *line) {
    if (!g_pn_busy) return;
    const char *s = !strncmp(line, "steam sync: ", 12) ? line + 12 : line;
    pthread_mutex_lock(&g_pn_lock);
    snprintf(g_pn.detail, sizeof g_pn.detail, "%s", s);
    g_pn_dirty = 1;
    pthread_mutex_unlock(&g_pn_lock);
}

/* The console's shared font, copied: the pl service is closed again at once
 * (hbloader keeps one process, and a session left open leaks into the next NRO). */
static int panel_font(void) {
    if (g_pn_font_ok >= 0) return g_pn_font_ok;
    g_pn_font_ok = 0;
    if (R_FAILED(plInitialize(PlServiceType_User))) return 0;
    PlFontData font;
    if (R_SUCCEEDED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) &&
        (g_pn_font = malloc(font.size))) {
        memcpy(g_pn_font, font.address, font.size);
        if (isaac_launcher_set_font(g_pn_font, font.size) == 0) g_pn_font_ok = 1;
    }
    plExit();
    stage("panel: font %s", g_pn_font_ok ? "loaded" : "FAILED");
    return g_pn_font_ok;
}

/* The state the panel opens in, from what the session knows. */
static void panel_reset_locked(void) {
    g_pn.auto_upload = g_auto_upload;
    snprintf(g_pn.account, sizeof g_pn.account, "%s", g_account);
    if (!g_steam_sync) {
        g_pn.state = ISAAC_PANEL_UNAVAILABLE;
        snprintf(g_pn.message, sizeof g_pn.message, "Steam Cloud sync is off");
        snprintf(g_pn.detail, sizeof g_pn.detail, "steam_sync=0 in settings.ini. Your saves stay on this console.");
    } else if (!g_pulled) {
        g_pn.state = ISAAC_PANEL_UNAVAILABLE;
        snprintf(g_pn.message, sizeof g_pn.message, "Nothing can be uploaded this session");
        snprintf(g_pn.detail, sizeof g_pn.detail,
                 "The sync before the game did not finish%s%s, so this console could not compare its saves "
                 "with Steam Cloud. Start the game again to sync.",
                 g_sync_last[0] ? ": " : "", g_sync_last[0] ? g_sync_last : "");
    } else if (g_pn.state != ISAAC_PANEL_DONE && g_pn.state != ISAAC_PANEL_FAILED) {
        g_pn.state = ISAAC_PANEL_READY;
        snprintf(g_pn.message, sizeof g_pn.message, "Send your saves to Steam Cloud now");
        char last[200] = "";
        FILE *f = fopen(LAST_PUSH_PATH, "r");
        if (f) {
            if (!fgets(last, sizeof last, f)) last[0] = 0;
            fclose(f);
            last[strcspn(last, "\r\n")] = 0;
        }
        if (!strncmp(last, "failed ", 7))
            snprintf(g_pn.detail, sizeof g_pn.detail,
                     "The upload when the game last closed failed (%s). Saves that changed since the last sync go up.",
                     last + 7);
        else
            snprintf(g_pn.detail, sizeof g_pn.detail, "Saves that changed since the last sync go up; the rest stay as they are.");
    }
    g_pn_dirty = 1;
}

static void *panel_upload_thread(void *p) {
    (void)p;
    g_push_done[0] = 0;
    int rc = steam_sync_do(2);
    pthread_mutex_lock(&g_pn_lock);
    g_pn_busy = 0;
    char last[160];
    snprintf(last, sizeof last, "%s", g_sync_last);
    if (rc == 0) {
        g_pn.state = ISAAC_PANEL_DONE;
        int up = 0, failed = 0;
        if (sscanf(g_push_done, "push done, %d uploaded, %d failed", &up, &failed) < 1) up = -1;
        if (up == 0) snprintf(g_pn.message, sizeof g_pn.message, "Steam Cloud already has these saves");
        else if (up > 0) snprintf(g_pn.message, sizeof g_pn.message, "Uploaded %d save%s", up, up == 1 ? "" : "s");
        else snprintf(g_pn.message, sizeof g_pn.message, "Uploaded");
        time_t now = time(NULL);
        struct tm tm;
        char when[16];
        strftime(when, sizeof when, "%H:%M", localtime_r(&now, &tm));
        snprintf(g_pn.detail, sizeof g_pn.detail, "Steam Cloud has what this console has (%s).", when);
    } else {
        g_pn.state = ISAAC_PANEL_FAILED;
        snprintf(g_pn.message, sizeof g_pn.message, "Upload failed");
        snprintf(g_pn.detail, sizeof g_pn.detail, "%s. Your saves stay on this console; A tries again.",
                 last[0] ? last : "The upload did not finish");
    }
    g_pn_dirty = 1;
    pthread_mutex_unlock(&g_pn_lock);
    stage("panel: upload %s", rc == 0 ? "done" : "failed");
    return NULL;
}

static void panel_show(void) {
    if (!g_pn_px) g_pn_px = malloc((size_t)ISAAC_PANEL_W * ISAAC_PANEL_H * 4);
    if (!g_pn_px) return;
    pthread_mutex_lock(&g_pn_lock);
    g_pn.t = (float)(now_ms() % 100000u) / 1000.0f;
    isaac_panel_draw(g_pn_px, &g_pn);
    g_pn_dirty = 0;
    pthread_mutex_unlock(&g_pn_lock);
    isaac_native_overlay_set(g_pn_px, ISAAC_PANEL_W, ISAAC_PANEL_H);
}

/* 1 while the panel has the pad: open, or its buttons still held after it closed. */
static int panel_pad(u64 b, int play, uint64_t now) {
    u64 down = b & ~g_pn_prev;
    g_pn_prev = b;
    int combo = (b & HidNpadButton_Minus) && (down & HidNpadButton_Plus);
    if (!g_pn_open) {
        if (!combo) {
            /* the buttons the panel used reach the game only once let go
             * (B would otherwise unpause the run the panel paused) */
            if (g_pn_latch && !(b & (HidNpadButton_Minus | HidNpadButton_Plus | HidNpadButton_A |
                                     HidNpadButton_B | HidNpadButton_X | HidNpadButton_Y)))
                g_pn_latch = 0;
            return g_pn_latch;
        }
        if (!panel_font()) return 0;
        g_pn_open = 1;
        g_pn_latch = 1;
        stage("panel: open%s", play ? " (run paused)" : "");
        /* + went down with - held: the game never saw it; drop what it started */
        if (g_plus.r_down && isaac_native_input_key("r", 0)) g_plus.r_down = 0;
        g_plus.held = 0;
        g_plus.start_until = play ? now + 100 : 0;
        pthread_mutex_lock(&g_pn_lock);
        if (!g_pn_busy) panel_reset_locked();
        pthread_mutex_unlock(&g_pn_lock);
        panel_show();
        return 1;
    }
    if (combo || (down & HidNpadButton_B)) {
        g_pn_open = 0;
        isaac_native_overlay_set(NULL, 0, 0);
        stage("panel: closed");
        return 1;
    }
    if (down & HidNpadButton_X) {
        g_auto_upload = !g_auto_upload;
        settings_set("auto_upload", g_auto_upload);
        stage("panel: auto_upload=%d", g_auto_upload);
        pthread_mutex_lock(&g_pn_lock);
        g_pn.auto_upload = g_auto_upload;
        g_pn_dirty = 1;
        pthread_mutex_unlock(&g_pn_lock);
    }
    if ((down & HidNpadButton_A) && !g_pn_busy && g_steam_sync && g_pulled) {
        if (g_pn_thread_live) { pthread_join(g_pn_thread, NULL); g_pn_thread_live = 0; }
        pthread_mutex_lock(&g_pn_lock);
        g_pn_busy = 1;
        g_pn.state = ISAAC_PANEL_BUSY;
        snprintf(g_pn.message, sizeof g_pn.message, "Uploading\xe2\x80\xa6");
        snprintf(g_pn.detail, sizeof g_pn.detail, "Connecting to Steam");
        g_pn_dirty = 1;
        pthread_mutex_unlock(&g_pn_lock);
        stage("panel: upload");
        if (pthread_create(&g_pn_thread, NULL, panel_upload_thread, NULL) == 0) {
            g_pn_thread_live = 1;
        } else {
            pthread_mutex_lock(&g_pn_lock);
            g_pn_busy = 0;
            g_pn.state = ISAAC_PANEL_FAILED;
            snprintf(g_pn.message, sizeof g_pn.message, "Upload failed");
            snprintf(g_pn.detail, sizeof g_pn.detail, "The upload thread could not start.");
            pthread_mutex_unlock(&g_pn_lock);
        }
    }
    /* redraw on a change, and every few calls while the spinner turns */
    if (g_pn_dirty || (g_pn_busy && ++g_pn_frames % 3 == 0)) panel_show();
    return 1;
}

/* After the game: wait for an upload still running, free the panel. */
static void panel_finish(void) {
    if (g_pn_thread_live) {
        if (g_pn_busy) stage("panel: waiting for the upload");
        pthread_join(g_pn_thread, NULL);
        g_pn_thread_live = 0;
    }
    g_pn_open = 0;
    free(g_pn_px);
    g_pn_px = NULL;
    if (g_pn_font_ok == 1) isaac_launcher_release();
    free(g_pn_font);
    g_pn_font = NULL;
    g_pn_font_ok = -1;
}

#else /* ISAAC_NO_STEAM */
static void steam_sync_run(int push) {
    (void)push;
}
#endif

/* "Today", "Yesterday" or "Dec 8", from the newest save on the SD card, for
 * the screen's LAST PLAYED, as Steam shows it; "" without saves. */
static void last_played(char *out, size_t cap) {
    out[0] = 0;
    DIR *d = opendir(ROOT "/saves");
    if (!d) return;
    time_t newest = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || strcmp(dot, ".dat")) continue;
        char path[512];
        struct stat st;
        snprintf(path, sizeof path, ROOT "/saves/%s", e->d_name);
        if (stat(path, &st) == 0 && st.st_mtime > newest) newest = st.st_mtime;
    }
    closedir(d);
    if (!newest) return;
    time_t now = time(NULL);
    struct tm a, b;
    localtime_r(&newest, &a);
    localtime_r(&now, &b);
    long days = (long)(b.tm_year - a.tm_year) * 366 + (b.tm_yday - a.tm_yday);
    static const char *const MON[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    if (days == 0) snprintf(out, cap, "Today");
    else if (days == 1) snprintf(out, cap, "Yesterday");
    else if (a.tm_year == b.tm_year) snprintf(out, cap, "%s %d", MON[a.tm_mon], a.tm_mday);
    else snprintf(out, cap, "%s %d, %d", MON[a.tm_mon], a.tm_mday, a.tm_year + 1900);
}

/* The screen until the player decides: 1 Play, 0 left (+ or HOME), -1 the
 * screen could not be set up (nothing ran: the caller syncs without it). */
static int launcher_run(void) {
    PlFontData font;
    Framebuffer fb;
    if (R_FAILED(plInitialize(PlServiceType_User))) {
        stage("launcher: pl:u unavailable");
        return -1;
    }
    if (R_FAILED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) ||
        isaac_launcher_set_font(font.address, font.size) != 0) {
        stage("launcher: no shared font");
        plExit();
        return -1;
    }
    if (R_FAILED(framebufferCreate(&fb, nwindowGetDefault(), ISAAC_LAUNCHER_W, ISAAC_LAUNCHER_H,
                                   PIXEL_FORMAT_RGBA_8888, 2))) {
        stage("launcher: framebufferCreate failed");
        isaac_launcher_release();
        plExit();
        return -1;
    }
    framebufferMakeLinear(&fb);
    /* the player's library banner and logo, when the build found them */
    stage("launcher: art %d of 3", isaac_launcher_load_art("romfs:/launcher"));
    pthread_mutex_lock(&g_ln_lock);
    last_played(g_ln.last_played, sizeof g_ln.last_played);
    pthread_mutex_unlock(&g_ln_lock);
#ifdef ISAAC_NO_STEAM
    stage("launcher: shown (built without Steam)");
    g_ln.phase = ISAAC_LAUNCHER_OFF;
    static isaac_launcher_view view;
    uint64_t t0 = armGetSystemTick();
    int choice = -1, last_frames = 0;
    while (last_frames < 3) {
        if (choice < 0 && !appletMainLoop()) choice = 0;
        padUpdate(&g_pad);
        pads_snapshot("launcher", 0);
        u64 down = choice < 0 ? padGetButtonsDown(&g_pad) : 0;
        if (down & HidNpadButton_Plus) {
            choice = 0;
        } else if ((down & HidNpadButton_A) && g_ln.files != ISAAC_FILES_BAD) {
            choice = 1;
            g_ln.phase = ISAAC_LAUNCHER_LAUNCHING;
        }
        g_ln.t = armTicksToNs(armGetSystemTick() - t0) / 1e9f;
        view = g_ln;
        u32 stride;
        uint32_t *px = framebufferBegin(&fb, &stride);
        isaac_launcher_draw(px, (int)(stride / 4), &view);
        framebufferEnd(&fb);
        if (choice >= 0) ++last_frames;
    }
#else
    stage("launcher: shown (steam_sync=%d)", g_steam_sync);
    g_ln_on = 1;
    g_ln_quit = 0;
    pthread_t thread;
    int joinable = 0;
    struct stat token_st;
    g_ln_has_token = stat(TOKEN_PATH, &token_st) == 0;
    g_ln_token_bad = 0;
    if (g_steam_sync && !g_ln_has_token) {
        ln_reset(ISAAC_LAUNCHER_SIGNED_OUT);
        ln_error(SIGNED_OUT_TEXT);
        signin_open(&thread, &joinable);
    } else if (g_steam_sync) {
        joinable = sync_thread_start(&thread) == 0;
    } else {
        ln_reset(ISAAC_LAUNCHER_OFF);
        ln_error("Steam Cloud sync is off (steam_sync=0 in settings.ini): your saves stay on this console.");
    }

    static isaac_launcher_view view;
    uint64_t t0 = armGetSystemTick();
    int choice = -1, last_frames = 0;
    while (last_frames < 3) {
        if (choice < 0 && !appletMainLoop()) choice = 0;
        padUpdate(&g_pad);
        pads_snapshot("launcher", 0);
        u64 down = choice < 0 ? padGetButtonsDown(&g_pad) : 0;
        pthread_mutex_lock(&g_ln_lock);
        int idle = !g_ln_busy && !g_ln.conflict && g_ln.signin == ISAAC_SIGNIN_NONE &&
                   g_ln.signout == ISAAC_SIGNOUT_NONE && g_ln.phase != ISAAC_LAUNCHER_SYNCING &&
                   g_ln.phase != ISAAC_LAUNCHER_LAUNCHING && choice < 0;
        g_ln.account_action = !idle ? ISAAC_ACCOUNT_NONE
                              : g_ln_has_token && !g_ln_token_bad ? ISAAC_ACCOUNT_SIGN_OUT
                              : g_steam_sync ? ISAAC_ACCOUNT_SIGN_IN : ISAAC_ACCOUNT_NONE;
        if (g_ln_start_pull && !g_ln_busy && choice < 0) {
            g_ln_start_pull = 0;
            pthread_mutex_unlock(&g_ln_lock);
            if (joinable) pthread_join(thread, NULL);
            joinable = sync_thread_start(&thread) == 0;
            pthread_mutex_lock(&g_ln_lock);
        } else if (g_ln.signin != ISAAC_SIGNIN_NONE) {
            if (down & HidNpadButton_B) {
                g_ln_cancel = 1;
                g_ln.signin = ISAAC_SIGNIN_NONE;
                stage("launcher: sign-in cancelled");
            } else if (down & HidNpadButton_Plus) {
                choice = 0;
            } else if ((down & HidNpadButton_Y) && g_ln.signin == ISAAC_SIGNIN_FAILED && !g_ln_busy) {
                pthread_mutex_unlock(&g_ln_lock);
                signin_open(&thread, &joinable);
                pthread_mutex_lock(&g_ln_lock);
            }
        } else if (g_ln.signout != ISAAC_SIGNOUT_NONE) {
            if (g_ln.signout == ISAAC_SIGNOUT_ASK && (down & HidNpadButton_B)) {
                g_ln.signout = ISAAC_SIGNOUT_NONE;
            } else if (g_ln.signout == ISAAC_SIGNOUT_ASK && (down & HidNpadButton_A)) {
                g_ln.signout = ISAAC_SIGNOUT_BUSY;
                pthread_mutex_unlock(&g_ln_lock);
                if (joinable) pthread_join(thread, NULL);
                stage("launcher: sign out");
                joinable = worker_start(&thread, signout_thread) == 0;
                pthread_mutex_lock(&g_ln_lock);
                if (!joinable) g_ln.signout = ISAAC_SIGNOUT_NONE;
            }
        } else if (g_ln.conflict) {
            if (down & (HidNpadButton_AnyLeft | HidNpadButton_L)) g_ln.conflict_choice = 0;
            if (down & (HidNpadButton_AnyRight | HidNpadButton_R)) g_ln.conflict_choice = 1;
            if (down & HidNpadButton_A) {
                g_ln_answer = g_ln.conflict_choice;
                pthread_cond_broadcast(&g_ln_cond);
            }
        } else if (down & HidNpadButton_Plus) {
            choice = 0;
        } else if ((down & HidNpadButton_A) && g_ln.phase != ISAAC_LAUNCHER_SYNCING &&
                   g_ln.files != ISAAC_FILES_BAD) {
            choice = 1;
            g_ln.phase = ISAAC_LAUNCHER_LAUNCHING;
        } else if ((down & HidNpadButton_Y) && g_ln.phase == ISAAC_LAUNCHER_FAILED && !g_ln_busy) {
            pthread_mutex_unlock(&g_ln_lock);
            if (joinable) pthread_join(thread, NULL);
            stage("launcher: retry");
            joinable = sync_thread_start(&thread) == 0;
            pthread_mutex_lock(&g_ln_lock);
        } else if ((down & HidNpadButton_X) && g_ln.account_action == ISAAC_ACCOUNT_SIGN_OUT) {
            g_ln.signout = ISAAC_SIGNOUT_ASK;
        } else if ((down & HidNpadButton_X) && g_ln.account_action == ISAAC_ACCOUNT_SIGN_IN) {
            pthread_mutex_unlock(&g_ln_lock);
            stage("launcher: sign in");
            signin_open(&thread, &joinable);
            pthread_mutex_lock(&g_ln_lock);
        }
        if (choice == 0) {
            snprintf(g_ln.activity, sizeof g_ln.activity, "Exiting\xe2\x80\xa6");
            g_ln_quit = 1;
            pthread_cond_broadcast(&g_ln_cond);
        }
        g_ln.t = armTicksToNs(armGetSystemTick() - t0) / 1e9f;
        view = g_ln;
        pthread_mutex_unlock(&g_ln_lock);
        u32 stride;
        uint32_t *px = framebufferBegin(&fb, &stride);
        isaac_launcher_draw(px, (int)(stride / 4), &view);
        framebufferEnd(&fb);
        if (choice >= 0) ++last_frames;   /* Launching / Exiting stays up a moment */
    }
    /* Leaving mid-sync waits for the thread: it ends within the network timeout. */
    if (joinable) pthread_join(thread, NULL);
    g_ln_on = 0;
#endif
    framebufferClose(&fb);
    isaac_launcher_release();
    plExit();
    stage("launcher: %s", choice ? "play" : "exit without playing");
    return choice;
}

/* ---- heap ------------------------------------------------------------------ */
/* newlib's heap is the range hbloader hands over (or libnx sets up); a range
 * malloc returns has been seen to fault part way through on hardware, so the
 * boot logs what the process was given and the guest map checks its range. */
extern char *fake_heap_start, *fake_heap_end;

/* 1 when [p, p+n) is mapped read/write heap memory. */
int isaac_native_switch_mapped(const void *p, size_t n) {
    uint64_t a = (uint64_t)(uintptr_t)p, end = a + n;
    while (a < end) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a))) return 0;
        if ((mi.perm & Perm_Rw) != Perm_Rw || (mi.type & MemState_Type) == MemType_Unmapped) {
            stage("heap: %010lx..%010lx not usable (type 0x%x perm %u attr %u), wanted up to %010lx",
                  (unsigned long)mi.addr, (unsigned long)(mi.addr + mi.size), mi.type, mi.perm, mi.attr,
                  (unsigned long)end);
            return 0;
        }
        a = mi.addr + mi.size;
    }
    return 1;
}

/* hbloader keeps one process and one heap for every NRO it runs. Mesa's
 * GPU buffers live in that heap, mapped to the GPU and marked uncached; if
 * they are not released at exit (eglTerminate never returned while the game
 * thread kept the context bound), the next NRO's malloc hands them out: memset's
 * `dc zva` and malloc's own chunk writes then fault on uncached memory
 * ("Se ha cerrado el programa a causa de un error", measured: the second
 * launch in one hbloader process found 60+ such regions above the old guest
 * map). The exit releases them; the boot fences off any it still finds. */
static unsigned heap_scan(uint64_t from, uint64_t *lo, uint64_t *hi, uint64_t *bytes) {
    uint64_t a = from, end = (uint64_t)(uintptr_t)fake_heap_end;
    unsigned n = 0;
    *lo = *hi = *bytes = 0;
    while (a < end) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a)) || !mi.size) break;
        uint64_t r0 = mi.addr < from ? from : mi.addr, r1 = mi.addr + mi.size > end ? end : mi.addr + mi.size;
        if (mi.attr || (mi.perm & Perm_Rw) != Perm_Rw) {
            if (!n++) *lo = r0;
            *hi = r1;
            *bytes += r1 - r0;
        }
        a = mi.addr + mi.size;
    }
    return n;
}

/* Clears the uncached attribute libnx's nvMapCreate leaves on buffers that
 * were never closed; regions still mapped to the GPU refuse and stay. */
static unsigned heap_clear_uncached(void) {
    uint64_t a = (uint64_t)(uintptr_t)fake_heap_start, end = (uint64_t)(uintptr_t)fake_heap_end;
    unsigned cleared = 0;
    while (a < end) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a)) || !mi.size) break;
        if ((mi.attr & MemAttr_IsUncached) && !(mi.attr & MemAttr_IsDeviceMapped) &&
            R_SUCCEEDED(svcSetMemoryAttribute((void *)(uintptr_t)mi.addr, mi.size, MemAttr_IsUncached, 0)))
            ++cleared;
        a = mi.addr + mi.size;
    }
    return cleared;
}

static void heap_report(void) {
    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    stage("memory: total %lu MiB, used %lu MiB; heap override %d (%p, %lu MiB); newlib heap %p..%p (%lu MiB)",
          (unsigned long)(total >> 20), (unsigned long)(used >> 20), envHasHeapOverride(),
          envGetHeapOverrideAddr(), (unsigned long)(envGetHeapOverrideSize() >> 20),
          fake_heap_start, fake_heap_end, (unsigned long)((fake_heap_end - fake_heap_start) >> 20));
    unsigned cleared = heap_clear_uncached();
    uint64_t brk = (uint64_t)(uintptr_t)sbrk(0), lo, hi, bytes;
    unsigned below = heap_scan((uint64_t)(uintptr_t)fake_heap_start, &lo, &hi, &bytes) -
                     heap_scan(brk, &lo, &hi, &bytes);
    unsigned n = heap_scan(brk, &lo, &hi, &bytes);
    stage("heap: %u uncached region(s) restored; %u left by an earlier NRO above the break "
          "(%lu MiB in %010lx..%010lx), %u below it",
          cleared, n, (unsigned long)(bytes >> 20), (unsigned long)lo, (unsigned long)hi, below);
    if (!n) return;
    /* Fence them off: a pad up to just below the first region, a block over
     * all of them that is never freed, then the pad goes back to malloc. */
    void *pad = lo - brk > (2u << 20) ? malloc((size_t)(lo - brk - (2u << 20))) : NULL;
    size_t span = (size_t)(hi - lo) + (4u << 20);
    uint8_t *fence = malloc(span);
    free(pad);
    if (fence && (uint64_t)(uintptr_t)fence <= lo && (uint64_t)(uintptr_t)fence + span >= hi)
        stage("heap: fenced %lu MiB at %p", (unsigned long)(span >> 20), (void *)fence);
    else
        stage("heap: fence failed (%p, %lu MiB); this boot may fault", (void *)fence, (unsigned long)(span >> 20));
}

/* At exit, after eglTerminate: drop any reference to the nvdrv session
 * still held, which unmaps this run's buffers from the GPU, then put the heap
 * back to cached memory for the next NRO. */
static void heap_release(void) {
    uint64_t lo, hi, bytes;
    unsigned n = heap_scan((uint64_t)(uintptr_t)fake_heap_start, &lo, &hi, &bytes);
    stage("heap release: %u region(s) marked after eglTerminate (%lu MiB); closing nvdrv",
          n, (unsigned long)(bytes >> 20));
    for (int i = 0; i < 64; ++i) nvExit();
    unsigned cleared = heap_clear_uncached();
    n = heap_scan((uint64_t)(uintptr_t)fake_heap_start, &lo, &hi, &bytes);
    stage("heap release: nvdrv closed, %u region(s) restored, %u still marked (%lu MiB)",
          cleared, n, (unsigned long)(bytes >> 20));
}

/* ---- the game thread ------------------------------------------------------ */

typedef struct { int argc; char **argv; int rc; } game_args;

static void *game_thread(void *p) {
    game_args *a = p;
    isaac_native_prof_game_thread();
    a->rc = isaac_native_main(a->argc, a->argv);
    isaac_native_gl_release_thread();
    return NULL;
}

static int run_game(void) {
    static char *argv[] = { "isaac", "romfs:/isaac.segs.bin", NULL, "main", NULL };
    argv[2] = (char *)g_guest;
    game_args a = { 4, argv, -1 };
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8u << 20);
    pthread_t t;
    if (pthread_create(&t, &attr, game_thread, &a) != 0) return -1;
    pthread_join(t, NULL);
    return a.rc;
}

/* ---- autotest protocol ---------------------------------------------------- */

static const char *g_return_status = "NOT_REQUESTED";

static int prepare_sphaira_return(void) {
    static const char *paths[] = { "sdmc:/switch/sphaira/sphaira.nro", "sdmc:/switch/sphaira.nro" };
    if (!envHasNextLoad()) return 0;
    for (unsigned i = 0; i < sizeof paths / sizeof paths[0]; ++i) {
        unsigned char header[20];
        FILE *f = fopen(paths[i], "rb");
        if (!f) continue;
        size_t count = fread(header, 1, sizeof header, f);
        fclose(f);
        if (count != sizeof header || memcmp(header + 16, "NRO0", 4)) continue;
        if (R_SUCCEEDED(envSetNextLoad(paths[i], paths[i]))) { g_return_status = "SPHAIRA"; return 1; }
        return 0;
    }
    return 0;
}

static void receipt(const char *event, const char *run_id, const char *result,
                    const char *synthetic, const char *graphics, const char *audio,
                    uint32_t tick, int frames) {
    fprintf(stderr, "SWITCH_TEST {\"event\":\"%s\",\"run_id\":\"%s\",\"result\":\"%s\","
            "\"synthetic\":\"%s\",\"current_pe\":\"NOT_BUILT\",\"frontier\":\"BROWSING_NATIVE\","
            "\"return_to\":\"%s\",\"graphics\":\"%s\",\"filesystem\":\"NOT_BUILT\",\"audio\":\"%s\","
            "\"game_tick\":%u,\"frames\":%d,\"applet_type\":%u}\n",
            event, run_id, result, synthetic, g_return_status, graphics, audio,
            (unsigned)tick, frames, (unsigned)appletGetAppletType());
    fflush(stderr);
}

/* Enter until a run starts, then walk and shoot (the PC smoke timeline). */
static void autotest_input(char *buf, size_t cap, int frames) {
    size_t n = 0;
    for (int f = 120; f <= 840 && n < cap; f += 40) n += snprintf(buf + n, cap - n, "%d:enter,", f);
    for (int f = 900; f + 160 <= frames && n < cap; f += 160)
        n += snprintf(buf + n, cap - n, "%d:d:40,%d:w:40,%d:a:40,%d:s:40,%d:right:30,%d:up:30,",
                      f, f + 40, f + 80, f + 120, f, f + 80);
}

int main(int argc, char **argv) {
    remove(ROOT "/browsing-last-run.txt");
    int automatic = 0, return_sphaira = 0, frames = 1500, mods = 0, no_script = 0;
    int bench_from = 1500, bench_to = 2700, prof_hz = 0, vsync = 0, game_core = -1;
    const char *run_id = "manual", *bench = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--autotest")) automatic = 1;
        else if (!strcmp(argv[i], "--return-to-sphaira")) return_sphaira = 1;
        else if (!strcmp(argv[i], "--run-id") && i + 1 < argc) run_id = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--graphics")) { /* the runner's flag; this NRO always draws */ }
        else if (!strcmp(argv[i], "--mods")) mods = 1;
        else if (!strcmp(argv[i], "--no-script")) no_script = 1;
        else if (!strcmp(argv[i], "--bench") && i + 1 < argc) bench = argv[++i];
        else if (!strcmp(argv[i], "--bench-from") && i + 1 < argc) bench_from = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--bench-to") && i + 1 < argc) bench_to = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--profile-hz") && i + 1 < argc) prof_hz = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--vsync")) vsync = 1;
        else if (!strcmp(argv[i], "--game-core") && i + 1 < argc) game_core = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--env") && i + 1 < argc && strchr(argv[i + 1], '=')) putenv(argv[++i]);
        else { stage("bad argument %s", argv[i]); return 2; }
    }
    stage("start: %d argument(s), autotest=%d", argc, automatic);
    heap_report();
    mkdir(ROOT, 0777);
    load_settings();
    stage("settings: switch_glyphs=%d a_accepts=%d frame_skip=%d render_thread=%d launcher=%d check_game_files=%d zoom=%d%s",
          g_switch_glyphs, g_a_accepts, g_frame_skip, g_render_thread, g_launcher, g_check_files, g_zoom,
          g_zoom_new ? " (new)" : "");
#ifndef ISAAC_NO_STEAM
    stage("settings: steam_sync=%d prompt=%d", g_steam_sync, g_sync_prompt);
#endif
    if (!g_render_thread) setenv("ISAAC_NATIVE_GLQ", "0", 0);
    setenv("ISAAC_NATIVE_SWITCH_GLYPHS", g_switch_glyphs ? (g_a_accepts ? "1" : "2") : "0", 1);
    if (automatic && (strlen(run_id) != 32 || strspn(run_id, "0123456789abcdef") != 32)) return 2;
    if (bench && (!automatic || bench_to <= bench_from || game_core > 2)) { stage("bad bench arguments"); return 2; }
    if (bench) frames = bench_to + 2;
    isaac_native_prof_config(bench ? prof_hz : 0, game_core);
    /* Playing: HOME -> Close asks instead of terminating, so the game quits
     * through its own path and the push uploads what was played. The system
     * waits 15 s after the request, then terminates anyway (an upload cut
     * short is never committed, and the next push sends it again). */
    if (!automatic) appletLockExit();

    int saved_stderr = -1, saved_stdout = -1, nx_socket = -1;
    if (automatic) {
        saved_stderr = dup(STDERR_FILENO);
        saved_stdout = dup(STDOUT_FILENO);
        if (R_FAILED(socketInitializeDefault())) { stage("socketInitializeDefault failed"); return 2; }
        nx_socket = nxlinkStdioForDebug();
        if (nx_socket < 0) { stage("nxlinkStdioForDebug failed"); socketExit(); return 2; }
        stage("nxlink stdio connected");
        dup2(nx_socket, STDOUT_FILENO);
        setvbuf(stdout, NULL, _IOLBF, 0);
    }

    pads_init();
    if (getenv("ISAAC_VPADS")) vpads_init(getenv("ISAAC_VPADS"));

    if (automatic) receipt("begin", run_id, "RUNNING", "NOT_RUN", "NOT_RUN", "NOT_RUN", 0, 0);
    const char *status = "FAIL", *synthetic = "NOT_RUN", *graphics = "NOT_RUN", *audio = "NOT_RUN";
    uint32_t tick = 0;
    int presented = 0;

    if (return_sphaira && !prepare_sphaira_return()) {
        g_return_status = "FAILED";
        fputs("[switch] could not select Sphaira as the return target\n", stderr);
    } else if (appletGetAppletType() != AppletType_Application) {
        status = "WRONG_MODE";
        fputs("[switch] Application mode is required (launch over a title, or hold R)\n", stderr);
    } else if (R_FAILED(romfsInit())) {
        fputs("[switch] RomFS did not mount\n", stderr);
    } else {
        mkdir(ROOT, 0777);
        g_installed = envIsNso();
        const char *mods_dir = ROOT "/guest/mods";
        if (g_installed) {
            g_guest = "romfs:/guest";
            mkdir(ROOT "/mods", 0777);
            /* Someone who played the NRO first has the mods in guest/mods/: read them
               there while mods/ has none, so moving them is not required. */
            mods_dir = has_subdir(ROOT "/mods") || !has_subdir(ROOT "/guest/mods") ? ROOT "/mods"
                                                                                  : ROOT "/guest/mods";
            setenv("ISAAC_NATIVE_MODS_DIR", mods_dir, 1);
        }
        stage("layout: %s, mods in %s", g_installed ? "installed title (game files in RomFS)"
                                                    : "NRO (game files in " ROOT "/guest)", mods_dir);
        setenv("ISAAC_NATIVE_INSTANCE_LIST", "romfs:/instance_index.json", 1);
        static char input[8192], max_frames[16], shots[64], shot_dir[128];
        if (automatic) {
            setenv("ISAAC_SAVE_DIR", ROOT "/saves-autotest", 1);
            snprintf(max_frames, sizeof max_frames, "%d", frames);
            setenv("ISAAC_MAX_FRAMES", max_frames, 1);
            if (!no_script) {               /* --no-script: the pad drives it */
                autotest_input(input, sizeof input, frames);
                setenv("ISAAC_INPUT", input, 1);
            }
            /* A bench shot lands before the window: the read-back would stall it. */
            snprintf(shots, sizeof shots, "%d", bench ? bench_from - 50 : frames > 1000 ? 1000 : frames / 2);
            setenv("ISAAC_NATIVE_SHOTS", shots, 0);    /* --env may name its own */
            snprintf(shot_dir, sizeof shot_dir, ROOT "/shots-%s", run_id);
            mkdir(shot_dir, 0777);
            setenv("ISAAC_NATIVE_SHOT_DIR", shot_dir, 1);
        } else {
            setenv("ISAAC_SAVE_DIR", ROOT "/saves", 1);
            mods = 1;                    /* play mode: the instance's mods/ is mounted */
            setenv("ISAAC_NATIVE_WALL_CLOCK", "1", 1);   /* real time, as the web build plays */
            setenv("ISAAC_RENDER_GATE", g_frame_skip == 2 ? "4" : g_frame_skip == 1 ? "1" : "0", 0);
            /* Full screen: a window of 540 rows down to 480 (zoom=100), 16:9,
             * which the engine fills with 270 down to 240 points (patch 0008). */
            static char view[24];
            int vh = 540 - (60 * g_zoom + 50) / 100, vw = (vh * 16 / 9) & ~1;
            snprintf(view, sizeof view, "%dx%d", vw, vh);
            setenv("ISAAC_NATIVE_FULLSCREEN_VIEW", view, 0);
            if (g_zoom_new) setenv("ISAAC_NATIVE_FULLSCREEN_ON", "1", 0);
            stage("full screen view %s%s", view, g_zoom_new ? ", turned on once" : "");
        }
        if (bench) {
            static char from[16], to[16];
            snprintf(from, sizeof from, "%d", bench_from);
            snprintf(to, sizeof to, "%d", bench_to);
            setenv("ISAAC_NATIVE_BENCH", bench, 1);
            setenv("ISAAC_NATIVE_BENCH_FROM", from, 1);
            setenv("ISAAC_NATIVE_BENCH_TO", to, 1);
            setenv("ISAAC_NATIVE_BENCH_MOD", "romfs:/isaac-bench", 1);
            if (vsync) setenv("ISAAC_NATIVE_VSYNC", "1", 1);
            mods = 0;                    /* the bench mod alone */
        }
        if (mods) setenv("ISAAC_NATIVE_MODS", "1", 1);
        int play = 1;
        if (!automatic) {
            if (g_pad_setup) pads_setup_external();
            check_game_files();
            /* the screen syncs and waits for Play; without it, sync and go */
            int shown = g_launcher ? launcher_run() : -1;
            if (shown < 0) steam_sync_run(0);
            else play = shown;
        }
        if (!play) {
            status = "EXIT";
        } else {
            stage("running the game");
            pads_snapshot("before_game", 1);
            int rc = run_game();
            if (g_exit_tick) stage("game closed %u ms after HOME -> Close", since_exit_request());
            if (!automatic) steam_sync_run(1);
            if (g_exit_tick) stage("push over %u ms after HOME -> Close", since_exit_request());
            tick = isaac_native_game_tick_max();
            presented = isaac_native_gl_frame_count();
            fprintf(stderr, "[switch] game returned %d, game tick %u, %d frames presented\n",
                    rc, (unsigned)tick, presented);
            synthetic = (rc == 0 && tick > 100) ? "PASS" : "FAIL";
            graphics = (isaac_native_gl_state() > 0 && (!automatic || presented >= frames)) ? "PASS" : "FAIL";
            audio = isaac_native_audio_state() > 0 ? "PASS" : "FAIL";
            status = (!strcmp(synthetic, "PASS") && !strcmp(graphics, "PASS") && !strcmp(audio, "PASS"))
                     ? "PASS" : "FAIL";
        }
    }

    /* The receipt goes out before the teardown, so a teardown that blocks
     * still leaves the run's result on record. */
    stage("end: %s (synthetic %s, graphics %s, audio %s, tick %u, frames %d, return %s)",
          status, synthetic, graphics, audio, (unsigned)tick, presented, g_return_status);
    if (automatic) receipt("end", run_id, status, synthetic, graphics, audio, tick, presented);
    stage("audio shutdown");
    isaac_native_audio_shutdown();
    stage("gl shutdown");
    isaac_native_gl_shutdown();
    heap_release();
    romfsExit();
    if (g_exit_tick) stage("teardown done %u ms after HOME -> Close", since_exit_request());
    else stage("teardown done");
    if (automatic) {
        dup2(saved_stderr, STDERR_FILENO);
        dup2(saved_stdout, STDOUT_FILENO);
        close(saved_stderr);
        close(saved_stdout);
        close(nx_socket);
        socketExit();
    }
    vpads_exit();
    pads_restore();
    if (!automatic) appletUnlockExit();
    return !strcmp(status, "PASS") ? 0 : 1;
}
#endif
