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
#define MAX_MAP_BOXES  480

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
    int active, team, cls, hp, max_hp, ammo, max_ammo;
    int dead_timer, fire_cd, reload_timer, has_intel, wp, role, kills, deaths, score, burn_timer;
    int cloak_timer, uber_charge, uber_timer, metal, zoomed;
    int sentry_active, sentry_hp, sentry_cd;
    float sentry_x, sentry_y, sentry_z, sentry_yaw;
    int disp_active, disp_hp;
    float disp_x, disp_y, disp_z;
    int dodge_timer;
    float dodge_dir;
    float x, y, z, vy, yaw, walk, stuck_timer, last_x, last_z;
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

float intel_blu_home_x = 8.0f, intel_blu_home_y = 1.18f, intel_blu_home_z = -38.0f;
float intel_red_home_x = -8.0f, intel_red_home_y = 1.18f, intel_red_home_z = 38.0f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;
int intel_blu_drop_timer = 0;
int intel_red_drop_timer = 0;

void load_playtime_stats(int* arr) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_stats.dat", PSP_O_RDONLY, 0777);
    if (fd >= 0) {
        int* tmp = (int*)malloc(12 * sizeof(int));
        int bytes = sceIoRead(fd, tmp, 12 * sizeof(int));
        sceIoClose(fd);
        for (int i = 0; i < 10; i++) AT(arr, i) = AT(tmp, i);
        if (bytes >= (int)(12 * sizeof(int))) {
            if (AT(tmp, 10) >= 0 && AT(tmp, 10) <= 2) bot_difficulty = AT(tmp, 10);
            if (AT(tmp, 11) >= 15 && AT(tmp, 11) <= 60) intermission_sec = AT(tmp, 11);
        }
        free(tmp);
    }
}

void save_playtime_stats(int* arr) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_stats.dat", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0) {
        int* tmp = (int*)malloc(12 * sizeof(int));
        for (int i = 0; i < 10; i++) AT(tmp, i) = AT(arr, i);
        AT(tmp, 10) = bot_difficulty;
        AT(tmp, 11) = intermission_sec;
        sceIoWrite(fd, tmp, 12 * sizeof(int));
        sceIoClose(fd);
        free(tmp);
    }
}

void add_raw_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= MAX_MAP_BOXES || !map_boxes) return;
    MapBox* b = map_boxes + map_count++;
    b->x = x; b->y = y; b->z = z; b->sx = sx; b->sy = sy; b->sz = sz; b->ct = ct; b->cs = cs; b->gate_team = gate_team;
}

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    int nx = (sx > 8.5f) ? (int)(sx / 7.5f) + 1 : 1;
    int ny = (sy > 4.2f) ? (int)(sy / 3.8f) + 1 : 1;
    int nz = (sz > 8.5f) ? (int)(sz / 7.5f) + 1 : 1;
    float step_x = sx / (float)nx;
    float step_y = sy / (float)ny;
    float step_z = sz / (float)nz;
    float start_x = x - sx * 0.5f + step_x * 0.5f;
    float start_y = y - sy * 0.5f + step_y * 0.5f;
    float start_z = z - sz * 0.5f + step_z * 0.5f;
    for (int ix = 0; ix < nx; ix++) {
        for (int iy = 0; iy < ny; iy++) {
            for (int iz = 0; iz < nz; iz++) {
                add_raw_box(start_x + ix * step_x, start_y + iy * step_y, start_z + iz * step_z, step_x, step_y, step_z, ct, cs, gate_team);
            }
        }
    }
}

void set_pickup_pair(int i, float ax, float ay, float az, float hx, float hy, float hz) {
    AT(ammo_boxes, i) = (PickupBox){ ax, ay, az, 0 };
    AT(health_boxes, i) = (PickupBox){ hx, hy, hz, 0 };
}

void set_locker(int i, float x, float y, float z, int team) {
    AT(lockers, i) = (Locker){ x, y, z, team, 0 };
}

void reset_intel_home(int intel_team) {
    if (intel_team == 1) {
        intel_blu_x = intel_blu_home_x;
        intel_blu_y = intel_blu_home_y;
        intel_blu_z = intel_blu_home_z;
        intel_blu_drop_timer = 0;
    } else {
        intel_red_x = intel_red_home_x;
        intel_red_y = intel_red_home_y;
        intel_red_z = intel_red_home_z;
        intel_red_drop_timer = 0;
    }
}

void drop_intel_at(int intel_team, float x, float y, float z) {
    float dy = (y < 0.35f) ? 0.35f : (y + 0.35f);
    if (intel_team == 1) {
        intel_blu_x = x; intel_blu_y = dy; intel_blu_z = z;
        intel_blu_drop_timer = 600;
    } else {
        intel_red_x = x; intel_red_y = dy; intel_red_z = z;
        intel_red_drop_timer = 600;
    }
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
        if (t == 1) return (x < -5.1f && z < -20.5f && z > -34.5f);
        return (x > 5.1f && z > 20.5f && z < 34.5f);
    } else {
        if (t == 1) return (x < -5.6f && z < -20.0f && z > -34.0f);
        return (x > 5.6f && z > 20.0f && z < 34.0f);
    }
}

