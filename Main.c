#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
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

#define MAX_BOTS    9
#define MAX_ROCKETS 24
#define MAX_TRACERS 36

#define AT(ptr, idx) (*((ptr) + (idx)))

typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int gate_team; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active, team, type; } Rocket;
typedef struct { float x0, y0, z0, x1, y1, z1; unsigned int col; int timer; } Tracer;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team, cd; } Locker;
typedef struct {
    int active, team, cls, hp, max_hp;
    int dead_timer, fire_cd, has_intel, wp, role, kills, deaths, score, burn_timer;
    float x, y, z, yaw, walk, stuck_timer, last_x, last_z, spin_angle;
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
int current_map = 0;
int setup_timer = 0;

float spawn_blu_x = -10.5f, spawn_blu_z = -28.0f, spawn_blu_yaw = -1.5708f;
float spawn_red_x = 10.5f, spawn_red_z = 28.0f, spawn_red_yaw = 1.5708f;
float gate_blu_x = -5.0f, gate_blu_z = -28.0f;
float gate_red_x = 5.0f, gate_red_z = 28.0f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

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

void spawn_rocket(float x, float y, float z, float vx, float vy, float vz, int team, int type) {
    if (!rockets) return;
    for (int i = 0; i < MAX_ROCKETS; i++) {
        if (!AT(rockets, i).active) {
            AT(rockets, i) = (Rocket){ x, y, z, vx, vy, vz, 1, team, type };
            return;
        }
    }
}

void spawn_explosion(float x, float y, float z) {
    if (!explosions) return;
    for (int e = 0; e < 12; e++) {
        if (AT(explosions, e).timer == 0) {
            AT(explosions, e) = (Explosion){ x, y, z, 14 };
            return;
        }
    }
}

void build_turbine_map() {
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

void build_2fort_map() {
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
void build_doublecross_map() {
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
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(160 * sizeof(MapBox));
if (!ammo_boxes) ammo_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!health_boxes) health_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!rockets) rockets = (Rocket*)malloc(MAX_ROCKETS * sizeof(Rocket));
if (!tracers) tracers = (Tracer*)malloc(MAX_TRACERS * sizeof(Tracer));
if (!explosions) explosions = (Explosion*)malloc(12 * sizeof(Explosion));
if (!lockers) lockers = (Locker*)malloc(2 * sizeof(Locker));
if (!bots) bots = (Bot*)malloc(MAX_BOTS * sizeof(Bot));
for (int i = 0; i < MAX_ROCKETS; i++) AT(rockets, i).active = 0;
for (int i = 0; i < MAX_TRACERS; i++) AT(tracers, i).timer = 0;
for (int i = 0; i < 12; i++) AT(explosions, i).timer = 0;
if (m == 0) build_turbine_map();
else if (m == 1) build_2fort_map();
else build_doublecross_map();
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
if (fire_flash > 0 && !ghost) {
draw_3d_box(0.0f, 0.71f, 0.80f, 0.26f, 0.26f, 0.22f, 0xFF44EEFF, 0xFF1188FF);
}
sceGumPopMatrix();
}
void draw_scattergun_model() {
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
void draw_class_weapon_model(int cls, int team, float spin_angle) {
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
void draw_character_model(int cls, int team, int uber, float walk_phase, float spin_angle, int third_person) {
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
draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.54f, 0.36f, 0xFF3C4C5C, 0xFF283440);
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
if (third_person) { ScePspFVector3 wp = { bw * 0.5f + 0.12f, 1.
08f, 0.42f }; sceGumTranslate(&wp); }
draw_class_weapon_model(cls, team, spin_angle);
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
draw_class_weapon_model(cls, team, minigun_angle);
}
sceGumPopMatrix();
sceGumMatrixMode(GU_VIEW); sceGumPopMatrix();
sceGumMatrixMode(GU_PROJECTION); sceGumPopMatrix();
sceGumMatrixMode(GU_MODEL);
}
int check_collision(float nx, float ny, float nz, int team, int ignore_gates) {
    if (!map_boxes) return 0;
    float r = 0.42f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0) {
            if (ignore_gates) continue;
            if (setup_timer <= 0 && b->gate_team == team) continue;
        }
        float hx = b->sx * 0.5f + r, hy = b->sy * 0.5f, hz = b->sz * 0.5f + r;
        if (fabsf(nx - b->x) < hx && fabsf(nz - b->z) < hz) {
            if (ny + 1.55f > b->y - hy && ny + 0.52f < b->y + hy) return 1;
        }
    }
    return 0;
}

float get_floor_y(float x, float y, float z) {
    if (!map_boxes) return -10.0f;
    float max_y = -10.0f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0) continue;
        if (fabsf(x - b->x) < b->sx * 0.5f + 0.35f && fabsf(z - b->z) < b->sz * 0.5f + 0.35f) {
            float top = b->y + b->sy * 0.5f;
            if (top <= y + 0.65f && top > max_y) max_y = top;
        }
    }
    return max_y;
}

int line_blocked_by_wall(float x0, float z0, float x1, float z1) {
    if (!map_boxes) return 0;
    for (int s = 1; s < 10; s++) {
        float t = (float)s / 10.0f;
        float px = x0 + (x1 - x0) * t, pz = z0 + (z1 - z0) * t;
        for (int i = 0; i < map_count; i++) {
            MapBox* b = map_boxes + i;
            if (b->gate_team != 0) continue;
            if (b->sy >= 2.5f && b->y - b->sy * 0.5f < 1.5f) {
                if (fabsf(px - b->x) < b->sx * 0.5f && fabsf(pz - b->z) < b->sz * 0.5f) return 1;
            }
        }
    }
    return 0;
}

int get_class_max_hp(int cls) {
    if (cls == 1 || cls == 6 || cls == 8 || cls == 9) return 125;
    if (cls == 2) return 200;
    if (cls == 3 || cls == 4) return 175;
    if (cls == 5) return 300;
    if (cls == 7) return 150;
    return 125;
}

int get_class_clip_max(int cls) {
    if (cls == 1 || cls == 6) return 6;
    if (cls == 2 || cls == 4) return 4;
    if (cls == 3) return 200;
    if (cls == 5) return 200;
    if (cls == 7) return 40;
    if (cls == 8) return 25;
    return 6;
}

int get_class_reserve_max(int cls) {
    if (cls == 1 || cls == 6) return 32;
    if (cls == 2) return 20;
    if (cls == 4) return 16;
    if (cls == 7) return 150;
    if (cls == 9) return 24;
    return 0;
}

void get_class_weapon_stats(int cls, int* dmg, int* cd, float* range) {
    if (cls == 1) { *dmg = 68; *cd = 32; *range = 15.0f; }
    else if (cls == 2) { *dmg = 82; *cd = 42; *range = 24.0f; }
    else if (cls == 3) { *dmg = 12; *cd = 5; *range = 7.2f; }
    else if (cls == 4) { *dmg = 88; *cd = 38; *range = 22.0f; }
    else if (cls == 5) { *dmg = 14; *cd = 6; *range = 19.0f; }
    else if (cls == 6) { *dmg = 58; *cd = 32; *range = 15.0f; }
    else if (cls == 7) { *dmg = 11; *cd = 7; *range = 16.0f; }
    else if (cls == 8) { *dmg = 95; *cd = 55; *range = 36.0f; }
    else { *dmg = 42; *cd = 26; *range = 16.0f; }
}

const char* get_class_name(int cls) {
    const char* n[10] = { "", "SCOUT", "SOLDIER", "PYRO", "DEMOMAN", "HEAVY", "ENGINEER", "MEDIC", "SNIPER", "SPY" };
    return (cls >= 1 && cls <= 9) ? n[cls] : "SCOUT";
}

void get_bot_spawn(int team, int idx, float* ox, float* oz, float* oyaw) {
    float bx = (team == 1) ? spawn_blu_x : spawn_red_x;
    float bz = (team == 1) ? spawn_blu_z : spawn_red_z;
    float s = (team == 1) ? -1.0f : 1.0f;
    *ox = bx + ((idx % 2 == 0) ? -1.1f : 1.1f);
    *oz = bz + s * (1.2f * (idx / 2));
    *oyaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
}

