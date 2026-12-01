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

#define AT(ptr, idx) (*((ptr) + (idx)))

typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int gate_team; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active, team; } Rocket;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team, cd; } Locker;
typedef struct {
    int active, team, cls, hp, max_hp;
    int dead_timer, fire_cd, has_intel, wp, role, kills, deaths, score;
    float x, y, z, yaw, walk, stuck_timer, last_x, last_z;
    const char* name;
} Bot;

MapBox* map_boxes = NULL;
int map_count = 0;
PickupBox* ammo_boxes = NULL;
PickupBox* health_boxes = NULL;
Rocket* rockets = NULL;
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
    if (map_count >= 170 || !map_boxes) return;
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
void build_well_map() {
map_count = 0;
unsigned int conc = 0xFF70747A, met = 0xFF565C64, water = 0xFF7A5A2A, brick = 0xFF525866;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, train_b = 0xFFB86B28, train_r = 0xFF2835B8;
unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_x = 8.5f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
intel_red_x = -8.5f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;
add_box(0, -0.5f, 0, 26, 1, 28, conc, met, 0);
add_box(-14.5f, -1.2f, 0, 3, 1, 28, water, water, 0);
add_box(14.5f, -1.2f, 0, 3, 1, 28, water, water, 0);
add_box(-16.5f, 4.5f, 0, 1, 12, 28, brick, brick, 0);
add_box(16.5f, 4.5f, 0, 1, 12, 28, brick, brick, 0);
add_box(-4.2f, 1.4f, -4.5f, 2.8f, 2.8f, 9.5f, train_b, 0xFF884815, 0);
add_box(4.2f, 1.4f, 4.5f, 2.8f, 2.8f, 9.5f, train_r, 0xFF152288, 0);
add_box(-10.5f, 2.6f, 0, 4.0f, 0.4f, 16.0f, met, conc, 0);
add_box(10.5f, 2.6f, 0, 4.0f, 0.4f, 16.0f, met, conc, 0);
for (int s = 0; s < 6; s++) {
add_box(-10.5f, 0.2f + s * 0.4f, -8.5f - s * 0.7f, 3.6f, 0.4f, 0.8f, met, conc, 0);
add_box(10.5f, 0.2f + s * 0.4f, 8.5f + s * 0.7f, 3.6f, 0.4f, 0.8f, met, conc, 0);
}
add_box(0, -0.5f, -29, 32, 1, 30, conc, blu_w, 0);
add_box(-16.5f, 4.5f, -29, 1, 11, 30, blu_w, blu_w, 0);
add_box(16.5f, 4.5f, -29, 1, 11, 30, blu_w, blu_w, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(-9.5f, 4.5f, -14.5f, 13, 9, 1, blu_w, blu_w, 0);
add_box(9.5f, 4.5f, -14.5f, 13, 9, 1, blu_w, blu_w, 0);
add_box(0.0f, 6.8f, -14.5f, 6, 4.4f, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -22.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -33.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -28.0f, 12, 0.6f, 12, met, conc, 0);
add_box(-5.5f, 4.0f, -24.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -28.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -31.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -28.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -31.5f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.5f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(8.5f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(0, -0.5f, 29, 32, 1, 30, conc, red_w, 0);
add_box(-16.5f, 4.5f, 29, 1, 11, 30, red_w, red_w, 0);
add_box(16.5f, 4.5f, 29, 1, 11, 30, red_w, red_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(-9.5f, 4.5f, 14.5f, 13, 9, 1, red_w, red_w, 0);
add_box(9.5f, 4.5f, 14.5f, 13, 9, 1, red_w, red_w, 0);
add_box(0.0f, 6.8f, 14.5f, 6, 4.4f, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 22.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 33.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 28.0f, 12, 0.6f, 12, met, conc, 0);
add_box(5.5f, 4.0f, 24.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 28.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 31.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 28.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 31.5f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.5f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-8.5f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.1f, -28.0f, 1);
set_locker(1, 15.4f, 1.1f, 28.0f, 2);
set_pickup_pair(0, -10.5f, 3.15f, 0.0f, -10.5f, 3.15f, 1.5f);
set_pickup_pair(1, 10.5f, 3.15f, 0.0f, 10.5f, 3.15f, -1.5f);
set_pickup_pair(2, 0.0f, 0.35f, -10.5f, 1.4f, 0.35f, -10.5f);
set_pickup_pair(3, 0.0f, 0.35f, 10.5f, -1.4f, 0.35f, 10.5f);
set_pickup_pair(4, 5.0f, 0.35f, -38.0f, 5.0f, 0.35f, -36.6f);
set_pickup_pair(5, -5.0f, 0.35f, 38.0f, -5.0f, 0.35f, 36.6f);
}
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(170 * sizeof(MapBox));
if (!ammo_boxes) ammo_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!health_boxes) health_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!rockets) rockets = (Rocket*)malloc(12 * sizeof(Rocket));
if (!explosions) explosions = (Explosion*)malloc(10 * sizeof(Explosion));
if (!lockers) lockers = (Locker*)malloc(2 * sizeof(Locker));
if (!bots) bots = (Bot*)malloc(8 * sizeof(Bot));
for (int i = 0; i < 12; i++) AT(rockets, i).active = 0;
for (int i = 0; i < 10; i++) AT(explosions, i).timer = 0;
if (m == 0) build_turbine_map();
else if (m == 1) build_2fort_map();
else if (m == 2) build_doublecross_map();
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

void draw_skybox(int map_id, float cx, float cy, float cz) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGumPushMatrix();
    ScePspFVector3 sp = { cx, cy, cz };
    sceGumTranslate(&sp);
    if (map_id == 1) {
        draw_3d_box(0, -18, 0, 150, 36, 150, 0xFF3E4E6E, 0xFF344462);
        draw_3d_box(0, 18, 0, 150, 36, 150, 0xFFD89868, 0xFF7894C8);
        draw_3d_box(38, 22, -48, 12, 12, 12, 0xFF88EEFF, 0xFF66CCFF);
        draw_3d_box(-35, 3, -55, 28, 18, 10, 0xFF423A38, 0xFF322C2A);
        draw_3d_box(30, 5, -58, 34, 22, 10, 0xFF3E3836, 0xFF2E2826);
        draw_3d_box(-28, 4, 55, 30, 20, 10, 0xFF423A38, 0xFF322C2A);
        draw_3d_box(32, 3, 56, 26, 16, 10, 0xFF3E3836, 0xFF2E2826);
        draw_3d_box(-56, 6, -12, 8, 26, 14, 0xFF353232, 0xFF282525);
        draw_3d_box(56, 7, 14, 8, 28, 12, 0xFF353232, 0xFF282525);
        draw_3d_box(-20, 26, -32, 22, 3, 12, 0xCC99C8FF, 0xCC77A8EE);
        draw_3d_box(24, 28, 30, 26, 3, 14, 0xCC99C8FF, 0xCC77A8EE);
    } else if (map_id == 2) {
        draw_3d_box(0, -18, 0, 150, 36, 150, 0xFF1A1412, 0xFF14100E);
        draw_3d_box(0, 18, 0, 150, 36, 150, 0xFF38221A, 0xFF4A2E22);
        draw_3d_box(-36, 26, -46, 10, 10, 10, 0xFFCCEEFF, 0xFF99CCEE);
        draw_3d_box(-45, 4, -55, 16, 24, 10, 0xFF221E1E, 0xFF181515);
        draw_3d_box(-18, 6, -58, 14, 30, 10, 0xFF252020, 0xFF1A1616);
        draw_3d_box(22, 5, -56, 18, 26, 10, 0xFF221E1E, 0xFF181515);
        draw_3d_box(44, 7, -54, 14, 32, 10, 0xFF252020, 0xFF1A1616);
        draw_3d_box(-18, 10, -52, 2, 2, 2, 0xFF44CCFF, 0xFF44CCFF);
draw_3d_box(22, 8, -50, 2, 2, 2, 0xFF44CCFF, 0xFF44CCFF);
draw_3d_box(44, 12, -48, 2, 2, 2, 0xFF66EEFF, 0xFF66EEFF);
draw_3d_box(-24, 24, 34, 24, 3, 12, 0x88554444, 0x88332828);
draw_3d_box(28, 27, -28, 22, 3, 12, 0x88554444, 0x88332828);
} else if (map_id == 3) {
draw_3d_box(0, -18, 0, 150, 36, 150, 0xFF4E5662, 0xFF424A56);
draw_3d_box(0, 18, 0, 150, 36, 150, 0xFFE8B888, 0xFF98B0C8);
draw_3d_box(-48, 8, -32, 10, 30, 10, 0xFF3E444C, 0xFF2E343C);
draw_3d_box(48, 9, 32, 10, 32, 10, 0xFF3E444C, 0xFF2E343C);
draw_3d_box(-22, 27, -36, 26, 3, 14, 0xCCFFFFFF, 0xCCDDDDDD);
draw_3d_box(26, 25, 34, 24, 3, 12, 0xCCFFFFFF, 0xCCDDDDDD);
}
sceGumPopMatrix();
sceGuEnable(GU_DEPTH_TEST);
sceGuClearDepth(0);
sceGuClear(GU_DEPTH_BUFFER_BIT);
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
unsigned int met = 0xFF454950, dark = 0xFF22252A;
if (ghost) { c1 = 0x66FFCC44; c2 = 0x66CC9922; met = 0x55AAAAAA; dark = 0x55777777; }
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos);
draw_3d_box(0, 0.12f, 0, 0.70f, 0.10f, 0.70f, dark, dark);
draw_3d_box(0, 0.35f, 0, 0.18f, 0.45f, 0.18f, met, dark);
sceGumRotateY(yaw);
draw_3d_box(0, 0.68f, 0, 0.46f, 0.38f, 0.56f, c1, c2);
draw_3d_box(0, 0.72f, 0.36f, 0.16f, 0.16f, 0.45f, dark, dark);
draw_3d_box(0.18f, 0.85f, 0.25f, 0.10f, 0.10f, 0.10f, 0xFF2222FF, 0xFF1111AA);
if (fire_flash > 0 && !ghost) draw_3d_box(0, 0.72f, 0.65f, 0.24f, 0.24f, 0.24f, 0xFF44EEFF, 0xFF1188FF);
sceGumPopMatrix();
}
void draw_class_weapon(int cls, int team, float spin_angle) {
unsigned int wood = 0xFF345682, wood_d = 0xFF223A5A, steel = 0xFF68707A, dark = 0xFF22252A, white = 0xFFEEEEEE;
unsigned int tcol = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
unsigned int tcol_d = (team == 1) ? 0xFFA05015 : 0xFF1818A0;
if (cls == 1) {
draw_3d_box(0.0f, -0.02f, 0.20f, 0.08f, 0.13f, 0.34f, wood, wood_d);
draw_3d_box(0.0f, 0.03f, 0.02f, 0.09f, 0.11f, 0.20f, steel, dark);
draw_3d_box(0.0f, 0.01f, -0.06f, 0.13f, 0.12f, 0.14f, 0xFF484E56, dark);
draw_3d_box(0.0f, -0.06f, 0.04f, 0.05f, 0.08f, 0.14f, dark, dark);
draw_3d_box(-0.026f, 0.05f, -0.34f, 0.042f, 0.045f, 0.56f, steel, dark);
draw_3d_box(0.026f, 0.05f, -0.34f, 0.042f, 0.045f, 0.56f, steel, dark);
draw_3d_box(0.0f, -0.01f, -0.26f, 0.075f, 0.055f, 0.28f, wood, wood_d);
draw_3d_box(0.0f, 0.085f, -0.58f, 0.02f, 0.03f, 0.03f, white, 0xFFAAAAAA);
} else if (cls == 2) {
draw_3d_box(0.0f, 0.08f, -0.10f, 0.17f, 0.17f, 1.08f, 0xFF3E5240, 0xFF28382A);
draw_3d_box(0.0f, 0.08f, -0.68f, 0.22f, 0.22f, 0.16f, dark, dark);
draw_3d_box(0.0f, 0.08f, 0.48f, 0.20f, 0.20f, 0.14f, dark, dark);
draw_3d_box(0.0f, -0.05f, 0.02f, 0.06f, 0.12f, 0.10f, wood, wood_d);
draw_3d_box(0.09f, 0.16f, -0.25f, 0.04f, 0.08f, 0.12f, steel, dark);
} else if (cls == 3) {
draw_3d_box(0.0f, 0.02f, -0.12f, 0.13f, 0.14f, 0.86f, steel, dark);
draw_3d_box(0.0f, -0.10f, -0.04f, 0.15f, 0.16f, 0.34f, tcol, tcol_d);
draw_3d_box(0.0f, 0.02f, -0.60f, 0.11f, 0.11f, 0.16f, dark, dark);
draw_3d_box(0.02f, 0.00f, -0.72f, 0.04f, 0.04f, 0.12f, 0xFFFF9922, 0xFF2288FF);
} else if (cls == 4) {
draw_3d_box(0.0f, -0.02f, 0.22f, 0.08f, 0.12f, 0.26f, wood, wood_d);
draw_3d_box(0.0f, 0.02f, -0.02f, 0.22f, 0.22f, 0.24f, 0xFF484E56, dark);
draw_3d_box(0.0f, 0.04f, -0.34f, 0.12f, 0.12f, 0.44f, dark, steel);
draw_3d_box(0.0f, -0.05f, -0.28f, 0.06f, 0.09f, 0.12f, wood, wood_d);
} else if (cls == 5) {
draw_3d_box(0.0f, -0.02f, -0.06f, 0.26f, 0.25f, 0.56f, dark, steel);
draw_3d_box(0.0f, -0.14f, 0.04f, 0.22f, 0.16f, 0.26f, 0xFF383C42, dark);
draw_3d_box(0.0f, 0.13f, -0.16f, 0.20f, 0.04f, 0.32f, steel, dark);
sceGumPushMatrix();
ScePspFVector3 bp = { 0.0f, -0.02f, -0.58f };
sceGumTranslate(&bp);
sceGumRotateZ(spin_angle);
draw_3d_box(-0.05f, 0.05f, 0.0f, 0.04f, 0.04f, 0.52f, steel, dark);
draw_3d_box(0.05f, 0.05f, 0.0f, 0.04f, 0.04f, 0.52f, steel, dark);
draw_3d_box(-0.05f, -0.05f, 0.0f, 0.04f, 0.04f, 0.52f, steel, dark);
draw_3d_box(0.05f, -0.05f, 0.0f, 0.04f, 0.04f, 0.52f, steel, dark);
draw_3d_box(0.0f, 0.0f, -0.18f, 0.15f, 0.15f, 0.06f, dark, dark);
sceGumPopMatrix();
} else if (cls == 6) {
draw_3d_box(0.0f, -0.02f, 0.20f, 0.08f, 0.12f, 0.32f, wood, wood_d);
draw_3d_box(0.0f, 0.02f, -0.06f, 0.09f, 0.11f, 0.28f, steel, dark);
draw_3d_box(0.0f, 0.05f, -0.38f, 0.05f, 0.05f, 0.54f, dark, steel);
draw_3d_box(0.0f, -0.01f, -0.32f, 0.08f, 0.06f, 0.22f, wood, wood_d);
} else if (cls == 7) {
draw_3d_box(0.0f, 0.02f, -0.06f, 0.16f, 0.17f, 0.54f, white, 0xFFCCCCCC);
draw_3d_box(0.0f, 0.02f, -0.44f, 0.11f, 0.11f, 0.24f, tcol, tcol_d);
draw_3d_box(0.0f, 0.02f, -0.60f, 0.14f, 0.14f, 0.10f, steel, dark);
draw_3d_box(0.0f, 0.13f, -0.08f, 0.04f, 0.06f, 0.24f, steel, dark);
} else if (cls == 8) {
draw_3d_box(0.0f, -0.02f, 0.22f, 0.08f, 0.13f, 0.36f, wood, wood_d);
draw_3d_box(0.0f, 0.01f, -0.12f, 0.09f, 0.11f, 0.44f, wood, wood_d);
draw_3d_box(0.0f, 0.04f, -0.52f, 0.04f, 0.04f, 0.66f, dark, steel);
draw_3d_box(0.0f, 0.12f, -0.14f, 0.06f, 0.06f, 0.36f, dark, dark);
draw_3d_box(0.0f, 0.12f, -0.34f, 0.08f, 0.08f, 0.06f, 0xFF88CCFF, dark);
} else {
draw_3d_box(0.0f, -0.01f, -0.08f, 0.04f, 0.06f, 0.22f, dark, steel);
draw_3d_box(0.0f, 0.01f, -0.20f, 0.06f, 0.07f, 0.04f, steel, dark);
draw_3d_box(0.0f, 0.01f, -0.34f, 0.018f, 0.038f, 0.26f, white, 0xFFBBBBBB);
}
}
void draw_character_model(int cls, int team, int uber, float walk_phase, float spin_angle, int third_person) {
unsigned int suit = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
unsigned int suit_d = (team == 1) ? 0xFFA05015 : 0xFF1818A0;
unsigned int pants = (team == 1) ? 0xFF604838 : 0xFF383858;
unsigned int skin = 0xFF8AA8D8;
unsigned int vest = 0xFF484440, met = 0xFF45484E, dark = 0xFF22252A, white = 0xFFEEEEEE;
if (uber > 0) {
suit = (team == 1) ? 0xFFFFCC66 : 0xFF6666FF;
suit_d = (team == 1) ? 0xFFFF9922 : 0xFF2222FF;
skin = (team == 1) ? 0xFFFFDD88 : 0xFF8888FF;
pants = suit_d; vest = suit;
}
float sw = sinf(walk_phase) * 0.38f;
float bw = (cls == 5) ? 0.72f : ((cls == 1 || cls == 8 || cls == 9) ? 0.45f : 0.56f);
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
draw_3d_box(-0.16f, 1.12f, 0.18f, 0.12f, 0.18f, 0.06f, vest, dark);
draw_3d_box(0.16f, 1.12f, 0.18f, 0.12f, 0.18f, 0.06f, vest, dark);
} else if (cls == 3) {
draw_3d_box(0, 1.08f, -0.24f, 0.24f, 0.54f, 0.18f, 0xFF42464C, dark);
draw_3d_box(0, 0.82f, 0, bw + 0.02f, 0.08f, 0.36f, dark, dark);
} else if (cls == 4) {
draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.52f, 0.36f, vest, vest);
draw_3d_box(-0.14f, 1.16f, 0.19f, 0.08f, 0.12f, 0.05f, 0xFF33B5E5, dark);
draw_3d_box(0.14f, 1.16f, 0.19f, 0.08f, 0.12f, 0.05f, 0xFF33B5E5, dark);
} else if (cls == 5) {
draw_3d_box(0, 1.06f, 0.02f, bw + 0.04f, 0.58f, 0.42f, vest, vest);
draw_3d_box(0.0f, 1.10f, 0.22f, 0.56f, 0.10f, 0.05f, 0xFF33B5E5, 0xFF886622);
} else if (cls == 6) {
draw_3d_box(0, 1.00f, 0.02f, bw + 0.02f, 0.56f, 0.36f, 0xFF355880, 0xFF254060);
draw_3d_box(0, 0.78f, 0, bw + 0.04f, 0.09f, 0.38f, 0xFF3A4E68, dark);
} else if (cls == 7) {
draw_3d_box(0, 0.96f, 0, bw + 0.03f, 0.78f, 0.36f, white, 0xFFCCCCCC);
draw_3d_box(0, 1.22f, 0.18f, 0.08f, 0.22f, 0.03f, suit_d, suit_d);
draw_3d_box(0, 1.10f, -0.24f, 0.32f, 0.48f, 0.18f, met, dark);
} else if (cls == 8) {
draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.54f, 0.36f, 0xFF3C4C5C, 0xFF283440);
draw_3d_box(0.16f, 1.14f, 0.18f, 0.10f, 0.16f, 0.05f, 0xFF33B5E5, dark);
} else if (cls == 9) {
draw_3d_box(0, 1.18f, 0.17f, 0.14f, 0.24f, 0.04f, white, suit_d);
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
draw_3d_box(0, 1.66f, 0.01f, 0.36f, 0.18f, 0.36f, 0xFF425548, 0xFF2F3E34);
draw_3d_box(0, 1.59f, 0.19f, 0.34f, 0.04f, 0.08f, 0xFF2F3E34, dark);
} else if (cls == 3) {
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA);
draw_3d_box(0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA);
draw_3d_box(0.0f, 1.44f, 0.18f, 0.12f, 0.11f, 0.12f, dark, met);
} else if (cls == 4) {
draw_3d_box(0, 1.70f, 0, 0.32f, 0.16f, 0.32f, 0xFF2A2A2E, 0xFF18181C);
draw_3d_box(-0.07f, 1.59f, 0.15f, 0.09f, 0.07f, 0.03f, dark, dark);
} else if (cls == 5) {
draw_3d_box(0, 1.58f, 0, 0.32f, 0.34f, 0.32f, skin, skin);
} else if (cls == 6) {
draw_3d_box(0, 1.72f, 0, 0.35f, 0.14f, 0.36f, 0xFF22BBEE, 0xFF1188CC);
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.07f, 0.03f, dark, met);
draw_3d_box(0.07f, 1.58f, 0.15f, 0.09f, 0.07f, 0.03f, dark, met);
} else if (cls == 7) {
draw_3d_box(0, 1.72f, 0, 0.30f, 0.10f, 0.30f, 0xFF3A3634, dark);
draw_3d_box(-0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met);
draw_3d_box(0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met);
} else if (cls == 8) {
draw_3d_box(0, 1.71f, 0.02f, 0.44f, 0.05f, 0.44f, 0xFF445566, 0xFF334455);
draw_3d_box(0, 1.77f, 0.01f, 0.30f, 0.11f, 0.30f, 0xFF445566, 0xFF334455);
draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.06f, 0.03f, 0xFF224477, dark);
draw_3d_box(0.07f, 1.58f, 0.15f, 0.09f, 0.06f, 0.03f, 0xFF224477, dark);
} else {
draw_3d_box(0, 1.56f, 0.01f, 0.30f, 0.33f, 0.30f, suit_d, suit_d);
draw_3d_box(-0.06f, 1.59f, 0.16f, 0.08f, 0.05f, 0.02f, skin, skin);
draw_3d_box(0.06f, 1.59f, 0.16f, 0.08f, 0.05f, 0.02f, skin, skin);
draw_3d_box(0.06f, 1.48f, 0.20f, 0.02f, 0.02f, 0.12f, white, 0xFF4488FF);
}
sceGumPushMatrix(); ScePspFVector3 a1 = { -(bw * 0.5f + 0.10f), 1.32f, 0 }; sceGumTranslate(&a1); sceGumRotateX(-sw * 0.7f);
draw_3d_box(0, -0.22f, 0, 0.15f, 0.44f, 0.15f, (cls == 1) ? skin : suit, suit_d);
draw_3d_box(0, -0.45f, 0, 0.14f, 0.16f, 0.14f, (cls == 1) ? white : ((cls==3||cls==9)?dark:skin), skin); sceGumPopMatrix();
sceGumPushMatrix(); ScePspFVector3 a2 = { (bw * 0.5f + 0.10f), 1.32f, 0.08f }; sceGumTranslate(&a2); sceGumRotateX(-0.9f);
draw_3d_box(0, -0.20f, 0, 0.15f, 0.42f, 0.15f, (cls == 1) ? skin : suit, suit_d);
draw_3d_box(0, -0.42f, 0, 0.14f, 0.16f, 0.14f, (cls == 1) ? white : ((cls==3||cls==6||cls==9)?dark:skin), skin); sceGumPopMatrix();
}
sceGumPushMatrix();
if (third_person) { ScePspFVector3 wp = { bw * 0.5f + 0.12f, 1.08f, 0.42f }; sceGumTranslate(&wp); }
draw_class_weapon(cls, team, spin_angle);
sceGumPopMatrix();
}
void draw_viewmodel(int cls, int team, float bob, float recoil, int reload_timer, float spin_angle, int pda_open, int cloak, int sniper_zoom) {
if (cls == 8 && sniper_zoom) return;
unsigned int glove = (team == 1) ? 0xFF995522 : 0xFF222299;
if (cls == 3 || cls == 6 || cls == 9) glove = 0xFF25282E;
if (cloak) glove = (glove & 0x00FFFFFF) | 0x55000000;
float rel_prog = (reload_timer > 0) ? sinf(((float)reload_timer / 45.0f) * 3.14159f) : 0.0f;
sceGumMatrixMode(GU_PROJECTION); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumPerspective(60.0f, 480.0f / 272.0f, 0.05f, 10.0f);
sceGumMatrixMode(GU_VIEW); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumPushMatrix(); sceGumLoadIdentity();
ScePspFVector3 pos = { 0.26f, -0.24f + sinf(bob) * 0.012f - rel_prog * 0.08f, -0.48f + recoil * 0.08f };
sceGumTranslate(&pos);
sceGumRotateX(recoil * 0.28f - rel_prog * 0.45f);
sceGumRotateZ(rel_prog * 0.35f);
if (cls == 1) {
unsigned int skin = 0xFF8AA8D8, wrap = 0xFFEEEEEE, wrap_s = 0xFFCCCCCC, sleeve = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
draw_3d_box(0.08f, -0.12f, 0.24f, 0.11f, 0.11f, 0.16f, sleeve, sleeve);
draw_3d_box(0.06f, -0.10f, 0.10f, 0.09f, 0.09f, 0.16f, skin, skin);
draw_3d_box(0.04f, -0.07f, 0.02f, 0.10f, 0.10f, 0.12f, wrap, wrap_s);
draw_3d_box(-0.14f, -0.12f, -0.02f, 0.10f, 0.10f, 0.22f, skin, skin);
draw_3d_box(-0.06f, -0.05f, -0.22f, 0.10f, 0.09f, 0.14f, wrap, wrap_s);
draw_class_weapon(1, team, 0.0f);
} else if (cls == 6 && pda_open) {
draw_3d_box(-0.08f, -0.02f, -0.10f, 0.34f, 0.24f, 0.03f, 0xFFFF9933, 0xFFCC5511);
draw_3d_box(-0.08f, -0.02f, -0.08f, 0.28f, 0.18f, 0.01f, 0xFFFFFFFF, 0xFFCCCCCC);
draw_3d_box(0.08f, -0.12f, 0.04f, 0.12f, 0.12f, 0.18f, glove, glove);
} else {
draw_3d_box(0.0f, -0.08f, 0.12f, 0.12f, 0.12f, 0.26f, glove, glove);
draw_class_weapon(cls, team, spin_angle);
}
sceGumPopMatrix();
sceGumMatrixMode(GU_VIEW); sceGumPopMatrix();
sceGumMatrixMode(GU_PROJECTION); sceGumPopMatrix();
sceGumMatrixMode(GU_MODEL);
}
int check_aabb_collision(float x, float z, float r) {
    if (x - r < -map_half_w || x + r > map_half_w || z - r < -map_half_d || z + r > map_half_d) return 1;
    for (int i = 0; i < num_blocks; i++) {
        MapBlock* b = AT(blocks, i);
        if (!b->solid) continue;
        float bx0 = b->cx - b->sx * 0.5f, bx1 = b->cx + b->sx * 0.5f;
        float bz0 = b->cz - b->sz * 0.5f, bz1 = b->cz + b->sz * 0.5f;
        if (x + r > bx0 && x - r < bx1 && z + r > bz0 && z - r < bz1) return 1;
    }
    return 0;
}