const char* get_map_name(int m) {
    if (m == 0) return "CTF_TURBINE";
    if (m == 1) return "CTF_2FORT";
    if (m == 2) return "CTF_2FORT_INVASION";
    if (m == 3) return "CTF_DOUBLECROSS";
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
    intel_blu_home_x = 8.0f;   intel_blu_home_y = 1.18f;  intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.0f;  intel_red_home_y = 1.18f;  intel_red_home_z = 38.0f;
    reset_intel_home(1);
    reset_intel_home(2);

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
    add_box(0.0f, 2.8f, 0.0f, 18.0f, 0.35f, 2.6f, met, turb_s, 0);
    for (int s = 0; s < 7; s++) {
        add_box(-11.5f, 0.2f + s * 0.4f, 9.5f + s * 0.7f, 4.5f, 0.4f, 0.8f, met, w_neu, 0);
        add_box(11.5f, 0.2f + s * 0.4f, -9.5f - s * 0.7f, 4.5f, 0.4f, 0.8f, met, w_neu, 0);
    }
add_box(-9.0f, 1.1f, 6.0f, 2.6f, 2.2f, 4.5f, COL_RED, 0xFF282888, 0);
add_box(9.0f, 1.1f, -6.0f, 2.6f, 2.2f, 4.5f, COL_BLU, 0xFF884828, 0);
add_box(0.0f, 0.9f, -10.5f, 3.2f, 1.8f, 1.4f, turb_t, turb_s, 0);
add_box(0.0f, 0.9f, 10.5f, 3.2f, 1.8f, 1.4f, turb_t, turb_s, 0);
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
set_pickup_pair(2, 0.0f, 3.25f, 0.0f, 1.4f, 3.25f, 0.0f);
set_pickup_pair(3, 0.0f, 0.35f, 22.0f, -1.4f, 0.35f, 22.0f);
set_pickup_pair(4, 5.5f, 0.35f, -38.0f, 5.5f, 0.35f, -36.6f);
set_pickup_pair(5, -5.5f, 0.35f, 38.0f, -5.5f, 0.35f, 36.6f);
}
void build_2fort_map(void) {
map_count = 0;
unsigned int dirt = 0xFF425468, water = 0xFF987A40, wood_t = 0xFF4B6D92, wood_s = 0xFF334B66;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, conc = 0xFF767A7E, met = 0xFF606870;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -25.5f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 25.5f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -25.5f;
gate_red_x = 5.5f;    gate_red_z = 25.5f;
intel_blu_home_x = 8.0f;   intel_blu_home_y = 1.18f;  intel_blu_home_z = -38.0f;
intel_red_home_x = -8.0f;  intel_red_home_y = 1.18f;  intel_red_home_z = 38.0f;
reset_intel_home(1);
reset_intel_home(2);
add_box(0, -1.5f, 0, 32, 1, 20, water, water, 0);
add_box(-16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
add_box(16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
for (int s = 0; s < 4; s++) {
add_box(-11.0f, -0.85f + s * 0.25f, -7.0f - s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
add_box(11.0f, -0.85f + s * 0.25f, 7.0f + s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
}
add_box(0, -0.2f, 0, 6.8f, 0.4f, 20.0f, wood_t, wood_s, 0);
add_box(0, 3.2f, 0, 7.4f, 0.4f, 20.0f, wood_t, wood_s, 0);
add_box(-3.2f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(-3.2f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(3.2f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(3.2f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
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
void build_2fort_invasion_map(void) {
build_2fort_map();
unsigned int alien = 0xFF55EE44;
add_box(-10.5f, -0.4f, 0.0f, 1.6f, 1.8f, 1.6f, alien, 0xFF228822, 0);
add_box(10.5f, -0.4f, 0.0f, 1.6f, 1.8f, 1.6f, alien, 0xFF228822, 0);
}
void build_doublecross_map(void) {
map_count = 0;
unsigned int asph = 0xFF464950, conc = 0xFF72767C, met = 0xFF5A6068, yel = 0xFF33B5E5;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_home_x = 9.0f;   intel_blu_home_y = 1.18f;  intel_blu_home_z = -38.0f;
intel_red_home_x = -9.0f;  intel_red_home_y = 1.18f;  intel_red_home_z = 38.0f;
reset_intel_home(1);
reset_intel_home(2);
add_box(0, 2.8f, 0, 8.6f, 0.5f, 24.0f, asph, met, 0);
add_box(0, 3.06f, 0, 0.35f, 0.04f, 22.0f, yel, yel, 0);
add_box(-4.1f, 3.5f, 0, 0.4f, 0.9f, 24.0f, met, met, 0);
add_box(4.1f, 3.5f, 0, 0.4f, 0.9f, 24.0f, met, met, 0);
add_box(-3.6f, 5.2f, -6.0f, 0.4f, 4.4f, 0.4f, met, met, 0);
add_box(3.6f, 5.2f, -6.0f, 0.4f, 4.4f, 0.4f, met, met, 0);
add_box(-3.6f, 5.2f, 6.0f, 0.4f, 4.4f, 0.4f, met, met, 0);
add_box(3.6f, 5.2f, 6.0f, 0.4f, 4.4f, 0.4f, met, met, 0);
add_box(0, 7.4f, -6.0f, 7.6f, 0.4f, 0.6f, met, met, 0);
add_box(0, 7.4f, 6.0f, 7.6f, 0.4f, 0.6f, met, met, 0);
add_box(0, -0.5f, 0, 4.8f, 0.4f, 24.0f, met, conc, 0);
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
void build_sawmill_map(void) {
map_count = 0;
unsigned int grass = 0xFF3A5236, wood = 0xFF425870, wood_d = 0xFF2B3B4D, met = 0xFF5A626A;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_home_x = 8.5f;   intel_blu_home_y = 1.18f;  intel_blu_home_z = -38.0f;
intel_red_home_x = -8.5f;  intel_red_home_y = 1.18f;  intel_red_home_z = 38.0f;
reset_intel_home(1);
reset_intel_home(2);
add_box(0, -0.5f, 0, 32, 1, 88, grass, wood_d, 0);
add_box(-16.5f, 5.0f, 0, 1, 12, 88, wood_d, wood_d, 0);
add_box(16.5f, 5.0f, 0, 1, 12, 88, wood_d, wood_d, 0);
add_box(0, 5.0f, -44.5f, 32, 12, 1, blu_w, blu_w, 0);
add_box(0, 5.0f, 44.5f, 32, 12, 1, red_w, red_w, 0);
add_box(0, 0.2f, 0, 14.0f, 0.4f, 14.0f, wood, wood_d, 0);
add_box(-6.6f, 2.8f, -6.6f, 0.6f, 5.2f, 0.6f, wood_d, wood_d, 0);
add_box( 6.6f, 2.8f, -6.6f, 0.6f, 5.2f, 0.6f, wood_d, wood_d, 0);
add_box(-6.6f, 2.8f,  6.6f, 0.6f, 5.2f, 0.6f, wood_d, wood_d, 0);
add_box( 6.6f, 2.8f,  6.6f, 0.6f, 5.2f, 0.6f, wood_d, wood_d, 0);
add_box(0, 5.5f, 0, 15.0f, 0.5f, 15.0f, met, wood_d, 0);
add_box(-3.2f, 0.35f, 0.0f, 0.5f, 0.2f, 6.0f, 0xFF222222, 0xFF111111, 0);
add_box( 3.2f, 0.35f, 0.0f, 0.5f, 0.2f, 6.0f, 0xFF222222, 0xFF111111, 0);
add_box(-11.0f, 0.8f, -4.5f, 2.8f, 1.6f, 1.6f, wood, wood_d, 0);
add_box( 11.0f, 0.8f,  4.5f, 2.8f, 1.6f, 1.6f, wood, wood_d, 0);
add_box(-11.0f, 4.0f, -22.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -33.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -28.0f, 12, 0.6f, 12, wood, wood_d, 0);
add_box(-5.5f, 4.0f, -24.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -28.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -31.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -28.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -32.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.5f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, wood_d, 0);
add_box(8.5f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(11.0f, 4.0f, 22.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 33.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 28.0f, 12, 0.6f, 12, wood, wood_d, 0);
add_box(5.5f, 4.0f, 24.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 28.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 31.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 28.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 32.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.5f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, wood_d, 0);
add_box(-8.5f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -28.0f, 1);
set_locker(1, 15.4f, 1.1f, 28.0f, 2);
set_pickup_pair(0, 0.0f, 0.75f, 0.0f, 0.0f, 0.75f, 1.4f);
set_pickup_pair(1, -11.5f, 0.35f, 0.0f, 11.5f, 0.35f, 0.0f);
set_pickup_pair(2, -10.5f, 0.35f, -15.0f, -9.0f, 0.35f, -15.0f);
set_pickup_pair(3, 10.5f, 0.35f, 15.0f, 9.0f, 0.35f, 15.0f);
set_pickup_pair(4, 5.0f, 0.35f, -38.0f, 5.0f, 0.35f, -36.5f);
set_pickup_pair(5, -5.0f, 0.35f, 38.0f, -5.0f, 0.35f, 36.5f);
}
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(MAX_MAP_BOXES * sizeof(MapBox));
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
else if (m == 2) build_2fort_invasion_map();
else if (m == 3) build_doublecross_map();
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
    sceGuDisable(GU_CLIP_PLANES);
    sceGumPushMatrix();
    ScePspFVector3 sp = { cam_x, cam_y, cam_z };
    sceGumTranslate(&sp);

    float D = 32.0f;
    Vertex3D* v = (Vertex3D*)sceGuGetMemory(30 * sizeof(Vertex3D));
    unsigned int top_c, hor_c, gnd_c;

    if (map_id == 1) {
        top_c = 0xFFE59B52;
        hor_c = 0xFF8EC5F5;
        gnd_c = 0xFF526A84;
    } else if (map_id == 2) {
        top_c = 0xFF3A1838;
        hor_c = 0xFF5A8844;
gnd_c = 0xFF283828;
} else if (map_id == 3) {
top_c = 0xFF1A100C;
hor_c = 0xFF422A1E;
gnd_c = 0xFF141110;
} else {
top_c = 0xFF282422;
hor_c = 0xFF484442;
gnd_c = 0xFF202620;
}
set_v3d(v, 0, top_c, -D, D, -D); set_v3d(v, 1, top_c,  D, D, -D); set_v3d(v, 2, top_c,  D, D,  D);
set_v3d(v, 3, top_c, -D, D, -D); set_v3d(v, 4, top_c,  D, D,  D); set_v3d(v, 5, top_c, -D, D,  D);
set_v3d(v, 6, hor_c, -D, -8, -D); set_v3d(v, 7, hor_c,  D, -8, -D); set_v3d(v, 8, top_c,  D,  D, -D);
set_v3d(v, 9, hor_c, -D, -8, -D); set_v3d(v,10, top_c,  D,  D, -D); set_v3d(v,11, top_c, -D,  D, -D);
set_v3d(v,12, hor_c,  D, -8,  D); set_v3d(v,13, hor_c, -D, -8,  D); set_v3d(v,14, top_c, -D,  D,  D);
set_v3d(v,15, hor_c,  D, -8,  D); set_v3d(v,16, top_c, -D,  D,  D); set_v3d(v,17, top_c,  D,  D,  D);
set_v3d(v,18, hor_c, -D, -8,  D); set_v3d(v,19, hor_c, -D, -8, -D); set_v3d(v,20, top_c, -D,  D, -D);
set_v3d(v,21, hor_c, -D, -8,  D); set_v3d(v,22, top_c, -D,  D, -D); set_v3d(v,23, top_c, -D,  D,  D);
set_v3d(v,24, hor_c,  D, -8, -D); set_v3d(v,25, hor_c,  D, -8,  D); set_v3d(v,26, top_c,  D,  D,  D);
set_v3d(v,27, hor_c,  D, -8, -D); set_v3d(v,28, top_c,  D,  D,  D); set_v3d(v,29, top_c,  D,  D, -D);
sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 30, 0, v);
draw_3d_box(0, -18.0f, 0, D * 2.0f, 20.0f, D * 2.0f, gnd_c, gnd_c);
if (map_id == 1) {
draw_3d_box(13.0f, 16.0f, -28.0f, 4.0f, 4.0f, 1.0f, 0xFFFFEEAA, 0xFFFFDD88);
float drift = sinf(anim * 0.08f) * 3.0f;
draw_3d_box(-12.0f + drift, 14.0f, -27.0f, 9.0f, 1.6f, 1.5f, 0xEEFFFFFF, 0xDDEEF4FF);
draw_3d_box(  6.0f - drift, 17.0f, -27.0f, 11.0f, 1.8f, 1.5f, 0xEEFFFFFF, 0xDDEEF4FF);
} else if (map_id == 2) {
float ufo_x = sinf(anim * 0.25f) * 8.0f;
draw_3d_box(ufo_x, 16.0f, -26.0f, 10.0f, 1.4f, 10.0f, 0xFF7A8899, 0xFF4A5566);
draw_3d_box(ufo_x, 17.2f, -26.0f, 4.6f, 1.8f, 4.6f, 0xFF66FF55, 0xFF33AA33);
draw_3d_box(ufo_x, 7.0f, -26.0f, 2.2f, 16.0f, 2.2f, 0x4455FF44, 0x4433CC33);
draw_3d_box(-16.0f, 20.0f, -28.0f, 0.8f, 0.8f, 0.8f, 0xFF88FF88, 0xFF88FF88);
draw_3d_box( 18.0f, 18.0f, -28.0f, 0.8f, 0.8f, 0.8f, 0xFFFFFFFF, 0xFFFFFFFF);
} else if (map_id == 3) {
draw_3d_box(-12.0f, 16.0f, -28.0f, 3.4f, 3.4f, 1.0f, 0xFFFFF4DC, 0xFFEEDDBB);
draw_3d_box(-18.0f, 19.0f, -28.0f, 0.6f, 0.6f, 0.6f, 0xFFFFFFFF, 0xFFFFFFFF);
draw_3d_box( -4.0f, 21.0f, -28.0f, 0.7f, 0.7f, 0.7f, 0xFFFFEECC, 0xFFFFEECC);
draw_3d_box( 10.0f, 18.0f, -28.0f, 0.6f, 0.6f, 0.6f, 0xFFFFFFFF, 0xFFFFFFFF);
draw_3d_box(-28.0f, -1.5f, -8.0f, 3.0f, 10.0f, 20.0f, 0xFF281C18, 0xFF1E1512);
draw_3d_box( 28.0f, -1.0f,  8.0f, 3.0f, 11.0f, 20.0f, 0xFF281C18, 0xFF1E1512);
} else {
float drift = sinf(anim * 0.06f) * 3.5f;
draw_3d_box(-14.0f + drift, 15.0f, -26.0f, 13.0f, 2.2f, 8.0f, 0xEE5E5A58, 0xEE3C3A38);
draw_3d_box( 10.0f - drift, 16.5f, -24.0f, 15.0f, 2.5f, 9.0f, 0xEE555250, 0xEE343230);
draw_3d_box( -4.0f - drift, 14.0f,  24.0f, 14.0f, 2.2f, 8.0f, 0xEE5E5A58, 0xEE3C3A38);
draw_3d_box( 12.0f + drift, 15.5f,  22.0f, 12.0f, 2.0f, 8.0f, 0xEE504C4A, 0xEE32302E);
}
sceGumPopMatrix();
sceGuEnable(GU_CLIP_PLANES);
sceGuEnable(GU_DEPTH_TEST);
}
void draw_rain(float cam_x, float cam_y, float cam_z, int tick) {
Vertex3D* v = (Vertex3D*)sceGuGetMemory(80 * sizeof(Vertex3D));
for (int i = 0; i < 40; i++) {
float rx = cam_x - 10.0f + ((i * 37) % 200) * 0.1f;
float rz = cam_z - 10.0f + ((i * 53) % 200) * 0.1f;
float ry = cam_y + 4.5f - (float)((tick * 7 + i * 19) % 70) * 0.1f;
set_v3d(v, i * 2,     0x77CCBBAA, rx, ry, rz);
set_v3d(v, i * 2 + 1, 0x44AA9988, rx - 0.05f, ry - 0.45f, rz);
}
sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 80, 0, v);
}
void draw_sawblade(float x, float y, float z, float rot) {
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos);
sceGumRotateX(rot);
draw_3d_box(0, 0, 0, 0.08f, 1.55f, 1.55f, 0xFF9AA2AA, 0xFF666E76);
sceGumRotateX(0.7854f);
draw_3d_box(0, 0, 0, 0.08f, 1.55f, 1.55f, 0xFF889098, 0xFF555D65);
draw_3d_box(0, 0, 0, 0.14f, 0.42f, 0.42f, 0xFF2828CC, 0xFF222299);
sceGumPopMatrix();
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
draw_3d_box(0.0f, 0.71f, 0.68f, 0.20f, 0.18f, 0.05f, met, dark);
draw_3d_box(0.16f, 0.95f, 0.12f, 0.12f, 0.12f, 0.18f, dark, dark);
draw_3d_box(0.16f, 0.95f, 0.22f, 0.08f, 0.08f, 0.03f, (team == 1) ? 0xFFFFAA22 : 0xFF2222FF, dark);
if (fire_flash > 0 && !ghost) draw_3d_box(0.0f, 0.71f, 0.80f, 0.26f, 0.26f, 0.22f, 0xFF44EEFF, 0xFF1188FF);
sceGumPopMatrix();
}
void draw_dispenser(float x, float y, float z, int team, float yaw, int ghost) {
unsigned int c1 = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
unsigned int c2 = (team == 1) ? 0xFFAA5511 : 0xFF1122AA;
unsigned int met = 0xFF606870, dark = 0xFF22252A, scr = 0xFF66FFAA;
if (ghost) { c1 = 0x66FFCC44; c2 = 0x66CC9922; met = 0x55AAAAAA; dark = 0x55777777; scr = 0x5566FFAA; }
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos);
sceGumRotateY(yaw);
draw_3d_box(0.0f, 0.06f, 0.0f, 0.62f, 0.12f, 0.46f, dark, dark);
draw_3d_box(0.0f, 0.62f, 0.0f, 0.56f, 1.00f, 0.40f, c1, c2);
draw_3d_box(0.0f, 1.15f, 0.0f, 0.60f, 0.08f, 0.44f, met, dark);
draw_3d_box(0.0f, 0.82f, 0.21f, 0.36f, 0.26f, 0.03f, scr, dark);
draw_3d_box(0.0f, 0.44f, 0.21f, 0.22f, 0.22f, 0.03f, 0xFFEEEEEE, dark);
draw_3d_box(0.0f, 0.44f, 0.22f, 0.14f, 0.05f, 0.02f, 0xFF2222DD, 0xFF2222DD);
draw_3d_box(0.0f, 0.44f, 0.22f, 0.05f, 0.14f, 0.02f, 0xFF2222DD, 0xFF2222DD);
draw_3d_box(-0.31f, 0.65f, 0.0f, 0.06f, 0.64f, 0.24f, met, dark);
draw_3d_box( 0.31f, 0.65f, 0.0f, 0.06f, 0.64f, 0.24f, met, dark);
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
void draw_shotgun_model(void) {
unsigned int wood = 0xFF365A86, wood_d = 0xFF223A5A, steel = 0xFF565E68, dark = 0xFF202328, rib = 0xFF7A828C;
draw_3d_box(0.0f, -0.03f, 0.22f, 0.075f, 0.13f, 0.36f, wood, wood_d);
draw_3d_box(0.0f, 0.02f, -0.04f, 0.088f, 0.11f, 0.30f, steel, dark);
draw_3d_box(0.0f, -0.05f, 0.04f, 0.045f, 0.07f, 0.14f, dark, dark);
draw_3d_box(0.0f, 0.08f, -0.26f, 0.035f, 0.02f, 0.58f, rib, dark);
draw_3d_box(0.0f, 0.055f, -0.38f, 0.045f, 0.045f, 0.62f, dark, steel);
draw_3d_box(0.0f, 0.010f, -0.34f, 0.040f, 0.040f, 0.52f, steel, dark);
draw_3d_box(0.0f, -0.015f, -0.30f, 0.085f, 0.070f, 0.26f, wood, wood_d);
draw_3d_box(0.0f, 0.095f, -0.65f, 0.018f, 0.024f, 0.024f, 0xFF33B5E5, 0xFF2288AA);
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
draw_shotgun_model();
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
unsigned int skin = (cls == 4) ? 0xFF283A5C : 0xFF8AA8D8;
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
if (cls == 6) draw_3d_box(0, -0.26f, 0.11f, 0.14f, 0.14f, 0.03f, 0xFF2B3540, dark);
draw_3d_box(0, -0.62f, 0.04f, 0.21f, 0.14f, 0.29f, dark, dark); sceGumPopMatrix();
sceGumPushMatrix(); ScePspFVector3 p2 = { 0.15f, 0.68f, 0 }; sceGumTranslate(&p2); sceGumRotateX(-sw);
draw_3d_box(0, -0.32f, 0, (cls == 5) ? 0.23f : 0.19f, 0.56f, 0.21f, pants, pants);
if (cls == 6) draw_3d_box(0, -0.26f, 0.11f, 0.14f, 0.14f, 0.03f, 0xFF2B3540, dark);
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
unsigned int overalls = 0xFF3A5C84, overalls_d = 0xFF284260;
draw_3d_box(0, 0.98f, 0.01f, bw + 0.03f, 0.56f, 0.36f, overalls, overalls_d);
draw_3d_box(-0.16f, 1.24f, 0.18f, 0.07f, 0.28f, 0.03f, overalls, overalls_d);
draw_3d_box( 0.16f, 1.24f, 0.18f, 0.07f, 0.28f, 0.03f, overalls, overalls_d);
draw_3d_box(0, 1.14f, 0.19f, 0.22f, 0.14f, 0.03f, overalls_d, dark);
draw_3d_box(0, 0.76f, 0.0f, bw + 0.05f, 0.09f, 0.38f, 0xFF2B2825, dark);
draw_3d_box(-0.22f, 0.76f, 0.16f, 0.12f, 0.16f, 0.09f, 0xFF3E464E, dark);
draw_3d_box( 0.22f, 0.76f, 0.14f, 0.10f, 0.14f, 0.08f, met, dark);
draw_3d_box(0.0f, 1.06f, -0.22f, 0.28f, 0.42f, 0.14f, 0xFF3A444E, dark);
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
draw_3d_box(0, 1.72f, 0.01f, 0.38f, 0.06f, 0.42f, 0xFF22B8EE, 0xFF1188CC);
draw_3d_box(0, 1.77f, 0.0f, 0.32f, 0.12f, 0.33f, 0xFF33CCFF, 0xFF1199DD);
draw_3d_box(0, 1.83f, 0.0f, 0.08f, 0.03f, 0.34f, 0xFF66EEFF, 0xFF22AADD);
draw_3d_box(0, 1.59f, 0.15f, 0.26f, 0.09f, 0.04f, 0xFF22252A, dark);
draw_3d_box(-0.07f, 1.59f, 0.16f, 0.09f, 0.07f, 0.03f, 0xFF44484E, met);
draw_3d_box( 0.07f, 1.59f, 0.16f, 0.09f, 0.07f, 0.03f, 0xFF44484E, met);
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
unsigned int r_hand_c = (cls == 1) ? white : ((cls == 6) ? 0xFF22B8EE : ((cls==3||cls==7||cls==9)?dark:skin));
unsigned int r_hand_s = (cls == 6) ? 0xFF1188CC : skin;
draw_3d_box(0, -0.42f, 0, 0.15f, 0.18f, 0.15f, r_hand_c, r_hand_s);
sceGumPopMatrix();
}
sceGumPushMatrix();
if (third_person) {
ScePspFVector3 wp = { bw * 0.5f + 0.12f, 1.08f, 0.42f };
sceGumTranslate(&wp);
sceGumRotateY(3.14159265f);
}
draw_weapon_model(cls, team, walk_phase * 2.5f);
sceGumPopMatrix();
}
void draw_viewmodel(int cls, int team, float bob, float recoil, int reload_timer, int pda_open, int build_choice, int cloak, int sniper_zoom, float minigun_angle, float stab_anim) {
if (cls == 8 && sniper_zoom) return;
unsigned int glove = (team == 1) ? 0xFF995522 : 0xFF222299;
if (cls == 3 || cls == 7 || cls == 9) glove = 0xFF25282E;
if (cls == 6) glove = 0xFF22B8EE;
if (cloak) glove = (glove & 0x00FFFFFF) | 0x55000000;
float rel_prog = (reload_timer > 0) ? sinf(((float)reload_timer / 45.0f) * 3.14159f) : 0.0f;
sceGumMatrixMode(GU_PROJECTION); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumPerspective(60.0f, 480.0f / 272.0f, 0.05f, 10.0f);
sceGumMatrixMode(GU_VIEW); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumPushMatrix(); sceGumLoadIdentity();
float stab_z = (cls == 9) ? (-stab_anim * 0.24f) : 0.0f;
float stab_rx = (cls == 9) ? (-stab_anim * 0.65f) : 0.0f;
ScePspFVector3 pos = {
0.26f - rel_prog * 0.05f,
-0.24f + sinf(bob) * 0.012f - rel_prog * 0.09f + stab_anim * 0.05f,
-0.48f + recoil * 0.08f + rel_prog * 0.06f + stab_z
};
sceGumTranslate(&pos);
sceGumRotateX(recoil * 0.28f - rel_prog * 0.52f + stab_rx);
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
unsigned int yel_g = 0xFF22B8EE, yel_gs = 0xFF1188CC, sleeve = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
draw_3d_box(0.10f, -0.13f, 0.18f, 0.12f, 0.12f, 0.18f, sleeve, sleeve);
draw_3d_box(0.08f, -0.11f, 0.04f, 0.13f, 0.13f, 0.18f, yel_g, yel_gs);
draw_3d_box(-0.07f, -0.01f, -0.12f, 0.36f, 0.26f, 0.04f, 0xFF22A8EE, 0xFF1177CC);
draw_3d_box(-0.07f, -0.01f, -0.095f, 0.30f, 0.20f, 0.01f, 0xFFFFEEDD, 0xFFCCBBAA);
draw_3d_box(-0.07f,  0.02f, -0.090f, 0.24f, 0.02f, 0.01f, (build_choice == 0) ? 0xFFFF8822 : 0xFF44AA55, 0xFF222222);
draw_3d_box(-0.07f, -0.03f, -0.090f, 0.18f, 0.06f, 0.01f, (build_choice == 0) ? 0xFFFF8822 : 0xFF44AA55, 0xFF222222);
draw_3d_box(0.06f, 0.15f, -0.12f, 0.02f, 0.08f, 0.02f, 0xFF333333, 0xFF111111);
} else if (cls == 6) {
unsigned int skin = 0xFF8AA8D8, yel_g = 0xFF22B8EE, yel_gs = 0xFF1188CC, sleeve = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
draw_3d_box(0.08f, -0.12f, 0.24f, 0.11f, 0.11f, 0.16f, sleeve, sleeve);
draw_3d_box(0.05f, -0.08f, 0.08f, 0.12f, 0.12f, 0.20f, yel_g, yel_gs);
draw_3d_box(0.03f, -0.05f, -0.02f, 0.11f, 0.11f, 0.10f, yel_g, yel_gs);
draw_3d_box(-0.14f + rel_prog * 0.14f, -0.12f + rel_prog * 0.08f, -0.04f, 0.10f, 0.10f, 0.22f, skin, skin);
draw_3d_box(-0.05f + rel_prog * 0.14f, -0.04f + rel_prog * 0.08f, -0.26f, 0.10f, 0.09f, 0.14f, skin, skin);
draw_shotgun_model();
} else {
draw_3d_box(0.0f, -0.08f, 0.12f, 0.12f, 0.12f, 0.26f, glove, glove);
draw_weapon_model(cls, team, minigun_angle);
}
sceGumPopMatrix();
sceGumMatrixMode(GU_VIEW); sceGumPopMatrix();
sceGumMatrixMode(GU_PROJECTION); sceGumPopMatrix();
sceGumMatrixMode(GU_MODEL);
}
int check_collision_team(float x, float y, float z, float r, float h, int team) {
    if (!map_boxes) return 0;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0 && b->gate_team == team) continue;
        if (x + r > b->x - b->sx * 0.5f && x - r < b->x + b->sx * 0.5f &&
            z + r > b->z - b->sz * 0.5f && z - r < b->z + b->sz * 0.5f &&
            y + h > b->y - b->sy * 0.5f + 0.05f && y < b->y + b->sy * 0.5f - 0.05f) return 1;
    }
    return 0;
}

float get_floor_height_team(float x, float y, float z, float r, int team) {
    float floor_y = (current_map == 1 || current_map == 2) ? -1.0f : ((current_map == 3) ? -25.0f : 0.0f);
    if (!map_boxes) return floor_y;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0 && b->gate_team == team) continue;
        if (x + r > b->x - b->sx * 0.5f && x - r < b->x + b->sx * 0.5f &&
            z + r > b->z - b->sz * 0.5f && z - r < b->z + b->sz * 0.5f) {
            float top = b->y + b->sy * 0.5f;
            if (top <= y + 0.65f && top > floor_y) floor_y = top;
        }
    }
    return floor_y;
}

int is_doublecross_safe(float x, float z) {
    if (current_map != 3) return 1;
    if (z <= -11.5f || z >= 11.5f) return 1;
    if (x >= -3.6f && x <= 3.6f) return 1;
    return 0;
}

int has_line_of_sight(float x0, float y0, float z0, float x1, float y1, float z1) {
    if (!map_boxes) return 1;
    float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    int steps = (int)(d / 0.8f);
    if (steps < 1) return 1;
    for (int s = 1; s < steps; s++) {
        float t = (float)s / (float)steps;
        float px = x0 + dx * t, py = y0 + dy * t, pz = z0 + dz * t;
        for (int i = 0; i < map_count; i++) {
            MapBox* b = map_boxes + i;
            if (b->gate_team != 0) continue;
            if (px > b->x - b->sx * 0.5f && px < b->x + b->sx * 0.5f &&
                pz > b->z - b->sz * 0.5f && pz < b->z + b->sz * 0.5f &&
                py > b->y - b->sy * 0.5f && py < b->y + b->sy * 0.5f) return 0;
        }
    }
    return 1;
}

int is_point_blocked(float px, float py, float pz) {
    if (!map_boxes) return 0;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0) continue;
        if (px > b->x - b->sx * 0.5f - 0.45f && px < b->x + b->sx * 0.5f + 0.45f &&
            pz > b->z - b->sz * 0.5f - 0.45f && pz < b->z + b->sz * 0.5f + 0.45f &&
            py > b->y - b->sy * 0.5f && py < b->y + b->sy * 0.5f) return 1;
    }
    return 0;
}

