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
#define MAX_MAP_BOXES  260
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
    int cloak_timer, uber_charge, uber_timer, metal;
    int sentry_active, sentry_hp, sentry_cd;
    float sentry_x, sentry_y, sentry_z, sentry_yaw;
    int disp_active, disp_hp, disp_cd;
    float disp_x, disp_y, disp_z;
    int sniper_zoom, jump_cd, on_ground;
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
void load_game_settings(void) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_cfg.dat", PSP_O_RDONLY, 0777);
    if (fd >= 0) {
        int* cfg = (int*)malloc(4 * sizeof(int));
        if (cfg) {
            if (sceIoRead(fd, cfg, 4 * sizeof(int)) == 4 * sizeof(int)) {
                if (*cfg >= 0 && *cfg <= 2) bot_difficulty = *cfg;
                if (*(cfg + 1) >= 15 && *(cfg + 1) <= 60) intermission_sec = *(cfg + 1);
            }
            free(cfg);
        }
        sceIoClose(fd);
    }
}
void save_game_settings(void) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_cfg.dat", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0) {
        int* cfg = (int*)malloc(4 * sizeof(int));
        if (cfg) {
            *cfg = bot_difficulty;
            *(cfg + 1) = intermission_sec;
            *(cfg + 2) = 0;
            *(cfg + 3) = 0;
            sceIoWrite(fd, cfg, 4 * sizeof(int));
            free(cfg);
        }
        sceIoClose(fd);
    }
}
void reset_intel_positions(void) {
    intel_blu_x = intel_blu_home_x;
    intel_blu_y = intel_blu_home_y;
    intel_blu_z = intel_blu_home_z;
    intel_blu_drop_timer = 0;
    intel_red_x = intel_red_home_x;
    intel_red_y = intel_red_home_y;
    intel_red_z = intel_red_home_z;
    intel_red_drop_timer = 0;
}
void drop_intel_at(int intel_team, float x, float y, float z) {
    float dy = (y < 0.0f) ? 0.35f : (y + 0.35f);
    if (intel_team == 1) {
        intel_blu_x = x;
        intel_blu_y = dy;
        intel_blu_z = z;
        intel_blu_drop_timer = 600;
    } else {
        intel_red_x = x;
        intel_red_y = dy;
        intel_red_z = z;
        intel_red_drop_timer = 600;
    }
}
void add_raw_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= MAX_MAP_BOXES || !map_boxes) return;
    MapBox* b = map_boxes + map_count++;
    b->x = x; b->y = y; b->z = z; b->sx = sx; b->sy = sy; b->sz = sz; b->ct = ct; b->cs = cs; b->gate_team = gate_team;
}
void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    int nx = (sx > 14.0f) ? (int)(sx / 11.0f) + 1 : 1;
    int nz = (sz > 14.0f) ? (int)(sz / 11.0f) + 1 : 1;
    float step_x = sx / (float)nx;
    float step_z = sz / (float)nz;
    float start_x = x - sx * 0.5f + step_x * 0.5f;
    float start_z = z - sz * 0.5f + step_z * 0.5f;
    for (int ix = 0; ix < nx; ix++) {
        for (int iz = 0; iz < nz; iz++) {
            add_raw_box(start_x + ix * step_x, y, start_z + iz * step_z, step_x, sy, step_z, ct, cs, gate_team);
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
    } else if (current_map == 4) {
        if (t == 1) return (x < -5.6f && z < -21.0f && z > -35.0f);
        return (x > 5.6f && z > 21.0f && z < 35.0f);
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
    if (m == 4) return "CTF_SAWMILL";
    return "CTF_WELL";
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
    intel_blu_home_x = 8.0f;  intel_blu_home_y = 1.18f; intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.0f; intel_red_home_y = 1.18f; intel_red_home_z = 38.0f;
    reset_intel_positions();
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
void build_2fort_classic_map(void) {
map_count = 0;
unsigned int grass = 0xFF426A3E, water = 0xFF685230, wood_t = 0xFF4E6888, wood_s = 0xFF344862;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, conc = 0xFF74787E, met = 0xFF5A626A;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -25.5f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 25.5f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -25.5f;
gate_red_x = 5.5f;    gate_red_z = 25.5f;
intel_blu_home_x = 8.0f;  intel_blu_home_y = 1.18f; intel_blu_home_z = -38.0f;
intel_red_home_x = -8.0f; intel_red_home_y = 1.18f; intel_red_home_z = 38.0f;
reset_intel_positions();
add_box(0, -1.5f, 0, 32, 1, 20, water, water, 0);
add_box(-16.5f, 4.0f, 0, 1, 12, 20, grass, grass, 0);
add_box(16.5f, 4.0f, 0, 1, 12, 20, grass, grass, 0);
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
    map_count = 0;
    unsigned int dirt = 0xFF3A4458, slime = 0xFF44AA38, wood_t = 0xFF425672, wood_s = 0xFF283548;
    unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, conc = 0xFF68707A, met = 0xFF525A66;
    unsigned int alien = 0xFF55EE44, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
    spawn_blu_x = -11.0f; spawn_blu_z = -25.5f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 11.0f;  spawn_red_z = 25.5f;  spawn_red_yaw = 1.5708f;
    gate_blu_x = -5.5f;   gate_blu_z = -25.5f;
    gate_red_x = 5.5f;    gate_red_z = 25.5f;
    intel_blu_home_x = 8.0f;  intel_blu_home_y = 1.18f; intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.0f; intel_red_home_y = 1.18f; intel_red_home_z = 38.0f;
    reset_intel_positions();

    add_box(0, -1.5f, 0, 32, 1, 20, slime, slime, 0);
    add_box(-16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
    add_box(16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
    for (int s = 0; s < 4; s++) {
        add_box(-11.0f, -0.85f + s * 0.25f, -7.0f - s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
        add_box(11.0f, -0.85f + s * 0.25f, 7.0f + s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
    }
    add_box(0, -0.2f, 0, 6.8f, 0.4f, 20.0f, wood_t, wood_s, 0);
    add_box(0, 3.2f, 0, 7.4f, 0.4f, 20.0f, met, wood_s, 0);
    add_box(-3.2f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
    add_box(-3.2f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
    add_box(3.2f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
    add_box(3.2f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
    add_box(-10.5f, -0.4f, 0.0f, 1.6f, 1.8f, 1.6f, alien, 0xFF228822, 0);
    add_box(10.5f, -0.4f, 0.0f, 1.6f, 1.8f, 1.6f, alien, 0xFF228822, 0);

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
    intel_blu_home_x = 9.0f;  intel_blu_home_y = 1.18f; intel_blu_home_z = -38.0f;
    intel_red_home_x = -9.0f; intel_red_home_y = 1.18f; intel_red_home_z = 38.0f;
    reset_intel_positions();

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
    unsigned int mud = 0xFF343E4C, wood_t = 0xFF3E4E64, wood_s = 0xFF283444, met = 0xFF565E68;
    unsigned int blu_w = 0xFF8C5E3E, red_w = 0xFF3E3E8C, water = 0xFF705832;
    unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
    spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
    gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
    gate_red_x = 5.5f;    gate_red_z = 28.0f;
    intel_blu_home_x = 8.5f;  intel_blu_home_y = 1.18f; intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.5f; intel_red_home_y = 1.18f; intel_red_home_z = 38.0f;
    reset_intel_positions();

    add_box(0, -0.5f, 0, 34, 1, 90, mud, wood_s, 0);
    add_box(-17.5f, 5.0f, 0, 1, 12, 90, wood_s, wood_s, 0);
    add_box(17.5f, 5.0f, 0, 1, 12, 90, wood_s, wood_s, 0);
    add_box(0, 5.0f, -45.5f, 34, 12, 1, blu_w, blu_w, 0);
    add_box(0, 5.0f, 45.5f, 34, 12, 1, red_w, red_w, 0);

    add_box(0, 0.2f, 0, 14.0f, 0.4f, 14.0f, wood_t, wood_s, 0);
add_box(0, 5.6f, 0, 15.0f, 0.5f, 15.0f, wood_s, wood_s, 0);
add_box(-6.8f, 2.8f, -6.8f, 0.6f, 5.4f, 0.6f, wood_s, wood_s, 0);
add_box( 6.8f, 2.8f, -6.8f, 0.6f, 5.4f, 0.6f, wood_s, wood_s, 0);
add_box(-6.8f, 2.8f,  6.8f, 0.6f, 5.4f, 0.6f, wood_s, wood_s, 0);
add_box( 6.8f, 2.8f,  6.8f, 0.6f, 5.4f, 0.6f, wood_s, wood_s, 0);
add_box(0, 0.45f, -3.2f, 8.6f, 0.14f, 0.45f, met, met, 0);
add_box(0, 0.45f,  3.2f, 8.6f, 0.14f, 0.45f, met, met, 0);
add_box(-13.5f, -0.35f, 0, 6.0f, 0.35f, 18.0f, water, water, 0);
add_box(-16.6f, 3.8f, 0, 0.5f, 8.0f, 6.0f, 0xCC997848, 0xCC705832, 0);
add_box(13.0f, 1.4f, 0, 4.0f, 2.8f, 7.0f, wood_t, wood_s, 0);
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
set_locker(0, -16.4f, 1.1f, -28.0f, 1);
set_locker(1, 16.4f, 1.1f, 28.0f, 2);
set_pickup_pair(0, -13.5f, 0.25f, 0.0f, -13.5f, 0.25f, 1.6f);
set_pickup_pair(1, 13.0f, 3.15f, -1.0f, 13.0f, 3.15f, 1.0f);
set_pickup_pair(2, -10.0f, 0.35f, -15.0f, -8.5f, 0.35f, -15.0f);
set_pickup_pair(3, 10.0f, 0.35f, 15.0f, 8.5f, 0.35f, 15.0f);
set_pickup_pair(4, 5.0f, 0.35f, -38.0f, 5.0f, 0.35f, -36.5f);
set_pickup_pair(5, -5.0f, 0.35f, 38.0f, -5.0f, 0.35f, 36.5f);
}
void build_well_map(void) {
map_count = 0;
unsigned int conc = 0xFF70747A, rail = 0xFF42454A, wood = 0xFF3E5670, met = 0xFF5A626C;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, train_b = 0xFFB86428, train_r = 0xFF2834B8;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_home_x = 8.5f;  intel_blu_home_y = 1.18f; intel_blu_home_z = -38.0f;
intel_red_home_x = -8.5f; intel_red_home_y = 1.18f; intel_red_home_z = 38.0f;
reset_intel_positions();
add_box(0, -0.5f, 0, 32, 1, 88, conc, rail, 0);
add_box(-16.5f, 5.0f, 0, 1, 12, 88, met, met, 0);
add_box(16.5f, 5.0f, 0, 1, 12, 88, met, met, 0);
add_box(0, 5.0f, -44.5f, 32, 12, 1, blu_w, blu_w, 0);
add_box(0, 5.0f, 44.5f, 32, 12, 1, red_w, red_w, 0);
add_box(-6.0f, 0.02f, 0, 0.3f, 0.04f, 24.0f, rail, rail, 0);
add_box(-4.2f, 0.02f, 0, 0.3f, 0.04f, 24.0f, rail, rail, 0);
add_box(4.2f, 0.02f, 0, 0.3f, 0.04f, 24.0f, rail, rail, 0);
add_box(6.0f, 0.02f, 0, 0.3f, 0.04f, 24.0f, rail, rail, 0);
add_box(-5.1f, 1.3f, -5.5f, 2.4f, 2.6f, 7.5f, train_b, 0xFF703814, 0);
add_box(5.1f, 1.3f, 5.5f, 2.4f, 2.6f, 7.5f, train_r, 0xFF141C70, 0);
add_box(0.0f, 3.0f, 0.0f, 28.0f, 0.4f, 3.6f, met, wood, 0);
for (int s = 0; s < 7; s++) {
add_box(-13.5f, 0.2f + s * 0.4f, -2.5f - s * 0.7f, 3.5f, 0.4f, 0.8f, met, wood, 0);
add_box(13.5f, 0.2f + s * 0.4f, 2.5f + s * 0.7f, 3.5f, 0.4f, 0.8f, met, wood, 0);
}
add_box(-11.0f, 4.0f, -22.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -33.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -28.0f, 12, 0.6f, 12, met, wood, 0);
add_box(-5.5f, 4.0f, -24.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -28.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -31.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -28.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -32.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.5f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(8.5f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(11.0f, 4.0f, 22.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 33.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 28.0f, 12, 0.6f, 12, met, wood, 0);
add_box(5.5f, 4.0f, 24.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 28.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 31.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 28.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 32.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.5f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-8.5f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -28.0f, 1);
set_locker(1, 15.4f, 1.1f, 28.0f, 2);
set_pickup_pair(0, -1.2f, 3.45f, 0.0f, 1.2f, 3.45f, 0.0f);
set_pickup_pair(1, -1.0f, 0.35f, 0.0f, 1.0f, 0.35f, 0.0f);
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
else if (m == 1) build_2fort_classic_map();
else if (m == 2) build_2fort_invasion_map();
else if (m == 3) build_doublecross_map();
else if (m == 4) build_sawmill_map();
else build_well_map();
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
if (map_id == 2) {
top_c = 0xFF3A1838; hor_c = 0xFF5A8844; gnd_c = 0xFF283828;
} else if (map_id == 3) {
top_c = 0xFF1A100C; hor_c = 0xFF422A1E; gnd_c = 0xFF141110;
} else if (map_id == 4) {
top_c = 0xFF222832; hor_c = 0xFF4A5666; gnd_c = 0xFF202A24;
} else {
top_c = 0xFFE59B52; hor_c = 0xFF8EC5F5; gnd_c = 0xFF526A84;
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
if (map_id == 2) {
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
draw_3d_box( 19.0f, 15.0f, -28.0f, 0.7f, 0.7f, 0.7f, 0xFFFFEECC, 0xFFFFEECC);
draw_3d_box(-28.0f, -1.5f, -8.0f, 3.0f, 10.0f, 20.0f, 0xFF281C18, 0xFF1E1512);
draw_3d_box( 28.0f, -1.0f,  8.0f, 3.0f, 11.0f, 20.0f, 0xFF281C18, 0xFF1E1512);
} else if (map_id == 4) {
float drift = sinf(anim * 0.12f) * 3.5f;
draw_3d_box(-14.0f + drift, 16.0f, -25.0f, 14.0f, 2.2f, 4.0f, 0xEE586474, 0xDD38424E);
draw_3d_box(  6.0f - drift, 18.0f, -26.0f, 16.0f, 2.6f, 4.5f, 0xEE4A5666, 0xDD2E3844);
draw_3d_box(-10.0f - drift, 15.0f,  25.0f, 15.0f, 2.4f, 4.0f, 0xEE586474, 0xDD38424E);
draw_3d_box( 12.0f + drift, 17.0f,  24.0f, 13.0f, 2.0f, 4.0f, 0xEE4A5666, 0xDD2E3844);
draw_3d_box(-28.0f, 1.0f,  0.0f, 4.0f, 14.0f, 46.0f, 0xFF1E2A22, 0xFF141E18);
draw_3d_box( 28.0f, 1.0f,  0.0f, 4.0f, 14.0f, 46.0f, 0xFF1E2A22, 0xFF141E18);
} else {
draw_3d_box(13.0f, 16.0f, -28.0f, 4.0f, 4.0f, 1.0f, 0xFFFFEEAA, 0xFFFFDD88);
float drift = sinf(anim * 0.08f) * 3.0f;
draw_3d_box(-12.0f + drift, 14.0f, -27.0f, 9.0f, 1.6f, 1.5f, 0xEEFFFFFF, 0xDDEEF4FF);
draw_3d_box(  6.0f - drift, 17.0f, -27.0f, 11.0f, 1.8f, 1.5f, 0xEEFFFFFF, 0xDDEEF4FF);
}
sceGumPopMatrix();
sceGuEnable(GU_CLIP_PLANES);
sceGuEnable(GU_DEPTH_TEST);
}
void draw_sawmill_blade(float x, float y, float z, float spin) {
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos);
sceGumRotateZ(spin);
draw_3d_box(0, 0, 0, 1.45f, 1.45f, 0.08f, 0xFFB8C2CC, 0xFF707882);
sceGumRotateZ(0.7854f);
draw_3d_box(0, 0, 0, 1.45f, 1.45f, 0.08f, 0xFF9AA4AE, 0xFF5A626A);
draw_3d_box(0, 0, 0, 0.36f, 0.36f, 0.14f, 0xFF2222CC, 0xFF111188);
sceGumPopMatrix();
}
void draw_dispenser(float x, float y, float z, int team, float yaw, int ghost) {
unsigned int c1 = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
unsigned int c2 = (team == 1) ? 0xFFAA5511 : 0xFF1122AA;
unsigned int met = 0xFF6A727A, scr = 0xFF66FFAA, dark = 0xFF25282E;
if (ghost) { c1 = 0x66FFCC44; c2 = 0x66CC9922; met = 0x55AAAAAA; scr = 0x5566FFAA; dark = 0x55555555; }
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos);
sceGumRotateY(yaw);
draw_3d_box(0.0f, 0.56f, 0.0f, 0.56f, 1.12f, 0.44f, c1, c2);
draw_3d_box(0.0f, 1.14f, 0.0f, 0.60f, 0.08f, 0.48f, met, dark);
draw_3d_box(0.0f, 0.82f, 0.23f, 0.36f, 0.28f, 0.03f, scr, dark);
draw_3d_box(0.0f, 0.36f, 0.23f, 0.40f, 0.34f, 0.03f, met, dark);
draw_3d_box(-0.31f, 0.55f, 0.0f, 0.07f, 0.72f, 0.28f, met, dark);
draw_3d_box( 0.31f, 0.55f, 0.0f, 0.07f, 0.72f, 0.28f, met, dark);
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
void draw_engi_shotgun_model(void) {
    unsigned int wood = 0xFF325480, wood_d = 0xFF1E3656, steel = 0xFF727A84, dark = 0xFF22262C, brass = 0xFF33A8E0;
    draw_3d_box(0.0f, -0.03f, 0.22f, 0.08f, 0.14f, 0.36f, wood, wood_d);
    draw_3d_box(0.0f, 0.03f, 0.02f, 0.09f, 0.11f, 0.24f, steel, dark);
    draw_3d_box(0.046f, 0.03f, 0.01f, 0.015f, 0.04f, 0.07f, brass, dark);
    draw_3d_box(0.0f, -0.06f, 0.04f, 0.04f, 0.07f, 0.12f, dark, dark);
    draw_3d_box(0.0f, 0.06f, -0.36f, 0.055f, 0.055f, 0.62f, steel, dark);
    draw_3d_box(0.0f, 0.01f, -0.32f, 0.045f, 0.045f, 0.52f, dark, dark);
    draw_3d_box(0.0f, 0.00f, -0.26f, 0.085f, 0.070f, 0.24f, wood, wood_d);
    draw_3d_box(0.0f, 0.095f, -0.64f, 0.022f, 0.028f, 0.03f, 0xFFEEEEEE, 0xFFAAAAAA);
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
        draw_engi_shotgun_model();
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
    unsigned int engi_glove = 0xFF28B8F0, engi_glove_d = 0xFF1A82B5;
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
                draw_3d_box(0, 1.00f, 0.02f, bw + 0.03f, 0.58f, 0.37f, 0xFF355880, 0xFF254060);
                draw_3d_box(-0.16f, 1.16f, 0.19f, 0.09f, 0.32f, 0.04f, 0xFF355880, 0xFF254060);
                draw_3d_box( 0.16f, 1.16f, 0.19f, 0.09f, 0.32f, 0.04f, 0xFF355880, 0xFF254060);
                draw_3d_box(-0.16f, 1.08f, 0.21f, 0.04f, 0.04f, 0.02f, engi_glove, dark);
                draw_3d_box( 0.16f, 1.08f, 0.21f, 0.04f, 0.04f, 0.02f, engi_glove, dark);
                draw_3d_box(0, 0.76f, 0.0f, bw + 0.06f, 0.10f, 0.40f, 0xFF2C3E54, dark);
                draw_3d_box(-0.26f, 0.72f, 0.16f, 0.12f, 0.18f, 0.10f, 0xFF344C68, dark);
                draw_3d_box( 0.26f, 0.72f, 0.12f, 0.12f, 0.18f, 0.10f, 0xFF344C68, dark);
                draw_3d_box(-0.27f, 0.84f, 0.16f, 0.05f, 0.14f, 0.05f, met, dark);
                draw_3d_box(-0.18f, 1.06f, -0.21f, 0.22f, 0.44f, 0.14f, 0xFF3E444C, dark);
                draw_3d_box(-0.18f, 1.24f, -0.22f, 0.18f, 0.10f, 0.08f, engi_glove, engi_glove_d);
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
draw_3d_box(0, 1.71f, 0.01f, 0.38f, 0.06f, 0.40f, engi_glove, engi_glove_d);
draw_3d_box(0, 1.77f, 0.00f, 0.32f, 0.12f, 0.32f, engi_glove, engi_glove_d);
draw_3d_box(0, 1.83f, 0.00f, 0.12f, 0.04f, 0.33f, engi_glove_d, dark);
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.07f, 0.04f, 0xFF3A3E44, dark);
draw_3d_box( 0.07f, 1.58f, 0.15f, 0.09f, 0.07f, 0.04f, 0xFF3A3E44, dark);
draw_3d_box(-0.07f, 1.58f, 0.17f, 0.06f, 0.04f, 0.02f, 0xFF222222, dark);
draw_3d_box( 0.07f, 1.58f, 0.17f, 0.06f, 0.04f, 0.02f, 0xFF222222, dark);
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
draw_3d_box(0, -0.45f, 0, 0.15f, 0.18f, 0.15f, (cls == 6) ? engi_glove : ((cls == 1) ? white : ((cls==3||cls==7||cls==9)?dark:skin)), (cls == 6) ? engi_glove_d : skin);
sceGumPopMatrix();
sceGumPushMatrix(); ScePspFVector3 a2 = { (bw * 0.5f + 0.10f), 1.32f, 0.08f }; sceGumTranslate(&a2); sceGumRotateX(-0.9f);
draw_3d_box(0, -0.20f, 0, 0.15f, 0.42f, 0.15f, (cls == 1) ? skin : ((cls == 7) ? white : suit), suit_d);
draw_3d_box(0, -0.42f, 0, 0.14f, 0.16f, 0.14f, (cls == 1) ? white : ((cls==3||cls==6||cls==7||cls==9)?dark:skin), skin);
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
void draw_viewmodel(int cls, int team, float bob, float recoil, int reload_timer, int pda_open, int build_choice, int cloak, int sniper_zoom, int backstab_ready, float minigun_angle) {
if (cls == 8 && sniper_zoom) return;
unsigned int glove = (team == 1) ? 0xFF995522 : 0xFF222299;
if (cls == 3 || cls == 7 || cls == 9) glove = 0xFF25282E;
if (cls == 6) glove = 0xFF28B8F0;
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
unsigned int sleeve = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
unsigned int yel_g = 0xFF28B8F0, yel_gd = 0xFF1A82B5;
draw_3d_box(-0.10f, -0.02f, -0.12f, 0.38f, 0.26f, 0.025f, 0xFF3E689A, 0xFF284870);
draw_3d_box(-0.10f, -0.02f, -0.10f, 0.32f, 0.20f, 0.012f, 0xFFF2ECE0, 0xFFD8D0C0);
if (build_choice == 0) {
draw_3d_box(-0.10f, -0.02f, -0.09f, 0.12f, 0.12f, 0.01f, 0xFF2266CC, 0xFF114499);
draw_3d_box(-0.10f,  0.03f, -0.085f, 0.14f, 0.04f, 0.01f, 0xFFDD4422, 0xFFAA2211);
} else {
draw_3d_box(-0.10f, -0.02f, -0.09f, 0.14f, 0.14f, 0.01f, 0xFF33AA55, 0xFF227733);
draw_3d_box(-0.10f,  0.01f, -0.085f, 0.08f, 0.06f, 0.01f, 0xFFEEEEEE, 0xFFCCCCCC);
}
draw_3d_box(0.10f, -0.11f, 0.14f, 0.11f, 0.11f, 0.22f, sleeve, sleeve);
draw_3d_box(0.08f, -0.08f, -0.02f, 0.11f, 0.11f, 0.18f, yel_g, yel_gd);
draw_3d_box(0.06f, -0.06f, -0.11f, 0.08f, 0.08f, 0.06f, yel_g, yel_gd);
} else if (cls == 6) {
unsigned int sleeve = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
unsigned int yel_g = 0xFF28B8F0, yel_gd = 0xFF1A82B5;
draw_3d_box(0.07f, -0.12f, 0.28f, 0.12f, 0.12f, 0.22f, sleeve, sleeve);
draw_3d_box(0.04f, -0.08f, 0.12f, 0.11f, 0.11f, 0.18f, yel_g, yel_gd);
draw_3d_box(-0.12f + rel_prog * 0.10f, -0.08f + rel_prog * 0.06f, -0.14f, 0.10f, 0.10f, 0.24f, sleeve, sleeve);
draw_3d_box(-0.04f + rel_prog * 0.10f, -0.03f + rel_prog * 0.06f, -0.26f, 0.10f, 0.09f, 0.14f, yel_g, yel_gd);
draw_engi_shotgun_model();
} else if (cls == 9) {
unsigned int sleeve = (team == 1) ? 0xFF5A4030 : 0xFF35355A;
unsigned int cuff = 0xFFEEEEEE;
unsigned int k_glove = cloak ? 0x5522252A : 0xFF22252A;
if (backstab_ready) {
sceGumPushMatrix();
ScePspFVector3 bs = { -0.04f, 0.16f + sinf(bob * 2.0f) * 0.015f, 0.04f };
sceGumTranslate(&bs);
sceGumRotateX(0.95f);
sceGumRotateZ(-0.22f);
draw_3d_box(0.0f, -0.18f, 0.10f, 0.10f, 0.30f, 0.10f, sleeve, sleeve);
draw_3d_box(0.0f, -0.02f, 0.10f, 0.105f, 0.04f, 0.105f, cuff, cuff);
draw_3d_box(0.0f, 0.06f, 0.10f, 0.11f, 0.12f, 0.11f, k_glove, k_glove);
draw_3d_box(-0.02f, 0.06f, 0.02f, 0.03f, 0.14f, 0.03f, 0xFF557799, 0xFF334455);
draw_3d_box( 0.02f, 0.06f, 0.02f, 0.03f, 0.14f, 0.03f, 0xFF557799, 0xFF334455);
draw_3d_box(0.0f, -0.08f, 0.00f, 0.02f, 0.18f, 0.04f, 0xFFDDDDDD, 0xFF999999);
sceGumPopMatrix();
} else {
draw_3d_box(0.0f, -0.08f, 0.12f, 0.12f, 0.12f, 0.26f, k_glove, k_glove);
draw_weapon_model(cls, team, minigun_angle);
}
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
if (c == 2) return "Easy High Rocket Jump + Splash!";
if (c == 3) return "Hold R to burn + Afterburn!";
if (c == 4) return "Timed Grenades (2.5s / Direct)";
if (c == 5) return "L: Spin Minigun | R: Fire!";
if (c == 6) return "L: Blueprint | </>: Sentry/Disp";
if (c == 7) return "Self-Regen | R: Heal | L: Uber";
if (c == 8) return "L: Scope (2x DMG: 100!) | R: Fire";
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
return 1;
}
int get_class_res(int c) {
if (c == 1 || c == 6) return 32;
if (c == 2) return 20;
if (c == 4) return 16;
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
if (c == 1) { *dmg = 38; *cd = 24; *range = 22.0f; }
else if (c == 2) { *dmg = 65; *cd = 32; *range = 34.0f; }
else if (c == 3) { *dmg = 12; *cd = 4;  *range = 7.5f; }
else if (c == 4) { *dmg = 68; *cd = 30; *range = 30.0f; }
else if (c == 5) { *dmg = 12; *cd = 5;  *range = 26.0f; }
else if (c == 6) { *dmg = 36; *cd = 24; *range = 22.0f; }
else if (c == 7) { *dmg = 14; *cd = 8;  *range = 20.0f; }
else if (c == 8) { *dmg = 50; *cd = 38; *range = 48.0f; }
else { *dmg = 40; *cd = 26; *range = 20.0f; }
}
int apply_distance_falloff(int cls, int base_dmg, float dist) {
if (cls == 4 || cls == 8) return base_dmg;
if (dist > 20.0f) {
int d = (base_dmg * 45) / 100;
return (d < 1) ? 1 : d;
} else if (dist > 10.0f) {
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
            if (is_ally && !ally_guard_used) {
                br = 1; ally_guard_used = 1;
            } else if (!is_ally && !enemy_guard_used) {
                br = 1; enemy_guard_used = 1;
            }
        }
        float sx = (bt == 1) ? spawn_blu_x : spawn_red_x;
        float sz = (bt == 1) ? spawn_blu_z : spawn_red_z;
        float off = ((b % 5) - 2.0f) * 0.9f;
        int mhp = get_class_hp(bc);
        int mclip = get_class_clip(bc);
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
        AT(bots, b).on_ground = 1;
        AT(bots, b).dodge_dir = 1.0f;
        AT(bots, b).x = sx;
        AT(bots, b).y = 0.0f;
        AT(bots, b).z = sz + off;
        AT(bots, b).yaw = (bt == 1) ? spawn_blu_yaw : spawn_red_yaw;
        AT(bots, b).last_x = sx;
        AT(bots, b).last_z = sz + off;
        AT(bots, b).name = get_bot_name(b);
    }
    free(ally_cls);
    free(enemy_cls);
}

int* g_play_sec_ptr = NULL;
int exit_callback(int arg1, int arg2, void* common) {
    if (g_play_sec_ptr) save_playtime_stats(g_play_sec_ptr);
    save_game_settings();
    sceKernelExitGame();
    return 0;
}

int CallbackThread(SceSize args, void* argp) {
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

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

    load_game_settings();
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
    int load_timer = 0, door_sel = 0, char_sel = 2;
    int team = 1, player_class = 2;
    int hp = 200, max_hp = 200, clip = 4, reserve = 20;
    int fire_cd = 0, reload_timer = 0, hit_marker = 0, msg_timer = 0, respawn_timer = 0, burn_timer = 0;
    int blu_caps = 0, red_caps = 0, player_has_intel = 0;
    int p_kills = 0, p_deaths = 0, p_score = 0;
    int match_active = 0, hurt_flash = 0, spec_idx = 0;
    float minigun_spin = 0.0f, minigun_angle = 0.0f, cam_shake = 0.0f;

    int metal = 200, pda_open = 0, build_choice = 0;
    int sentry_active = 0, sentry_cd = 0, sentry_hp = 150;
    float sentry_x = 0, sentry_y = 0, sentry_z = 0, sentry_yaw = 0;
    int disp_active = 0, disp_hp = 100;
    float disp_x = 0, disp_y = 0, disp_z = 0, disp_yaw = 0;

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

        if (state == 0) {
            if (quit_confirm) {
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) menu_sel = 1 - menu_sel;
                if (pressed & PSP_CTRL_CROSS) {
                    if (menu_sel == 0) {
                        save_playtime_stats(class_play_sec);
                        save_game_settings();
                        sceKernelExitGame();
                    } else quit_confirm = 0;
                }
                if (pressed & PSP_CTRL_CIRCLE) quit_confirm = 0;
            } else if (menu_drawer == 0) {
                if (pressed & PSP_CTRL_LEFT)  top_sel = (top_sel + 2) % 3;
                if (pressed & PSP_CTRL_RIGHT) top_sel = (top_sel + 1) % 3;
                if (pressed & PSP_CTRL_DOWN)  top_sel = 2;
                if (pressed & PSP_CTRL_UP && top_sel == 2) top_sel = 0;
                if (pressed & PSP_CTRL_CROSS) {
                    if (top_sel == 0) { menu_drawer = 1; menu_sel = 0; }
                    else if (top_sel == 2) { menu_drawer = 4; menu_sel = 0; }
                    else { quit_confirm = 1; menu_sel = 1; }
                }
                if (pressed & PSP_CTRL_CIRCLE) { quit_confirm = 1; menu_sel = 1; }
            } else if (menu_drawer == 1) {
                if (pressed & PSP_CTRL_CIRCLE) menu_drawer = 0;
                if (pressed & PSP_CTRL_CROSS) { menu_drawer = 2; menu_sel = 0; }
            } else if (menu_drawer == 2) {
                if (pressed & (PSP_CTRL_DOWN | PSP_CTRL_UP)) menu_sel = 1 - menu_sel;
                if (pressed & PSP_CTRL_CIRCLE) menu_drawer = 1;
                if ((pressed & PSP_CTRL_CROSS) && menu_sel == 0) {
                    menu_drawer = 3;
                    menu_sel = current_map;
                }
            } else if (menu_drawer == 3) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 6;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 5) % 6;
                if (pressed & PSP_CTRL_CIRCLE) { menu_drawer = 2; menu_sel = 0; }
                if (pressed & PSP_CTRL_CROSS) {
                    current_map = menu_sel;
                    build_selected_map(current_map);
                    match_active = 0;
                    load_timer = 150;
                    state = 1;
                }
            } else if (menu_drawer == 4) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 2) % 3;
                if (pressed & PSP_CTRL_LEFT) {
                    if (menu_sel == 0) { bot_difficulty = (bot_difficulty + 2) % 3; save_game_settings(); }
                    else if (menu_sel == 1) { intermission_sec -= 15; if (intermission_sec < 15) intermission_sec = 60; save_game_settings(); }
                }
                if (pressed & PSP_CTRL_RIGHT) {
                    if (menu_sel == 0) { bot_difficulty = (bot_difficulty + 1) % 3; save_game_settings(); }
                    else if (menu_sel == 1) { intermission_sec += 15; if (intermission_sec > 60) intermission_sec = 15; save_game_settings(); }
                }
                if ((pressed & PSP_CTRL_CIRCLE) || ((pressed & PSP_CTRL_CROSS) && menu_sel == 2)) {
                    save_game_settings();
                    menu_drawer = 0;
                }
            }
        } else if (state == 1) {
            if (load_timer > 0) load_timer--;
            if (load_timer == 0 || (pressed & PSP_CTRL_CROSS)) {
                state = 2;
                door_sel = 0;
            }
        } else if (state == 2) {
            if (pressed & PSP_CTRL_LEFT)  door_sel = (door_sel + 2) % 3;
            if (pressed & PSP_CTRL_RIGHT) door_sel = (door_sel + 1) % 3;
            if (pressed & PSP_CTRL_CIRCLE) { state = 0; menu_drawer = 0; }
            if (pressed & PSP_CTRL_CROSS) {
                team = (door_sel == 0) ? ((rand() % 2) + 1) : door_sel;
                char_sel = 1;
                state = 3;
            }
        } else if (state == 3) {
            if (pressed & PSP_CTRL_LEFT)  { char_sel--; if (char_sel < 1) char_sel = 9; }
if (pressed & PSP_CTRL_RIGHT) { char_sel++; if (char_sel > 9) char_sel = 1; }
if ((pressed & PSP_CTRL_CIRCLE) && !match_active) state = 2;
if (pressed & PSP_CTRL_CROSS) {
player_class = char_sel;
max_hp = get_class_hp(player_class); hp = max_hp;
clip = get_class_clip(player_class); reserve = get_class_res(player_class);
metal = 200; pda_open = 0; build_choice = 0;
uber_charge = 0; uber_timer = 0; cloak_active = 0; cloak_energy = 200;
sniper_zoom = 0; crouched = 0; jump_count = 0; burn_timer = 0;
minigun_spin = 0.0f; minigun_angle = 0.0f; cam_shake = 0.0f;
hurt_flash = 0; respawn_timer = 0;
if (player_has_intel) {
drop_intel_at((team == 1) ? 2 : 1, px, py, pz);
player_has_intel = 0;
}
px = (team == 1) ? spawn_blu_x : spawn_red_x;
pz = (team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = 0.0f; vy = 0.0f; pitch = 0.0f; paused = 0;
if (!match_active) {
sentry_active = 0; sentry_hp = 150;
disp_active = 0; disp_hp = 100;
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
else { save_playtime_stats(class_play_sec); save_game_settings(); paused = 0; match_active = 0; state = 0; menu_drawer = 0; }
}
} else {
if (frame_tick % 60 == 0) AT(class_play_sec, player_class) += 1;
intel_rot += 0.04f;
if (fire_cd > 0) fire_cd--;
if (hit_marker > 0) hit_marker--;
if (msg_timer > 0) msg_timer--;
if (uber_timer > 0) uber_timer--;
if (hurt_flash > 0) hurt_flash--;
if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
if (cam_shake > 0.0f) { cam_shake -= 0.003f; if (cam_shake < 0.0f) cam_shake = 0.0f; }
if (setup_timer > 0) {
setup_timer--;
if (setup_timer == 0) {
strcpy(hud_msg, "ROUND STARTED! GATES OPEN!");
msg_timer = 90;
}
}
if (intel_blu_drop_timer > 0) {
intel_blu_drop_timer--;
if (intel_blu_drop_timer == 0) {
intel_blu_x = intel_blu_home_x;
intel_blu_y = intel_blu_home_y;
intel_blu_z = intel_blu_home_z;
strcpy(hud_msg, "BLU INTEL RETURNED TO BASE!");
msg_timer = 80;
}
}
if (intel_red_drop_timer > 0) {
intel_red_drop_timer--;
if (intel_red_drop_timer == 0) {
intel_red_x = intel_red_home_x;
intel_red_y = intel_red_home_y;
intel_red_z = intel_red_home_z;
strcpy(hud_msg, "RED INTEL RETURNED TO BASE!");
msg_timer = 80;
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
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; burn_timer = 0;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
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
if (player_class == 5 && minigun_spin > 0.1f) spd = 0.052f;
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
if (hp <= 0) {
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; burn_timer = 0;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
strcpy(hud_msg, "FELL TO A CLUMSY DEATH!"); msg_timer = 110;
}
}
}
py = ground_y; vy = 0.0f; on_ground = 1; jump_count = 0;
}
if (py < -2.2f && respawn_timer == 0) {
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; burn_timer = 0; hurt_flash = 8;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, 0.5f, pz); player_has_intel = 0; }
strcpy(hud_msg, "FELL OUT OF WORLD!"); msg_timer = 110;
}
if (current_map == 4 && respawn_timer == 0 && uber_timer == 0 && py < 1.8f) {
float saw1_x = sinf(intel_rot * 1.3f) * 4.0f;
float saw2_x = -sinf(intel_rot * 1.3f) * 4.0f;
if ((fabsf(px - saw1_x) < 0.85f && fabsf(pz + 3.2f) < 0.65f) ||
(fabsf(px - saw2_x) < 0.85f && fabsf(pz - 3.2f) < 0.65f)) {
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; burn_timer = 0; hurt_flash = 10;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
strcpy(hud_msg, "SHREDDED BY SAWMILL BLADE!"); msg_timer = 110;
}
}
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
strcpy(hud_msg, pda_open ? "BLUEPRINT: </> SELECT | R BUILD" : "SHOTGUN EQUIPPED");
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
if (player_class == 6 && pda_open && (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) {
build_choice = 1 - build_choice;
strcpy(hud_msg, (build_choice == 0) ? "SELECTED: SENTRY (150 MTL)" : "SELECTED: DISPENSER (100 MTL)");
msg_timer = 60;
} else if ((pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) && reload_timer == 0 && reserve > 0 && clip < get_class_clip(player_class)) {
reload_timer = 45;
}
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
Bot* ally = bots + healing_target;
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
                            } else if (build_choice == 0) {
                                if (metal >= 150) {
                                    if (!check_collision(sx, py, sz, 0.45f, 1.0f, team, NULL)) {
                                        metal -= 150; sentry_active = 1; sentry_hp = 150;
                                        sentry_x = sx; sentry_y = py; sentry_z = sz; sentry_yaw = yaw + 3.14159f;
                                        pda_open = 0; fire_cd = 25;
                                        strcpy(hud_msg, "SENTRY GUN BUILT!"); msg_timer = 80;
                                    } else { strcpy(hud_msg, "CANNOT BUILD HERE!"); msg_timer = 60; }
                                } else { strcpy(hud_msg, "NEED 150 METAL!"); msg_timer = 60; }
                            } else {
                                if (metal >= 100) {
                                    if (!check_collision(sx, py, sz, 0.45f, 1.0f, team, NULL)) {
                                        metal -= 100; disp_active = 1; disp_hp = 100;
                                        disp_x = sx; disp_y = py; disp_z = sz; disp_yaw = yaw + 3.14159f;
                                        pda_open = 0; fire_cd = 25;
                                        strcpy(hud_msg, "DISPENSER BUILT!"); msg_timer = 80;
                                    } else { strcpy(hud_msg, "CANNOT BUILD HERE!"); msg_timer = 60; }
                                } else { strcpy(hud_msg, "NEED 100 METAL!"); msg_timer = 60; }
                            }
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
                                float spx = (player_class == 4) ? (((rand() % 100) - 50) * 0.0018f) : 0.0f;
                                float spz = (player_class == 4) ? (((rand() % 100) - 50) * 0.0018f) : 0.0f;
                                float vy0 = (player_class == 4) ? (sinf(pitch) * rspd + 0.14f) : (sinf(pitch) * rspd);
                                spawn_rocket(px + fx * 0.6f, py + eye_h, pz + fz * 0.6f, (fx + spx) * rspd, vy0, (fz + spz) * rspd, team, (player_class == 4) ? 1 : 0);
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
                                int hit_any = 0;
                                for (int b = 4; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer) {
                                    float bdx = AT(bots, b).x - px, bdz = AT(bots, b).z - pz;
                                    float dist = dist_2d(bdx, bdz);
                                    if (dist < max_r && dist > 0.1f && has_line_of_sight(px, py + eye_h, pz, AT(bots, b).x, AT(bots, b).y + 1.1f, AT(bots, b).z)) {
                                        float dot = (bdx / dist) * fx + (bdz / dist) * fz;
                                        float cone = (player_class == 9) ? 0.68f : ((player_class == 3) ? 0.85f : ((player_class == 8 && sniper_zoom) ? 0.98f : 0.94f));
                                        if (dot > cone) {
                                            int raw_dmg = (player_class == 9) ? (backstab_ready ? 999 : dmg) : ((player_class == 8 && sniper_zoom) ? 100 : dmg);
                                            int hit_dmg = apply_distance_falloff(player_class, raw_dmg, dist);
                                            AT(bots, b).hp -= hit_dmg; hit_marker = 12; hit_any = 1;
                                            spawn_dmg_popup(AT(bots, b).x, AT(bots, b).y + 1.85f, AT(bots, b).z, hit_dmg);
                                            if (player_class == 3) AT(bots, b).burn_timer = 150;
                                            if (AT(bots, b).hp <= 0) {
                                                AT(bots, b).dead_timer = 600; AT(bots, b).deaths++; AT(bots, b).burn_timer = 0;
                                                if (AT(bots, b).has_intel) {
                                                    drop_intel_at(team, AT(bots, b).x, AT(bots, b).y, AT(bots, b).z);
                                                    AT(bots, b).has_intel = 0;
                                                }
                                                p_kills++; p_score += 2;
                                                if (backstab_ready) { strcpy(hud_msg, "BACKSTAB! INSTANT KILL!"); msg_timer = 80; }
                                            }
                                            if (player_class != 3) break;
                                        }
                                    }
                                }
                                if (!hit_any) {
                                    for (int b = 4; b < MAX_BOTS; b++) {
                                        Bot* eb = bots + b;
                                        if (eb->sentry_active && eb->sentry_hp > 0) {
                                            float sdx = eb->sentry_x - px, sdz = eb->sentry_z - pz;
                                            float sd = dist_2d(sdx, sdz);
                                            if (sd < max_r && sd > 0.1f && has_line_of_sight(px, py + eye_h, pz, eb->sentry_x, eb->sentry_y + 0.7f, eb->sentry_z)) {
                                                float dot = (sdx / sd) * fx + (sdz / sd) * fz;
                                                if (dot > 0.93f) {
                                                    int raw_d = (player_class == 8 && sniper_zoom) ? 100 : dmg;
                                                    int hd = apply_distance_falloff(player_class, raw_d, sd);
                                                    eb->sentry_hp -= hd; hit_marker = 12;
                                                    spawn_dmg_popup(eb->sentry_x, eb->sentry_y + 1.2f, eb->sentry_z, hd);
                                                    if (eb->sentry_hp <= 0) { eb->sentry_active = 0; spawn_explosion(eb->sentry_x, eb->sentry_y + 0.6f, eb->sentry_z); p_score += 2; }
                                                    break;
                                                }
                                            }
                                        }
                                        if (eb->disp_active && eb->disp_hp > 0) {
                                            float ddx = eb->disp_x - px, ddz = eb->disp_z - pz;
                                            float dd = dist_2d(ddx, ddz);
                                            if (dd < max_r && dd > 0.1f && has_line_of_sight(px, py + eye_h, pz, eb->disp_x, eb->disp_y + 0.7f, eb->disp_z)) {
                                                float dot = (ddx / dd) * fx + (ddz / dd) * fz;
                                                if (dot > 0.93f) {
                                                    int raw_d = (player_class == 8 && sniper_zoom) ? 100 : dmg;
                                                    int hd = apply_distance_falloff(player_class, raw_d, dd);
                                                    eb->disp_hp -= hd; hit_marker = 12;
                                                    spawn_dmg_popup(eb->disp_x, eb->disp_y + 1.2f, eb->disp_z, hd);
                                                    if (eb->disp_hp <= 0) { eb->disp_active = 0; spawn_explosion(eb->disp_x, eb->disp_y + 0.6f, eb->disp_z); p_score += 1; }
break;
}
}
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
if (disp_active && disp_hp > 0 && dist_2d(px - disp_x, pz - disp_z) < 2.6f && fabsf(py - disp_y) < 2.0f && (frame_tick % 30 == 0)) {
if (hp < max_hp) { hp += 6; if (hp > max_hp) hp = max_hp; }
burn_timer = 0;
if (reserve < get_class_res(player_class)) { reserve += 4; if (reserve > get_class_res(player_class)) reserve = get_class_res(player_class); }
if (player_class == 6 && metal < 200) { metal += 25; if (metal > 200) metal = 200; }
}
for (int a = 0; a < 4; a++) {
Bot* ab = bots + a;
if (ab->disp_active && ab->disp_hp > 0 && dist_2d(px - ab->disp_x, pz - ab->disp_z) < 2.6f && fabsf(py - ab->disp_y) < 2.0f && (frame_tick % 30 == 0)) {
if (hp < max_hp) { hp += 6; if (hp > max_hp) hp = max_hp; }
burn_timer = 0;
if (reserve < get_class_res(player_class)) { reserve += 4; if (reserve > get_class_res(player_class)) reserve = get_class_res(player_class); }
if (player_class == 6 && metal < 200) { metal += 25; if (metal > 200) metal = 200; }
}
}
float e_ix = (team == 1) ? intel_red_x : intel_blu_x;
float e_iy = (team == 1) ? intel_red_y : intel_blu_y;
float e_iz = (team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (team == 1) ? intel_blu_home_x : intel_red_home_x;
float h_iz = (team == 1) ? intel_blu_home_z : intel_red_home_z;
int team_has_intel = player_has_intel;
for (int b = 0; b < MAX_BOTS; b++) if (AT(bots, b).team == team && AT(bots, b).has_intel) team_has_intel = 1;
if (!team_has_intel && !cloak_active && fabsf(px - e_ix) < 2.7f && fabsf(pz - e_iz) < 2.0f && fabsf(py - e_iy) < 2.2f) {
player_has_intel = 1;
if (team == 1) intel_red_drop_timer = 0; else intel_blu_drop_timer = 0;
strcpy(hud_msg, "YOU TOOK THE ENEMY INTEL!"); msg_timer = 90;
}
if (player_has_intel && fabsf(px - h_ix) < 2.7f && fabsf(pz - h_iz) < 2.0f && py < 2.2f) {
player_has_intel = 0; p_score += 10;
if (team == 1) { blu_caps++; intel_red_x = intel_red_home_x; intel_red_y = intel_red_home_y; intel_red_z = intel_red_home_z; intel_red_drop_timer = 0; }
else { red_caps++; intel_blu_x = intel_blu_home_x; intel_blu_y = intel_blu_home_y; intel_blu_z = intel_blu_home_z; intel_blu_drop_timer = 0; }
strcpy(hud_msg, "INTELLIGENCE CAPTURED!"); msg_timer = 110;
}
}
if (sentry_active && sentry_hp > 0) {
if (sentry_cd > 0) sentry_cd--;
for (int b = 4; b < MAX_BOTS; b++) if (!AT(bots, b).dead_timer && AT(bots, b).cloak_timer == 0) {
float sdx = AT(bots, b).x - sentry_x, sdz = AT(bots, b).z - sentry_z;
if (dist_2d(sdx, sdz) < 22.0f && fabsf(AT(bots, b).y - sentry_y) < 3.5f &&
has_line_of_sight(sentry_x, sentry_y + 0.85f, sentry_z, AT(bots, b).x, AT(bots, b).y + 1.1f, AT(bots, b).z)) {
sentry_yaw = atan2f(sdx, sdz);
if (sentry_cd == 0) {
sentry_cd = 10; AT(bots, b).hp -= 14;
spawn_dmg_popup(AT(bots, b).x, AT(bots, b).y + 1.85f, AT(bots, b).z, 14);
spawn_tracer(sentry_x, sentry_y + 0.72f, sentry_z, AT(bots, b).x, AT(bots, b).y + 1.05f, AT(bots, b).z, 0xFF44EEFF, 3);
if (AT(bots, b).hp <= 0) {
AT(bots, b).dead_timer = 600; AT(bots, b).deaths++; AT(bots, b).burn_timer = 0;
if (AT(bots, b).has_intel) { drop_intel_at(team, AT(bots, b).x, AT(bots, b).y, AT(bots, b).z); AT(bots, b).has_intel = 0; }
p_kills++; p_score += 2;
}
}
break;
}
}
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bot = bots + b;
if (bot->burn_timer > 0 && bot->dead_timer == 0) {
bot->burn_timer--;
if (bot->burn_timer % 25 == 0 && bot->uber_timer == 0) {
bot->hp -= 3;
if (bot->hp <= 0) {
bot->dead_timer = 600; bot->deaths++; bot->burn_timer = 0;
if (bot->has_intel) { drop_intel_at((bot->team == 1) ? 2 : 1, bot->x, bot->y, bot->z); bot->has_intel = 0; }
continue;
}
}
}
if (bot->dead_timer > 0) {
bot->dead_timer--;
if (bot->dead_timer == 0) {
bot->hp = bot->max_hp; bot->ammo = bot->max_ammo; bot->reload_timer = 0;
bot->wp = 0; bot->stuck_timer = 0.0f; bot->burn_timer = 0; bot->cloak_timer = 0; bot->uber_timer = 0;
bot->sniper_zoom = 0; bot->vy = 0.0f; bot->on_ground = 1;
bot->x = (bot->team == 1) ? spawn_blu_x : spawn_red_x;
bot->z = (bot->team == 1) ? spawn_blu_z : spawn_red_z;
bot->y = 0.0f;
}
continue;
}
if (bot->cls == 7 && bot->hp < bot->max_hp && (frame_tick % 20 == 0)) {
bot->hp += 3;
if (bot->hp > bot->max_hp) bot->hp = bot->max_hp;
}
if (bot->fire_cd > 0) bot->fire_cd--;
if (bot->jump_cd > 0) bot->jump_cd--;
if (bot->dodge_timer > 0) bot->dodge_timer--;
if (bot->cloak_timer > 0) bot->cloak_timer--;
if (bot->uber_timer > 0) bot->uber_timer--;
if (bot->reload_timer > 0) {
bot->reload_timer--;
if (bot->reload_timer == 0) bot->ammo = bot->max_ammo;
}
if (bot->sentry_active && bot->sentry_hp > 0) {
if (bot->sentry_cd > 0) bot->sentry_cd--;
if (bot->team != team && respawn_timer == 0 && uber_timer == 0 && !cloak_active && !is_in_spawn_zone(px, pz, team)) {
float sdx = px - bot->sentry_x, sdz = pz - bot->sentry_z;
if (dist_2d(sdx, sdz) < 18.0f && fabsf(py - bot->sentry_y) < 3.0f &&
has_line_of_sight(bot->sentry_x, bot->sentry_y + 0.85f, bot->sentry_z, px, py + 1.1f, pz)) {
bot->sentry_yaw = atan2f(sdx, sdz);
if (bot->sentry_cd == 0) {
bot->sentry_cd = 16; hp -= 7; hurt_flash = 5;
spawn_tracer(bot->sentry_x, bot->sentry_y + 0.72f, bot->sentry_z, px, py + 1.0f, pz, 0xFF4466FF, 3);
if (hp <= 0) {
hp = 0; p_deaths++; bot->kills++; bot->score += 2; respawn_timer = 600; spec_idx = 0; burn_timer = 0;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
strcpy(hud_msg, "KILLED BY ENEMY SENTRY!"); msg_timer = 110;
}
}
}
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != bot->team && eb->uber_timer == 0 && eb->cloak_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team)) {
float sdx = eb->x - bot->sentry_x, sdz = eb->z - bot->sentry_z;
if (dist_2d(sdx, sdz) < 18.0f && fabsf(eb->y - bot->sentry_y) < 3.0f &&
has_line_of_sight(bot->sentry_x, bot->sentry_y + 0.85f, bot->sentry_z, eb->x, eb->y + 1.1f, eb->z)) {
bot->sentry_yaw = atan2f(sdx, sdz);
if (bot->sentry_cd == 0) {
bot->sentry_cd = 16; eb->hp -= 10;
spawn_tracer(bot->sentry_x, bot->sentry_y + 0.72f, bot->sentry_z, eb->x, eb->y + 1.0f, eb->z, 0xFF44EEFF, 3);
if (eb->hp <= 0) {
eb->dead_timer = 600; eb->deaths++; eb->burn_timer = 0; bot->kills++; bot->score += 2;
if (eb->has_intel) { drop_intel_at(bot->team, eb->x, eb->y, eb->z); eb->has_intel = 0; }
}
}
break;
}
}
}
}
if (bot->cls == 6 && setup_timer == 0 && !is_in_spawn_zone(bot->x, bot->z, bot->team)) {
float hx_g = (bot->team == 1) ? intel_blu_home_x : intel_red_home_x;
float hz_g = (bot->team == 1) ? intel_blu_home_z : intel_red_home_z;
if (bot->role == 1) {
if (dist_2d(bot->x - hx_g, bot->z - hz_g) < 5.5f) {
if (!bot->sentry_active && bot->metal >= 150) {
bot->metal -= 150; bot->sentry_active = 1; bot->sentry_hp = 150;
bot->sentry_x = bot->x; bot->sentry_y = bot->y; bot->sentry_z = bot->z; bot->sentry_yaw = bot->yaw;
} else if (!bot->disp_active && bot->metal >= 100) {
bot->metal -= 100; bot->disp_active = 1; bot->disp_hp = 100;
bot->disp_x = bot->x + 1.1f; bot->disp_y = bot->y; bot->disp_z = bot->z;
}
}
} else {
if (fabsf(bot->z) < 22.0f) {
if (!bot->disp_active && bot->metal >= 100) {
bot->metal -= 100; bot->disp_active = 1; bot->disp_hp = 100;
bot->disp_x = bot->x; bot->disp_y = bot->y; bot->disp_z = bot->z;
} else if (!bot->sentry_active && bot->metal >= 150) {
bot->metal -= 150; bot->sentry_active = 1; bot->sentry_hp = 150;
bot->sentry_x = bot->x; bot->sentry_y = bot->y; bot->sentry_z = bot->z; bot->sentry_yaw = bot->yaw;
}
}
}
}
                    if (bot->cls == 7) {
                        int heal_ally = -1;
                        float best_hurt = 999.0f;
                        if (bot->team == team && respawn_timer == 0) {
                            float dp = dist_2d(bot->x - px, bot->z - pz);
                            if (dp < 8.0f && (hp < max_hp || burn_timer > 0) && has_line_of_sight(bot->x, bot->y + 1.2f, bot->z, px, py + 1.2f, pz)) {
                                best_hurt = dp; heal_ally = -2;
                            }
                        }
                        for (int a = 0; a < MAX_BOTS; a++) {
                            Bot* ally = bots + a;
                            if (a != b && ally->active && ally->dead_timer == 0 && ally->team == bot->team) {
                                float da = dist_2d(bot->x - ally->x, bot->z - ally->z);
                                if (da < best_hurt && da < 8.0f && (ally->hp < ally->max_hp || ally->burn_timer > 0) &&
                                    has_line_of_sight(bot->x, bot->y + 1.2f, bot->z, ally->x, ally->y + 1.2f, ally->z)) {
                                    best_hurt = da; heal_ally = a;
                                }
                            }
                        }
                        if (heal_ally != -1 && (frame_tick % 10 == 0)) {
                            if (heal_ally == -2) {
                                hp += 3; if (hp > max_hp) hp = max_hp; burn_timer = 0;
                                spawn_tracer(bot->x, bot->y + 1.15f, bot->z, px, py + 1.15f, pz, (bot->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 4);
                            } else {
                                Bot* ally = bots + heal_ally;
                                ally->hp += 3; if (ally->hp > ally->max_hp) ally->hp = ally->max_hp; ally->burn_timer = 0;
                                spawn_tracer(bot->x, bot->y + 1.15f, bot->z, ally->x, ally->y + 1.15f, ally->z, (bot->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 4);
                            }
                            if (bot->uber_timer == 0 && bot->uber_charge < 100) bot->uber_charge += 2;
                            if (bot->uber_charge >= 100 && bot->hp < 95) { bot->uber_charge = 0; bot->uber_timer = 480; }
                        }
                    }
                    for (int p = 0; p < 6; p++) {
                        if (AT(health_boxes, p).timer == 0 && (bot->hp < bot->max_hp || bot->burn_timer > 0) &&
                            dist_2d(bot->x - AT(health_boxes, p).x, bot->z - AT(health_boxes, p).z) < 1.3f && fabsf(bot->y - AT(health_boxes, p).y) < 1.5f) {
                            bot->hp += bot->max_hp / 2; if (bot->hp > bot->max_hp) bot->hp = bot->max_hp;
                            bot->burn_timer = 0;
                            AT(health_boxes, p).timer = 300;
                        }
                        if (AT(ammo_boxes, p).timer == 0 && bot->ammo < bot->max_ammo &&
                            dist_2d(bot->x - AT(ammo_boxes, p).x, bot->z - AT(ammo_boxes, p).z) < 1.3f && fabsf(bot->y - AT(ammo_boxes, p).y) < 1.5f) {
                            bot->ammo = bot->max_ammo;
                            AT(ammo_boxes, p).timer = 300;
                        }
                    }
                    for (int lk = 0; lk < 2; lk++) {
                        if (AT(lockers, lk).team == bot->team && dist_2d(bot->x - AT(lockers, lk).x, bot->z - AT(lockers, lk).z) < 2.0f) {
                            bot->hp = bot->max_hp; bot->ammo = bot->max_ammo; bot->burn_timer = 0;
                        }
                    }
                    if (bot->team == team && disp_active && disp_hp > 0 && dist_2d(bot->x - disp_x, bot->z - disp_z) < 2.6f && fabsf(bot->y - disp_y) < 2.0f && (frame_tick % 30 == 0)) {
                        if (bot->hp < bot->max_hp) { bot->hp += 6; if (bot->hp > bot->max_hp) bot->hp = bot->max_hp; }
                        bot->burn_timer = 0;
                        bot->ammo = bot->max_ammo;
                    }
                    for (int a = 0; a < MAX_BOTS; a++) {
                        Bot* ally = bots + a;
                        if (ally->active && ally->team == bot->team && ally->disp_active && ally->disp_hp > 0 &&
                            dist_2d(bot->x - ally->disp_x, bot->z - ally->disp_z) < 2.6f && fabsf(bot->y - ally->disp_y) < 2.0f && (frame_tick % 30 == 0)) {
                            if (bot->hp < bot->max_hp) { bot->hp += 6; if (bot->hp > bot->max_hp) bot->hp = bot->max_hp; }
                            bot->burn_timer = 0;
                            bot->ammo = bot->max_ammo;
                            if (bot->cls == 6 && bot->metal < 200) { bot->metal += 25; if (bot->metal > 200) bot->metal = 200; }
                        }
                    }
                    int target_kind = 0;
                    int target_idx = -1;
                    float etx = 0.0f, ety = 0.0f, etz = 0.0f;
                    float best_ed = (bot->cls == 8 && bot->sniper_zoom) ? 46.0f : 34.0f;
                    float min_fov_dot = (bot->cls == 8 && bot->sniper_zoom) ? 0.86f : 0.15f;
                    float bfx_vis = sinf(bot->yaw), bfz_vis = cosf(bot->yaw);
                    if (bot->team != team && respawn_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
                        float dp = dist_2d(px - bot->x, pz - bot->z);
                        int spy_bumped = (cloak_active && dp < 1.15f && fabsf(py - bot->y) < 1.8f);
                        if (spy_bumped && cloak_active) {
                            cloak_active = 0;
                            strcpy(hud_msg, "BUMPED INTO ENEMY! REVEALED!");
                            msg_timer = 60;
                        }
                        if (!cloak_active || spy_bumped) {
                            float dotp = ((px - bot->x) / (dp + 0.001f)) * bfx_vis + ((pz - bot->z) / (dp + 0.001f)) * bfz_vis;
                            if (dp < best_ed && dotp > min_fov_dot && fabsf(py - bot->y) < 4.5f && has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, px, py + 1.3f, pz)) {
                                best_ed = dp; target_kind = 1; etx = px; ety = py; etz = pz;
                            }
                        }
                    }
                    for (int e = 0; e < MAX_BOTS; e++) {
                        Bot* eb = bots + e;
                        if (!eb->active || eb->dead_timer > 0 || eb->team == bot->team || is_in_spawn_zone(eb->x, eb->z, eb->team)) continue;
                        float de = dist_2d(eb->x - bot->x, eb->z - bot->z);
                        int eb_bumped = (eb->cloak_timer > 0 && de < 1.15f && fabsf(eb->y - bot->y) < 1.8f);
                        if (eb_bumped) eb->cloak_timer = 0;
                        if (eb->cloak_timer > 0 && !eb_bumped) continue;
                        float dote = ((eb->x - bot->x) / (de + 0.001f)) * bfx_vis + ((eb->z - bot->z) / (de + 0.001f)) * bfz_vis;
                        if (de < best_ed && dote > min_fov_dot && fabsf(eb->y - bot->y) < 4.5f && has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, eb->x, eb->y + 1.3f, eb->z)) {
                            best_ed = de; target_kind = 2; target_idx = e; etx = eb->x; ety = eb->y; etz = eb->z;
                        }
                    }
                    if (bot->team != team && sentry_active && sentry_hp > 0) {
                        float ds = dist_2d(sentry_x - bot->x, sentry_z - bot->z);
                        float dots = ((sentry_x - bot->x) / (ds + 0.001f)) * bfx_vis + ((sentry_z - bot->z) / (ds + 0.001f)) * bfz_vis;
                        if (ds < best_ed && dots > min_fov_dot && fabsf(sentry_y - bot->y) < 4.5f && has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, sentry_x, sentry_y + 0.8f, sentry_z)) {
                            best_ed = ds; target_kind = 3; etx = sentry_x; ety = sentry_y; etz = sentry_z;
                        }
                    }
                    if (bot->team != team && disp_active && disp_hp > 0) {
                        float dd = dist_2d(disp_x - bot->x, disp_z - bot->z);
                        float dotd = ((disp_x - bot->x) / (dd + 0.001f)) * bfx_vis + ((disp_z - bot->z) / (dd + 0.001f)) * bfz_vis;
                        if (dd < best_ed && dotd > min_fov_dot && fabsf(disp_y - bot->y) < 4.5f && has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, disp_x, disp_y + 0.8f, disp_z)) {
                            best_ed = dd; target_kind = 4; etx = disp_x; ety = disp_y; etz = disp_z;
                        }
                    }
                    for (int e = 0; e < MAX_BOTS; e++) {
                        Bot* eb = bots + e;
                        if (eb->team != bot->team && eb->disp_active && eb->disp_hp > 0) {
                            float dd = dist_2d(eb->disp_x - bot->x, eb->disp_z - bot->z);
                            float dotd = ((eb->disp_x - bot->x) / (dd + 0.001f)) * bfx_vis + ((eb->disp_z - bot->z) / (dd + 0.001f)) * bfz_vis;
                            if (dd < best_ed && dotd > min_fov_dot && fabsf(eb->disp_y - bot->y) < 4.5f && has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, eb->disp_x, eb->disp_y + 0.8f, eb->disp_z)) {
                                best_ed = dd; target_kind = 5; target_idx = e; etx = eb->disp_x; ety = eb->disp_y; etz = eb->disp_z;
                            }
                        }
                    }
                    if (bot->cls == 9 && target_kind != 0 && best_ed > 6.5f && bot->cloak_timer == 0 && (rand() % 120) == 0) {
                        bot->cloak_timer = 240;
                    }
                    int upper_map = (current_map == 1 || current_map == 2 || current_map == 3);
                    int on_balcony = (upper_map && bot->y > 2.6f && fabsf(bot->z) > 10.0f && fabsf(bot->z) < 17.5f);
                    if (bot->cls == 8) {
                        if (on_balcony || (target_kind != 0 && best_ed > 14.0f)) bot->sniper_zoom = 1;
else if (best_ed < 9.0f) bot->sniper_zoom = 0;
}
float gx = (bot->team == 1) ? gate_blu_x : gate_red_x;
float gz = (bot->team == 1) ? gate_blu_z : gate_red_z;
float e_ix = (bot->team == 1) ? intel_red_x : intel_blu_x;
float e_iz = (bot->team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (bot->team == 1) ? intel_blu_home_x : intel_red_home_x;
float h_iz = (bot->team == 1) ? intel_blu_home_z : intel_red_home_z;
float esign = (bot->team == 1) ? 1.0f : -1.0f;
float hsign = (bot->team == 1) ? -1.0f : 1.0f;
float tx = 0.0f, tz = 0.0f;
int low_hp = (bot->hp < (bot->max_hp * 45) / 100);
int low_ammo = (bot->ammo <= 0);
if (bot->wp == 0) {
tx = gx + ((bot->team == 1) ? 2.5f : -2.5f); tz = gz;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.3f) {
if (upper_map && (bot->cls == 8 || (b % 2 == 0))) bot->wp = 10;
else bot->wp = 1;
}
} else if (bot->wp == 10 && upper_map) {
tx = 12.5f * esign; tz = 21.5f * hsign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.8f) bot->wp = 11;
} else if (bot->wp == 11 && upper_map) {
tx = 12.5f * esign; tz = 15.0f * hsign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.8f) {
if (bot->cls == 8) bot->wp = 12;
else bot->wp = 13;
}
} else if (bot->wp == 12 && upper_map && bot->cls == 8) {
tx = 6.0f * esign; tz = 12.5f * hsign;
bot->sniper_zoom = 1;
if (target_kind != 0) bot->yaw = atan2f(etx - bot->x, etz - bot->z);
else bot->yaw = (bot->team == 1) ? 0.0f : 3.14159f;
} else if (bot->wp == 13 && upper_map) {
tx = 0.0f; tz = 12.5f * hsign;
if (dist_2d(bot->x - tx, bot->z - tz) < 2.2f) bot->wp = 14;
} else if (bot->wp == 14 && upper_map) {
tx = 0.0f; tz = 12.5f * esign;
if (dist_2d(bot->x - tx, bot->z - tz) < 2.2f) bot->wp = 2;
} else if (bot->cls == 7) {
int follow_found = 0;
float best_follow = 999.0f;
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ally = bots + a;
if (a != b && ally->active && ally->dead_timer == 0 && ally->team == bot->team && ally->cls != 7) {
float d = dist_2d(bot->x - ally->x, bot->z - ally->z);
int priority = (ally->hp < ally->max_hp) ? 0 : 100;
if (d + priority < best_follow) {
best_follow = d + priority;
tx = ally->x - sinf(ally->yaw) * 2.2f;
tz = ally->z - cosf(ally->yaw) * 2.2f;
follow_found = 1;
}
}
}
if (!follow_found && bot->team == team && respawn_timer == 0) {
tx = px + sinf(yaw) * 2.2f; tz = pz + cosf(yaw) * 2.2f;
}
} else if (bot->cls == 9 && target_kind != 0 && best_ed < 18.0f) {
float eyaw = (target_kind == 1) ? (yaw + 3.14159f) : ((target_kind == 2 && target_idx >= 0) ? AT(bots, target_idx).yaw : 0.0f);
tx = etx - sinf(eyaw) * 1.4f;
tz = etz - cosf(eyaw) * 1.4f;
} else if ((low_hp || low_ammo) && !bot->has_intel) {
int best_p = -1;
float best_pd = 999.0f;
for (int p = 0; p < 6; p++) {
if (low_hp && AT(health_boxes, p).timer == 0) {
float d = dist_2d(bot->x - AT(health_boxes, p).x, bot->z - AT(health_boxes, p).z);
if (d < best_pd && fabsf(bot->y - AT(health_boxes, p).y) < 2.2f) { best_pd = d; best_p = p; tx = AT(health_boxes, p).x; tz = AT(health_boxes, p).z; }
} else if (low_ammo && AT(ammo_boxes, p).timer == 0) {
float d = dist_2d(bot->x - AT(ammo_boxes, p).x, bot->z - AT(ammo_boxes, p).z);
if (d < best_pd && fabsf(bot->y - AT(ammo_boxes, p).y) < 2.2f) { best_pd = d; best_p = p; tx = AT(ammo_boxes, p).x; tz = AT(ammo_boxes, p).z; }
}
}
if (bot->team == team && disp_active && disp_hp > 0) {
float dd = dist_2d(bot->x - disp_x, bot->z - disp_z);
if (dd < best_pd && fabsf(bot->y - disp_y) < 2.2f) { best_pd = dd; best_p = 99; tx = disp_x; tz = disp_z; }
}
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ally = bots + a;
if (ally->team == bot->team && ally->disp_active && ally->disp_hp > 0) {
float dd = dist_2d(bot->x - ally->disp_x, bot->z - ally->disp_z);
if (dd < best_pd && fabsf(bot->y - ally->disp_y) < 2.2f) { best_pd = dd; best_p = 100 + a; tx = ally->disp_x; tz = ally->disp_z; }
}
}
if (best_p < 0) {
int lk = (bot->team == 1) ? 0 : 1;
tx = AT(lockers, lk).x + ((bot->team == 1) ? 1.2f : -1.2f);
tz = AT(lockers, lk).z;
}
} else if ((target_kind == 3 || target_kind == 4 || target_kind == 5) && best_ed > 6.5f) {
tx = etx; tz = etz;
} else if (bot->role == 1 && bot->cls == 6 && !bot->has_intel) {
float pat_x = h_ix + ((frame_tick / 180) % 2 == 0 ? -4.5f : 1.5f) * hsign;
float pat_z = h_iz - 1.5f * hsign;
if (bot->wp == 1) {
tx = -1.5f * hsign; tz = 34.5f * hsign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.6f) bot->wp = 2;
} else {
tx = pat_x; tz = pat_z;
}
} else if (target_kind != 0 && !bot->has_intel && best_ed > 5.5f && (b % 2 == 1)) {
tx = etx; tz = etz;
} else {
if (bot->has_intel) {
if (bot->wp == 4) {
tx = -1.5f * esign; tz = 34.5f * esign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.8f) bot->wp = 5;
} else if (bot->wp == 5) {
tx = 0.0f; tz = 0.0f;
if (dist_2d(bot->x - tx, bot->z - tz) < 2.8f) bot->wp = 6;
} else if (bot->wp == 6) {
tx = -1.5f * hsign; tz = 34.5f * hsign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.8f) bot->wp = 7;
} else {
tx = h_ix; tz = h_iz;
if (fabsf(bot->x - tx) < 2.7f && fabsf(bot->z - tz) < 2.0f) {
bot->has_intel = 0; bot->score += 10; bot->wp = 1;
if (bot->team == 1) { blu_caps++; intel_red_x = intel_red_home_x; intel_red_y = intel_red_home_y; intel_red_z = intel_red_home_z; intel_red_drop_timer = 0; }
else { red_caps++; intel_blu_x = intel_blu_home_x; intel_blu_y = intel_blu_home_y; intel_blu_z = intel_blu_home_z; intel_blu_drop_timer = 0; }
}
}
} else {
if (bot->wp == 1) {
tx = ((b % 3) - 1) * 2.2f; tz = 0.0f;
if (dist_2d(bot->x - tx, bot->z - tz) < 2.4f) bot->wp = 2;
} else if (bot->wp == 2) {
tx = -1.5f * esign; tz = 24.0f * esign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.8f) bot->wp = 3;
} else if (bot->wp == 3) {
tx = -1.5f * esign; tz = 34.5f * esign;
if (dist_2d(bot->x - tx, bot->z - tz) < 1.8f) bot->wp = 4;
} else {
tx = e_ix; tz = e_iz;
int already_taken = (team == bot->team && player_has_intel);
for (int k = 0; k < MAX_BOTS; k++) if (AT(bots, k).team == bot->team && AT(bots, k).has_intel) already_taken = 1;
if (!already_taken && fabsf(bot->x - tx) < 2.7f && fabsf(bot->z - tz) < 2.0f) {
bot->has_intel = 1; bot->wp = 4; bot->cloak_timer = 0;
if (bot->team == 1) intel_red_drop_timer = 0; else intel_blu_drop_timer = 0;
strcpy(hud_msg, (bot->team == team) ? "ALLY TOOK ENEMY INTEL!" : "ENEMY TOOK YOUR INTEL!");
msg_timer = 80;
}
}
}
}
                    float bdx = tx - bot->x, bdz = tz - bot->z;
                    float bdist = dist_2d(bdx, bdz);
                    float step = get_class_spd(bot->cls) * 0.72f;
                    if (bot->cls == 8 && bot->sniper_zoom && on_balcony) step *= 0.25f;
                    float vx = 0.0f, vz = 0.0f;
                    if (bdist > 0.25f) {
                        bot->yaw = atan2f(bdx, bdz);
                        bot->walk += 0.18f;
                        vx = (bdx / bdist) * step;
                        vz = (bdz / bdist) * step;
                    }
                    if (target_kind != 0 && setup_timer == 0 && !on_balcony) {
                        if (bot->dodge_timer == 0) {
                            bot->dodge_timer = 22 + (rand() % 28);
                            bot->dodge_dir = ((rand() % 2) == 0) ? 1.0f : -1.0f;
                        }
                        float aim_ang = atan2f(etx - bot->x, etz - bot->z);
                        float sx = cosf(aim_ang) * step * 0.65f * bot->dodge_dir;
                        float sz = -sinf(aim_ang) * step * 0.65f * bot->dodge_dir;
                        vx = vx * 0.65f + sx;
                        vz = vz * 0.65f + sz;
                        bot->walk += 0.14f;
                        if (bot->on_ground && bot->jump_cd == 0 && (rand() % 75) == 0) {
                            bot->vy = 0.21f;
                            bot->on_ground = 0;
                            bot->jump_cd = 65;
                        }
                    }
                    float nx = bot->x + vx;
                    float nz = bot->z + vz;
                    if (current_map == 3 && fabsf(nz) < 11.8f && fabsf(nx) > 3.5f) {
                        if (nx > 3.5f) { nx = 3.5f; vx = -0.05f; }
                        if (nx < -3.5f) { nx = -3.5f; vx = 0.05f; }
                    }
                    if (current_map == 0) {
                        if (dist_2d(nx + 5.5f, nz + 4.5f) < 2.8f) {
                            nx += (nx > -5.5f) ? 0.12f : -0.12f;
                            nz += (nz > -4.5f) ? 0.12f : -0.12f;
                        }
                        if (dist_2d(nx - 5.5f, nz - 4.5f) < 2.8f) {
                            nx += (nx > 5.5f) ? 0.12f : -0.12f;
                            nz += (nz > 4.5f) ? 0.12f : -0.12f;
                        }
                    }
                    int cx = check_collision(nx, bot->y, bot->z, 0.42f, 1.75f, bot->team, NULL);
                    int cz = check_collision(bot->x, bot->y, nz, 0.42f, 1.75f, bot->team, NULL);
                    if (!cx) bot->x = nx;
                    else {
                        if (bot->on_ground && bot->jump_cd == 0 && !check_collision(nx, bot->y + 0.65f, bot->z, 0.42f, 1.75f, bot->team, NULL)) {
                            bot->vy = 0.21f; bot->on_ground = 0; bot->jump_cd = 35;
                        } else {
                            float side = (bot->z < 0.0f) ? 0.10f : -0.10f;
                            if (!check_collision(bot->x, bot->y, bot->z + side, 0.42f, 1.75f, bot->team, NULL)) bot->z += side;
                        }
                    }
                    if (!cz) bot->z = nz;
                    else {
                        if (bot->on_ground && bot->jump_cd == 0 && !check_collision(bot->x, bot->y + 0.65f, nz, 0.42f, 1.75f, bot->team, NULL)) {
                            bot->vy = 0.21f; bot->on_ground = 0; bot->jump_cd = 35;
                        } else {
                            float side = (bot->x < 0.0f) ? 0.10f : -0.10f;
                            if (!check_collision(bot->x + side, bot->y, bot->z, 0.42f, 1.75f, bot->team, NULL)) bot->x += side;
                        }
                    }
                    if (frame_tick % 30 == 0) {
                        if (dist_2d(bot->x - bot->last_x, bot->z - bot->last_z) < 0.35f && setup_timer == 0 && !on_balcony) {
                            bot->stuck_timer += 1.0f;
                            if (bot->stuck_timer >= 2.0f) {
                                if (bot->on_ground) { bot->vy = 0.22f; bot->on_ground = 0; }
                                float rx_off = ((rand() % 3) - 1) * 1.1f;
                                float rz_off = ((rand() % 3) - 1) * 1.1f;
                                if (!check_collision(bot->x + rx_off, bot->y + 0.3f, bot->z + rz_off, 0.42f, 1.75f, bot->team, NULL)) {
                                    bot->x += rx_off; bot->z += rz_off;
                                }
                                bot->stuck_timer = 0.0f;
                            }
                        } else bot->stuck_timer = 0.0f;
                        bot->last_x = bot->x; bot->last_z = bot->z;
                    }
                    bot->vy -= 0.011f;
                    bot->y += bot->vy;
                    float bg_y = 0.0f;
                    check_collision(bot->x, bot->y, bot->z, 0.42f, 1.75f, bot->team, &bg_y);
                    if (bot->y <= bg_y) {
                        bot->y = bg_y;
                        bot->vy = 0.0f;
                        bot->on_ground = 1;
                    }
                    if (current_map == 4 && bot->uber_timer == 0 && bot->y < 1.8f) {
                        float saw1_x = sinf(intel_rot * 1.3f) * 4.0f;
                        float saw2_x = -sinf(intel_rot * 1.3f) * 4.0f;
                        if ((fabsf(bot->x - saw1_x) < 0.85f && fabsf(bot->z + 3.2f) < 0.65f) ||
                            (fabsf(bot->x - saw2_x) < 0.85f && fabsf(bot->z - 3.2f) < 0.65f)) {
                            bot->dead_timer = 600; bot->deaths++; bot->burn_timer = 0;
                            if (bot->has_intel) { drop_intel_at((bot->team == 1) ? 2 : 1, bot->x, bot->y, bot->z); bot->has_intel = 0; }
                            continue;
                        }
                    }
                    if (bot->y < -2.2f) {
                        bot->dead_timer = 600;
                        bot->deaths++;
                        bot->burn_timer = 0;
                        if (bot->has_intel) { drop_intel_at((bot->team == 1) ? 2 : 1, bot->x, 0.5f, bot->z); bot->has_intel = 0; }
                        continue;
                    }
                    if (target_kind != 0 && bot->cls != 7 && bot->fire_cd == 0 && bot->reload_timer == 0) {
                        if (bot->ammo <= 0 && bot->cls != 9) {
                            bot->reload_timer = 65;
                        } else {
                            int bdmg, bcd; float brange;
                            get_fair_weapon_stats(bot->cls, &bdmg, &bcd, &brange);
                            if (bot->cls == 9) brange = 2.4f;
                            int diff_cd = (bot_difficulty == 0) ? 14 : ((bot_difficulty == 1) ? 4 : 0);
                            int diff_acc = (bot_difficulty == 0) ? 45 : ((bot_difficulty == 1) ? 68 : 92);
                            if (best_ed <= brange) {
                                bot->yaw = atan2f(etx - bot->x, etz - bot->z);
                                bot->fire_cd = bcd + ((bot->cls == 3 || bot->cls == 5) ? 0 : diff_cd);
                                if (bot->cls != 9) bot->ammo--;
                                bot->cloak_timer = 0;
                                float bfx = sinf(bot->yaw), bfz = cosf(bot->yaw);
                                if (bot->cls == 2 || bot->cls == 4) {
                                    float rspd = (bot->cls == 2) ? 0.48f : 0.44f;
                                    float spx = (bot->cls == 4) ? (((rand() % 100) - 50) * 0.0018f) : 0.0f;
                                    float spz = (bot->cls == 4) ? (((rand() % 100) - 50) * 0.0018f) : 0.0f;
                                    float vy_shot = ((ety - bot->y) / (best_ed + 0.1f)) * rspd + ((bot->cls == 4) ? 0.14f : 0.0f);
                                    spawn_rocket(bot->x + bfx * 0.65f, bot->y + 1.25f, bot->z + bfz * 0.65f, (bfx + spx) * rspd, vy_shot, (bfz + spz) * rspd, bot->team, (bot->cls == 4) ? 1 : 0);
                                } else {
                                    if (bot->cls == 3) {
                                        for (int fl = 0; fl < 3; fl++) {
                                            float sp = ((rand() % 14) - 7) * 0.10f;
                                            spawn_tracer(bot->x + bfx * 0.55f, bot->y + 1.20f, bot->z + bfz * 0.55f, etx + sp, ety + 1.15f + sp, etz + sp, (fl == 0) ? 0xFF33EEFF : 0xEE2288FF, 5);
                                        }
                                    } else if (bot->cls != 9) {
                                        unsigned int tcol = (bot->team == 1) ? 0xEEFFDD66 : 0xEE6688FF;
                                        float aim_y = ety + ((target_kind >= 3) ? 0.72f : 1.15f);
                                        spawn_tracer(bot->x + bfx * 0.55f, bot->y + 1.20f, bot->z + bfz * 0.55f, etx, aim_y, etz, tcol, 3);
                                    }
                                    int acc = (bot->cls == 3) ? 90 : ((bot->cls == 5) ? diff_acc - 8 : diff_acc);
                                    if ((rand() % 100) < acc) {
                                        int raw_bdmg = (bot->cls == 8 && bot->sniper_zoom) ? 100 : bdmg;
                                        int hit_d = apply_distance_falloff(bot->cls, raw_bdmg, best_ed);
                                        if (target_kind == 3) {
                                            sentry_hp -= hit_d;
                                            if (sentry_hp <= 0) {
                                                sentry_active = 0;
                                                spawn_explosion(sentry_x, sentry_y + 0.6f, sentry_z);
                                                bot->score += 2;
                                                strcpy(hud_msg, "YOUR SENTRY WAS DESTROYED!");
                                                msg_timer = 100;
                                            }
} else if (target_kind == 4) {
disp_hp -= hit_d;
if (disp_hp <= 0) {
disp_active = 0;
spawn_explosion(disp_x, disp_y + 0.6f, disp_z);
bot->score += 1;
strcpy(hud_msg, "YOUR DISPENSER WAS DESTROYED!");
msg_timer = 100;
}
} else if (target_kind == 5 && target_idx >= 0) {
Bot* eb = bots + target_idx;
eb->disp_hp -= hit_d;
if (eb->disp_hp <= 0) {
eb->disp_active = 0;
spawn_explosion(eb->disp_x, eb->disp_y + 0.6f, eb->disp_z);
bot->score += 1;
}
} else if (target_kind == 1 && uber_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
if (bot->cls == 9) {
float pfx = -sinf(yaw), pfz = -cosf(yaw);
float to_p_x = (px - bot->x) / (best_ed + 0.001f);
float to_p_z = (pz - bot->z) / (best_ed + 0.001f);
if (to_p_x * pfx + to_p_z * pfz > 0.30f) hit_d = 999;
}
hp -= hit_d;
hurt_flash = 8;
if (bot->cls == 3) burn_timer = 150;
if (hp <= 0) {
hp = 0; p_deaths++; bot->kills++; bot->score += 2; respawn_timer = 600; spec_idx = 0; burn_timer = 0;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
strcpy(hud_msg, (hit_d >= 900) ? "BACKSTABBED BY ENEMY SPY!" : "YOU WERE KILLED!"); msg_timer = 100;
}
} else if (target_kind == 2 && target_idx >= 0) {
Bot* eb = bots + target_idx;
if (eb->uber_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team)) {
if (bot->cls == 9) {
float efx = sinf(eb->yaw), efz = cosf(eb->yaw);
float to_e_x = (eb->x - bot->x) / (best_ed + 0.001f);
float to_e_z = (eb->z - bot->z) / (best_ed + 0.001f);
if (to_e_x * efx + to_e_z * efz > 0.30f) hit_d = 999;
}
eb->hp -= hit_d;
if (bot->cls == 3) eb->burn_timer = 150;
if (eb->hp <= 0) {
eb->dead_timer = 600; eb->deaths++; eb->burn_timer = 0; bot->kills++; bot->score += 2;
if (eb->has_intel) { drop_intel_at(bot->team, eb->x, eb->y, eb->z); eb->has_intel = 0; }
}
}
}
}
}
if (bot->ammo <= 0 && bot->cls != 9) bot->reload_timer = 65;
}
}
}
}
if (blu_caps >= 3 || red_caps >= 3) {
int win = ((blu_caps >= 3 && team == 1) || (red_caps >= 3 && team == 2));
strcpy(hud_msg, win ? "VICTORY! 3 CAPTURES!" : "DEFEAT! ENEMY 3 CAPTURES!");
msg_timer = 180;
blu_caps = 0; red_caps = 0; player_has_intel = 0; setup_timer = intermission_sec * 60; burn_timer = 0;
reset_intel_positions();
px = (team == 1) ? spawn_blu_x : spawn_red_x;
pz = (team == 1) ? spawn_blu_z : spawn_red_z;
py = 0.0f; vy = 0.0f;
for (int b = 0; b < MAX_BOTS; b++) {
AT(bots, b).has_intel = 0; AT(bots, b).wp = 0; AT(bots, b).burn_timer = 0;
AT(bots, b).x = (AT(bots, b).team == 1) ? spawn_blu_x : spawn_red_x;
AT(bots, b).z = (AT(bots, b).team == 1) ? spawn_blu_z : spawn_red_z;
AT(bots, b).y = 0.0f;
}
}
for (int r = 0; r < MAX_ROCKETS; r++) {
Rocket* rk = rockets + r;
if (!rk->active) continue;
rk->fuse--;
rk->x += rk->vx; rk->y += rk->vy; rk->z += rk->vz;
int hit = 0;
if (rk->kind == 1) {
rk->vy -= 0.011f;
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
if (rk->fuse <= 0) hit = 1;
} else {
if (rk->fuse <= 0 || check_collision(rk->x, rk->y, rk->z, 0.15f, 0.15f, rk->team, NULL)) hit = 1;
}
if (rk->team != team && respawn_timer == 0 && !is_in_spawn_zone(px, pz, team) && fabsf(rk->x - px) < 0.85f && fabsf(rk->z - pz) < 0.85f && fabsf(rk->y - (py + 1.0f)) < 1.15f) hit = 1;
if (rk->team != team && sentry_active && fabsf(rk->x - sentry_x) < 0.85f && fabsf(rk->z - sentry_z) < 0.85f && fabsf(rk->y - (sentry_y + 0.6f)) < 1.0f) hit = 1;
if (rk->team != team && disp_active && fabsf(rk->x - disp_x) < 0.85f && fabsf(rk->z - disp_z) < 0.85f && fabsf(rk->y - (disp_y + 0.6f)) < 1.0f) hit = 1;
for (int b = 0; b < MAX_BOTS; b++) {
if (!AT(bots, b).dead_timer && AT(bots, b).team != rk->team && !is_in_spawn_zone(AT(bots, b).x, AT(bots, b).z, AT(bots, b).team) &&
fabsf(rk->x - AT(bots, b).x) < 0.85f && fabsf(rk->z - AT(bots, b).z) < 0.85f && fabsf(rk->y - (AT(bots, b).y + 1.0f)) < 1.15f) hit = 1;
}
if (hit || fabsf(rk->x) > 35.0f || fabsf(rk->z) > 55.0f) {
rk->active = 0;
spawn_explosion(rk->x, rk->y, rk->z);
if (rk->team == team && (player_class == 2 || player_class == 4) && respawn_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
float rdx = px - rk->x, rdy = (py + 0.8f) - rk->y, rdz = pz - rk->z;
float rdist = sqrtf(rdx * rdx + rdy * rdy + rdz * rdz);
if (rdist < 4.5f) {
float boost = (4.5f - rdist) / 4.5f;
vy = 0.32f + boost * 0.28f;
on_ground = 0; jump_count = 1;
float push_x = (rdx / (rdist + 0.1f)) * boost * 0.85f;
float push_z = (rdz / (rdist + 0.1f)) * boost * 0.85f;
if (!check_collision(px + push_x, py + 0.2f, pz, 0.42f, 1.75f, team, NULL)) px += push_x;
if (!check_collision(px, py + 0.2f, pz + push_z, 0.42f, 1.75f, team, NULL)) pz += push_z;
if (uber_timer == 0) {
hp -= (int)(45.0f * boost);
hurt_flash = 8;
if (hp <= 0) {
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; burn_timer = 0;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
strcpy(hud_msg, "BLEW YOURSELF UP!"); msg_timer = 100;
}
}
}
} else if (rk->team != team && respawn_timer == 0 && uber_timer == 0 && !is_in_spawn_zone(px, pz, team)) {
float rdist = dist_2d(px - rk->x, pz - rk->z);
if (rdist < 3.4f && fabsf(py - rk->y) < 2.6f) {
hp -= (rk->kind == 1) ? 75 : 65;
hurt_flash = 8;
if (hp <= 0) {
hp = 0; p_deaths++; respawn_timer = 600; spec_idx = 0; burn_timer = 0;
if (player_has_intel) { drop_intel_at((team == 1) ? 2 : 1, px, py, pz); player_has_intel = 0; }
strcpy(hud_msg, "YOU WERE KILLED!"); msg_timer = 100;
}
}
}
if (rk->team != team && sentry_active && dist_2d(sentry_x - rk->x, sentry_z - rk->z) < 3.4f) {
sentry_hp -= 65;
if (sentry_hp <= 0) {
sentry_active = 0;
spawn_explosion(sentry_x, sentry_y + 0.6f, sentry_z);
strcpy(hud_msg, "YOUR SENTRY WAS DESTROYED!");
msg_timer = 100;
}
}
if (rk->team != team && disp_active && dist_2d(disp_x - rk->x, disp_z - rk->z) < 3.4f) {
disp_hp -= 65;
if (disp_hp <= 0) {
disp_active = 0;
spawn_explosion(disp_x, disp_y + 0.6f, disp_z);
strcpy(hud_msg, "YOUR DISPENSER WAS DESTROYED!");
msg_timer = 100;
}
}
for (int b = 0; b < MAX_BOTS; b++) {
if (!AT(bots, b).dead_timer && AT(bots, b).team != rk->team && AT(bots, b).uber_timer == 0 && !is_in_spawn_zone(AT(bots, b).x, AT(bots, b).z, AT(bots, b).team) &&
dist_2d(AT(bots, b).x - rk->x, AT(bots, b).z - rk->z) < 3.4f &&
has_line_of_sight(rk->x, rk->y + 0.3f, rk->z, AT(bots, b).x, AT(bots, b).y + 1.0f, AT(bots, b).z)) {
int exp_dmg = (rk->kind == 1) ? 75 : 65;
AT(bots, b).hp -= exp_dmg;
if (rk->team == team) {
hit_marker = 12;
spawn_dmg_popup(AT(bots, b).x, AT(bots, b).y + 1.85f, AT(bots, b).z, exp_dmg);
}
if (AT(bots, b).hp <= 0) {
AT(bots, b).dead_timer = 600; AT(bots, b).deaths++; AT(bots, b).burn_timer = 0;
if (AT(bots, b).has_intel) { drop_intel_at(rk->team, AT(bots, b).x, AT(bots, b).y, AT(bots, b).z); AT(bots, b).has_intel = 0; }
if (rk->team == team) { p_kills++; p_score += 2; }
}
}
}
}
}
for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) AT(explosions, e).timer--;
for (int p = 0; p < MAX_DMG_POPUPS; p++) if (AT(dmg_popups, p).timer > 0) {
AT(dmg_popups, p).timer--;
AT(dmg_popups, p).y += 0.015f;
}
}
}
        sceGuStart(GU_DIRECT, dList);
        if (state == 4) {
            unsigned int sky = (current_map == 2) ? 0xFF3A1838 : ((current_map == 3) ? 0xFF1A100C : ((current_map == 4) ? 0xFF222832 : 0xFF8EC5F5));
            sceGuClearColor(sky); sceGuClearDepth(0);
            sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
            sceGuEnable(GU_DEPTH_TEST);
            float fov = (player_class == 8 && sniper_zoom && respawn_timer == 0) ? 24.0f : 65.0f;
            float eye_y = crouched ? 0.95f : 1.55f;
            float cam_x = px, cam_y = py + eye_y, cam_z = pz, cam_yaw = yaw, cam_pitch = pitch;
            if (respawn_timer > 0) {
                int found = -1;
                for (int k = 0; k < 4; k++) {
                    int idx = (spec_idx + k) % 4;
                    if (!AT(bots, idx).dead_timer) { found = idx; spec_idx = idx; break; }
                }
                if (found >= 0) {
                    Bot* sb = bots + found;
                    cam_yaw = sb->yaw + 3.14159f;
                    cam_pitch = -0.15f;
                    cam_x = sb->x + sinf(cam_yaw) * 2.4f;
                    cam_y = sb->y + 2.05f;
                    cam_z = sb->z + cosf(cam_yaw) * 2.4f;
                }
            } else if (cam_shake > 0.0f) {
                cam_x += (((rand() % 200) - 100) * 0.01f) * cam_shake;
                cam_y += (((rand() % 200) - 100) * 0.01f) * cam_shake;
            }
            sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
            sceGumPerspective(fov, 480.0f / 272.0f, 0.08f, 180.0f);
            sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
            sceGumRotateX(-cam_pitch); sceGumRotateY(-cam_yaw);
            ScePspFVector3 cam = { -cam_x, -cam_y, -cam_z };
            sceGumTranslate(&cam);
            sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
            draw_skybox(current_map, cam_x, cam_y, cam_z, intel_rot);
            for (int i = 0; i < map_count; i++) {
                MapBox* mb = map_boxes + i;
                if (mb->gate_team != 0 && setup_timer == 0) continue;
                draw_3d_box(mb->x, mb->y, mb->z, mb->sx, mb->sy, mb->sz, mb->ct, mb->cs);
            }
            if (current_map == 4) {
                float saw1_x = sinf(intel_rot * 1.3f) * 4.0f;
                float saw2_x = -sinf(intel_rot * 1.3f) * 4.0f;
                draw_sawmill_blade(saw1_x, 0.72f, -3.2f, intel_rot * 9.0f);
                draw_sawmill_blade(saw2_x, 0.72f,  3.2f, -intel_rot * 9.0f);
                for (int rn = 0; rn < 28; rn++) {
                    float rx_d = cam_x + (((rn * 37 + frame_tick * 3) % 24) - 12) * 1.1f;
                    float rz_d = cam_z + (((rn * 53 + frame_tick * 5) % 24) - 12) * 1.1f;
                    float ry_d = 9.0f - (float)((frame_tick * 7 + rn * 19) % 90) * 0.10f;
                    Vertex3D* rv = (Vertex3D*)sceGuGetMemory(2 * sizeof(Vertex3D));
                    set_v3d(rv, 0, 0x88DDBB99, rx_d, ry_d, rz_d);
                    set_v3d(rv, 1, 0x44DDBB99, rx_d + 0.05f, ry_d - 0.55f, rz_d);
                    sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, rv);
                }
            }
            for (int i = 0; i < 6; i++) {
                if (AT(ammo_boxes, i).timer == 0) {
                    sceGumPushMatrix();
                    ScePspFVector3 ap = { AT(ammo_boxes, i).x, AT(ammo_boxes, i).y + sinf(intel_rot * 1.5f) * 0.04f, AT(ammo_boxes, i).z };
                    sceGumTranslate(&ap);
                    sceGumRotateY(intel_rot);
                    draw_3d_box(0, 0, 0, 0.52f, 0.38f, 0.38f, 0xFF44AA55, 0xFF287735);
                    draw_3d_box(0, 0.20f, 0, 0.36f, 0.03f, 0.14f, 0xFF33B5E5, 0xFF2288AA);
                    sceGumPopMatrix();
                }
                if (AT(health_boxes, i).timer == 0) {
                    sceGumPushMatrix();
                    ScePspFVector3 hp_pos = { AT(health_boxes, i).x, AT(health_boxes, i).y + sinf(intel_rot * 1.5f + 1.0f) * 0.04f, AT(health_boxes, i).z };
                    sceGumTranslate(&hp_pos);
                    sceGumRotateY(-intel_rot);
                    draw_3d_box(0, 0, 0, 0.52f, 0.42f, 0.52f, 0xFFEEEEEE, 0xFFCCCCCC);
                    draw_3d_box(0, 0.22f, 0, 0.34f, 0.04f, 0.12f, 0xFF2222DD, 0xFF2222DD);
                    draw_3d_box(0, 0.22f, 0, 0.12f, 0.04f, 0.34f, 0xFF2222DD, 0xFF2222DD);
                    sceGumPopMatrix();
                }
            }
            for (int i = 0; i < 2; i++) draw_resupply_locker(AT(lockers, i).x, AT(lockers, i).y, AT(lockers, i).z, AT(lockers, i).team);
            int blu_taken = (team == 2 && player_has_intel);
            int red_taken = (team == 1 && player_has_intel);
            for (int b = 0; b < MAX_BOTS; b++) {
                if (AT(bots, b).team == 2 && AT(bots, b).has_intel) blu_taken = 1;
                if (AT(bots, b).team == 1 && AT(bots, b).has_intel) red_taken = 1;
            }
            if (!blu_taken) draw_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1, intel_rot);
            if (!red_taken) draw_briefcase(intel_red_x, intel_red_y, intel_red_z, 2, intel_rot);
            if (sentry_active) draw_sentry(sentry_x, sentry_y, sentry_z, team, sentry_yaw, sentry_cd > 6, 0);
            if (disp_active) draw_dispenser(disp_x, disp_y, disp_z, team, disp_yaw, 0);
            if (player_class == 6 && pda_open && respawn_timer == 0) {
                float gx = px - sinf(yaw) * 1.8f, gz = pz - cosf(yaw) * 1.8f;
                if (build_choice == 0) draw_sentry(gx, py, gz, team, yaw + 3.14159f, 0, 1);
                else draw_dispenser(gx, py, gz, team, yaw + 3.14159f, 1);
            }
            if (healing_target >= 0 && !AT(bots, healing_target).dead_timer) {
                unsigned int bc = (team == 1) ? 0xCCFFAA33 : 0xCC3344FF;
                for (int s = 1; s <= 6; s++) {
                    float t = s / 7.0f;
                    draw_3d_box(px + (AT(bots, healing_target).x - px)*t, py + 1.25f + (AT(bots, healing_target).y - py)*t, pz + (AT(bots, healing_target).z - pz)*t, 0.14f, 0.14f, 0.14f, bc, bc);
                }
            }
            draw_tracers();
            if (tracers) {
                for (int i = 0; i < MAX_TRACERS; i++) {
                    if (AT(tracers, i).timer > 0) AT(tracers, i).timer--;
                }
            }
            for (int b = 0; b < MAX_BOTS; b++) {
                Bot* bot = bots + b;
                if (bot->sentry_active && bot->sentry_hp > 0) {
                    draw_sentry(bot->sentry_x, bot->sentry_y, bot->sentry_z, bot->team, bot->sentry_yaw, bot->sentry_cd > 12, 0);
                }
                if (bot->disp_active && bot->disp_hp > 0) {
                    draw_dispenser(bot->disp_x, bot->disp_y, bot->disp_z, bot->team, bot->yaw, 0);
                }
                if (!bot->dead_timer && (bot->cloak_timer == 0 || bot->team == team)) {
                    sceGumPushMatrix();
                    ScePspFVector3 bp = { bot->x, bot->y, bot->z };
                    sceGumTranslate(&bp);
                    sceGumRotateY(bot->yaw);
                    int b_uber = (bot->uber_timer > 0 || (b == healing_target && uber_timer > 0)) ? 1 : 0;
                    draw_character_model(bot->cls, bot->team, b_uber, bot->walk, 1);
                    if (bot->burn_timer > 0) {
                        float fl = 0.24f + sinf(intel_rot * 8.0f + b) * 0.08f;
                        draw_3d_box(0.0f, 1.15f, 0.0f, fl, 0.55f, fl, 0xAA2288FF, 0xAA1144FF);
                    }
                    if (bot->has_intel) draw_briefcase(0.0f, 1.15f, -0.28f, (bot->team == 1) ? 2 : 1, 0.0f);
                    sceGumPopMatrix();
                }
            }
            for (int r = 0; r < MAX_ROCKETS; r++) if (AT(rockets, r).active) {
                if (AT(rockets, r).kind == 1) draw_3d_box(AT(rockets, r).x, AT(rockets, r).y, AT(rockets, r).z, 0.24f, 0.24f, 0.24f, (AT(rockets, r).team == 1) ? 0xFFFFAA33 : 0xFF3344FF, 0xFF333333);
                else draw_3d_box(AT(rockets, r).x, AT(rockets, r).y, AT(rockets, r).z, 0.22f, 0.22f, 0.35f, 0xFF33AAFF, 0xFF2266DD);
            }
            for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) {
                float s = (13 - AT(explosions, e).timer) * 0.22f;
                draw_3d_box(AT(explosions, e).x, AT(explosions, e).y, AT(explosions, e).z, s, s, s, 0xAA3399FF, 0xAA1144EE);
            }
            sceGuClear(GU_DEPTH_BUFFER_BIT);
            if (respawn_timer == 0) draw_viewmodel(player_class, team, walk_bob, recoil, reload_timer, pda_open, build_choice, cloak_active, sniper_zoom, backstab_ready, minigun_angle);
            sceGuDisable(GU_DEPTH_TEST);

            for (int p = 0; p < MAX_DMG_POPUPS; p++) if (AT(dmg_popups, p).timer > 0) {
                int sx2, sy2;
                if (project_to_screen(AT(dmg_popups, p).x, AT(dmg_popups, p).y, AT(dmg_popups, p).z, cam_x, cam_y, cam_z, cam_yaw, cam_pitch, &sx2, &sy2)) {
                    sprintf(buf, "-%d", AT(dmg_popups, p).dmg);
                    draw_text_gu(sx2 - 12, sy2, buf, 0xFF2222FF, 1);
                }
            }

            if (player_class == 8 && sniper_zoom && respawn_timer == 0) {
                draw_rect(0, 0, 124, 272, 0xFF050505);
                draw_rect(356, 0, 124, 272, 0xFF050505);
                draw_rect(124, 0, 232, 20, 0xFF050505);
                draw_rect(124, 252, 232, 20, 0xFF050505);
                for (int sy = 20; sy < 252; sy += 2) {
                    float dy = (float)(sy - 136);
                    float dx = sqrtf(116.0f * 116.0f - dy * dy);
                    int x_l = 240 - (int)dx;
                    int x_r = 240 + (int)dx;
                    if (x_l > 124) draw_rect(124, sy, x_l - 124, 2, 0xFF050505);
                    if (x_r < 356) draw_rect(x_r, sy, 356 - x_r, 2, 0xFF050505);
                }
                draw_rect(124, 136, 232, 1, 0xAA000000);
draw_rect(240, 20, 1, 232, 0xAA000000);
draw_rect(238, 134, 5, 5, (team == 1) ? 0xFFFF8822 : 0xFF2222FF);
} else if (respawn_timer == 0) {
draw_rect(238, 132, 4, 8, hit_marker ? 0xFF2222FF : COL_WHITE);
draw_rect(236, 134, 8, 4, hit_marker ? 0xFF2222FF : COL_WHITE);
}
if (hurt_flash > 0) {
draw_rect(0, 0, 480, 10, 0x882222EE);
draw_rect(0, 262, 480, 10, 0x882222EE);
draw_rect(0, 10, 10, 252, 0x882222EE);
draw_rect(470, 10, 10, 252, 0x882222EE);
draw_box_outline(0, 0, 480, 272, 0xFF2222FF);
draw_box_outline(1, 1, 478, 270, 0xFF2222FF);
} else if (burn_timer > 0) {
draw_box_outline(2, 2, 476, 268, 0xFF2288FF);
draw_box_outline(3, 3, 474, 266, 0xFF2288FF);
} else if (uber_timer > 0) {
draw_box_outline(2, 2, 476, 268, (team == 1) ? 0xFFFFCC44 : 0xFF4444FF);
} else if (cloak_active) {
draw_box_outline(2, 2, 476, 268, 0x88CCCCCC);
}
if (setup_timer > 0) {
int sec = (setup_timer + 59) / 60;
draw_panel(190, 6, 100, 18, COL_PANEL2);
sprintf(buf, "SETUP  0:%02d", sec);
draw_text_centered(190, 100, 11, buf, COL_ORANGE, 1);
}
if (intel_blu_drop_timer > 0 || intel_red_drop_timer > 0) {
draw_panel(165, 28, 150, 16, COL_PANEL2);
int dt_sec = ((intel_blu_drop_timer > intel_red_drop_timer) ? intel_blu_drop_timer : intel_red_drop_timer + 59) / 60;
sprintf(buf, "DROPPED INTEL: %ds", dt_sec);
draw_text_centered(165, 150, 32, buf, COL_ORANGE, 1);
}
if (player_class == 7 && healing_target >= 0 && respawn_timer == 0) {
Bot* pat = bots + healing_target;
draw_panel(150, 162, 180, 26, (team == 1) ? 0xEE6A4224 : 0xEE24246A);
sprintf(buf, "PATIENT: %s", pat->name);
draw_text_centered(150, 180, 166, buf, COL_WHITE, 1);
sprintf(buf, "HP: %d / %d", pat->hp, pat->max_hp);
draw_text_centered(150, 180, 177, buf, COL_GREEN, 1);
}
draw_panel(8, 224, 118, 40, (team == 1) ? 0xDD6A4224 : 0xDD24246A);
draw_rect(18, 232, 10, 24, (hp < 50) ? 0xFF2222EE : 0xFFEEEEEE);
draw_rect(11, 239, 24, 10, (hp < 50) ? 0xFF2222EE : 0xFFEEEEEE);
sprintf(buf, "%d", hp);
draw_text_centered(38, 84, 230, buf, (hp < 50) ? 0xFF3333FF : COL_WHITE, 1);
draw_text_centered(38, 84, 247, burn_timer > 0 ? "BURNING!" : (crouched ? "CROUCHED" : get_class_short(player_class)), burn_timer > 0 ? 0xFF2288FF : COL_CREAM, 1);
draw_panel(182, 244, 116, 20, COL_PANEL2);
draw_rect(188, 248, 28, 12, COL_BLU);
draw_rect(264, 248, 28, 12, COL_RED);
sprintf(buf, "%d", blu_caps); draw_text_centered(188, 28, 251, buf, COL_WHITE, 1);
sprintf(buf, "%d", red_caps); draw_text_centered(264, 28, 251, buf, COL_WHITE, 1);
draw_text_centered(216, 48, 251, "CTF (3)", COL_CREAM, 1);
draw_panel(340, 224, 132, 40, (team == 1) ? 0xDD6A4224 : 0xDD24246A);
if (player_class == 5) {
sprintf(buf, "%d / %d", clip, reserve);
draw_text_centered(340, 132, 230, buf, COL_WHITE, 1);
draw_text_centered(340, 132, 247, (minigun_spin >= 0.85f) ? "SPIN: READY" : "HOLD L: SPIN", COL_CREAM, 1);
} else if (player_class == 6) {
sprintf(buf, "%d/%d  MTL:%d", clip, reserve, metal);
draw_text_centered(340, 132, 230, buf, COL_WHITE, 1);
if (pda_open) {
draw_text_centered(340, 132, 247, (build_choice == 0) ? "</>: SENTRY (150)" : "</>: DISPENSER (100)", COL_ORANGE, 1);
} else {
draw_text_centered(340, 132, 247, "L: BLUEPRINT", COL_CREAM, 1);
}
} else if (player_class == 7) {
sprintf(buf, "UBER: %d%%", uber_charge);
draw_text_centered(340, 132, 230, buf, (uber_charge >= 100 || uber_timer > 0) ? 0xFF44EEFF : COL_WHITE, 1);
draw_text_centered(340, 132, 247, uber_timer > 0 ? "INVULNERABLE!" : (healing_target >= 0 ? "HEALING ALLY" : "R: HEAL ALLY"), COL_CREAM, 1);
} else if (player_class == 8) {
sprintf(buf, "%d / %d", clip, reserve);
draw_text_centered(340, 132, 230, buf, COL_WHITE, 1);
draw_text_centered(340, 132, 247, sniper_zoom ? "SCOPE: 2X DMG" : "L: SNIPER SCOPE", COL_CREAM, 1);
} else if (player_class == 9) {
sprintf(buf, "CLOAK: %d%%", cloak_energy / 2);
draw_text_centered(340, 132, 230, buf, cloak_active ? 0xFF44EEFF : COL_WHITE, 1);
draw_text_centered(340, 132, 247, backstab_ready ? "BACKSTAB!" : "L: CLOAK | R: STAB", backstab_ready ? 0xFF3333FF : COL_CREAM, 1);
} else {
sprintf(buf, "%d / %d", clip, reserve);
draw_text_centered(340, 132, 230, buf, COL_WHITE, 1);
draw_text_centered(340, 132, 247, reload_timer > 0 ? "RELOADING..." : "L/R: RELOAD", COL_GRAY, 1);
}
if (pad.Buttons & PSP_CTRL_SELECT) {
draw_panel(24, 14, 432, 242, 0xF01C1917);
draw_rect(32, 20, 204, 22, COL_BLU);
draw_rect(244, 20, 204, 22, COL_RED);
draw_text_centered(32, 204, 27, "BLU TEAM (5)", COL_WHITE, 1);
draw_text_centered(244, 204, 27, "RED TEAM (5)", COL_WHITE, 1);
for (int r = 0; r < 5; r++) {
draw_rect(32, 48 + r * 22, 204, 19, (r % 2 == 0) ? 0x44FFFFFF : 0x22FFFFFF);
draw_rect(244, 48 + r * 22, 204, 19, (r % 2 == 0) ? 0x44FFFFFF : 0x22FFFFFF);
}
int px_col = (team == 1) ? 38 : 250;
sprintf(buf, "YOU (%s)   %d", get_class_short(player_class), p_score);
draw_text_gu(px_col, 53, buf, COL_ORANGE, 1);
int b_row = 1, r_row = 0;
if (team == 2) { b_row = 0; r_row = 1; }
for (int b = 0; b < MAX_BOTS; b++) {
if (AT(bots, b).team == 1 && b_row < 5) {
sprintf(buf, "%-10s %d", AT(bots, b).name, AT(bots, b).score);
draw_text_gu(38, 53 + b_row * 22, buf, COL_WHITE, 1);
b_row++;
} else if (AT(bots, b).team == 2 && r_row < 5) {
sprintf(buf, "%-10s %d", AT(bots, b).name, AT(bots, b).score);
draw_text_gu(250, 53 + r_row * 22, buf, COL_WHITE, 1);
r_row++;
}
}
draw_panel(32, 168, 416, 78, COL_PANEL2);
sprintf(buf, "Kills: %d   Deaths: %d   Captures: %d/%d", p_kills, p_deaths, blu_caps, red_caps);
draw_text_gu(42, 180, buf, COL_CREAM, 1);
draw_text_gu(42, 198, "Server: TF2 PSP Local 5v5 (First to 3)", COL_GRAY, 1);
sprintf(buf, "Map: %s  |  Difficulty: %s", get_map_name(current_map), (bot_difficulty == 0) ? "EASY" : ((bot_difficulty == 1) ? "MEDIUM" : "HARD"));
draw_text_gu(42, 216, buf, COL_ORANGE, 1);
} else {
if (backstab_ready && player_class == 9 && respawn_timer == 0) draw_text_centered(0, 480, 152, "[ BACKSTAB READY ]", 0xFF3333FF, 1);
if (msg_timer > 0) draw_text_centered(0, 480, 48, hud_msg, COL_ORANGE, 1);
if (respawn_timer > 0) {
int rsec = (respawn_timer + 59) / 60;
draw_panel(115, 36, 250, 36, COL_PANEL2);
sprintf(buf, "RESPAWN IN %ds | SPECTATING %s", rsec, AT(bots, spec_idx).name);
draw_text_centered(115, 250, 43, buf, 0xFF3333FF, 1);
draw_text_centered(115, 250, 57, "L / R: SWITCH ALLY CAMERA", COL_GRAY, 1);
}
if (paused) {
draw_panel(160, 75, 160, 120, COL_PANEL);
draw_text_centered(160, 160, 84, "PAUSED", COL_CREAM, 1);
draw_tf_button(175, 102, 130, 22, "RESUME", pause_sel == 0, COL_DARK);
draw_tf_button(175, 130, 130, 22, "CHANGE CLASS", pause_sel == 1, COL_DARK);
draw_tf_button(175, 158, 130, 22, "MAIN MENU", pause_sel == 2, COL_DARK);
}
}
} else if (state == 0) {
sceGuClearColor(0xFF2D2B2A);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_text_gu(16, 16, "TEAM FORTRESS 2", COL_CREAM, 2);
draw_tf_button(280, 10, 116, 24, "FIND A GAME", menu_drawer == 0 && top_sel == 0, COL_GREEN);
draw_tf_button(404, 10, 62,  24, "QUIT",        menu_drawer == 0 && top_sel == 1, COL_DARK);
draw_tf_button(378, 240, 88, 24, "OPTIONS",     menu_drawer == 0 && top_sel == 2, COL_PANEL);
draw_panel(16, 54, 210, 174, COL_PANEL);
draw_text_gu(26, 66, "LATEST UPDATE", COL_CREAM, 1);
draw_text_gu(26, 86,  "- Sawmill Map + Rain + Saws", COL_GRAY, 1);
draw_text_gu(26, 102, "- 2Fort & 2Fort Invasion", COL_GRAY, 1);
draw_text_gu(26, 118, "- Engi Dispenser & Yellow Glove", COL_GRAY, 1);
draw_text_gu(26, 134, "- Spy Backstab Anim & Stealth", COL_GRAY, 1);
draw_text_gu(26, 150, "- Sniper Scope 2x DMG + AI", COL_GRAY, 1);
draw_text_gu(26, 166, "- 10s Dropped Intel & Jumps", COL_GRAY, 1);
draw_text_gu(26, 182, "- Saved Settings & Playtime", COL_GRAY, 1);
if (menu_drawer == 1) {
draw_panel(242, 54, 224, 150, COL_PANEL2);
draw_text_centered(242, 224, 68, "SELECT GAME MODE", COL_CREAM, 1);
draw_tf_button(256, 106, 196, 36, "CASUAL (5V5)", 1, COL_ORANGE);
} else if (menu_drawer == 2) {
draw_panel(242, 54, 224, 170, COL_PANEL2);
draw_text_centered(242, 224, 68, "CASUAL MODES", COL_CREAM, 1);
draw_tf_button(256, 98,  196, 34, "CAPTURE THE FLAG", menu_sel == 0, COL_DARK);
draw_tf_button(256, 144, 196, 34, "KING OF THE HILL (LOCKED)", menu_sel == 1, 0xFF1A1817);
if (menu_sel == 1) draw_text_centered(242, 224, 192, "Mode not available yet", 0xFF4466FF, 1);
} else if (menu_drawer == 3) {
draw_panel(242, 46, 224, 190, COL_PANEL2);
draw_text_centered(242, 224, 54, "CAPTURE THE FLAG MAPS", COL_CREAM, 1);
draw_tf_button(256, 72,  196, 22, "CTF_TURBINE",        menu_sel == 0, COL_DARK);
draw_tf_button(256, 98,  196, 22, "CTF_2FORT",          menu_sel == 1, COL_DARK);
draw_tf_button(256, 124, 196, 22, "CTF_2FORT_INVASION", menu_sel == 2, COL_DARK);
draw_tf_button(256, 150, 196, 22, "CTF_DOUBLECROSS",    menu_sel == 3, COL_DARK);
draw_tf_button(256, 176, 196, 22, "CTF_SAWMILL",        menu_sel == 4, COL_DARK);
draw_tf_button(256, 202, 196, 22, "CTF_WELL",           menu_sel == 5, COL_DARK);
} else if (menu_drawer == 4) {
draw_panel(242, 54, 224, 176, COL_PANEL2);
draw_text_centered(242, 224, 64, "OPTIONS (AUTO-SAVED)", COL_ORANGE, 1);
const char* dnames[3] = { "EASY", "MEDIUM", "HARD" };
sprintf(buf, "BOTS: < %s >", dnames[bot_difficulty]);
draw_tf_button(256, 88,  196, 28, buf, menu_sel == 0, COL_DARK);
sprintf(buf, "INTERMISSION: < %ds >", intermission_sec);
draw_tf_button(256, 124, 196, 28, buf, menu_sel == 1, COL_DARK);
draw_tf_button(256, 162, 196, 26, "BACK", menu_sel == 2, COL_GREEN);
draw_text_centered(242, 224, 204, "LEFT/RIGHT: Change Value", COL_GRAY, 1);
}
if (quit_confirm) {
draw_panel(115, 82, 250, 108, 0xF5252220);
draw_text_centered(115, 250, 106, "QUIT TEAM FORTRESS 2?", COL_CREAM, 1);
draw_tf_button(135, 148, 95, 24, "YES", menu_sel == 0, COL_DARK);
draw_tf_button(250, 148, 95, 24, "NO",  menu_sel == 1, COL_DARK);
}
draw_text_gu(16, 254, "ARROWS: Navigate   X: Select   O: Back", COL_GRAY, 1);
} else if (state == 1) {
sceGuClearColor(0xFF221E1B);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(16, 12, 448, 52, COL_PANEL);
draw_text_gu(28, 22, "JOINING 5V5 MATCH...", COL_GRAY, 1);
draw_text_gu(28, 40, get_map_name(current_map), COL_CREAM, 1);
draw_panel(16, 72, 448, 188, COL_PANEL);
draw_text_gu(28, 82, "CLASS PLAYTIME (SAVED)", COL_CREAM, 1);
int max_s = 1;
for (int i = 1; i <= 9; i++) if (AT(class_play_sec, i) > max_s) max_s = AT(class_play_sec, i);
for (int i = 1; i <= 9; i++) {
int y_row = 100 + (i - 1) * 16;
int m = AT(class_play_sec, i) / 60, s = AT(class_play_sec, i) % 60;
sprintf(buf, "%02d:%02d", m, s);
draw_text_gu(28, y_row + 2, buf, COL_WHITE, 1);
int bw = (AT(class_play_sec, i) * 260) / max_s;
if (bw > 0) draw_rect(72, y_row, bw, 11, (i % 2 == 1) ? 0xFF4C8CE0 : 0xFF66A4F0);
draw_text_gu(78 + bw, y_row + 2, get_class_short(i), COL_CREAM, 1);
}
int prog = ((150 - load_timer) * 180) / 150;
draw_text_gu(272, 22, "LOADING MAP...", COL_CREAM, 1);
draw_rect(272, 40, 180, 10, COL_DARK);
draw_rect(272, 40, prog, 10, COL_GREEN);
} else if (state == 2) {
sceGuClearColor(0xFF282420);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(22, 14, 436, 244, COL_PANEL2);
draw_text_centered(22, 436, 24, "CHOOSE A TEAM", COL_CREAM, 1);
for (int d = 0; d < 3; d++) {
int dx = 46 + d * 134;
int sel = (door_sel == d);
unsigned int dc = (d == 0) ? 0xFF45423E : ((d == 1) ? 0xFF9C5E2E : 0xFF32329C);
const char* dtitle = (d == 0) ? "RANDOM" : ((d == 1) ? "BLU" : "RED");
draw_rect(dx, 48, 118, 180, dc);
draw_rect(dx + 14, 64, 90, 56, 0x55181818);
draw_rect(dx + 96, 142, 10, 16, 0xFFBBBBBB);
draw_box_outline(dx - 2, 46, 122, 184, sel ? COL_ORANGE : COL_BORDER);
if (sel) draw_box_outline(dx - 3, 45, 124, 186, COL_WHITE);
draw_text_centered(dx, 118, 88, dtitle, COL_WHITE, 1);
}
draw_text_centered(22, 436, 240, "LEFT/RIGHT: Door   X: Enter", COL_GRAY, 1);
} else if (state == 3) {
sceGuClearColor(0xFF282420);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(12, 8, 456, 256, COL_PANEL2);
draw_text_centered(20,  142, 14, "OFFENSE", COL_GRAY, 1);
draw_text_centered(167, 142, 14, "DEFENSE", COL_GRAY, 1);
draw_text_centered(314, 142, 14, "SUPPORT", COL_GRAY, 1);
for (int i = 1; i <= 9; i++) {
int bx = 20 + (i - 1) * 49;
draw_rect(bx, 28, 44, 24, (char_sel == i) ? COL_ORANGE : COL_DARK);
draw_box_outline(bx, 28, 44, 24, (char_sel == i) ? COL_WHITE : COL_BORDER);
sprintf(buf, "%d", i);
draw_text_centered(bx, 44, 36, buf, COL_WHITE, 1);
}
draw_panel(210, 72, 244, 138, COL_BOARD);
draw_box_outline(210, 72, 244, 138, 0xFF7A6A58);
draw_text_gu(224, 84, get_class_name(char_sel), COL_ORANGE, 1);
sprintf(buf, "HP: %d", get_class_hp(char_sel));
draw_text_gu(224, 106, buf, COL_WHITE, 1);
draw_text_gu(224, 130, get_class_tip(char_sel), COL_CREAM, 1);
draw_text_gu(224, 162, "Stick: Look | [] O A X: Move", COL_GRAY, 1);
draw_text_gu(224, 180, "Up: Jump | Down: Crouch | L/R", COL_GRAY, 1);
draw_tf_button(318, 224, 136, 26, "DEPLOY (X)", 1, COL_GREEN);
sceGuEnable(GU_DEPTH_TEST);
sceGuClearDepth(0);
sceGuClear(GU_DEPTH_BUFFER_BIT);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(50.0f, 480.0f / 272.0f, 0.15f, 20.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
ScePspFVector3 cp = { -0.95f, -0.95f, -3.1f };
sceGumTranslate(&cp);
sceGumRotateY(intel_rot * 0.5f);
intel_rot += 0.03f;
draw_character_model(char_sel, team, 0, 0.0f, 1);
sceGuDisable(GU_DEPTH_TEST);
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
