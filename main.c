#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272

#define COL_WHITE   0xFFFFFFFF
#define COL_CREAM   0xFFD8E6EE
#define COL_GRAY    0xFFAAAAAA
#define COL_DARK    0xFF23201E
#define COL_PANEL   0xEE2B2724
#define COL_PANEL2  0xEE1E1B19
#define COL_BORDER  0xFF5A534C
#define COL_ORANGE  0xFF286ED6
#define COL_GREEN   0xFF3E8E46
#define COL_BLU     0xFFD07030
#define COL_RED     0xFF3535D0
#define COL_BOARD   0xFF2D4635

#define MAX_BOTS       9
#define MAX_ROCKETS    24
#define MAX_TRACERS    48
#define MAX_DMG_POPUPS 16

#define AT(ptr, idx) (*((ptr) + (idx)))

typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int gate_team; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active, team, kind, fuse; } Rocket;
typedef struct { float x0, y0, z0, x1, y1, z1; unsigned int col; int timer; } Tracer;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team, cd; } Locker;
typedef struct { float x, y, z; int dmg, timer; } DmgPopup;
typedef struct {
    int active, team, cls, hp, max_hp, clip, clip_max, res, res_max;
    int dead_timer, fire_cd, reload_timer, has_intel, wp, role, kills, deaths, score, burn_timer;
    int cloak_timer, uber_charge, uber_timer, metal;
    int sentry_active, sentry_hp, sentry_cd;
    float sentry_x, sentry_y, sentry_z, sentry_yaw;
    int dodge_timer;
    float dodge_dir;
    float x, y, z, yaw, walk, stuck_timer, last_x, last_z;
    const char* name;
} Bot;

MapBox* map_boxes = NULL;
int map_count = 0;
PickupBox* ammo_boxes = NULL;
PickupBox* health_boxes = NULL;
Rocket* rockets = NULL;
Tracer* tracers = NULL;
Explosion* explosions = NULL;
Locker* lockers = NULL;
Bot* bots = NULL;
DmgPopup* dmg_popups = NULL;

int current_map = 0;
int setup_timer = 0;
int bot_difficulty = 1;
int intermission_sec = 30;

float spawn_blu_x = -10.5f, spawn_blu_z = -28.0f, spawn_blu_yaw = -1.5708f;
float spawn_red_x = 10.5f, spawn_red_z = 28.0f, spawn_red_yaw = 1.5708f;
float gate_blu_x = -5.0f, gate_blu_z = -28.0f;
float gate_red_x = 5.0f, gate_red_z = 28.0f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

void load_playtime_stats(int* arr) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_stats.dat", PSP_O_RDONLY, 0777);
    if (fd >= 0) {
        sceIoRead(fd, arr, 10 * sizeof(int));
        sceIoClose(fd);
    }
}

void save_playtime_stats(int* arr) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_stats.dat", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0) {
        sceIoWrite(fd, arr, 10 * sizeof(int));
        sceIoClose(fd);
    }
}

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= 160 || !map_boxes) return;
    MapBox* b = map_boxes + map_count++;
    b->x = x; b->y = y; b->z = z; b->sx = sx; b->sy = sy; b->sz = sz; b->ct = ct; b->cs = cs; b->gate_team = gate_team;
}

void set_pickup_pair(int i, float ax, float ay, float az, float hx, float hy, float hz) {
    AT(ammo_boxes, i) = (PickupBox){ ax, ay, az, 0 };
    AT(health_boxes, i) = (PickupBox){ hx, hy, hz, 0 };
}

void set_locker(int i, float x, float y, float z, int team) {
    AT(lockers, i) = (Locker){ x, y, z, team, 0 };
}

void spawn_tracer(float x0, float y0, float z0, float x1, float y1, float z1, unsigned int col, int life) {
    if (!tracers) return;
    for (int i = 0; i < MAX_TRACERS; i++) {
        if (AT(tracers, i).timer <= 0) {
            AT(tracers, i) = (Tracer){ x0, y0, z0, x1, y1, z1, col, life };
            return;
        }
    }
}

void spawn_rocket(float x, float y, float z, float vx, float vy, float vz, int team, int kind) {
    if (!rockets) return;
    for (int r = 0; r < MAX_ROCKETS; r++) {
        if (!AT(rockets, r).active) {
            AT(rockets, r) = (Rocket){ x, y, z, vx, vy, vz, 1, team, kind, 150 };
            return;
        }
    }
}

void spawn_explosion(float x, float y, float z) {
    if (!explosions) return;
    for (int e = 0; e < 12; e++) {
        if (AT(explosions, e).timer == 0) {
            AT(explosions, e) = (Explosion){ x, y, z, 12 };
            return;
        }
    }
}

void spawn_dmg_popup(float x, float y, float z, int dmg) {
    if (!dmg_popups || dmg <= 0) return;
    for (int i = 0; i < MAX_DMG_POPUPS; i++) {
        if (AT(dmg_popups, i).timer <= 0) {
            AT(dmg_popups, i) = (DmgPopup){ x, y, z, dmg, 45 };
            return;
        }
    }
}

int is_in_spawn_zone(float x, float z, int t) {
    if (current_map == 0) {
        if (t == 1) return (x < -5.2f && z < -20.5f && z > -34.5f);
        return (x > 5.2f && z > 20.5f && z < 34.5f);
    } else if (current_map == 1) {
        if (t == 1) return (x < -5.7f && z < -20.0f && z > -31.5f);
        return (x > 5.7f && z > 20.0f && z < 31.5f);
    } else if (current_map == 2) {
        if (t == 1) return (x < -5.7f && z < -22.5f && z > -34.0f);
        return (x > 5.7f && z > 22.5f && z < 34.0f);
    } else if (current_map == 3) {
        if (t == 1) return (x < -5.7f && z < -24.0f && z > -35.0f);
        return (x > 5.7f && z > 24.0f && z < 35.0f);
    } else {
        if (t == 1) return (x < -5.7f && z < -22.0f && z > -34.0f);
        return (x > 5.7f && z > 22.0f && z < 34.0f);
    }
}

const char* get_map_name(int m) {
    if (m == 0) return "CTF_TURBINE";
    if (m == 1) return "CTF_2FORT";
    if (m == 2) return "CTF_DOUBLECROSS";
    if (m == 3) return "CP_DUSTBOWL";
    return "CTF_SAWMILL";
}