void init_bots(int player_team) {
    const char* b_names[MAX_BOTS] = { "MANN_CO", "ZEPPELIN", "ARCHIMEDES", "SAXTON", "TAVISH", "MUNDY", "DELL", "LUDWIG", "JEREMY" };
    int blu_classes[4];
    int red_classes[5];
    int blu_has_eng = 0, red_has_eng = 0;

    /* 100% шанс появления Медика (класс 7) в обеих командах */
    int blu_med_slot = rand() % 4;
    for (int i = 0; i < 4; i++) {
        if (i == blu_med_slot) blu_classes[i] = 7;
        else {
            int c = 1 + (rand() % 9);
            if (c == 7) c = 1 + (rand() % 6);
            blu_classes[i] = c;
            if (c == 6) blu_has_eng = 1;
        }
    }
    int red_med_slot = rand() % 5;
    for (int i = 0; i < 5; i++) {
        if (i == red_med_slot) red_classes[i] = 7;
        else {
            int c = 1 + (rand() % 9);
            if (c == 7) c = 1 + (rand() % 6);
            red_classes[i] = c;
            if (c == 6) red_has_eng = 1;
        }
    }

    int blu_idx = 0, red_idx = 0;
    for (int i = 0; i < MAX_BOTS; i++) {
        Bot* b = bots + i;
        int team = (i < 4) ? player_team : ((player_team == 1) ? 2 : 1);
        int slot = (team == 1) ? blu_idx++ : red_idx++;
        int cls = (team == 1) ? blu_classes[slot] : red_classes[slot];
        int has_eng = (team == 1) ? blu_has_eng : red_has_eng;
        b->active = 1; b->team = team; b->cls = cls;
        b->max_hp = get_class_max_hp(cls); b->hp = b->max_hp;
        b->dead_timer = 0; b->fire_cd = 15 + (i * 5); b->has_intel = 0; b->wp = 0;
        b->kills = 0; b->deaths = 0; b->score = 0; b->burn_timer = 0;
        /* Один бот-Инженер с шансом 50% охраняет разведданные */
        if (cls == 6 && (rand() % 2) == 0) b->role = 1;
        else if (!has_eng && slot == 0 && (rand() % 4) == 0) b->role = 1;
        else b->role = 0;
        b->walk = 0.0f; b->stuck_timer = 0.0f; b->spin_angle = 0.0f;
        b->name = b_names[i];
        get_bot_spawn(team, slot, &b->x, &b->z, &b->yaw);
        b->y = get_floor_y(b->x, 2.0f, b->z);
        if (b->y < -5.0f) b->y = 0.0f;
        b->last_x = b->x; b->last_z = b->z;
    }
}

void move_bot_smart(Bot* b, float tx, float tz, float spd) {
    float dx = tx - b->x, dz = tz - b->z;
    float d = dist_2d(dx, dz);
    if (d < 0.05f) return;
    float vx = (dx / d) * spd, vz = (dz / d) * spd;
    b->yaw = atan2f(dx, dz);
    int blocked_x = check_collision(b->x + vx, b->y, b->z, b->team, 1);
    int blocked_z = check_collision(b->x, b->y, b->z + vz, b->team, 1);
    if (!blocked_x) b->x += vx;
    if (!blocked_z) b->z += vz;
    if (blocked_x && !blocked_z) b->z += (tz >= b->z ? spd : -spd);
    else if (blocked_z && !blocked_x) b->x += (tx >= b->x ? spd : -spd);
    else if (blocked_x && blocked_z) {
        float sx = -vz, sz = vx;
        if (!check_collision(b->x + sx, b->y, b->z + sz, b->team, 1)) { b->x += sx; b->z += sz; }
        else if (!check_collision(b->x - sx, b->y, b->z - sz, b->team, 1)) { b->x -= sx; b->z -= sz; }
    }
    if (dist_2d(b->x - b->last_x, b->z - b->last_z) < spd * 0.25f) b->stuck_timer += 1.0f;
    else b->stuck_timer = 0.0f;
    if (b->stuck_timer > 24.0f) {
        b->x += ((rand() % 3) - 1) * 0.7f;
        b->z += ((rand() % 3) - 1) * 0.7f;
        b->stuck_timer = 0.0f;
    }
    b->last_x = b->x; b->last_z = b->z;
    float fy = get_floor_y(b->x, b->y + 0.5f, b->z);
    if (fy > -5.0f) b->y = fy;
    b->walk += 0.22f;
}

void draw_crosshair_hud(int cls, int sniper_zoom, int hit_timer, int burn_timer) {
    int cx = 240, cy = 136;
    if (burn_timer > 0) {
        draw_rect(0, 0, 480, 5, 0x881166FF);
        draw_rect(0, 267, 480, 5, 0x881166FF);
        draw_rect(0, 0, 5, 272, 0x881166FF);
        draw_rect(475, 0, 5, 272, 0x881166FF);
    }
    if (cls == 8 && sniper_zoom) {
        draw_rect(0, 0, 480, 32, 0xEE080808); draw_rect(0, 240, 480, 32, 0xEE080808);
        draw_rect(0, 32, 110, 208, 0xEE080808); draw_rect(370, 32, 110, 208, 0xEE080808);
        draw_rect(110, cy, 260, 1, 0xAA222222); draw_rect(cx, 32, 1, 208, 0xAA222222);
        draw_rect(cx - 2, cy - 2, 5, 5, 0xFF2222FF);
        draw_text_gu(315, 224, "CHARGE 100%", 0xFF44EEFF, 1);
    } else {
        unsigned int col = (hit_timer > 0) ? 0xFF2222FF : 0xEEFFFFFF;
        draw_rect(cx - 8, cy, 5, 2, col); draw_rect(cx + 4, cy, 5, 2, col);
        draw_rect(cx, cy - 8, 2, 5, col); draw_rect(cx, cy + 4, 2, 5, col);
        if (hit_timer > 0) {
            draw_rect(cx - 5, cy - 5, 3, 3, 0xFF2222FF); draw_rect(cx + 3, cy - 5, 3, 3, 0xFF2222FF);
            draw_rect(cx - 5, cy + 3, 3, 3, 0xFF2222FF); draw_rect(cx + 3, cy + 3, 3, 3, 0xFF2222FF);
        }
    }
}

