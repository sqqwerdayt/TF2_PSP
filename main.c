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
#define MAX_MAP_BOXES  250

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
float intel_blu_home_x = 8.0f, intel_blu_home_z = -38.0f;
float intel_red_home_x = -8.0f, intel_red_home_z = 38.0f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;
int intel_blu_at_home = 1, intel_red_at_home = 1;
int intel_blu_drop_timer = 0, intel_red_drop_timer = 0;

void load_playtime_stats(int* arr) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_stats.dat", PSP_O_RDONLY, 0777);
    if (fd >= 0) {
        int* save_buf = (int*)malloc(12 * sizeof(int));
        int rd = sceIoRead(fd, save_buf, 12 * sizeof(int));
        sceIoClose(fd);
        if (rd >= 10 * (int)sizeof(int)) {
            for (int i = 0; i < 10; i++) AT(arr, i) = AT(save_buf, i);
        }
        if (rd >= 12 * (int)sizeof(int)) {
            int d = AT(save_buf, 10);
            int sec = AT(save_buf, 11);
            if (d >= 0 && d <= 2) bot_difficulty = d;
            if (sec >= 15 && sec <= 60) intermission_sec = sec;
        }
        free(save_buf);
    }
}

void save_playtime_stats(int* arr) {
    SceUID fd = sceIoOpen("ms0:/tf2_psp_stats.dat", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0) {
        int* save_buf = (int*)malloc(12 * sizeof(int));
        for (int i = 0; i < 10; i++) AT(save_buf, i) = AT(arr, i);
        AT(save_buf, 10) = bot_difficulty;
        AT(save_buf, 11) = intermission_sec;
        sceIoWrite(fd, save_buf, 12 * sizeof(int));
        sceIoClose(fd);
        free(save_buf);
    }
}

void reset_intel_home(int t) {
    if (t == 1) {
        intel_blu_x = intel_blu_home_x;
        intel_blu_y = 1.18f;
        intel_blu_z = intel_blu_home_z;
        intel_blu_at_home = 1;
        intel_blu_drop_timer = 0;
    } else {
        intel_red_x = intel_red_home_x;
        intel_red_y = 1.18f;
        intel_red_z = intel_red_home_z;
        intel_red_at_home = 1;
        intel_red_drop_timer = 0;
    }
}

void drop_intel_at(int t, float x, float y, float z) {
    float dy = (y < 0.0f) ? 0.35f : (y + 0.35f);
    if (t == 1) {
        intel_blu_x = x;
        intel_blu_y = dy;
        intel_blu_z = z;
        intel_blu_at_home = 0;
        intel_blu_drop_timer = 600;
    } else {
        intel_red_x = x;
        intel_red_y = dy;
        intel_red_z = z;
        intel_red_at_home = 0;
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
    } else if (current_map == 1 || current_map == 2) {
        if (t == 1) return (x < -5.6f && z < -20.0f && z > -31.0f);
        return (x > 5.6f && z > 20.0f && z < 31.0f);
    } else {
        if (t == 1) return (x < -5.6f && z < -22.5f && z > -33.5f);
        return (x > 5.6f && z > 22.5f && z < 33.5f);
    }
}