void build_turbine_map(void) {
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
    spawn_blu_x = -10.5f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 10.5f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
    gate_blu_x = -5.0f;   gate_blu_z = -28.0f;
    gate_red_x = 5.0f;    gate_red_z = 28.0f;
    intel_blu_x = 8.0f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
    intel_red_x = -8.0f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;

    add_box(0, -0.5f, 0, 28, 1, 32, flr, w_neu, 0);
    add_box(0, 9.5f, 0, 28, 1, 32, ceil_c, ceil_c, 0);
    add_box(-14.5f, 4.5f, 0, 1, 10, 32, w_neu, w_neu, 0);
    add_box(14.5f, 4.5f, 0, 1, 10, 32, w_neu, w_neu, 0);
    add_box(-5.5f, 2.2f, -4.5f, 3.6f, 4.4f, 3.6f, turb_t, turb_s, 0);
    add_box(-5.5f, 2.2f, -4.5f, 4.4f, 4.0f, 2.4f, turb_t, turb_s, 0);
    add_box(-5.5f, 2.2f, -4.5f, 2.4f, 4.0f, 4.4f, turb_t, turb_s, 0);
    add_box(5.5f, 2.2f, 4.5f, 3.6f, 4.4f, 3.6f, turb_t, turb_s, 0);
    add_box(5.5f, 2.2f, 4.5f, 4.4f, 4.0f, 2.4f, turb_t, turb_s, 0);
    add_box(5.5f, 2.2f, 4.5f, 2.4f, 4.0f, 4.4f, turb_t, turb_s, 0);
    add_box(-11.5f, 2.8f, 0, 5, 0.4f, 18, met, w_neu, 0);
    add_box(11.5f, 2.8f, 0, 5, 0.4f, 18, met, w_neu, 0);
    for (int s = 0; s < 7; s++) {
        add_box(-11.5f, 0.2f + s * 0.4f, 9.5f + s * 0.7f, 4.5f, 0.4f, 0.8f, met, w_neu, 0);
        add_box(11.5f, 0.2f + s * 0.4f, -9.5f - s * 0.7f, 4.5f, 0.4f, 0.8f, met, w_neu, 0);
    }
    add_box(-9.0f, 1.1f, 6.0f, 2.6f, 2.2f, 4.5f, COL_RED, 0xFF282888, 0);
    add_box(9.0f, 1.1f, -6.0f, 2.6f, 2.2f, 4.5f, COL_BLU, 0xFF884828, 0);
    add_box(-9.0f, 4.5f, -16.0f, 10, 9, 1, w_blu, w_blu, 0);
    add_box(9.0f, 4.5f, -16.0f, 10, 9, 1, w_blu, w_blu, 0);
    add_box(0.0f, 6.8f, -16.0f, 8, 4.4f, 1, w_blu, w_blu, 0);
    add_box(-9.0f, 4.5f, 16.0f, 10, 9, 1, w_red, w_red, 0);
    add_box(9.0f, 4.5f, 16.0f, 10, 9, 1, w_red, w_red, 0);
    add_box(0.0f, 6.8f, 16.0f, 8, 4.4f, 1, w_red, w_red, 0);

    add_box(0, -0.5f, -29, 28, 1, 26, flr, w_blu, 0);
    add_box(0, 8.5f, -29, 28, 1, 26, ceil_c, ceil_c, 0);
    add_box(-14.5f, 4.0f, -29, 1, 9, 26, w_blu, w_blu, 0);
    add_box(14.5f, 4.0f, -29, 1, 9, 26, w_blu, w_blu, 0);
    add_box(0, 4.0f, -42.5f, 28, 9, 1, w_blu, w_blu, 0);
    add_box(-5.0f, 4.0f, -21.0f, 1, 8, 10, w_blu, w_blu, 0);
    add_box(-5.0f, 6.2f, -28.0f, 1, 3.6f, 4, w_blu, w_blu, 0);
    add_box(-5.0f, 4.0f, -32.0f, 1, 8, 4, w_blu, w_blu, 0);
    add_box(-9.5f, 4.0f, -34.0f, 9, 8, 1, w_blu, w_blu, 0);
    add_box(-5.0f, 2.2f, -28.0f, 0.6f, 4.4f, 4.0f, gate_b, gate_b, 1);
    add_box(8.0f, 4.0f, -31.0f, 12, 8, 1, w_blu, w_blu, 0);
    add_box(8.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(8.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);

    add_box(0, -0.5f, 29, 28, 1, 26, flr, w_red, 0);
    add_box(0, 8.5f, 29, 28, 1, 26, ceil_c, ceil_c, 0);
    add_box(-14.5f, 4.0f, 29, 1, 9, 26, w_red, w_red, 0);
    add_box(14.5f, 4.0f, 29, 1, 9, 26, w_red, w_red, 0);
    add_box(0, 4.0f, 42.5f, 28, 9, 1, w_red, w_red, 0);
    add_box(5.0f, 4.0f, 21.0f, 1, 8, 10, w_red, w_red, 0);
    add_box(5.0f, 6.2f, 28.0f, 1, 3.6f, 4, w_red, w_red, 0);
    add_box(5.0f, 4.0f, 32.0f, 1, 8, 4, w_red, w_red, 0);
    add_box(9.5f, 4.0f, 34.0f, 9, 8, 1, w_red, w_red, 0);
    add_box(5.0f, 2.2f, 28.0f, 0.6f, 4.4f, 4.0f, gate_r, gate_r, 2);
    add_box(-8.0f, 4.0f, 31.0f, 12, 8, 1, w_red, w_red, 0);
    add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);

    set_locker(0, -13.4f, 1.1f, -24.0f, 1);
set_locker(1, 13.4f, 1.1f, 24.0f, 2);
set_pickup_pair(0, -11.5f, 0.35f, 12.5f, -10.1f, 0.35f, 12.5f);
set_pickup_pair(1, 11.5f, 0.35f, -12.5f, 10.1f, 0.35f, -12.5f);
set_pickup_pair(2, 0.0f, 0.35f, -22.0f, 1.4f, 0.35f, -22.0f);
set_pickup_pair(3, 0.0f, 0.35f, 22.0f, -1.4f, 0.35f, 22.0f);
set_pickup_pair(4, 5.5f, 0.35f, -38.0f, 5.5f, 0.35f, -36.6f);
set_pickup_pair(5, -5.5f, 0.35f, 38.0f, -5.5f, 0.35f, 36.6f);
}
void build_2fort_map(void) {
map_count = 0;
unsigned int dirt = 0xFF4A6075, water = 0xFF886530, wood_t = 0xFF3D5E82, wood_s = 0xFF28405C;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, conc = 0xFF787C82, met = 0xFF60666E;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -25.5f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 25.5f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -25.5f;
gate_red_x = 5.5f;    gate_red_z = 25.5f;
intel_blu_x = 8.0f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
intel_red_x = -8.0f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;
add_box(0, -1.5f, 0, 32, 1, 20, water, water, 0);
add_box(-16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
add_box(16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
for (int s = 0; s < 4; s++) {
add_box(-11.0f, -0.85f + s * 0.25f, -7.0f - s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
add_box(11.0f, -0.85f + s * 0.25f, 7.0f + s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
}
add_box(0, -0.2f, 0, 6.4f, 0.4f, 20.0f, wood_t, wood_s, 0);
add_box(0, 3.2f, 0, 7.0f, 0.4f, 20.0f, wood_t, wood_s, 0);
add_box(-3.0f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(-3.0f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(3.0f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(3.0f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(0, -0.5f, -27, 32, 1, 34, conc, blu_w, 0);
add_box(-16.5f, 4.5f, -27, 1, 11, 34, blu_w, blu_w, 0);
add_box(16.5f, 4.5f, -27, 1, 11, 34, blu_w, blu_w, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(-9.5f, 2.0f, -10.5f, 13, 4, 1, blu_w, blu_w, 0);
add_box(9.5f, 2.0f, -10.5f, 13, 4, 1, blu_w, blu_w, 0);
add_box(0, 3.2f, -12.5f, 32, 0.4f, 4.5f, wood_t, blu_w, 0);
add_box(-8.0f, 3.9f, -10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
add_box(8.0f, 3.9f, -10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
for (int s = 0; s < 8; s++) add_box(12.5f, 0.2f + s * 0.4f, -21.0f + s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
add_box(-11.0f, 4.0f, -20.0f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -31.0f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -25.5f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(-5.5f, 4.0f, -22.0f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -25.5f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -29.0f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -25.5f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(7.0f, 4.0f, -31.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(8.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(0, -0.5f, 27, 32, 1, 34, conc, red_w, 0);
add_box(-16.5f, 4.5f, 27, 1, 11, 34, red_w, red_w, 0);
add_box(16.5f, 4.5f, 27, 1, 11, 34, red_w, red_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(-9.5f, 2.0f, 10.5f, 13, 4, 1, red_w, red_w, 0);
add_box(9.5f, 2.0f, 10.5f, 13, 4, 1, red_w, red_w, 0);
add_box(0, 3.2f, 12.5f, 32, 0.4f, 4.5f, wood_t, red_w, 0);
add_box(-8.0f, 3.9f, 10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
add_box(8.0f, 3.9f, 10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
for (int s = 0; s < 8; s++) add_box(-12.5f, 0.2f + s * 0.4f, 21.0f - s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
add_box(11.0f, 4.0f, 20.0f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 31.0f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 25.5f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(5.5f, 4.0f, 22.0f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 25.5f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 29.0f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 25.5f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-7.0f, 4.0f, 31.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -25.5f, 1);
set_locker(1, 15.4f, 1.1f, 25.5f, 2);
set_pickup_pair(0, -6.5f, -0.65f, 0.0f, -6.5f, -0.65f, 1.4f);
set_pickup_pair(1, 6.5f, -0.65f, 0.0f, 6.5f, -0.65f, -1.4f);
set_pickup_pair(2, -12.0f, 3.75f, -12.5f, -10.5f, 3.75f, -12.5f);
set_pickup_pair(3, 12.0f, 3.75f, 12.5f, 10.5f, 3.75f, 12.5f);
set_pickup_pair(4, 4.5f, 0.35f, -38.0f, 4.5f, 0.35f, -36.6f);
set_pickup_pair(5, -4.5f, 0.35f, 38.0f, -4.5f, 0.35f, 36.6f);
}
void build_doublecross_map(void) {
map_count = 0;
unsigned int asph = 0xFF464950, conc = 0xFF72767C, met = 0xFF5A6068, yel = 0xFF33B5E5;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_x = 9.0f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
intel_red_x = -9.0f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;
add_box(0, 2.8f, 0, 8.0f, 0.5f, 24.0f, asph, met, 0);
add_box(0, 3.06f, 0, 0.35f, 0.04f, 22.0f, yel, yel, 0);
add_box(-3.8f, 3.5f, 0, 0.4f, 0.9f, 24.0f, met, met, 0);
add_box(3.8f, 3.5f, 0, 0.4f, 0.9f, 24.0f, met, met, 0);
add_box(0, -0.5f, 0, 4.4f, 0.4f, 24.0f, met, conc, 0);
add_box(0, -0.5f, -28, 32, 1, 32, conc, blu_w, 0);
add_box(-16.5f, 4.5f, -28, 1, 11, 32, blu_w, blu_w, 0);
add_box(16.5f, 4.5f, -28, 1, 11, 32, blu_w, blu_w, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(-9.0f, 2.8f, -15.0f, 14, 0.5f, 6.0f, asph, blu_w, 0);
add_box(9.0f, 2.8f, -15.0f, 14, 0.5f, 6.0f, asph, blu_w, 0);
for (int s = 0; s < 8; s++) add_box(12.5f, -0.1f + s * 0.4f, -18.0f - s * 0.7f, 4.0f, 0.4f, 0.8f, met, conc, 0);
add_box(-11.0f, 4.0f, -22.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -33.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -28.0f, 12, 0.6f, 12, met, conc, 0);
add_box(-5.5f, 4.0f, -24.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -28.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -31.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -28.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -32.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(9.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(9.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(0, -0.5f, 28, 32, 1, 32, conc, red_w, 0);
add_box(-16.5f, 4.5f, 28, 1, 11, 32, red_w, red_w, 0);
add_box(16.5f, 4.5f, 28, 1, 11, 32, red_w, red_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(-9.0f, 2.8f, 15.0f, 14, 0.5f, 6.0f, asph, red_w, 0);
add_box(9.0f, 2.8f, 15.0f, 14, 0.5f, 6.0f, asph, red_w, 0);
for (int s = 0; s < 8; s++) add_box(-12.5f, -0.1f + s * 0.4f, 18.0f + s * 0.7f, 4.0f, 0.4f, 0.8f, met, conc, 0);
add_box(11.0f, 4.0f, 22.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 33.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 28.0f, 12, 0.6f, 12, met, conc, 0);
add_box(5.5f, 4.0f, 24.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 28.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 31.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 28.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 32.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-9.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-9.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -28.0f, 1);
set_locker(1, 15.4f, 1.1f, 28.0f, 2);
set_pickup_pair(0, -1.2f, 3.35f, 0.0f, 1.2f, 3.35f, 0.0f);
set_pickup_pair(1, -1.0f, 0.05f, 0.0f, 1.0f, 0.05f, 0.0f);
set_pickup_pair(2, -10.0f, 3.35f, -15.0f, -8.5f, 3.35f, -15.0f);
set_pickup_pair(3, 10.0f, 3.35f, 15.0f, 8.5f, 3.35f, 15.0f);
set_pickup_pair(4, 5.5f, 0.35f, -38.0f, 5.5f, 0.35f, -36.6f);
set_pickup_pair(5, -5.5f, 0.35f, 38.0f, -5.5f, 0.35f, 36.6f);
}
void build_dustbowl_map(void) {
map_count = 0;
unsigned int sand = 0xFF5A85B5, rock = 0xFF42628A, wood_t = 0xFF3A5678, wood_s = 0xFF283C54;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, met = 0xFF60666E;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -29.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 29.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -29.0f;
gate_red_x = 5.5f;    gate_red_z = 29.0f;
intel_blu_x = 8.5f;   intel_blu_y = 1.18f;  intel_blu_z = -39.0f;
intel_red_x = -8.5f;  intel_red_y = 1.18f;  intel_red_z = 39.0f;
add_box(0, -0.5f, 0, 32, 1, 90, sand, rock, 0);
add_box(-16.5f, 5.0f, 0, 1, 12, 90, rock, rock, 0);
add_box(16.5f, 5.0f, 0, 1, 12, 90, rock, rock, 0);
add_box(0, 5.0f, -45.5f, 32, 12, 1, blu_w, blu_w, 0);
add_box(0, 5.0f, 45.5f, 32, 12, 1, red_w, red_w, 0);
add_box(0, 2.2f, 0, 4.5f, 4.4f, 4.5f, rock, wood_s, 0);
add_box(-8.5f, 1.4f, -6.0f, 3.2f, 2.8f, 3.2f, wood_t, wood_s, 0);
add_box(8.5f, 1.4f, 6.0f, 3.2f, 2.8f, 3.2f, wood_t, wood_s, 0);
add_box(0, 2.6f, -12.0f, 10.0f, 0.4f, 4.0f, wood_t, wood_s, 0);
add_box(0, 2.6f, 12.0f, 10.0f, 0.4f, 4.0f, wood_t, wood_s, 0);
for (int s = 0; s < 6; s++) {
add_box(-7.5f - s * 0.6f, 0.2f + s * 0.4f, -12.0f, 0.7f, 0.4f, 3.6f, wood_t, wood_s, 0);
add_box(7.5f + s * 0.6f, 0.2f + s * 0.4f, 12.0f, 0.7f, 0.4f, 3.6f, wood_t, wood_s, 0);
}
add_box(-11.0f, 4.0f, -23.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -34.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -29.0f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(-5.5f, 4.0f, -25.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -29.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -32.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -29.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -33.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.5f, 0.5f, -39.0f, 3.0f, 1.0f, 1.6f, met, rock, 0);
add_box(8.5f, 0.02f, -39.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(11.0f, 4.0f, 23.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 34.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 29.0f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(5.5f, 4.0f, 25.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 29.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 32.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 29.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 33.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.5f, 0.5f, 39.0f, 3.0f, 1.0f, 1.6f, met, rock, 0);
add_box(-8.5f, 0.02f, 39.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -29.0f, 1);
set_locker(1, 15.4f, 1.1f, 29.0f, 2);
set_pickup_pair(0, -3.5f, 0.35f, 0.0f, 3.5f, 0.35f, 0.0f);
set_pickup_pair(1, 0.0f, 3.15f, -12.0f, 0.0f, 3.15f, 12.0f);
set_pickup_pair(2, -10.5f, 0.35f, -16.0f, -9.0f, 0.35f, -16.0f);
set_pickup_pair(3, 10.5f, 0.35f, 16.0f, 9.0f, 0.35f, 16.0f);
set_pickup_pair(4, 5.0f, 0.35f, -39.0f, 5.0f, 0.35f, -37.5f);
set_pickup_pair(5, -5.0f, 0.35f, 39.0f, -5.0f, 0.35f, 37.5f);
}
void build_sawmill_map(void) {
map_count = 0;
unsigned int grass = 0xFF3A5A3E, wood_t = 0xFF385272, wood_s = 0xFF26384E, roof = 0xFF424852;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, met = 0xFF68707A, water = 0xFF886530;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_x = 8.5f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
intel_red_x = -8.5f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;
add_box(0, -0.5f, 0, 32, 1, 88, grass, wood_s, 0);
add_box(-16.5f, 4.5f, 0, 1, 11, 88, wood_s, wood_s, 0);
add_box(16.5f, 4.5f, 0, 1, 11, 88, wood_s, wood_s, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(0, 5.2f, 0, 12.0f, 0.5f, 14.0f, roof, wood_s, 0);
add_box(-5.5f, 2.5f, -6.5f, 0.8f, 5.0f, 0.8f, wood_s, wood_s, 0);
add_box(5.5f, 2.5f, -6.5f, 0.8f, 5.0f, 0.8f, wood_s, wood_s, 0);
add_box(-5.5f, 2.5f, 6.5f, 0.8f, 5.0f, 0.8f, wood_s, wood_s, 0);
add_box(5.5f, 2.5f, 6.5f, 0.8f, 5.0f, 0.8f, wood_s, wood_s, 0);
add_box(0, 0.55f, 0, 2.2f, 1.1f, 3.6f, wood_t, met, 0);
add_box(-8.0f, 0.8f, -8.0f, 2.0f, 1.6f, 4.5f, wood_t, wood_s, 0);
add_box(8.0f, 0.8f, 8.0f, 2.0f, 1.6f, 4.5f, wood_t, wood_s, 0);
add_box(11.5f, -0.45f, 0, 6.0f, 0.12f, 18.0f, water, water, 0);
add_box(-11.0f, 4.0f, -22.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -33.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -28.0f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(-5.5f, 4.0f, -24.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -28.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -31.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -28.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -32.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.5f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, wood_s, 0);
add_box(8.5f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(11.0f, 4.0f, 22.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 33.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 28.0f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(5.5f, 4.0f, 24.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 28.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 31.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 28.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 32.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.5f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, wood_s, 0);
add_box(-8.5f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -28.0f, 1);
set_locker(1, 15.4f, 1.1f, 28.0f, 2);
set_pickup_pair(0, -3.2f, 0.35f, 0.0f, 3.2f, 0.35f, 0.0f);
set_pickup_pair(1, 11.5f, -0.15f, -3.0f, 11.5f, -0.15f, 3.0f);
set_pickup_pair(2, -10.5f, 0.35f, -15.0f, -9.0f, 0.35f, -15.0f);
set_pickup_pair(3, 10.5f, 0.35f, 15.0f, 9.0f, 0.35f, 15.0f);
set_pickup_pair(4, 5.0f, 0.35f, -38.0f, 5.0f, 0.35f, -36.5f);
set_pickup_pair(5, -5.0f, 0.35f, 38.0f, -5.0f, 0.35f, 36.5f);
}
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(160 * sizeof(MapBox));
if (!ammo_boxes) ammo_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!health_boxes) health_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!rockets) rockets = (Rocket*)malloc(MAX_ROCKETS * sizeof(Rocket));
if (!tracers) tracers = (Tracer*)malloc(MAX_TRACERS * sizeof(Tracer));
if (!explosions) explosions = (Explosion*)malloc(12 * sizeof(Explosion));
if (!lockers) lockers = (Locker*)malloc(2 * sizeof(Locker));
if (!bots) bots = (Bot*)malloc(MAX_BOTS * sizeof(Bot));
if (!dmg_popups) dmg_popups = (DmgPopup*)malloc(MAX_DMG_POPUPS * sizeof(DmgPopup));
for (int i = 0; i < MAX_ROCKETS; i++) AT(rockets, i).active = 0;
for (int i = 0; i < MAX_TRACERS; i++) AT(tracers, i).timer = 0;
for (int i = 0; i < 12; i++) AT(explosions, i).timer = 0;
for (int i = 0; i < MAX_DMG_POPUPS; i++) AT(dmg_popups, i).timer = 0;
if (m == 0) build_turbine_map();
else if (m == 1) build_2fort_map();
else if (m == 2) build_doublecross_map();
else if (m == 3) build_dustbowl_map();
else build_sawmill_map();
}
void draw_rect(int x, int y, int w, int h, unsigned int color) {
if (w <= 0 || h <= 0) return;
ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
v->color = color; v->x = x; v->y = y; v->z = 0;
(v + 1)->color = color; (v + 1)->x = x + w; (v + 1)->y = y + h; (v + 1)->z = 0;
sceGuDisable(GU_TEXTURE_2D);
sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
void draw_box_outline(int x, int y, int w, int h, unsigned int color) {
draw_rect(x, y, w, 1, color); draw_rect(x, y + h - 1, w, 1, color);
draw_rect(x, y, 1, h, color); draw_rect(x + w - 1, y, 1, h, color);
}
void draw_panel(int x, int y, int w, int h, unsigned int bg) {
draw_rect(x, y, w, h, bg);
draw_box_outline(x, y, w, h, COL_BORDER);
}
void get_glyph_rows(char c, unsigned char* r0, unsigned char* r1, unsigned char* r2, unsigned char* r3, unsigned char* r4, unsigned char* r5, unsigned char* r6) {
if (c >= 'a' && c <= 'z') c -= 32;
*r0=0; *r1=0; *r2=0; *r3=0; *r4=0; *r5=0; *r6=0;
if (c=='A') { *r0=0x0E;*r1=0x11;*r2=0x11;*r3=0x1F;*r4=0x11;*r5=0x11;*r6=0x11; }
else if (c=='B') { *r0=0x1E;*r1=0x11;*r2=0x11;*r3=0x1E;*r4=0x11;*r5=0x11;*r6=0x1E; }
else if (c=='C') { *r0=0x0E;*r1=0x11;*r2=0x10;*r3=0x10;*r4=0x10;*r5=0x11;*r6=0x0E; }
else if (c=='D') { *r0=0x1C;*r1=0x12;*r2=0x11;*r3=0x11;*r4=0x11;*r5=0x12;*r6=0x1C; }
else if (c=='E') { *r0=0x1F;*r1=0x10;*r2=0x10;*r3=0x1E;*r4=0x10;*r5=0x10;*r6=0x1F; }
else if (c=='F') { *r0=0x1F;*r1=0x10;*r2=0x10;*r3=0x1E;*r4=0x10;*r5=0x10;*r6=0x10; }
else if (c=='G') { *r0=0x0E;*r1=0x11;*r2=0x10;*r3=0x17;*r4=0x11;*r5=0x11;*r6=0x0F; }
else if (c=='H') { *r0=0x11;*r1=0x11;*r2=0x11;*r3=0x1F;*r4=0x11;*r5=0x11;*r6=0x11; }
else if (c=='I') { *r0=0x0E;*r1=0x04;*r2=0x04;*r3=0x04;*r4=0x04;*r5=0x04;*r6=0x0E; }
else if (c=='J') { *r0=0x07;*r1=0x02;*r2=0x02;*r3=0x02;*r4=0x12;*r5=0x12;*r6=0x0C; }
else if (c=='K') { *r0=0x11;*r1=0x12;*r2=0x14;*r3=0x18;*r4=0x14;*r5=0x12;*r6=0x11; }
else if (c=='L') { *r0=0x10;*r1=0x10;*r2=0x10;*r3=0x10;*r4=0x10;*r5=0x10;*r6=0x1F; }
else if (c=='M') { *r0=0x11;*r1=0x1B;*r2=0x15;*r3=0x15;*r4=0x11;*r5=0x11;*r6=0x11; }
else if (c=='N') { *r0=0x11;*r1=0x19;*r2=0x15;*r3=0x13;*r4=0x11;*r5=0x11;*r6=0x11; }
else if (c=='O') { *r0=0x0E;*r1=0x11;*r2=0x11;*r3=0x11;*r4=0x11;*r5=0x11;*r6=0x0E; }
else if (c=='P') { *r0=0x1E;*r1=0x11;*r2=0x11;*r3=0x1E;*r4=0x10;*r5=0x10;*r6=0x10; }
else if (c=='Q') { *r0=0x0E;*r1=0x11;*r2=0x11;*r3=0x11;*r4=0x15;*r5=0x12;*r6=0x0D; }
else if (c=='R') { *r0=0x1E;*r1=0x11;*r2=0x11;*r3=0x1E;*r4=0x14;*r5=0x12;*r6=0x11; }
else if (c=='S') { *r0=0x0F;*r1=0x10;*r2=0x10;*r3=0x0E;*r4=0x01;*r5=0x01;*r6=0x1E; }
else if (c=='T') { *r0=0x1F;*r1=0x04;*r2=0x04;*r3=0x04;*r4=0x04;*r5=0x04;*r6=0x04; }
else if (c=='U') { *r0=0x11;*r1=0x11;*r2=0x11;*r3=0x11;*r4=0x11;*r5=0x11;*r6=0x0E; }
else if (c=='V') { *r0=0x11;*r1=0x11;*r2=0x11;*r3=0x11;*r4=0x11;*r5=0x0A;*r6=0x04; }
else if (c=='W') { *r0=0x11;*r1=0x11;*r2=0x11;*r3=0x15;*r4=0x15;*r5=0x15;*r6=0x0A; }
else if (c=='X') { *r0=0x11;*r1=0x11;*r2=0x0A;*r3=0x04;*r4=0x0A;*r5=0x11;*r6=0x11; }
else if (c=='Y') { *r0=0x11;*r1=0x11;*r2=0x0A;*r3=0x04;*r4=0x04;*r5=0x04;*r6=0x04; }
else if (c=='Z') { *r0=0x1F;*r1=0x01;*r2=0x02;*r3=0x04;*r4=0x08;*r5=0x10;*r6=0x1F; }
else if (c=='0') { *r0=0x0E;*r1=0x11;*r2=0x13;*r3=0x15;*r4=0x19;*r5=0x11;*r6=0x0E; }
else if (c=='1') { *r0=0x04;*r1=0x0C;*r2=0x04;*r3=0x04;*r4=0x04;*r5=0x04;*r6=0x0E; }
else if (c=='2') { *r0=0x0E;*r1=0x11;*r2=0x01;*r3=0x02;*r4=0x04;*r5=0x08;*r6=0x1F; }
else if (c=='3') { *r0=0x1E;*r1=0x01;*r2=0x01;*r3=0x0E;*r4=0x01;*r5=0x01;*r6=0x1E; }
else if (c=='4') { *r0=0x02;*r1=0x06;*r2=0x0A;*r3=0x12;*r4=0x1F;*r5=0x02;*r6=0x02; }
else if (c=='5') { *r0=0x1F;*r1=0x10;*r2=0x1E;*r3=0x01;*r4=0x01;*r5=0x11;*r6=0x0E; }
else if (c=='6') { *r0=0x06;*r1=0x08;*r2=0x10;*r3=0x1E;*r4=0x11;*r5=0x11;*r6=0x0E; }
else if (c=='7') { *r0=0x1F;*r1=0x01;*r2=0x02;*r3=0x04;*r4=0x08;*r5=0x08;*r6=0x08; }
else if (c=='8') { *r0=0x0E;*r1=0x11;*r2=0x11;*r3=0x0E;*r4=0x11;*r5=0x11;*r6=0x0E; }
else if (c=='9') { *r0=0x0E;*r1=0x11;*r2=0x11;*r3=0x0F;*r4=0x01;*r5=0x02;*r6=0x0C; }
else if (c==':') { *r1=0x04;*r2=0x04;*r4=0x04;*r5=0x04; }
else if (c=='.') { *r5=0x04;*r6=0x04; }
else if (c==',') { *r4=0x04;*r5=0x04;*r6=0x08; }
else if (c=='-') { *r3=0x1F; }
else if (c=='_') { *r6=0x1F; }
else if (c=='/') { *r0=0x01;*r1=0x02;*r2=0x04;*r3=0x04;*r4=0x08;*r5=0x10; }
else if (c=='!') { *r0=0x04;*r1=0x04;*r2=0x04;*r3=0x04;*r4=0x04;*r6=0x04; }
else if (c=='?') { *r0=0x0E;*r1=0x11;*r2=0x02;*r3=0x04;*r4=0x04;*r6=0x04; }
else if (c=='%') { *r0=0x19;*r1=0x1A;*r2=0x02;*r3=0x04;*r4=0x08;*r5=0x0B;*r6=0x13; }
else if (c=='(') { *r0=0x02;*r1=0x04;*r2=0x08;*r3=0x08;*r4=0x08;*r5=0x04;*r6=0x02; }
else if (c==')') { *r0=0x08;*r1=0x04;*r2=0x02;*r3=0x02;*r4=0x02;*r5=0x04;*r6=0x08; }
else if (c=='<') { *r1=0x02;*r2=0x04;*r3=0x08;*r4=0x04;*r5=0x02; }
else if (c=='>') { *r1=0x08;*r2=0x04;*r3=0x02;*r4=0x04;*r5=0x08; }
else if (c=='|') { *r0=0x04;*r1=0x04;*r2=0x04;*r3=0x04;*r4=0x04;*r5=0x04;*r6=0x04; }
else if (c=='+') { *r1=0x04;*r2=0x04;*r3=0x1F;*r4=0x04;*r5=0x04; }
}
void draw_text_gu(int x, int y, const char* text, unsigned int color, int scale) {
if (!text) return;
int cx = x;
for (int i = 0; *(text + i) != 0; i++) {
char ch = *(text + i);
if (ch != ' ') {
unsigned char r0, r1, r2, r3, r4, r5, r6;
get_glyph_rows(ch, &r0, &r1, &r2, &r3, &r4, &r5, &r6);
for (int row = 0; row < 7; row++) {
unsigned char bits = (row==0)?r0:((row==1)?r1:((row==2)?r2:((row==3)?r3:((row==4)?r4:((row==5)?r5:r6)))));
for (int col = 0; col < 5; col++) {
if (bits & (1 << (4 - col))) {
draw_rect(cx + col * scale, y + row * scale, scale, scale, color);
}
}
}
}
cx += 6 * scale;
}
}
void draw_text_centered(int x, int w, int y, const char* text, unsigned int color, int scale) {
int tw = (int)strlen(text) * 6 * scale - scale;
draw_text_gu(x + (w - tw) / 2, y, text, color, scale);
}
void draw_tf_button(int x, int y, int w, int h, const char* label, int selected, unsigned int base_col) {
draw_rect(x, y, w, h, selected ? COL_ORANGE : base_col);
draw_box_outline(x, y, w, h, selected ? COL_WHITE : COL_BORDER);
draw_text_centered(x, w, y + (h - 7) / 2, label, COL_WHITE, 1);
}
int project_to_screen(float wx, float wy, float wz, float cx, float cy, float cz, float yaw, float pitch, int* sx, int* sy) {
float dx = wx - cx, dy = wy - cy, dz = wz - cz;
float cosy = cosf(yaw), siny = sinf(yaw);
float rx = dx * cosy - dz * siny;
float rz1 = dx * siny + dz * cosy;
float cosp = cosf(pitch), sinp = sinf(pitch);
float ry = dy * cosp + rz1 * sinp;
float rz = -dy * sinp + rz1 * cosp;
if (rz >= -0.35f) return 0;
float f = 1.0f / tanf(65.0f * 0.5f * 3.14159265f / 180.0f);
float aspect = 480.0f / 272.0f;
float ndcx = (rx * f / aspect) / (-rz);
float ndcy = (ry * f) / (-rz);
if (ndcx < -1.1f || ndcx > 1.1f || ndcy < -1.1f || ndcy > 1.1f) return 0;
*sx = (int)((ndcx + 1.0f) * 0.5f * 480.0f);
*sy = (int)((1.0f - ndcy) * 0.5f * 272.0f);
return 1;
}
void set_v3d(Vertex3D* v, int idx, unsigned int col, float x, float y, float z) {
    Vertex3D* p = v + idx;
    p->color = col; p->x = x; p->y = y; p->z = z;
}

float dist_2d(float dx, float dz) {
    return sqrtf(dx * dx + dz * dz);
}

void draw_3d_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    unsigned int cb = (cs & 0xFF000000) | (((cs >> 1) & 0x007F7F7F));
    Vertex3D* v = (Vertex3D*)sceGuGetMemory(36 * sizeof(Vertex3D));
    float x0 = cx - hx, x1 = cx + hx, y0 = cy - hy, y1 = cy + hy, z0 = cz - hz, z1 = cz + hz;
    set_v3d(v, 0, ct, x0, y1, z0); set_v3d(v, 1, ct, x0, y1, z1); set_v3d(v, 2, ct, x1, y1, z1);
    set_v3d(v, 3, ct, x0, y1, z0); set_v3d(v, 4, ct, x1, y1, z1); set_v3d(v, 5, ct, x1, y1, z0);
    set_v3d(v, 6, cb, x0, y0, z0); set_v3d(v, 7, cb, x1, y0, z1); set_v3d(v, 8, cb, x0, y0, z1);
    set_v3d(v, 9, cb, x0, y0, z0); set_v3d(v,10, cb, x1, y0, z0); set_v3d(v,11, cb, x1, y0, z1);
    set_v3d(v,12, cs, x0, y0, z1); set_v3d(v,13, cs, x1, y0, z1); set_v3d(v,14, cs, x1, y1, z1);
    set_v3d(v,15, cs, x0, y0, z1); set_v3d(v,16, cs, x1, y1, z1); set_v3d(v,17, cs, x0, y1, z1);
    set_v3d(v,18, cs, x0, y0, z0); set_v3d(v,19, cs, x1, y1, z0); set_v3d(v,20, cs, x1, y0, z0);
    set_v3d(v,21, cs, x0, y0, z0); set_v3d(v,22, cs, x0, y1, z0); set_v3d(v,23, cs, x1, y1, z0);
    set_v3d(v,24, cs, x0, y0, z0); set_v3d(v,25, cs, x0, y0, z1); set_v3d(v,26, cs, x0, y1, z1);
    set_v3d(v,27, cs, x0, y0, z0); set_v3d(v,28, cs, x0, y1, z1); set_v3d(v,29, cs, x0, y1, z0);
    set_v3d(v,30, cs, x1, y0, z0); set_v3d(v,31, cs, x1, y1, z1); set_v3d(v,32, cs, x1, y0, z1);
    set_v3d(v,33, cs, x1, y0, z0); set_v3d(v,34, cs, x1, y1, z0); set_v3d(v,35, cs, x1, y1, z1);
    sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);
}

void draw_skybox(int map_id, float cam_x, float cam_y, float cam_z, float anim) {
    if (map_id == 0) return;
    sceGuDisable(GU_DEPTH_TEST);
    sceGumPushMatrix();
    ScePspFVector3 sp = { cam_x, cam_y, cam_z };
    sceGumTranslate(&sp);

    float D = 95.0f;
    Vertex3D* v = (Vertex3D*)sceGuGetMemory(30 * sizeof(Vertex3D));
    unsigned int top_c, hor_c, gnd_c;

    if (map_id == 1 || map_id == 3) {
        top_c = 0xFFE59B52;
        hor_c = 0xFF8EC5F5;
        gnd_c = 0xFF526A84;
    } else if (map_id == 4) {
        top_c = 0xFF586575;
        hor_c = 0xFF8C9AA8;
        gnd_c = 0xFF2D3C2E;
    } else {
        top_c = 0xFF1A100C;
        hor_c = 0xFF422A1E;
        gnd_c = 0xFF141110;
    }

    set_v3d(v, 0, top_c, -D, D, -D); set_v3d(v, 1, top_c,  D, D, -D); set_v3d(v, 2, top_c,  D, D,  D);
    set_v3d(v, 3, top_c, -D, D, -D); set_v3d(v, 4, top_c,  D, D,  D); set_v3d(v, 5, top_c, -D, D,  D);

    set_v3d(v, 6, hor_c, -D, -15, -D); set_v3d(v, 7, hor_c,  D, -15, -D); set_v3d(v, 8, top_c,  D,  D, -D);
    set_v3d(v, 9, hor_c, -D, -15, -D); set_v3d(v,10, top_c,  D,  D, -D); set_v3d(v,11, top_c, -D,  D, -D);

    set_v3d(v,12, hor_c,  D, -15,  D); set_v3d(v,13, hor_c, -D, -15,  D); set_v3d(v,14, top_c, -D,  D,  D);
    set_v3d(v,15, hor_c,  D, -15,  D); set_v3d(v,16, top_c, -D,  D,  D); set_v3d(v,17, top_c,  D,  D,  D);

    set_v3d(v,18, hor_c, -D, -15,  D); set_v3d(v,19, hor_c, -D, -15, -D); set_v3d(v,20, top_c, -D,  D, -D);
    set_v3d(v,21, hor_c, -D, -15,  D); set_v3d(v,22, top_c, -D,  D, -D); set_v3d(v,23, top_c, -D,  D,  D);

    set_v3d(v,24, hor_c,  D, -15, -D); set_v3d(v,25, hor_c,  D, -15,  D); set_v3d(v,26, top_c,  D,  D,  D);
    set_v3d(v,27, hor_c,  D, -15, -D); set_v3d(v,28, top_c,  D,  D,  D); set_v3d(v,29, top_c,  D,  D, -D);
    sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 30, 0, v);
    draw_3d_box(0, -45.0f, 0, D * 2.0f, 60.0f, D * 2.0f, gnd_c, gnd_c);

    if (map_id == 1 || map_id == 3) {
        draw_3d_box(-55.0f, -6.0f, -86.0f, 48.0f, 22.0f, 8.0f, 0xFF6B85A4, 0xFF566E8C);
        draw_3d_box( 48.0f, -5.0f, -86.0f, 54.0f, 26.0f, 8.0f, 0xFF657F9E, 0xFF526A88);
        draw_3d_box(-52.0f, -6.0f,  86.0f, 50.0f, 22.0f, 8.0f, 0xFF6B85A4, 0xFF566E8C);
        draw_3d_box( 52.0f, -5.0f,  86.0f, 48.0f, 25.0f, 8.0f, 0xFF657F9E, 0xFF526A88);
        draw_3d_box(36.0f, 44.0f, -85.0f, 11.0f, 11.0f, 2.0f, 0xFFFFEEAA, 0xFFFFDD88);
        float drift = sinf(anim * 0.08f) * 8.0f;
        draw_3d_box(-35.0f + drift, 38.0f, -82.0f, 26.0f, 4.5f, 4.0f, 0xEEFFFFFF, 0xDDEEF4FF);
        draw_3d_box( 18.0f - drift, 46.0f, -82.0f, 32.0f, 5.0f, 4.0f, 0xEEFFFFFF, 0xDDEEF4FF);
        draw_3d_box(-22.0f - drift, 40.0f,  82.0f, 28.0f, 4.5f, 4.0f, 0xEEFFFFFF, 0xDDEEF4FF);
        draw_3d_box( 30.0f + drift, 36.0f,  82.0f, 24.0f, 4.0f, 4.0f, 0xEEFFFFFF, 0xDDEEF4FF);
    } else if (map_id == 2) {
        draw_3d_box(-34.0f, 46.0f, -84.0f, 9.5f, 9.5f, 2.0f, 0xFFFFF4DC, 0xFFEEDDBB);
        draw_3d_box(-52.0f, 54.0f, -84.0f, 1.4f, 1.4f, 1.4f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box(-12.0f, 60.0f, -84.0f, 1.6f, 1.6f, 1.6f, 0xFFFFEECC, 0xFFFFEECC);
        draw_3d_box( 28.0f, 52.0f, -84.0f, 1.4f, 1.4f, 1.4f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box( 54.0f, 44.0f, -84.0f, 1.5f, 1.5f, 1.5f, 0xFFFFEECC, 0xFFFFEECC);
        draw_3d_box(-44.0f, 48.0f,  84.0f, 1.5f, 1.5f, 1.5f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box( 16.0f, 58.0f,  84.0f, 1.4f, 1.4f, 1.4f, 0xFFFFEECC, 0xFFFFEECC);
        draw_3d_box( 48.0f, 50.0f,  84.0f, 1.6f, 1.6f, 1.6f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box(-84.0f, -4.0f, -25.0f, 8.0f, 26.0f, 55.0f, 0xFF281C18, 0xFF1E1512);
        draw_3d_box( 84.0f, -3.0f,  25.0f, 8.0f, 28.0f, 55.0f, 0xFF281C18, 0xFF1E1512);
        draw_3d_box(-79.0f, -8.0f, -18.0f, 1.5f, 1.5f, 1.5f, 0xFF44AAFF, 0xFF44AAFF);
        draw_3d_box( 79.0f, -9.0f,  14.0f, 1.5f, 1.5f, 1.5f, 0xFFFFAA44, 0xFFFFAA44);
    }
    sceGumPopMatrix();
    sceGuEnable(GU_DEPTH_TEST);
}

void draw_tracers(void) {
    if (!tracers) return;
    for (int i = 0; i < MAX_TRACERS; i++) {
        Tracer* t = tracers + i;
        if (t->timer > 0) {
            Vertex3D* v = (Vertex3D*)sceGuGetMemory(2 * sizeof(Vertex3D));
            set_v3d(v, 0, t->col, t->x0, t->y0, t->z0);
            set_v3d(v, 1, t->col, t->x1, t->y1, t->z1);
            sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, v);
        }
    }
}

void draw_resupply_locker(float x, float y, float z, int team) {
    float dir = (team == 1) ? 1.0f : -1.0f;
    unsigned int body = 0xFF565E66, dark = 0xFF2E3338, door = 0xFF6C7680, trim = (team == 1) ? 0xFFD07030 : 0xFF3535D0;
    draw_3d_box(x, y, z, 0.72f, 2.20f, 1.40f, body, dark);
    draw_3d_box(x + dir * 0.37f, y + 0.98f, z, 0.06f, 0.14f, 1.36f, trim, trim);
    draw_3d_box(x + dir * 0.37f, y, z - 0.34f, 0.05f, 1.76f, 0.60f, door, body);
    draw_3d_box(x + dir * 0.37f, y, z + 0.34f, 0.05f, 1.76f, 0.60f, door, body);
    draw_3d_box(x + dir * 0.41f, y, z - 0.08f, 0.04f, 0.24f, 0.04f, 0xFFCCCCCC, 0xFF999999);
    draw_3d_box(x + dir * 0.41f, y, z + 0.08f, 0.04f, 0.24f, 0.04f, 0xFFCCCCCC, 0xFF999999);
    draw_3d_box(x + dir * 0.40f, y + 0.45f, z - 0.34f, 0.03f, 0.20f, 0.20f, 0xFFEEEEEE, 0xFFCCCCCC);
    draw_3d_box(x + dir * 0.41f, y + 0.45f, z - 0.34f, 0.03f, 0.14f, 0.05f, 0xFF2222DD, 0xFF2222DD);
    draw_3d_box(x + dir * 0.41f, y + 0.45f, z - 0.34f, 0.03f, 0.05f, 0.14f, 0xFF2222DD, 0xFF2222DD);
    draw_3d_box(x + dir * 0.40f, y + 0.45f, z + 0.34f, 0.03f, 0.18f, 0.24f, 0xFF44AA55, 0xFF287735);
}

void draw_briefcase(float x, float y, float z, int team, float rot) {
    unsigned int c1 = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
    unsigned int c2 = (team == 1) ? 0xFFCC6611 : 0xFF1122CC;
    sceGumPushMatrix();
    ScePspFVector3 pos = { x, y, z };
    sceGumTranslate(&pos);
    sceGumRotateY(rot);
    draw_3d_box(0, 0.0f, 0, 0.65f, 0.42f, 0.22f, c1, c2);
    draw_3d_box(0, 0.24f, 0, 0.24f, 0.08f, 0.08f, 0xFFAAAAAA, 0xFF777777);
    draw_3d_box(-0.22f, 0.21f, 0, 0.08f, 0.05f, 0.14f, 0xFFDDDDDD, 0xFF999999);
    draw_3d_box(0.22f, 0.21f, 0, 0.08f, 0.05f, 0.14f, 0xFFDDDDDD, 0xFF999999);
    sceGumPopMatrix();
}

void draw_sentry(float x, float y, float z, int team, float yaw, int fire_flash, int ghost) {
    unsigned int c1 = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
    unsigned int c2 = (team == 1) ? 0xFFAA5511 : 0xFF1122AA;
    unsigned int met = 0xFF5A626A, dark = 0xFF22252A, yel = 0xFF33B5E5;
    if (ghost) { c1 = 0x66FFCC44; c2 = 0x66CC9922; met = 0x55AAAAAA; dark = 0x55777777; yel = 0x5544DDFF; }
    sceGumPushMatrix();
    ScePspFVector3 pos = { x, y, z };
    sceGumTranslate(&pos);
    draw_3d_box(-0.26f, 0.16f,  0.26f, 0.10f, 0.32f, 0.10f, dark, dark);
    draw_3d_box( 0.26f, 0.16f,  0.26f, 0.10f, 0.32f, 0.10f, dark, dark);
    draw_3d_box( 0.00f, 0.16f, -0.30f, 0.10f, 0.32f, 0.10f, dark, dark);
    draw_3d_box(-0.28f, 0.03f,  0.28f, 0.18f, 0.06f, 0.18f, met, dark);
    draw_3d_box( 0.28f, 0.03f,  0.28f, 0.18f, 0.06f, 0.18f, met, dark);
    draw_3d_box( 0.00f, 0.03f, -0.32f, 0.18f, 0.06f, 0.18f, met, dark);
    draw_3d_box(0.0f, 0.34f, 0.0f, 0.36f, 0.08f, 0.36f, met, dark);
    draw_3d_box(0.0f, 0.46f, 0.0f, 0.18f, 0.20f, 0.18f, dark, dark);
    sceGumRotateY(yaw);
    draw_3d_box(0.0f, 0.72f, -0.02f, 0.48f, 0.36f, 0.56f, c1, c2);
    draw_3d_box(0.0f, 0.92f, -0.04f, 0.38f, 0.08f, 0.42f, met, dark);
    draw_3d_box(-0.30f, 0.70f, -0.04f, 0.16f, 0.28f, 0.32f, 0xFF3E4A3A, dark);
    draw_3d_box(-0.23f, 0.80f,  0.04f, 0.08f, 0.05f, 0.14f, yel, 0xFF886622);
    draw_3d_box(0.0f, 0.72f, 0.32f, 0.24f, 0.22f, 0.16f, met, dark);
    draw_3d_box(-0.06f, 0.75f, 0.52f, 0.05f, 0.05f, 0.42f, dark, dark);
    draw_3d_box( 0.06f, 0.75f, 0.52f, 0.05f, 0.05f, 0.42f, dark, dark);
    draw_3d_box(-0.06f, 0.67f, 0.52f, 0.05f, 0.05f, 0.42f, dark, dark);
    draw_3d_box( 0.06f, 0.67f, 0.52f, 0.05f, 0.05f, 0.42f, dark, dark);
   draw_3d_box(0.16f, 0.95f, 0.12f, 0.12f, 0.12f, 0.18f, dark, dark);
draw_3d_box(0.16f, 0.95f, 0.22f, 0.08f, 0.08f, 0.03f, (team == 1) ? 0xFFFFAA22 : 0xFF2222FF, dark);
if (fire_flash > 0 && !ghost) draw_3d_box(0.0f, 0.71f, 0.80f, 0.26f, 0.26f, 0.22f, 0xFF44EEFF, 0xFF1188FF);
sceGumPopMatrix();
}
void draw_scattergun_model(void) {
unsigned int wood = 0xFF345682, wood_d = 0xFF223A5A, steel = 0xFF68707A, dark = 0xFF25282E, drum = 0xFF484E56;
draw_3d_box(0.0f, -0.02f, 0.20f, 0.08f, 0.13f, 0.34f, wood, wood_d);
draw_3d_box(0.0f, 0.03f, 0.02f, 0.09f, 0.11f, 0.20f, steel, dark);
draw_3d_box(0.0f, 0.01f, -0.06f, 0.13f, 0.12f, 0.14f, drum, dark);
draw_3d_box(0.0f, -0.06f, 0.04f, 0.05f, 0.08f, 0.14f, dark, dark);
draw_3d_box(-0.026f, 0.05f, -0.34f, 0.042f, 0.045f, 0.56f, steel, dark);
draw_3d_box(0.026f, 0.05f, -0.34f, 0.042f, 0.045f, 0.56f, steel, dark);
draw_3d_box(0.0f, -0.01f, -0.26f, 0.075f, 0.055f, 0.28f, wood, wood_d);
draw_3d_box(0.0f, 0.085f, -0.58f, 0.02f, 0.03f, 0.03f, 0xFFEEEEEE, 0xFFAAAAAA);
}
void draw_weapon_model(int cls, int team, float spin_angle) {
unsigned int wood = 0xFF345682, wood_d = 0xFF223A5A, steel = 0xFF68707A, dark = 0xFF22252A, white = 0xFFEEEEEE;
unsigned int suit = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
unsigned int suit_d = (team == 1) ? 0xFFA05015 : 0xFF1818A0;
if (cls == 1) {
draw_scattergun_model();
} else if (cls == 2) {
draw_3d_box(0.0f, 0.10f, -0.15f, 0.18f, 0.18f, 1.05f, 0xFF3E5240, 0xFF28382A);
draw_3d_box(0.0f, 0.10f, -0.72f, 0.22f, 0.22f, 0.15f, dark, dark);
draw_3d_box(0.0f, 0.10f,  0.42f, 0.20f, 0.20f, 0.12f, dark, dark);
draw_3d_box(0.0f, -0.04f, -0.02f, 0.06f, 0.12f, 0.10f, wood, wood_d);
draw_3d_box(0.10f, 0.18f, -0.25f, 0.04f, 0.08f, 0.12f, steel, dark);
} else if (cls == 3) {
draw_3d_box(0.0f, 0.02f, -0.14f, 0.14f, 0.15f, 0.86f, steel, dark);
draw_3d_box(0.0f, -0.10f, -0.04f, 0.15f, 0.16f, 0.34f, suit, suit_d);
draw_3d_box(0.0f, 0.02f, -0.62f, 0.11f, 0.11f, 0.16f, dark, dark);
draw_3d_box(0.03f, -0.01f, -0.74f, 0.04f, 0.04f, 0.12f, 0xFF2299FF, 0xFF1166CC);
} else if (cls == 4) {
draw_3d_box(0.0f, -0.02f, 0.22f, 0.08f, 0.12f, 0.26f, wood, wood_d);
draw_3d_box(0.0f, 0.02f, -0.04f, 0.22f, 0.22f, 0.24f, 0xFF484E56, dark);
draw_3d_box(0.0f, 0.04f, -0.34f, 0.12f, 0.12f, 0.44f, dark, steel);
draw_3d_box(0.0f, -0.05f, -0.28f, 0.06f, 0.09f, 0.12f, wood, wood_d);
} else if (cls == 5) {
draw_3d_box(0.0f, 0.0f, -0.16f, 0.25f, 0.25f, 0.62f, dark, steel);
draw_3d_box(0.0f, -0.14f, -0.02f, 0.20f, 0.15f, 0.26f, 0xFF383C42, dark);
draw_3d_box(0.0f, 0.14f, -0.22f, 0.18f, 0.04f, 0.30f, steel, dark);
sceGumPushMatrix();
ScePspFVector3 bp = { 0.0f, 0.0f, -0.68f };
sceGumTranslate(&bp);
sceGumRotateZ(spin_angle);
draw_3d_box(-0.05f, 0.05f, 0.0f, 0.04f, 0.04f, 0.54f, steel, dark);
draw_3d_box( 0.05f, 0.05f, 0.0f, 0.04f, 0.04f, 0.54f, steel, dark);
draw_3d_box(-0.05f,-0.05f, 0.0f, 0.04f, 0.04f, 0.54f, steel, dark);
draw_3d_box( 0.05f,-0.05f, 0.0f, 0.04f, 0.04f, 0.54f, steel, dark);
draw_3d_box(0.0f, 0.0f, -0.18f, 0.15f, 0.15f, 0.05f, dark, dark);
sceGumPopMatrix();
} else if (cls == 6) {
draw_3d_box(0.0f, -0.02f, 0.20f, 0.08f, 0.12f, 0.32f, wood, wood_d);
draw_3d_box(0.0f, 0.02f, -0.06f, 0.09f, 0.11f, 0.28f, steel, dark);
draw_3d_box(0.0f, 0.05f, -0.38f, 0.05f, 0.05f, 0.54f, dark, steel);
draw_3d_box(0.0f, -0.01f, -0.32f, 0.08f, 0.06f, 0.22f, wood, wood_d);
} else if (cls == 7) {
draw_3d_box(0.0f, 0.02f, -0.08f, 0.17f, 0.18f, 0.58f, white, 0xFFCCCCCC);
draw_3d_box(0.0f, 0.02f, -0.46f, 0.11f, 0.11f, 0.24f, suit, suit_d);
draw_3d_box(0.0f, 0.02f, -0.62f, 0.14f, 0.14f, 0.10f, steel, dark);
draw_3d_box(0.0f, 0.14f, -0.10f, 0.04f, 0.06f, 0.24f, steel, dark);
} else if (cls == 8) {
draw_3d_box(0.0f, -0.02f, 0.22f, 0.08f, 0.13f, 0.36f, wood, wood_d);
draw_3d_box(0.0f, 0.01f, -0.12f, 0.09f, 0.11f, 0.44f, wood, wood_d);
draw_3d_box(0.0f, 0.04f, -0.52f, 0.04f, 0.04f, 0.66f, dark, steel);
draw_3d_box(0.0f, 0.12f, -0.14f, 0.06f, 0.06f, 0.36f, dark, dark);
draw_3d_box(0.0f, 0.12f, -0.34f, 0.08f, 0.08f, 0.06f, 0xFF88CCFF, dark);
} else {
draw_3d_box(0.0f, 0.0f, -0.12f, 0.05f, 0.07f, 0.24f, dark, steel);
draw_3d_box(0.0f, 0.01f, -0.24f, 0.07f, 0.08f, 0.04f, steel, dark);
draw_3d_box(0.0f, 0.01f, -0.36f, 0.02f, 0.04f, 0.24f, white, 0xFFBBBBBB);
}
}
void draw_character_model(int cls, int team, int uber, float walk_phase, int third_person) {
unsigned int suit = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
unsigned int suit_d = (team == 1) ? 0xFFA05015 : 0xFF1818A0;
unsigned int pants = (team == 1) ? 0xFF604838 : 0xFF383858;
unsigned int skin = 0xFF8AA8D8;
unsigned int vest = 0xFF484440, met = 0xFF5A626A, dark = 0xFF22252A, white = 0xFFEEEEEE, yel = 0xFF33B5E5;
if (uber > 0) {
suit = (team == 1) ? 0xFFFFCC66 : 0xFF6666FF;
suit_d = (team == 1) ? 0xFFFF9922 : 0xFF2222FF;
skin = (team == 1) ? 0xFFFFDD88 : 0xFF8888FF;
pants = suit_d; vest = suit;
}
float sw = sinf(walk_phase) * 0.38f;
float bw = (cls == 5) ? 0.72f : ((cls == 1 || cls == 8 || cls == 9) ? 0.44f : 0.56f);
float bh = (cls == 5) ? 0.80f : 0.72f;
if (third_person) {
if (cls == 1) {
sceGumPushMatrix(); ScePspFVector3 p1 = { -0.14f, 0.68f, 0 }; sceGumTranslate(&p1); sceGumRotateX(sw);
draw_3d_box(0, -0.18f, 0, 0.18f, 0.30f, 0.20f, pants, pants);
draw_3d_box(0, -0.44f, 0, 0.14f, 0.24f, 0.15f, white, 0xFFCCCCCC);
draw_3d_box(0, -0.60f, 0.04f, 0.17f, 0.12f, 0.26f, dark, dark); sceGumPopMatrix();
sceGumPushMatrix(); ScePspFVector3 p2 = { 0.14f, 0.68f, 0 }; sceGumTranslate(&p2); sceGumRotateX(-sw);
draw_3d_box(0, -0.18f, 0, 0.18f, 0.30f, 0.20f, pants, pants);
draw_3d_box(0, -0.44f, 0, 0.14f, 0.24f, 0.15f, white, 0xFFCCCCCC);
draw_3d_box(0, -0.60f, 0.04f, 0.17f, 0.12f, 0.26f, dark, dark); sceGumPopMatrix();
draw_3d_box(0, 1.04f, 0, bw, bh, 0.30f, suit, suit_d);
draw_3d_box(0, 1.24f, 0.16f, 0.08f, 0.12f, 0.02f, 0xFFCCCCCC, 0xFF888888);
draw_3d_box(-0.18f, 1.02f, -0.17f, 0.26f, 0.34f, 0.12f, 0xFF3E3A36, 0xFF282522);
draw_3d_box(0.0f, 1.12f, 0.0f, 0.46f, 0.08f, 0.32f, 0xFF3E3A36, 0xFF282522);
} else {
sceGumPushMatrix(); ScePspFVector3 p1 = { -0.15f, 0.68f, 0 }; sceGumTranslate(&p1); sceGumRotateX(sw);
draw_3d_box(0, -0.32f, 0, (cls == 5) ? 0.23f : 0.19f, 0.56f, 0.21f, pants, pants);
draw_3d_box(0, -0.62f, 0.04f, 0.21f, 0.14f, 0.29f, dark, dark); sceGumPopMatrix();
sceGumPushMatrix(); ScePspFVector3 p2 = { 0.15f, 0.68f, 0 }; sceGumTranslate(&p2); sceGumRotateX(-sw);
draw_3d_box(0, -0.32f, 0, (cls == 5) ? 0.23f : 0.19f, 0.56f, 0.21f, pants, pants);
draw_3d_box(0, -0.62f, 0.04f, 0.21f, 0.14f, 0.29f, dark, dark); sceGumPopMatrix();
draw_3d_box(0, 1.04f, 0, bw, bh, (cls == 5) ? 0.40f : 0.34f, suit, suit_d);
if (cls == 2) {
draw_3d_box(0.0f, 1.12f, 0.0f, bw + 0.03f, 0.08f, 0.36f, vest, dark);
draw_3d_box(-0.15f, 1.18f, 0.18f, 0.10f, 0.16f, 0.07f, 0xFF3E5240, dark);
draw_3d_box( 0.15f, 1.18f, 0.18f, 0.10f, 0.16f, 0.07f, 0xFF3E5240, dark);
draw_3d_box(0.0f, 0.80f, 0.0f, bw + 0.03f, 0.08f, 0.36f, dark, dark);
} else if (cls == 3) {
draw_3d_box(0.0f, 1.08f, -0.23f, 0.24f, 0.54f, 0.18f, 0xFF484C54, dark);
draw_3d_box(0.0f, 1.36f, -0.23f, 0.10f, 0.08f, 0.10f, yel, dark);
draw_3d_box(0.0f, 1.12f, 0.0f, bw + 0.03f, 0.08f, 0.36f, dark, dark);
} else if (cls == 4) {
draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.54f, 0.36f, vest, vest);
draw_3d_box(-0.14f, 1.16f, 0.19f, 0.08f, 0.14f, 0.05f, yel, dark);
draw_3d_box( 0.14f, 1.16f, 0.19f, 0.08f, 0.14f, 0.05f, yel, dark);
draw_3d_box(0.0f, 0.80f, 0.0f, bw + 0.03f, 0.08f, 0.36f, dark, dark);
} else if (cls == 5) {
draw_3d_box(0, 1.06f, 0.02f, bw + 0.04f, 0.58f, 0.42f, vest, vest);
draw_3d_box(0.0f, 1.12f, 0.22f, 0.58f, 0.10f, 0.05f, yel, 0xFF886622);
draw_3d_box(0.0f, 0.78f, 0.0f, bw + 0.04f, 0.09f, 0.42f, dark, dark);
} else if (cls == 6) {
draw_3d_box(0, 1.00f, 0.02f, bw + 0.02f, 0.56f, 0.36f, 0xFF355880, 0xFF254060);
draw_3d_box(0, 0.78f, 0.0f, bw + 0.04f, 0.09f, 0.38f, 0xFF3A4E68, dark);
draw_3d_box(-0.22f, 0.76f, 0.16f, 0.10f, 0.14f, 0.08f, met, dark);
} else if (cls == 7) {
draw_3d_box(0, 0.96f, 0, bw + 0.03f, 0.78f, 0.36f, white, 0xFFCCCCCC);
draw_3d_box(0, 1.22f, 0.18f, 0.08f, 0.22f, 0.03f, suit_d, suit_d);
draw_3d_box(0, 1.10f, -0.24f, 0.32f, 0.48f, 0.18f, met, dark);
} else if (cls == 8) {
draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.54f, 0.36f, 0xFF3C4C5A, 0xFF283440);
draw_3d_box(0.15f, 1.14f, 0.18f, 0.10f, 0.16f, 0.05f, yel, dark);
draw_3d_box(0.0f, 1.08f, -0.20f, 0.24f, 0.42f, 0.12f, 0xFF3E3A36, dark);
} else if (cls == 9) {
draw_3d_box(0, 1.18f, 0.17f, 0.16f, 0.24f, 0.04f, white, suit_d);
draw_3d_box(0, 1.04f, 0.17f, 0.05f, 0.22f, 0.04f, suit_d, suit_d);
}
}
draw_3d_box(0, 1.56f, 0, 0.28f, 0.32f, 0.28f, (cls == 3) ? 0xFF28282C : skin, (cls == 3) ? 0xFF1A1A1E : skin);
if (cls == 1) {
draw_3d_box(0, 1.72f, -0.01f, 0.31f, 0.09f, 0.31f, dark, dark);
draw_3d_box(0, 1.69f, 0.18f, 0.28f, 0.03f, 0.16f, dark, dark);
draw_3d_box(0.16f, 1.57f, 0.02f, 0.05f, 0.14f, 0.14f, 0xFF3399FF, 0xFF2266CC);
draw_3d_box(0.18f, 1.57f, 0.09f, 0.03f, 0.03f, 0.12f, 0xFFEEEEEE, 0xFFAAAAAA);
} else if (cls == 2) {
draw_3d_box(0, 1.68f, 0.01f, 0.36f, 0.18f, 0.36f, 0xFF425548, 0xFF2F3E34);
draw_3d_box(0, 1.60f, 0.19f, 0.34f, 0.04f, 0.09f, 0xFF2F3E34, dark);
} else if (cls == 3) {
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA);
draw_3d_box( 0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA);
draw_3d_box(0.0f, 1.44f, 0.18f, 0.12f, 0.11f, 0.12f, dark, met);
} else if (cls == 4) {
draw_3d_box(0, 1.70f, 0, 0.32f, 0.16f, 0.32f, 0xFF2A2A2E, 0xFF18181C);
draw_3d_box(-0.07f, 1.59f, 0.15f, 0.09f, 0.07f, 0.03f, dark, dark);
} else if (cls == 5) {
draw_3d_box(0, 1.58f, 0, 0.32f, 0.34f, 0.32f, skin, skin);
} else if (cls == 6) {
draw_3d_box(0, 1.72f, 0, 0.35f, 0.14f, 0.36f, 0xFF22BBEE, 0xFF1188CC);
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.07f, 0.03f, dark, met);
draw_3d_box( 0.07f, 1.58f, 0.15f, 0.09f, 0.07f, 0.03f, dark, met);
} else if (cls == 7) {
draw_3d_box(0, 1.72f, 0, 0.30f, 0.10f, 0.30f, 0xFF3A3634, dark);
draw_3d_box(-0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met);
draw_3d_box( 0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met);
} else if (cls == 8) {
draw_3d_box(0, 1.71f, 0.02f, 0.44f, 0.05f, 0.44f, 0xFF445566, 0xFF334455);
draw_3d_box(0, 1.77f, 0.01f, 0.30f, 0.11f, 0.30f, 0xFF445566, 0xFF334455);
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.06f, 0.03f, 0xFF224477, dark);
draw_3d_box( 0.07f, 1.58f, 0.15f, 0.09f, 0.06f, 0.03f, 0xFF224477, dark);
} else if (cls == 9) {
draw_3d_box(0, 1.56f, 0.01f, 0.31f, 0.33f, 0.31f, suit_d, suit_d);
draw_3d_box(-0.06f, 1.59f, 0.16f, 0.08f, 0.05f, 0.02f, skin, skin);
draw_3d_box( 0.06f, 1.59f, 0.16f, 0.08f, 0.05f, 0.02f, skin, skin);
}
sceGumPushMatrix(); ScePspFVector3 a1 = { -(bw * 0.5f + 0.10f), 1.32f, 0 }; sceGumTranslate(&a1); sceGumRotateX(-sw * 0.7f);
draw_3d_box(0, -0.22f, 0, 0.15f, 0.44f, 0.15f, (cls == 1) ? skin : ((cls == 7) ? white : suit), suit_d);
draw_3d_box(0, -0.45f, 0, 0.14f, 0.16f, 0.14f, (cls == 1) ? white : ((cls==3||cls==7||cls==9)?dark:skin), skin); sceGumPopMatrix();
sceGumPushMatrix(); ScePspFVector3 a2 = { (bw * 0.5f + 0.10f), 1.32f, 0.08f }; sceGumTranslate(&a2); sceGumRotateX(-0.9f);
draw_3d_box(0, -0.20f, 0, 0.15f, 0.42f, 0.15f, (cls == 1) ? skin : ((cls == 7) ? white : suit), suit_d);
draw_3d_box(0, -0.42f, 0, 0.14f, 0.16f, 0.14f, (cls == 1) ? white : ((cls==3||cls==6||cls==7||cls==9)?dark:skin), skin); sceGumPopMatrix();
}
sceGumPushMatrix();
if (third_person) { ScePspFVector3 wp = { bw * 0.5f + 0.12f, 1.08f, 0.42f }; sceGumTranslate(&wp); }
draw_weapon_model(cls, team, walk_phase * 2.5f);
sceGumPopMatrix();
}
void draw_viewmodel(int cls, int team, float bob, float recoil, int reload_timer, int pda_open, int cloak, int sniper_zoom, float minigun_angle) {
if (cls == 8 && sniper_zoom) return;
unsigned int glove = (team == 1) ? 0xFF995522 : 0xFF222299;
if (cls == 3 || cls == 6 || cls == 7 || cls == 9) glove = 0xFF25282E;
if (cloak) glove = (glove & 0x00FFFFFF) | 0x55000000;
float rel_prog = (reload_timer > 0) ? sinf(((float)reload_timer / 45.0f) * 3.14159f) : 0.0f;
sceGumMatrixMode(GU_PROJECTION); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumPerspective(60.0f, 480.0f / 272.0f, 0.05f, 10.0f);
sceGumMatrixMode(GU_VIEW); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumPushMatrix(); sceGumLoadIdentity();
ScePspFVector3 pos = {
0.26f - rel_prog * 0.05f,
-0.24f + sinf(bob) * 0.012f - rel_prog * 0.09f,
-0.48f + recoil * 0.08f + rel_prog * 0.06f
};
sceGumTranslate(&pos);
sceGumRotateX(recoil * 0.28f - rel_prog * 0.52f);
sceGumRotateZ(rel_prog * 0.38f);
if (cls == 1) {
unsigned int skin = 0xFF8AA8D8, wrap = 0xFFEEEEEE, wrap_s = 0xFFCCCCCC, sleeve = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
draw_3d_box(0.08f, -0.12f, 0.24f, 0.11f, 0.11f, 0.16f, sleeve, sleeve);
draw_3d_box(0.06f, -0.10f, 0.10f, 0.09f, 0.09f, 0.16f, skin, skin);
draw_3d_box(0.04f, -0.07f, 0.02f, 0.10f, 0.10f, 0.12f, wrap, wrap_s);
draw_3d_box(-0.14f + rel_prog * 0.12f, -0.12f + rel_prog * 0.08f, -0.02f, 0.10f, 0.10f, 0.22f, skin, skin);
draw_3d_box(-0.06f + rel_prog * 0.12f, -0.05f + rel_prog * 0.08f, -0.22f, 0.10f, 0.09f, 0.14f, wrap, wrap_s);
draw_scattergun_model();
} else if (cls == 6 && pda_open) {
draw_3d_box(-0.08f, -0.02f, -0.10f, 0.34f, 0.24f, 0.03f, 0xFFFF9933, 0xFFCC5511);
draw_3d_box(-0.08f, -0.02f, -0.08f, 0.28f, 0.18f, 0.01f, 0xFFFFFFFF, 0xFFCCCCCC);
draw_3d_box(0.08f, -0.12f, 0.04f, 0.12f, 0.12f, 0.18f, glove, glove);
} else {
draw_3d_box(0.0f, -0.08f, 0.12f, 0.12f, 0.12f, 0.26f, glove, glove);
draw_weapon_model(cls, team, minigun_angle);
}
sceGumPopMatrix();
sceGumMatrixMode(GU_VIEW); sceGumPopMatrix();
sceGumMatrixMode(GU_PROJECTION); sceGumPopMatrix();
sceGumMatrixMode(GU_MODEL);
}
int check_collision(float x, float y, float z, float r, float h, int team, float* out_ground) {
float g = -10.0f;
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team != 0 && b->gate_team == team && setup_timer == 0) continue;
float bx0 = b->x - b->sx * 0.5f, bx1 = b->x + b->sx * 0.5f;
float by0 = b->y - b->sy * 0.5f, by1 = b->y + b->sy * 0.5f;
float bz0 = b->z - b->sz * 0.5f, bz1 = b->z + b->sz * 0.5f;
if (x + r > bx0 && x - r < bx1 && z + r > bz0 && z - r < bz1) {
if (by1 <= y + 0.55f && by1 > g) g = by1;
if (y + h > by0 && y + 0.56f < by1) return 1;
}
}
if (lockers) {
for (int i = 0; i < 2; i++) {
Locker* lk = lockers + i;
float lx0 = lk->x - 0.38f, lx1 = lk->x + 0.38f;
float ly0 = lk->y - 1.10f, ly1 = lk->y + 1.10f;
float lz0 = lk->z - 0.72f, lz1 = lk->z + 0.72f;
if (x + r > lx0 && x - r < lx1 && z + r > lz0 && z - r < lz1) {
if (ly1 <= y + 0.55f && ly1 > g) g = ly1;
if (y + h > ly0 && y + 0.56f < ly1) return 1;
}
}
}
if (out_ground) *out_ground = g;
return 0;
}
int seg_hits_box(float x0, float y0, float z0, float x1, float y1, float z1, MapBox* b) {
float minx = b->x - b->sx * 0.5f, maxx = b->x + b->sx * 0.5f;
float miny = b->y - b->sy * 0.5f, maxy = b->y + b->sy * 0.5f;
float minz = b->z - b->sz * 0.5f, maxz = b->z + b->sz * 0.5f;
float tmin = 0.0f, tmax = 1.0f;
float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
if (fabsf(dx) < 1e-6f) { if (x0 < minx || x0 > maxx) return 0; }
else {
float t1 = (minx - x0) / dx, t2 = (maxx - x0) / dx;
if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
if (t1 > tmin) tmin = t1;
if (t2 < tmax) tmax = t2;
if (tmin > tmax) return 0;
}
if (fabsf(dy) < 1e-6f) { if (y0 < miny || y0 > maxy) return 0; }
else {
float t1 = (miny - y0) / dy, t2 = (maxy - y0) / dy;
if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
if (t1 > tmin) tmin = t1;
if (t2 < tmax) tmax = t2;
if (tmin > tmax) return 0;
}
if (fabsf(dz) < 1e-6f) { if (z0 < minz || z0 > maxz) return 0; }
else {
float t1 = (minz - z0) / dz, t2 = (maxz - z0) / dz;
if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
if (t1 > tmin) tmin = t1;
if (t2 < tmax) tmax = t2;
if (tmin > tmax) return 0;
}
return 1;
}
int has_line_of_sight(float x0, float y0, float z0, float x1, float y1, float z1) {
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team != 0 && setup_timer == 0) continue;
if (b->y - b->sy * 0.5f > 3.0f && y0 < 3.0f && y1 < 3.0f) continue;
if (b->y + b->sy * 0.5f <= 0.1f && y0 > 0.2f && y1 > 0.2f) continue;
if (seg_hits_box(x0, y0, z0, x1, y1, z1, b)) return 0;
}
return 1;
}
const char* get_class_name(int c) {
if (c == 1) return "1. SCOUT";
if (c == 2) return "2. SOLDIER";
if (c == 3) return "3. PYRO";
if (c == 4) return "4. DEMOMAN";
if (c == 5) return "5. HEAVY";
if (c == 6) return "6. ENGINEER";
if (c == 7) return "7. MEDIC";
if (c == 8) return "8. SNIPER";
return "9. SPY";
}
const char* get_class_short(int c) {
if (c == 1) return "Scout";
if (c == 2) return "Soldier";
if (c == 3) return "Pyro";
if (c == 4) return "Demoman";
if (c == 5) return "Heavy";
if (c == 6) return "Engineer";
if (c == 7) return "Medic";
if (c == 8) return "Sniper";
return "Spy";
}
const char* get_class_tip(int c) {
if (c == 1) return "Double Jump (Up) + Scattergun!";
if (c == 2) return "Rocket Jump + Splash damage.";
if (c == 3) return "Hold R to burn + Afterburn!";
if (c == 4) return "Timed 2.5s Grenades (Direct=Boom)";
if (c == 5) return "L: Spin Minigun | R: Fire!";
if (c == 6) return "L: Blueprint | R: Build Sentry";
if (c == 7) return "Hold R on ally | L: 9s Uber";
if (c == 8) return "L: Sniper Scope | R: High DMG";
return "L: Cloak | R: 1-Hit Backstab";
}
int get_class_hp(int c) {
if (c == 5) return 300;
if (c == 2) return 200;
if (c == 3 || c == 4) return 175;
if (c == 7) return 150;
return 125;
}
int get_class_clip(int c) {
if (c == 3 || c == 5) return 200;
if (c == 7) return 100;
if (c == 8) return 25;
if (c == 1 || c == 6) return 6;
if (c == 2 || c == 4) return 4;
return 6;
}
int get_class_res(int c) {
if (c == 1 || c == 6) return 32;
if (c == 2) return 20;
if (c == 4) return 16;
if (c == 9) return 24;
return 0;
}
float get_class_spd(int c) {
if (c == 1) return 0.185f;
if (c == 7 || c == 9) return 0.15f;
if (c == 5) return 0.105f;
if (c == 2) return 0.115f;
if (c == 4) return 0.13f;
return 0.14f;
}
void get_fair_weapon_stats(int c, int* dmg, int* cd, float* range) {
if (c == 1) { *dmg = 38; *cd = 24; *range = 32.0f; }
else if (c == 2) { *dmg = 65; *cd = 32; *range = 46.0f; }
else if (c == 3) { *dmg = 12; *cd = 4;  *range = 8.0f; }
else if (c == 4) { *dmg = 72; *cd = 32; *range = 42.0f; }
else if (c == 5) { *dmg = 12; *cd = 5;  *range = 38.0f; }
else if (c == 6) { *dmg = 36; *cd = 24; *range = 32.0f; }
else if (c == 7) { *dmg = 14; *cd = 8;  *range = 30.0f; }
else if (c == 8) { *dmg = 75; *cd = 38; *range = 62.0f; }
else { *dmg = 40; *cd = 26; *range = 30.0f; }
}
int apply_distance_falloff(int cls, int base_dmg, float dist) {
if (cls == 8 || cls == 4 || cls == 9) return base_dmg;
if (dist > 22.0f) {
int d = (base_dmg * 45) / 100;
return (d < 1) ? 1 : d;
} else if (dist > 11.5f) {
int d = (base_dmg * 75) / 100;
return (d < 1) ? 1 : d;
}
return base_dmg;
}
const char* get_bot_name(int b) {
if (b == 0) return "Lemon";
if (b == 1) return "Desnata";
if (b == 2) return "Swamp";
if (b == 3) return "Anomeor_";
if (b == 4) return "Zhishkek";
if (b == 5) return "Trdelko";
if (b == 6) return "ALOPEX";
if (b == 7) return "Mundy";
return "Ludwig";
}
void setup_match_bots(int player_team, int player_class) {
int ally_t = player_team;
int enemy_t = (player_team == 1) ? 2 : 1;
int* ally_cls = (int*)malloc(4 * sizeof(int));
int* enemy_cls = (int*)malloc(5 * sizeof(int));
int ally_med = (player_class == 7) ? -1 : (rand() % 4);
for (int i = 0; i < 4; i++) {
if (i == ally_med) *(ally_cls + i) = 7;
else {
int c = 1 + (rand() % 9);
if (c == 7) c = 1 + (rand() % 6);
*(ally_cls + i) = c;
}
}
int enemy_med = rand() % 5;
for (int i = 0; i < 5; i++) {
if (i == enemy_med) *(enemy_cls + i) = 7;
else {
int c = 1 + (rand() % 9);
if (c == 7) c = 1 + (rand() % 6);
*(enemy_cls + i) = c;
}
}
int ally_guard_used = 0;
int enemy_guard_used = 0;
for (int b = 0; b < MAX_BOTS; b++) {
int is_ally = (b < 4);
int bt = is_ally ? ally_t : enemy_t;
int bc = is_ally ? *(ally_cls + b) : *(enemy_cls + (b - 4));
int br = 0;
if (bc == 6) {
if (is_ally && !ally_guard_used && (rand() % 2) == 0) {
br = 1; ally_guard_used = 1;
} else if (!is_ally && !enemy_guard_used && (rand() % 2) == 0) {
br = 1; enemy_guard_used = 1;
}
}
float sx = (bt == 1) ? spawn_blu_x : spawn_red_x;
float sz = (bt == 1) ? spawn_blu_z : spawn_red_z;
float off = ((b % 5) - 2.0f) * 0.9f;
int mhp = get_class_hp(bc);
int cmax = get_class_clip(bc);
int rmax = get_class_res(bc);
AT(bots, b) = (Bot){
1, bt, bc, mhp, mhp, cmax, cmax, rmax, rmax,
0, 20 + (b * 10), 0, 0, 0, br, 0, 0, 0, 0,
0, 0, 0, 200,
0, 150, 0,
0.0f, 0.0f, 0.0f, 0.0f,
0, 1.0f,
sx, 0.0f, sz + off, (bt == 1) ? spawn_blu_yaw : spawn_red_yaw, 0.0f, 0.0f, sx, sz + off, get_bot_name(b)
};
}
free(ally_cls);
free(enemy_cls);
}
int* g_play_sec_ptr = NULL;
int exit_callback(int arg1, int arg2, void* common) {
if (g_play_sec_ptr) save_playtime_stats(g_play_sec_ptr);
sceKernelExitGame();
return 0;
}
int CallbackThread(SceSize args, void* argp) {
int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
sceKernelRegisterExitCallback(cbid);
sceKernelSleepThreadCB();
return 0;
}
draw_3d_box(0.0f, 0.71f, 0.68f, 0.20f, 0.18f, 0.05f, met, dark);
int main(void) {
    SceUID thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);

    void* dList = memalign(16, 2097152);
    void* fbp0 = (void*)0;
    void* fbp1 = (void*)(BUF_WIDTH * SCR_HEIGHT * 4);
    void* zbp  = (void*)(BUF_WIDTH * SCR_HEIGHT * 8);

    sceGuInit();
    sceGuStart(GU_DIRECT, dList);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, fbp1, BUF_WIDTH);
    sceGuDepthBuffer(zbp, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuFrontFace(GU_CCW);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    int* class_play_sec = (int*)malloc(10 * sizeof(int));
    for (int i = 0; i < 10; i++) AT(class_play_sec, i) = 0;
    load_playtime_stats(class_play_sec);
    g_play_sec_ptr = class_play_sec;

    char* hud_msg = (char*)malloc(64);
    char* buf = (char*)malloc(96);
    *hud_msg = 0;

    SceCtrlData pad;
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    int state = 0, top_sel = 0, menu_drawer = 0, menu_sel = 0, quit_confirm = 0;
    int load_timer = 0, door_sel = 0, char_sel = 2, ui_shake = 0;
    int team = 1, player_class = 2;
    int hp = 200, max_hp = 200, clip = 4, reserve = 20;
    int fire_cd = 0, reload_timer = 0, hit_marker = 0, msg_timer = 0, respawn_timer = 0, burn_timer = 0;
    int blu_caps = 0, red_caps = 0, player_has_intel = 0;
    int p_kills = 0, p_deaths = 0, p_score = 0;
    int match_active = 0, hurt_flash = 0, spec_idx = 0;
    float minigun_spin = 0.0f, minigun_angle = 0.0f, cam_shake = 0.0f;

    int metal = 200, pda_open = 0, sentry_active = 0, sentry_cd = 0, sentry_hp = 150, sentry_flash = 0;
    float sentry_x = 0, sentry_y = 0, sentry_z = 0, sentry_yaw = 0;
    int uber_charge = 0, uber_timer = 0, healing_target = -1;
    int cloak_active = 0, cloak_energy = 200, backstab_ready = 0;
    int sniper_zoom = 0, crouched = 0, jump_count = 0;

    float px = -10.5f, py = 0.0f, pz = -28.0f, vy = 0.0f, yaw = -1.5708f, pitch = 0.0f;
    float walk_bob = 0.0f, recoil = 0.0f, intel_rot = 0.0f;
    int on_ground = 1, paused = 0, pause_sel = 0, frame_tick = 0;
    unsigned int prev_buttons = 0;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~prev_buttons;
        prev_buttons = pad.Buttons;
        frame_tick++;
        if (ui_shake > 0) ui_shake--;

        if (state == 0) {
            if (quit_confirm) {
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) menu_sel = 1 - menu_sel;
                if (pressed & PSP_CTRL_CROSS) {
                    if (menu_sel == 0) {
                        save_playtime_stats(class_play_sec);
                        sceKernelExitGame();
                    } else quit_confirm = 0;
                }
                if (pressed & PSP_CTRL_CIRCLE) quit_confirm = 0;
            } else if (menu_drawer == 0) {
                if (pressed & PSP_CTRL_LEFT)  top_sel = (top_sel + 2) % 3;
                if (pressed & PSP_CTRL_RIGHT) top_sel = (top_sel + 1) % 3;
                if (pressed & PSP_CTRL_CROSS) {
                    if (top_sel == 0) { menu_drawer = 1; menu_sel = 0; }
                    else if (top_sel == 1) { menu_drawer = 3; menu_sel = 0; }
                    else { quit_confirm = 1; menu_sel = 1; }
                }
                if (pressed & PSP_CTRL_CIRCLE) { quit_confirm = 1; menu_sel = 1; }
            } else if (menu_drawer == 1) {
                if (pressed & PSP_CTRL_CIRCLE) menu_drawer = 0;
                if (pressed & PSP_CTRL_CROSS) { menu_drawer = 2; menu_sel = current_map; }
            } else if (menu_drawer == 2) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 5;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 4) % 5;
                if (pressed & PSP_CTRL_CIRCLE) menu_drawer = 1;
                if (pressed & PSP_CTRL_CROSS) {
                    current_map = menu_sel;
                    build_selected_map(current_map);
                    match_active = 0;
                    load_timer = 150;
                    state = 1;
                }
            } else if (menu_drawer == 3) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 2) % 3;
                if (pressed & PSP_CTRL_LEFT) {
                    if (menu_sel == 0) bot_difficulty = (bot_difficulty + 2) % 3;
                    else if (menu_sel == 1) { intermission_sec -= 15; if (intermission_sec < 15) intermission_sec = 60; }
                }
                if (pressed & PSP_CTRL_RIGHT) {
                    if (menu_sel == 0) bot_difficulty = (bot_difficulty + 1) % 3;
                    else if (menu_sel == 1) { intermission_sec += 15; if (intermission_sec > 60) intermission_sec = 15; }
                }
                if ((pressed & PSP_CTRL_CIRCLE) || ((pressed & PSP_CTRL_CROSS) && menu_sel == 2)) menu_drawer = 0;
            }
        } else if (state == 1) {
            if (load_timer > 0) load_timer--;
            if (load_timer == 0 || (pressed & PSP_CTRL_CROSS)) {
                state = 2;
                door_sel = 0;
                ui_shake = 8;
            }
        } else if (state == 2) {
            if (pressed & PSP_CTRL_LEFT)  { door_sel = (door_sel + 2) % 3; ui_shake = 6; }
            if (pressed & PSP_CTRL_RIGHT) { door_sel = (door_sel + 1) % 3; ui_shake = 6; }
            if (pressed & PSP_CTRL_CIRCLE) { state = 0; menu_drawer = 0; }
            if (pressed & PSP_CTRL_CROSS) {
                team = (door_sel == 0) ? ((rand() % 2) + 1) : door_sel;
                char_sel = 1;
                ui_shake = 10;
                state = 3;
            }
        } else if (state == 3) {
            if (pressed & PSP_CTRL_LEFT)  { char_sel--; if (char_sel < 1) char_sel = 9; ui_shake = 6; }
            if (pressed & PSP_CTRL_RIGHT) { char_sel++; if (char_sel > 9) char_sel = 1; ui_shake = 6; }
            if ((pressed & PSP_CTRL_CIRCLE) && !match_active) state = 2;
            if (pressed & PSP_CTRL_CROSS) {
                player_class = char_sel;
                max_hp = get_class_hp(player_class); hp = max_hp;
                clip = get_class_clip(player_class); reserve = get_class_res(player_class);
                metal = 200; pda_open = 0;
                uber_charge = 0; uber_timer = 0; cloak_active = 0; cloak_energy = 200;
                sniper_zoom = 0; crouched = 0; jump_count = 0; burn_timer = 0;
                minigun_spin = 0.0f; minigun_angle = 0.0f; cam_shake = 0.0f;
                hurt_flash = 0; respawn_timer = 0; player_has_intel = 0;
                px = (team == 1) ? spawn_blu_x : spawn_red_x;
                pz = (team == 1) ? spawn_blu_z : spawn_red_z;
                yaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
                py = 0.0f; vy = 0.0f; pitch = 0.0f; paused = 0;
                if (!match_active) {
                    sentry_active = 0; sentry_hp = 150; sentry_flash = 0;
                    blu_caps = 0; red_caps = 0;
                    p_kills = 0; p_deaths = 0; p_score = 0;
                    setup_timer = intermission_sec * 60;
                    setup_match_bots(team, player_class);
                    match_active = 1;
                }
                state = 4;
            }
        } else if (state == 4) {
            if (pressed & PSP_CTRL_START) { paused = !paused; pause_sel = 0; }
            if (paused) {
                if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   pause_sel = (pause_sel + 2) % 3;
                if (pressed & PSP_CTRL_CROSS) {
                    if (pause_sel == 0) paused = 0;
                    else if (pause_sel == 1) { paused = 0; state = 3; }
                    else { save_playtime_stats(class_play_sec); paused = 0; match_active = 0; state = 0; menu_drawer = 0; }
                }
            } else {
                if (frame_tick % 60 == 0) AT(class_play_sec, player_class) += 1;
                intel_rot += 0.04f;
                if (fire_cd > 0) fire_cd--;
                if (hit_marker > 0) hit_marker--;
                if (msg_timer > 0) msg_timer--;
                if (uber_timer > 0) uber_timer--;
                if (hurt_flash > 0) hurt_flash--;
                if (sentry_flash > 0) sentry_flash--;
                if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
                if (cam_shake > 0.0f) { cam_shake -= 0.003f; if (cam_shake < 0.0f) cam_shake = 0.0f; }
                if (setup_timer > 0) {
                    setup_timer--;
                    if (setup_timer == 0) {
                        strcpy(hud_msg, "ROUND STARTED! GATES OPEN!");
                        msg_timer = 90;
                    }
                }
                if (player_class == 7 && respawn_timer == 0 && hp < max_hp && (frame_tick % 20 == 0)) {
                    hp += 3;
                    if (hp > max_hp) hp = max_hp;
                }
                if (burn_timer > 0 && respawn_timer == 0) {
                    burn_timer--;
                    if (burn_timer % 25 == 0 && uber_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
                        hp -= 3;
                        hurt_flash = 4;
                        if (hp <= 0) {
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; player_has_intel = 0; burn_timer = 0;
strcpy(hud_msg, "BURNED TO ASHES!"); msg_timer = 100;
}
}
}
if (player_class == 9) {
if (cloak_active) {
if (frame_tick % 2 == 0) cloak_energy--;
if (cloak_energy <= 0) { cloak_energy = 0; cloak_active = 0; strcpy(hud_msg, "CLOAK DEPLETED!"); msg_timer = 60; }
} else if (cloak_energy < 200 && (frame_tick % 2 == 0)) cloak_energy++;
}
if (respawn_timer > 0) {
if (pressed & PSP_CTRL_RTRIGGER) {
for (int k = 1; k <= 4; k++) {
int idx = (spec_idx + k) % 4;
if (!AT(bots, idx).dead_timer) { spec_idx = idx; break; }
}
}
if (pressed & PSP_CTRL_LTRIGGER) {
for (int k = 1; k <= 4; k++) {
int idx = (spec_idx + 4 - k) % 4;
if (!AT(bots, idx).dead_timer) { spec_idx = idx; break; }
}
}
respawn_timer--;
if (respawn_timer == 0) {
hp = max_hp; clip = get_class_clip(player_class); reserve = get_class_res(player_class);
metal = 200; pda_open = 0; cloak_active = 0; cloak_energy = 200; uber_timer = 0;
sniper_zoom = 0; crouched = 0; jump_count = 0; burn_timer = 0;
minigun_spin = 0.0f; minigun_angle = 0.0f; hurt_flash = 0;
px = (team == 1) ? spawn_blu_x : spawn_red_x;
pz = (team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = 0.0f; vy = 0.0f;
}
} else {
float ax = ((float)pad.Lx - 128.0f) / 128.0f;
float ay = ((float)pad.Ly - 128.0f) / 128.0f;
if (fabsf(ax) < 0.18f) ax = 0.0f;
if (fabsf(ay) < 0.18f) ay = 0.0f;
float look_spd = (player_class == 8 && sniper_zoom) ? 0.025f : 0.060f;
yaw -= ax * look_spd;
pitch -= ay * look_spd * 0.75f;
if (pitch > 1.1f) pitch = 1.1f;
if (pitch < -1.1f) pitch = -1.1f;
if (pressed & PSP_CTRL_DOWN) crouched = !crouched;
float move_f = 0.0f, move_r = 0.0f;
if (pad.Buttons & PSP_CTRL_TRIANGLE) move_f += 1.0f;
if (pad.Buttons & PSP_CTRL_CROSS)    move_f -= 1.0f;
if (pad.Buttons & PSP_CTRL_CIRCLE)   move_r += 1.0f;
if (pad.Buttons & PSP_CTRL_SQUARE)   move_r -= 1.0f;
float fx = -sinf(yaw), fz = -cosf(yaw);
float rx = cosf(yaw),  rz = -sinf(yaw);
float spd = get_class_spd(player_class) * (player_has_intel ? 0.85f : 1.0f) * (crouched ? 0.55f : 1.0f);
if (player_class == 5 && minigun_spin > 0.1f) spd = 0.45f;
float dx = (fx * move_f + rx * move_r) * spd;
float dz = (fz * move_f + rz * move_r) * spd;
float body_h = crouched ? 1.15f : 1.75f;
if (dx != 0.0f || dz != 0.0f) walk_bob += 0.22f;
if (!check_collision(px + dx, py, pz, 0.42f, body_h, team, NULL)) px += dx;
if (!check_collision(px, py, pz + dz, 0.42f, body_h, team, NULL)) pz += dz;
int max_jumps = (player_class == 1) ? 2 : 1;
if ((pressed & PSP_CTRL_UP) && jump_count < max_jumps) {
vy = (jump_count == 1) ? 0.23f : 0.21f;
on_ground = 0;
jump_count++;
}
vy -= 0.011f;
py += vy;
float ground_y = 0.0f;
check_collision(px, py, pz, 0.42f, body_h, team, &ground_y);
if (py <= ground_y) {
if (!on_ground && vy < -0.34f && uber_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
int fall_dmg = (int)((-vy - 0.34f) * 325.0f);
if (fall_dmg > 5) {
hp -= fall_dmg;
hurt_flash = 8;
if (hp <= 0) { hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; player_has_intel = 0; burn_timer = 0; strcpy(hud_msg, "FELL TO A CLUMSY DEATH!"); msg_timer = 110; }
}
}
py = ground_y; vy = 0.0f; on_ground = 1; jump_count = 0;
}
if (py < -2.2f && respawn_timer == 0) { hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; player_has_intel = 0; burn_timer = 0; hurt_flash = 8; strcpy(hud_msg, "FELL OUT OF WORLD!"); msg_timer = 110; }
if (player_class == 5) {
if (pad.Buttons & PSP_CTRL_LTRIGGER) {
minigun_spin += 0.055f;
if (minigun_spin > 1.0f) minigun_spin = 1.0f;
} else {
minigun_spin -= 0.04f;
if (minigun_spin < 0.0f) minigun_spin = 0.0f;
}
minigun_angle += minigun_spin * 0.55f;
} else if (pressed & PSP_CTRL_LTRIGGER) {
if (player_class == 6) {
pda_open = !pda_open;
strcpy(hud_msg, pda_open ? "BLUEPRINT READY (R TO BUILD)" : "SHOTGUN EQUIPPED");
msg_timer = 70;
} else if (player_class == 7) {
if (uber_charge >= 100 && uber_timer == 0) {
uber_charge = 0; uber_timer = 540;
strcpy(hud_msg, "UBERCHARGE ACTIVATED (9 SEC)!"); msg_timer = 110;
}
} else if (player_class == 8) {
sniper_zoom = !sniper_zoom;
} else if (player_class == 9) {
if (!cloak_active && cloak_energy > 20) {
cloak_active = 1; strcpy(hud_msg, "CLOAK ENGAGED"); msg_timer = 60;
} else if (cloak_active) {
cloak_active = 0; strcpy(hud_msg, "UNCLOAKED"); msg_timer = 60;
}
}
}
if ((pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) && reload_timer == 0 && reserve > 0 && clip < get_class_clip(player_class)) reload_timer = 45;
if (reload_timer > 0) {
reload_timer--;
if (reload_timer == 0) {
int need = get_class_clip(player_class) - clip;
int take = (reserve < need) ? reserve : need;
clip += take; reserve -= take;
}
}
healing_target = -1;
backstab_ready = 0;
if (player_class == 9) {
for (int b = 4; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer) {
float edx = AT(bots, b).x - px, edz = AT(bots, b).z - pz;
float edist = dist_2d(edx, edz);
if (edist < 2.3f && has_line_of_sight(px, py + 1.35f, pz, AT(bots, b).x, AT(bots, b).y + 1.1f, AT(bots, b).z)) {
float efx = sinf(AT(bots, b).yaw), efz = cosf(AT(bots, b).yaw);
if ((edx / (edist + 0.001f)) * efx + (edz / (edist + 0.001f)) * efz > 0.30f) backstab_ready = 1;
}
}
}
if (player_class == 7 && (pad.Buttons & PSP_CTRL_RTRIGGER)) {
float best_d = 8.5f;
for (int b = 0; b < 4; b++) if (!AT(bots, b).dead_timer) {
float ad = dist_2d(AT(bots, b).x - px, AT(bots, b).z - pz);
if (ad < best_d && has_line_of_sight(px, py + 1.35f, pz, AT(bots, b).x, AT(bots, b).y + 1.1f, AT(bots, b).z)) {
best_d = ad; healing_target = b;
}
}
if (healing_target >= 0) {
Bot ally = bots + healing_target;
if (ally->hp < ally->max_hp && (frame_tick % 6 == 0)) ally->hp += 2;
if (ally->burn_timer > 0) ally->burn_timer = 0;
if (uber_timer == 0 && uber_charge < 100 && (frame_tick % 5 == 0)) uber_charge++;
}
}
int trigger = (player_class == 3 || player_class == 5) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
if (player_class != 7 && trigger && fire_cd == 0 && reload_timer == 0) {
if (player_class == 5 && minigun_spin < 0.85f) {
/* spinning up */
} else if (player_class == 6 && pda_open) {
float sx = px + fx * 1.8f, sz = pz + fz * 1.8f;
if (is_in_spawn_zone(px, pz, team) || is_in_spawn_zone(sx, sz, team)) {
strcpy(hud_msg, "CANNOT BUILD IN SPAWN!"); msg_timer = 70;
} else if (metal >= 150) {
if (!check_collision(sx, py, sz, 0.45f, 1.0f, team, NULL)) {
metal -= 150; sentry_active = 1; sentry_hp = 150;
sentry_x = sx; sentry_y = py; sentry_z = sz; sentry_yaw = yaw + 3.14159f;
pda_open = 0; fire_cd = 25;
strcpy(hud_msg, "SENTRY GUN BUILT!"); msg_timer = 80;
} else { strcpy(hud_msg, "CANNOT BUILD HERE!"); msg_timer = 60; }
} else { strcpy(hud_msg, "NEED 150 METAL!"); msg_timer = 60; }
} else if (clip > 0 || player_class == 9) {
if (player_class != 9) clip--;
if (cloak_active) { cloak_active = 0; strcpy(hud_msg, "UNCLOAKED ON ATTACK"); msg_timer = 50; }
recoil = 1.0f;
if (player_class == 5) cam_shake = 0.016f;
int dmg, cd; float max_r;
get_fair_weapon_stats(player_class, &dmg, &cd, &max_r);
fire_cd = cd;
float eye_h = crouched ? 0.95f : 1.42f;
if (player_class == 2 || player_class == 4) {
float rspd = (player_class == 2) ? 0.48f : 0.44f;
float spread_x = (player_class == 4) ? (((rand() % 100) - 50) * 0.0016f) : 0.0f;
float spread_z = (player_class == 4) ? (((rand() % 100) - 50) * 0.0016f) : 0.0f;
float vy_init = (player_class == 4) ? (sinf(pitch) * rspd + 0.14f) : (sinf(pitch) * rspd);
spawn_rocket(px + fx * 0.6f, py + eye_h, pz + fz * 0.6f, (fx + spread_x) * rspd, vy_init, (fz + spread_z) * rspd, team, (player_class == 4) ? 1 : 0);
} else {
if (player_class == 3) {
for (int fl = 0; fl < 4; fl++) {
float spx = ((rand() % 18) - 9) * 0.12f;
float spy = ((rand() % 14) - 7) * 0.10f;
unsigned int fcol = (fl == 0) ? 0xFF33EEFF : ((fl == 1) ? 0xEE2288FF : ((fl == 2) ? 0xDD1144FF : 0xCC44BBFF));
spawn_tracer(px + fx * 0.55f + rx * 0.14f, py + eye_h - 0.12f, pz + fz * 0.55f + rz * 0.14f,
px + fx * 8.0f + spx, py + eye_h + sinf(pitch) * 4.5f + spy, pz + fz * 8.0f + spx,
fcol, 6);
}
} else if (player_class != 9) {
unsigned int bcol = (team == 1) ? 0xEEFFDD66 : 0xEE6688FF;
spawn_tracer(px + fx * 0.55f + rx * 0.14f, py + eye_h - 0.10f, pz + fz * 0.55f + rz * 0.14f,
px + fx * max_r, py + eye_h + sinf(pitch) * max_r, pz + fz * max_r, bcol, 3);
}
if (player_class == 9) max_r = 2.3f;
for (int b = 4; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer) {
float bdx = AT(bots, b).x - px, bdz = AT(bots, b).z - pz;
float dist = dist_2d(bdx, bdz);
if (dist < max_r && dist > 0.1f && has_line_of_sight(px, py + eye_h, pz, AT(bots, b).x, AT(bots, b).y + 1.1f, AT(bots, b).z)) {
float dot = (bdx / dist) * fx + (bdz / dist) * fz;
float cone = (player_class == 9) ? 0.68f : ((player_class == 3) ? 0.85f : ((player_class == 8 && sniper_zoom) ? 0.98f : 0.94f));
if (dot > cone) {
int raw_dmg = (player_class == 9) ? (backstab_ready ? 999 : dmg) : ((player_class == 8 && sniper_zoom) ? 150 : dmg);
int hit_dmg = apply_distance_falloff(player_class, raw_dmg, dist);
AT(bots, b).hp -= hit_dmg; hit_marker = 12;
spawn_dmg_popup(AT(bots, b).x, AT(bots, b).y + 1.85f, AT(bots, b).z, hit_dmg);
if (player_class == 3) AT(bots, b).burn_timer = 150;
if (AT(bots, b).hp <= 0) {
AT(bots, b).dead_timer = 600; AT(bots, b).has_intel = 0; AT(bots, b).deaths++; AT(bots, b).burn_timer = 0;
p_kills++; p_score += 2;
if (backstab_ready) { strcpy(hud_msg, "BACKSTAB! INSTANT KILL!"); msg_timer = 80; }
}
if (player_class != 3) break;
}
}
}
}
if (clip == 0 && reserve > 0 && player_class != 9) reload_timer = 45;
}
}
for (int i = 0; i < 6; i++) {
if (AT(ammo_boxes, i).timer > 0) AT(ammo_boxes, i).timer--;
else if (fabsf(px - AT(ammo_boxes, i).x) < 1.2f && fabsf(pz - AT(ammo_boxes, i).z) < 1.2f && fabsf(py - AT(ammo_boxes, i).y) < 1.5f) {
if (reserve < get_class_res(player_class) || clip < get_class_clip(player_class) || (player_class == 6 && metal < 200)) {
clip = get_class_clip(player_class); reserve = get_class_res(player_class);
if (player_class == 6) { metal += 100; if (metal > 200) metal = 200; }
AT(ammo_boxes, i).timer = 300;
}
}
if (AT(health_boxes, i).timer > 0) AT(health_boxes, i).timer--;
else if (fabsf(px - AT(health_boxes, i).x) < 1.2f && fabsf(pz - AT(health_boxes, i).z) < 1.2f && fabsf(py - AT(health_boxes, i).y) < 1.5f && (hp < max_hp || burn_timer > 0)) {
hp += max_hp / 2; if (hp > max_hp) hp = max_hp;
burn_timer = 0;
AT(health_boxes, i).timer = 300;
}
}
for (int i = 0; i < 2; i++) {
if (AT(lockers, i).team == team && fabsf(px - AT(lockers, i).x) < 1.8f && fabsf(pz - AT(lockers, i).z) < 1.8f) {
hp = max_hp; clip = get_class_clip(player_class); reserve = get_class_res(player_class); metal = 200; burn_timer = 0;
if (player_class == 9) cloak_energy = 200;
}
}
float e_ix = (team == 1) ? intel_red_x : intel_blu_x;
float e_iz = (team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (team == 1) ? intel_blu_x : intel_red_x;
float h_iz = (team == 1) ? intel_blu_z : intel_red_z;
int team_has_intel = player_has_intel;
for (int b = 0; b < MAX_BOTS; b++) if (AT(bots, b).team == team && AT(bots, b).has_intel) team_has_intel = 1;
if (!team_has_intel && fabsf(px - e_ix) < 2.7f && fabsf(pz - e_iz) < 2.0f && py < 2.0f) {
player_has_intel = 1; strcpy(hud_msg, "YOU TOOK THE ENEMY INTEL!"); msg_timer = 90;
}
if (player_has_intel && fabsf(px - h_ix) < 2.7f && fabsf(pz - h_iz) < 2.0f && py < 2.0f) {
player_has_intel = 0; p_score += 10;
if (team == 1) blu_caps++; else red_caps++;
strcpy(hud_msg, "INTELLIGENCE CAPTURED!"); msg_timer = 110;
}
}
if (sentry_active) {
if (sentry_cd > 0) sentry_cd--;
for (int b = 4; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer) {
float sdx = AT(bots, b).x - sentry_x, sdz = AT(bots, b).z - sentry_z;
if (dist_2d(sdx, sdz) < 22.0f && fabsf(AT(bots, b).y - sentry_y) < 3.5f &&
has_line_of_sight(sentry_x, sentry_y + 0.85f, sentry_z, AT(bots, b).x, AT(bots, b).y + 1.1f, AT(bots, b).z)) {
sentry_yaw = atan2f(sdx, sdz);
if (sentry_cd == 0) {
sentry_cd = 10; sentry_flash = 3; AT(bots, b).hp -= 14;
spawn_dmg_popup(AT(bots, b).x, AT(bots, b).y + 1.85f, AT(bots, b).z, 14);
spawn_tracer(sentry_x, sentry_y + 0.72f, sentry_z, AT(bots, b).x, AT(bots, b).y + 1.05f, AT(bots, b).z, 0xFF44EEFF, 3);
if (AT(bots, b).hp <= 0) { AT(bots, b).dead_timer = 600; AT(bots, b).has_intel = 0; AT(bots, b).deaths++; AT(bots, b).burn_timer = 0; p_kills++; p_score += 2; }
}
break;
}
}
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bot = bots + b;
if (bot->dead_timer > 0) {
bot->dead_timer--;
if (bot->dead_timer == 0) {
bot->max_hp = get_class_hp(bot->cls);
bot->hp = bot->max_hp;
bot->clip_max = get_class_clip(bot->cls);
bot->clip = bot->clip_max;
bot->res_max = get_class_res(bot->cls);
bot->res = bot->res_max;
bot->reload_timer = 0;
bot->burn_timer = 0;
bot->cloak_timer = 0;
bot->uber_charge = 0;
bot->uber_timer = 0;
bot->metal = 200;
bot->x = (bot->team == 1) ? spawn_blu_x : spawn_red_x;
bot->z = ((bot->team == 1) ? spawn_blu_z : spawn_red_z) + ((b % 5) - 2.0f) * 0.9f;
bot->yaw = (bot->team == 1) ? spawn_blu_yaw : spawn_red_yaw;
bot->y = 0.0f; bot->vy = 0.0f;
}
continue;
}
if (bot->cls == 7 && bot->hp < bot->max_hp && (frame_tick % 20 == 0)) {
bot->hp += 3;
if (bot->hp > bot->max_hp) bot->hp = bot->max_hp;
}
if (bot->uber_timer > 0) bot->uber_timer--;
if (bot->cloak_timer > 0) bot->cloak_timer--;
if (bot->burn_timer > 0) {
bot->burn_timer--;
if (bot->burn_timer % 25 == 0 && bot->uber_timer == 0 && !is_in_spawn_zone(bot->x, bot->z, bot->team)) {
bot->hp -= 3;
if (bot->hp <= 0) { bot->dead_timer = 600; bot->has_intel = 0; bot->deaths++; bot->burn_timer = 0; continue; }
}
}
if (bot->reload_timer > 0) {
bot->reload_timer--;
if (bot->reload_timer == 0) {
int need = bot->clip_max - bot->clip;
int take = (bot->res > 0) ? ((bot->res < need) ? bot->res : need) : need;
bot->clip += take;
if (bot->res > 0) bot->res -= take;
}
}
if (bot->fire_cd > 0) bot->fire_cd--;
if (bot->sentry_active) {
if (bot->sentry_cd > 0) bot->sentry_cd--;
if (bot->team != team && respawn_timer == 0 && uber_timer == 0 && !cloak_active && !is_in_spawn_zone(px, pz, team)) {
float sdx = px - bot->sentry_x, sdz = pz - bot->sentry_z;
if (dist_2d(sdx, sdz) < 18.0f && fabsf(py - bot->sentry_y) < 3.0f &&
has_line_of_sight(bot->sentry_x, bot->sentry_y + 0.85f, bot->sentry_z, px, py + 1.1f, pz)) {
bot->sentry_yaw = atan2f(sdx, sdz);
if (bot->sentry_cd == 0) {
bot->sentry_cd = 16; hp -= 7; hurt_flash = 5;
spawn_tracer(bot->sentry_x, bot->sentry_y + 0.72f, bot->sentry_z, px, py + 1.0f, pz, 0xFF4466FF, 3);
if (hp <= 0) { hp = 0; p_deaths++; bot->kills++; bot->score += 2; respawn_timer = 600; spec_idx = 0; player_has_intel = 0; burn_timer = 0; strcpy(hud_msg, "KILLED BY ENEMY SENTRY!"); msg_timer = 110; }
}
}
}
}
if (bot->cls == 6 && bot->role == 1 && !bot->sentry_active && bot->metal >= 150 && setup_timer > 0) {
float gx = (bot->team == 1) ? (intel_blu_x + 2.2f) : (intel_red_x - 2.2f);
float gz = (bot->team == 1) ? intel_blu_z : intel_red_z;
if (dist_2d(gx - bot->x, gz - bot->z) < 2.2f && !is_in_spawn_zone(bot->x, bot->z, bot->team)) {
bot->metal -= 150;
bot->sentry_active = 1; bot->sentry_hp = 150;
bot->sentry_x = bot->x; bot->sentry_y = bot->y; bot->sentry_z = bot->z;
bot->sentry_yaw = bot->yaw;
}
}
if (setup_timer > 0 && is_in_spawn_zone(bot->x, bot->z, bot->team)) {
bot->yaw = (bot->team == 1) ? spawn_blu_yaw : spawn_red_yaw;
continue;
}
float bfx = sinf(bot->yaw), bfz = cosf(bot->yaw);
int target_idx = -2;
float target_x = 0, target_y = 0, target_z = 0, target_dist = 999.0f;
if (bot->cls == 7) {
float best_ally = 12.0f;
if (bot->team == team && respawn_timer == 0 && hp < max_hp) {
float dp = dist_2d(px - bot->x, pz - bot->z);
if (dp < best_ally && has_line_of_sight(bot->x, bot->y + 1.2f, bot->z, px, py + 1.2f, pz)) {
best_ally = dp; target_idx = -3; target_x = px; target_y = py; target_z = pz; target_dist = dp;
}
}
for (int a = 0; a < MAX_BOTS; a++) if (a != b && AT(bots, a).team == bot->team && !AT(bots, a).dead_timer) {
float da = dist_2d(AT(bots, a).x - bot->x, AT(bots, a).z - bot->z);
if (da < best_ally && has_line_of_sight(bot->x, bot->y + 1.2f, bot->z, AT(bots, a).x, AT(bots, a).y + 1.2f, AT(bots, a).z)) {
if (AT(bots, a).hp < AT(bots, a).max_hp || target_idx == -2) {
best_ally = da; target_idx = a; target_x = AT(bots, a).x; target_y = AT(bots, a).y; target_z = AT(bots, a).z; target_dist = da;
}
}
}
if (target_idx != -2) {
bot->yaw = atan2f(target_x - bot->x, target_z - bot->z);
if (target_dist < 7.5f) {
if (target_idx == -3) {
if (hp < max_hp && (frame_tick % 7 == 0)) hp += 2;
if (burn_timer > 0) burn_timer = 0;
} else {
if (AT(bots, target_idx).hp < AT(bots, target_idx).max_hp && (frame_tick % 7 == 0)) AT(bots, target_idx).hp += 2;
if (AT(bots, target_idx).burn_timer > 0) AT(bots, target_idx).burn_timer = 0;
}
if (bot->uber_timer == 0 && bot->uber_charge < 100 && (frame_tick % 6 == 0)) bot->uber_charge++;
if (bot->uber_charge >= 100 && bot->hp < 70) { bot->uber_charge = 0; bot->uber_timer = 480; }
}
}
}
if (target_idx == -2) {
float sight_r = (bot->cls == 8) ? 55.0f : 32.0f;
float fov_cos = (bot->role == 1) ? -0.35f : 0.25f;
if (bot->team != team && respawn_timer == 0 && !cloak_active && !is_in_spawn_zone(px, pz, team)) {
float dp = dist_2d(px - bot->x, pz - bot->z);
if (dp < sight_r && dp > 0.1f) {
float dotp = ((px - bot->x) / dp) * bfx + ((pz - bot->z) / dp) * bfz;
if ((dotp > fov_cos || dp < 5.5f) && has_line_of_sight(bot->x, bot->y + 1.2f, bot->z, px, py + 1.2f, pz)) {
target_dist = dp; target_idx = -1; target_x = px; target_y = py; target_z = pz;
}
}
}
for (int e = 0; e < MAX_BOTS; e++) if (AT(bots, e).team != bot->team && !AT(bots, e).dead_timer && AT(bots, e).cloak_timer == 0 && !is_in_spawn_zone(AT(bots, e).x, AT(bots, e).z, AT(bots, e).team)) {
float de = dist_2d(AT(bots, e).x - bot->x, AT(bots, e).z - bot->z);
if (de < target_dist && de < sight_r && de > 0.1f) {
float dote = ((AT(bots, e).x - bot->x) / de) * bfx + ((AT(bots, e).z - bot->z) / de) * bfz;
if ((dote > fov_cos || de < 5.5f) && has_line_of_sight(bot->x, bot->y + 1.2f, bot->z, AT(bots, e).x, AT(bots, e).y + 1.2f, AT(bots, e).z)) {
target_dist = de; target_idx = e; target_x = AT(bots, e).x; target_y = AT(bots, e).y; target_z = AT(bots, e).z;
}
}
}
}
if (bot->cls == 9 && target_idx >= -1 && target_dist > 8.0f && bot->cloak_timer == 0 && (rand() % 180) == 0) {
bot->cloak_timer = 180;
}
float gx, gz;
if (bot->role == 1 && !bot->has_intel) {
gx = (bot->team == 1) ? intel_blu_x : intel_red_x;
gz = (bot->team == 1) ? intel_blu_z : intel_red_z;
} else if (target_idx == -3 || (target_idx >= 0 && AT(bots, target_idx).team == bot->team)) {
gx = target_x; gz = target_z;
} else if (bot->has_intel) {
gx = (bot->team == 1) ? intel_blu_x : intel_red_x;
gz = (bot->team == 1) ? intel_blu_z : intel_red_z;
} else {
gx = (bot->team == 1) ? intel_red_x : intel_blu_x;
gz = (bot->team == 1) ? intel_red_z : intel_blu_z;
}
int hold_pos = 0;
if (bot->role == 1 && !bot->has_intel && dist_2d(gx - bot->x, gz - bot->z) < 2.2f) {
hold_pos = 1;
if (target_idx == -2) bot->yaw += 0.035f;
}
if ((target_idx == -3 || (target_idx >= 0 && AT(bots, target_idx).team == bot->team)) && target_dist < 4.5f) hold_pos = 1;
if (hold_pos) {
if (target_idx >= -1) bot->yaw = atan2f(target_x - bot->x, target_z - bot->z);
} else {
float to_gx = gx - bot->x, to_gz = gz - bot->z;
float gdist = dist_2d(to_gx, to_gz);
if (gdist > 0.5f) {
float desired_yaw = atan2f(to_gx, to_gz);
if (bot->dodge_timer != 0) desired_yaw += bot->dodge_dir * 1.15f;
float bspd = get_class_spd(bot->cls) * 0.85f * (bot->has_intel ? 0.85f : 1.0f);
float bdx = sinf(desired_yaw) * bspd, bdz = cosf(desired_yaw) * bspd;
if (!check_collision(bot->x + bdx, bot->y, bot->z, 0.42f, 1.75f, bot->team, NULL)) bot->x += bdx;
else { bot->dodge_timer = 1; bot->dodge_dir = ((b + frame_tick) % 2 == 0) ? 1.0f : -1.0f; }
if (!check_collision(bot->x, bot->y, bot->z + bdz, 0.42f, 1.75f, bot->team, NULL)) bot->z += bdz;
else { bot->dodge_timer = 1; bot->dodge_dir = ((b + frame_tick) % 2 == 0) ? -1.0f : 1.0f; }
if (dist_2d(bot->x - bot->last_x, bot->z - bot->last_z) < 0.015f) {
bot->stuck_timer += 1.0f;
if (bot->stuck_timer > 18.0f) { bot->dodge_timer = 1; bot->dodge_dir = -bot->dodge_dir; bot->stuck_timer = 0.0f; }
} else {
bot->stuck_timer = 0.0f;
if (bot->dodge_timer != 0 && (rand() % 45) == 0) bot->dodge_timer = 0;
}
bot->last_x = bot->x; bot->last_z = bot->z;
bot->walk += 0.20f;
if (target_idx == -2) bot->yaw = desired_yaw;
}
}
bot->vy -= 0.011f; bot->y += bot->vy;
float bg = 0.0f;
check_collision(bot->x, bot->y, bot->z, 0.42f, 1.75f, bot->team, &bg);
if (bot->y <= bg) { bot->y = bg; bot->vy = 0.0f; }
int any_carrying = (team == bot->team) ? player_has_intel : 0;
for (int k = 0; k < MAX_BOTS; k++) if (AT(bots, k).team == bot->team && AT(bots, k).has_intel) any_carrying = 1;
if (!any_carrying && fabsf(bot->x - gx) < 2.2f && fabsf(bot->z - gz) < 2.0f && bot->y < 2.0f && !bot->has_intel && bot->role == 0) {
bot->has_intel = 1; bot->cloak_timer = 0;
strcpy(hud_msg, (bot->team == team) ? "ALLY TOOK ENEMY INTEL!" : "ENEMY TOOK YOUR INTEL!"); msg_timer = 90;
}
if (bot->has_intel && fabsf(bot->x - gx) < 2.2f && fabsf(bot->z - gz) < 2.0f && bot->y < 2.0f) {
bot->has_intel = 0; bot->score += 10;
if (bot->team == 1) blu_caps++; else red_caps++;
strcpy(hud_msg, (bot->team == team) ? "ALLY CAPTURED INTEL!" : "ENEMY CAPTURED INTEL!"); msg_timer = 100;
}
if ((target_idx == -1 || (target_idx >= 0 && AT(bots, target_idx).team != bot->team)) && bot->reload_timer == 0) {
bot->yaw = atan2f(target_x - bot->x, target_z - bot->z);
int bdmg, bcd; float brange;
get_fair_weapon_stats(bot->cls, &bdmg, &bcd, &brange);
if (bot->cls == 9) brange = 2.4f;
int diff_cd_bonus = (bot_difficulty == 0) ? 14 : ((bot_difficulty == 1) ? 4 : -2);
int diff_hit_pct = (bot_difficulty == 0) ? 42 : ((bot_difficulty == 1) ? 72 : 95);
if (bot->cls == 3 || bot->cls == 5) diff_cd_bonus = (bot_difficulty == 0) ? 4 : ((bot_difficulty == 1) ? 1 : 0);
if (target_dist < brange && bot->fire_cd == 0) {
if (bot->clip <= 0 && bot->cls != 9) {
bot->reload_timer = 55;
} else {
if (bot->cls != 9) bot->clip--;
bot->cloak_timer = 0;
bot->fire_cd = bcd + diff_cd_bonus;
if (bot->fire_cd < 3) bot->fire_cd = 3;
if (bot->cls == 2 || bot->cls == 4) {
float rspd = (bot->cls == 2) ? 0.44f : 0.40f;
float dxr = target_x - bot->x, dyr = (target_y + 1.0f) - (bot->y + 1.25f), dzr = target_z - bot->z;
float len = sqrtf(dxr * dxr + dyr * dyr + dzr * dzr) + 0.001f;
float vy_r = (bot->cls == 4) ? ((dyr / len) * rspd + 0.14f) : ((dyr / len) * rspd);
spawn_rocket(bot->x + (dxr / len) * 0.6f, bot->y + 1.25f, bot->z + (dzr / len) * 0.6f,
(dxr / len) * rspd, vy_r, (dzr / len) * rspd, bot->team, (bot->cls == 4) ? 1 : 0);
} else {
if (bot->cls == 3) {
for (int fl = 0; fl < 3; fl++) {
float sp = ((rand() % 14) - 7) * 0.10f;
spawn_tracer(bot->x, bot->y + 1.15f, bot->z, target_x + sp, target_y + 1.05f + sp, target_z + sp, (fl == 0) ? 0xFF33EEFF : 0xEE2277FF, 5);
}
} else if (bot->cls != 9) {
spawn_tracer(bot->x, bot->y + 1.2f, bot->z, target_x, target_y + 1.1f, target_z, (bot->team == 1) ? 0xEEFFCC55 : 0xEE5577FF, 3);
}
if ((rand() % 100) < diff_hit_pct) {
int hit_d = apply_distance_falloff(bot->cls, bdmg, target_dist);
if (target_idx == -1) {
if (uber_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
hp -= hit_d; hurt_flash = 6;
if (bot->cls == 3) burn_timer = 120;
if (hp <= 0) { hp = 0; p_deaths++; bot->kills++; bot->score += 2; respawn_timer = 600; spec_idx = 0; player_has_intel = 0; burn_timer = 0; strcpy(hud_msg, "YOU WERE KILLED!"); msg_timer = 110; }
}
} else {
if (AT(bots, target_idx).uber_timer == 0 && !is_in_spawn_zone(AT(bots, target_idx).x, AT(bots, target_idx).z, AT(bots, target_idx).team)) {
AT(bots, target_idx).hp -= hit_d;
if (bot->cls == 3) AT(bots, target_idx).burn_timer = 120;
if (AT(bots, target_idx).hp <= 0) { AT(bots, target_idx).dead_timer = 600; AT(bots, target_idx).has_intel = 0; AT(bots, target_idx).deaths++; AT(bots, target_idx).burn_timer = 0; bot->kills++; bot->score += 2; }
}
}
}
}
if (bot->clip <= 0 && bot->cls != 9) bot->reload_timer = 55;
}
}
}
}
for (int r = 0; r < MAX_ROCKETS; r++) {
Rocket* rk = rockets + r;
if (!rk->active) continue;
if (rk->kind == 1) {
rk->vy -= 0.011f;
rk->fuse--;
}
rk->x += rk->vx; rk->y += rk->vy; rk->z += rk->vz;
int explode = 0;
if (rk->kind == 1) {
float g_floor = -10.0f;
if (check_collision(rk->x, rk->y, rk->z, 0.16f, 0.25f, rk->team, &g_floor)) {
rk->x -= rk->vx; rk->z -= rk->vz;
rk->vx *= -0.55f; rk->vz *= -0.55f;
}
if (rk->y <= g_floor + 0.16f && rk->vy < 0.0f) {
rk->y = g_floor + 0.16f;
rk->vy = -rk->vy * 0.55f;
rk->vx *= 0.78f; rk->vz *= 0.78f;
}
if (rk->fuse <= 0) explode = 1;
} else {
rk->fuse--;
if (rk->fuse <= 0 || check_collision(rk->x, rk->y, rk->z, 0.18f, 0.18f, rk->team, NULL) || rk->y < 0.0f) explode = 1;
}
if (!explode) {
if (rk->team != team && respawn_timer == 0 && !is_in_spawn_zone(px, pz, team) && dist_2d(px - rk->x, pz - rk->z) < 0.85f && fabsf((py + 1.0f) - rk->y) < 1.15f) explode = 1;
for (int b = 0; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer && AT(bots, b).team != rk->team && !is_in_spawn_zone(AT(bots, b).x, AT(bots, b).z, AT(bots, b).team)) {
if (dist_2d(AT(bots, b).x - rk->x, AT(bots, b).z - rk->z) < 0.85f && fabsf((AT(bots, b).y + 1.0f) - rk->y) < 1.15f) explode = 1;
}
}
if (explode) {
rk->active = 0;
spawn_explosion(rk->x, rk->y + 0.15f, rk->z);
if (respawn_timer == 0 && uber_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
float d = dist_2d(px - rk->x, pz - rk->z);
if (d < 4.5f && fabsf(py - rk->y) < 3.4f) {
int is_self = (rk->team == team && rk->kind == 0);
if (is_self) {
int self_dmg = (int)((1.0f - d / 4.5f) * 24.0f);
if (self_dmg < 4) self_dmg = 4;
hp -= self_dmg;
if (hp < 1) hp = 1;
vy += 0.34f;
on_ground = 0;
jump_count = 1;
} else if (rk->team != team) {
int splash = (int)((1.0f - d / 4.5f) * ((rk->kind == 1) ? 78.0f : 72.0f));
if (splash > 0) { hp -= splash; hurt_flash = 8; }
if (hp <= 0) { hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; player_has_intel = 0; burn_timer = 0; strcpy(hud_msg, (rk->kind == 1) ? "BLOWN UP BY GRENADE!" : "BLOWN UP BY ROCKET!"); msg_timer = 110; }
}
}
}
for (int b = 0; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer && AT(bots, b).team != rk->team && AT(bots, b).uber_timer == 0 && !is_in_spawn_zone(AT(bots, b).x, AT(bots, b).z, AT(bots, b).team)) {
float d = dist_2d(AT(bots, b).x - rk->x, AT(bots, b).z - rk->z);
if (d < 4.5f && fabsf(AT(bots, b).y - rk->y) < 3.4f) {
int splash = (int)((1.0f - d / 4.5f) * ((rk->kind == 1) ? 78.0f : 72.0f));
AT(bots, b).hp -= splash;
if (rk->team == team && splash > 0) {
hit_marker = 12;
spawn_dmg_popup(AT(bots, b).x, AT(bots, b).y + 1.85f, AT(bots, b).z, splash);
}
if (AT(bots, b).hp <= 0) { AT(bots, b).dead_timer = 600; AT(bots, b).has_intel = 0; AT(bots, b).deaths++; AT(bots, b).burn_timer = 0; if (rk->team == team) { p_kills++; p_score += 2; } }
}
}
}
}
}
}
if (tracers) for (int t = 0; t < MAX_TRACERS; t++) if (AT(tracers, t).timer > 0) AT(tracers, t).timer--;
if (explosions) for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) AT(explosions, e).timer--;
if (dmg_popups) for (int p = 0; p < MAX_DMG_POPUPS; p++) if (AT(dmg_popups, p).timer > 0) {
AT(dmg_popups, p).timer--;
AT(dmg_popups, p).y += 0.016f;
}
sceGuStart(GU_DIRECT, dList);
unsigned int sky_col = (state == 4 && current_map == 1) ? 0xFF7B90A8 : ((state == 4 && current_map == 3) ? 0xFF33223A : 0xFF2B2724);
sceGuClearColor(state == 4 ? sky_col : COL_DARK);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
if (state == 3) {
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(50.0f, 480.0f / 272.0f, 0.2f, 20.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
sceGuDisable(GU_TEXTURE_2D);
sceGuEnable(GU_DEPTH_TEST);
ScePspFVector3 mp = { 1.15f, -1.02f, -3.1f };
sceGumTranslate(&mp);
sceGumRotateY((float)frame_tick * 0.03f);
draw_character_model(char_sel, team, 0, (float)frame_tick * 0.12f, 1);
} else if (state == 4) {
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
float fov = (player_class == 8 && sniper_zoom && respawn_timer == 0) ? 28.0f : 65.0f;
sceGumPerspective(fov, 480.0f / 272.0f, 0.25f, 160.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
float cam_x = px, cam_y = py + (crouched ? 0.95f : 1.42f) + sinf(walk_bob) * 0.03f, cam_z = pz;
float cam_yaw = yaw, cam_pitch = pitch;
if (cam_shake > 0.0f) {
cam_x += (((rand() % 100) - 50) * 0.02f) * cam_shake;
cam_y += (((rand() % 100) - 50) * 0.02f) * cam_shake;
}
if (respawn_timer > 0) {
Bot* sb = bots + spec_idx;
cam_x = sb->x - sinf(sb->yaw) * 3.0f;
cam_y = sb->y + 2.1f;
cam_z = sb->z - cosf(sb->yaw) * 3.0f;
cam_yaw = sb->yaw + 3.14159f;
cam_pitch = -0.18f;
}
sceGumRotateX(-cam_pitch);
sceGumRotateY(-cam_yaw);
ScePspFVector3 cam_pos = { -cam_x, -cam_y, -cam_z };
sceGumTranslate(&cam_pos);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
sceGuDisable(GU_TEXTURE_2D);
draw_skybox(current_map, cam_x, cam_y, cam_z, (float)frame_tick * 0.02f);
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team != 0 && setup_timer == 0) continue;
draw_3d_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
for (int i = 0; i < 2; i++) {
Locker* lk = lockers + i;
draw_resupply_locker(lk->x, lk->y, lk->z, lk->team);
}
for (int i = 0; i < 6; i++) {
if (AT(ammo_boxes, i).timer == 0) draw_3d_box(AT(ammo_boxes, i).x, AT(ammo_boxes, i).y, AT(ammo_boxes, i).z, 0.52f, 0.45f, 0.36f, 0xFF338844, 0xFF1E5528);
if (AT(health_boxes, i).timer == 0) {
draw_3d_box(AT(health_boxes, i).x, AT(health_boxes, i).y, AT(health_boxes, i).z, 0.52f, 0.45f, 0.42f, 0xFFF2F2F5, 0xFFCCCCCC);
draw_3d_box(AT(health_boxes, i).x, AT(health_boxes, i).y + 0.24f, AT(health_boxes, i).z, 0.30f, 0.03f, 0.10f, 0xFF2222EE, 0xFF2222EE);
draw_3d_box(AT(health_boxes, i).x, AT(health_boxes, i).y + 0.24f, AT(health_boxes, i).z, 0.10f, 0.03f, 0.30f, 0xFF2222EE, 0xFF2222EE);
}
}
int blu_taken = (team == 2 && player_has_intel);
int red_taken = (team == 1 && player_has_intel);
for (int b = 0; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer && AT(bots, b).has_intel) {
if (AT(bots, b).team == 2) blu_taken = 1; else red_taken = 1;
}
if (!blu_taken) draw_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1, intel_rot);
if (!red_taken) draw_briefcase(intel_red_x, intel_red_y, intel_red_z, 2, intel_rot);
if (sentry_active) draw_sentry(sentry_x, sentry_y, sentry_z, team, sentry_yaw, sentry_flash, 0);
if (player_class == 6 && pda_open && respawn_timer == 0) {
float gx = px - sinf(yaw) * 1.8f, gz = pz - cosf(yaw) * 1.8f;
draw_sentry(gx, py, gz, team, yaw + 3.14159f, 0, 1);
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bot = bots + b;
if (bot->sentry_active) draw_sentry(bot->sentry_x, bot->sentry_y, bot->sentry_z, bot->team, bot->sentry_yaw, 0, 0);
if (bot->dead_timer == 0 && (bot->cloak_timer == 0 || bot->team == team)) {
sceGumPushMatrix();
ScePspFVector3 bp = { bot->x, bot->y, bot->z };
sceGumTranslate(&bp);
sceGumRotateY(bot->yaw);
draw_character_model(bot->cls, bot->team, bot->uber_timer, bot->walk, 1);
sceGumPopMatrix();
if (bot->has_intel) draw_briefcase(bot->x, bot->y + 2.15f, bot->z, (bot->team == 1) ? 2 : 1, intel_rot * 2.0f);
if (bot->burn_timer > 0) draw_3d_box(bot->x, bot->y + 1.2f, bot->z, 0.65f, 1.3f, 0.65f, 0x661177FF, 0x661144CC);
}
}
if (player_class == 7 && healing_target >= 0 && respawn_timer == 0) {
Bot* ally = bots + healing_target;
unsigned int bcol = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
Vertex3D* bv = (Vertex3D*)sceGuGetMemory(2 * sizeof(Vertex3D));
set_v3d(bv, 0, bcol, px, py + 1.15f, pz);
set_v3d(bv, 1, bcol, ally->x, ally->y + 1.15f, ally->z);
sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, bv);
}
draw_tracers();
for (int r = 0; r < MAX_ROCKETS; r++) if (AT(rockets, r).active) {
if (AT(rockets, r).kind == 1) {
unsigned int gcol = (AT(rockets, r).team == 1) ? 0xFFCC7733 : 0xFF3344DD;
draw_3d_box(AT(rockets, r).x, AT(rockets, r).y, AT(rockets, r).z, 0.24f, 0.24f, 0.24f, gcol, COL_DARK);
} else {
draw_3d_box(AT(rockets, r).x, AT(rockets, r).y, AT(rockets, r).z, 0.22f, 0.22f, 0.42f, 0xFF2299FF, 0xFF1155CC);
}
}
for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) {
float sz = (13 - AT(explosions, e).timer) * 0.28f;
draw_3d_box(AT(explosions, e).x, AT(explosions, e).y, AT(explosions, e).z, sz, sz, sz, 0x881188FF, 0x881144DD);
}
if (respawn_timer == 0) {
draw_viewmodel(player_class, team, walk_bob, recoil, reload_timer, pda_open, cloak_active, sniper_zoom, minigun_angle);
}
}
if (state == 0) {
draw_rect(0, 0, 480, 28, COL_PANEL2);
draw_rect(0, 244, 480, 28, COL_PANEL2);
draw_rect(0, 28, 480, 3, COL_ORANGE);
draw_text_gu(14, 10, "TEAM FORTRESS 2  [PSP EDITION]", COL_CREAM, 1);
int total_sec = 0;
for (int c = 1; c <= 9; c++) total_sec += AT(class_play_sec, c);
sprintf(buf, "PLAYTIME: %02d:%02d", total_sec / 60, total_sec % 60);
draw_text_gu(348, 10, buf, COL_ORANGE, 1);
const char* top_tabs[3] = { "PLAY", "OPTIONS", "QUIT" };
for (int t = 0; t < 3; t++) {
draw_tf_button(14 + t * 154, 38, 146, 24, top_tabs[t], (menu_drawer == 0 && top_sel == t), COL_PANEL);
}
if (menu_drawer == 0) {
draw_panel(14, 70, 232, 166, COL_PANEL);
draw_text_gu(22, 78, "LATEST UPDATES:", COL_ORANGE, 1);
draw_text_gu(22, 96, "+ 5 Maps: Turbine, 2Fort, Dustbowl", COL_CREAM, 1);
draw_text_gu(22, 110, "  Doublecross & Sawmill!", COL_CREAM, 1);
draw_text_gu(22, 126, "+ Bot Difficulty & Intermission Timer", COL_CREAM, 1);
draw_text_gu(22, 142, "+ Spawn Protection & Fixed Reloads", COL_CREAM, 1);
draw_text_gu(22, 158, "+ High Rocket Jump & Demo Grenades", COL_CREAM, 1);
draw_text_gu(22, 174, "+ Saved Class Playtime Stats", COL_CREAM, 1);
draw_panel(254, 70, 212, 166, COL_PANEL);
draw_text_gu(262, 78, "MERCENARY PLAYTIME:", COL_GREEN, 1);
for (int c = 1; c <= 9; c++) {
int s = AT(class_play_sec, c);
sprintf(buf, "%-9s %02d:%02d", get_class_short(c), s / 60, s % 60);
draw_text_gu(264, 82 + c * 15, buf, (s > 0) ? COL_CREAM : COL_GRAY, 1);
}
draw_text_gu(14, 253, "LEFT/RIGHT: Tabs   X: Select   O: Quit", COL_GRAY, 1);
} else if (menu_drawer == 1) {
draw_panel(14, 70, 452, 166, COL_PANEL);
draw_text_gu(24, 80, "CHOOSE A GAME MODE", COL_ORANGE, 1);
draw_rect(24, 102, 432, 46, COL_ORANGE);
draw_text_gu(34, 110, "> CAPTURE THE FLAG (5V5 BOTS)", COL_WHITE, 1);
draw_text_gu(34, 126, "  Steal the enemy intelligence briefcase and capture it!", COL_CREAM, 1);
draw_text_gu(14, 253, "X: Choose Map   O: Back", COL_GRAY, 1);
} else if (menu_drawer == 2) {
draw_panel(14, 70, 452, 166, COL_PANEL);
draw_text_gu(24, 78, "SELECT MAP:", COL_ORANGE, 1);
for (int m = 0; m < 5; m++) {
int my = 96 + m * 26;
draw_rect(24, my, 432, 22, (menu_sel == m) ? COL_ORANGE : COL_PANEL2);
sprintf(buf, "%s %s", (menu_sel == m) ? ">" : " ", get_map_name(m));
draw_text_gu(30, my + 7, buf, (menu_sel == m) ? COL_WHITE : COL_CREAM, 1);
}
draw_text_gu(14, 253, "UP/DOWN: Choose Map   X: Start Match   O: Back", COL_GRAY, 1);
} else if (menu_drawer == 3) {
draw_panel(14, 70, 452, 166, COL_PANEL);
draw_text_gu(24, 78, "GAME SETTINGS:", COL_ORANGE, 1);
const char* diff_names[3] = { "EASY (RELAXED)", "MEDIUM (BALANCED)", "HARD (SHARP)" };
draw_rect(24, 100, 432, 26, (menu_sel == 0) ? COL_ORANGE : COL_PANEL2);
sprintf(buf, "%s Bot Difficulty:  < %s >", (menu_sel == 0) ? ">" : " ", diff_names[bot_difficulty]);
draw_text_gu(32, 109, buf, COL_WHITE, 1);
draw_rect(24, 132, 432, 26, (menu_sel == 1) ? COL_ORANGE : COL_PANEL2);
sprintf(buf, "%s Spawn Intermission:  < %d SECONDS >", (menu_sel == 1) ? ">" : " ", intermission_sec);
draw_text_gu(32, 141, buf, COL_WHITE, 1);
draw_rect(24, 164, 432, 26, (menu_sel == 2) ? COL_ORANGE : COL_PANEL2);
sprintf(buf, "%s BACK TO MENU", (menu_sel == 2) ? ">" : " ");
draw_text_gu(32, 173, buf, COL_WHITE, 1);
draw_text_gu(24, 204, "Controls: L/R Arrows=Reload | L=Ability/Zoom | R=Fire", COL_GRAY, 1);
draw_text_gu(14, 253, "UP/DOWN: Select   LEFT/RIGHT: Change Value   O: Back", COL_GRAY, 1);
}
if (quit_confirm) {
draw_panel(110, 86, 260, 100, COL_PANEL2);
draw_text_centered(110, 260, 104, "QUIT TEAM FORTRESS 2?", COL_CREAM, 1);
draw_tf_button(134, 140, 92, 26, "YES", (menu_sel == 0), COL_PANEL);
draw_tf_button(254, 140, 92, 26, "NO",  (menu_sel == 1), COL_PANEL);
}
} else if (state == 1) {
draw_panel(36, 24, 408, 150, COL_PANEL);
sprintf(buf, "NOW LOADING: %s", get_map_name(current_map));
draw_text_gu(52, 42, buf, COL_ORANGE, 1);
draw_text_gu(52, 66, "GAMEMODE: CAPTURE THE FLAG (5V5)", COL_CREAM, 1);
draw_text_gu(52, 88, "TIP: Spawn room protects you from enemy fire!", COL_GRAY, 1);
draw_text_gu(52, 106, "TIP: Press LEFT or RIGHT on D-Pad to reload anytime.", COL_GRAY, 1);
int pct = ((150 - load_timer) * 100) / 150;
draw_panel(36, 198, 408, 22, COL_PANEL2);
draw_rect(38, 200, (404 * pct) / 100, 18, COL_ORANGE);
sprintf(buf, "LOADING WORLD... %d%%", pct);
draw_text_centered(36, 408, 205, buf, COL_WHITE, 1);
} else if (state == 2) {
int sx = (ui_shake > 0) ? ((ui_shake % 2 == 0) ? 3 : -3) : 0;
draw_text_centered(sx, 480, 16, "CHOOSE YOUR TEAM", COL_CREAM, 2);
const char* door_titles[3] = { "RANDOM", "BLU TEAM", "RED TEAM" };
unsigned int door_cols[3] = { COL_PANEL, COL_BLU, COL_RED };
for (int d = 0; d < 3; d++) {
int dx = 28 + d * 146 + sx;
int dy = (door_sel == d) ? 42 : 52;
int dh = (door_sel == d) ? 182 : 168;
draw_rect(dx, dy, 132, dh, door_cols[d]);
draw_box_outline(dx, dy, 132, dh, (door_sel == d) ? COL_WHITE : COL_BORDER);
draw_rect(dx + 14, dy + 16, 104, 62, 0x66101012);
draw_text_centered(dx, 132, dy + 96, door_titles[d], COL_WHITE, 1);
if (door_sel == d) draw_text_centered(dx, 132, dy + 124, "[ SELECTED ]", COL_ORANGE, 1);
}
draw_text_centered(0, 480, 248, "LEFT/RIGHT: Choose Door   X: Enter   O: Menu", COL_GRAY, 1);
} else if (state == 3) {
int sx = (ui_shake > 0) ? ((ui_shake % 2 == 0) ? 3 : -3) : 0;
draw_rect(0, 0, 480, 26, (team == 1) ? COL_BLU : COL_RED);
draw_text_centered(sx, 480, 9, (team == 1) ? "BLU TEAM - SELECT CLASS" : "RED TEAM - SELECT CLASS", COL_WHITE, 1);
for (int i = 1; i <= 9; i++) {
int bx = 12 + (i - 1) * 51 + sx;
int by = (char_sel == i) ? 36 : 44;
int bh = (char_sel == i) ? 74 : 64;
unsigned int card_bg = (char_sel == i) ? ((team == 1) ? COL_BLU : COL_RED) : COL_PANEL;
draw_rect(bx, by, 47, bh, card_bg);
draw_box_outline(bx, by, 47, bh, (char_sel == i) ? COL_WHITE : COL_BORDER);
sprintf(buf, "%d", i);
draw_text_centered(bx, 47, by + 10, buf, COL_WHITE, 1);
char abbr[4] = { get_class_short(i)[0], get_class_short(i)[1], get_class_short(i)[2], 0 };
draw_text_centered(bx, 47, by + 34, abbr, COL_CREAM, 1);
}
draw_panel(14 + sx, 124, 286, 112, COL_PANEL);
draw_text_gu(24 + sx, 136, get_class_name(char_sel), COL_ORANGE, 1);
sprintf(buf, "MAX HEALTH: %d HP | CLIP: %d", get_class_hp(char_sel), get_class_clip(char_sel));
draw_text_gu(24 + sx, 160, buf, COL_CREAM, 1);
sprintf(buf, "%s", get_class_tip(char_sel));
draw_text_gu(24 + sx, 184, buf, COL_GREEN, 1);
draw_text_centered(0, 480, 250, "LEFT/RIGHT: Mercenary   X: Deploy into Battle!", COL_GRAY, 1);
} else if (state == 4) {
if (hurt_flash > 0 && respawn_timer == 0) {
draw_rect(0, 0, 480, 12, 0x881111EE);
draw_rect(0, 260, 480, 12, 0x881111EE);
draw_rect(0, 12, 12, 248, 0x881111EE);
draw_rect(468, 12, 12, 248, 0x881111EE);
}
if (burn_timer > 0 && respawn_timer == 0) {
draw_rect(0, 0, 480, 8, 0x991177FF);
draw_rect(0, 264, 480, 8, 0x991177FF);
}
if (uber_timer > 0 && respawn_timer == 0) {
draw_rect(0, 0, 480, 8, (team == 1) ? 0xAAFF9933 : 0xAA3344FF);
draw_rect(0, 264, 480, 8, (team == 1) ? 0xAAFF9933 : 0xAA3344FF);
}
if (cloak_active && respawn_timer == 0) draw_rect(0, 0, 480, 6, 0xAAFFBB44);
for (int p = 0; p < MAX_DMG_POPUPS; p++) if (AT(dmg_popups, p).timer > 0) {
int sx2, sy2;
float cy_p = py + (crouched ? 0.95f : 1.42f);
if (project_to_screen(AT(dmg_popups, p).x, AT(dmg_popups, p).y, AT(dmg_popups, p).z, px, cy_p, pz, yaw, pitch, &sx2, &sy2)) {
sprintf(buf, "-%d", AT(dmg_popups, p).dmg);
draw_text_gu(sx2 - 12, sy2, buf, 0xFF2222FF, 1);
}
}
if (respawn_timer == 0 && player_class == 8 && sniper_zoom) {
draw_rect(0, 0, 110, 272, 0xEE08080A);
draw_rect(370, 0, 110, 272, 0xEE08080A);
draw_rect(110, 0, 260, 26, 0xEE08080A);
draw_rect(110, 246, 260, 26, 0xEE08080A);
draw_rect(110, 136, 260, 1, 0xAA2222FF);
draw_rect(240, 26, 1, 220, 0xAA2222FF);
draw_rect(238, 134, 5, 5, 0xFF2222FF);
}
draw_panel(150, 4, 180, 22, COL_PANEL2);
sprintf(buf, "BLU %d   |   RED %d", blu_caps, red_caps);
draw_text_centered(150, 180, 11, buf, COL_CREAM, 1);
if (setup_timer > 0) {
draw_panel(156, 30, 168, 20, COL_PANEL2);
sprintf(buf, "SETUP GATES: %d SEC", (setup_timer + 59) / 60);
draw_text_centered(156, 168, 36, buf, COL_ORANGE, 1);
}
if (respawn_timer == 0 && !(player_class == 8 && sniper_zoom)) {
unsigned int xcol = (hit_marker > 0) ? 0xFF2222FF : (backstab_ready ? COL_GREEN : COL_WHITE);
draw_rect(234, 135, 13, 2, xcol);
draw_rect(239, 130, 2, 13, xcol);
}
if (backstab_ready && respawn_timer == 0) draw_text_centered(0, 480, 152, "BACKSTAB READY!", COL_GREEN, 1);
if (msg_timer > 0) {
draw_panel(120, 56, 240, 20, COL_PANEL2);
draw_text_centered(120, 240, 62, hud_msg, COL_ORANGE, 1);
}
if (player_has_intel) {
draw_panel(145, 212, 190, 20, COL_PANEL2);
draw_text_centered(145, 190, 218, "CARRYING ENEMY INTEL!", COL_ORANGE, 1);
}
if (respawn_timer > 0) {
draw_panel(115, 194, 250, 42, COL_PANEL2);
sprintf(buf, "RESPAWN IN %d SEC", (respawn_timer + 59) / 60);
draw_text_centered(115, 250, 202, buf, 0xFF3344FF, 1);
sprintf(buf, "SPECTATING: %s (L/R)", AT(bots, spec_idx).name);
draw_text_centered(115, 250, 218, buf, COL_CREAM, 1);
} else {
draw_panel(8, 224, 136, 40, COL_PANEL2);
draw_text_gu(16, 230, get_class_short(player_class), COL_GRAY, 1);
sprintf(buf, "HP: %d / %d", hp, max_hp);
draw_text_gu(16, 246, buf, (hp < max_hp / 3) ? 0xFF3333FF : COL_GREEN, 1);
draw_panel(324, 224, 148, 40, COL_PANEL2);
if (player_class == 6) {
sprintf(buf, "METAL: %d | %s", metal, pda_open ? "PDA" : "GUN");
draw_text_gu(332, 230, buf, COL_ORANGE, 1);
} else if (player_class == 7) {
sprintf(buf, "UBER: %d%% %s", uber_charge, (uber_charge >= 100) ? "[L]" : "");
draw_text_gu(332, 230, buf, (uber_charge >= 100) ? COL_ORANGE : COL_GRAY, 1);
} else if (player_class == 9) {
sprintf(buf, "CLOAK: %d%% [L]", cloak_energy / 2);
draw_text_gu(332, 230, buf, cloak_active ? 0xFFFFBB44 : COL_GRAY, 1);
} else if (player_class == 5) {
sprintf(buf, "SPIN: %d%% [L]", (int)(minigun_spin * 100.0f));
draw_text_gu(332, 230, buf, COL_ORANGE, 1);
} else if (player_class == 8) {
draw_text_gu(332, 230, sniper_zoom ? "ZOOM: ON [L]" : "ZOOM: OFF [L]", sniper_zoom ? COL_ORANGE : COL_GRAY, 1);
} else {
draw_text_gu(332, 230, reload_timer > 0 ? "RELOADING..." : "AMMO", COL_GRAY, 1);
}
if (player_class == 9) {
draw_text_gu(332, 246, "KNIFE READY", COL_CREAM, 1);
} else if (player_class == 7) {
draw_text_gu(332, 246, "MEDIGUN [R]", COL_CREAM, 1);
} else {
sprintf(buf, "%d / %d", clip, reserve);
draw_text_gu(332, 246, buf, COL_CREAM, 1);
}
}
if ((pad.Buttons & PSP_CTRL_SELECT) && !paused) {
draw_panel(34, 24, 412, 224, COL_BOARD);
sprintf(buf, "SCOREBOARD - %s (5V5)", get_map_name(current_map));
draw_text_centered(34, 412, 32, buf, COL_ORANGE, 1);
draw_text_gu(44, 50, "BLU TEAM", COL_BLU, 1);
draw_text_gu(252, 50, "RED TEAM", COL_RED, 1);
int by = 66, ry = 66;
if (team == 1) {
sprintf(buf, "YOU (%s)  %dK/%dD [%d]", get_class_short(player_class), p_kills, p_deaths, p_score);
draw_text_gu(44, by, buf, COL_GREEN, 1); by += 18;
} else {
sprintf(buf, "YOU (%s)  %dK/%dD [%d]", get_class_short(player_class), p_kills, p_deaths, p_score);
draw_text_gu(252, ry, buf, COL_GREEN, 1); ry += 18;
}
for (int b = 0; b < MAX_BOTS; b++) {
sprintf(buf, "%-8s (%-3s) %dK/%dD", AT(bots, b).name, get_class_short(AT(bots, b).cls), AT(bots, b).kills, AT(bots, b).deaths);
if (AT(bots, b).team == 1) { draw_text_gu(44, by, buf, COL_CREAM, 1); by += 18; }
else { draw_text_gu(252, ry, buf, COL_CREAM, 1); ry += 18; }
}
}
if (paused) {
draw_panel(140, 74, 200, 124, COL_PANEL2);
draw_text_centered(140, 200, 86, "GAME PAUSED", COL_ORANGE, 1);
const char* p_opts[3] = { "RESUME GAME", "CHANGE CLASS", "QUIT TO MENU" };
for (int i = 0; i < 3; i++) {
draw_tf_button(156, 108 + i * 26, 168, 22, p_opts[i], (pause_sel == i), COL_PANEL);
}
}
}
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
fbp0 = sceGuSwapBuffers();
}
free(hud_msg);
free(buf);
free(class_play_sec);
return 0;
}