int segment_intersects_block(float x0, float y0, float z0, float x1, float y1, float z1, MapBlock* b) {
    float minx = b->cx - b->sx * 0.5f, maxx = b->cx + b->sx * 0.5f;
    float miny = b->cy - b->sy * 0.5f, maxy = b->cy + b->sy * 0.5f;
    float minz = b->cz - b->sz * 0.5f, maxz = b->cz + b->sz * 0.5f;
    float tmin = 0.0f, tmax = 1.0f;
    float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
    if (fabsf(dx) < 1e-6f) { if (x0 < minx || x0 > maxx) return 0; }
    else {
        float t1 = (minx - x0) / dx, t2 = (maxx - x0) / dx;
        if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return 0;
    }
    if (fabsf(dy) < 1e-6f) { if (y0 < miny || y0 > maxy) return 0; }
    else {
        float t1 = (miny - y0) / dy, t2 = (maxy - y0) / dy;
        if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return 0;
    }
    if (fabsf(dz) < 1e-6f) { if (z0 < minz || z0 > maxz) return 0; }
    else {
        float t1 = (minz - z0) / dz, t2 = (maxz - z0) / dz;
        if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return 0;
    }
    return 1;
}

int has_line_of_sight(float x0, float y0, float z0, float x1, float y1, float z1) {
    for (int i = 0; i < num_blocks; i++) {
        MapBlock* b = AT(blocks, i);
        if (!b->solid) continue;
        if (b->cy - b->sy * 0.5f > 2.4f && y0 < 2.4f && y1 < 2.4f) continue;
        if (segment_intersects_block(x0, y0, z0, x1, y1, z1, b)) return 0;
    }
    return 1;
}