int is_backstab(float attacker_x, float attacker_z, float target_x, float target_z, float target_yaw) {
    float ftx = -sinf(target_yaw), ftz = -cosf(target_yaw);
    float dx = attacker_x - target_x, dz = attacker_z - target_z;
    float d = dist_2d(dx, dz);
    if (d < 0.01f || d > 2.3f) return 0;
    float dot = (ftx * dx + ftz * dz) / d;
    return (dot < -0.45f);
}

int get_class_max_hp(int cls) {
    if (cls == 1 || cls == 6 || cls == 8 || cls == 9) return 125;
    if (cls == 2) return 200;
    if (cls == 3 || cls == 4) return 175;
    if (cls == 5) return 300;
    if (cls == 7) return 150;
    return 125;
}

int get_class_max_clip(int cls) {
    if (cls == 1 || cls == 6) return 6;
    if (cls == 2 || cls == 4) return 4;
    if (cls == 3 || cls == 5 || cls == 7) return 200;
    if (cls == 8) return 25;
    return 1;
}

float get_class_speed(int cls) {
    if (cls == 1) return 0.145f;
    if (cls == 2) return 0.095f;
    if (cls == 5) return 0.082f;
    if (cls == 7 || cls == 9) return 0.122f;
    return 0.112f;
}

const char* get_class_name(int cls) {
    if (cls == 1) return "SCOUT";
    if (cls == 2) return "SOLDIER";
    if (cls == 3) return "PYRO";
    if (cls == 4) return "DEMOMAN";
    if (cls == 5) return "HEAVY";
    if (cls == 6) return "ENGINEER";
    if (cls == 7) return "MEDIC";
    if (cls == 8) return "SNIPER";
    return "SPY";
}

const char* get_bot_name(int idx) {
    if (idx == 0) return "MAGGOT";
    if (idx == 1) return "CHUCKLENUTS";
    if (idx == 2) return "DR_LUDWIG";
    if (idx == 3) return "TAVISH";
    if (idx == 4) return "DELL_CONAGHER";
    if (idx == 5) return "MUNDEE";
    if (idx == 6) return "MIKHAIL";
    if (idx == 7) return "GENTLEMAN";
    return "MMMMPH";
}