const char* get_map_name(int m) {
    if (m == 0) return "CTF_TURBINE";
    if (m == 1) return "CTF_2FORT";
    if (m == 2) return "CTF_2FORT_INVASION";
    if (m == 3) return "CTF_DOUBLECROSS";
    if (m == 4) return "CTF_WELL";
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
    intel_blu_home_x = 8.0f;  intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.0f; intel_red_home_z = 38.0f;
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

void build_2fort_classic_map(void) {
    map_count = 0;
    unsigned int dirt = 0xFF425468, water = 0xFF88723A, wood_t = 0xFF4E6888, wood_s = 0xFF32455E;
    unsigned int blu_w = 0xFFA87048, red_w = 0xFF4848A8, conc = 0xFF74787E, met = 0xFF5A626C;
    unsigned int roof_t = 0xFF3B4D64, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
    spawn_blu_x = -11.0f; spawn_blu_z = -25.5f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 11.0f;  spawn_red_z = 25.5f;  spawn_red_yaw = 1.5708f;
    gate_blu_x = -5.5f;   gate_blu_z = -25.5f;
    gate_red_x = 5.5f;    gate_red_z = 25.5f;
    intel_blu_home_x = 8.0f;  intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.0f; intel_red_home_z = 38.0f;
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
    add_box(0, 3.2f, 0, 7.4f, 0.4f, 20.0f, roof_t, wood_s, 0);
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
    intel_blu_home_x = 8.0f;  intel_blu_home_z = -38.0f;
    intel_red_home_x = -8.0f; intel_red_home_z = 38.0f;
    reset_intel_home(1);
    reset_intel_home(2);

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
intel_blu_home_x = 9.0f;  intel_blu_home_z = -38.0f;
intel_red_home_x = -9.0f; intel_red_home_z = 38.0f;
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
void build_well_map(void) {
map_count = 0;
unsigned int conc = 0xFF70747A, rail = 0xFF42454A, wood = 0xFF3E5670, met = 0xFF5A626C;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, train_b = 0xFFB86428, train_r = 0xFF2834B8;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_home_x = 8.5f;  intel_blu_home_z = -38.0f;
intel_red_home_x = -8.5f; intel_red_home_z = 38.0f;
reset_intel_home(1);
reset_intel_home(2);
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
void build_sawmill_map(void) {
map_count = 0;
unsigned int grass = 0xFF344438, mud = 0xFF3A3E48, wood = 0xFF384C64, wood_d = 0xFF243242;
unsigned int blu_w = 0xFF8C5E3E, red_w = 0xFF3E3E8C, roof = 0xFF4A4E54, met = 0xFF5A626A;
unsigned int log_c = 0xFF2E425C, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_home_x = 8.5f;  intel_blu_home_z = -38.0f;
intel_red_home_x = -8.5f; intel_red_home_z = 38.0f;
reset_intel_home(1);
reset_intel_home(2);
add_box(0, -0.5f, 0, 32, 1, 88, grass, mud, 0);
add_box(-16.5f, 4.5f, 0, 1, 11, 88, wood_d, wood_d, 0);
add_box(16.5f, 4.5f, 0, 1, 11, 88, wood_d, wood_d, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(0, 4.8f, 0, 12.0f, 0.5f, 14.0f, roof, wood_d, 0);
add_box(-5.6f, 2.4f, -6.6f, 0.5f, 4.8f, 0.5f, wood_d, wood_d, 0);
add_box( 5.6f, 2.4f, -6.6f, 0.5f, 4.8f, 0.5f, wood_d, wood_d, 0);
add_box(-5.6f, 2.4f,  6.6f, 0.5f, 4.8f, 0.5f, wood_d, wood_d, 0);
add_box( 5.6f, 2.4f,  6.6f, 0.5f, 4.8f, 0.5f, wood_d, wood_d, 0);
add_box(0, 0.25f, 0, 1.4f, 0.5f, 7.0f, met, wood_d, 0);
add_box(-9.5f, 0.7f, -4.5f, 2.2f, 1.4f, 6.0f, log_c, wood_d, 0);
add_box( 9.5f, 0.7f,  4.5f, 2.2f, 1.4f, 6.0f, log_c, wood_d, 0);
add_box(-9.0f, 3.6f, -15.5f, 10, 7.2f, 1, blu_w, blu_w, 0);
add_box( 9.0f, 3.6f, -15.5f, 10, 7.2f, 1, blu_w, blu_w, 0);
add_box(-9.0f, 3.6f,  15.5f, 10, 7.2f, 1, red_w, red_w, 0);
add_box( 9.0f, 3.6f,  15.5f, 10, 7.2f, 1, red_w, red_w, 0);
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
set_pickup_pair(0, -3.5f, 0.35f, 0.0f, 3.5f, 0.35f, 0.0f);
set_pickup_pair(1, -11.0f, 0.35f, 5.0f, 11.0f, 0.35f, -5.0f);
set_pickup_pair(2, -10.5f, 0.35f, -18.0f, -9.0f, 0.35f, -18.0f);
set_pickup_pair(3, 10.5f, 0.35f, 18.0f, 9.0f, 0.35f, 18.0f);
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
else if (m == 4) build_well_map();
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

    if (map_id == 2) {
        top_c = 0xFF3A1838;
        hor_c = 0xFF5A8844;
        gnd_c = 0xFF283828;
    } else if (map_id == 3) {
        top_c = 0xFF1A100C;
        hor_c = 0xFF422A1E;
gnd_c = 0xFF141110;
} else if (map_id == 5) {
top_c = 0xFF282422;
hor_c = 0xFF484442;
gnd_c = 0xFF202620;
} else {
top_c = 0xFFE59B52;
hor_c = 0xFF8EC5F5;
gnd_c = 0xFF526A84;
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
} else if (map_id == 5) {
float drift = sinf(anim * 0.06f) * 3.5f;
draw_3d_box(-14.0f + drift, 15.0f, -26.0f, 13.0f, 2.2f, 8.0f, 0xEE5E5A58, 0xEE3C3A38);
draw_3d_box( 10.0f - drift, 16.5f, -24.0f, 15.0f, 2.5f, 9.0f, 0xEE555250, 0xEE343230);
draw_3d_box( -4.0f - drift, 14.0f,  24.0f, 14.0f, 2.2f, 8.0f, 0xEE5E5A58, 0xEE3C3A38);
draw_3d_box( 12.0f + drift, 15.5f,  22.0f, 12.0f, 2.0f, 8.0f, 0xEE504C4A, 0xEE32302E);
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
skin = (team == 1) ? 0xFFFFDD
88 : 0xFF8888FF;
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
draw_3d_box(0, -0.42f, 0, 0.15f, 0.18f, 0.15f, r_hand_c, r_hand_s); sceGumPopMatrix();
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
void draw_viewmodel(int cls, int team, float bob, float recoil, int reload_timer, int pda_open, int build_choice, int cloak, int sniper_zoom, float minigun_angle, int backstab_ready) {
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
float bs_raise = (cls == 9 && backstab_ready) ? 0.14f : 0.0f;
float bs_pitch = (cls == 9 && backstab_ready) ? 0.65f : 0.0f;
ScePspFVector3 pos = {
0.26f - rel_prog * 0.05f,
-0.24f + sinf(bob) * 0.012f - rel_prog * 0.09f + bs_raise,
-0.48f + recoil * 0.08f + rel_prog * 0.06f
};
sceGumTranslate(&pos);
sceGumRotateX(recoil * 0.28f - rel_prog * 0.52f + bs_pitch);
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
int check_collision(float x, float y, float z, float r, float h, int team, float* out_ground) {
    float g = (current_map == 1 || current_map == 2) ? -1.0f : ((current_map == 3) ? -25.0f : 0.0f);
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

int is_doublecross_safe(float x, float z) {
    if (current_map != 3) return 1;
    if (z <= -11.5f || z >= 11.5f) return 1;
    if (x >= -3.6f && x <= 3.6f) return 1;
    return 0;
}

void avoid_turbine_walls(float* nx, float* nz, float bx, float bz) {
    if (current_map != 0) return;
    if (fabsf(*nz + 16.0f) < 1.3f && fabsf(*nx) > 3.2f) *nx += (*nx > 0.0f) ? -0.09f : 0.09f;
    if (fabsf(*nz - 16.0f) < 1.3f && fabsf(*nx) > 3.2f) *nx += (*nx > 0.0f) ? -0.09f : 0.09f;
    if (fabsf(bx + 5.5f) < 2.8f && fabsf(bz + 4.5f) < 2.8f) *nx += (bx > -5.5f) ? 0.08f : -0.08f;
    if (fabsf(bx - 5.5f) < 2.8f && fabsf(bz - 4.5f) < 2.8f) *nx += (bx > 5.5f) ? 0.08f : -0.08f;
    if (fabsf(bx) < 2.3f && fabsf(bz + 10.5f) < 1.4f) *nx += (bx >= 0.0f) ? 0.08f : -0.08f;
    if (fabsf(bx) < 2.3f && fabsf(bz - 10.5f) < 1.4f) *nx += (bx >= 0.0f) ? 0.08f : -0.08f;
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
    if (c == 6) return "L: PDA | Left/Right: Sentry/Disp";
    if (c == 7) return "Self-Regen | R: Heal | L: Uber";
    if (c == 8) return "L: 2x Scope (100 DMG) | R: 50 DMG";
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
    sceKernelExitGame();
    return 0;
}

int CallbackThread(SceSize args, void* argp) {
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}
void get_bot_waypoint(Bot* b, float goal_x, float goal_z, float* tx, float* tz) {
    *tx = goal_x;
    *tz = goal_z;
    if (current_map == 1 || current_map == 2) {
        if (b->cls == 8 && !b->has_intel && b->dead_timer == 0) {
            if (b->team == 1) {
                if (b->y < 2.8f) {
                    if (b->x < 10.5f) { *tx = 12.5f; *tz = -22.5f; }
                    else { *tx = 12.5f; *tz = -14.5f; }
                } else {
                    *tx = -4.0f; *tz = -11.5f;
                }
            } else {
                if (b->y < 2.8f) {
                    if (b->x > -10.5f) { *tx = -12.5f; *tz = 22.5f; }
                    else { *tx = -12.5f; *tz = 14.5f; }
                } else {
                    *tx = 4.0f; *tz = 11.5f;
                }
            }
            return;
        }
        int use_upper = (b->role == 0 && (b->cls == 1 || b->cls == 2 || b->cls == 3 || b->cls == 9));
        if (use_upper) {
            if (b->team == 1 && goal_z > 0.0f && b->z < -10.0f) {
                if (b->y < 2.8f) {
                    if (b->x < 10.5f) { *tx = 12.5f; *tz = -22.5f; }
                    else { *tx = 12.5f; *tz = -14.5f; }
                } else {
                    *tx = 0.0f; *tz = -9.5f;
                }
                return;
            }
            if (b->team == 2 && goal_z < 0.0f && b->z > 10.0f) {
                if (b->y < 2.8f) {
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
            *tx = 0.0f; *tz = (goal_z > 0.0f) ? 10.0f : -10.0f; return;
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
    } else if (current_map == 0 || current_map == 4 || current_map == 5) {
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

void trigger_bot_death(int b_idx, int attacker_bot, int* p_kills, int* p_score, int* kill_feed_timer, char* kill_feed_text, const char* attacker_name) {
    Bot* bt = bots + b_idx;
    if (!bt->active || bt->dead_timer > 0) return;
    bt->hp = 0;
    bt->dead_timer = 240;
    bt->deaths++;
    bt->sentry_active = 0;
    bt->disp_active = 0;
    if (bt->has_intel) {
        drop_intel_at((bt->team == 1) ? 2 : 1, bt->x, bt->y, bt->z);
        bt->has_intel = 0;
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
        snprintf(kill_feed_text, 48, "%s KILLED %s", attacker_name, bt->name);
    }
}

int main(void) {
    int cbid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0);
    if (cbid >= 0) sceKernelStartThread(cbid, 0, 0);

    map_boxes = (MapBox*)malloc(MAX_MAP_BOXES * sizeof(MapBox));
    ammo_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
    health_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
    rockets = (Rocket*)malloc(MAX_ROCKETS * sizeof(Rocket));
    tracers = (Tracer*)malloc(MAX_TRACERS * sizeof(Tracer));
    explosions = (Explosion*)malloc(12 * sizeof(Explosion));
    lockers = (Locker*)malloc(2 * sizeof(Locker));
    bots = (Bot*)malloc(MAX_BOTS * sizeof(Bot));
    dmg_popups = (DmgPopup*)malloc(MAX_DMG_POPUPS * sizeof(DmgPopup));
    int* playtime_sec = (int*)malloc(10 * sizeof(int));
    for (int i = 0; i < 10; i++) AT(playtime_sec, i) = 0;
    g_play_sec_ptr = playtime_sec;
    load_playtime_stats(playtime_sec);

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

    int state = 0, menu_sel = 0, map_sel = 0, mode_sel = 0, team_sel = 0, class_sel = 0, pause_sel = 0, set_sel = 0;
    int play_sub = 0;
    float cam_x = 0.0f, cam_y = 2.0f, cam_z = 8.0f, yaw = 0.0f, pitch = 0.0f;
    float vel_y = 0.0f, walk_bob = 0.0f, recoil = 0.0f, anim = 0.0f, minigun_angle = 0.0f;
    float spec_x = 0.0f, spec_y = 2.0f, spec_z = 0.0f;
    int spec_init = 0;
    int on_ground = 1, jump_count = 0, player_team = 1, player_class = 1, player_hp = 125, max_hp = 125;
    int clip = 6, max_clip = 6, reserve_ammo = 32, max_reserve = 32, reload_timer = 0;
    int fire_cd = 0, player_dead = 0, dead_timer = 0, blu_caps = 0, red_caps = 0, has_intel = 0;
    int player_kills = 0, player_deaths = 0, player_score = 0, player_burn = 0;
    int player_cloak = 0, player_uber = 0, sniper_zoom = 0, metal = 200, pda_open = 0, build_choice = 0;
    int p_sentry_active = 0, p_sentry_hp = 150, p_sentry_cd = 0;
    float p_sentry_x = 0.0f, p_sentry_y = 0.0f, p_sentry_z = 0.0f, p_sentry_yaw = 0.0f;
    int p_disp_active = 0, p_disp_hp = 100;
    float p_disp_x = 0.0f, p_disp_y = 0.0f, p_disp_z = 0.0f;
    int kill_feed_timer = 0, match_timer = 18000, intermission_mode = 0, next_map = 1, spectate_idx = 0, frame_tick = 0;
    char kill_feed_text[48];
    *(kill_feed_text) = 0;

    build_selected_map(current_map);

    int running = 1;
    while (running) {
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~old_buttons;
        old_buttons = pad.Buttons;
        anim += 0.03f;
        frame_tick++;

        if (state == 4) {
            if (frame_tick % 60 == 0) {
                AT(playtime_sec, 0) += 1;
                if (player_class >= 1 && player_class <= 9) AT(playtime_sec, player_class) += 1;
                if (AT(playtime_sec, 0) % 15 == 0) save_playtime_stats(playtime_sec);
            }
            if (setup_timer > 0) setup_timer--;
            if (kill_feed_timer > 0) kill_feed_timer--;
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
if (!intermission_mode) {
intermission_mode = 1;
match_timer = intermission_sec * 60;
next_map = (current_map + 1) % 6;
} else {
intermission_mode = 0;
match_timer = 18000;
current_map = next_map;
blu_caps = 0; red_caps = 0; has_intel = 0;
p_sentry_active = 0; p_disp_active = 0; pda_open = 0;
build_selected_map(current_map);
setup_match_bots(player_team, player_class);
setup_timer = 300;
cam_x = (player_team == 1) ? spawn_blu_x : spawn_red_x;
cam_z = (player_team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
cam_y = 1.75f; vel_y = 0.0f; player_dead = 0; player_hp = max_hp; clip = max_clip; reserve_ammo = max_reserve; metal = 200;
}
}
}
if (intermission_mode && (pressed & PSP_CTRL_CROSS)) match_timer = 1;
}
if (state == 0) {
if (play_sub == 0) {
if (pressed & PSP_CTRL_LEFT)  menu_sel = (menu_sel + 2) % 3;
if (pressed & PSP_CTRL_RIGHT) menu_sel = (menu_sel + 1) % 3;
if (pressed & PSP_CTRL_UP)    menu_sel = (menu_sel == 2) ? 0 : 2;
if (pressed & PSP_CTRL_DOWN)  menu_sel = (menu_sel < 2) ? 2 : 0;
if (pressed & PSP_CTRL_CROSS) {
if (menu_sel == 0) { play_sub = 1; }
else if (menu_sel == 1) { save_playtime_stats(playtime_sec); running = 0; }
else if (menu_sel == 2) { set_sel = 0; state = 6; }
}
} else if (play_sub == 1) {
if (pressed & PSP_CTRL_CROSS)  { play_sub = 2; mode_sel = 0; }
if (pressed & PSP_CTRL_CIRCLE) { play_sub = 0; }
} else if (play_sub == 2) {
if (pressed & PSP_CTRL_UP)   mode_sel = 0;
if (pressed & PSP_CTRL_DOWN) mode_sel = 1;
if (pressed & PSP_CTRL_CROSS) {
if (mode_sel == 0) { play_sub = 3; map_sel = 0; }
}
if (pressed & PSP_CTRL_CIRCLE) { play_sub = 1; }
} else if (play_sub == 3) {
if (pressed & PSP_CTRL_UP)   map_sel = (map_sel + 5) % 6;
if (pressed & PSP_CTRL_DOWN) map_sel = (map_sel + 1) % 6;
if (pressed & PSP_CTRL_CROSS) {
current_map = map_sel;
build_selected_map(current_map);
play_sub = 0;
team_sel = 0;
state = 2;
}
if (pressed & PSP_CTRL_CIRCLE) { play_sub = 2; }
}
} else if (state == 6) {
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
} else if (state == 2) {
if (pressed & PSP_CTRL_LEFT)   team_sel = 0;
if (pressed & PSP_CTRL_RIGHT)  team_sel = 1;
if (pressed & PSP_CTRL_CIRCLE) { state = 0; play_sub = 3; }
if (pressed & PSP_CTRL_CROSS) {
player_team = (team_sel == 0) ? 1 : 2;
class_sel = 0;
state = 3;
}
} else if (state == 3) {
if (pressed & PSP_CTRL_UP)     class_sel = (class_sel + 8) % 9;
if (pressed & PSP_CTRL_DOWN)   class_sel = (class_sel + 1) % 9;
if (pressed & PSP_CTRL_CIRCLE) state = 2;
if (pressed & PSP_CTRL_CROSS) {
player_class = class_sel + 1;
max_hp = get_class_hp(player_class); player_hp = max_hp;
max_clip = get_class_clip(player_class); clip = max_clip;
max_reserve = get_class_res(player_class); reserve_ammo = max_reserve;
reload_timer = 0; player_dead = 0; has_intel = 0; player_burn = 0;
player_cloak = 0; player_uber = 0; sniper_zoom = 0; metal = 200; pda_open = 0; build_choice = 0;
p_sentry_active = 0; p_disp_active = 0; spec_init = 0;
blu_caps = 0; red_caps = 0; player_kills = 0; player_deaths = 0; player_score = 0;
match_timer = 18000; intermission_mode = 0;
build_selected_map(current_map);
setup_match_bots(player_team, player_class);
setup_timer = 300;
cam_x = (player_team == 1) ? spawn_blu_x : spawn_red_x;
cam_z = (player_team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
cam_y = 1.75f; vel_y = 0.0f; pitch = 0.0f; state = 4;
}
} else if (state == 5) {
if (pressed & PSP_CTRL_UP)   pause_sel = (pause_sel + 3) % 4;
if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 4;
if (pressed & PSP_CTRL_START) state = 4;
if (pressed & PSP_CTRL_CROSS) {
if (pause_sel == 0) state = 4;
else if (pause_sel == 1) state = 3;
else if (pause_sel == 2) state = 2;
else if (pause_sel == 3) { save_playtime_stats(playtime_sec); state = 0; }
}
}
        if (state == 4 && !intermission_mode) {
            if (pressed & PSP_CTRL_START) { state = 5; pause_sel = 0; }
            if (fire_cd > 0) fire_cd--;
            if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
            if (player_uber > 0) player_uber--;
            if (player_burn > 0 && !player_dead) {
                player_burn--;
                if (player_burn % 25 == 0 && player_uber == 0 && !is_in_spawn_zone(cam_x, cam_z, player_team)) {
                    player_hp -= 3;
                    if (player_hp <= 0) {
                        player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; player_burn = 0; spec_init = 0;
                        if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, cam_y - 1.75f, cam_z); has_intel = 0; }
                        kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU BURNED TO DEATH");
                    }
                }
            }
            if (player_class == 7 && !player_dead && player_hp < max_hp && (frame_tick % 20 == 0)) {
                player_hp += 3;
                if (player_hp > max_hp) player_hp = max_hp;
            }

            if (player_dead) {
                if (pressed & PSP_CTRL_RTRIGGER) {
                    for (int k = 1; k <= 4; k++) {
                        int idx = (spectate_idx + k) % 4;
                        if (AT(bots, idx).active && AT(bots, idx).dead_timer == 0) { spectate_idx = idx; spec_init = 0; break; }
                    }
                }
                if (pressed & PSP_CTRL_LTRIGGER) {
                    for (int k = 1; k <= 4; k++) {
                        int idx = (spectate_idx + 4 - k) % 4;
                        if (AT(bots, idx).active && AT(bots, idx).dead_timer == 0) { spectate_idx = idx; spec_init = 0; break; }
                    }
                }
                dead_timer--;
                if (dead_timer <= 0) {
                    player_dead = 0;
                    player_hp = max_hp;
                    clip = max_clip;
                    reserve_ammo = max_reserve;
                    metal = 200; pda_open = 0; player_cloak = 0; sniper_zoom = 0; spec_init = 0;
                    cam_x = (player_team == 1) ? spawn_blu_x : spawn_red_x;
                    cam_z = (player_team == 1) ? spawn_blu_z : spawn_red_z;
                    yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
                    cam_y = 1.75f; vel_y = 0.0f;
                }
            } else {
                float ax = ((float)pad.Lx - 128.0f) / 128.0f;
                float ay = ((float)pad.Ly - 128.0f) / 128.0f;
                if (fabsf(ax) < 0.18f) ax = 0.0f;
                if (fabsf(ay) < 0.18f) ay = 0.0f;
                float sens = (player_class == 8 && sniper_zoom) ? 0.022f : 0.055f;
                yaw -= ax * sens;
                pitch -= ay * sens * 0.75f;
                if (pitch > 1.15f) pitch = 1.15f;
                if (pitch < -1.15f) pitch = -1.15f;

                float fwd = 0.0f, str = 0.0f;
                if (pad.Buttons & PSP_CTRL_TRIANGLE) fwd += 1.0f;
                if (pad.Buttons & PSP_CTRL_CROSS)    fwd -= 1.0f;
                if (pad.Buttons & PSP_CTRL_CIRCLE)   str += 1.0f;
                if (pad.Buttons & PSP_CTRL_SQUARE)   str -= 1.0f;

                float spd = get_class_spd(player_class) * (has_intel ? 0.85f : 1.0f);
                if (player_class == 5 && (pad.Buttons & PSP_CTRL_LTRIGGER)) {
                    spd *= 0.45f;
                    minigun_angle += 0.42f;
                }
                float fx = -sinf(yaw), fz = -cosf(yaw);
                float rx = cosf(yaw),  rz = -sinf(yaw);
                float dx = (fx * fwd + rx * str) * spd;
                float dz = (fz * fwd + rz * str) * spd;
                if (dx != 0.0f || dz != 0.0f) walk_bob += 0.22f;

                float foot_y = cam_y - 1.75f;
                if (!check_collision(cam_x + dx, foot_y, cam_z, 0.40f, 1.75f, player_team, NULL)) cam_x += dx;
                if (!check_collision(cam_x, foot_y, cam_z + dz, 0.40f, 1.75f, player_team, NULL)) cam_z += dz;

                int max_j = (player_class == 1) ? 2 : 1;
                if ((pressed & PSP_CTRL_UP) && jump_count < max_j) {
                    vel_y = (jump_count == 1) ? 0.23f : 0.21f;
                    on_ground = 0;
                    jump_count++;
                }
                vel_y -= 0.011f;
                foot_y += vel_y;
                float g_y = 0.0f;
                check_collision(cam_x, foot_y, cam_z, 0.40f, 1.75f, player_team, &g_y);
                if (foot_y <= g_y) {
                    foot_y = g_y;
                    vel_y = 0.0f;
                    on_ground = 1;
                    jump_count = 0;
                }
                cam_y = foot_y + 1.75f;

                if (foot_y < -4.0f) {
                    player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; spec_init = 0;
                    if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, 0.5f, cam_z); has_intel = 0; }
                    kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU FELL TO A CLUMSY DEATH");
                }
                if (current_map == 5 && fabsf(cam_x) < 1.25f && fabsf(cam_z) < 2.2f && foot_y < 1.3f && player_uber == 0) {
                    player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; spec_init = 0;
                    if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, foot_y, cam_z); has_intel = 0; }
                    kill_feed_timer = 180; snprintf(kill_feed_text, 48, "SAWMILL BLADE SLICED YOU");
                }

                if (pressed & PSP_CTRL_LTRIGGER) {
                    if (player_class == 6) pda_open = !pda_open;
                    else if (player_class == 8) sniper_zoom = !sniper_zoom;
                    else if (player_class == 9 && !has_intel) player_cloak = !player_cloak;
                    else if (player_class == 7 && player_uber == 0) player_uber = 480;
                }

                if (player_class == 6 && pda_open) {
                    if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) build_choice = 1 - build_choice;
                } else if ((pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) && reload_timer == 0 && reserve_ammo > 0 && clip < max_clip) {
                    reload_timer = 45;
                }
                if (reload_timer > 0) {
                    reload_timer--;
                    if (reload_timer == 0) {
                        int need = max_clip - clip;
                        int take = (reserve_ammo < need) ? reserve_ammo : need;
                        clip += take;
                        reserve_ammo -= take;
                    }
                }

                if (player_class == 9 && player_cloak) {
                    for (int b = 0; b < MAX_BOTS; b++) {
                        Bot* eb = bots + b;
                        if (eb->active && eb->dead_timer == 0 && eb->team != player_team) {
                            if (dist_2d(eb->x - cam_x, eb->z - cam_z) < 0.85f && fabsf(eb->y - foot_y) < 1.6f) {
                                player_cloak = 0;
                                break;
                            }
                        }
                    }
                }

                int trigger = (player_class == 3 || player_class == 5 || player_class == 7) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
                if (trigger && fire_cd == 0 && reload_timer == 0) {
                    if (player_class == 5 && !(pad.Buttons & PSP_CTRL_LTRIGGER)) {
                        /* spin up first */
                    } else if (player_class == 6 && pda_open) {
                        float bx = cam_x + fx * 1.75f, bz = cam_z + fz * 1.75f;
                        if (!is_in_spawn_zone(bx, bz, player_team) && !check_collision(bx, foot_y, bz, 0.45f, 1.0f, player_team, NULL)) {
                            if (build_choice == 0 && metal >= 150) {
                                metal -= 150;
                                p_sentry_active = 1; p_sentry_hp = 150;
                                p_sentry_x = bx; p_sentry_y = foot_y; p_sentry_z = bz; p_sentry_yaw = yaw + 3.14159f;
                                pda_open = 0; fire_cd = 25;
                            } else if (build_choice == 1 && metal >= 100) {
                                metal -= 100;
                                p_disp_active = 1; p_disp_hp = 100;
                                p_disp_x = bx; p_disp_y = foot_y; p_disp_z = bz;
                                pda_open = 0; fire_cd = 25;
                            }
                        }
                    } else if (player_class == 7) {
                        for (int b = 0; b < 4; b++) {
                            Bot* ally = bots + b;
                            if (ally->active && ally->dead_timer == 0 && dist_2d(ally->x - cam_x, ally->z - cam_z) < 8.5f &&
                                has_line_of_sight(cam_x, cam_y - 0.3f, cam_z, ally->x, ally->y + 1.1f, ally->z)) {
                                if (ally->hp < ally->max_hp && (frame_tick % 6 == 0)) ally->hp += 2;
                                ally->burn_timer = 0;
                                spawn_tracer(cam_x + rx * 0.14f, cam_y - 0.15f, cam_z + rz * 0.14f, ally->x, ally->y + 1.1f, ally->z, (player_team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 3);
                                break;
                            }
                        }
                    } else if (clip > 0 || player_class == 9) {
                        if (player_class != 9) clip--;
                        if (player_cloak) player_cloak = 0;
                        recoil = 1.0f;
                        int dmg, cd; float max_r;
                        get_fair_weapon_stats(player_class, &dmg, &cd, &max_r);
                        fire_cd = cd;
        if (state == 4 && !intermission_mode) {
            if (pressed & PSP_CTRL_START) { pause_sel = 0; state = 5; }
            if (fire_cd > 0) fire_cd--;
            if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
            if (player_uber > 0) player_uber--;
            if (player_burn > 0 && !player_dead) {
                player_burn--;
                if (player_burn % 25 == 0 && player_uber == 0 && !is_in_spawn_zone(cam_x, cam_z, player_team)) {
                    player_hp -= 3;
                    if (player_hp <= 0) {
                        player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; player_burn = 0; spec_init = 0;
                        if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, cam_y - 1.75f, cam_z); has_intel = 0; }
                        kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU BURNED TO DEATH");
                    }
                }
            }
            if (player_class == 7 && !player_dead && player_hp < max_hp && (frame_tick % 20 == 0)) {
                player_hp += 3;
                if (player_hp > max_hp) player_hp = max_hp;
            }

            if (player_dead) {
                if (pressed & PSP_CTRL_RTRIGGER) {
                    for (int k = 1; k <= 4; k++) {
                        int idx = (spectate_idx + k) % 4;
                        if (AT(bots, idx).active && AT(bots, idx).dead_timer == 0) { spectate_idx = idx; spec_init = 0; break; }
                    }
                }
                if (pressed & PSP_CTRL_LTRIGGER) {
                    for (int k = 1; k <= 4; k++) {
                        int idx = (spectate_idx + 4 - k) % 4;
                        if (AT(bots, idx).active && AT(bots, idx).dead_timer == 0) { spectate_idx = idx; spec_init = 0; break; }
                    }
                }
                dead_timer--;
                if (dead_timer <= 0) {
                    player_dead = 0;
                    player_hp = max_hp;
                    clip = max_clip;
                    reserve_ammo = max_reserve;
                    metal = 200; pda_open = 0; player_cloak = 0; sniper_zoom = 0; spec_init = 0;
                    cam_x = (player_team == 1) ? spawn_blu_x : spawn_red_x;
                    cam_z = (player_team == 1) ? spawn_blu_z : spawn_red_z;
                    yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
                    cam_y = 1.75f; vel_y = 0.0f;
                }
            } else {
                float ax = ((float)pad.Lx - 128.0f) / 128.0f;
                float ay = ((float)pad.Ly - 128.0f) / 128.0f;
                if (fabsf(ax) < 0.18f) ax = 0.0f;
                if (fabsf(ay) < 0.18f) ay = 0.0f;
                float sens = (player_class == 8 && sniper_zoom) ? 0.022f : 0.055f;
                yaw -= ax * sens;
                pitch -= ay * sens * 0.75f;
                if (pitch > 1.15f) pitch = 1.15f;
                if (pitch < -1.15f) pitch = -1.15f;

                float fwd = 0.0f, str = 0.0f;
                if (pad.Buttons & PSP_CTRL_TRIANGLE) fwd += 1.0f;
                if (pad.Buttons & PSP_CTRL_CROSS)    fwd -= 1.0f;
                if (pad.Buttons & PSP_CTRL_CIRCLE)   str += 1.0f;
                if (pad.Buttons & PSP_CTRL_SQUARE)   str -= 1.0f;

                float spd = get_class_spd(player_class) * (has_intel ? 0.85f : 1.0f);
                if (player_class == 5 && (pad.Buttons & PSP_CTRL_LTRIGGER)) {
                    spd *= 0.45f;
                    minigun_angle += 0.42f;
                }
                float fx = -sinf(yaw), fz = -cosf(yaw);
                float rx = cosf(yaw),  rz = -sinf(yaw);
                float dx = (fx * fwd + rx * str) * spd;
                float dz = (fz * fwd + rz * str) * spd;
                if (dx != 0.0f || dz != 0.0f) walk_bob += 0.22f;

                float foot_y = cam_y - 1.75f;
                if (!check_collision(cam_x + dx, foot_y, cam_z, 0.40f, 1.75f, player_team, NULL)) cam_x += dx;
                if (!check_collision(cam_x, foot_y, cam_z + dz, 0.40f, 1.75f, player_team, NULL)) cam_z += dz;

                int max_j = (player_class == 1) ? 2 : 1;
                if ((pressed & PSP_CTRL_UP) && jump_count < max_j) {
                    vel_y = (jump_count == 1) ? 0.23f : 0.21f;
                    on_ground = 0;
                    jump_count++;
                }
                vel_y -= 0.011f;
                foot_y += vel_y;
                float g_y = 0.0f;
                check_collision(cam_x, foot_y, cam_z, 0.40f, 1.75f, player_team, &g_y);
                if (foot_y <= g_y) {
                    foot_y = g_y;
                    vel_y = 0.0f;
                    on_ground = 1;
                    jump_count = 0;
                }
                cam_y = foot_y + 1.75f;

                if (foot_y < -4.0f) {
                    player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; spec_init = 0;
                    if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, 0.5f, cam_z); has_intel = 0; }
                    kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU FELL TO A CLUMSY DEATH");
                }
                if (current_map == 5 && fabsf(cam_x) < 1.25f && fabsf(cam_z) < 2.2f && foot_y < 1.3f && player_uber == 0) {
                    player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; spec_init = 0;
                    if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, foot_y, cam_z); has_intel = 0; }
                    kill_feed_timer = 180; snprintf(kill_feed_text, 48, "SAWMILL BLADE SLICED YOU");
                }

                if (pressed & PSP_CTRL_LTRIGGER) {
                    if (player_class == 6) pda_open = !pda_open;
                    else if (player_class == 8) sniper_zoom = !sniper_zoom;
                    else if (player_class == 9) player_cloak = !player_cloak;
                    else if (player_class == 7 && player_uber == 0) player_uber = 480;
                }

                if (player_class == 6 && pda_open) {
                    if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) build_choice = 1 - build_choice;
                } else if ((pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) && reload_timer == 0 && reserve_ammo > 0 && clip < max_clip) {
                    reload_timer = 45;
                }
                if (reload_timer > 0) {
                    reload_timer--;
                    if (reload_timer == 0) {
                        int need = max_clip - clip;
                        int take = (reserve_ammo < need) ? reserve_ammo : need;
                        clip += take;
                        reserve_ammo -= take;
                    }
                }

                if (player_class == 9 && player_cloak) {
                    for (int b = 0; b < MAX_BOTS; b++) {
                        Bot* eb = bots + b;
                        if (eb->active && eb->dead_timer == 0 && eb->team != player_team) {
                            if (dist_2d(eb->x - cam_x, eb->z - cam_z) < 0.85f && fabsf(eb->y - foot_y) < 1.6f) {
                                player_cloak = 0;
                                break;
                            }
                        }
                    }
                }

                int trigger = (player_class == 3 || player_class == 5 || player_class == 7) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
                if (trigger && fire_cd == 0 && reload_timer == 0) {
                    if (player_class == 5 && !(pad.Buttons & PSP_CTRL_LTRIGGER)) {
                        /* spin up first */
                    } else if (player_class == 6 && pda_open) {
                        float bx = cam_x + fx * 1.75f, bz = cam_z + fz * 1.75f;
                        if (!is_in_spawn_zone(bx, bz, player_team) && !check_collision(bx, foot_y, bz, 0.45f, 1.0f, player_team, NULL)) {
                            if (build_choice == 0 && metal >= 150) {
                                metal -= 150;
                                p_sentry_active = 1; p_sentry_hp = 150;
                                p_sentry_x = bx; p_sentry_y = foot_y; p_sentry_z = bz; p_sentry_yaw = yaw + 3.14159f;
                                pda_open = 0; fire_cd = 25;
                            } else if (build_choice == 1 && metal >= 100) {
                                metal -= 100;
                                p_disp_active = 1; p_disp_hp = 100;
                                p_disp_x = bx; p_disp_y = foot_y; p_disp_z = bz;
                                pda_open = 0; fire_cd = 25;
                            }
                        }
                    } else if (player_class == 7) {
                        for (int b = 0; b < 4; b++) {
                            Bot* ally = bots + b;
                            if (ally->active && ally->dead_timer == 0 && dist_2d(ally->x - cam_x, ally->z - cam_z) < 8.5f &&
                                has_line_of_sight(cam_x, cam_y - 0.3f, cam_z, ally->x, ally->y + 1.1f, ally->z)) {
                                if (ally->hp < ally->max_hp && (frame_tick % 6 == 0)) ally->hp += 2;
                                ally->burn_timer = 0;
                                spawn_tracer(cam_x + rx * 0.14f, cam_y - 0.15f, cam_z + rz * 0.14f, ally->x, ally->y + 1.1f, ally->z, (player_team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 3);
                                break;
                            }
                        }
                    } else if (clip > 0 || player_class == 9) {
                        if (player_class != 9) clip--;
                        if (player_cloak) player_cloak = 0;
                        recoil = 1.0f;
                        int dmg, cd; float max_r;
                        get_fair_weapon_stats(player_class, &dmg, &cd, &max_r);
                        fire_cd = cd;
if (player_class == 2 || player_class == 4) {
float rspd = (player_class == 2) ? 0.48f : 0.44f;
float vy0 = (player_class == 4) ? (sinf(pitch) * rspd + 0.14f) : (sinf(pitch) * rspd);
spawn_rocket(cam_x + fx * 0.6f, cam_y - 0.15f, cam_z + fz * 0.6f, fx * rspd, vy0, fz * rspd, player_team, (player_class == 4) ? 1 : 0);
} else {
if (player_class == 3) {
for (int fl = 0; fl < 3; fl++) {
float sp = ((rand() % 14) - 7) * 0.10f;
spawn_tracer(cam_x + fx * 0.55f + rx * 0.14f, cam_y - 0.18f, cam_z + fz * 0.55f + rz * 0.14f,
cam_x + fx * 7.5f + sp, cam_y + sinf(pitch) * 4.5f + sp, cam_z + fz * 7.5f + sp, (fl == 0) ? 0xFF33EEFF : 0xEE2288FF, 5);
}
} else if (player_class != 9) {
spawn_tracer(cam_x + fx * 0.55f + rx * 0.14f, cam_y - 0.15f, cam_z + fz * 0.55f + rz * 0.14f,
cam_x + fx * max_r, cam_y + sinf(pitch) * max_r, cam_z + fz * max_r, (player_team == 1) ? 0xEEFFDD66 : 0xEE6688FF, 3);
}
if (player_class == 9) max_r = 2.3f;
for (int b = 4; b < MAX_BOTS; b++) {
Bot* eb = bots + b;
if (!eb->active || eb->dead_timer > 0) continue;
float bdx = eb->x - cam_x, bdz = eb->z - cam_z;
float dist = dist_2d(bdx, bdz);
if (dist < max_r && dist > 0.1f && has_line_of_sight(cam_x, cam_y - 0.2f, cam_z, eb->x, eb->y + 1.1f, eb->z)) {
float dot = (bdx / dist) * fx + (bdz / dist) * fz;
float cone = (player_class == 9) ? 0.65f : ((player_class == 3) ? 0.84f : ((player_class == 8 && sniper_zoom) ? 0.98f : 0.94f));
if (dot > cone) {
int bs = 0;
if (player_class == 9) {
float efx = sinf(eb->yaw), efz = cosf(eb->yaw);
if ((bdx / dist) * efx + (bdz / dist) * efz > 0.30f) bs = 1;
}
int raw_dmg = (player_class == 9) ? (bs ? 999 : dmg) : ((player_class == 8 && sniper_zoom) ? 100 : dmg);
int hit_dmg = apply_distance_falloff(player_class, raw_dmg, dist);
eb->hp -= hit_dmg;
spawn_dmg_popup(eb->x, eb->y + 1.85f, eb->z, hit_dmg);
if (player_class == 3) eb->burn_timer = 150;
if (eb->hp <= 0) trigger_bot_death(b, -1, &player_kills, &player_score, &kill_feed_timer, kill_feed_text, "YOU");
if (player_class != 3) break;
}
}
}
}
if (clip == 0 && reserve_ammo > 0 && player_class != 9) reload_timer = 45;
}
}
for (int i = 0; i < 6; i++) {
if (AT(ammo_boxes, i).timer > 0) AT(ammo_boxes, i).timer--;
else if (dist_2d(cam_x - AT(ammo_boxes, i).x, cam_z - AT(ammo_boxes, i).z) < 1.2f && fabsf(foot_y - AT(ammo_boxes, i).y) < 1.5f) {
if (reserve_ammo < max_reserve || clip < max_clip || (player_class == 6 && metal < 200)) {
clip = max_clip; reserve_ammo = max_reserve;
if (player_class == 6) { metal += 100; if (metal > 200) metal = 200; }
AT(ammo_boxes, i).timer = 300;
}
}
if (AT(health_boxes, i).timer > 0) AT(health_boxes, i).timer--;
else if (dist_2d(cam_x - AT(health_boxes, i).x, cam_z - AT(health_boxes, i).z) < 1.2f && fabsf(foot_y - AT(health_boxes, i).y) < 1.5f && (player_hp < max_hp || player_burn > 0)) {
player_hp += max_hp / 2; if (player_hp > max_hp) player_hp = max_hp;
player_burn = 0;
AT(health_boxes, i).timer = 300;
}
}
for (int i = 0; i < 2; i++) {
if (AT(lockers, i).team == player_team && dist_2d(cam_x - AT(lockers, i).x, cam_z - AT(lockers, i).z) < 1.8f) {
player_hp = max_hp; clip = max_clip; reserve_ammo = max_reserve; metal = 200; player_burn = 0;
}
}
float e_ix = (player_team == 1) ? intel_red_x : intel_blu_x;
float e_iy = (player_team == 1) ? intel_red_y : intel_blu_y;
float e_iz = (player_team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (player_team == 1) ? intel_blu_x : intel_red_x;
float h_iz = (player_team == 1) ? intel_blu_z : intel_red_z;
int h_home = (player_team == 1) ? intel_blu_at_home : intel_red_at_home;
int team_has_intel = has_intel;
for (int b = 0; b < MAX_BOTS; b++) if (AT(bots, b).team == player_team && AT(bots, b).has_intel) team_has_intel = 1;
if (!team_has_intel && !player_cloak && dist_2d(cam_x - e_ix, cam_z - e_iz) < 2.2f && fabsf(foot_y - e_iy) < 2.0f) {
has_intel = 1;
if (player_team == 1) { intel_red_at_home = 0; intel_red_drop_timer = 0; }
else { intel_blu_at_home = 0; intel_blu_drop_timer = 0; }
}
if (!h_home && dist_2d(cam_x - h_ix, cam_z - h_iz) < 2.0f && fabsf(foot_y - 1.18f) < 2.0f) {
reset_intel_home(player_team);
}
if (has_intel && h_home && dist_2d(cam_x - h_ix, cam_z - h_iz) < 2.4f && foot_y < 2.2f) {
has_intel = 0; player_score += 10;
reset_intel_home((player_team == 1) ? 2 : 1);
if (player_team == 1) blu_caps++; else red_caps++;
}
}
if (p_disp_active && p_disp_hp > 0 && (frame_tick % 15 == 0)) {
if (!player_dead && dist_2d(cam_x - p_disp_x, cam_z - p_disp_z) < 4.5f && fabsf((cam_y - 1.75f) - p_disp_y) < 2.2f) {
if (player_hp < max_hp) { player_hp += 4; if (player_hp > max_hp) player_hp = max_hp; }
player_burn = 0;
if (reserve_ammo < max_reserve) { reserve_ammo += 2; if (reserve_ammo > max_reserve) reserve_ammo = max_reserve; }
if (metal < 200) { metal += 10; if (metal > 200) metal = 200; }
}
for (int b = 0; b < 4; b++) {
Bot* ally = bots + b;
if (ally->active && ally->dead_timer == 0 && dist_2d(ally->x - p_disp_x, ally->z - p_disp_z) < 4.5f && fabsf(ally->y - p_disp_y) < 2.2f) {
if (ally->hp < ally->max_hp) { ally->hp += 4; if (ally->hp > ally->max_hp) ally->hp = ally->max_hp; }
ally->burn_timer = 0;
if (ally->ammo < ally->max_ammo) ally->ammo = ally->max_ammo;
}
}
}
if (p_sentry_active && p_sentry_hp > 0) {
if (p_sentry_cd > 0) p_sentry_cd--;
for (int b = 4; b < MAX_BOTS; b++) {
Bot* eb = bots + b;
if (!eb->active || eb->dead_timer > 0) continue;
float sdx = eb->x - p_sentry_x, sdz = eb->z - p_sentry_z;
if (dist_2d(sdx, sdz) < 22.0f && fabsf(eb->y - p_sentry_y) < 3.5f &&
has_line_of_sight(p_sentry_x, p_sentry_y + 0.85f, p_sentry_z, eb->x, eb->y + 1.1f, eb->z)) {
p_sentry_yaw = atan2f(sdx, sdz);
if (p_sentry_cd == 0) {
p_sentry_cd = 10; eb->hp -= 14;
spawn_dmg_popup(eb->x, eb->y + 1.85f, eb->z, 14);
spawn_tracer(p_sentry_x, p_sentry_y + 0.72f, p_sentry_z, eb->x, eb->y + 1.05f, eb->z, 0xFF44EEFF, 3);
if (eb->hp <= 0) trigger_bot_death(b, -1, &player_kills, &player_score, &kill_feed_timer, kill_feed_text, "YOUR SENTRY");
}
break;
}
}
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bot = bots + b;
if (!bot->active) continue;
if (bot->burn_timer > 0 && bot->dead_timer == 0) {
bot->burn_timer--;
if (bot->burn_timer % 25 == 0 && bot->uber_timer == 0) {
bot->hp -= 3;
if (bot->hp <= 0) { trigger_bot_death(b, -2, NULL, NULL, &kill_feed_timer, kill_feed_text, "AFTERBURN"); continue; }
}
}
if (bot->dead_timer > 0) {
bot->dead_timer--;
if (bot->dead_timer == 0) {
bot->hp = bot->max_hp; bot->ammo = bot->max_ammo; bot->reload_timer = 0;
bot->wp = 0; bot->stuck_timer = 0.0f; bot->burn_timer = 0; bot->cloak_timer = 0; bot->uber_timer = 0;
bot->metal = 200;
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
if (bot->dodge_timer > 0) bot->dodge_timer--;
if (bot->cloak_timer > 0) bot->cloak_timer--;
if (bot->uber_timer > 0) bot->uber_timer--;
if (bot->reload_timer > 0) {
bot->reload_timer--;
if (bot->reload_timer == 0) bot->ammo = bot->max_ammo;
}
if (bot->disp_active && bot->disp_hp > 0 && (frame_tick % 15 == 0)) {
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ally = bots + a;
if (ally->active && ally->dead_timer == 0 && ally->team == bot->team &&
dist_2d(ally->x - bot->disp_x, ally->z - bot->disp_z) < 4.5f && fabsf(ally->y - bot->disp_y) < 2.2f) {
if (ally->hp < ally->max_hp) { ally->hp += 4; if (ally->hp > ally->max_hp) ally->hp = ally->max_hp; }
ally->burn_timer = 0;
if (ally->ammo < ally->max_ammo) ally->ammo = ally->max_ammo;
}
}
if (bot->team == player_team && !player_dead && dist_2d(cam_x - bot->disp_x, cam_z - bot->disp_z) < 4.5f) {
if (player_hp < max_hp) { player_hp += 4; if (player_hp > max_hp) player_hp = max_hp; }
player_burn = 0;
}
}
if (bot->sentry_active && bot->sentry_hp > 0) {
if (bot->sentry_cd > 0) bot->sentry_cd--;
if (bot->team != player_team && !player_dead && player_uber == 0 && !player_cloak && !is_in_spawn_zone(cam_x, cam_z, player_team)) {
float sdx = cam_x - bot->sentry_x, sdz = cam_z - bot->sentry_z;
if (dist_2d(sdx, sdz) < 18.0f && fabsf((cam_y - 1.75f) - bot->sentry_y) < 3.0f &&
has_line_of_sight(bot->sentry_x, bot->sentry_y + 0.85f, bot->sentry_z, cam_x, cam_y - 0.6f, cam_z)) {
bot->sentry_yaw = atan2f(sdx, sdz);
if (bot->sentry_cd == 0) {
bot->sentry_cd = 16; player_hp -= 7;
spawn_tracer(bot->sentry_x, bot->sentry_y + 0.72f, bot->sentry_z, cam_x, cam_y - 0.7f, cam_z, 0xFF4466FF, 3);
if (player_hp <= 0) {
player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; bot->kills++; bot->score += 2; spec_init = 0;
if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, cam_y - 1.75f, cam_z); has_intel = 0; }
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "%s'S SENTRY KILLED YOU", bot->name);
}
}
}
}
}
if (bot->cls == 6 && setup_timer == 0 && !is_in_spawn_zone(bot->x, bot->z, bot->team)) {
float hx_g = (bot->team == 1) ? intel_blu_x : intel_red_x;
float hz_g = (bot->team == 1) ? intel_blu_z : intel_red_z;
int can_build = (bot->role == 1) ? (dist_2d(bot->x - hx_g, bot->z - hz_g) < 6.5f) : (fabsf(bot->z) < 14.0f);
if (can_build && !bot->sentry_active && bot->metal >= 150) {
bot->metal -= 150;
bot->sentry_active = 1; bot->sentry_hp = 150;
bot->sentry_x = bot->x; bot->sentry_y = bot->y; bot->sentry_z = bot->z; bot->sentry_yaw = bot->yaw;
} else if (can_build && bot->sentry_active && !bot->disp_active && bot->metal >= 50) {
bot->metal = 0;
bot->disp_active = 1; bot->disp_hp = 100;
bot->disp_x = bot->x + 1.1f; bot->disp_y = bot->y; bot->disp_z = bot->z;
}
}
int target_kind = 0, target_idx = -1;
float etx = 0.0f, ety = 0.0f, etz = 0.0f, best_ed = 34.0f;
float bfx_vis = sinf(bot->yaw), bfz_vis = cosf(bot->yaw);
if (bot->team != player_team && !player_dead && !player_cloak && !is_in_spawn_zone(cam_x, cam_z, player_team)) {
float dp = dist_2d(cam_x - bot->x, cam_z - bot->z);
float dotp = ((cam_x - bot->x) / (dp + 0.001f)) * bfx_vis + ((cam_z - bot->z) / (dp + 0.001f)) * bfz_vis;
if (dp < best_ed && dotp > 0.15f && fabsf((cam_y - 1.75f) - bot->y) < 4.5f &&
has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, cam_x, cam_y - 0.4f, cam_z)) {
best_ed = dp; target_kind = 1; etx = cam_x; ety = cam_y - 1.75f; etz = cam_z;
}
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (!eb->active || eb->dead_timer > 0 || eb->team == bot->team || eb->cloak_timer > 0 || is_in_spawn_zone(eb->x, eb->z, eb->team)) continue;
float de = dist_2d(eb->x - bot->x, eb->z - bot->z);
float dote = ((eb->x - bot->x) / (de + 0.001f)) * bfx_vis + ((eb->z - bot->z) / (de + 0.001f)) * bfz_vis;
if (de < best_ed && dote > 0.15f && fabsf(eb->y - bot->y) < 4.5f &&
has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, eb->x, eb->y + 1.3f, eb->z)) {
best_ed = de; target_kind = 2; target_idx = e; etx = eb->x; ety = eb->y; etz = eb->z;
}
}
if (bot->team != player_team && p_sentry_active && p_sentry_hp > 0) {
float ds = dist_2d(p_sentry_x - bot->x, p_sentry_z - bot->z);
if (ds < 30.0f && fabsf(p_sentry_y - bot->y) < 4.5f &&
has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, p_sentry_x, p_sentry_y + 0.8f, p_sentry_z)) {
best_ed = ds; target_kind = 3; etx = p_sentry_x; ety = p_sentry_y; etz = p_sentry_z;
}
}
if (bot->team != player_team && p_disp_active && p_disp_hp > 0) {
float dd = dist_2d(p_disp_x - bot->x, p_disp_z - bot->z);
if (dd < best_ed && dd < 26.0f && fabsf(p_disp_y - bot->y) < 4.5f &&
has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, p_disp_x, p_disp_y + 0.7f, p_disp_z)) {
best_ed = dd; target_kind = 4; etx = p_disp_x; ety = p_disp_y; etz = p_disp_z;
}
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->team != bot->team && eb->disp_active && eb->disp_hp > 0) {
float dd = dist_2d(eb->disp_x - bot->x, eb->disp_z - bot->z);
if (dd < best_ed && dd < 26.0f && fabsf(eb->disp_y - bot->y) < 4.5f &&
has_line_of_sight(bot->x, bot->y + 1.3f, bot->z, eb->disp_x, eb->disp_y + 0.7f, eb->disp_z)) {
best_ed = dd; target_kind = 5; target_idx = e; etx = eb->disp_x; ety = eb->disp_y; etz = eb->disp_z;
}
}
}
if (bot->cls == 9 && target_kind != 0 && best_ed > 6.5f && bot->cloak_timer == 0 && (rand() % 110) == 0) {
bot->cloak_timer = 260;
}
if (bot->cls == 9 && bot->cloak_timer > 0) {
if (!player_dead && player_team != bot->team && dist_2d(cam_x - bot->x, cam_z - bot->z) < 0.85f) bot->cloak_timer = 0;
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (eb->active && eb->dead_timer == 0 && eb->team != bot->team && dist_2d(eb->x - bot->x, eb->z - bot->z) < 0.85f) {
bot->cloak_timer = 0;
break;
}
}
}
float gx = (bot->team == 1) ? gate_blu_x : gate_red_x;
float gz = (bot->team == 1) ? gate_blu_z : gate_red_z;
float e_ix = (bot->team == 1) ? intel_red_x : intel_blu_x;
float e_iz = (bot->team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (bot->team == 1) ? intel_blu_x : intel_red_x;
float h_iz = (bot->team == 1) ? intel_blu_z : intel_red_z;
int h_home = (bot->team == 1) ? intel_blu_at_home : intel_red_at_home;
float goal_x = 0.0f, goal_z = 0.0f;
int need_supply = (bot->hp < (bot->max_hp * 50) / 100) || (bot->ammo <= 0 && bot->cls != 9);
if (bot->wp == 0) {
goal_x = gx + ((bot->team == 1) ? 2.5f : -2.5f); goal_z = gz;
if (dist_2d(bot->x - goal_x, bot->z - goal_z) < 1.3f) bot->wp = 1;
} else if (need_supply && !bot->has_intel) {
int found_sup = 0;
float best_sd = 999.0f;
if (bot->team == player_team && p_disp_active && p_disp_hp > 0) {
float dd = dist_2d(bot->x - p_disp_x, bot->z - p_disp_z);
if (dd < best_sd) { best_sd = dd; goal_x = p_disp_x; goal_z = p_disp_z; found_sup = 1; }
}
for (int a = 0; a < MAX_BOTS; a++) {
Bot* ally = bots + a;
if (ally->active && ally->team == bot->team && ally->disp_active && ally->disp_hp > 0) {
float dd = dist_2d(bot->x - ally->disp_x, bot->z - ally->disp_z);
if (dd < best_sd) { best_sd = dd; goal_x = ally->disp_x; goal_z = ally->disp_z; found_sup = 1; }
}
}
for (int p = 0; p < 6; p++) {
if (AT(health_boxes, p).timer == 0) {
float dh = dist_2d(bot->x - AT(health_boxes, p).x, bot->z - AT(health_boxes, p).z);
if (dh < best_sd) { best_sd = dh; goal_x = AT(health_boxes, p).x; goal_z = AT(health_boxes, p).z; found_sup = 1; }
}
}
if (!found_sup) {
int lk = (bot->team == 1) ? 0 : 1;
goal_x = AT(lockers, lk).x + ((bot->team == 1) ? 1.2f : -1.2f);
goal_z = AT(lockers, lk).z;
}
} else if (bot->role == 1 && bot->cls == 6 && !bot->has_intel) {
goal_x = h_ix + ((bot->team == 1) ? -2.2f : 2.2f);
goal_z = h_iz + ((bot->team == 1) ? 2.2f : -2.2f);
} else if (bot->has_intel) {
goal_x = h_ix; goal_z = h_iz;
if (h_home && dist_2d(bot->x - h_ix, bot->z - h_iz) < 2.4f && bot->y < 2.2f) {
bot->has_intel = 0; bot->score += 10; bot->wp = 1;
reset_intel_home((bot->team == 1) ? 2 : 1);
if (bot->team == 1) blu_caps++; else red_caps++;
}
} else if (target_kind != 0 && best_ed > 5.5f && (b % 2 == 1) && bot->cls != 8) {
goal_x = etx; goal_z = etz;
} else {
goal_x = e_ix; goal_z = e_iz;
int already_taken = (player_team == bot->team && has_intel);
for (int k = 0; k < MAX_BOTS; k++) if (AT(bots, k).team == bot->team && AT(bots, k).has_intel) already_taken = 1;
if (!already_taken && bot->cloak_timer == 0 && dist_2d(bot->x - e_ix, bot->z - e_iz) < 2.2f && bot->y < 2.2f) {
bot->has_intel = 1;
if (bot->team == 1) { intel_red_at_home = 0; intel_red_drop_timer = 0; }
else { intel_blu_at_home = 0; intel_blu_drop_timer = 0; }
}
if (!h_home && dist_2d(bot->x - h_ix, bot->z - h_iz) < 2.0f && bot->y < 2.2f) {
reset_intel_home(bot->team);
}
}
float tx = goal_x, tz = goal_z;
get_bot_waypoint(bot, goal_x, goal_z, &tx, &tz);
float bdx = tx - bot->x, bdz = tz - bot->z;
float bdist = dist_2d(bdx, bdz);
float step = get_class_spd(bot->cls) * 0.74f;
float vx = 0.0f, vz = 0.0f;
if (bdist > 0.25f) {
bot->yaw = atan2f(bdx, bdz);
bot->walk += 0.18f;
vx = (bdx / bdist) * step;
vz = (bdz / bdist) * step;
}
if (target_kind != 0 && setup_timer == 0 && bot->cls != 8) {
if (bot->dodge_timer == 0) {
bot->dodge_timer = 22 + (rand() % 28);
bot->dodge_dir = ((rand() % 2) == 0) ? 1.0f : -1.0f;
}
float aim_ang = atan2f(etx - bot->x, etz - bot->z);
vx = vx * 0.65f + cosf(aim_ang) * step * 0.65f * bot->dodge_dir;
vz = vz * 0.65f - sinf(aim_ang) * step * 0.65f * bot->dodge_dir;
if (bot->vy == 0.0f && (rand() % 90) == 0) bot->vy = 0.20f;
}
float nx = bot->x + vx;
float nz = bot->z + vz;
avoid_turbine_walls(&nx, &nz, bot->x, bot->z);
if (current_map == 3 && !is_doublecross_safe(nx, nz)) {
nx = (nx > 0.0f) ? 2.6f : -2.6f;
}
int cx = check_collision(nx, bot->y, bot->z, 0.42f, 1.75f, bot->team, NULL);
int cz = check_collision(bot->x, bot->y, nz, 0.42f, 1.75f, bot->team, NULL);
if (!cx) bot->x = nx;
if (!cz) bot->z = nz;
if ((cx || cz) && setup_timer == 0 && bot->vy == 0.0f) {
float step_g = 0.0f;
if (!check_collision(nx, bot->y + 0.65f, nz, 0.42f, 1.75f, bot->team, &step_g) && step_g > bot->y) {
bot->vy = 0.20f;
}
}
if (frame_tick % 30 == 0) {
if (dist_2d(bot->x - bot->last_x, bot->z - bot->last_z) < 0.35f && setup_timer == 0 && bot->cls != 8) {
bot->stuck_timer += 1.0f;
if (bot->stuck_timer >= 2.0f) {
float rx_s = bot->x + ((rand() % 3) - 1) * 1.1f;
float rz_s = bot->z + ((rand() % 3) - 1) * 1.1f;
if (is_doublecross_safe(rx_s, rz_s) && !check_collision(rx_s, bot->y, rz_s, 0.42f, 1.75f, bot->team, NULL)) {
bot->x = rx_s; bot->z = rz_s;
}
bot->vy = 0.20f;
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
}
if (bot->y < -4.0f) {
trigger_bot_death(b, -2, NULL, NULL, NULL, NULL, NULL);
continue;
}
if (current_map == 5 && fabsf(bot->x) < 1.25f && fabsf(bot->z) < 2.2f && bot->y < 1.3f && bot->uber_timer == 0) {
trigger_bot_death(b, -2, NULL, NULL, &kill_feed_timer, kill_feed_text, "SAWMILL BLADE");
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
float vy_shot = ((ety - bot->y) / (best_ed + 0.1f)) * rspd + ((bot->cls == 4) ? 0.14f : 0.0f);
spawn_rocket(bot->x + bfx * 0.65f, bot->y + 1.25f, bot->z + bfz * 0.65f, bfx * rspd, vy_shot, bfz * rspd, bot->team, (bot->cls == 4) ? 1 : 0);
} else {
if (bot->cls != 9) {
float aim_y = ety + ((target_kind >= 3) ? 0.72f : 1.15f);
spawn_tracer(bot->x + bfx * 0.55f, bot->y + 1.20f, bot->z + bfz * 0.55f, etx, aim_y, etz, (bot->team == 1) ? 0xEEFFDD66 : 0xEE6688FF, 3);
}
int acc = (bot->cls == 3) ? 90 : diff_acc;
if ((rand() % 100) < acc) {
int hit_d = apply_distance_falloff(bot->cls, bdmg, best_ed);
if (bot->cls == 8 && bot->y > 2.4f && best_ed > 12.0f) hit_d = 100;
if (target_kind == 3) {
p_sentry_hp -= hit_d;
if (p_sentry_hp <= 0) { p_sentry_active = 0; spawn_explosion(p_sentry_x, p_sentry_y + 0.6f, p_sentry_z); bot->score += 2; }
} else if (target_kind == 4) {
p_disp_hp -= hit_d;
if (p_disp_hp <= 0) { p_disp_active = 0; spawn_explosion(p_disp_x, p_disp_y + 0.6f, p_disp_z); bot->score += 2; }
} else if (target_kind == 5 && target_idx >= 0) {
Bot* own = bots + target_idx;
own->disp_hp -= hit_d;
if (own->disp_hp <= 0) { own->disp_active = 0; spawn_explosion(own->disp_x, own->disp_y + 0.6f, own->disp_z); bot->score += 2; }
} else if (target_kind == 1 && player_uber == 0 && !is_in_spawn_zone(cam_x, cam_z, player_team)) {
if (bot->cls == 9) {
float pfx = -sinf(yaw), pfz = -cosf(yaw);
if (((cam_x - bot->x) / (best_ed + 0.001f)) * pfx + ((cam_z - bot->z) / (best_ed + 0.001f)) * pfz > 0.30f) hit_d = 999;
}
player_hp -= hit_d;
if (bot->cls == 3) player_burn = 150;
if (player_hp <= 0) {
player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; bot->kills++; bot->score += 2; spec_init = 0;
if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, cam_y - 1.75f, cam_z); has_intel = 0; }
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "%s KILLED YOU", bot->name);
}
} else if (target_kind == 2 && target_idx >= 0) {
Bot* eb = bots + target_idx;
if (eb->uber_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team)) {
if (bot->cls == 9) {
float efx = sinf(eb->yaw), efz = cosf(eb->yaw);
if (((eb->x - bot->x) / (best_ed + 0.001f)) * efx + ((eb->z - bot->z) / (best_ed + 0.001f)) * efz > 0.30f) hit_d = 999;
}
eb->hp -= hit_d;
if (bot->cls == 3) eb->burn_timer = 150;
if (eb->hp <= 0) trigger_bot_death(target_idx, b, NULL, NULL, &kill_feed_timer, kill_feed_text, bot->name);
}
}
}
}
if (bot->ammo <= 0 && bot->cls != 9) bot->reload_timer = 65;
}
}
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
float g_fl = -10.0f;
if (check_collision(rk->x, rk->y, rk->z, 0.16f, 0.25f, rk->team, &g_fl)) { rk->x -= rk->vx; rk->z -= rk->vz; rk->vx *= -0.55f; rk->vz *= -0.55f; }
if (rk->y <= g_fl + 0.16f && rk->vy < 0.0f) { rk->y = g_fl + 0.16f; rk->vy = -rk->vy * 0.55f; rk->vx = 0.78f; rk->vz = 0.78f; }
if (rk->fuse <= 0) hit = 1;
} else if (rk->fuse <= 0 || check_collision(rk->x, rk->y, rk->z, 0.15f, 0.15f, rk->team, NULL)) {
hit = 1;
}
if (rk->team != player_team && !player_dead && !is_in_spawn_zone(cam_x, cam_z, player_team) &&
dist_2d(rk->x - cam_x, rk->z - cam_z) < 0.9f && fabsf(rk->y - (cam_y - 0.7f)) < 1.15f) hit = 1;
for (int b = 0; b < MAX_BOTS; b++) {
Bot eb = bots + b;
if (eb->active && eb->dead_timer == 0 && eb->team != rk->team && !is_in_spawn_zone(eb->x, eb->z, eb->team) &&
dist_2d(rk->x - eb->x, rk->z - eb->z) < 0.9f && fabsf(rk->y - (eb->y + 1.0f)) < 1.15f) hit = 1;
}
if (hit || fabsf(rk->x) > 40.0f || fabsf(rk->z) > 60.0f) {
rk->active = 0;
spawn_explosion(rk->x, rk->y, rk->z);
if (rk->team == player_team && (player_class == 2 || player_class == 4) && !player_dead) {
float rdist = dist_2d(cam_x - rk->x, cam_z - rk->z);
if (rdist < 4.5f && fabsf((cam_y - 1.75f) - rk->y) < 3.0f) {
float boost = (4.5f - rdist) / 4.5f;
vel_y = 0.32f + boost * 0.28f; on_ground = 0; jump_count = 1;
}
} else if (rk->team != player_team && !player_dead && player_uber == 0 && !is_in_spawn_zone(cam_x, cam_z, player_team)) {
if (dist_2d(cam_x - rk->x, cam_z - rk->z) < 3.4f && fabsf((cam_y - 1.75f) - rk->y) < 2.6f) {
player_hp -= (rk->kind == 1) ? 75 : 65;
if (player_hp <= 0) {
player_hp = 0; player_dead = 1; dead_timer = 240; player_deaths++; spec_init = 0;
if (has_intel) { drop_intel_at((player_team == 1) ? 2 : 1, cam_x, cam_y - 1.75f, cam_z); has_intel = 0; }
kill_feed_timer = 180; snprintf(kill_feed_text, 48, "YOU WERE BLOWN UP");
}
}
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot eb = bots + b;
if (eb->active && eb->dead_timer == 0 && eb->team != rk->team && eb->uber_timer == 0 && !is_in_spawn_zone(eb->x, eb->z, eb->team) &&
dist_2d(eb->x - rk->x, eb->z - rk->z) < 3.4f && fabsf(eb->y - rk->y) < 2.6f) {
int ed = (rk->kind == 1) ? 75 : 65;
eb->hp -= ed;
if (rk->team == player_team) spawn_dmg_popup(eb->x, eb->y + 1.85f, eb->z, ed);
if (eb->hp <= 0) trigger_bot_death(b, (rk->team == player_team) ? -1 : -2, &player_kills, &player_score, &kill_feed_timer, kill_feed_text, (rk->team == player_team) ? "YOU" : "EXPLOSION");
}
}
}
}
for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) AT(explosions, e).timer--;
for (int p = 0; p < MAX_DMG_POPUPS; p++) if (AT(dmg_popups, p).timer > 0) { AT(dmg_popups, p).timer--; AT(dmg_popups, p).y += 0.015f; }
if (blu_caps >= 3 || red_caps >= 3) {
intermission_mode = 1;
match_timer = intermission_sec * 60;
next_map = (current_map + 1) % 6;
}
}
sceGuStart(GU_DIRECT, list);
if (state == 0) {
sceGuClearColor(0xFF282523);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_text_gu(16, 16, "TEAM FORTRESS 2", COL_CREAM, 2);
draw_text_gu(16, 36, "PSP EDITION", COL_ORANGE, 1);
draw_tf_button(252, 12, 118, 26, "NAYTI IGRU", play_sub == 0 && menu_sel == 0, COL_GREEN);
draw_tf_button(378, 12, 86,  26, "VYYTI",      play_sub == 0 && menu_sel == 1, COL_DARK);
draw_tf_button(366, 234, 98, 26, "NASTROYKI",  play_sub == 0 && menu_sel == 2, COL_PANEL);
draw_panel(16, 56, 224, 170, COL_PANEL);
draw_text_gu(26, 66, "OBNOVLENIE", COL_ORANGE, 1);
draw_text_gu(26, 84,  "- 6 KART + SAWMILL DOZHD", COL_CREAM, 1);
draw_text_gu(26, 100, "- CHERTEZH RAZDATCHIKA (ENGI)", COL_CREAM, 1);
draw_text_gu(26, 116, "- SNIPER 2X PRICEL (100 DMG)", COL_CREAM, 1);
draw_text_gu(26, 132, "- SPY NEVIDIMOST & BACKSTAB", COL_CREAM, 1);
draw_text_gu(26, 148, "- VOZVRAT DIPLOMATA 10 SEK", COL_CREAM, 1);
draw_text_gu(26, 164, "- KAMERA NABLYUDENIYA 3-E LICO", COL_CREAM, 1);
draw_text_gu(26, 180, "- UMNYY II BOTOV (5V5)", COL_CREAM, 1);
char st_buf[64
];
int tot_m = AT(playtime_sec, 0) / 60;
snprintf(st_buf, 64, "VREMYA V IGRE: %d MIN", tot_m);
draw_text_gu(26, 206, st_buf, COL_GRAY, 1);
if (play_sub == 1) {
draw_panel(252, 56, 212, 160, COL_PANEL2);
draw_text_centered(252, 212, 70, "VYBERITE REZHIM", COL_CREAM, 1);
draw_tf_button(268, 108, 180, 36, "KAZUAL (5V5)", 1, COL_ORANGE);
draw_text_centered(252, 212, 186, "X: DALE   O: NAZAD", COL_GRAY, 1);
} else if (play_sub == 2) {
draw_panel(252, 56, 212, 168, COL_PANEL2);
draw_text_centered(252, 212, 68, "TIP IGRY", COL_CREAM, 1);
draw_tf_button(268, 96,  180, 34, "ZAHVAT FLAGA (CTF)", mode_sel == 0, COL_DARK);
draw_tf_button(268, 140, 180, 34, "TSAR GORY (SKORO)",  mode_sel == 1, 0xFF33302E);
draw_text_centered(252, 212, 198, "X: VYBRAT   O: NAZAD", COL_GRAY, 1);
} else if (play_sub == 3) {
draw_panel(252, 48, 212, 180, COL_PANEL2);
draw_text_centered(252, 212, 56, "VYBERITE KARTU", COL_CREAM, 1);
for (int m = 0; m < 6; m++) {
draw_tf_button(266, 72 + m * 23, 184, 20, get_map_name(m), map_sel == m, COL_DARK);
}
}
draw_text_gu(16, 246, "STRELKI: VYBOR   X: PODTVERDIT   O: NAZAD", COL_GRAY, 1);
} else if (state == 6) {
sceGuClearColor(0xFF282523);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(90, 44, 300, 184, COL_PANEL2);
draw_text_centered(90, 300, 56, "NASTROYKI (SOHRANYAYUTSYA)", COL_ORANGE, 1);
const char* diff_names[3] = { "LEGGKIE", "SREDNIE", "SLOZHNYE" };
char opt_buf[64];
snprintf(opt_buf, 64, "SLOZNOST BOTOV: < %s >", diff_names[bot_difficulty]);
draw_tf_button(114, 86, 252, 30, opt_buf, set_sel == 0, COL_DARK);
snprintf(opt_buf, 64, "PERERYV MEZHDU KARTAMI: < %d SEK >", intermission_sec);
draw_tf_button(114, 126, 252, 30, opt_buf, set_sel == 1, COL_DARK);
draw_tf_button(165, 174, 150, 28, "SOHRANIT I VYYTI", set_sel == 2, COL_GREEN);
} else if (state == 2) {
sceGuClearColor(0xFF221F1D);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(28, 16, 424, 240, COL_PANEL2);
draw_text_centered(28, 424, 28, "VYBERITE KOMANDU", COL_CREAM, 1);
for (int d = 0; d < 2; d++) {
int dx = 66 + d * 186;
int sel = (team_sel == d);
unsigned int dc = (d == 0) ? 0xFF9C5E2E : 0xFF32329C;
draw_rect(dx, 56, 162, 168, dc);
draw_rect(dx + 18, 72, 126, 54, 0x55181818);
draw_rect(dx + 136, 144, 12, 18, 0xFFBBBBBB);
draw_box_outline(dx - 2, 54, 166, 172, sel ? COL_ORANGE : COL_BORDER);
if (sel) draw_box_outline(dx - 3, 53, 168, 174, COL_WHITE);
draw_text_centered(dx, 162, 94, (d == 0) ? "BLU TEAM" : "RED TEAM", COL_WHITE, 1);
}
draw_text_centered(28, 424, 236, "VLEVO/VPRAVO: DVER   X: VOYTI   O: NAZAD", COL_GRAY, 1);
} else if (state == 3) {
sceGuClearColor(0xFF221F1D);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(14, 10, 452, 252, COL_PANEL2);
draw_text_gu(26, 20, "VYBOR KLASSA", COL_ORANGE, 1);
for (int i = 0; i < 9; i++) {
draw_tf_button(24, 38 + i * 23, 176, 20, get_class_name(i + 1), class_sel == i, COL_DARK);
}
draw_panel(212, 38, 242, 178, COL_BOARD);
draw_box_outline(212, 38, 242, 178, 0xFF7A6A58);
int cur_c = class_sel + 1;
char c_buf[64];
draw_text_gu(224, 50, get_class_name(cur_c), COL_ORANGE, 1);
snprintf(c_buf, 64, "ZDOROVE: %d HP", get_class_hp(cur_c));
draw_text_gu(224, 70, c_buf, COL_WHITE, 1);
draw_text_gu(224, 92, get_class_tip(cur_c), COL_CREAM, 1);
int c_min = AT(playtime_sec, cur_c) / 60;
int c_sec = AT(playtime_sec, cur_c) % 60;
snprintf(c_buf, 64, "NAIGRANO ZA KLASS: %d MIN %d SEK", c_min, c_sec);
draw_text_gu(224, 118, c_buf, COL_GREEN, 1);
draw_text_gu(224, 146, "ANALOG: OBZOR | [] O A X: HODBA", COL_GRAY, 1);
draw_text_gu(224, 164, "R: OGON | L: SPOSOBNOST | UP: PRYZHOK", COL_GRAY, 1);
draw_text_gu(224, 182, "SELECT: TABLICA SCHETA", COL_GRAY, 1);
draw_tf_button(296, 226, 158, 26, "V BOY (X)", 1, COL_GREEN);
} else if (state == 4) {
unsigned int bg = (current_map == 2) ? 0xFF3A1838 : ((current_map == 3) ? 0xFF1A100C : ((current_map == 5) ? 0xFF282422 : 0xFF8EC5F5));
sceGuClearColor(bg);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuEnable(GU_DEPTH_TEST);
float r_cam_x = cam_x, r_cam_y = cam_y, r_cam_z = cam_z, r_yaw = yaw, r_pitch = pitch;
if (player_dead) {
Bot* sb = bots + spectate_idx;
if (!sb->active || sb->dead_timer > 0) {
for (int k = 0; k < 4; k++) {
if (AT(bots, k).active && AT(bots, k).dead_timer == 0) { spectate_idx = k; sb = bots + k; spec_init = 0; break; }
}
}
if (sb->active && sb->dead_timer == 0) {
float des_yaw = sb->yaw + 3.14159f;
float des_x = sb->x + sinf(des_yaw) * 2.5f;
float des_y = sb->y + 2.05f;
float des_z = sb->z + cosf(des_yaw) * 2.5f;
if (!spec_init) {
spec_x = des_x; spec_y = des_y; spec_z = des_z;
spec_init = 1;
} else {
spec_x += (des_x - spec_x) * 0.16f;
spec_y += (des_y - spec_y) * 0.16f;
spec_z += (des_z - spec_z) * 0.16f;
}
r_cam_x = spec_x; r_cam_y = spec_y; r_cam_z = spec_z;
r_yaw = des_yaw; r_pitch = -0.14f;
}
}
float fov = (player_class == 8 && sniper_zoom && !player_dead) ? 26.0f : 65.0f;
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(fov, 480.0f / 272.0f, 0.30f, 180.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-r_pitch); sceGumRotateY(-r_yaw);
ScePspFVector3 cam_t = { -r_cam_x, -r_cam_y, -r_cam_z };
sceGumTranslate(&cam_t);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
draw_skybox(current_map, r_cam_x, r_cam_y, r_cam_z, anim);
for (int i = 0; i < map_count; i++) {
MapBox* mb = map_boxes + i;
if (mb->gate_team != 0 && setup_timer == 0) continue;
draw_3d_box(mb->x, mb->y, mb->z, mb->sx, mb->sy, mb->sz, mb->ct, mb->cs);
}
if (current_map == 5) {
draw_sawblade(0.0f, 0.78f, 0.0f, anim * 4.5f);
draw_rain(r_cam_x, r_cam_y, r_cam_z, frame_tick);
}
for (int i = 0; i < 6; i++) {
if (AT(ammo_boxes, i).timer == 0) {
sceGumPushMatrix();
ScePspFVector3 ap = { AT(ammo_boxes, i).x, AT(ammo_boxes, i).y, AT(ammo_boxes, i).z };
sceGumTranslate(&ap); sceGumRotateY(anim);
draw_3d_box(0, 0, 0, 0.50f, 0.36f, 0.36f, 0xFF44AA55, 0xFF287735);
sceGumPopMatrix();
}
if (AT(health_boxes, i).timer == 0) {
sceGumPushMatrix();
ScePspFVector3 hp_p = { AT(health_boxes, i).x, AT(health_boxes, i).y, AT(health_boxes, i).z };
sceGumTranslate(&hp_p); sceGumRotateY(-anim);
draw_3d_box(0, 0, 0, 0.50f, 0.40f, 0.50f, 0xFFEEEEEE, 0xFFCCCCCC);
draw_3d_box(0, 0.21f, 0, 0.32f, 0.04f, 0.11f, 0xFF2222DD, 0xFF2222DD);
draw_3d_box(0, 0.21f, 0, 0.11f, 0.04f, 0.32f, 0xFF2222DD, 0xFF2222DD);
sceGumPopMatrix();
}
}
for (int i = 0; i < 2; i++) draw_resupply_locker(AT(lockers, i).x, AT(lockers, i).y, AT(lockers, i).z, AT(lockers, i).team);
int blu_carried = (player_team == 2 && has_intel);
int red_carried = (player_team == 1 && has_intel);
for (int b = 0; b < MAX_BOTS; b++) {
if (AT(bots, b).team == 2 && AT(bots, b).has_intel) blu_carried = 1;
if (AT(bots, b).team == 1 && AT(bots, b).has_intel) red_carried = 1;
}
if (!blu_carried) draw_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1, anim);
if (!red_carried) draw_briefcase(intel_red_x, intel_red_y, intel_red_z, 2, anim);
if (p_sentry_active && p_sentry_hp > 0) draw_sentry(p_sentry_x, p_sentry_y, p_sentry_z, player_team, p_sentry_yaw, p_sentry_cd > 6, 0);
if (p_disp_active && p_disp_hp > 0) draw_dispenser(p_disp_x, p_disp_y, p_disp_z, player_team, yaw + 3.14159f, 0);
if (player_class == 6 && pda_open && !player_dead) {
float gx = cam_x - sinf(yaw) * 1.75f, gz = cam_z - cosf(yaw) * 1.75f;
if (build_choice == 0) draw_sentry(gx, cam_y - 1.75f, gz, player_team, yaw + 3.14159f, 0, 1);
else draw_dispenser(gx, cam_y - 1.75f, gz, player_team, yaw + 3.14159f, 1);
}
draw_tracers();
if (tracers) {
for (int i = 0; i < MAX_TRACERS; i++) if (AT(tracers, i).timer > 0) AT(tracers, i).timer--;
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bot = bots + b;
if (!bot->active) continue;
if (bot->sentry_active && bot->sentry_hp > 0) draw_sentry(bot->sentry_x, bot->sentry_y, bot->sentry_z, bot->team, bot->sentry_yaw, bot->sentry_cd > 12, 0);
if (bot->disp_active && bot->disp_hp > 0) draw_dispenser(bot->disp_x, bot->disp_y, bot->disp_z, bot->team, bot->yaw, 0);
if (bot->dead_timer == 0 && (bot->cloak_timer == 0 || bot->team == player_team)) {
sceGumPushMatrix();
ScePspFVector3 bp = { bot->x, bot->y, bot->z };
sceGumTranslate(&bp); sceGumRotateY(bot->yaw);
draw_character_model(bot->cls, bot->team, bot->uber_timer > 0, bot->walk, 1);
if (bot->has_intel) draw_briefcase(0.0f, 1.15f, -0.28f, (bot->team == 1) ? 2 : 1, 0.0f);
sceGumPopMatrix();
}
}
for (int r = 0; r < MAX_ROCKETS; r++) if (AT(rockets, r).active) {
draw_3d_box(AT(rockets, r).x, AT(rockets, r).y, AT(rockets, r).z, 0.22f, 0.22f, 0.30f, 0xFF33AAFF, 0xFF2266DD);
}
for (int e = 0; e < 12; e++) if (AT(explosions, e).timer > 0) {
float s = (13 - AT(explosions, e).timer) * 0.22f;
draw_3d_box(AT(explosions, e).x, AT(explosions, e).y, AT(explosions, e).z, s, s, s, 0xAA3399FF, 0xAA1144EE);
}
int bs_ready = 0;
if (player_class == 9 && !player_dead) {
float fx = -sinf(yaw), fz = -cosf(yaw);
for (int b = 4; b < MAX_BOTS; b++) {
Bot* eb = bots + b;
if (eb->active && eb->dead_timer == 0) {
float edx = eb->x - cam_x, edz = eb->z - cam_z;
float ed = dist_2d(edx, edz);
if (ed < 2.3f && ed > 0.1f) {
float efx = sinf(eb->yaw), efz = cosf(eb->yaw);
if (((edx / ed) * fx + (edz / ed) * fz > 0.65f) && ((edx / ed) * efx + (edz / ed) * efz > 0.30f)) {
bs_ready = 1;
break;
}
}
}
}
}
sceGuClear(GU_DEPTH_BUFFER_BIT);
if (!player_dead) draw_viewmodel(player_class, player_team, walk_bob, recoil, reload_timer, pda_open, build_choice, player_cloak, sniper_zoom, minigun_angle, bs_ready);
sceGuDisable(GU_DEPTH_TEST);
for (int p = 0; p < MAX_DMG_POPUPS; p++) if (AT(dmg_popups, p).timer > 0) {
int sx2, sy2;
if (project_to_screen(AT(dmg_popups, p).x, AT(dmg_popups, p).y, AT(dmg_popups, p).z, r_cam_x, r_cam_y, r_cam_z, r_yaw, r_pitch, &sx2, &sy2)) {
char dbuf[16];
snprintf(dbuf, 16, "-%d", AT(dmg_popups, p).dmg);
draw_text_gu(sx2 - 10, sy2, dbuf, 0xFF2222FF, 1);
}
}
if (player_class == 8 && sniper_zoom && !player_dead) {
draw_rect(0, 0, 124, 272, 0xFF050505);
draw_rect(356, 0, 124, 272, 0xFF050505);
draw_rect(124, 0, 232, 20, 0xFF050505);
draw_rect(124, 252, 232, 20, 0xFF050505);
draw_rect(124, 136, 232, 1, 0xAA000000);
draw_rect(240, 20, 1, 232, 0xAA000000);
draw_rect(238, 134, 5, 5, (player_team == 1) ? 0xFFFF8822 : 0xFF2222FF);
} else if (!player_dead) {
draw_rect(238, 132, 4, 8, COL_WHITE);
draw_rect(236, 134, 8, 4, COL_WHITE);
}
char hbuf[64];
if (setup_timer > 0) {
draw_panel(190, 6, 100, 18, COL_PANEL2);
snprintf(hbuf, 64, "SETUP 0:%02d", (setup_timer + 59) / 60);
draw_text_centered(190, 100, 11, hbuf, COL_ORANGE, 1);
} else {
int m_sec = (match_timer + 59) / 60;
draw_panel(204, 6, 72, 18, COL_PANEL2);
snprintf(hbuf, 64, "%02d:%02d", m_sec / 60, m_sec % 60);
draw_text_centered(204, 72, 11, hbuf, COL_CREAM, 1);
}
if (kill_feed_timer > 0) {
draw_panel(268, 28, 204, 18, COL_PANEL2);
draw_text_centered(268, 204, 33, kill_feed_text, COL_CREAM, 1);
}
draw_panel(8, 224, 118, 40, (player_team == 1) ? 0xDD6A4224 : 0xDD24246A);
draw_rect(18, 232, 10, 24, (player_hp < 50) ? 0xFF2222EE : 0xFFEEEEEE);
draw_rect(11, 239, 24, 10, (player_hp < 50) ? 0xFF2222EE : 0xFFEEEEEE);
snprintf(hbuf, 64, "%d", player_hp);
draw_text_centered(38, 84, 230, hbuf, (player_hp < 50) ? 0xFF3333FF : COL_WHITE, 1);
draw_text_centered(38, 84, 247, get_class_short(player_class), COL_CREAM, 1);
draw_panel(182, 244, 116, 20, COL_PANEL2);
draw_rect(188, 248, 28, 12, COL_BLU);
draw_rect(264, 248, 28, 12, COL_RED);
snprintf(hbuf, 64, "%d", blu_caps); draw_text_centered(188, 28, 251, hbuf, COL_WHITE, 1);
snprintf(hbuf, 64, "%d", red_caps); draw_text_centered(264, 28, 251, hbuf, COL_WHITE, 1);
draw_text_centered(216, 48, 251, "CTF (3)", COL_CREAM, 1);
draw_panel(340, 224, 132, 40, (player_team == 1) ? 0xDD6A4224 : 0xDD24246A);
if (player_class == 6) {
snprintf(hbuf, 64, "%d/%d  MTL:%d", clip, reserve_ammo, metal);
draw_text_centered(340, 132, 230, hbuf, COL_WHITE, 1);
draw_text_centered(340, 132, 247, pda_open ? (build_choice == 0 ? "TUREL (150)" : "RAZDATCHIK (100)") : "L: CHERTEZH", COL_ORANGE, 1);
} else {
snprintf(hbuf, 64, "%d / %d", clip, reserve_ammo);
draw_text_centered(340, 132, 230, hbuf, COL_WHITE, 1);
draw_text_centered(340, 132, 247, reload_timer > 0 ? "PEREZARYADKA" : (bs_ready ? "UDAR V SPINU!" : get_map_name(current_map)), bs_ready ? 0xFF3333FF : COL_GRAY, 1);
}
if (player_dead) {
draw_panel(120, 32, 240, 36, COL_PANEL2);
snprintf(hbuf, 64, "VOZROZHDENIE: %d S | %s", (dead_timer + 59) / 60, AT(bots, spectate_idx).name);
draw_text_centered(120, 240, 39, hbuf, 0xFF3333FF, 1);
draw_text_centered(120, 240, 53, "L / R: SMENIT SOYUZNIKA", COL_GRAY, 1);
}
if (intermission_mode || (pad.Buttons & PSP_CTRL_SELECT)) {
draw_panel(24, 14, 432, 240, 0xF01C1917);
draw_rect(32, 20, 204, 22, COL_BLU);
draw_rect(244, 20, 204, 22, COL_RED);
draw_text_centered(32, 204, 27, "BLU TEAM (5)", COL_WHITE, 1);
draw_text_centered(244, 204, 27, "RED TEAM (5)", COL_WHITE, 1);
for (int r = 0; r < 5; r++) {
draw_rect(32, 48 + r * 22, 204, 19, (r % 2 == 0) ? 0x44FFFFFF : 0x22FFFFFF);
draw_rect(244, 48 + r * 22, 204, 19, (r % 2 == 0) ? 0x44FFFFFF : 0x22FFFFFF);
}
int px_col = (player_team == 1) ? 38 : 250;
snprintf(hbuf, 64, "YOU (%s)   %d", get_class_short(player_class), player_score);
draw_text_gu(px_col, 53, hbuf, COL_ORANGE, 1);
int b_row = (player_team == 1) ? 1 : 0;
int r_row = (player_team == 2) ? 1 : 0;
for (int b = 0; b < MAX_BOTS; b++) {
if (AT(bots, b).team == 1 && b_row < 5) {
snprintf(hbuf, 64, "%-10s %d", AT(bots, b).name, AT(bots, b).score);
draw_text_gu(38, 53 + b_row * 22, hbuf, COL_WHITE, 1);
b_row++;
} else if (AT(bots, b).team == 2 && r_row < 5) {
snprintf(hbuf, 64, "%-10s %d", AT(bots, b).name, AT(bots, b).score);
draw_text_gu(250, 53 + r_row * 22, hbuf, COL_WHITE, 1);
r_row++;
}
}
draw_panel(32, 174, 416, 70, COL_PANEL2);
snprintf(hbuf, 64, "Kills: %d   Deaths: %d   Captures: %d/%d", player_kills, player_deaths, blu_caps, red_caps);
draw_text_gu(42, 184, hbuf, COL_CREAM, 1);
draw_text_gu(42, 202, "Server: TF2 PSP Local 5v5 (First to 3)", COL_GRAY, 1);
snprintf(hbuf, 64, "Map: %s", get_map_name(current_map));
draw_text_gu(42, 220, hbuf, COL_ORANGE, 1);
}
} else if (state == 5) {
sceGuClearColor(0xFF1F1C1A);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(150, 56, 180, 160, COL_PANEL2);
draw_text_centered(150, 180, 68, "PAUZA", COL_ORANGE, 1);
draw_tf_button(168, 92,  144, 24, "PRODOLZHIT",     pause_sel == 0, COL_GREEN);
draw_tf_button(168, 122, 144, 24, "SMENIT KLASS",   pause_sel == 1, COL_DARK);
draw_tf_button(168, 152, 144, 24, "SMENIT KOMANDU", pause_sel == 2, COL_DARK);
draw_tf_button(168, 182, 144, 24, "GLAVNOE MENYU",  pause_sel == 3, COL_DARK);
}
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
}
save_playtime_stats(playtime_sec);
sceKernelExitGame();
return 0;
}