float ray_block_distance(float ox, float oy, float oz, float dx, float dy, float dz, float max_d) {
    float best = max_d;
    float ex = ox + dx * max_d, ey = oy + dy * max_d, ez = oz + dz * max_d;
    for (int i = 0; i < num_blocks; i++) {
        MapBlock* b = AT(blocks, i);
        if (!b->solid) continue;
        float minx = b->cx - b->sx * 0.5f, maxx = b->cx + b->sx * 0.5f;
        float miny = b->cy - b->sy * 0.5f, maxy = b->cy + b->sy * 0.5f;
        float minz = b->cz - b->sz * 0.5f, maxz = b->cz + b->sz * 0.5f;
        float tmin = 0.0f, tmax = 1.0f;
        float vx = ex - ox, vy = ey - oy, vz = ez - oz;
        if (fabsf(vx) < 1e-6f) { if (ox < minx || ox > maxx) continue; }
        else {
            float t1 = (minx - ox) / vx, t2 = (maxx - ox) / vx;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) continue;
        }
        if (fabsf(vy) < 1e-6f) { if (oy < miny || oy > maxy) continue; }
        else {
            float t1 = (miny - oy) / vy, t2 = (maxy - oy) / vy;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) continue;
        }
        if (fabsf(vz) < 1e-6f) { if (oz < minz || oz > maxz) continue; }
        else {
            float t1 = (minz - oz) / vz, t2 = (maxz - oz) / vz;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) continue;
        }
        float d = tmin * max_d;
        if (d < best) best = d;
    }
    return best;
}

float get_floor_height(float x, float z) {
    if (selected_map == 1) {
        if (x < -19.0f && x > -27.5f && z > 2.0f && z < 8.0f) {
            float t = (8.0f - z) / 6.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            return t * 2.15f;
        }
        if (x > 19.0f && x < 27.5f && z > 2.0f && z < 8.0f) {
            float t = (8.0f - z) / 6.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            return t * 2.15f;
        }
        if (x < -19.0f && z < 2.2f && z > -8.5f) return 2.15f;
        if (x > 19.0f && z < 2.2f && z > -8.5f) return 2.15f;
    }
    return 0.0f;
}