void draw_match_hud(int team, int cls, int hp, int max_hp, int clip, int reserve, int uber, int cloak, int metal, int blue_caps, int red_caps, int pda_open, int pda_sel, int sentry_active, int sentry_hp, int burn_timer) {
    unsigned int t_col = (team == 1) ? COL_BLU : COL_RED;
    draw_rect(175, 4, 130, 18, 0xCC1B1917);
    draw_box_outline(175, 4, 130, 18, COL_BORDER);
    draw_rect(177, 6, 42, 14, COL_BLU);
    draw_rect(261, 6, 42, 14, COL_RED);
    char sb[24];
    sprintf(sb, "BLU %d", blue_caps); draw_text_gu(181, 10, sb, COL_WHITE, 1);
    sprintf(sb, "RED %d", red_caps);  draw_text_gu(265, 10, sb, COL_WHITE, 1);
    if (setup_timer > 0) {
        sprintf(sb, "0:%02d", (setup_timer + 59) / 60);
        draw_text_centered(219, 42, 10, sb, 0xFF55EEFF, 1);
    } else draw_text_centered(219, 42, 10, "5V5", COL_CREAM, 1);

    draw_panel(8, 216, 128, 48, 0xDD221F1D);
    draw_rect(8, 216, 6, 48, t_col);
    draw_text_gu(20, 222, get_class_name(cls), COL_CREAM, 1);
    if (burn_timer > 0) draw_text_gu(82, 222, "BURN!", 0xFF2288FF, 1);
    sprintf(sb, "%d", hp);
    draw_text_gu(20, 234, sb, (hp < max_hp / 3) ? 0xFF3333FF : COL_WHITE, 2);
    draw_rect(20, 253, 108, 6, 0xFF141210);
    int hbw = (hp * 106) / max_hp; if (hbw > 106) hbw = 106; if (hbw < 0) hbw = 0;
    draw_rect(21, 254, hbw, 4, (hp < max_hp / 3) ? 0xFF3333FF : COL_GREEN);

    draw_panel(344, 216, 128, 48, 0xDD221F1D);
    draw_rect(466, 216, 6, 48, t_col);
    if (cls == 7) {
        draw_text_gu(352, 222, "UBERCHARGE", COL_CREAM, 1);
        sprintf(sb, "%d%%", uber); draw_text_gu(352, 234, sb, COL_WHITE, 2);
        draw_rect(352, 253, 108, 6, 0xFF141210);
        draw_rect(353, 254, (uber * 106) / 100, 4, 0xFF33BBFF);
    } else if (cls == 6) {
sprintf(sb, "METAL %d", metal); draw_text_gu(352, 222, sb, 0xFF66CCFF, 1);
sprintf(sb, "%d/%d", clip, reserve); draw_text_gu(352, 238, sb, COL_WHITE, 2);
} else if (cls == 9) {
draw_text_gu(352, 222, cloak ? "CLOAKED" : "DISGUISE", COL_CREAM, 1);
sprintf(sb, "%d/%d", clip, reserve); draw_text_gu(352, 238, sb, COL_WHITE, 2);
} else {
draw_text_gu(352, 222, "AMMO", COL_GRAY, 1);
if (reserve > 0) sprintf(sb, "%d/%d", clip, reserve); else sprintf(sb, "%d", clip);
draw_text_gu(352, 238, sb, COL_WHITE, 2);
}
if (cls == 6) {
draw_panel(8, 30, 108, 28, 0xCC1E1B19);
if (sentry_active) {
sprintf(sb, "SENTRY HP:%d", sentry_hp);
draw_text_gu(14, 36, sb, 0xFF55EE55, 1);
draw_text_gu(14, 47, "SELECT: PDA", COL_GRAY, 1);
} else {
draw_text_gu(14, 36, "NO SENTRY", COL_GRAY, 1);
draw_text_gu(14, 47, "SELECT: BUILD", COL_ORANGE, 1);
}
}
if (cls == 6 && pda_open) {
draw_panel(110, 56, 260, 132, 0xF0252220);
draw_rect(110, 56, 260, 20, COL_ORANGE);
draw_text_centered(110, 260, 62, "CONSTRUCTION PDA", COL_WHITE, 1);
draw_panel(124, 86, 110, 74, (pda_sel == 0) ? 0xFF3E3832 : COL_PANEL2);
draw_box_outline(124, 86, 110, 74, (pda_sel == 0) ? COL_ORANGE : COL_BORDER);
draw_text_centered(124, 110, 96, "SENTRY GUN", COL_WHITE, 1);
draw_text_centered(124, 110, 114, "COST: 130 METAL", (metal >= 130) ? 0xFF55EE55 : 0xFF4444FF, 1);
draw_text_centered(124, 110, 134, "[X] PLACE HERE", COL_CREAM, 1);
draw_panel(246, 86, 110, 74, (pda_sel == 1) ? 0xFF3E3832 : COL_PANEL2);
draw_box_outline(246, 86, 110, 74, (pda_sel == 1) ? COL_ORANGE : COL_BORDER);
draw_text_centered(246, 110, 96, "DEMOLISH", COL_WHITE, 1);
draw_text_centered(246, 110, 114, sentry_active ? "SENTRY ACTIVE" : "NOT BUILT", COL_GRAY, 1);
draw_text_centered(246, 110, 134, "[X] DESTROY", COL_CREAM, 1);
draw_text_centered(110, 260, 172, "LEFT/RIGHT: SELECT   SELECT: CLOSE", COL_GRAY, 1);
}
}
void draw_scoreboard(int player_team, int player_cls, int p_kills, int p_deaths, int p_score, int blue_caps, int red_caps) {
draw_panel(28, 22, 424, 228, 0xF21E1C1A);
draw_rect(34, 28, 202, 22, COL_BLU);
draw_rect(244, 28, 202, 22, COL_RED);
char hdr[32];
sprintf(hdr, "BLU TEAM   CAPS: %d", blue_caps); draw_text_gu(42, 35, hdr, COL_WHITE, 1);
sprintf(hdr, "RED TEAM   CAPS: %d", red_caps);  draw_text_gu(252, 35, hdr, COL_WHITE, 1);
draw_text_gu(40, 56, "NAME       CLS   K  D  SC", COL_GRAY, 1);
draw_text_gu(250, 56, "NAME       CLS   K  D  SC", COL_GRAY, 1);
int blu_row = 0, red_row = 0;
char line[48];
if (player_team == 1) {
sprintf(line, "YOU        %.3s  %2d %2d %3d", get_class_name(player_cls), p_kills, p_deaths, p_score);
draw_rect(36, 68 + blu_row * 26, 198, 22, 0xFF3A3530);
draw_text_gu(40, 75 + blu_row * 26, line, 0xFF66EEFF, 1);
blu_row++;
} else {
sprintf(line, "YOU        %.3s  %2d %2d %3d", get_class_name(player_cls), p_kills, p_deaths, p_score);
draw_rect(246, 68 + red_row * 26, 198, 22, 0xFF3A3530);
draw_text_gu(250, 75 + red_row * 26, line, 0xFF66EEFF, 1);
red_row++;
}
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = bots + i;
if (!b->active) continue;
sprintf(line, "%-10s %.3s  %2d %2d %3d", b->name, get_class_name(b->cls), b->kills, b->deaths, b->score);
if (b->team == 1 && blu_row < 5) {
draw_rect(36, 68 + blu_row * 26, 198, 22, COL_PANEL2);
draw_text_gu(40, 75 + blu_row * 26, line, (b->dead_timer > 0) ? COL_GRAY : COL_CREAM, 1);
blu_row++;
} else if (b->team == 2 && red_row < 5) {
draw_rect(246, 68 + red_row * 26, 198, 22, COL_PANEL2);
draw_text_gu(250, 75 + red_row * 26, line, (b->dead_timer > 0) ? COL_GRAY : COL_CREAM, 1);
red_row++;
}
}
draw_text_centered(28, 424, 234, "HOLD DOWN: SCOREBOARD   START: MENU", COL_GRAY, 1);
}
void draw_class_preview_3d(int cls, int team, float spin) {
sceGumMatrixMode(GU_PROJECTION); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumPerspective(42.0f, 480.0f / 272.0f, 0.1f, 20.0f);
sceGumMatrixMode(GU_VIEW); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumPushMatrix(); sceGumLoadIdentity();
ScePspFVector3 pos = { -1.05f, -0.92f, -3.2f };
sceGumTranslate(&pos);
sceGumRotateY(spin);
draw_character_model(cls, team, 0, spin * 1.6f, spin * 3.0f, 1);
sceGumPopMatrix();
sceGumMatrixMode(GU_VIEW); sceGumPopMatrix();
sceGumMatrixMode(GU_PROJECTION); sceGumPopMatrix();
sceGumMatrixMode(GU_MODEL);
}
static unsigned int attribute((aligned(16))) list[262144];
int exit_callback(int arg1, int arg2, void *common) { sceKernelExitGame(); return 0; }
int CallbackThread(SceSize args, void *argp) { int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL); sceKernelRegisterExitCallback(cbid); sceKernelSleepThreadCB(); return 0; }
int SetupCallbacks(void) { int thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0); if (thid >= 0) sceKernelStartThread(thid, 0, 0); return thid; }
int main(int argc, char* argv[]) {
SetupCallbacks();
sceCtrlSetSamplingCycle(0);
sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
sceGuInit();
sceGuStart(GU_DIRECT, list);
sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
sceGuDepthRange(65535, 0);
sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
sceGuEnable(GU_SCISSOR_TEST);
sceGuDepthFunc(GU_GEQUAL);
sceGuEnable(GU_DEPTH_TEST);
sceGuShadeModel(GU_SMOOTH);
sceGuEnable(GU_CULL_FACE);
sceGuFrontFace(GU_CW);
sceGuEnable(GU_BLEND);
sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
sceGuFinish(); sceGuSync(0, 0);
sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);
int state = 0, menu_sel = 0, sub_sel = 0, pause_sel = 0;
int team_sel = 1, class_sel = 1, map_sel = 0;
int opt_sens = 5, opt_fov = 75, opt_bots = 1;
int player_team = 1, player_cls = 1;
int hp = 125, max_hp = 125, clip = 6, reserve = 32, uber = 0, uber_active = 0;
int cloak = 0, metal = 200, fire_cd = 0, reload_timer = 0, hit_timer = 0, dead_timer = 0, burn_timer = 0;
int blue_caps = 0, red_caps = 0, player_has_intel = 0, win_team = 0;
int p_kills = 0, p_deaths = 0, p_score = 0;
int pda_open = 0, pda_sel = 0, sentry_active = 0, sentry_hp = 150, sentry_cd = 0;
int sniper_zoom = 0;
float sentry_x = 0.0f, sentry_y = 0.0f, sentry_z = 0.0f, sentry_yaw = 0.0f;
float px = 0.0f, py = 0.0f, pz = 0.0f, vy = 0.0f, yaw = 0.0f, pitch = 0.0f;
float bob = 0.0f, recoil = 0.0f, anim_time = 0.0f, minigun_spin = 0.0f;
int blu_intel_state = 0, red_intel_state = 0;
float b_ix = 0.0f, b_iy = 1.18f, b_iz = 0.0f, r_ix = 0.0f, r_iy = 1.18f, r_iz = 0.0f;
unsigned int old_buttons = 0;
build_selected_map(0);
while (1) {
SceCtrlData pad;
sceCtrlReadBufferPositive(&pad, 1);
unsigned int pressed = pad.Buttons & ~old_buttons;
old_buttons = pad.Buttons;
anim_time += 0.04f;
sceGuStart(GU_DIRECT, list);
sceGuClearColor(0xFF1A1817);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
if (state == 0) {
draw_rect(0, 0, 480, 272, 0xFF1C1917);
draw_rect(260, 0, 220, 272, 0xFF24201D);
draw_panel(22, 18, 224, 48, COL_PANEL);
draw_rect(22, 18, 6, 48, COL_ORANGE);
draw_text_gu(36, 26, "TEAM FORTRESS 2", COL_CREAM, 2);
draw_text_gu(36, 48, "PSP CASUAL EDITION 5V5", COL_ORANGE, 1);
const char* items[5] = { "FIND A GAME", "CLASS LOADOUT", "OPTIONS", "CREDITS", "QUIT" };
for (int i = 0; i < 5; i++) draw_tf_button(22, 82 + i * 32, 224, 26, items[i], (menu_sel == i), COL_PANEL);
draw_panel(268, 18, 190, 236, COL_PANEL2);
draw_rect(268, 18, 190, 20, COL_BOARD);
draw_text_gu(276, 24, "CASUAL 5V5 BRIEFING", COL_WHITE, 1);
draw_text_gu(276, 48, "MODE: CAPTURE THE FLAG", COL_CREAM, 1);
const char* mnames[3] = { "CTF_TURBINE", "CTF_2FORT", "CTF_DOUBLECROSS" };
char mbuf[32]; sprintf(mbuf, "MAP: %s", mnames[map_sel]);
draw_text_gu(276, 64, mbuf, COL_ORANGE, 1);
draw_text_gu(276, 86, "100% MEDIC IN BOTH TEAMS", 0xFF55EE55, 1);
draw_text_gu(276, 100, "50% ENGIE INTEL DEFENSE", 0xFF66CCFF, 1);
draw_text_gu(276, 114, "FAIR BOT DMG + TRACERS", COL_CREAM, 1);
draw_text_gu(276, 128, "PYRO FLAME + AFTERBURN", COL_CREAM, 1);
draw_text_gu(276, 226, "UP/DOWN: NAV   X: SELECT", COL_GRAY, 1);
if (pressed & PSP_CTRL_UP) menu_sel = (menu_sel + 4) % 5;
if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 5;
if (pressed & PSP_CTRL_CROSS) {
if (menu_sel == 0) { state = 1; sub_sel = 0; }
else if (menu_sel == 1) { state = 2; sub_sel = class_sel - 1; }
else if (menu_sel == 2) { state = 3; sub_sel = 0; }
else if (menu_sel == 3) state = 4;
else if (menu_sel == 4) sceKernelExitGame();
}
}
else if (state == 1) {
draw_panel(40, 28, 400, 216, COL_PANEL);
draw_rect(40, 28, 400, 22, COL_ORANGE);
draw_text_gu(52, 35, "FIND A GAME - CASUAL (5V5)", COL_WHITE, 1);
const char* mnames[3] = { "CTF_TURBINE", "CTF_2FORT", "CTF_DOUBLECROSS" };
char l1[40], l2[40], l3[40];
sprintf(l1, "MAP: < %s >", mnames[map_sel]);
sprintf(l2, "TEAM: < %s >", (team_sel == 1) ? "BLU (BUILDERS)" : "RED (RELIABLE)");
sprintf(l3, "CLASS: < %s >", get_class_name(class_sel));
draw_tf_button(64, 68, 352, 30, l1, (sub_sel == 0), COL_PANEL2);
draw_tf_button(64, 106, 352, 30, l2, (sub_sel == 1), (team_sel == 1) ? COL_BLU : COL_RED);
draw_tf_button(64, 144, 352, 30, l3, (sub_sel == 2), COL_PANEL2);
draw_tf_button(64, 188, 352, 32, "START MATCH", (sub_sel == 3), COL_GREEN);
if (pressed & PSP_CTRL_UP) sub_sel = (sub_sel + 3) % 4;
if (pressed & PSP_CTRL_DOWN) sub_sel = (sub_sel + 1) % 4;
if (pressed & PSP_CTRL_LEFT) {
if (sub_sel == 0) map_sel = (map_sel + 2) % 3;
if (sub_sel == 1) team_sel = (team_sel == 1) ? 2 : 1;
if (sub_sel == 2) class_sel = (class_sel == 1) ? 9 : (class_sel - 1);
}
if (pressed & PSP_CTRL_RIGHT) {
if (sub_sel == 0) map_sel = (map_sel + 1) % 3;
if (sub_sel == 1) team_sel = (team_sel == 1) ? 2 : 1;
if (sub_sel == 2) class_sel = (class_sel % 9) + 1;
}
if (pressed & PSP_CTRL_CIRCLE) state = 0;
if ((pressed & PSP_CTRL_CROSS) && sub_sel == 3) {
current_map = map_sel; build_selected_map(current_map);
player_team = team_sel; player_cls = class_sel;
max_hp = get_class_max_hp(player_cls); hp = max_hp;
clip = get_class_clip_max(player_cls); reserve = get_class_reserve_max(player_cls);
uber = 0; uber_active = 0; cloak = 0; metal = 200; pda_open = 0; sentry_active = 0; sniper_zoom = 0; burn_timer = 0;
blue_caps = 0; red_caps = 0; player_has_intel = 0; setup_timer = 300;
p_kills = 0; p_deaths = 0; p_score = 0;
blu_intel_state = 0; red_intel_state = 0;
b_ix = intel_blu_x; b_iy = intel_blu_y; b_iz = intel_blu_z;
r_ix = intel_red_x; r_iy = intel_red_y; r_iz = intel_red_z;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = get_floor_y(px, 2.0f, pz); if (py < -5.0f) py = 0.0f;
vy = 0.0f; pitch = 0.0f; dead_timer = 0; reload_timer = 0;
init_bots(player_team);
state = 5;
}
}
else if (state == 2 || state == 7) {
draw_panel(16, 14, 448, 244, COL_PANEL);
draw_rect(16, 14, 448, 22, COL_ORANGE);
draw_text_gu(26, 21, "SELECT A CLASS", COL_WHITE, 1);
draw_class_preview_3d(sub_sel + 1, team_sel, anim_time);
int sel_c = sub_sel + 1;
draw_panel(220, 46, 232, 134, COL_PANEL2);
draw_text_gu(230, 54, get_class_name(sel_c), COL_CREAM, 2);
char hbuf[32]; sprintf(hbuf, "MAX HEALTH: %d", get_class_max_hp(sel_c));
draw_text_gu(230, 78, hbuf, 0xFF55EE55, 1);
const char* wnames[10] = { "", "SCATTERGUN", "ROCKET LAUNCHER", "FLAMETHROWER", "GRENADE LAUNCHER", "MINIGUN", "SHOTGUN + SENTRY", "SYRINGE + UBER", "SNIPER RIFLE", "REVOLVER + CLOAK" };
draw_text_gu(230, 94, wnames[sel_c], COL_ORANGE, 1);
const char* perks[10] = { "", "FASTEST SPEED + DOUBLE JUMP", "SPLASH ROCKETS", "FLAME STREAM + AFTERBURN", "HIGH EXPLOSIVE GRENADES", "300 HP + RAPID MINIGUN", "SELECT: BUILD SENTRY (130)", "TRIANGLE: 100% UBERCHARGE", "TRIANGLE: SNIPER SCOPE", "TRIANGLE: INVISIBILITY" };
draw_text_gu(230, 114, perks[sel_c], COL_GRAY, 1);
draw_text_gu(230, 158, "LEFT/RIGHT: CLASS   X: CONFIRM", COL_WHITE, 1);
for (int i = 0; i < 9; i++) {
char num[4]; sprintf(num, "%d", i + 1);
draw_tf_button(220 + i * 26, 192, 23, 28, num, (sub_sel == i), COL_PANEL2);
}
if (pressed & PSP_CTRL_LEFT) sub_sel = (sub_sel + 8) % 9;
if (pressed & PSP_CTRL_RIGHT) sub_sel = (sub_sel + 1) % 9;
if (pressed & PSP_CTRL_CIRCLE) state = (state == 7) ? 6 : 0;
if (pressed & PSP_CTRL_CROSS) {
class_sel = sub_sel + 1;
if (state == 7) {
player_cls = class_sel; max_hp = get_class_max_hp(player_cls); hp = max_hp;
clip = get_class_clip_max(player_cls); reserve = get_class_reserve_max(player_cls);
sniper_zoom = 0; pda_open = 0; cloak = 0; uber_active = 0; reload_timer = 0; burn_timer = 0;
state = 5;
} else state = 0;
}
}
else if (state == 3) {
draw_panel(60, 36, 360, 200, COL_PANEL);
draw_rect(60, 36, 360, 22, COL_ORANGE);
draw_text_gu(72, 43, "OPTIONS", COL_WHITE, 1);
char o1[32], o2[32], o3[32];
sprintf(o1, "LOOK SENSITIVITY: < %d >", opt_sens);
sprintf(o2, "FIELD OF VIEW: < %d >", opt_fov);
sprintf(o3, "5V5 BOTS: < %s >", opt_bots ? "ENABLED" : "DISABLED");
draw_tf_button(84, 76, 312, 30, o1, (sub_sel == 0), COL_PANEL2);
draw_tf_button(84, 114, 312, 30, o2, (sub_sel == 1), COL_PANEL2);
draw_tf_button(84, 152, 312, 30, o3, (sub_sel == 2), COL_PANEL2);
draw_tf_button(84, 192, 312, 28, "BACK", (sub_sel == 3), COL_GREEN);
if (pressed & PSP_CTRL_UP) sub_sel = (sub_sel + 3) % 4;
if (pressed & PSP_CTRL_DOWN) sub_sel = (sub_sel + 1) % 4;
if (pressed & PSP_CTRL_LEFT) {
if (sub_sel == 0 && opt_sens > 1) opt_sens--;
if (sub_sel == 1 && opt_fov > 60) opt_fov -= 5;
if (sub_sel == 2) opt_bots = !opt_bots;
}
if (pressed & PSP_CTRL_RIGHT) {
if (sub_sel == 0 && opt_sens < 10) opt_sens++;
if (sub_sel == 1 && opt_fov < 95) opt_fov += 5;
if (sub_sel == 2) opt_bots = !opt_bots;
}
if ((pressed & PSP_CTRL_CIRCLE) || ((pressed & PSP_CTRL_CROSS) && sub_sel == 3)) state = 0;
}
else if (state == 4) {
draw_panel(60, 44, 360, 184, COL_PANEL);
draw_rect(60, 44, 360, 22, COL_ORANGE);
draw_text_gu(72, 51, "CREDITS", COL_WHITE, 1);
draw_text_centered(60, 360, 92, "TEAM FORTRESS 2 PSP EDITION", COL_CREAM, 1);
draw_text_centered(60, 360, 114, "CUSTOM 3D ENGINE FOR PLAYSTATION PORTABLE", COL_GRAY, 1);
draw_text_centered(60, 360, 136, "MAPS: TURBINE, 2FORT, DOUBLECROSS (5V5)", COL_ORANGE, 1);
draw_tf_button(140, 180, 200, 28, "BACK TO MENU", 1, COL_GREEN);
if ((pressed & PSP_CTRL_CIRCLE) || (pressed & PSP_CTRL_CROSS)) state = 0;
}
else if (state == 8) {
draw_panel(80, 56, 320, 160, COL_PANEL);
draw_rect(80, 56, 320, 24, (win_team == 1) ? COL_BLU : COL_RED);
draw_text_centered(80, 320, 64, (win_team == 1) ? "BLU TEAM VICTORY!" : "RED TEAM VICTORY!", COL_WHITE, 1);
char wb[48]; sprintf(wb, "FINAL SCORE   BLU %d - %d RED", blue_caps, red_caps);
draw_text_centered(80, 320, 102, wb, COL_CREAM, 1);
sprintf(wb, "YOUR STATS: %d KILLS / %d DEATHS", p_kills, p_deaths);
draw_text_centered(80, 320, 122, wb, 0xFF66EEFF, 1);
draw_tf_button(130, 162, 220, 30, "RETURN TO MAIN MENU", 1, COL_ORANGE);
if ((pressed & PSP_CTRL_CROSS) || (pressed & PSP_CTRL_START)) state = 0;
}
else if (state == 5 || state == 6 || state == 7) {
if (state == 5) {
if (setup_timer > 0) setup_timer--;
if (fire_cd > 0) fire_cd--;
if (hit_timer > 0) hit_timer--;
if (sentry_cd > 0) sentry_cd--;
if (recoil > 0.0f) { recoil -= 0.12f; if (recoil < 0.0f) recoil = 0.0f; }
/* Обработка перезарядки с завершением по окончании таймера */
if (reload_timer > 0) {
reload_timer--;
if (reload_timer == 0) {
int cmax = get_class_clip_max(player_cls);
int need = cmax - clip;
if (reserve > 0) {
if (need > reserve) need = reserve;
clip += need; reserve -= need;
} else {
clip = cmax;
}
}
}
/* Горение игрока от огнемёта Пиро */
if (burn_timer > 0 && dead_timer == 0) {
burn_timer--;
if (burn_timer % 25 == 0 && !uber_active) {
hp -= 3;
if (hp <= 0) {
hp = 0; dead_timer = 150; p_deaths++; burn_timer = 0;
if (player_has_intel) {
player_has_intel = 0;
if (player_team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
}
}
if (uber_active) {
uber--;
if (uber <= 0) { uber = 0; uber_active = 0; }
} else if (player_cls == 7 && uber < 100 && ((int)(anim_time * 25) % 8 == 0)) {
uber++;
}
if (dead_timer > 0) {
dead_timer--;
if (dead_timer == 0) {
hp = max_hp; clip = get_class_clip_max(player_cls); reserve = get_class_reserve_max(player_cls);
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = get_floor_y(px, 2.0f, pz); if (py < -5.0f) py = 0.0f;
vy = 0.0f; cloak = 0; pda_open = 0; sniper_zoom = 0; reload_timer = 0; burn_timer = 0;
}
} else {
float turn_spd = (0.025f + opt_sens * 0.006f) * (sniper_zoom ? 0.42f : 1.0f);
if (pad.Buttons & PSP_CTRL_SQUARE) yaw -= turn_spd;
if (pad.Buttons & PSP_CTRL_CIRCLE) yaw += turn_spd;
if (pressed & PSP_CTRL_UP) { pitch += 0.14f; if (pitch > 0.75f) pitch = 0.75f; }
if ((pressed & PSP_CTRL_DOWN) && !(pad.Buttons & PSP_CTRL_DOWN)) { pitch -= 0.14f; if (pitch < -0.75f) pitch = -0.75f; }
if (player_cls == 6 && (pressed & PSP_CTRL_SELECT)) pda_open = !pda_open;
if (pda_open) {
if (pressed & PSP_CTRL_LEFT) pda_sel = 0;
if (pressed & PSP_CTRL_RIGHT) pda_sel = 1;
}
if (pressed & PSP_CTRL_TRIANGLE) {
if (player_cls == 7 && uber >= 100) uber_active = 1;
else if (player_cls == 8) sniper_zoom = !sniper_zoom;
else if (player_cls == 9) cloak = !cloak;
else if (reload_timer == 0 && clip < get_class_clip_max(player_cls) && (reserve > 0 || get_class_reserve_max(player_cls) == 0)) {
reload_timer = 45;
}
}
float ax = ((float)pad.Lx - 128.0f) / 128.0f;
float ay = ((float)pad.Ly - 128.0f) / 128.0f;
if (fabsf(ax) < 0.22f) ax = 0.0f;
if (fabsf(ay) < 0.22f) ay = 0.0f;
float spd = (player_cls == 1) ? 0.145f : ((player_cls == 5) ? 0.088f : ((player_cls == 7) ? 0.125f : 0.115f));
if (sniper_zoom) spd *= 0.55f;
float fx = sinf(yaw), fz = -cosf(yaw);
float rx = cosf(yaw), rz = sinf(yaw);
float mvx = (fx * (-ay) + rx * ax) * spd;
float mvz = (fz * (-ay) + rz * ax) * spd;
if (!check_collision(px + mvx, py, pz, player_team, 0)) px += mvx;
if (!check_collision(px, py, pz + mvz, player_team, 0)) pz += mvz;
if (fabsf(mvx) > 0.001f || fabsf(mvz) > 0.001f) bob += 0.24f;
float flr = get_floor_y(px, py, pz);
if ((pressed & PSP_CTRL_CROSS) && !pda_open && py <= flr + 0.05f) vy = 0.165f;
vy -= 0.011f; py += vy;
if (py <= flr) { py = flr; vy = 0.0f; }
if (py < -3.0f) { hp = 0; dead_timer = 90; p_deaths++; }
/* Шкафчики пополнения /
for (int l = 0; l < 2; l++) {
Locker lk = lockers + l;
if (lk->cd > 0) lk->cd--;
if (lk->team == player_team && dist_2d(px - lk->x, pz - lk->z) < 2.2f && lk->cd == 0) {
hp = max_hp; clip = get_class_clip_max(player_cls); reserve = get_class_reserve_max(player_cls);
metal = 200; burn_timer = 0; lk->cd = 60;
}
}
/* Аптечки и боеприпасы /
for (int p = 0; p < 6; p++) {
PickupBox hb = health_boxes + p;
if (hb->timer > 0) hb->timer--;
else if (dist_2d(px - hb->x, pz - hb->z) < 1.3f && (hp < max_hp || burn_timer > 0)) {
hp += max_hp / 2; if (hp > max_hp) hp = max_hp;
burn_timer = 0; hb->timer = 300;
}
PickupBox* ab = ammo_boxes + p;
if (ab->timer > 0) ab->timer--;
else if (dist_2d(px - ab->x, pz - ab->z) < 1.3f) {
clip = get_class_clip_max(player_cls); reserve = get_class_reserve_max(player_cls);
metal += 100; if (metal > 200) metal = 200;
ab->timer = 300;
}
}
/* Постройка/снос турели */
if (player_cls == 6 && pda_open && (pressed & PSP_CTRL_CROSS)) {
if (pda_sel == 0 && !sentry_active && metal >= 130) {
float bx = px + fx * 1.6f, bz = pz + fz * 1.6f;
if (!check_collision(bx, py, bz, player_team, 0)) {
sentry_x = bx; sentry_z = bz;
sentry_y = get_floor_y(bx, py + 0.5f, bz); if (sentry_y < -5.0f) sentry_y = py;
sentry_yaw = -yaw + 3.14159f; sentry_active = 1; sentry_hp = 150; metal -= 130; pda_open = 0;
}
} else if (pda_sel == 1 && sentry_active) {
sentry_active = 0; pda_open = 0;
}
}
/* Вращение стволов пулемёта */
if (player_cls == 5 && (pad.Buttons & PSP_CTRL_RTRIGGER)) minigun_spin += 0.45f;
else minigun_spin += 0.04f;
/* Стрельба игрока */
int auto_fire = (player_cls == 3 || player_cls == 5 || player_cls == 7);
int want_fire = auto_fire ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
if (want_fire && !pda_open && fire_cd == 0 && reload_timer == 0) {
if (clip > 0) {
int dmg, cd; float range;
get_class_weapon_stats(player_cls, &dmg, &cd, &range);
if (player_cls == 8 && sniper_zoom) dmg = 150;
fire_cd = cd; recoil = 1.0f; clip--; cloak = 0;
if (player_cls == 2 || player_cls == 4) {
float rspd = (player_cls == 2) ? 0.52f : 0.44f;
spawn_rocket(px + fx * 0.7f, py + 1.25f, pz + fz * 0.7f, fx * rspd, sinf(pitch) * rspd, fz * rspd, player_team, (player_cls == 4) ? 1 : 0);
} else {
if (player_cls == 3) {
/* Огонь огнемёта Пиро /
spawn_tracer(px + fx * 0.55f + rx * 0.14f, py + 1.18f, pz + fz * 0.55f + rz * 0.14f,
px + fx * 6.5f + ((rand() % 10) - 5) * 0.12f, py + 1.1f + sinf(pitch) * 3.0f, pz + fz * 6.5f + ((rand() % 10) - 5) * 0.12f,
0xEE2288FF, 5);
} else {
spawn_tracer(px + fx * 0.5f + rx * 0.14f, py + 1.22f, pz + fz * 0.5f + rz * 0.14f,
px + fx * range, py + 1.25f + sinf(pitch) * range, pz + fz * range,
(player_team == 1) ? 0xDDFFCC66 : 0xDD6688FF, 3);
}
int best_b = -1; float best_d = range;
for (int i = 0; i < MAX_BOTS; i++) {
Bot b = bots + i;
if (!b->active || b->dead_timer > 0 || b->team == player_team) continue;
float dx = b->x - px, dz = b->z - pz;
float dist = dist_2d(dx, dz);
if (dist < best_d && dist > 0.1f) {
float dot = (dx / dist) * fx + (dz / dist) * fz;
float cone = (player_cls == 3) ? 0.88f : 0.965f;
if (dot > cone && !line_blocked_by_wall(px, pz, b->x, b->z)) { best_d = dist; best_b = i; }
}
}
if (best_b >= 0) {
Bot* tb = bots + best_b;
tb->hp -= dmg; hit_timer = 8;
if (player_cls == 3) tb->burn_timer = 150;
if (tb->hp <= 0) {
tb->hp = 0; tb->dead_timer = 150; tb->deaths++; tb->burn_timer = 0;
p_kills++; p_score += 2;
if (tb->has_intel) {
tb->has_intel = 0;
if (tb->team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
}
}
if (clip == 0 && (reserve > 0 || get_class_reserve_max(player_cls) == 0)) reload_timer = 45;
} else if (reload_timer == 0) {
reload_timer = 45;
}
}
/* Логика разведданных игрока */
if (player_team == 1) {
if (red_intel_state == 0 && dist_2d(px - r_ix, pz - r_iz) < 1.5f) { red_intel_state = 1; player_has_intel = 1; }
if (player_has_intel && dist_2d(px - intel_blu_x, pz - intel_blu_z) < 2.2f) {
blue_caps++; p_score += 10; player_has_intel = 0; red_intel_state = 0;
r_ix = intel_red_x; r_iy = intel_red_y; r_iz = intel_red_z;
if (blue_caps >= 3) { win_team = 1; state = 8; }
}
} else {
if (blu_intel_state == 0 && dist_2d(px - b_ix, pz - b_iz) < 1.5f) { blu_intel_state = 1; player_has_intel = 1; }
if (player_has_intel && dist_2d(px - intel_red_x, pz - intel_red_z) < 2.2f) {
red_caps++; p_score += 10; player_has_intel = 0; blu_intel_state = 0;
b_ix = intel_blu_x; b_iy = intel_blu_y; b_iz = intel_blu_z;
if (red_caps >= 3) { win_team = 2; state = 8; }
}
}
}
/* Стрельба турели игрока /
if (sentry_active && sentry_cd == 0) {
int s_target = -1; float s_best = 18.0f;
for (int i = 0; i < MAX_BOTS; i++) {
Bot b = bots + i;
if (!b->active || b->dead_timer > 0 || b->team == player_team) continue;
float d = dist_2d(b->x - sentry_x, b->z - sentry_z);
if (d < s_best && !line_blocked_by_wall(sentry_x, sentry_z, b->x, b->z)) { s_best = d; s_target = i; }
}
if (s_target >= 0) {
Bot* tb = bots + s_target;
sentry_yaw = atan2f(tb->x - sentry_x, tb->z - sentry_z);
tb->hp -= 16; sentry_cd = 10;
spawn_tracer(sentry_x, sentry_y + 0.72f, sentry_z, tb->x, tb->y + 1.05f, tb->z, 0xFF44EEFF, 3);
if (tb->hp <= 0) {
tb->hp = 0; tb->dead_timer = 150; tb->deaths++; tb->burn_timer = 0; p_kills++; p_score += 2;
if (tb->has_intel) {
tb->has_intel = 0;
if (tb->team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
}
}
/* Ракеты и гранаты (игрока и ботов) /
for (int r = 0; r < MAX_ROCKETS; r++) {
Rocket rk = rockets + r;
if (!rk->active) continue;
rk->x += rk->vx; rk->y += rk->vy; rk->z += rk->vz;
if (rk->type == 1) rk->vy -= 0.014f;
int hit_wall = check_collision(rk->x, rk->y - 1.0f, rk->z, rk->team, 1) || rk->y < 0.1f || rk->y > 9.0f;
int hit_ent = 0;
if (rk->team != player_team && dead_timer == 0 && !uber_active && dist_2d(rk->x - px, rk->z - pz) < 0.85f && fabsf(rk->y - (py + 1.0f)) < 1.2f) {
hit_ent = 1;
}
if (rk->team != player_team && sentry_active && dist_2d(rk->x - sentry_x, rk->z - sentry_z) < 0.9f) {
hit_ent = 1;
}
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = bots + i;
if (!b->active || b->dead_timer > 0 || b->team == rk->team) continue;
if (dist_2d(rk->x - b->x, rk->z - b->z) < 0.85f && fabsf(rk->y - (b->y + 1.0f)) < 1.2f) { hit_ent = 1; break; }
}
if (hit_wall || hit_ent) {
rk->active = 0;
spawn_explosion(rk->x, rk->y, rk->z);
/* Урон по площади /
if (rk->team != player_team && dead_timer == 0 && !uber_active && dist_2d(rk->x - px, rk->z - pz) < 3.4f) {
hp -= 82;
if (hp <= 0) {
hp = 0; dead_timer = 150; p_deaths++; burn_timer = 0;
if (player_has_intel) {
player_has_intel = 0;
if (player_team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
}
if (rk->team != player_team && sentry_active && dist_2d(rk->x - sentry_x, rk->z - sentry_z) < 3.4f) {
sentry_hp -= 82;
if (sentry_hp <= 0) { sentry_active = 0; spawn_explosion(sentry_x, sentry_y + 0.6f, sentry_z); }
}
for (int i = 0; i < MAX_BOTS; i++) {
Bot b = bots + i;
if (!b->active || b->dead_timer > 0 || b->team == rk->team) continue;
if (dist_2d(rk->x - b->x, rk->z - b->z) < 3.4f) {
b->hp -= 82;
if (rk->team == player_team) hit_timer = 8;
if (b->hp <= 0) {
b->hp = 0; b->dead_timer = 150; b->deaths++; b->burn_timer = 0;
if (rk->team == player_team) { p_kills++; p_score += 2; }
if (b->has_intel) {
b->has_intel = 0;
if (b->team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
}
}
}
}
/* ИИ ботов (формат 5 на 5) /
if (opt_bots) {
for (int i = 0; i < MAX_BOTS; i++) {
Bot b = bots + i;
if (!b->active) continue;
if (b->cls == 5) b->spin_angle += 0.35f;
/* Горение бота от огнемёта Пиро */
if (b->burn_timer > 0 && b->dead_timer == 0) {
b->burn_timer--;
if (b->burn_timer % 25 == 0) {
b->hp -= 3;
if (b->hp <= 0) {
b->hp = 0; b->dead_timer = 150; b->deaths++; b->burn_timer = 0;
if (b->has_intel) {
b->has_intel = 0;
if (b->team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
continue;
}
}
}
if (b->dead_timer > 0) {
b->dead_timer--;
if (b->dead_timer == 0) {
b->hp = b->max_hp; b->wp = 0; b->burn_timer = 0;
get_bot_spawn(b->team, i % 5, &b->x, &b->z, &b->yaw);
b->y = get_floor_y(b->x, 2.0f, b->z); if (b->y < -5.0f) b->y = 0.0f;
}
continue;
}
if (setup_timer > 0) continue;
/* Лечение союзников ботом-Медиком /
if (b->cls == 7 && ((int)(anim_time * 30) % 10 == 0)) {
if (b->team == player_team && dead_timer == 0 && hp < max_hp && dist_2d(b->x - px, b->z - pz) < 6.5f) {
hp += 4; if (hp > max_hp) hp = max_hp;
if (burn_timer > 0) burn_timer -= 10;
spawn_tracer(b->x, b->y + 1.1f, b->z, px, py + 1.1f, pz, (b->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 4);
}
for (int a = 0; a < MAX_BOTS; a++) {
Bot ally = bots + a;
if (a != i && ally->active && ally->dead_timer == 0 && ally->team == b->team && ally->hp < ally->max_hp && dist_2d(b->x - ally->x, b->z - ally->z) < 6.5f) {
ally->hp += 4; if (ally->hp > ally->max_hp) ally->hp = ally->max_hp;
if (ally->burn_timer > 0) ally->burn_timer -= 10;
spawn_tracer(b->x, b->y + 1.1f, b->z, ally->x, ally->y + 1.1f, ally->z, (b->team == 1) ? 0xFFFFAA44 : 0xFF4444FF, 4);
}
}
}
float bspd = (b->cls == 1) ? 0.125f : ((b->cls == 5) ? 0.082f : 0.105f);
/* Поиск врагов (игрока и вражеских ботов) /
int target_type = 0; / 0=нет, 1=игрок, 2=бот, 3=турель */
int target_bot = -1;
float tx = 0.0f, tz = 0.0f, ty = 0.0f;
float best_ed = 26.0f;
if (b->team != player_team && dead_timer == 0 && !cloak) {
float dp = dist_2d(px - b->x, pz - b->z);
if (dp < best_ed && !line_blocked_by_wall(b->x, b->z, px, pz)) {
best_ed = dp; target_type = 1; tx = px; tz = pz; ty = py;
}
}
for (int e = 0; e < MAX_BOTS; e++) {
Bot* eb = bots + e;
if (!eb->active || eb->dead_timer > 0 || eb->team == b->team) continue;
float de = dist_2d(eb->x - b->x, eb->z - b->z);
if (de < best_ed && !line_blocked_by_wall(b->x, b->z, eb->x, eb->z)) {
best_ed = de; target_type = 2; target_bot = e; tx = eb->x; tz = eb->z; ty = eb->y;
}
}
/* ПЕРВАЯ ЗАДАЧА ДЛЯ СОПЕРНИКА: если видит вражескую турель — уничтожить её! */
if (b->team != player_team && sentry_active) {
float ds = dist_2d(sentry_x - b->x, sentry_z - b->z);
if (ds < 26.0f && !line_blocked_by_wall(b->x, b->z, sentry_x, sentry_z)) {
best_ed = ds; target_type = 3; tx = sentry_x; tz = sentry_z; ty = sentry_y;
}
}
/* Маршрут к разведданным / охране / сближение с врагом или турелью /
float gx = 0.0f, gz = 0.0f;
if (target_type == 3 && best_ed > 6.0f) {
gx = sentry_x; gz = sentry_z;
} else if (target_type != 0 && !b->has_intel && best_ed > 6.5f && b->role == 0) {
gx = tx; gz = tz;
} else if (b->role == 1 && !b->has_intel) {
/ Бот-Инженер с 50% шансом охраняет разведданные своей базы */
float hx = (b->team == 1) ? intel_blu_x : intel_red_x;
float hz = (b->team == 1) ? intel_blu_z : intel_red_z;
gx = hx + sinf(anim_time + i) * 2.2f;
gz = hz + cosf(anim_time + i) * 2.2f;
} else {
float gate_x = (b->team == 1) ? gate_blu_x : gate_red_x;
float gate_z = (b->team == 1) ? gate_blu_z : gate_red_z;
float enemy_ix = (b->team == 1) ? r_ix : b_ix;
float enemy_iz = (b->team == 1) ? r_iz : b_iz;
float home_ix = (b->team == 1) ? intel_blu_x : intel_red_x;
float home_iz = (b->team == 1) ? intel_blu_z : intel_red_z;
if (b->wp == 0) { gx = gate_x + ((b->team == 1) ? 2.5f : -2.5f); gz = gate_z; if (dist_2d(b->x - gx, b->z - gz) < 2.2f) b->wp = 1; }
else if (b->wp == 1) { gx = (b->team == 1) ? -8.5f : 8.5f; gz = (b->team == 1) ? -14.0f : 14.0f; if (dist_2d(b->x - gx, b->z - gz) < 2.5f) b->wp = 2; }
else if (b->wp == 2) { gx = 0.0f; gz = 0.0f; if (dist_2d(b->x - gx, b->z - gz) < 3.0f) b->wp = 3; }
else if (b->wp == 3) { gx = (b->team == 1) ? 8.5f : -8.5f; gz = (b->team == 1) ? 14.0f : -14.0f; if (dist_2d(b->x - gx, b->z - gz) < 2.5f) b->wp = 4; }
else if (b->wp == 4) { gx = enemy_ix; gz = enemy_iz; }
else if (b->wp == 5) { gx = (b->team == 1) ? 8.5f : -8.5f; gz = (b->team == 1) ? 14.0f : -14.0f; if (dist_2d(b->x - gx, b->z - gz) < 2.5f) b->wp = 6; }
else if (b->wp == 6) { gx = 0.0f; gz = 0.0f; if (dist_2d(b->x - gx, b->z - gz) < 3.0f) b->wp = 7; }
else if (b->wp == 7) { gx = (b->team == 1) ? -8.5f : 8.5f; gz = (b->team == 1) ? -14.0f : 14.0f; if (dist_2d(b->x - gx, b->z - gz) < 2.5f) b->wp = 8; }
else { gx = home_ix; gz = home_iz; }
}
move_bot_smart(b, gx, gz, bspd);
/* Захват и доставка разведданных ботами */
if (b->team == 1) {
if (red_intel_state == 0 && dist_2d(b->x - r_ix, b->z - r_iz) < 1.8f) { red_intel_state = 2 + i; b->has_intel = 1; b->wp = 5; }
if (b->has_intel) {
r_ix = b->x; r_iy = b->y + 1.5f; r_iz = b->z;
if (dist_2d(b->x - intel_blu_x, b->z - intel_blu_z) < 2.5f) {
blue_caps++; b->score += 10; b->has_intel = 0; red_intel_state = 0; b->wp = 1;
r_ix = intel_red_x; r_iy = intel_red_y; r_iz = intel_red_z;
if (blue_caps >= 3) { win_team = 1; state = 8; }
}
}
} else {
if (blu_intel_state == 0 && dist_2d(b->x - b_ix, b->z - b_iz) < 1.8f) { blu_intel_state = 2 + i; b->has_intel = 1; b->wp = 5; }
if (b->has_intel) {
b_ix = b->x; b_iy = b->y + 1.5f; b_iz = b->z;
if (dist_2d(b->x - intel_red_x, b->z - intel_red_z) < 2.5f) {
red_caps++; b->score += 10; b->has_intel = 0; blu_intel_state = 0; b->wp = 1;
b_ix = intel_blu_x; b_iy = intel_blu_y; b_iz = intel_blu_z;
if (red_caps >= 3) { win_team = 2; state = 8; }
}
}
}
/* Честная стрельба ботов с тем же уроном, скорострельностью и видимыми пулями/снарядами */
if (b->fire_cd > 0) b->fire_cd--;
if (target_type != 0 && b->fire_cd == 0) {
int bdmg, bcd; float brange;
get_class_weapon_stats(b->cls, &bdmg, &bcd, &brange);
if (best_ed <= brange) {
b->yaw = atan2f(tx - b->x, tz - b->z);
b->fire_cd = bcd;
float bfx = sinf(b->yaw), bfz = cosf(b->yaw);
if (b->cls == 2 || b->cls == 4) {
/* Бот-Солдат или Подрывник выпускает видимую ракету / гранату /
float rspd = (b->cls == 2) ? 0.52f : 0.44f;
float vy_shot = (b->cls == 4) ? 0.12f : ((ty - b->y) / (best_ed + 0.1f)) * rspd;
spawn_rocket(b->x + bfx * 0.7f, b->y + 1.25f, b->z + bfz * 0.7f, bfx * rspd, vy_shot, bfz * rspd, b->team, (b->cls == 4) ? 1 : 0);
} else {
/ Видимый трассер пули или поток пламени Пиро */
unsigned int tcol = (b->cls == 3) ? 0xEE2288FF : ((b->team == 1) ? 0xDDFFCC66 : 0xDD6688FF);
spawn_tracer(b->x + bfx * 0.5f, b->y + 1.15f, b->z + bfz * 0.5f,
tx, ty + ((target_type == 3) ? 0.7f : 1.05f), tz,
tcol, (b->cls == 3) ? 5 : 4);
if (target_type == 3) {
/* Атака на турель /
sentry_hp -= bdmg;
if (sentry_hp <= 0) {
sentry_active = 0;
spawn_explosion(sentry_x, sentry_y + 0.6f, sentry_z);
b->score += 2;
}
} else if (target_type == 1 && !uber_active) {
/ Атака на игрока /
hp -= bdmg;
if (b->cls == 3) burn_timer = 150;
if (hp <= 0) {
hp = 0; dead_timer = 150; p_deaths++; burn_timer = 0; b->kills++; b->score += 2;
if (player_has_intel) {
player_has_intel = 0;
if (player_team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
} else if (target_type == 2 && target_bot >= 0) {
/ Атака на вражеского бота /
Bot eb = bots + target_bot;
eb->hp -= bdmg;
if (b->cls == 3) eb->burn_timer = 150;
if (eb->hp <= 0) {
eb->hp = 0; eb->dead_timer = 150; eb->deaths++; eb->burn_timer = 0; b->kills++; b->score += 2;
if (eb->has_intel) {
eb->has_intel = 0;
if (eb->team == 1) red_intel_state = 0; else blu_intel_state = 0;
}
}
}
}
}
}
}
}
}
/* 3D-рендер мира */
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
float fov_now = (player_cls == 8 && sniper_zoom) ? 24.0f : (float)opt_fov;
sceGumPerspective(fov_now, 480.0f / 272.0f, 0.1f, 130.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-pitch); sceGumRotateY(yaw);
ScePspFVector3 cam = { -px, -(py + 1.55f), -pz };
sceGumTranslate(&cam);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
if (map_boxes) {
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team != 0 && setup_timer <= 0 && b->gate_team == player_team) continue;
draw_3d_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
}
for (int l = 0; l < 2; l++) draw_resupply_locker((lockers + l)->x, (lockers + l)->y, (lockers + l)->z, (lockers + l)->team);
for (int p = 0; p < 6; p++) {
PickupBox* hb = health_boxes + p;
if (hb->timer == 0) {
draw_3d_box(hb->x, hb->y + sinf(anim_time * 3.0f) * 0.06f, hb->z, 0.44f, 0.32f, 0.44f, 0xFFEEEEEE, 0xFFCCCCCC);
draw_3d_box(hb->x, hb->y + 0.17f + sinf(anim_time * 3.0f) * 0.06f, hb->z, 0.24f, 0.04f, 0.08f, 0xFF2222EE, 0xFF2222EE);
draw_3d_box(hb->x, hb->y + 0.17f + sinf(anim_time * 3.0f) * 0.06f, hb->z, 0.08f, 0.04f, 0.24f, 0xFF2222EE, 0xFF2222EE);
}
PickupBox* ab = ammo_boxes + p;
if (ab->timer == 0) {
draw_3d_box(ab->x, ab->y + sinf(anim_time * 3.0f + 1.0f) * 0.06f, ab->z, 0.46f, 0.34f, 0.36f, 0xFF3E4E3A, 0xFF283425);
draw_3d_box(ab->x, ab->y + 0.05f + sinf(anim_time * 3.0f + 1.0f) * 0.06f, ab->z, 0.48f, 0.06f, 0.38f, 0xFF33B5E5, 0xFF2288AA);
}
}
if (blu_intel_state != 1) draw_briefcase(b_ix, b_iy, b_iz, 1, anim_time * 1.5f);
if (red_intel_state != 1) draw_briefcase(r_ix, r_iy, r_iz, 2, anim_time * 1.5f);
if (sentry_active) draw_sentry(sentry_x, sentry_y, sentry_z, player_team, sentry_yaw, (sentry_cd > 6), 0);
if (player_cls == 6 && pda_open && pda_sel == 0 && !sentry_active) {
float gx = px + sinf(yaw) * 1.6f, gz = pz - cosf(yaw) * 1.6f;
float gy = get_floor_y(gx, py + 0.5f, gz); if (gy < -5.0f) gy = py;
draw_sentry(gx, gy, gz, player_team, -yaw + 3.14159f, 0, 1);
}
/* Видимые пули, трассеры и поток пламени */
draw_tracers();
if (tracers) {
for (int i = 0; i < MAX_TRACERS; i++) {
if ((tracers + i)->timer > 0) (tracers + i)->timer--;
}
}
/* Видимые ракеты и гранаты /
for (int r = 0; r < MAX_ROCKETS; r++) {
Rocket rk = rockets + r;
if (rk->active) {
if (rk->type == 0) draw_3d_box(rk->x, rk->y, rk->z, 0.16f, 0.16f, 0.34f, 0xFF2299FF, 0xFF444444);
else draw_3d_box(rk->x, rk->y, rk->z, 0.22f, 0.22f, 0.22f, (rk->team == 1) ? 0xFFFFAA33 : 0xFF3344FF, 0xFF333333);
}
}
/* Взрывы (включая взрыв турели) /
for (int e = 0; e < 12; e++) {
Explosion ex = explosions + e;
if (ex->timer > 0) {
float sz = (15 - ex->timer) * 0.26f;
draw_3d_box(ex->x, ex->y, ex->z, sz, sz, sz, 0xCC2299FF, 0xCC1144FF);
ex->timer--;
}
}
/* Отрисовка всех наёмников (ботов) и эффекта горения на них /
if (bots) {
for (int i = 0; i < MAX_BOTS; i++) {
Bot b = bots + i;
if (!b->active || b->dead_timer > 0) continue;
sceGumPushMatrix();
ScePspFVector3 bp = { b->x, b->y, b->z };
sceGumTranslate(&bp);
sceGumRotateY(b->yaw);
draw_character_model(b->cls, b->team, 0, b->walk, b->spin_angle, 1);
if (b->burn_timer > 0) {
float fl = 0.24f + sinf(anim_time * 12.0f + i) * 0.08f;
draw_3d_box(0.0f, 1.15f, 0.0f, fl, 0.55f, fl, 0xAA2288FF, 0xAA1144FF);
}
sceGumPopMatrix();
}
}
if (dead_timer == 0) draw_viewmodel(player_cls, player_team, bob, recoil, reload_timer, pda_open, cloak, sniper_zoom, minigun_spin);
/* 2D HUD */
if (dead_timer > 0) {
draw_panel(130, 108, 220, 48, 0xEE1A1817);
draw_text_centered(130, 220, 116, "YOU WERE KILLED", 0xFF3333FF, 1);
char rb[32]; sprintf(rb, "RESPAWNING IN %d...", (dead_timer + 59) / 60);
draw_text_centered(130, 220, 134, rb, COL_CREAM, 1);
} else {
draw_crosshair_hud(player_cls, sniper_zoom, hit_timer, burn_timer);
}
if (player_has_intel) {
draw_panel(165, 26, 150, 18, 0xDD222222);
draw_text_centered(165, 150, 31, "CARRYING INTELLIGENCE!", 0xFF44EEFF, 1);
}
draw_match_hud(player_team, player_cls, hp, max_hp, clip, reserve, uber, cloak, metal, blue_caps, red_caps, pda_open, pda_sel, sentry_active, sentry_hp, burn_timer);
if (state == 5 && (pad.Buttons & PSP_CTRL_DOWN)) {
draw_scoreboard(player_team, player_cls, p_kills, p_deaths, p_score, blue_caps, red_caps);
}
if (state == 5 && (pressed & PSP_CTRL_START)) { state = 6; pause_sel = 0; }
else if (state == 6) {
draw_rect(0, 0, 480, 272, 0xAA000000);
draw_panel(140, 48, 200, 176, COL_PANEL);
draw_rect(140, 48, 200, 22, COL_ORANGE);
draw_text_centered(140, 200, 55, "GAME PAUSED", COL_WHITE, 1);
const char* pitems[4] = { "RESUME GAME", "CHANGE CLASS", "SWITCH TEAM", "DISCONNECT" };
for (int i = 0; i < 4; i++) draw_tf_button(156, 82 + i * 32, 168, 26, pitems[i], (pause_sel == i), COL_PANEL2);
if (pressed & PSP_CTRL_UP) pause_sel = (pause_sel + 3) % 4;
if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 4;
if (pressed & PSP_CTRL_CIRCLE) state = 5;
if (pressed & PSP_CTRL_CROSS) {
if (pause_sel == 0) state = 5;
else if (pause_sel == 1) { state = 7; sub_sel = player_cls - 1; }
else if (pause_sel == 2) {
player_team = (player_team == 1) ? 2 : 1; team_sel = player_team;
player_has_intel = 0; hp = max_hp; burn_timer = 0;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = get_floor_y(px, 2.0f, pz); if (py < -5.0f) py = 0.0f;
sentry_active = 0; init_bots(player_team); state = 5;
} else if (pause_sel == 3) state = 0;
}
}
}
sceGuFinish(); sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
}
sceGuTerm(); sceKernelExitGame();
return 0;
}