void setup_match_bots(int player_team) {
    if (!bots) return;
    int ai_team = (player_team == 1) ? 2 : 1;
    int all_cls[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    for (int b = 0; b < MAX_BOTS; b++) {
        int bt = (b < 5) ? ai_team : player_team;
        int bc = *(all_cls + (b % 9));
        int br = (bc == 6) ? (b % 2) : (b % 3);
        int mhp = get_class_max_hp(bc);
        int mclip = get_class_max_clip(bc);
        float sx = (bt == 1) ? spawn_blu_x : spawn_red_x;
        float sz = (bt == 1) ? spawn_blu_z : spawn_red_z;
        float off = (float)((b % 5) - 2) * 1.15f;
        memset(bots + b, 0, sizeof(Bot));
        AT(bots, b).active = 1;
        AT(bots, b).team = bt;
        AT(bots, b).cls = bc;
        AT(bots, b).hp = mhp;
        AT(bots, b).max_hp = mhp;
        AT(bots, b).ammo = mclip;
        AT(bots, b).max_ammo = mclip;
        AT(bots, b).fire_cd = 20 + (b * 10);
        AT(bots, b).role = br;
        AT(bots, b).metal = 200;
        AT(bots, b).sentry_hp = 150;
        AT(bots, b).disp_hp = 100;
        AT(bots, b).dodge_dir = 1.0f;
        AT(bots, b).x = sx;
        AT(bots, b).y = 0.0f;
        AT(bots, b).z = sz + off;
        AT(bots, b).yaw = (bt == 1) ? spawn_blu_yaw : spawn_red_yaw;
        AT(bots, b).last_x = sx;
        AT(bots, b).last_z = sz + off;
        AT(bots, b).name = get_bot_name(b);
    }
}

void damage_bot_idx(int idx, int dmg, int attacker_bot, int* p_kills, int* p_score, int is_pyro_burn, int* kill_feed_timer, char* kill_feed_text, const char* attacker_name) {
    if (!bots) return;
    Bot* b = bots + idx;
    if (!b->active || b->dead_timer > 0) return;
    if (b->uber_timer > 0) return;
    b->cloak_timer = 0;
    if (is_pyro_burn) b->burn_timer = 180;
    b->hp -= dmg;
    spawn_dmg_popup(b->x, b->y + 1.85f, b->z, dmg);
    if (b->hp <= 0) {
        b->hp = 0;
        b->dead_timer = 240;
        b->deaths++;
        b->sentry_active = 0;
        b->disp_active = 0;
        if (b->has_intel) {
            int dropped_team = (b->team == 1) ? 2 : 1;
            drop_intel_at(dropped_team, b->x, b->y, b->z);
            b->has_intel = 0;
        }
        if (attacker_bot >= 0 && attacker_bot < MAX_BOTS) {
            (bots + attacker_bot)->kills++;
            (bots + attacker_bot)->score += 2;
        } else if (attacker_bot == -1) {
            if (p_kills) (*p_kills)++;
            if (p_score) (*p_score) += 2;
        }
        if (kill_feed_timer && kill_feed_text && attacker_name) {
            *kill_feed_timer = 180;
            snprintf(kill_feed_text, 48, "%s KILLED %s", attacker_name, b->name);
        }
    }
}

void avoid_turbine_walls(float* nx, float* nz, float bx, float bz) {
    if (current_map != 0) return;
    if (fabsf(*nz + 16.0f) < 1.3f && fabsf(*nx) > 3.2f) {
        *nx += (*nx > 0.0f) ? -0.09f : 0.09f;
    }
    if (fabsf(*nz - 16.0f) < 1.3f && fabsf(*nx) > 3.2f) {
        *nx += (*nx > 0.0f) ? -0.09f : 0.09f;
    }
    if (fabsf(bx + 5.5f) < 2.8f && fabsf(bz + 4.5f) < 2.8f) {
        *nx += (bx > -5.5f) ? 0.08f : -0.08f;
    }
    if (fabsf(bx - 5.5f) < 2.8f && fabsf(bz - 4.5f) < 2.8f) {
        *nx += (bx > 5.5f) ? 0.08f : -0.08f;
    }
    if (fabsf(bx) < 2.3f && fabsf(bz + 10.5f) < 1.4f) {
        *nx += (bx >= 0.0f) ? 0.08f : -0.08f;
    }
    if (fabsf(bx) < 2.3f && fabsf(bz - 10.5f) < 1.4f) {
        *nx += (bx >= 0.0f) ? 0.08f : -0.08f;
    }
}

void get_bot_waypoint(Bot* b, float goal_x, float goal_z, float* tx, float* tz) {
    *tx = goal_x;
    *tz = goal_z;
    if (current_map == 1 || current_map == 2) {
        if (b->cls == 8 && !b->has_intel && b->dead_timer == 0) {
            if (b->team == 1) {
                if (b->y < 3.0f) {
                    if (b->x < 10.5f) { *tx = 12.5f; *tz = -22.5f; }
                    else { *tx = 12.5f; *tz = -14.5f; }
                } else {
                    *tx = -4.0f; *tz = -11.5f;
                }
            } else {
                if (b->y < 3.0f) {
                    if (b->x > -10.5f) { *tx = -12.5f; *tz = 22.5f; }
                    else { *tx = -12.5f; *tz = 14.5f; }
                } else {
                    *tx = 4.0f; *tz = 11.5f;
                }
            }
            return;
        }
        int use_upper = (b->role == 1 || b->cls == 1 || b->cls == 2);
        if (use_upper) {
            if (b->team == 1 && goal_z > 0.0f && b->z < -10.0f) {
                if (b->y < 3.0f) {
                    if (b->x < 10.5f) { *tx = 12.5f; *tz = -22.5f; }
                    else { *tx = 12.5f; *tz = -14.5f; }
                } else {
                    *tx = 0.0f; *tz = -9.5f;
                }
                return;
            }
            if (b->team == 2 && goal_z < 0.0f && b->z > 10.0f) {
                if (b->y < 3.0f) {
                    if (b->x > -10.5f) { *tx = -12.5f; *tz = 22.5f; }
                    else { *tx = -12.5f; *tz = 14.5f; }
                } else {
                    *tx = 0.0f; *tz = 9.5f;
                }
                return;
            }
        }
        if (fabsf(b->z) < 10.5f && fabsf(goal_z) > 10.5f && b->y < 2.5f) {
            if (fabsf(b->x) > 3.1f) { *tx = 0.0f; *tz = (b->z > 0.0f) ? 8.0f : -8.0f; return; }
        }
        if (goal_z < -31.0f && b->z > -31.0f) {
            if (b->x < 0.2f || b->x > 13.8f) { *tx = 1.2f; *tz = -31.0f; return; }
        } else if (goal_z > 31.0f && b->z < 31.0f) {
            if (b->x > -0.2f || b->x < -13.8f) { *tx = -1.2f; *tz = 31.0f; return; }
        } else if (b->z < -31.0f && goal_z > -31.0f) {
            *tx = 1.2f; *tz = -30.0f; return;
} else if (b->z > 31.0f && goal_z < 31.0f) {
*tx = -1.2f; *tz = 30.0f; return;
}
} else if (current_map == 3) {
if (b->cls == 8 && !b->has_intel && b->dead_timer == 0) {
if (b->team == 1) {
if (b->y < 2.5f) {
if (b->x < 10.5f) { *tx = 12.5f; *tz = -17.0f; }
else { *tx = 12.5f; *tz = -24.5f; }
} else {
*tx = -2.5f; *tz = -14.0f;
}
} else {
if (b->y < 2.5f) {
if (b->x > -10.5f) { *tx = -12.5f; *tz = 17.0f; }
else { *tx = -12.5f; *tz = 24.5f; }
} else {
*tx = 2.5f; *tz = 14.0f;
}
}
return;
}
if (b->team == 1 && goal_z > -12.0f && b->z < -12.0f && b->y < 2.5f) {
if (b->x < 10.5f) { *tx = 12.5f; *tz = -17.0f; }
else { *tx = 12.5f; *tz = -24.5f; }
return;
}
if (b->team == 2 && goal_z < 12.0f && b->z > 12.0f && b->y < 2.5f) {
if (b->x > -10.5f) { *tx = -12.5f; *tz = 17.0f; }
else { *tx = -12.5f; *tz = 24.5f; }
return;
}
if (fabsf(b->z) <= 13.0f && fabsf(b->x) > 3.0f) {
*tx = 0.0f;
*tz = (goal_z > 0.0f) ? 10.0f : -10.0f;
return;
}
if (goal_z < -32.0f && b->z > -32.0f) {
if (b->x < 0.2f || b->x > 13.8f) { *tx = 0.8f; *tz = -32.0f; return; }
} else if (goal_z > 32.0f && b->z < 32.0f) {
if (b->x > -0.2f || b->x < -13.8f) { *tx = -0.8f; *tz = 32.0f; return; }
} else if (b->z < -32.0f && goal_z > -32.0f) {
*tx = 0.8f; *tz = -31.0f; return;
} else if (b->z > 32.0f && goal_z < 32.0f) {
*tx = -0.8f; *tz = 31.0f; return;
}
} else if (current_map == 0 || current_map == 4) {
if (fabsf(b->z) > 15.0f && fabsf(goal_z) <= 16.5f) {
if (fabsf(b->x) > 3.2f) { *tx = 0.0f; *tz = (b->z < 0.0f) ? -14.5f : 14.5f; return; }
}
if (goal_z < -16.0f && b->z >= -16.0f) {
if (fabsf(b->x) > 3.2f) { *tx = 0.0f; *tz = -16.5f; return; }
} else if (goal_z > 16.0f && b->z <= 16.0f) {
if (fabsf(b->x) > 3.2f) { *tx = 0.0f; *tz = 16.5f; return; }
}
if (goal_z < -31.0f && b->z > -31.0f) {
if (b->x < 1.2f || b->x > 13.5f) { *tx = 1.6f; *tz = -31.0f; return; }
} else if (goal_z > 31.0f && b->z < 31.0f) {
if (b->x > -1.2f || b->x < -13.5f) { *tx = -1.6f; *tz = 31.0f; return; }
} else if (b->z < -31.0f && goal_z > -31.0f) {
*tx = 1.6f; *tz = -30.0f; return;
} else if (b->z > 31.0f && goal_z < 31.0f) {
*tx = -1.6f; *tz = 30.0f; return;
}
}
}
void update_bots_ai(float* px, float* py, float* pz, int p_team, int p_cls, int* p_hp, int p_max_hp, int* p_alive, int* p_respawn, int* p_has_intel, int* p_burn, int p_cloak, int p_uber, int* blu_caps, int* red_caps, int* p_deaths, int* kill_feed_timer, char* kill_feed_text, const char* player_name) {
if (!bots) return;
float mult = (bot_difficulty == 0) ? 0.65f : ((bot_difficulty == 2) ? 1.35f : 1.0f);
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = bots + i;
if (!b->active) continue;
if (b->dead_timer > 0) {
b->dead_timer--;
if (b->dead_timer == 0) {
b->hp = b->max_hp;
b->ammo = b->max_ammo;
b->burn_timer = 0;
b->cloak_timer = 0;
b->uber_timer = 0;
b->metal = 200;
b->zoomed = 0;
b->x = (b->team == 1) ? spawn_blu_x : spawn_red_x;
b->y = 0.0f;
b->vy = 0.0f;
b->z = ((b->team == 1) ? spawn_blu_z : spawn_red_z) + (float)((i % 5) - 2) * 1.15f;
b->stuck_timer = 0.0f;
}
continue;
}
if (current_map == 4) {
if (b->y < 0.7f && fabsf(b->z) < 3.1f && (fabsf(b->x + 3.2f) < 0.85f || fabsf(b->x - 3.2f) < 0.85f)) {
damage_bot_idx(i, 999, -2, NULL, NULL, 0, kill_feed_timer, kill_feed_text, "SAWMILL_BLADE");
continue;
}
}
if (b->burn_timer > 0) {
b->burn_timer--;
if (b->burn_timer % 30 == 0) damage_bot_idx(i, 4, -2, NULL, NULL, 0, kill_feed_timer, kill_feed_text, "AFTERBURN");
if (b->dead_timer > 0) continue;
}
if (b->uber_timer > 0) b->uber_timer--;
if (b->cloak_timer > 0) {
b->cloak_timer--;
if (*p_alive && p_team != b->team && dist_2d(*px - b->x, *pz - b->z) < 1.15f && fabsf(*py - b->y) < 1.6f) {
b->cloak_timer = 0;
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != b->team) {
if (dist_2d(eb->x - b->x, eb->z - b->z) < 1.15f && fabsf(eb->y - b->y) < 1.6f) {
b->cloak_timer = 0;
break;
}
}
}
}
if (b->reload_timer > 0) {
b->reload_timer--;
if (b->reload_timer == 0) b->ammo = b->max_ammo;
}
if (b->fire_cd > 0) b->fire_cd--;
if (b->sentry_cd > 0) b->sentry_cd--;
if (b->disp_active && b->disp_hp > 0) {
if (*p_alive && p_team == b->team && dist_2d(*px - b->disp_x, *pz - b->disp_z) < 2.6f && fabsf(*py - b->disp_y) < 1.8f) {
if (*p_hp < p_max_hp && (b->sentry_cd % 15 == 0)) *p_hp += 2;
if (*p_hp > p_max_hp) *p_hp = p_max_hp;
}
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ab = bots + a;
if (ab->active && ab->dead_timer == 0 && ab->team == b->team) {
if (dist_2d(ab->x - b->disp_x, ab->z - b->disp_z) < 2.6f && fabsf(ab->y - b->disp_y) < 1.8f) {
if (ab->hp < ab->max_hp && (b->sentry_cd % 15 == 0)) ab->hp += 3;
if (ab->hp > ab->max_hp) ab->hp = ab->max_hp;
if (ab->ammo < ab->max_ammo) ab->ammo = ab->max_ammo;
if (ab->cls == 6 && ab->metal < 200) ab->metal += 2;
}
}
}
}
if (b->sentry_active && b->sentry_hp > 0) {
float s_tx = 0.0f, s_tz = 0.0f, s_ty = 0.0f;
float s_best = 18.0f;
int s_has_target = 0, s_target_is_player = 0, s_target_bot = -1;
if (*p_alive && p_team != b->team && !p_cloak && !is_in_spawn_zone(*px, *pz, p_team)) {
float d = dist_2d(*px - b->sentry_x, *pz - b->sentry_z);
if (d < s_best && has_line_of_sight(b->sentry_x, b->sentry_y + 0.8f, b->sentry_z, *px, *py + 1.1f, *pz)) {
s_best = d; s_tx = *px; s_ty = *py + 1.1f; s_tz = *pz; s_has_target = 1; s_target_is_player = 1;
}
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != b->team && eb->cloak_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team)) {
float d = dist_2d(eb->x - b->sentry_x, eb->z - b->sentry_z);
if (d < s_best && has_line_of_sight(b->sentry_x, b->sentry_y + 0.8f, b->sentry_z, eb->x, eb->y + 1.1f, eb->z)) {
s_best = d; s_tx = eb->x; s_ty = eb->y + 1.1f; s_tz = eb->z; s_has_target = 1; s_target_is_player = 0; s_target_bot = e;
}
}
}
if (s_has_target) {
b->sentry_yaw = atan2f(s_tx - b->sentry_x, s_tz - b->sentry_z);
if (b->sentry_cd == 0) {
b->sentry_cd = (bot_difficulty == 0) ? 14 : ((bot_difficulty == 2) ? 7 : 10);
spawn_tracer(b->sentry_x, b->sentry_y + 0.72f, b->sentry_z, s_tx, s_ty, s_tz, 0xFF33D6FF, 4);
if (s_target_is_player) {
if (!p_uber) {
*p_hp -= (int)(9.0f * mult);
if (*p_hp <= 0) {
*p_hp = 0; *p_alive = 0; *p_respawn = 240;
if (p_deaths) (*p_deaths)++;
b->kills++; b->score += 2;
if (*p_has_intel) {
drop_intel_at((p_team == 1) ? 2 : 1, *px, *py, *pz);
*p_has_intel = 0;
}
if (kill_feed_timer && kill_feed_text && player_name) {
*kill_feed_timer = 180;
snprintf(kill_feed_text, 48, "SENTRY KILLED %s", player_name);
}
}
}
} else if (s_target_bot >= 0) {
damage_bot_idx(s_target_bot, (int)(11.0f * mult), i, NULL, NULL, 0, kill_feed_timer, kill_feed_text, b->name);
}
}
} else {
b->sentry_yaw += 0.025f;
}
}
if (b->cls == 6 && setup_timer >= 0) {
if (b->role == 0) {
float hx = (b->team == 1) ? intel_blu_home_x : intel_red_home_x;
float hz = (b->team == 1) ? intel_blu_home_z : intel_red_home_z;
if (!b->sentry_active && b->metal >= 130 && dist_2d(b->x - hx, b->z - hz) < 6.5f) {
b->sentry_active = 1; b->sentry_hp = 150; b->metal -= 130;
b->sentry_x = b->x + 0.9f; b->sentry_y = b->y; b->sentry_z = b->z; b->sentry_yaw = b->yaw;
}
if (!b->disp_active && b->metal >= 100 && dist_2d(b->x - hx, b->z - hz) < 7.5f) {
b->disp_active = 1; b->disp_hp = 100; b->metal -= 100;
b->disp_x = b->x - 1.1f; b->disp_y = b->y; b->disp_z = b->z;
}
} else {
if (!b->sentry_active && b->metal >= 130 && fabsf(b->z) < 14.0f) {
b->sentry_active = 1; b->sentry_hp = 150; b->metal -= 130;
b->sentry_x = b->x; b->sentry_y = b->y; b->sentry_z = b->z; b->sentry_yaw = b->yaw;
}
if (!b->disp_active && b->metal >= 100 && fabsf(b->z) < 16.0f) {
b->disp_active = 1; b->disp_hp = 100; b->metal -= 100;
b->disp_x = b->x + 1.1f; b->disp_y = b->y; b->disp_z = b->z;
}
}
}
if (b->cls == 9 && b->cloak_timer == 0 && !b->has_intel && b->fire_cd == 0 && (rand() % 180) == 0) {
b->cloak_timer = 300;
}
if (b->cls == 7) {
if (b->uber_charge < 100 && (i + (int)(b->walk * 10.0f)) % 12 == 0) b->uber_charge++;
float best_ally_d = 7.5f;
int ally_idx = -1, ally_is_player = 0;
if (*p_alive && p_team == b->team && *p_hp < p_max_hp) {
float d = dist_2d(*px - b->x, *pz - b->z);
if (d < best_ally_d) { best_ally_d = d; ally_is_player = 1; }
}
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ab = bots + a;
if (a != i && ab->active && ab->dead_timer == 0 && ab->team == b->team && ab->hp < ab->max_hp) {
float d = dist_2d(ab->x - b->x, ab->z - b->z);
if (d < best_ally_d) { best_ally_d = d; ally_idx = a; ally_is_player = 0; }
}
}
if (ally_is_player) {
if (*p_hp < p_max_hp) (*p_hp)++;
spawn_tracer(b->x, b->y + 1.1f, b->z, *px, *py + 1.0f, *pz, (b->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 2);
} else if (ally_idx >= 0) {
Bot* ab = bots + ally_idx;
if (ab->hp < ab->max_hp) ab->hp++;
spawn_tracer(b->x, b->y + 1.1f, b->z, ab->x, ab->y + 1.0f, ab->z, (b->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 2);
if (b->uber_charge >= 100 && ab->hp < ab->max_hp / 2) {
b->uber_charge = 0; b->uber_timer = 240; ab->uber_timer = 240;
}
}
}
if (setup_timer > 0) {
float gx = (b->team == 1) ? gate_blu_x : gate_red_x;
float gz = (b->team == 1) ? gate_blu_z : gate_red_z;
float target_x = gx + ((b->team == 1) ? -2.2f : 2.2f);
float target_z = gz + (float)((i % 5) - 2) * 1.1f;
float dx = target_x - b->x, dz = target_z - b->z;
float d = dist_2d(dx, dz);
if (d > 0.6f) {
float spd = get_class_speed(b->cls) * 0.7f;
float nx = b->x + (dx / d) * spd;
float nz = b->z + (dz / d) * spd;
if (!check_collision_team(nx, b->y, b->z, 0.38f, 1.7f, b->team)) b->x = nx;
if (!check_collision_team(b->x, b->y, nz, 0.38f, 1.7f, b->team)) b->z = nz;
b->yaw = atan2f(-dx, -dz);
b->walk += 0.14f;
}
continue;
}
float e_intel_x = (b->team == 1) ? intel_red_x : intel_blu_x;
float e_intel_z = (b->team == 1) ? intel_red_z : intel_blu_z;
float h_intel_x = (b->team == 1) ? intel_blu_home_x : intel_red_home_x;
float h_intel_z = (b->team == 1) ? intel_blu_home_z : intel_red_home_z;
int e_taken = 0;
if (*p_alive && p_team == b->team && *p_has_intel) e_taken = 1;
for (int a = 0; a < MAX_BOTS; a++) {
if ((bots + a)->active && (bots + a)->dead_timer == 0 && (bots + a)->team == b->team && (bots + a)->has_intel) e_taken = 1;
}
float goal_x = e_intel_x, goal_z = e_intel_z;
if (b->has_intel) {
goal_x = h_intel_x; goal_z = h_intel_z;
if (dist_2d(b->x - h_intel_x, b->z - h_intel_z) < 2.2f) {
b->has_intel = 0; b->score += 10;
reset_intel_home((b->team == 1) ? 2 : 1);
if (b->team == 1 && blu_caps) (*blu_caps)++;
if (b->team == 2 && red_caps) (*red_caps)++;
if (kill_feed_timer && kill_feed_text) {
*kill_feed_timer = 180;
snprintf(kill_feed_text, 48, "%s CAPTURED INTELLIGENCE", b->name);
}
}
} else if (!e_taken && dist_2d(b->x - e_intel_x, b->z - e_intel_z) < 1.8f && b->cloak_timer == 0) {
b->has_intel = 1;
if (b->team == 1) intel_red_drop_timer = 0;
else intel_blu_drop_timer = 0;
if (kill_feed_timer && kill_feed_text) {
*kill_feed_timer = 180;
snprintf(kill_feed_text, 48, "%s TOOK INTELLIGENCE", b->name);
}
} else if (b->role == 0 && b->cls != 8) {
goal_x = h_intel_x + ((b->team == 1) ? -2.5f : 2.5f);
goal_z = h_intel_z + 2.5f;
}
if ((b->hp < (int)(b->max_hp * 0.45f) || b->ammo == 0) && !b->has_intel) {
float best_sup = 999.0f;
float sup_x = (b->team == 1) ? spawn_blu_x : spawn_red_x;
float sup_z = (b->team == 1) ? spawn_blu_z : spawn_red_z;
if (health_boxes && ammo_boxes) {
for (int p = 0; p < 6; p++) {
PickupBox* pb = (b->ammo == 0) ? (ammo_boxes + p) : (health_boxes + p);
if (pb->timer == 0) {
float d = dist_2d(pb->x - b->x, pb->z - b->z);
if (d < best_sup) { best_sup = d; sup_x = pb->x; sup_z = pb->z; }
}
}
}
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ab = bots + a;
if (ab->active && ab->team == b->team && ab->disp_active && ab->disp_hp > 0) {
float d = dist_2d(ab->disp_x - b->x, ab->disp_z - b->z);
if (d < best_sup) { best_sup = d; sup_x = ab->disp_x; sup_z = ab->disp_z; }
}
}
goal_x = sup_x; goal_z = sup_z;
}
float tx = 0.0f, ty = 0.0f, tz = 0.0f;
float best_d = (b->cls == 8) ? 32.0f : 22.0f;
int has_target = 0, target_is_player = 0, target_bot = -1, target_is_sentry = 0, target_is_disp = 0;
if (*p_alive && p_team != b->team && !p_cloak && !is_in_spawn_zone(*px, *pz, p_team)) {
float d = dist_2d(*px - b->x, *pz - b->z);
if (d < best_d && has_line_of_sight(b->x, b->y + 1.3f, b->z, *px, *py + 1.2f, *pz)) {
best_d = d; tx = *px; ty = *py + 1.2f; tz = *pz;
has_target = 1; target_is_player = 1;
}
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != b->team && eb->cloak_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team)) {
float d = dist_2d(eb->x - b->x, eb->z - b->z);
if (d < best_d && has_line_of_sight(b->x, b->y + 1.3f, b->z, eb->x, eb->y + 1.2f, eb->z)) {
best_d = d; tx = eb->x; ty = eb->y + 1.2f; tz = eb->z;
has_target = 1; target_is_player = 0; target_bot = e; target_is_sentry = 0; target_is_disp = 0;
}
}
if (eb->active && eb->team != b->team && eb->sentry_active && eb->sentry_hp > 0) {
float d = dist_2d(eb->sentry_x - b->x, eb->sentry_z - b->z);
if (d < best_d && has_line_of_sight(b->x, b->y + 1.3f, b->z, eb->sentry_x, eb->sentry_y + 0.7f, eb->sentry_z)) {
best_d = d; tx = eb->sentry_x; ty = eb->sentry_y + 0.7f; tz = eb->sentry_z;
has_target = 1; target_is_player = 0; target_bot = e; target_is_sentry = 1; target_is_disp = 0;
}
}
if (eb->active && eb->team != b->team && eb->disp_active && eb->disp_hp > 0) {
float d = dist_2d(eb->disp_x - b->x, eb->disp_z - b->z);
if (d < best_d && has_line_of_sight(b->x, b->y + 1.3f, b->z, eb->disp_x, eb->disp_y + 0.7f, eb->disp_z)) {
best_d = d; tx = eb->disp_x; ty = eb->disp_y + 0.7f; tz = eb->disp_z;
has_target = 1; target_is_player = 0; target_bot = e; target_is_sentry = 0; target_is_disp = 1;
}
}
}
b->zoomed = 0;
if (b->cls == 8 && has_target && !b->has_intel && best_d > 7.5f) {
b->zoomed = 1;
}
float nav_x = goal_x, nav_z = goal_z;
get_bot_waypoint(b, goal_x, goal_z, &nav_x, &nav_z);
if (has_target && !b->has_intel && !b->zoomed && (b->role != 0 || best_d < 8.0f)) {
if (b->cls == 9) {
float t_yaw = target_is_player ? 0.0f : (bots + target_bot)->yaw;
nav_x = tx + sinf(t_yaw) * 1.4f;
nav_z = tz + cosf(t_yaw) * 1.4f;
} else if (best_d > 5.5f) {
nav_x = tx; nav_z = tz;
}
}
float dx = nav_x - b->x, dz = nav_z - b->z;
float dist = dist_2d(dx, dz);
float spd = get_class_speed(b->cls) * (0.85f + 0.15f * mult);
if (b->zoomed) spd = 0.0f;
if (b->dodge_timer > 0) b->dodge_timer--;
else if (has_target && (rand() % 50) == 0) { b->dodge_timer = 28; b->dodge_dir = -b->dodge_dir; }
float flr_now = get_floor_height_team(b->x, b->y, b->z, 0.35f, b->team);
if (b->y <= flr_now + 0.05f && b->vy <= 0.0f) {
if ((has_target && (rand() % 65) == 0) || (b->stuck_timer > 18.0f)) {
b->vy = 0.21f;
}
}
b->vy -= 0.013f;
b->y += b->vy;
float flr_after = get_floor_height_team(b->x, b->y, b->z, 0.35f, b->team);
if (b->y <= flr_after) { b->y = flr_after; b->vy = 0.0f; }
if (dist > 0.45f && spd > 0.0f) {
float vx = (dx / dist) * spd;
float vz = (dz / dist) * spd;
if (has_target && best_d < 12.0f) {
vx += (-dz / dist) * spd * 0.42f * b->dodge_dir;
vz += ( dx / dist) * spd * 0.42f * b->dodge_dir;
}
for (int o = 0; o < MAX_BOTS; o++) {
if (o != i && (bots + o)->active && (bots + o)->dead_timer == 0) {
float sdx = b->x - (bots + o)->x, sdz = b->z - (bots + o)->z;
float sd = dist_2d(sdx, sdz);
if (sd > 0.01f && sd < 0.9f) { vx += (sdx / sd) * 0.045f; vz += (sdz / sd) * 0.045f; }
}
}
float nx = b->x + vx, nz = b->z + vz;
avoid_turbine_walls(&nx, &nz, b->x, b->z);
if (!is_doublecross_safe(nx, nz)) {
nx = b->x * 0.85f;
nz = b->z;
}
if (!check_collision_team(nx, b->y, b->z, 0.38f, 1.7f, b->team) && is_doublecross_safe(nx, b->z)) b->x = nx;
if (!check_collision_team(b->x, b->y, nz, 0.38f, 1.7f, b->team) && is_doublecross_safe(b->x, nz)) b->z = nz;
b->walk += 0.17f;
if (dist_2d(b->x - b->last_x, b->z - b->last_z) < 0.02f) {
b->stuck_timer += 1.0f;
if (b->stuck_timer > 24.0f) {
float side_x = b->x + (-dz / dist) * 0.85f * b->dodge_dir;
float side_z = b->z + ( dx / dist) * 0.85f * b->dodge_dir;
if (!check_collision_team(side_x, b->y, side_z, 0.38f, 1.7f, b->team) && is_doublecross_safe(side_x, side_z)) {
b->x = side_x; b->z = side_z;
}
b->dodge_dir = -b->dodge_dir;
b->stuck_timer = 0.0f;
}
} else {
b->stuck_timer = 0.0f;
}
b->last_x = b->x; b->last_z = b->z;
}
if (has_target) {
b->yaw = atan2f(-(tx - b->x), -(tz - b->z));
if (b->fire_cd == 0 && b->reload_timer == 0) {
if (b->ammo <= 0) {
b->reload_timer = 45;
} else {
if (b->cls == 9 && best_d > 2.4f) {
continue;
}
b->ammo--;
b->cloak_timer = 0;
int base_cd = (b->cls == 3 || b->cls == 5) ? 7 : ((b->cls == 1 || b->cls == 6) ? 28 : ((b->cls == 8) ? 55 : 42));
b->fire_cd = (int)((float)base_cd / mult);
if (b->fire_cd < 5) b->fire_cd = 5;
float fdx = tx - b->x, fdy = ty - (b->y + 1.2f), fdz = tz - b->z;
float fd = sqrtf(fdx * fdx + fdy * fdy + fdz * fdz);
if (fd < 0.01f) fd = 1.0f;
fdx /= fd; fdy /= fd; fdz /= fd;
if (b->cls == 2) {
spawn_rocket(b->x + fdx * 0.6f, b->y + 1.25f, b->z + fdz * 0.6f, fdx * 0.32f, fdy * 0.32f, fdz * 0.32f, b->team, 0);
} else if (b->cls == 4) {
spawn_rocket(b->x + fdx * 0.6f, b->y + 1.25f, b->z + fdz * 0.6f, fdx * 0.25f, fdy * 0.25f + 0.09f, fdz * 0.25f, b->team, 1);
} else {
unsigned int tcol = (b->cls == 3) ? 0xFF2288FF : ((b->team == 1) ? 0xFFFFCC44 : 0xFF4466FF);
spawn_tracer(b->x, b->y + 1.25f, b->z, tx, ty, tz, tcol, 5);
int dmg = (b->cls == 5) ? 8 : ((b->cls == 3) ? 6 : ((b->cls == 8) ? (b->zoomed ? 100 : 50) : ((b->cls == 9) ? 45 : 16)));
if (b->cls == 9 && !target_is_player && !target_is_sentry && !target_is_disp && is_backstab(b->x, b->z, tx, tz, (bots + target_bot)->yaw)) {
dmg = 350;
}
if (target_is_player) {
if (!p_uber) {
int hit_chance = (bot_difficulty == 0) ? 45 : ((bot_difficulty == 2) ? 85 : 68);
if ((rand() % 100) < hit_chance) {
*p_hp -= dmg;
if (b->cls == 3 && p_burn) *p_burn = 150;
if (*p_hp <= 0) {
*p_hp = 0; *p_alive = 0; *p_respawn = 240;
if (p_deaths) (*p_deaths)++;
b->kills++; b->score += 2;
if (*p_has_intel) {
drop_intel_at((p_team == 1) ? 2 : 1, *px, *py, *pz);
*p_has_intel = 0;
}
if (kill_feed_timer && kill_feed_text && player_name) {
*kill_feed_timer = 180;
snprintf(kill_feed_text, 48, "%s KILLED %s", b->name, player_name);
}
}
}
}
} else if (target_is_sentry && target_bot >= 0) {
(bots + target_bot)->sentry_hp -= dmg;
if ((bots + target_bot)->sentry_hp <= 0) (bots + target_bot)->sentry_active = 0;
} else if (target_is_disp && target_bot >= 0) {
(bots + target_bot)->disp_hp -= dmg;
if ((bots + target_bot)->disp_hp <= 0) (bots + target_bot)->disp_active = 0;
} else if (target_bot >= 0) {
damage_bot_idx(target_bot, dmg, i, NULL, NULL, (b->cls == 3), kill_feed_timer, kill_feed_text, b->name);
}
}
}
}
} else if (dist > 0.45f) {
b->yaw = atan2f(-dx, -dz);
}
}
}
void render_bots_and_props(float anim_time) {
    if (lockers) {
        for (int i = 0; i < 2; i++) {
            Locker* l = lockers + i;
            draw_resupply_locker(l->x, l->y, l->z, l->team);
        }
    }
    if (ammo_boxes && health_boxes) {
        for (int i = 0; i < 6; i++) {
            PickupBox* ab = ammo_boxes + i;
            if (ab->timer == 0) draw_3d_box(ab->x, ab->y + sinf(anim_time * 3.0f) * 0.08f, ab->z, 0.46f, 0.36f, 0.46f, 0xFF557799, 0xFF334455);
            PickupBox* hb = health_boxes + i;
            if (hb->timer == 0) {
                float hy = hb->y + sinf(anim_time * 3.0f + 1.5f) * 0.08f;
                draw_3d_box(hb->x, hy, hb->z, 0.46f, 0.34f, 0.46f, 0xFFEEEEEE, 0xFFCCCCCC);
                draw_3d_box(hb->x, hy + 0.18f, hb->z, 0.28f, 0.03f, 0.10f, 0xFF2222DD, 0xFF2222DD);
                draw_3d_box(hb->x, hy + 0.18f, hb->z, 0.10f, 0.03f, 0.28f, 0xFF2222DD, 0xFF2222DD);
            }
        }
    }
    int blu_taken = 0, red_taken = 0;
    if (bots) {
        for (int i = 0; i < MAX_BOTS; i++) {
            Bot* b = bots + i;
            if (!b->active) continue;
            if (b->sentry_active && b->sentry_hp > 0) {
                draw_sentry(b->sentry_x, b->sentry_y, b->sentry_z, b->team, b->sentry_yaw, (b->sentry_cd > 5), 0);
            }
            if (b->disp_active && b->disp_hp > 0) {
                draw_dispenser(b->disp_x, b->disp_y, b->disp_z, b->team, b->yaw, 0);
            }
            if (b->dead_timer > 0) continue;
            if (b->has_intel) {
                if (b->team == 1) red_taken = 1;
                else blu_taken = 1;
            }
            if (b->cloak_timer > 0) continue;
            sceGumPushMatrix();
            ScePspFVector3 pos = { b->x, b->y, b->z };
            sceGumTranslate(&pos);
            sceGumRotateY(b->yaw + 3.14159265f);
            draw_character_model(b->cls, b->team, (b->uber_timer > 0), b->walk, 1);
            if (b->has_intel) {
                int it = (b->team == 1) ? 2 : 1;
                draw_briefcase(0.0f, 1.15f, -0.30f, it, 0.0f);
            }
            sceGumPopMatrix();
        }
    }
    if (!blu_taken) draw_briefcase(intel_blu_x, intel_blu_y + sinf(anim_time * 3.0f) * 0.08f, intel_blu_z, 1, anim_time * 1.5f);
    if (!red_taken) draw_briefcase(intel_red_x, intel_red_y + sinf(anim_time * 3.0f) * 0.08f, intel_red_z, 2, anim_time * 1.5f);
    if (rockets) {
        for (int r = 0; r < MAX_ROCKETS; r++) {
            Rocket* rk = rockets + r;
            if (rk->active) {
                if (rk->kind == 1) draw_3d_box(rk->x, rk->y, rk->z, 0.24f, 0.24f, 0.24f, (rk->team == 1) ? 0xFFFF9933 : 0xFF3344FF, 0xFF222222);
                else draw_3d_box(rk->x, rk->y, rk->z, 0.16f, 0.16f, 0.42f, (rk->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 0xFF222222);
            }
        }
    }
    if (explosions) {
        for (int e = 0; e < 12; e++) {
            Explosion* ex = explosions + e;
            if (ex->timer > 0) {
                float s = (13 - ex->timer) * 0.24f;
                draw_3d_box(ex->x, ex->y, ex->z, s, s, s, 0xFF2299FF, 0xFF1155EE);
            }
        }
    }
    draw_tracers();
}

void draw_3d_menu_scene(int state, int team_sel, int class_sel, float rot, float anim) {
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
    sceGumPerspective(50.0f, 480.0f / 272.0f, 0.1f, 60.0f);
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
    ScePspFVector3 eye = { 0.0f, 1.35f, 3.6f };
    ScePspFVector3 center = { -0.55f, 1.05f, 0.0f };
    ScePspFVector3 up = { 0.0f, 1.0f, 0.0f };
    sceGumLookAt(&eye, &center, &up);
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();

    if (state == 0 || state == 1 || state == 2 || state == 6 || state == 7 || state == 8) {
        draw_3d_box(0.0f, -0.5f, -4.0f, 24.0f, 1.0f, 20.0f, 0xFF565E66, 0xFF3A4046);
        draw_3d_box(0.0f, 4.0f, -9.0f, 24.0f, 9.0f, 1.0f, 0xFF6B5342, 0xFF4A382B);
        draw_3d_box(-3.6f, 0.02f, -1.8f, 3.2f, 0.04f, 3.2f, COL_BLU, COL_DARK);
        draw_3d_box( 1.2f, 0.02f, -1.8f, 3.2f, 0.04f, 3.2f, COL_RED, COL_DARK);
        sceGumPushMatrix(); ScePspFVector3 p1 = { -3.6f, 0.04f, -1.8f }; sceGumTranslate(&p1); sceGumRotateY(0.35f);
        draw_character_model(5, 1, 0, anim * 0.4f, 1); sceGumPopMatrix();
        sceGumPushMatrix(); ScePspFVector3 p2 = { 1.2f, 0.04f, -1.8f }; sceGumTranslate(&p2); sceGumRotateY(-0.35f);
        draw_character_model(2, 2, 0, anim * 0.4f + 1.5f, 1); sceGumPopMatrix();
    } else if (state == 3) {
        draw_3d_box(0.0f, -0.5f, -3.0f, 22.0f, 1.0f, 16.0f, 0xFF5A5E62, 0xFF3E4246);
        draw_3d_box(-2.4f, 1.4f, -4.0f, 3.4f, 2.8f, 0.4f, (team_sel == 0) ? 0xFFD07030 : 0xFF6A4834, COL_DARK);
        draw_3d_box( 1.4f, 1.4f, -4.0f, 3.4f, 2.8f, 0.4f, (team_sel == 1) ? 0xFF3535D0 : 0xFF34346A, COL_DARK);
        sceGumPushMatrix(); ScePspFVector3 p1 = { -2.4f, 0.0f, -2.5f }; sceGumTranslate(&p1); sceGumRotateY(0.25f);
        draw_character_model(1, 1, 0, 0.0f, 1); sceGumPopMatrix();
        sceGumPushMatrix(); ScePspFVector3 p2 = { 1.4f, 0.0f, -2.5f }; sceGumTranslate(&p2); sceGumRotateY(-0.25f);
        draw_character_model(3, 2, 0, 0.0f, 1); sceGumPopMatrix();
    } else if (state == 4) {
        int disp_team = (team_sel == 1) ? 2 : 1;
        draw_3d_box(0.0f, -0.5f, -2.0f, 20.0f, 1.0f, 14.0f, 0xFF565E66, 0xFF3A4046);
        draw_3d_box(0.0f, 4.0f, -6.5f, 20.0f, 9.0f, 1.0f, (disp_team == 1) ? 0xFF8A5E42 : 0xFF42428A, COL_DARK);
        draw_3d_box(0.55f, 0.02f, 0.1f, 2.4f, 0.05f, 2.4f, (disp_team == 1) ? COL_BLU : COL_RED, COL_DARK);
        sceGumPushMatrix(); ScePspFVector3 cp = { 0.55f, 0.05f, 0.1f }; sceGumTranslate(&cp); sceGumRotateY(rot);
        draw_character_model(class_sel + 1, disp_team, 0, 0.0f, 1); sceGumPopMatrix();
    }
}

void draw_main_menu_ui(int state, int menu_sel, int map_sel, int* playtime_sec, int stat_scroll, int set_sel) {
    draw_panel(12, 12, 205, 58, COL_PANEL);
    draw_rect(12, 12, 6, 58, COL_ORANGE);
    draw_text_gu(26, 22, "TEAM FORTRESS 2", COL_CREAM, 2);
    draw_text_gu(26, 46, "PSP EDITION  |  3D ENGINE", COL_GRAY, 1);

    draw_tf_button(262, 12, 118, 26, "FIND A GAME", (state == 0 && menu_sel == 0), COL_GREEN);
    draw_tf_button(386, 12, 82, 26, "QUIT", (state == 0 && menu_sel == 1), 0xFF353588);

    draw_tf_button(12, 240, 124, 22, "LOADOUT", (state == 0 && menu_sel == 2), COL_PANEL);
    draw_tf_button(142, 240, 124, 22, "STATS", (state == 0 && menu_sel == 3), COL_PANEL);
    draw_tf_button(350, 240, 118, 22, "SETTINGS", (state == 0 && menu_sel == 4), COL_PANEL);

    if (state == 6) {
        draw_panel(262, 44, 206, 62, COL_PANEL);
        draw_text_gu(272, 50, "PLAY ONLINE / BOTS", COL_CREAM, 1);
        draw_tf_button(272, 68, 186, 28, "CASUAL", 1, COL_ORANGE);
    } else if (state == 7) {
        draw_panel(252, 44, 216, 102, COL_PANEL);
        draw_text_gu(262, 50, "CASUAL - GAME MODE", COL_CREAM, 1);
        draw_tf_button(262, 68, 196, 30, "CAPTURE THE FLAG", (menu_sel == 0), COL_GREEN);
        draw_tf_button(262, 104, 196, 30, "KING OF THE HILL (SOON)", (menu_sel == 1), 0xFF3A3633);
    } else if (state == 1) {
        draw_panel(236, 44, 232, 188, COL_PANEL);
        draw_text_gu(246, 50, "CAPTURE THE FLAG - MAP", COL_CREAM, 1);
        const char* mnames[5] = {
            "1. CTF_TURBINE",
            "2. CTF_2FORT",
            "3. CTF_2FORT_INVASION",
            "4. CTF_DOUBLECROSS",
            "5. CTF_SAWMILL (RAIN)"
        };
        for (int i = 0; i < 5; i++) {
            draw_tf_button(246, 68 + i * 27, 212, 23, AT(mnames, i), (map_sel == i), COL_PANEL2);
        }
        draw_text_gu(246, 208, "X: PLAY   O: BACK", COL_ORANGE, 1);
    } else if (state == 2) {
        draw_panel(70, 52, 340, 178, COL_PANEL);
        draw_text_gu(84, 62, "PLAYTIME STATISTICS (SAVED)", COL_CREAM, 1);
        const char* labels[10] = { "TOTAL TIME", "SCOUT", "SOLDIER", "PYRO", "DEMOMAN", "HEAVY", "ENGINEER", "MEDIC", "SNIPER", "SPY" };
        for (int i = 0; i < 5; i++) {
            int idx = stat_scroll + i;
            if (idx < 10) {
                int sec = AT(playtime_sec, idx);
                char line[48];
                snprintf(line, sizeof(line), "%-12s : %02dH %02dM %02dS", AT(labels, idx), sec / 3600, (sec % 3600) / 60, sec % 60);
                draw_rect(84, 82 + i * 24, 312, 20, COL_PANEL2);
                draw_text_gu(92, 88 + i * 24, line, (idx == 0) ? COL_ORANGE : COL_CREAM, 1);
            }
        }
        draw_text_gu(84, 210, "UP/DOWN: SCROLL   O: BACK", COL_GRAY, 1);
    } else if (state == 8) {
        draw_panel(70, 56, 340, 166, COL_PANEL);
        draw_text_gu(84, 66, "GAME SETTINGS (AUTO-SAVED)", COL_CREAM, 1);
        const char* diff_names[3] = { "EASY", "NORMAL", "HARD" };
        char b_diff[48], b_time[48];
        snprintf(b_diff, sizeof(b_diff), "BOT DIFFICULTY: < %s >", AT(diff_names, bot_difficulty));
        snprintf(b_time, sizeof(b_time), "INTERMISSION TIME: < %d SEC >", intermission_sec);
        draw_tf_button(84, 92, 312, 28, b_diff, (set_sel == 0), COL_PANEL2);
        draw_tf_button(84, 128, 312, 28, b_time, (set_sel == 1), COL_PANEL2);
        draw_tf_button(84, 164, 312, 28, "SAVE & BACK", (set_sel == 2), COL_GREEN);
    }
}

void draw_team_select_ui(int team_sel) {
    draw_panel(40, 26, 400, 220, COL_PANEL);
    draw_text_centered(40, 400, 38, "CHOOSE YOUR TEAM", COL_CREAM, 2);
    draw_tf_button(64, 78, 164, 118, "BLU TEAM", (team_sel == 0), COL_BLU);
    draw_tf_button(252, 78, 164, 118, "RED TEAM", (team_sel == 1), COL_RED);
    draw_text_centered(40, 400, 216, "LEFT/RIGHT: SELECT   X: CONFIRM   O: MENU", COL_GRAY, 1);
}

void draw_class_select_ui(int class_sel, int team_sel) {
    draw_panel(14, 16, 232, 240, COL_PANEL);
    draw_text_gu(24, 24, (team_sel == 1) ? "RED - SELECT CLASS" : "BLU - SELECT CLASS", (team_sel == 1) ? COL_RED : COL_BLU, 1);
    for (int i = 0; i < 9; i++) {
        char buf[32];
      snprintf(buf, sizeof(buf), "%d. %s", i + 1, get_class_name(i + 1));
draw_tf_button(22, 40 + i * 21, 216, 18, buf, (class_sel == i), COL_PANEL2);
}
draw_text_gu(24, 236, "X: DEPLOY   O: CHANGE TEAM", COL_GRAY, 1);
}
void draw_scoreboard_overlay(int p_team, int p_cls, int p_kills, int p_deaths, int p_score, int blu_caps, int red_caps, int match_timer, int is_intermission, int next_map_id) {
draw_panel(30, 18, 420, 236, 0xF21D1A18);
char hdr[64];
int m = match_timer / 3600;
int s = (match_timer / 60) % 60;
if (is_intermission) snprintf(hdr, sizeof(hdr), "NEXT MAP: %s IN %02dS", get_map_name(next_map_id), s);
else snprintf(hdr, sizeof(hdr), "BLU %d  -  %d RED   |   TIME %02d:%02d", blu_caps, red_caps, m, s);
draw_text_centered(30, 420, 26, hdr, COL_ORANGE, 1);
draw_rect(42, 42, 192, 16, COL_BLU);
draw_text_gu(48, 46, "BLU TEAM", COL_WHITE, 1);
draw_text_gu(176, 46, "K/D  PTS", COL_WHITE, 1);
draw_rect(246, 42, 192, 16, COL_RED);
draw_text_gu(252, 46, "RED TEAM", COL_WHITE, 1);
draw_text_gu(380, 46, "K/D  PTS", COL_WHITE, 1);
int row_b = 0, row_r = 0;
char line[48];
snprintf(line, sizeof(line), "YOU (%c) %d/%d %d", *(get_class_name(p_cls)), p_kills, p_deaths, p_score);
if (p_team == 1) {
draw_text_gu(46, 64 + row_b * 18, line, COL_ORANGE, 1); row_b++;
} else {
draw_text_gu(250, 64 + row_r * 18, line, COL_ORANGE, 1); row_r++;
}
if (bots) {
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = bots + i;
if (!b->active) continue;
snprintf(line, sizeof(line), "%-9.9s %d/%d %d", b->name, b->kills, b->deaths, b->score);
if (b->team == 1 && row_b < 7) {
draw_text_gu(46, 64 + row_b * 18, line, COL_CREAM, 1); row_b++;
} else if (b->team == 2 && row_r < 7) {
draw_text_gu(250, 64 + row_r * 18, line, COL_CREAM, 1); row_r++;
}
}
}
draw_rect(42, 206, 396, 1, COL_BORDER);
draw_text_gu(46, 212, "SERVER: TF2 PSP LOCAL SERVER", COL_GRAY, 1);
char map_line[48];
snprintf(map_line, sizeof(map_line), "MAP: %s", get_map_name(current_map));
draw_text_gu(46, 226, map_line, COL_CREAM, 1);
if (is_intermission) draw_text_gu(270, 226, "X: LOAD NEXT NOW", COL_GREEN, 1);
}
 int main(void) {
    SceCtrlData pad;
    unsigned int old_buttons = 0;
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    void* list = memalign(16, 512 * 1024);
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(512 * 272 * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(512 * 272 * 4 * 2), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    int* playtime_sec = (int*)malloc(10 * sizeof(int));
    for (int i = 0; i < 10; i++) AT(playtime_sec, i) = 0;
    load_playtime_stats(playtime_sec);

    int state = 0;
    int menu_sel = 0;
    int map_sel = 0;
    int team_sel = 0;
    int class_sel = 0;
    int stat_scroll = 0;
    int set_sel = 0;

    float px = spawn_blu_x, py = 0.0f, pz = spawn_blu_z, vy = 0.0f, yaw = spawn_blu_yaw, pitch = 0.0f;
    float bob = 0.0f, recoil = 0.0f, anim_time = 0.0f;
    float minigun_angle = 0.0f, stab_anim = 0.0f;
    float spec_cam_x = 0.0f, spec_cam_y = 2.0f, spec_cam_z = 0.0f;
    int spec_cam_init = 0;

    int player_team = 1, player_class = 1, player_hp = 125, player_max_hp = 125, player_alive = 1, respawn_timer = 0;
    int player_burn = 0, player_cloak = 0, player_uber = 0, sniper_zoom = 0;
    int p_kills = 0, p_deaths = 0, p_score = 0;
    int blu_caps = 0, red_caps = 0;
    int p_has_intel = 0;
    int clip = 6, max_clip = 6, fire_cd = 0, reload_timer = 0, metal = 200;
    int pda_open = 0, build_choice = 0;
    int p_sentry_active = 0, p_sentry_hp = 150, p_sentry_cd = 0;
    float p_sentry_x = 0.0f, p_sentry_y = 0.0f, p_sentry_z = 0.0f, p_sentry_yaw = 0.0f;
    int p_disp_active = 0, p_disp_hp = 100;
    float p_disp_x = 0.0f, p_disp_y = 0.0f, p_disp_z = 0.0f;

    int pause_open = 0, pause_sel = 0, show_scoreboard = 0;
    int kill_feed_timer = 0;
    char kill_feed_text[48] = {0};

    int match_timer = 18000;
    int is_intermission = 0;
    int next_map_id = 1;
    int frame_tick = 0;
    int spec_idx = 0;

    int running = 1;
    while (running) {
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~old_buttons;
        old_buttons = pad.Buttons;
        anim_time += 0.03f;
        frame_tick++;
        if (stab_anim > 0.0f) {
            stab_anim -= 0.08f;
            if (stab_anim < 0.0f) stab_anim = 0.0f;
        }

        if (state == 5) {
            if (frame_tick % 60 == 0) {
                AT(playtime_sec, 0) += 1;
                if (player_class >= 1 && player_class <= 9) AT(playtime_sec, player_class) += 1;
                if (AT(playtime_sec, 0) % 15 == 0) save_playtime_stats(playtime_sec);
            }
            if (kill_feed_timer > 0) kill_feed_timer--;
            if (setup_timer > 0) setup_timer--;

            if (intel_blu_drop_timer > 0) {
                intel_blu_drop_timer--;
                if (intel_blu_drop_timer == 0) reset_intel_home(1);
            }
            if (intel_red_drop_timer > 0) {
                intel_red_drop_timer--;
                if (intel_red_drop_timer == 0) reset_intel_home(2);
            }

            if (match_timer > 0) {
                match_timer--;
                if (match_timer == 0) {
                    if (!is_intermission) {
                        is_intermission = 1;
                        match_timer = intermission_sec * 60;
                        next_map_id = (current_map + 1) % 5;
                    } else {
                        is_intermission = 0;
                        match_timer = 18000;
                        current_map = next_map_id;
                        blu_caps = 0; red_caps = 0;
                        p_has_intel = 0; p_sentry_active = 0; p_disp_active = 0; pda_open = 0;
                        build_selected_map(current_map);
                        setup_match_bots(player_team);
                        setup_timer = 300;
                        px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
                        pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
                        yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
                        py = 0.0f; vy = 0.0f; player_alive = 1; player_hp = player_max_hp; clip = max_clip; metal = 200;
                    }
                }
            }
            if (is_intermission && (pressed & PSP_CTRL_CROSS)) {
                match_timer = 1;
            }
        }

        if (state == 0) {
            if (pressed & PSP_CTRL_LEFT)  { menu_sel = (menu_sel + 4) % 5; }
            if (pressed & PSP_CTRL_RIGHT) { menu_sel = (menu_sel + 1) % 5; }
            if (pressed & PSP_CTRL_UP)    { menu_sel = (menu_sel >= 2) ? 0 : 2; }
            if (pressed & PSP_CTRL_DOWN)  { menu_sel = (menu_sel < 2) ? 2 : 0; }
            if (pressed & PSP_CTRL_CROSS) {
                if (menu_sel == 0) { state = 6; }
                else if (menu_sel == 1) { save_playtime_stats(playtime_sec); running = 0; }
                else if (menu_sel == 2) { team_sel = 0; state = 4; }
                else if (menu_sel == 3) { stat_scroll = 0; state = 2; }
                else if (menu_sel == 4) { set_sel = 0; state = 8; }
            }
        } else if (state == 6) {
            if (pressed & PSP_CTRL_CROSS)  { menu_sel = 0; state = 7; }
            if (pressed & PSP_CTRL_CIRCLE) { menu_sel = 0; state = 0; }
        } else if (state == 7) {
            if (pressed & PSP_CTRL_UP)   menu_sel = 0;
            if (pressed & PSP_CTRL_DOWN) menu_sel = 1;
            if (pressed & PSP_CTRL_CROSS) {
                if (menu_sel == 0) { map_sel = 0; state = 1; }
            }
            if (pressed & PSP_CTRL_CIRCLE) { menu_sel = 0; state = 6; }
        } else if (state == 1) {
            if (pressed & PSP_CTRL_UP)     map_sel = (map_sel + 4) % 5;
            if (pressed & PSP_CTRL_DOWN)   map_sel = (map_sel + 1) % 5;
            if (pressed & PSP_CTRL_CIRCLE) { menu_sel = 0; state = 7; }
            if (pressed & PSP_CTRL_CROSS) {
                current_map = map_sel;
                build_selected_map(current_map);
                team_sel = 0;
                state = 3;
            }
        } else if (state == 2) {
            if (pressed & PSP_CTRL_UP)     { if (stat_scroll > 0) stat_scroll--; }
            if (pressed & PSP_CTRL_DOWN)   { if (stat_scroll < 5) stat_scroll++; }
            if (pressed & PSP_CTRL_CIRCLE) state = 0;
        } else if (state == 8) {
            if (pressed & PSP_CTRL_UP)   set_sel = (set_sel + 2) % 3;
            if (pressed & PSP_CTRL_DOWN) set_sel = (set_sel + 1) % 3;
            if (set_sel == 0) {
                if (pressed & PSP_CTRL_LEFT)  { bot_difficulty = (bot_difficulty + 2) % 3; save_playtime_stats(playtime_sec); }
                if (pressed & PSP_CTRL_RIGHT) { bot_difficulty = (bot_difficulty + 1) % 3; save_playtime_stats(playtime_sec); }
            } else if (set_sel == 1) {
                if (pressed & PSP_CTRL_LEFT)  { intermission_sec -= 15; if (intermission_sec < 15) intermission_sec = 60; save_playtime_stats(playtime_sec); }
                if (pressed & PSP_CTRL_RIGHT) { intermission_sec += 15; if (intermission_sec > 60) intermission_sec = 15; save_playtime_stats(playtime_sec); }
            }
            if ((pressed & PSP_CTRL_CIRCLE) || (set_sel == 2 && (pressed & PSP_CTRL_CROSS))) {
                save_playtime_stats(playtime_sec);
                state = 0;
            }
        } else if (state == 3) {
            if (pressed & PSP_CTRL_LEFT)   team_sel = 0;
            if (pressed & PSP_CTRL_RIGHT)  team_sel = 1;
            if (pressed & PSP_CTRL_CIRCLE) state = 1;
            if (pressed & PSP_CTRL_CROSS) {
                player_team = (team_sel == 0) ? 1 : 2;
                class_sel = 0;
                state = 4;
            }
        } else if (state == 4) {
            if (pressed & PSP_CTRL_UP)   class_sel = (class_sel + 8) % 9;
            if (pressed & PSP_CTRL_DOWN) class_sel = (class_sel + 1) % 9;
            if (pressed & PSP_CTRL_CIRCLE) {
                if (!bots) state = 0;
                else state = 3;
            }
            if (pressed & PSP_CTRL_CROSS) {
                if (!bots) {
                    save_playtime_stats(playtime_sec);
                    state = 0;
                } else {
                    player_class = class_sel + 1;
                    player_max_hp = get_class_max_hp(player_class);
                    player_hp = player_max_hp;
                    max_clip = get_class_max_clip(player_class);
                    clip = max_clip;
                    metal = 200; pda_open = 0; build_choice = 0;
                    p_sentry_active = 0; p_disp_active = 0;
                    player_burn = 0; player_cloak = 0; player_uber = 0; sniper_zoom = 0;
                    player_alive = 1; p_has_intel = 0; spec_cam_init = 0;
                    p_kills = 0; p_deaths = 0; p_score = 0;
                    blu_caps = 0; red_caps = 0;
                    match_timer = 18000; is_intermission = 0;
                    build_selected_map(current_map);
                    setup_match_bots(player_team);
                    setup_timer = 300;
                    px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
                    pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
                    yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = 0.0f; vy = 0.0f; pitch = 0.0f;
pause_open = 0;
state = 5;
}
}
} else if (state == 5) {
show_scoreboard = (pad.Buttons & PSP_CTRL_SELECT) ? 1 : 0;
if (pressed & PSP_CTRL_START) {
pause_open = !pause_open;
pause_sel = 0;
}
if (pause_open) {
if (pressed & PSP_CTRL_UP)   pause_sel = (pause_sel + 3) % 4;
if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 4;
if (pressed & PSP_CTRL_CROSS) {
if (pause_sel == 0) pause_open = 0;
else if (pause_sel == 1) { pause_open = 0; state = 4; }
else if (pause_sel == 2) { pause_open = 0; state = 3; }
else if (pause_sel == 3) { pause_open = 0; save_playtime_stats(playtime_sec); state = 0; }
}
} else if (!is_intermission) {
if (pressed & PSP_CTRL_LEFT) {
if (player_class == 6 && pda_open) build_choice = (build_choice + 1) % 2;
else if (!player_alive) spec_idx = (spec_idx + MAX_BOTS - 1) % MAX_BOTS;
else {
player_class = (player_class == 1) ? 9 : (player_class - 1);
player_max_hp = get_class_max_hp(player_class);
if (player_hp > player_max_hp) player_hp = player_max_hp;
max_clip = get_class_max_clip(player_class);
clip = max_clip; reload_timer = 0; pda_open = 0; sniper_zoom = 0; player_cloak = 0;
}
}
if (pressed & PSP_CTRL_RIGHT) {
if (player_class == 6 && pda_open) build_choice = (build_choice + 1) % 2;
else if (!player_alive) spec_idx = (spec_idx + 1) % MAX_BOTS;
else {
player_class = (player_class % 9) + 1;
player_max_hp = get_class_max_hp(player_class);
if (player_hp > player_max_hp) player_hp = player_max_hp;
max_clip = get_class_max_clip(player_class);
clip = max_clip; reload_timer = 0; pda_open = 0; sniper_zoom = 0; player_cloak = 0;
}
}
if (player_alive) {
spec_cam_init = 0;
if (current_map == 4) {
if (py < 0.7f && fabsf(pz) < 3.1f && (fabsf(px + 3.2f) < 0.85f || fabsf(px - 3.2f) < 0.85f)) {
player_hp = 0; player_alive = 0; respawn_timer = 240; p_deaths++;
if (p_has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, px, py, pz); p_has_intel = 0; }
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "SAWMILL BLADE KILLED YOU");
}
}
if (player_burn > 0) {
player_burn--;
if (player_burn % 30 == 0 && !player_uber) {
player_hp -= 4;
if (player_hp <= 0) {
player_hp = 0; player_alive = 0; respawn_timer = 240; p_deaths++;
if (p_has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, px, py, pz); p_has_intel = 0; }
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "AFTERBURN KILLED YOU");
}
}
}
if (player_uber > 0) player_uber--;
if (player_cloak > 0) {
player_cloak--;
if (bots) {
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != player_team) {
if (dist_2d(eb->x - px, eb->z - pz) < 1.15f && fabsf(eb->y - py) < 1.6f) {
player_cloak = 0;
break;
}
}
}
}
}
if (pressed & PSP_CTRL_LTRIGGER) {
if (player_class == 6) pda_open = !pda_open;
else if (player_class == 8) sniper_zoom = !sniper_zoom;
else if (player_class == 9) {
if (player_cloak > 0) player_cloak = 0;
else if (!p_has_intel) player_cloak = 360;
}
}
float turn_sens = (player_class == 8 && sniper_zoom) ? 0.018f : 0.048f;
if (pad.Buttons & PSP_CTRL_SQUARE)   yaw += turn_sens;
if (pad.Buttons & PSP_CTRL_CIRCLE)   yaw -= turn_sens;
if (pad.Buttons & PSP_CTRL_TRIANGLE) pitch += turn_sens * 0.72f;
if (pad.Buttons & PSP_CTRL_CROSS)    pitch -= turn_sens * 0.72f;
if (pitch > 1.15f) pitch = 1.15f;
if (pitch < -1.15f) pitch = -1.15f;
float ax = ((float)pad.Lx - 128.0f) / 128.0f;
float ay = ((float)pad.Ly - 128.0f) / 128.0f;
if (fabsf(ax) < 0.18f) ax = 0.0f;
if (fabsf(ay) < 0.18f) ay = 0.0f;
if (pad.Buttons & PSP_CTRL_UP)   ay = -1.0f;
if (pad.Buttons & PSP_CTRL_DOWN) ay = 1.0f;
int heavy_spin = (player_class == 5 && (pad.Buttons & (PSP_CTRL_RTRIGGER | PSP_CTRL_LTRIGGER)));
if (heavy_spin) minigun_angle += 0.35f;
float spd = get_class_speed(player_class);
if (heavy_spin) spd *= 0.45f;
if (player_class == 8 && sniper_zoom) spd *= 0.35f;
float fx = -sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = -sinf(yaw);
float mvx = (fx * (-ay) + rx * ax) * spd;
float mvz = (fz * (-ay) + rz * ax) * spd;
if (!check_collision_team(px + mvx, py, pz, 0.38f, 1.7f, player_team)) px += mvx;
if (!check_collision_team(px, py, pz + mvz, 0.38f, 1.7f, player_team)) pz += mvz;
if (fabsf(ax) > 0.0f || fabsf(ay) > 0.0f) bob += 0.22f;
float flr = get_floor_height_team(px, py, pz, 0.35f, player_team);
if ((pressed & PSP_CTRL_DOWN) && py <= flr + 0.05f && ay == 0.0f) vy = 0.22f;
vy -= 0.013f;
py += vy;
flr = get_floor_height_team(px, py, pz, 0.35f, player_team);
if (py <= flr) { py = flr; vy = 0.0f; }
if (py < -12.0f) {
player_hp = 0; player_alive = 0; respawn_timer = 240; p_deaths++;
if (p_has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, px, 0.0f, pz); p_has_intel = 0; }
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU FELL TO A CLUMSY DEATH");
}
if (reload_timer > 0) { reload_timer--; if (reload_timer == 0) clip = max_clip; }
if (fire_cd > 0) fire_cd--;
if (recoil > 0.0f) recoil *= 0.80f;
if (p_disp_active && p_disp_hp > 0) {
if (dist_2d(px - p_disp_x, pz - p_disp_z) < 2.6f && fabsf(py - p_disp_y) < 1.8f) {
if (player_hp < player_max_hp && (frame_tick % 15 == 0)) player_hp += 2;
if (player_hp > player_max_hp) player_hp = player_max_hp;
if (clip < max_clip) clip = max_clip;
if (metal < 200 && (frame_tick % 10 == 0)) metal += 2;
}
if (bots) {
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ab = bots + a;
if (ab->active && ab->dead_timer == 0 && ab->team == player_team) {
if (dist_2d(ab->x - p_disp_x, ab->z - p_disp_z) < 2.6f && fabsf(ab->y - p_disp_y) < 1.8f) {
if (ab->hp < ab->max_hp && (frame_tick % 15 == 0)) ab->hp += 3;
if (ab->hp > ab->max_hp) ab->hp = ab->max_hp;
if (ab->ammo < ab->max_ammo) ab->ammo = ab->max_ammo;
}
}
}
}
}
if (p_sentry_active && p_sentry_hp > 0 && bots) {
if (p_sentry_cd > 0) p_sentry_cd--;
int st_idx = -1;
float st_best = 18.0f;
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != player_team && eb->cloak_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team)) {
float d = dist_2d(eb->x - p_sentry_x, eb->z - p_sentry_z);
if (d < st_best && has_line_of_sight(p_sentry_x, p_sentry_y + 0.8f, p_sentry_z, eb->x, eb->y + 1.1f, eb->z)) {
st_best = d; st_idx = e;
}
}
}
if (st_idx >= 0) {
Bot* eb = bots + st_idx;
p_sentry_yaw = atan2f(eb->x - p_sentry_x, eb->z - p_sentry_z);
if (p_sentry_cd == 0) {
p_sentry_cd = 9;
spawn_tracer(p_sentry_x, p_sentry_y + 0.72f, p_sentry_z, eb->x, eb->y + 1.1f, eb->z, 0xFF33D6FF, 4);
damage_bot_idx(st_idx, 12, -1, &p_kills, &p_score, 0, &kill_feed_timer, kill_feed_text, "YOUR SENTRY");
}
} else {
p_sentry_yaw += 0.025f;
}
}
int trigger = (player_class == 3 || player_class == 5 || player_class == 7) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
if (trigger) {
if (player_class == 6 && pda_open) {
float bx = px + fx * 1.6f, bz = pz + fz * 1.6f;
if (!check_collision_team(bx, py, bz, 0.45f, 1.2f, player_team)) {
if (build_choice == 0 && metal >= 130) {
metal -= 130;
p_sentry_active = 1; p_sentry_hp = 150;
p_sentry_x = bx; p_sentry_y = py; p_sentry_z = bz; p_sentry_yaw = yaw + 3.14159f;
pda_open = 0;
} else if (build_choice == 1 && metal >= 100) {
metal -= 100;
p_disp_active = 1; p_disp_hp = 100;
p_disp_x = bx; p_disp_y = py; p_disp_z = bz;
pda_open = 0;
}
}
} else if (fire_cd == 0 && reload_timer == 0) {
if (clip <= 0) {
reload_timer = 45;
} else {
clip--;
player_cloak = 0;
recoil = 0.35f;
if (player_class == 9) stab_anim = 1.0f;
fire_cd = (player_class == 3 || player_class == 5 || player_class == 7) ? 6 : ((player_class == 1 || player_class == 6) ? 24 : ((player_class == 8) ? 50 : 38));
float dx = fx * cosf(pitch), dy = sinf(pitch), dz = fz * cosf(pitch);
if (player_class == 2) {
spawn_rocket(px + dx * 0.6f, py + 1.35f, pz + dz * 0.6f, dx * 0.35f, dy * 0.35f, dz * 0.35f, player_team, 0);
} else if (player_class == 4) {
spawn_rocket(px + dx * 0.6f, py + 1.35f, pz + dz * 0.6f, dx * 0.28f, dy * 0.28f + 0.10f, dz * 0.28f, player_team, 1);
} else if (player_class == 7 && bots) {
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ab = bots + a;
if (ab->active && ab->dead_timer == 0 && ab->team == player_team && dist_2d(ab->x - px, ab->z - pz) < 8.5f) {
if (ab->hp < ab->max_hp) ab->hp += 6;
if (ab->hp > ab->max_hp) ab->hp = ab->max_hp;
spawn_tracer(px, py + 1.25f, pz, ab->x, ab->y + 1.1f, ab->z, (player_team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 4);
break;
}
}
} else if (bots) {
float max_rng = (player_class == 3) ? 7.5f : ((player_class == 9) ? 2.4f : 34.0f);
float best_t = max_rng;
int hit_bot = -1, hit_sentry = 0, hit_disp = 0;
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->active && bt->dead_timer == 0 && bt->team != player_team && !is_in_spawn_zone(bt->x, bt->z, bt->team)) {
float vx = bt->x - px, vy2 = (bt->y + 1.1f) - (py + 1.4f), vz = bt->z - pz;
float proj = vx * dx + vy2 * dy + vz * dz;
if (proj > 0.2f && proj < best_t) {
float perp = sqrtf(vx * vx + vy2 * vy2 + vz * vz - proj * proj);
if (perp < 0.65f && has_line_of_sight(px, py + 1.4f, pz, bt->x, bt->y + 1.1f, bt->z)) {
best_t = proj; hit_bot = b; hit_sentry = 0; hit_disp = 0;
}
}
}
if (bt->active && bt->team != player_team && bt->sentry_active && bt->sentry_hp > 0) {
float vx = bt->sentry_x - px, vy2 = (bt->sentry_y + 0.7f) - (py + 1.4f), vz = bt->sentry_z - pz;
float proj = vx * dx + vy2 * dy + vz * dz;
if (proj > 0.2f && proj < best_t) {
float perp = sqrtf(vx * vx + vy2 * vy2 + vz * vz - proj * proj);
if (perp < 0.75f && has_line_of_sight(px, py + 1.4f, pz, bt->sentry_x, bt->sentry_y + 0.7f, bt->sentry_z)) {
best_t = proj; hit_bot = b; hit_sentry = 1; hit_disp = 0;
}
}
}
if (bt->active && bt->team != player_team && bt->disp_active && bt->disp_hp > 0) {
float vx = bt->disp_x - px, vy2 = (bt->disp_y + 0.7f) - (py + 1.4f), vz = bt->disp_z - pz;
float proj = vx * dx + vy2 * dy + vz * dz;
if (proj > 0.2f && proj < best_t) {
float perp = sqrtf(vx * vx + vy2 * vy2 + vz * vz - proj * proj);
if (perp < 0.75f && has_line_of_sight(px, py + 1.4f, pz, bt->disp_x, bt->disp_y + 0.7f, bt->disp_z)) {
best_t = proj; hit_bot = b; hit_sentry = 0; hit_disp = 1;
}
}
}
}
unsigned int tcol = (player_class == 3) ? 0xFF2288FF : ((player_team == 1) ? 0xFFFFCC44 : 0xFF4466FF);
spawn_tracer(px + rx * 0.2f, py + 1.32f, pz + rz * 0.2f, px + dx * best_t, py + 1.4f + dy * best_t, pz + dz * best_t, tcol, 5);
if (hit_bot >= 0) {
int dmg = (player_class == 1 || player_class == 6) ? 42 : ((player_class == 5) ? 14 : ((player_class == 3) ? 11 : ((player_class == 8) ? (sniper_zoom ? 100 : 50) : 45)));
if (player_class == 9 && !hit_sentry && !hit_disp && is_backstab(px, pz, (bots + hit_bot)->x, (bots + hit_bot)->z, (bots + hit_bot)->yaw)) {
dmg = 350;
}
if (hit_sentry) {
(bots + hit_bot)->sentry_hp -= dmg;
spawn_dmg_popup((bots + hit_bot)->sentry_x, (bots + hit_bot)->sentry_y + 1.2f, (bots + hit_bot)->sentry_z, dmg);
if ((bots + hit_bot)->sentry_hp <= 0) {
(bots + hit_bot)->sentry_active = 0; p_score += 2;
}
} else if (hit_disp) {
(bots + hit_bot)->disp_hp -= dmg;
spawn_dmg_popup((bots + hit_bot)->disp_x, (bots + hit_bot)->disp_y + 1.2f, (bots + hit_bot)->disp_z, dmg);
if ((bots + hit_bot)->disp_hp <= 0) {
(bots + hit_bot)->disp_active = 0; p_score += 2;
}
} else {
damage_bot_idx(hit_bot, dmg, -1, &p_kills, &p_score, (player_class == 3), &kill_feed_timer, kill_feed_text, "YOU");
}
}
}
}
}
}
if (lockers) {
for (int l = 0; l < 2; l++) {
Locker* lk = lockers + l;
if (lk->cd > 0) lk->cd--;
if (lk->team == player_team && lk->cd == 0 && dist_2d(px - lk->x, pz - lk->z) < 2.2f) {
player_hp = player_max_hp; player_burn = 0; clip = max_clip; metal = 200; lk->cd = 90;
}
}
}
if (ammo_boxes && health_boxes) {
for (int p = 0; p < 6; p++) {
PickupBox* ab = ammo_boxes + p;
if (ab->timer > 0) ab->timer--;
else if (dist_2d(px - ab->x, pz - ab->z) < 1.3f && fabsf(py - ab->y) < 1.5f) {
clip = max_clip; metal = 200; ab->timer = 600;
}
PickupBox* hb = health_boxes + p;
if (hb->timer > 0) hb->timer--;
else if (dist_2d(px - hb->x, pz - hb->z) < 1.3f && fabsf(py - hb->y) < 1.5f && (player_hp < player_max_hp || player_burn > 0)) {
player_hp += player_max_hp / 2;
if (player_hp > player_max_hp) player_hp = player_max_hp;
player_burn = 0; hb->timer = 600;
}
}
}
float ei_x = (player_team == 1) ? intel_red_x : intel_blu_x;
float ei_z = (player_team == 1) ? intel_red_z : intel_blu_z;
float hi_x = (player_team == 1) ? intel_blu_home_x : intel_red_home_x;
float hi_z = (player_team == 1) ? intel_blu_home_z : intel_red_home_z;
int bot_has_e = 0;
if (bots) {
for (int a = 0; a < MAX_BOTS; a++) {
if ((bots + a)->active && (bots + a)->dead_timer == 0 && (bots + a)->team == player_team && (bots + a)->has_intel) bot_has_e = 1;
}
}
if (!p_has_intel && !bot_has_e && player_cloak == 0 && dist_2d(px - ei_x, pz - ei_z) < 1.8f) {
p_has_intel = 1;
if (player_team == 1) intel_red_drop_timer = 0;
else intel_blu_drop_timer = 0;
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU TOOK THE INTELLIGENCE!");
} else if (p_has_intel && dist_2d(px - hi_x, pz - hi_z) < 2.2f) {
p_has_intel = 0; p_score += 10;
reset_intel_home((player_team == 1) ? 2 : 1);
if (player_team == 1) blu_caps++; else red_caps++;
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU CAPTURED THE INTELLIGENCE!");
}
} else {
if (respawn_timer > 0) respawn_timer--;
if (respawn_timer == 0) {
player_alive = 1; player_hp = player_max_hp; clip = max_clip; metal = 200;
player_burn = 0; player_cloak = 0; sniper_zoom = 0; pda_open = 0; spec_cam_init = 0;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = 0.0f; vy = 0.0f;
}
}
if (rockets) {
for (int r = 0; r < MAX_ROCKETS; r++) {
Rocket* rk = rockets + r;
if (!rk->active) continue;
rk->fuse--;
if (rk->kind == 1) rk->vy -= 0.011f;
rk->x += rk->vx; rk->y += rk->vy; rk->z += rk->vz;
int hit = (rk->fuse <= 0 || is_point_blocked(rk->x, rk->y, rk->z) || rk->y <= -0.5f);
if (bots) {
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->active && bt->dead_timer == 0 && bt->team != rk->team) {
if (dist_2d(bt->x - rk->x, bt->z - rk->z) < 1.1f && fabsf(bt->y + 1.0f - rk->y) < 1.5f) hit = 1;
}
}
}
if (player_alive && player_team != rk->team && dist_2d(px - rk->x, pz - rk->z) < 1.1f && fabsf(py + 1.0f - rk->y) < 1.5f) hit = 1;
if (hit) {
rk->active = 0;
spawn_explosion(rk->x, rk->y, rk->z);
if (bots) {
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->active && bt->dead_timer == 0 && bt->team != rk->team) {
float d = dist_2d(bt->x - rk->x, bt->z - rk->z);
if (d < 3.4f) damage_bot_idx(b, (int)((3.4f - d) * 28.0f), (rk->team == player_team) ? -1 : -2, &p_kills, &p_score, 0, &kill_feed_timer, kill_feed_text, (rk->team == player_team) ? "YOU" : "ENEMY");
}
}
}
if (player_alive && player_team != rk->team && !player_uber) {
float d = dist_2d(px - rk->x, pz - rk->z);
if (d < 3.4f) {
player_hp -= (int)((3.4f - d) * 24.0f);
if (player_hp <= 0) {
player_hp = 0; player_alive = 0; respawn_timer = 240; p_deaths++;
if (p_has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, px, py, pz); p_has_intel = 0; }
}
}
}
}
}
}
if (explosions) { for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) AT(explosions, e).timer--; }
if (tracers) { for (int t = 0; t < MAX_TRACERS; t++) if (AT(tracers, t).timer > 0) AT(tracers, t).timer--; }
if (dmg_popups) {
for (int d = 0; d < MAX_DMG_POPUPS; d++) {
if (AT(dmg_popups, d).timer > 0) {
AT(dmg_popups, d).timer--;
AT(dmg_popups, d).y += 0.015f;
}
}
}
update_bots_ai(&px, &py, &pz, player_team, player_class, &player_hp, player_max_hp, &player_alive, &respawn_timer, &p_has_intel, &player_burn, player_cloak, player_uber, &blu_caps, &red_caps, &p_deaths, &kill_feed_timer, kill_feed_text, "YOU");
}
}
sceGuStart(GU_DIRECT, list);
unsigned int clear_c = (current_map == 1) ? 0xFF8EC5F5 : ((current_map == 2) ? 0xFF3A1838 : ((current_map == 3) ? 0xFF1A100C : ((current_map == 4) ? 0xFF282422 : 0xFF201D1B)));
sceGuClearColor(clear_c);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
if (state != 5) {
draw_3d_menu_scene(state, team_sel, class_sel, anim_time * 0.9f, anim_time);
draw_main_menu_ui(state, menu_sel, map_sel, playtime_sec, stat_scroll, set_sel);
if (state == 3) draw_team_select_ui(team_sel);
else if (state == 4) draw_class_select_ui(class_sel, team_sel);
} else {
float cam_x = px, cam_y = py + 1.55f + sinf(bob * 2.0f) * 0.03f, cam_z = pz;
float cam_yaw = yaw, cam_pitch = pitch;
const char* spec_name = NULL;
if (!player_alive && bots) {
int found = -1;
for (int k = 0; k < MAX_BOTS; k++) {
int idx = (spec_idx + k) % MAX_BOTS;
if ((bots + idx)->active && (bots + idx)->dead_timer == 0 && (bots + idx)->team == player_team) {
found = idx; break;
}
}
if (found < 0) {
for (int k = 0; k < MAX_BOTS; k++) {
int idx = (spec_idx + k) % MAX_BOTS;
if ((bots + idx)->active && (bots + idx)->dead_timer == 0) {
found = idx; break;
}
}
}
if (found >= 0) {
Bot* sb = bots + found;
spec_name = sb->name;
float goal_cx = sb->x + sinf(sb->yaw) * 2.6f;
float goal_cy = sb->y + 2.15f;
float goal_cz = sb->z + cosf(sb->yaw) * 2.6f;
if (!spec_cam_init) {
spec_cam_x = goal_cx; spec_cam_y = goal_cy; spec_cam_z = goal_cz;
spec_cam_init = 1;
} else {
spec_cam_x += (goal_cx - spec_cam_x) * 0.14f;
spec_cam_y += (goal_cy - spec_cam_y) * 0.14f;
spec_cam_z += (goal_cz - spec_cam_z) * 0.14f;
}
cam_x = spec_cam_x; cam_y = spec_cam_y; cam_z = spec_cam_z;
cam_yaw = sb->yaw; cam_pitch = -0.18f;
}
}
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
float fov = (player_alive && player_class == 8 && sniper_zoom) ? 22.0f : 65.0f;
sceGumPerspective(fov, 480.0f / 272.0f, 0.30f, 80.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-cam_pitch);
sceGumRotateY(-cam_yaw);
ScePspFVector3 tr = { -cam_x, -cam_y, -cam_z };
sceGumTranslate(&tr);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
draw_skybox(current_map, cam_x, cam_y, cam_z, anim_time);
if (map_boxes) {
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team != 0 && setup_timer == 0) continue;
draw_3d_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
}
if (current_map == 4) {
draw_sawblade(-3.2f, 0.72f, 0.0f, anim_time * 12.0f);
draw_sawblade( 3.2f, 0.72f, 0.0f, -anim_time * 12.0f);
draw_rain(cam_x, cam_y, cam_z, frame_tick);
}
if (p_sentry_active && p_sentry_hp > 0) {
draw_sentry(p_sentry_x, p_sentry_y, p_sentry_z, player_team, p_sentry_yaw, (p_sentry_cd > 5), 0);
}
if (p_disp_active && p_disp_hp > 0) {
draw_dispenser(p_disp_x, p_disp_y, p_disp_z, player_team, yaw, 0);
}
if (player_alive && player_class == 6 && pda_open) {
float gx = px - sinf(yaw) * 1.6f, gz = pz - cosf(yaw) * 1.6f;
if (build_choice == 0) draw_sentry(gx, py, gz, player_team, yaw + 3.14159f, 0, 1);
else draw_dispenser(gx, py, gz, player_team, yaw, 1);
}
render_bots_and_props(anim_time);
if (player_alive) {
sceGuClear(GU_DEPTH_BUFFER_BIT);
draw_viewmodel(player_class, player_team, bob, recoil, reload_timer, pda_open, build_choice, (player_cloak > 0), sniper_zoom, minigun_angle, stab_anim);
}
if (dmg_popups) {
for (int d = 0; d < MAX_DMG_POPUPS; d++) {
DmgPopup* dp = dmg_popups + d;
if (dp->timer > 0) {
int sx = 0, sy = 0;
if (project_to_screen(dp->x, dp->y, dp->z, cam_x, cam_y, cam_z, cam_yaw, cam_pitch, &sx, &sy)) {
char dbuf[16];
snprintf(dbuf, sizeof(dbuf), "-%d", dp->dmg);
draw_text_gu(sx - 10, sy - 6, dbuf, 0xFF2233FF, 1);
}
}
}
}
if (player_alive && player_class == 8 && sniper_zoom) {
draw_rect(0, 0, 130, 272, 0xEE0B0B0B);
draw_rect(350, 0, 130, 272, 0xEE0B0B0B);
draw_rect(130, 0, 220, 26, 0xEE0B0B0B);
draw_rect(130, 246, 220, 26, 0xEE0B0B0B);
draw_box_outline(130, 26, 220, 220, COL_BORDER);
draw_rect(130, 136, 220, 1, 0x882222FF);
draw_rect(240, 26, 1, 220, 0x882222FF);
draw_text_gu(138, 32, "2X DAMAGE SCOPE", COL_ORANGE, 1);
} else {
draw_rect(236, 135, 9, 2, COL_WHITE);
draw_rect(239, 132, 2, 9, COL_WHITE);
}
if (player_burn > 0) {
draw_rect(0, 0, 480, 6, 0x881155FF);
draw_rect(0, 266, 480, 6, 0x881155FF);
}
if (player_cloak > 0) draw_rect(0, 0, 480, 272, 0x22663311);
if (player_uber > 0)  draw_rect(0, 0, 480, 272, 0x2233BBFF);
if (setup_timer > 0) {
char sbuf[32];
snprintf(sbuf, sizeof(sbuf), "SETUP: %d SEC", (setup_timer / 60) + 1);
draw_panel(176, 34, 128, 18, COL_PANEL);
draw_text_centered(176, 128, 39, sbuf, COL_ORANGE, 1);
}
if (kill_feed_timer > 0) {
draw_panel(188, 8, 284, 16, COL_PANEL);
draw_text_gu(194, 12, kill_feed_text, COL_CREAM, 1);
}
char top_hud[48];
snprintf(top_hud, sizeof(top_hud), "BLU %d : %d RED | %02d:%02d", blu_caps, red_caps, match_timer / 3600, (match_timer / 60) % 60);
draw_panel(10, 8, 172, 16, COL_PANEL);
draw_text_gu(16, 12, top_hud, COL_CREAM, 1);
if (p_has_intel) {
draw_panel(160, 238, 160, 18, COL_ORANGE);
draw_text_centered(160, 160, 243, "CARRYING INTELLIGENCE!", COL_WHITE, 1);
} else if (intel_blu_drop_timer > 0 || intel_red_drop_timer > 0) {
char ibuf[40];
int dt = (intel_blu_drop_timer > intel_red_drop_timer) ? intel_blu_drop_timer : intel_red_drop_timer;
snprintf(ibuf, sizeof(ibuf), "DROPPED INTEL: %dS", (dt / 60) + 1);
draw_panel(168, 238, 144, 18, COL_PANEL);
draw_text_centered(168, 144, 243, ibuf, COL_CREAM, 1);
}
if (player_class == 6 && pda_open) {
draw_panel(110, 198, 260, 34, COL_PANEL);
draw_text_centered(110, 260, 204, (build_choice == 0) ? "< [1] SENTRY (130 METAL) >" : "< [2] DISPENSER (100 METAL) >", COL_ORANGE, 1);
draw_text_centered(110, 260, 218, "LEFT/RIGHT: SWITCH   R: BUILD", COL_CREAM, 1);
}
if (!player_alive) {
draw_panel(115, 224, 250, 36, COL_PANEL);
char dbuf[48], sbuf[48];
snprintf(dbuf, sizeof(dbuf), "RESPAWN IN %d SEC", (respawn_timer / 60) + 1);
snprintf(sbuf, sizeof(sbuf), "SPECTATING: %s (< / >)", spec_name ? spec_name : "TEAM");
draw_text_centered(115, 250, 230, dbuf, COL_ORANGE, 1);
draw_text_centered(115, 250, 244, sbuf, COL_CREAM, 1);
}
draw_panel(10, 224, 134, 40, COL_PANEL);
draw_rect(10, 224, 5, 40, (player_team == 1) ? COL_BLU : COL_RED);
char hbuf[32];
snprintf(hbuf, sizeof(hbuf), "HP %d/%d", player_hp, player_max_hp);
draw_text_gu(20, 230, get_class_name(player_class), COL_GRAY, 1);
draw_text_gu(20, 244, hbuf, (player_hp < 45) ? COL_RED : COL_CREAM, 2);
draw_panel(356, 224, 114, 40, COL_PANEL);
char abuf[32];
if (player_class == 6) snprintf(abuf, sizeof(abuf), "%d | M:%d", clip, metal);
else if (reload_timer > 0) snprintf(abuf, sizeof(abuf), "RELOAD");
else snprintf(abuf, sizeof(abuf), "%d / %d", clip, max_clip);
draw_text_gu(366, 230, (player_class == 9 && player_cloak > 0) ? "CLOAKED" : "AMMO", COL_GRAY, 1);
draw_text_gu(366, 244, abuf, COL_CREAM, 1);
if (show_scoreboard || is_intermission) {
draw_scoreboard_overlay(player_team, player_class, p_kills, p_deaths, p_score, blu_caps, red_caps, match_timer, is_intermission, next_map_id);
}
if (pause_open) {
draw_panel(145, 58, 190, 152, COL_PANEL);
draw_text_centered(145, 190, 68, "GAME PAUSED", COL_CREAM, 1);
draw_tf_button(162, 86, 156, 24, "RESUME", (pause_sel == 0), COL_GREEN);
draw_tf_button(162, 116, 156, 24, "CHANGE CLASS", (pause_sel == 1), COL_PANEL2);
draw_tf_button(162, 146, 156, 24, "CHANGE TEAM", (pause_sel == 2), COL_PANEL2);
draw_tf_button(162, 176, 156, 24, "DISCONNECT", (pause_sel == 3), 0xFF353588);
}
}
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
}
free(playtime_sec);
sceGuTerm();
sceKernelExitGame();
return 0;
}           