void spawn_tracer(float x0, float y0, float z0, float x1, float y1, float z1, unsigned int col) {
    for (int i = 0; i < MAX_TRACERS; i++) {
        Tracer* t = AT(tracers, i);
        if (t->life <= 0) {
            t->x0 = x0; t->y0 = y0; t->z0 = z0; t->x1 = x1; t->y1 = y1; t->z1 = z1; t->color = col; t->life = 5;
            return;
        }
    }
}

void spawn_projectile(float x, float y, float z, float vx, float vy, float vz, int team, int type, int owner) {
    for (int i = 0; i < MAX_PROJ; i++) {
        Projectile* p = AT(projs, i);
        if (!p->active) {
            p->active = 1; p->x = x; p->y = y; p->z = z; p->vx = vx; p->vy = vy; p->vz = vz;
            p->team = team; p->type = type; p->life = (type == 3) ? 14 : 180; p->owner_idx = owner;
            return;
        }
    }
}

void draw_tracers_and_projs(void) {
    for (int i = 0; i < MAX_TRACERS; i++) {
        Tracer* t = AT(tracers, i);
        if (t->life > 0) {
            Vertex3D* v = (Vertex3D*)sceGuGetMemory(2 * sizeof(Vertex3D));
            set_v3d(v, 0, t->color, t->x0, t->y0, t->z0);
            set_v3d(v, 1, t->color, t->x1, t->y1, t->z1);
            sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, v);
        }
    }
    for (int i = 0; i < MAX_PROJ; i++) {
        Projectile* p = AT(projs, i);
        if (p->active) {
            if (p->type == 1) draw_3d_box(p->x, p->y, p->z, 0.22f, 0.22f, 0.34f, 0xFF3399FF, 0xFF2255CC);
            else if (p->type == 2) draw_3d_box(p->x, p->y, p->z, 0.24f, 0.24f, 0.24f, (p->team==1)?0xFFFF9933:0xFF3355FF, 0xFF222222);
            else draw_3d_box(p->x, p->y, p->z, 0.35f, 0.35f, 0.35f, 0xCC44AAFF, 0xCC2266FF);
        }
    }
}

void spawn_player_at_base(void) {
    const ClassDef* cd = get_class_def(selected_class);
    player_max_hp = cd->max_hp;
    player_hp = player_max_hp;
    player_max_ammo = cd->max_ammo;
    player_ammo = player_max_ammo;
    player_dead = 0;
    reload_timer = 0;
    cloak_active = 0;
    sniper_zoom = 0;
    has_enemy_intel = 0;
    minigun_spin = 0.0f;
    minigun_angle = 0.0f;
    cam_shake = 0.0f;
    if (selected_team == 1) { player_x = -spawn_x + 1.5f; player_z = 0.0f; player_yaw = -1.57f; }
    else { player_x = spawn_x - 1.5f; player_z = 0.0f; player_yaw = 1.57f; }
    player_y = get_floor_height(player_x, player_z);
    player_vy = 0.0f;
    player_pitch = 0.0f;
}

void init_bots_and_match(void) {
    red_caps = 0; blu_caps = 0;
    red_intel_state = 0; blu_intel_state = 0;
    red_intel_x = red_intel_home_x; red_intel_z = red_intel_home_z;
    blu_intel_x = blu_intel_home_x; blu_intel_z = blu_intel_home_z;
    match_timer = 15 * 60 * 60;
    player_kills = 0; player_deaths = 0; player_captures = 0;
    uber_charge = 0.0f; uber_active = 0;
    engi_metal = 200; pda_open = 0; sentry_active = 0;
    for (int i = 0; i < MAX_PROJ; i++) AT(projs, i)->active = 0;
    for (int i = 0; i < MAX_TRACERS; i++) AT(tracers, i)->life = 0;
    int red_classes[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    int blu_classes[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    for (int i = 0; i < MAX_BOTS; i++) {
        Bot* b = AT(bots, i);
        b->team = (i < 8) ? 1 : 2;
        int slot = (i % 8);
        b->cls = (b->team == 1) ? red_classes[slot] : blu_classes[slot];
        if (i == 7) b->cls = 9;
        if (i == 15) b->cls = 8;
        const ClassDef* cd = get_class_def(b->cls);
        b->max_hp = cd->max_hp; b->hp = b->max_hp;
        b->x = (b->team == 1) ? (-spawn_x + 2.0f + (slot % 3) * 1.2f) : (spawn_x - 2.0f - (slot % 3) * 1.2f);
        b->z = ((slot % 4) - 1.5f) * 2.2f;
        b->y = get_floor_height(b->x, b->z);
        b->yaw = (b->team == 1) ? -1.57f : 1.57f;
        b->shoot_cd = 20 + i * 5; b->respawn_timer = 0; b->hurt_flash = 0;
        b->walk_phase = (float)i * 0.7f; b->has_intel = 0; b->strafe_dir = (i % 2 == 0) ? 1.0f : -1.0f;
        b->stuck_timer = 0; b->spin_angle = 0.0f;
        b->is_sniper_camp = (b->cls == 8 && selected_map == 1) ? 1 : 0;
    }
    spawn_player_at_base();
}

void trigger_explosion(float ex, float ey, float ez, float radius, int max_dmg, int src_team, int is_player) {
    spawn_projectile(ex, ey, ez, 0, 0, 0, src_team, 3, is_player ? -1 : 0);
    if (selected_team != src_team && !player_dead && !uber_active) {
        float d = dist_2d(player_x - ex, player_z - ez);
        if (d < radius && has_line_of_sight(ex, ey + 0.5f, ez, player_x, player_y + 1.0f, player_z)) {
            int dmg = (int)(max_dmg * (1.0f - d / radius));
            if (dmg > 0) {
                player_hp -= dmg;
                if (player_hp <= 0) {
                    player_hp = 0; player_dead = 1; respawn_timer = 150; player_deaths++;
                    spec_idx = 0;
                    if (has_enemy_intel) {
                        has_enemy_intel = 0;
                        if (selected_team == 1) { blu_intel_state = 2; blu_intel_x = player_x; blu_intel_z = player_z; }
                        else { red_intel_state = 2; red_intel_x = player_x; red_intel_z = player_z; }
                    }
                }
            }
        }
    }
    for (int i = 0; i < MAX_BOTS; i++) {
        Bot* b = AT(bots, i);
        if (b->respawn_timer > 0 || b->team == src_team) continue;
        float d = dist_2d(b->x - ex, b->z - ez);
if (d < radius && has_line_of_sight(ex, ey + 0.5f, ez, b->x, b->y + 1.0f, b->z)) {
int dmg = (int)(max_dmg * (1.0f - d / radius));
if (dmg > 0) {
b->hp -= dmg; b->hurt_flash = 8;
if (b->hp <= 0) {
b->hp = 0; b->respawn_timer = 180;
if (is_player) { player_kills++; hitmarker_timer = 10; }
if (b->has_intel) {
b->has_intel = 0;
if (b->team == 1) { blu_intel_state = 2; blu_intel_x = b->x; blu_intel_z = b->z; }
else { red_intel_state = 2; red_intel_x = b->x; red_intel_z = b->z; }
}
}
}
}
}
}
void fire_player_weapon(void) {
const ClassDef* cd = get_class_def(selected_class);
if (player_dead || reload_timer > 0) return;
if (selected_class == 5 && minigun_spin < 0.85f) return;
if (selected_class != 9 && selected_class != 7 && player_ammo <= 0) { reload_timer = 45; return; }
if (cloak_active) cloak_active = 0;
float fx = -sinf(player_yaw) * cosf(player_pitch);
float fy = sinf(player_pitch);
float fz = -cosf(player_yaw) * cosf(player_pitch);
float eye_y = player_y + 1.48f;
float mx = player_x + fx * 0.6f, my = eye_y - 0.1f + fy * 0.6f, mz = player_z + fz * 0.6f;
if (selected_class != 9 && selected_class != 7) player_ammo--;
shoot_cd = cd->fire_rate;
recoil_anim = 1.0f;
if (selected_class == 5) cam_shake = 0.018f;
else if (selected_class == 2 || selected_class == 4) cam_shake = 0.025f;
else cam_shake = 0.012f;
if (selected_class == 2) {
spawn_projectile(mx, my, mz, fx * 0.58f, fy * 0.58f, fz * 0.58f, selected_team, 1, -1);
return;
}
if (selected_class == 4) {
spawn_projectile(mx, my, mz, fx * 0.48f, fy * 0.48f + 0.14f, fz * 0.48f, selected_team, 2, -1);
return;
}
if (selected_class == 7) {
int best = -1; float bd = 7.5f;
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = AT(bots, i);
if (b->respawn_timer > 0 || b->team != selected_team) continue;
float dx = b->x - player_x, dz = b->z - player_z;
float d = dist_2d(dx, dz);
if (d < bd && has_line_of_sight(player_x, eye_y, player_z, b->x, b->y + 1.0f, b->z)) {
float dot = (dx * fx + dz * fz) / (d + 0.001f);
if (dot > 0.72f) { bd = d; best = i; }
}
}
if (best >= 0) {
Bot* b = AT(bots, best);
if (b->hp < b->max_hp) b->hp += 3;
if (b->hp > b->max_hp) b->hp = b->max_hp;
uber_charge += 0.65f;
if (uber_charge >= 100.0f) uber_charge = 100.0f;
spawn_tracer(mx, my, mz, b->x, b->y + 1.1f, b->z, (selected_team == 1) ? 0xFF44AAFF : 0xFFFF7744);
} else {
float wd = ray_block_distance(player_x, eye_y, player_z, fx, fy, fz, 6.5f);
spawn_tracer(mx, my, mz, player_x + fx * wd, eye_y + fy * wd, player_z + fz * wd, (selected_team == 1) ? 0xFF44AAFF : 0xFFFF7744);
}
return;
}
int pellets = (selected_class == 1 || selected_class == 6) ? 6 : 1;
float max_range = (selected_class == 9) ? 2.8f : ((selected_class == 3) ? 6.5f : ((selected_class == 8) ? 70.0f : 42.0f));
float spread = (selected_class == 1 || selected_class == 6) ? 0.065f : ((selected_class == 5) ? 0.045f : ((selected_class == 3) ? 0.09f : 0.008f));
if (selected_class == 8 && sniper_zoom) spread = 0.0f;
for (int p = 0; p < pellets; p++) {
float rx = fx + (((rand() % 200) - 100) * 0.01f) * spread;
float ry = fy + (((rand() % 200) - 100) * 0.01f) * spread;
float rz = fz + (((rand() % 200) - 100) * 0.01f) * spread;
float len = sqrtf(rx * rx + ry * ry + rz * rz) + 0.0001f;
rx /= len; ry /= len; rz /= len;
float wall_d = ray_block_distance(player_x, eye_y, player_z, rx, ry, rz, max_range);
int hit_bot = -1;
float best_d = wall_d;
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = AT(bots, i);
if (b->respawn_timer > 0 || b->team == selected_team) continue;
float bx = b->x - player_x, by = (b->y + 1.0f) - eye_y, bz = b->z - player_z;
float proj = bx * rx + by * ry + bz * rz;
if (proj > 0.2f && proj < best_d) {
float cx = player_x + rx * proj - b->x;
float cy = eye_y + ry * proj - (b->y + 1.0f);
float cz = player_z + rz * proj - b->z;
if (cx * cx + cz * cz < 0.34f && fabsf(cy) < 0.90f) {
best_d = proj; hit_bot = i;
}
}
}
unsigned int tcol = (selected_class == 3) ? 0xFF2299FF : ((selected_team == 1) ? 0xFF77DDFF : 0xFFFF9944);
if (selected_class != 9) spawn_tracer(mx, my, mz, player_x + rx * best_d, eye_y + ry * best_d, player_z + rz * best_d, tcol);
if (hit_bot >= 0) {
Bot* b = AT(bots, hit_bot);
int dmg = cd->damage;
if (selected_class == 8 && sniper_zoom) dmg = 150;
if (selected_class == 9) {
float bfx = -sinf(b->yaw), bfz = -cosf(b->yaw);
if (bfx * rx + bfz * rz > 0.35f) dmg = 500;
}
b->hp -= dmg; b->hurt_flash = 8; hitmarker_timer = 8;
if (b->hp <= 0) {
b->hp = 0; b->respawn_timer = 180; player_kills++;
if (b->has_intel) {
b->has_intel = 0;
if (b->team == 1) { blu_intel_state = 2; blu_intel_x = b->x; blu_intel_z = b->z; }
else { red_intel_state = 2; red_intel_x = b->x; red_intel_z = b->z; }
}
}
}
}
}
void update_game_simulation(void) {
if (match_timer > 0) match_timer--;
if (hitmarker_timer > 0) hitmarker_timer--;
if (recoil_anim > 0.0f) { recoil_anim -= 0.14f; if (recoil_anim < 0.0f) recoil_anim = 0.0f; }
if (cam_shake > 0.0f) { cam_shake -= 0.003f; if (cam_shake < 0.0f) cam_shake = 0.0f; }
if (shoot_cd > 0) shoot_cd--;
if (reload_timer > 0) {
reload_timer--;
if (reload_timer == 0) player_ammo = player_max_ammo;
}
if (uber_active) {
uber_charge -= 0.22f;
if (uber_charge <= 0.0f) { uber_charge = 0.0f; uber_active = 0; }
}
for (int i = 0; i < MAX_TRACERS; i++) if (AT(tracers, i)->life > 0) AT(tracers, i)->life--;
for (int i = 0; i < MAX_PROJ; i++) {
Projectile* p = AT(projs, i);
if (!p->active) continue;
p->life--;
if (p->type == 3) { if (p->life <= 0) p->active = 0; continue; }
if (p->type == 2) p->vy -= 0.012f;
p->x += p->vx; p->y += p->vy; p->z += p->vz;
int hit = (p->life <= 0 || p->y <= 0.05f || check_aabb_collision(p->x, p->z, 0.15f));
if (!hit && selected_team != p->team && !player_dead) {
if (dist_2d(player_x - p->x, player_z - p->z) < 0.65f && fabsf((player_y + 1.0f) - p->y) < 1.0f) hit = 1;
}
if (!hit) {
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bot = AT(bots, b);
if (bot->respawn_timer > 0 || bot->team == p->team) continue;
if (dist_2d(bot->x - p->x, bot->z - p->z) < 0.65f && fabsf((bot->y + 1.0f) - p->y) < 1.0f) { hit = 1; break; }
}
}
if (hit) {
p->active = 0;
trigger_explosion(p->x, p->y, p->z, 3.8f, (p->type == 1) ? 95 : 100, p->team, (p->owner_idx == -1));
}
}
if (sentry_active) {
if (sentry_cd > 0) sentry_cd--;
int target = -1; float bd = 18.0f;
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = AT(bots, i);
if (b->respawn_timer > 0 || b->team == sentry_team) continue;
float d = dist_2d(b->x - sentry_x, b->z - sentry_z);
if (d < bd && has_line_of_sight(sentry_x, sentry_y + 0.8f, sentry_z, b->x, b->y + 1.0f, b->z)) {
bd = d; target = i;
}
}
if (target >= 0) {
Bot* b = AT(bots, target);
sentry_yaw = atan2f(b->x - sentry_x, b->z - sentry_z);
if (sentry_cd <= 0) {
sentry_cd = 10;
spawn_tracer(sentry_x, sentry_y + 0.72f, sentry_z, b->x, b->y + 1.0f, b->z, 0xFF44EEFF);
b->hp -= 16; b->hurt_flash = 6; hitmarker_timer = 5;
if (b->hp <= 0) {
b->hp = 0; b->respawn_timer = 180; player_kills++;
if (b->has_intel) {
b->has_intel = 0;
if (b->team == 1) { blu_intel_state = 2; blu_intel_x = b->x; blu_intel_z = b->z; }
else { red_intel_state = 2; red_intel_x = b->x; red_intel_z = b->z; }
}
}
}
} else {
sentry_yaw += 0.025f;
}
}
if (!player_dead) {
float lx = (selected_team == 1) ? (-spawn_x + 0.5f) : (spawn_x - 0.5f);
if (dist_2d(player_x - lx, player_z - (-2.5f)) < 1.8f) {
if (player_hp < player_max_hp) player_hp = player_max_hp;
if (player_ammo < player_max_ammo) player_ammo = player_max_ammo;
if (engi_metal < 200) engi_metal = 200;
}
if (selected_team == 1) {
if (!has_enemy_intel && blu_intel_state != 1 && dist_2d(player_x - blu_intel_x, player_z - blu_intel_z) < 1.5f) {
has_enemy_intel = 1; blu_intel_state = 1; cloak_active = 0;
}
if (has_enemy_intel && dist_2d(player_x - red_intel_home_x, player_z - red_intel_home_z) < 1.8f) {
has_enemy_intel = 0; blu_intel_state = 0; blu_intel_x = blu_intel_home_x; blu_intel_z = blu_intel_home_z;
red_caps++; player_captures++;
}
if (red_intel_state == 2 && dist_2d(player_x - red_intel_x, player_z - red_intel_z) < 1.5f) {
red_intel_state = 0; red_intel_x = red_intel_home_x; red_intel_z = red_intel_home_z;
}
} else {
if (!has_enemy_intel && red_intel_state != 1 && dist_2d(player_x - red_intel_x, player_z - red_intel_z) < 1.5f) {
has_enemy_intel = 1; red_intel_state = 1; cloak_active = 0;
}
if (has_enemy_intel && dist_2d(player_x - blu_intel_home_x, player_z - blu_intel_home_z) < 1.8f) {
has_enemy_intel = 0; red_intel_state = 0; red_intel_x = red_intel_home_x; red_intel_z = red_intel_home_z;
blu_caps++; player_captures++;
}
if (blu_intel_state == 2 && dist_2d(player_x - blu_intel_x, player_z - blu_intel_z) < 1.5f) {
blu_intel_state = 0; blu_intel_x = blu_intel_home_x; blu_intel_z = blu_intel_home_z;
}
}
} else {
if (respawn_timer > 0) {
respawn_timer--;
if (respawn_timer == 0) spawn_player_at_base();
}
}
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = AT(bots, i);
if (b->hurt_flash > 0) b->hurt_flash--;
if (b->respawn_timer > 0) {
b->respawn_timer--;
if (b->respawn_timer == 0) {
b->hp = b->max_hp;
b->x = (b->team == 1) ? (-spawn_x + 2.0f) : (spawn_x - 2.0f);
b->z = ((i % 4) - 1.5f) * 2.0f;
b->y = get_floor_height(b->x, b->z);
b->has_intel = 0; b->stuck_timer = 0;
}
continue;
}
if (b->cls == 5) b->spin_angle += 0.25f;
float tx = 0.0f, tz = 0.0f;
if (b->is_sniper_camp && selected_map == 1) {
float sx = (b->team == 1) ? -22.5f : 22.5f;
float sz = -1.5f;
if (b->y < 2.0f) {
if (b->z < 8.5f && fabsf(b->x - sx) > 2.2f) { tx = sx; tz = 9.2f; }
else { tx = sx; tz = sz; }
} else {
tx = sx; tz = sz;
}
} else if (b->has_intel) {
float hx = (b->team == 1) ? red_intel_home_x : blu_intel_home_x;
float hz = (b->team == 1) ? red_intel_home_z : blu_intel_home_z;
if (fabsf(b->x - hx) < 7.0f && b->z < -4.0f && hz > -4.0f) { tx = hx; tz = -8.0f; }
else { tx = hx; tz = hz; }
} else {
float ex = (b->team == 1) ? blu_intel_x : red_intel_x;
float ez = (b->team == 1) ? blu_intel_z : red_intel_z;
int estate = (b->team == 1) ? blu_intel_state : red_intel_state;
if (estate == 1) {
tx = 0.0f; tz = ((i % 3) - 1) * 3.0f;
} else {
if (fabsf(b->x - ex) < 6.5f && b->z > -5.5f && ez < -5.5f) {
tx = (b->team == 1) ? (ex - 5.5f) : (ex + 5.5f);
tz = -7.5f;
} else {
tx = ex; tz = ez;
}
}
}
int target_bot = -1;
int target_player = 0;
float best_dist = (b->cls == 8) ? 45.0f : 20.0f;
if (!player_dead && selected_team != b->team && !(selected_class == 9 && cloak_active)) {
float d = dist_2d(player_x - b->x, player_z - b->z);
if (d < best_dist && has_line_of_sight(b->x, b->y + 1.3f, b->z, player_x, player_y + 1.3f, player_z)) {
best_dist = d; target_player = 1;
}
}
for (int j = 0; j < MAX_BOTS; j++) {
if (i == j) continue;
Bot* ob = AT(bots, j);
if (ob->respawn_timer > 0 || ob->team == b->team) continue;
float d = dist_2d(ob->x - b->x, ob->z - b->z);
if (d < best_dist && has_line_of_sight(b->x, b->y + 1.3f, b->z, ob->x, ob->y + 1.3f, ob->z)) {
best_dist = d; target_bot = j; target_player = 0;
}
}
float move_tx = tx, move_tz = tz;
int has_enemy = (target_player || target_bot >= 0);
if (has_enemy && !b->is_sniper_camp) {
float ex = target_player ? player_x : AT(bots, target_bot)->x;
float ez = target_player ? player_z : AT(bots, target_bot)->z;
if (best_dist > 6.5f) { move_tx = ex; move_tz = ez; }
else {
float ang = atan2f(ex - b->x, ez - b->z) + 1.57f * b->strafe_dir;
move_tx = b->x + sinf(ang) * 3.0f;
move_tz = b->z + cosf(ang) * 3.0f;
}
}
float dx = move_tx - b->x, dz = move_tz - b->z;
float dist_t = dist_2d(dx, dz);
const ClassDef* cd = get_class_def(b->cls);
float spd = cd->speed * 0.72f;
if (b->is_sniper_camp && b->y >= 2.0f && dist_t < 1.2f) spd = 0.0f;
if (dist_t > 0.35f && spd > 0.001f) {
float nx = dx / dist_t, nz = dz / dist_t;
float step_x = b->x + nx * spd;
float step_z = b->z + nz * spd;
int moved = 0;
if (!check_aabb_collision(step_x, step_z, 0.36f)) {
b->x = step_x; b->z = step_z; moved = 1;
} else {
if (!check_aabb_collision(step_x, b->z, 0.36f)) { b->x = step_x; moved = 1; }
if (!check_aabb_collision(b->x, step_z, 0.36f)) { b->z = step_z; moved = 1; }
if (!moved) {
float px = -nz * b->strafe_dir * spd, pz = nx * b->strafe_dir * spd;
if (!check_aabb_collision(b->x + px, b->z + pz, 0.36f)) { b->x += px; b->z += pz; moved = 1; }
else b->strafe_dir = -b->strafe_dir;
}
}
if (moved) {
b->walk_phase += 0.22f;
b->y = get_floor_height(b->x, b->z);
b->stuck_timer = 0;
} else {
b->stuck_timer++;
if (b->stuck_timer > 40) { b->strafe_dir = -b->strafe_dir; b->stuck_timer = 0; }
}
if (!has_enemy) b->yaw = atan2f(-nx, -nz);
}
if (has_enemy) {
float ex = target_player ? player_x : AT(bots, target_bot)->x;
float ey = target_player ? player_y : AT(bots, target_bot)->y;
float ez = target_player ? player_z : AT(bots, target_bot)->z;
b->yaw = atan2f(-(ex - b->x), -(ez - b->z));
if (b->shoot_cd > 0) b->shoot_cd--;
else {
b->shoot_cd = cd->fire_rate + 12 + (rand() % 12);
float mx = b->x - sinf(b->yaw) * 0.5f, my = b->y + 1.2f, mz = b->z - cosf(b->yaw) * 0.5f;
if (b->cls == 2) {
float dd = dist_2d(ex - mx, ez - mz) + 0.01f;
spawn_projectile(mx, my, mz, ((ex - mx) / dd) * 0.52f, ((ey + 1.0f - my) / dd) * 0.52f, ((ez - mz) / dd) * 0.52f, b->team, 1, i);
} else {
unsigned int tc = (b->team == 1) ? 0xFF77DDFF : 0xFFFF9944;
spawn_tracer(mx, my, mz, ex, ey + 1.0f, ez, tc);
if ((rand() % 100) < 42) {
int dmg = cd->damage / 2;
if (dmg < 6) dmg = 6;
if (target_player && !uber_active) {
player_hp -= dmg;
if (player_hp <= 0) {
player_hp = 0; player_dead = 1; respawn_timer = 150; player_deaths++;
spec_idx = 0;
if (has_enemy_intel) {
has_enemy_intel = 0;
if (selected_team == 1) { blu_intel_state = 2; blu_intel_x = player_x; blu_intel_z = player_z; }
else { red_intel_state = 2; red_intel_x = player_x; red_intel_z = player_z; }
}
}
} else if (target_bot >= 0) {
Bot* ob = AT(bots, target_bot);
ob->hp -= dmg; ob->hurt_flash = 6;
if (ob->hp <= 0) {
ob->hp = 0; ob->respawn_timer = 180;
if (ob->has_intel) {
ob->has_intel = 0;
if (ob->team == 1) { blu_intel_state = 2; blu_intel_x = ob->x; blu_intel_z = ob->z; }
else { red_intel_state = 2; red_intel_x = ob->x; red_intel_z = ob->z; }
}
}
}
}
}
}
}
if (b->team == 1) {
if (!b->has_intel && blu_intel_state != 1 && dist_2d(b->x - blu_intel_x, b->z - blu_intel_z) < 1.5f) {
b->has_intel = 1; blu_intel_state = 1;
}
if (b->has_intel && dist_2d(b->x - red_intel_home_x, b->z - red_intel_home_z) < 1.8f) {
b->has_intel = 0; blu_intel_state = 0; blu_intel_x = blu_intel_home_x; blu_intel_z = blu_intel_home_z;
red_caps++;
}
if (red_intel_state == 2 && dist_2d(b->x - red_intel_x, b->z - red_intel_z) < 1.5f) {
red_intel_state = 0; red_intel_x = red_intel_home_x; red_intel_z = red_intel_home_z;
}
} else {
if (!b->has_intel && red_intel_state != 1 && dist_2d(b->x - red_intel_x, b->z - red_intel_z) < 1.5f) {
b->has_intel = 1; red_intel_state = 1;
}
if (b->has_intel && dist_2d(b->x - blu_intel_home_x, b->z - blu_intel_home_z) < 1.8f) {
b->has_intel = 0; red_intel_state = 0; red_intel_x = red_intel_home_x; red_intel_z = red_intel_home_z;
blu_caps++;
}
if (blu_intel_state == 2 && dist_2d(b->x - blu_intel_x, b->z - blu_intel_z) < 1.5f) {
blu_intel_state = 0; blu_intel_x = blu_intel_home_x; blu_intel_z = blu_intel_home_z;
}
}
}
}
void draw_title_screen(void) {
draw_rect(0, 0, SCR_W, SCR_H, 0xFF15181E);
draw_rect(0, 0, SCR_W, 42, 0xFF1D222B);
draw_rect(0, 42, SCR_W, 3, COL_ORANGE);
draw_text_gu(18, 12, "TEAM FORTRESS 2", COL_WHITE, 2);
draw_text_gu(315, 16, "PSP EDITION", COL_ORANGE, 1);
draw_panel(30, 62, 420, 148, COL_PANEL);
draw_text_centered(30, 420, 74, "CAPTURE THE FLAG - 9V9 BOT MATCH", COL_GOLD, 1);
draw_text_centered(30, 420, 96, "ALL 9 MERCENARIES - 3 MAPS - SENTRY & UBER", COL_TEXT_DIM, 1);
draw_tf_button(140, 122, 200, 26, "PLAY / START MATCH", (title_cursor == 0), COL_PANEL_DARK);
draw_tf_button(140, 156, 200, 26, "CONTROLS & HELP", (title_cursor == 1), COL_PANEL_DARK);
draw_panel(30, 224, 420, 32, COL_PANEL_DARK);
draw_text_centered(30, 420, 236, "UP/DOWN: SELECT   X: CONFIRM", COL_TEXT_DIM, 1);
}
void draw_help_screen(void) {
draw_rect(0, 0, SCR_W, SCR_H, 0xFF15181E);
draw_panel(16, 14, 448, 244, COL_PANEL);
draw_text_gu(28, 24, "CONTROLS & CLASS ABILITIES", COL_ORANGE, 1);
draw_rect(28, 36, 424, 1, COL_BORDER);
draw_text_gu(28, 46, "ANALOG STICK: MOVE   |   FACE BUTTONS (TRI/X/SQ/CIR): LOOK", COL_WHITE, 1);
draw_text_gu(28, 62, "R TRIGGER: FIRE / HEAL   |   L TRIGGER: ALT / SPIN / ZOOM", COL_WHITE, 1);
draw_text_gu(28, 78, "UP: JUMP   |   DOWN: RELOAD   |   LEFT/RIGHT: PDA / SENTRY", COL_WHITE, 1);
draw_text_gu(28, 94, "START: PAUSE / CHANGE CLASS   |   SELECT: SCOREBOARD", COL_WHITE, 1);
draw_rect(28, 110, 424, 1, COL_BORDER);
draw_text_gu(28, 120, "HEAVY: HOLD L TO SPIN MINIGUN, R TO FIRE", COL_GOLD, 1);
draw_text_gu(28, 136, "ENGINEER: LEFT TO OPEN PDA, RIGHT TO BUILD SENTRY (130 METAL)", COL_GOLD, 1);
draw_text_gu(28, 152, "MEDIC: R HEALS ALLIES & CHARGES UBER, L ACTIVATES UBERCHARGE", COL_GOLD, 1);
draw_text_gu(28, 168, "SNIPER: L TOGGLES SCOPE ZOOM   |   SPY: L CLOAKS, BACKSTAB KILLS", COL_GOLD, 1);
draw_text_gu(28, 184, "AFTER DEATH: L / R SWITCHES SPECTATOR ALLY CAMERA", COL_GOLD, 1);
draw_tf_button(165, 214, 150, 26, "BACK TO TITLE (O / X)", 1, COL_PANEL_DARK);
}
void draw_setup_screen(void) {
draw_rect(0, 0, SCR_W, SCR_H, 0xFF15181E);
draw_rect(0, 0, SCR_W, 30, 0xFF1D222B);
draw_rect(0, 30, SCR_W, 2, COL_ORANGE);
draw_text_gu(14, 10, "MATCH & MERCENARY SETUP", COL_WHITE, 1);
draw_text_gu(325, 10, "X: DEPLOY TO BATTLE", COL_GOLD, 1);
draw_panel(12, 38, 145, 74, COL_PANEL);
draw_text_gu(20, 44, "1. SELECT MAP", (setup_row == 0) ? COL_ORANGE : COL_TEXT_DIM, 1);
draw_tf_button(18, 58, 133, 15, "CTF_2FORT", (selected_map == 1), COL_PANEL_DARK);
draw_tf_button(18, 75, 133, 15, "CTF_DOUBLECROSS", (selected_map == 2), COL_PANEL_DARK);
draw_tf_button(18, 92, 133, 15, "CTF_WELL", (selected_map == 3), COL_PANEL_DARK);
draw_panel(165, 38, 145, 74, COL_PANEL);
draw_text_gu(173, 44, "2. SELECT TEAM", (setup_row == 1) ? COL_ORANGE : COL_TEXT_DIM, 1);
draw_tf_button(171, 60, 133, 21, "RED TEAM", (selected_team == 1), COL_RED_DARK);
draw_tf_button(171, 85, 133, 21, "BLU TEAM", (selected_team == 2), COL_BLU_DARK);
const ClassDef* cd = get_class_def(selected_class);
draw_panel(318, 38, 150, 74, COL_PANEL);
draw_text_gu(326, 44, cd->name, COL_ORANGE, 1);
draw_text_gu(326, 56, cd->role, COL_WHITE, 1);
draw_text_gu(326, 68, cd->weapon, COL_GOLD, 1);
draw_text_gu(326, 80, cd->perk, COL_TEXT_DIM, 1);
char hpbuf[32];
sprintf(hpbuf, "HP: %d  AMMO: %d", cd->max_hp, cd->max_ammo);
draw_text_gu(326, 94, hpbuf, COL_GREEN, 1);
draw_panel(12, 118, 456, 114, COL_PANEL);
draw_text_gu(20, 124, "3. SELECT MERCENARY (UP/DOWN: SECTION, LEFT/RIGHT: CHOICE)", (setup_row == 2) ? COL_ORANGE : COL_TEXT_DIM, 1);
for (int i = 0; i < 9; i++) {
int col = i % 3;
int row = i / 3;
int bx = 20 + col * 148;
int by = 140 + row * 28;
const ClassDef* c = get_class_def(i + 1);
draw_tf_button(bx, by, 142, 22, c->name, (selected_class == i + 1), COL_PANEL_DARK);
}
draw_panel(12, 238, 456, 26, COL_PANEL_DARK);
draw_text_centered(12, 456, 247, "PRESS X TO START / DEPLOY   |   O: BACK", COL_WHITE, 1);
}
void draw_hud_3d_world(void) {
sceGuStart(GU_DIRECT, list);
sceGuClearColor(0xFF1E222A);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
float cam_x = player_x, cam_y = player_y + 1.52f, cam_z = player_z;
float cam_yaw = player_yaw, cam_pitch = player_pitch;
if (player_dead) {
int found = -1;
for (int k = 0; k < MAX_BOTS; k++) {
int idx = (spec_idx + k) % MAX_BOTS;
Bot* b = AT(bots, idx);
if (b->team == selected_team && b->respawn_timer == 0) { found = idx; spec_idx = idx; break; }
}
if (found >= 0) {
Bot* b = AT(bots, found);
cam_yaw = b->yaw;
cam_pitch = -0.15f;
cam_x = b->x + sinf(cam_yaw) * 2.4f;
cam_y = b->y + 2.1f;
cam_z = b->z + cosf(cam_yaw) * 2.4f;
}
} else if (cam_shake > 0.0f) {
cam_x += (((rand() % 200) - 100) * 0.01f) * cam_shake;
cam_y += (((rand() % 200) - 100) * 0.01f) * cam_shake;
}
sceGumMatrixMode(GU_PROJECTION);
sceGumLoadIdentity();
float fov = (selected_class == 8 && sniper_zoom && !player_dead) ? 26.0f : 65.0f;
sceGumPerspective(fov, 480.0f / 272.0f, 0.1f, 200.0f);
sceGumMatrixMode(GU_VIEW);
sceGumLoadIdentity();
sceGumRotateX(-cam_pitch);
sceGumRotateY(-cam_yaw);
ScePspFVector3 eye = { -cam_x, -cam_y, -cam_z };
sceGumTranslate(&eye);
sceGumMatrixMode(GU_MODEL);
sceGumLoadIdentity();
draw_skybox(selected_map, cam_x, cam_y, cam_z);
for (int i = 0; i < num_blocks; i++) {
MapBlock* b = AT(blocks, i);
draw_3d_box(b->cx, b->cy, b->cz, b->sx, b->sy, b->sz, b->col_top, b->col_side);
}
draw_resupply_locker(-spawn_x + 0.4f, 1.1f, -2.5f, 1);
draw_resupply_locker(spawn_x - 0.4f, 1.1f, -2.5f, 2);
float rot = (float)(match_timer % 360) * 0.035f;
if (red_intel_state != 1) draw_briefcase(red_intel_x, 0.65f, red_intel_z, 1, rot);
if (blu_intel_state != 1) draw_briefcase(blu_intel_x, 0.65f, blu_intel_z, 2, rot);
if (sentry_active) draw_sentry(sentry_x, sentry_y, sentry_z, sentry_team, sentry_yaw, (sentry_cd > 6), 0);
if (selected_class == 6 && pda_open && !player_dead) {
float gx = player_x - sinf(player_yaw) * 2.2f;
float gz = player_z - cosf(player_yaw) * 2.2f;
draw_sentry(gx, get_floor_height(gx, gz), gz, selected_team, player_yaw + 3.14159f, 0, 1);
}
for (int i = 0; i < MAX_BOTS; i++) {
Bot* b = AT(bots, i);
if (b->respawn_timer > 0) continue;
sceGumPushMatrix();
ScePspFVector3 bp = { b->x, b->y, b->z };
sceGumTranslate(&bp);
sceGumRotateY(b->yaw + 3.14159f);
draw_character_model(b->cls, b->team, 0, b->walk_phase, b->spin_angle, 1);
if (b->has_intel) draw_3d_box(0.0f, 1.15f, -0.28f, 0.45f, 0.35f, 0.16f, (b->team==1)?0xFF3344FF:0xFFFF9933, 0xFF222222);
sceGumPopMatrix();
}
draw_tracers_and_projs();
if (!player_dead) {
draw_viewmodel(selected_class, selected_team, walk_bob, recoil_anim, reload_timer, minigun_angle, pda_open, cloak_active, sniper_zoom);
}
}
void draw_hud_2d_overlay(void) {
if (selected_class == 8 && sniper_zoom && !player_dead) {
draw_rect(0, 0, 120, SCR_H, 0xCC000000);
draw_rect(360, 0, 120, SCR_H, 0xCC000000);
draw_rect(0, 135, SCR_W, 1, 0xAA000000);
draw_rect(239, 0, 1, SCR_H, 0xAA000000);
}
if (!player_dead) {
unsigned int xcol = (hitmarker_timer > 0) ? COL_ORANGE : COL_WHITE;
draw_rect(234, 135, 4, 2, xcol); draw_rect(242, 135, 4, 2, xcol);
draw_rect(239, 130, 2, 4, xcol); draw_rect(239, 138, 2, 4, xcol);
}
draw_panel(155, 6, 170, 24, COL_PANEL);
char sbuf[40];
int mins = (match_timer / 60) / 60;
int secs = (match_timer / 60) % 60;
sprintf(sbuf, "RED %d  |  %02d:%02d  |  BLU %d", red_caps, mins, secs, blu_caps);
draw_text_centered(155, 170, 14, sbuf, COL_WHITE, 1);
draw_panel(10, 224, 118, 40, COL_PANEL);
char hbuf[32];
sprintf(hbuf, "HP: %d/%d", player_hp, player_max_hp);
draw_text_gu(18, 231, hbuf, (player_hp < 45) ? COL_ORANGE : COL_WHITE, 1);
draw_rect(18, 245, 102, 10, 0xFF1A1D22);
int hpw = (player_max_hp > 0) ? (player_hp * 100) / player_max_hp : 0;
if (hpw < 0) hpw = 0; if (hpw > 100) hpw = 100;
draw_rect(19, 246, hpw, 8, (player_hp < 45) ? COL_ORANGE : COL_GREEN);
draw_panel(352, 224, 118, 40, COL_PANEL);
const ClassDef* cd = get_class_def(selected_class);
draw_text_gu(360, 231, cd->name, COL_ORANGE, 1);
char abuf[32];
if (selected_class == 7) sprintf(abuf, "UBER: %d%%", (int)uber_charge);
else if (selected_class == 6) sprintf(abuf, "AMMO:%d MET:%d", player_ammo, engi_metal);
else if (selected_class == 5) sprintf(abuf, "AMMO:%d SPIN:%d%%", player_ammo, (int)(minigun_spin * 100.0f));
else if (selected_class == 9) sprintf(abuf, "CLOAK: %s", cloak_active ? "ON" : "OFF");
else sprintf(abuf, "AMMO: %d / %d", player_ammo, player_max_ammo);
draw_text_gu(360, 245, abuf, COL_WHITE, 1);
if (has_enemy_intel) {
draw_panel(165, 236, 150, 24, (selected_team == 1) ? COL_BLU_DARK : COL_RED_DARK);
draw_text_centered(165, 150, 244, "CARRYING ENEMY INTEL!", COL_GOLD, 1);
}
if (reload_timer > 0) draw_text_centered(180, 120, 154, "RELOADING...", COL_GOLD, 1);
if (selected_class == 6 && pda_open && !player_dead) {
draw_panel(145, 188, 190, 28, COL_PANEL);
draw_text_centered(145, 190, 198, "PDA: PRESS RIGHT TO BUILD SENTRY", COL_GOLD, 1);
}
if (player_dead) {
draw_panel(120, 38, 240, 38, COL_PANEL);
char rbuf[48];
Bot* sb = AT(bots, spec_idx);
sprintf(rbuf, "RESPAWN IN %dS  |  SPECTATING %s", (respawn_timer / 60) + 1, get_class_def(sb->cls)->name);
draw_text_centered(120, 240, 46, rbuf, COL_ORANGE, 1);
draw_text_centered(120, 240, 60, "L / R: SWITCH ALLY CAMERA", COL_TEXT_DIM, 1);
}
if (show_scoreboard) {
draw_panel(60, 44, 360, 180, COL_PANEL);
draw_text_centered(60, 360, 54, "SCOREBOARD (CTF MATCH)", COL_ORANGE, 1);
draw_rect(72, 68, 336, 1, COL_BORDER);
char pstat[64];
sprintf(pstat, "YOU (%s)  |  KILLS: %d  |  DEATHS: %d  |  CAPS: %d", cd->name, player_kills, player_deaths, player_captures);
draw_text_gu(76, 78, pstat, COL_GOLD, 1);
char tstat[64];
sprintf(tstat, "RED TEAM CAPTURES: %d    |    BLU TEAM CAPTURES: %d", red_caps, blu_caps);
draw_text_gu(76, 98, tstat, COL_WHITE, 1);
draw_text_gu(76, 122, "ACTIVE ROSTER: 9 RED VS 9 BLU (ALL 9 CLASSES)", COL_TEXT_DIM, 1);
draw_text_centered(60, 360, 202, "RELEASE SELECT TO CLOSE", COL_TEXT_DIM, 1);
}
}
void draw_pause_overlay(void) {
draw_rect(0, 0, SCR_W, SCR_H, 0x99000000);
draw_panel(130, 54, 220, 164, COL_PANEL);
draw_text_centered(130, 220, 64, "MATCH PAUSED", COL_ORANGE, 1);
draw_rect(144, 78, 192, 1, COL_BORDER);
draw_tf_button(150, 88, 180, 24, "RESUME MATCH", (pause_cursor == 0), COL_PANEL_DARK);
draw_tf_button(150, 118, 180, 24, "CHANGE CLASS / TEAM", (pause_cursor == 1), COL_PANEL_DARK);
draw_tf_button(150, 148, 180, 24, "RESTART MATCH", (pause_cursor == 2), COL_PANEL_DARK);
draw_tf_button(150, 178, 180, 24, "QUIT TO TITLE", (pause_cursor == 3), COL_PANEL_DARK);
}
int main(int argc, char* argv[]) {
(void)argc; (void)argv;
setup_callbacks();
srand((unsigned int)sceKernelLibcTime(NULL));
sceCtrlSetSamplingCycle(0);
sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
sceGuInit();
sceGuStart(GU_DIRECT, list);
sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_W);
sceGuDispBuffer(SCR_W, SCR_H, (void*)0x88000, BUF_W);
sceGuDepthBuffer((void*)0x110000, BUF_W);
sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
sceGuViewport(2048, 2048, SCR_W, SCR_H);
sceGuDepthRange(65535, 0);
sceGuScissor(0, 0, SCR_W, SCR_H);
sceGuEnable(GU_SCISSOR_TEST);
sceGuEnable(GU_CLIP_PLANES);
sceGuDepthFunc(GU_GEQUAL);
sceGuEnable(GU_DEPTH_TEST);
sceGuFrontFace(GU_CW);
sceGuShadeModel(GU_SMOOTH);
sceGuEnable(GU_CULL_FACE);
sceGuEnable(GU_BLEND);
sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuDisplay(GU_TRUE);
SceCtrlData pad;
unsigned int old_buttons = 0;
while (running) {
sceCtrlReadBufferPositive(&pad, 1);
unsigned int pressed = pad.Buttons & ~old_buttons;
old_buttons = pad.Buttons;
if (game_state == STATE_TITLE) {
if (pressed & PSP_CTRL_UP) title_cursor = (title_cursor + 1) % 2;
if (pressed & PSP_CTRL_DOWN) title_cursor = (title_cursor + 1) % 2;
if (pressed & PSP_CTRL_CROSS) {
if (title_cursor == 0) { setup_from_pause = 0; game_state = STATE_SETUP; }
else game_state = STATE_HELP;
}
sceGuStart(GU_DIRECT, list);
draw_title_screen();
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
} else if (game_state == STATE_HELP) {
if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) game_state = STATE_TITLE;
sceGuStart(GU_DIRECT, list);
draw_help_screen();
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
} else if (game_state == STATE_SETUP) {
if (pressed & PSP_CTRL_UP) setup_row = (setup_row + 2) % 3;
if (pressed & PSP_CTRL_DOWN) setup_row = (setup_row + 1) % 3;
if (pressed & PSP_CTRL_LEFT) {
if (setup_row == 0) selected_map = (selected_map == 1) ? 3 : (selected_map - 1);
else if (setup_row == 1) selected_team = (selected_team == 1) ? 2 : 1;
else selected_class = (selected_class == 1) ? 9 : (selected_class - 1);
}
if (pressed & PSP_CTRL_RIGHT) {
if (setup_row == 0) selected_map = (selected_map % 3) + 1;
else if (setup_row == 1) selected_team = (selected_team == 1) ? 2 : 1;
else selected_class = (selected_class % 9) + 1;
}
if (pressed & PSP_CTRL_CIRCLE) {
if (setup_from_pause) game_state = STATE_PAUSE;
else game_state = STATE_TITLE;
}
if (pressed & PSP_CTRL_CROSS) {
if (setup_from_pause && match_initialized) {
spawn_player_at_base();
} else {
build_selected_map();
init_bots_and_match();
match_initialized = 1;
}
game_state = STATE_PLAYING;
}
sceGuStart(GU_DIRECT, list);
draw_setup_screen();
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
} else if (game_state == STATE_PLAYING) {
if (pressed & PSP_CTRL_START) {
pause_cursor = 0;
game_state = STATE_PAUSE;
}
show_scoreboard = (pad.Buttons & PSP_CTRL_SELECT) ? 1 : 0;
if (player_dead) {
if (pressed & PSP_CTRL_RTRIGGER) {
for (int k = 1; k <= MAX_BOTS; k++) {
int idx = (spec_idx + k) % MAX_BOTS;
if (AT(bots, idx)->team == selected_team && AT(bots, idx)->respawn_timer == 0) { spec_idx = idx; break; }
}
}
if (pressed & PSP_CTRL_LTRIGGER) {
for (int k = 1; k <= MAX_BOTS; k++) {
int idx = (spec_idx + MAX_BOTS - k) % MAX_BOTS;
if (AT(bots, idx)->team == selected_team && AT(bots, idx)->respawn_timer == 0) { spec_idx = idx; break; }
}
}
} else {
float turn_spd = (selected_class == 8 && sniper_zoom) ? 0.022f : 0.048f;
if (pad.Buttons & PSP_CTRL_SQUARE) player_yaw += turn_spd;
if (pad.Buttons & PSP_CTRL_CIRCLE) player_yaw -= turn_spd;
if (pad.Buttons & PSP_CTRL_TRIANGLE) player_pitch += turn_spd * 0.7f;
if (pad.Buttons & PSP_CTRL_CROSS) player_pitch -= turn_spd * 0.7f;
if (player_pitch > 0.75f) player_pitch = 0.75f;
if (player_pitch < -0.75f) player_pitch = -0.75f;
float ax = ((float)pad.Lx - 128.0f) / 128.0f;
float ay = ((float)pad.Ly - 128.0f) / 128.0f;
if (fabsf(ax) < 0.18f) ax = 0.0f;
if (fabsf(ay) < 0.18f) ay = 0.0f;
const ClassDef* cd = get_class_def(selected_class);
float spd = cd->speed;
if (selected_class == 5 && minigun_spin > 0.1f) spd *= 0.45f;
if (selected_class == 8 && sniper_zoom) spd *= 0.50f;
float fx = -sinf(player_yaw), fz = -cosf(player_yaw);
float rx = cosf(player_yaw), rz = -sinf(player_yaw);
float mx = (fx * (-ay) + rx * ax) * spd;
float mz = (fz * (-ay) + rz * ax) * spd;
if (mx != 0.0f || mz != 0.0f) {
walk_bob += 0.25f;
if (!check_aabb_collision(player_x + mx, player_z, 0.36f)) player_x += mx;
if (!check_aabb_collision(player_x, player_z + mz, 0.36f)) player_z += mz;
}
float floor_y = get_floor_height(player_x, player_z);
if ((pressed & PSP_CTRL_UP) && fabsf(player_y - floor_y) < 0.05f) {
player_vy = 0.18f;
}
player_y += player_vy;
if (player_y > floor_y) player_vy -= 0.011f;
else { player_y = floor_y; player_vy = 0.0f; }
if ((pressed & PSP_CTRL_DOWN) && reload_timer == 0 && player_ammo < player_max_ammo && selected_class != 7 && selected_class != 9) {
reload_timer = 45;
}
if (selected_class == 5) {
if (pad.Buttons & PSP_CTRL_LTRIGGER) {
minigun_spin += 0.055f;
if (minigun_spin > 1.0f) minigun_spin = 1.0f;
} else {
minigun_spin -= 0.04f;
if (minigun_spin < 0.0f) minigun_spin = 0.0f;
}
minigun_angle += minigun_spin * 0.55f;
} else if (pressed & PSP_CTRL_LTRIGGER) {
if (selected_class == 8) sniper_zoom = !sniper_zoom;
else if (selected_class == 9 && !has_enemy_intel) cloak_active = !cloak_active;
else if (selected_class == 7 && uber_charge >= 100.0f) uber_active = 1;
}
if (selected_class == 6) {
if (pressed & PSP_CTRL_LEFT) pda_open = !pda_open;
if ((pressed & PSP_CTRL_RIGHT) && pda_open && engi_metal >= 130) {
float sx = player_x - sinf(player_yaw) * 2.2f;
float sz = player_z - cosf(player_yaw) * 2.2f;
if (!check_aabb_collision(sx, sz, 0.45f)) {
engi_metal -= 130;
sentry_active = 1; sentry_team = selected_team;
sentry_x = sx; sentry_y = get_floor_height(sx, sz); sentry_z = sz;
sentry_yaw = player_yaw + 3.14159f; sentry_hp = 150;
pda_open = 0;
}
}
}
int want_fire = (selected_class == 3 || selected_class == 5 || selected_class == 7) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
if (want_fire && shoot_cd <= 0) fire_player_weapon();
}
update_game_simulation();
draw_hud_3d_world();
draw_hud_2d_overlay();
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
} else if (game_state == STATE_PAUSE) {
if (pressed & PSP_CTRL_UP) pause_cursor = (pause_cursor + 3) % 4;
if (pressed & PSP_CTRL_DOWN) pause_cursor = (pause_cursor + 1) % 4;
if (pressed & PSP_CTRL_START) game_state = STATE_PLAYING;
if (pressed & PSP_CTRL_CROSS) {
if (pause_cursor == 0) game_state = STATE_PLAYING;
else if (pause_cursor == 1) { setup_from_pause = 1; game_state = STATE_SETUP; }
else if (pause_cursor == 2) { build_selected_map(); init_bots_and_match(); game_state = STATE_PLAYING; }
else { match_initialized = 0; game_state = STATE_TITLE; }
}
draw_hud_3d_world();
draw_hud_2d_overlay();
draw_pause_overlay();
sceGuFinish();
sceGuSync(0, 0);
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
}
}
sceGuTerm();
sceKernelExitGame();
return 0;
}
