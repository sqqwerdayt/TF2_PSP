#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <math.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272

#define COL_WHITE 0xFFFFFFFF
#define COL_GRAY 0xFFBBBBBB
#define COL_DARK 0xFF555555
#define COL_ORANGE 0xFF1D6BE8
#define COL_DARKBTN 0xFF3A3E44
#define COL_PANEL 0xEE1B1D21
#define COL_BORDER 0xFF4A4E54
#define COL_BLU 0xFFD07030
#define COL_RED 0xFF3535D0

typedef struct { float u, v; short x, y, z; } TexVertex;
typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { unsigned int* data; int width; int height; } Texture;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int gate_team; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active; } Rocket;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team; int cd; } Locker;

MapBox* map_boxes = NULL;
int map_count = 0;
PickupBox* ammo_boxes = NULL;
PickupBox* health_boxes = NULL;
Rocket* rockets = NULL;
Explosion* explosions = NULL;
Locker* lockers = NULL;
int current_map = 0;

#define MAX_VBUF_VERTS 65000
Vertex3D* vbuf_base = NULL;
int vbuf_offset = 0;

float spawn_blu_x = -10.5f, spawn_blu_z = -28.0f, spawn_blu_yaw = -1.5708f;
float spawn_red_x = 10.5f, spawn_red_z = 28.0f, spawn_red_yaw = 1.5708f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= 145 || !map_boxes) return;
    MapBox* b = map_boxes + map_count++;
    b->x = x; b->y = y; b->z = z; b->sx = sx; b->sy = sy; b->sz = sz; b->ct = ct; b->cs = cs; b->gate_team = gate_team;
}

void set_pickup_pair(int i, float ax, float ay, float az, float hx, float hy, float hz) {
    ammo_boxes[i] = (PickupBox){ ax, ay, az, 0 };
    health_boxes[i] = (PickupBox){ hx, hy, hz, 0 };
}

void set_locker(int i, float x, float y, float z, int team) {
    lockers[i] = (Locker){ x, y, z, team, 0 };
}

void build_turbine_map() {
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;

    spawn_blu_x = -10.5f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 10.5f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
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

    set_locker(0, -13.4f, 1.2f, -24.0f, 1);
    set_locker(1, 13.4f, 1.2f, 24.0f, 2);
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
set_locker(0, -15.4f, 1.2f, -25.5f, 1);
set_locker(1, 15.4f, 1.2f, 25.5f, 2);
set_pickup_pair(0, -6.5f, -0.65f, 0.0f, -6.5f, -0.65f, 1.4f);
set_pickup_pair(1, 6.5f, -0.65f, 0.0f, 6.5f, -0.65f, -1.4f);
set_pickup_pair(2, -12.0f, 3.75f, -12.5f, -10.5f, 3.75f, -12.5f);
set_pickup_pair(3, 12.0f, 3.75f, 12.5f, 10.5f, 3.75f, 12.5f);
set_pickup_pair(4, 4.5f, 0.35f, -38.0f, 4.5f, 0.35f, -36.6f);
set_pickup_pair(5, -4.5f, 0.35f, 38.0f, -4.5f, 0.35f, 36.6f);
}
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(145 * sizeof(MapBox));
if (!ammo_boxes) ammo_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!health_boxes) health_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!rockets) rockets = (Rocket*)malloc(8 * sizeof(Rocket));
if (!explosions) explosions = (Explosion*)malloc(8 * sizeof(Explosion));
if (!lockers) lockers = (Locker*)malloc(2 * sizeof(Locker));
for (int i = 0; i < 8; i++) { rockets[i].active = 0; explosions[i].timer = 0; }
if (m == 0) build_turbine_map();
else build_2fort_map();
}
Texture* load_texture(const char* filename) {
int w, h, ch;
unsigned char* img = stbi_load(filename, &w, &h, &ch, 4);
if (!img) return NULL;
if (w > 512 || h > 512) { stbi_image_free(img); return NULL; }
Texture* tex = (Texture*)malloc(sizeof(Texture));
tex->width = w; tex->height = h;
tex->data = (unsigned int*)memalign(16, 512 * 256 * 4);
memset(tex->data, 0, 512 * 256 * 4);
for (int y = 0; y < h; y++) memcpy(tex->data + y * 512, img + y * w * 4, w * 4);
stbi_image_free(img);
sceKernelDcacheWritebackInvalidateAll();
return tex;
}
void draw_fullscreen_texture(Texture* tex) {
if (!tex) return;
sceGuEnable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuDisable(GU_DEPTH_TEST);
sceGuTexFlush(); sceGuTexMode(GU_PSM_8888, 0, 0, 0);
sceGuTexImage(0, 512, 256, 512, (void*)((unsigned int)tex->data | 0x40000000));
sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB); sceGuTexFilter(GU_LINEAR, GU_LINEAR);
float mu = (float)tex->width / 512.0f, mv = (float)tex->height / 256.0f;
for (int x = 0; x < SCR_WIDTH; x += 64) {
int w = (x + 64 > SCR_WIDTH) ? (SCR_WIDTH - x) : 64;
TexVertex* v = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
v[0] = (TexVertex){ ((float)x / SCR_WIDTH) * mu, 0.0f, x, 0, 0 };
v[1] = (TexVertex){ ((float)(x + w) / SCR_WIDTH) * mu, mv, x + w, SCR_HEIGHT, 0 };
sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
}
void draw_rect(short x, short y, short w, short h, unsigned int color) {
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST); sceGuEnable(GU_BLEND);
sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
v[0] = (ColorVertex){ color, x, y, 0 };
v[1] = (ColorVertex){ color, x + w, y + h, 0 };
sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
void draw_3d_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
if (!vbuf_base || vbuf_offset + 36 > MAX_VBUF_VERTS) return;
float hx = sx / 2.0f, hy = sy / 2.0f, hz = sz / 2.0f;
Vertex3D* v = vbuf_base + vbuf_offset;
vbuf_offset += 36;
v[0]=(Vertex3D){ct,cx-hx,cy+hy,cz-hz}; v[1]=(Vertex3D){ct,cx+hx,cy+hy,cz-hz}; v[2]=(Vertex3D){ct,cx+hx,cy+hy,cz+hz};
v[3]=(Vertex3D){ct,cx-hx,cy+hy,cz-hz}; v[4]=(Vertex3D){ct,cx+hx,cy+hy,cz+hz}; v[5]=(Vertex3D){ct,cx-hx,cy+hy,cz+hz};
v[6]=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; v[7]=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; v[8]=(Vertex3D){cs,cx+hx,cy-hy,cz-hz};
v[9]=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; v[10]=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; v[11]=(Vertex3D){cs,cx-hx,cy-hy,cz-hz};
v[12]=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; v[13]=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; v[14]=(Vertex3D){cs,cx+hx,cy+hy,cz+hz};
v[15]=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; v[16]=(Vertex3D){cs,cx+hx,cy+hy,cz+hz}; v[17]=(Vertex3D){cs,cx-hx,cy+hy,cz+hz};
v[18]=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; v[19]=(Vertex3D){cs,cx-hx,cy-hy,cz-hz}; v[20]=(Vertex3D){cs,cx-hx,cy+hy,cz-hz};
v[21]=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; v[22]=(Vertex3D){cs,cx-hx,cy+hy,cz-hz}; v[23]=(Vertex3D){cs,cx+hx,cy+hy,cz-hz};
v[24]=(Vertex3D){cs,cx-hx,cy-hy,cz-hz}; v[25]=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; v[26]=(Vertex3D){cs,cx-hx,cy+hy,cz+hz};
v[27]=(Vertex3D){cs,cx-hx,cy-hy,cz-hz}; v[28]=(Vertex3D){cs,cx-hx,cy+hy,cz+hz}; v[29]=(Vertex3D){cs,cx-hx,cy+hy,cz-hz};
v[30]=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; v[31]=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; v[32]=(Vertex3D){cs,cx+hx,cy+hy,cz-hz};
v[33]=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; v[34]=(Vertex3D){cs,cx+hx,cy+hy,cz-hz}; v[35]=(Vertex3D){cs,cx+hx,cy+hy,cz+hz};
sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);
}
void draw_subdivided_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
int nx = (sx > 3.0f) ? (int)(sx / 2.5f) + 1 : 1;
int ny = (sy > 3.0f) ? (int)(sy / 2.5f) + 1 : 1;
int nz = (sz > 3.0f) ? (int)(sz / 2.5f) + 1 : 1;
if (nx == 1 && ny == 1 && nz == 1) { draw_3d_box(cx, cy, cz, sx, sy, sz, ct, cs); return; }
float dx = sx / nx, dy = sy / ny, dz = sz / nz;
float x0 = cx - sx / 2.0f + dx / 2.0f, y0 = cy - sy / 2.0f + dy / 2.0f, z0 = cz - sz / 2.0f + dz / 2.0f;
for (int ix = 0; ix < nx; ix++)
for (int iy = 0; iy < ny; iy++)
for (int iz = 0; iz < nz; iz++)
draw_3d_box(x0 + ix * dx, y0 + iy * dy, z0 + iz * dz, dx, dy, dz, ct, cs);
}
void draw_2fort_skybox(float px, float py, float pz) {
sceGuDisable(GU_DEPTH_TEST);
sceGumPushMatrix();
ScePspFVector3 pos = { px, py, pz };
sceGumTranslate(&pos);
draw_3d_box(0, 0, 0, 220.0f, 180.0f, 220.0f, 0xFFE5A864, 0xFFF2C88E);
draw_3d_box(0, -18.0f, 0, 218.0f, 48.0f, 218.0f, 0xFF9AC5E8, 0xFF88B4DC);
draw_3d_box(55.0f, 48.0f, -68.0f, 14.0f, 14.0f, 4.0f, 0xFFCCFFFF, 0xFFAAEEFF);
draw_3d_box(-45.0f, 44.0f, -55.0f, 28.0f, 3.0f, 14.0f, 0xFFF5F8FF, 0xFFDCE6F2);
draw_3d_box(38.0f, 52.0f, 48.0f, 32.0f, 3.0f, 16.0f, 0xFFF5F8FF, 0xFFDCE6F2);
draw_3d_box(-52.0f, 48.0f, 35.0f, 22.0f, 2.5f, 12.0f, 0xFFF5F8FF, 0xFFDCE6F2);
draw_3d_box(-78.0f, -2.0f, -45.0f, 16.0f, 26.0f, 48.0f, 0xFF5D7696, 0xFF4C6382);
draw_3d_box(78.0f, -4.0f, 38.0f, 16.0f, 22.0f, 54.0f, 0xFF5D7696, 0xFF4C6382);
draw_3d_box(0.0f, -5.0f, -86.0f, 68.0f, 20.0f, 14.0f, 0xFF667FA0, 0xFF536B8A);
draw_3d_box(0.0f, -5.0f, 86.0f, 68.0f, 20.0f, 14.0f, 0xFF667FA0, 0xFF536B8A);
draw_3d_box(-54.0f, 8.0f, -64.0f, 7.0f, 8.0f, 7.0f, 0xFF444852, 0xFF343840);
draw_3d_box(-54.0f, -2.0f, -64.0f, 3.5f, 12.0f, 3.5f, 0xFF3A3E46, 0xFF2E323A);
draw_3d_box(54.0f, 8.0f, 64.0f, 7.0f, 8.0f, 7.0f, 0xFF444852, 0xFF343840);
draw_3d_box(54.0f, -2.0f, 64.0f, 3.5f, 12.0f, 3.5f, 0xFF3A3E46, 0xFF2E323A);
sceGumPopMatrix();
sceGuEnable(GU_DEPTH_TEST);
}
void draw_intel_briefcase(float x, float y, float z, int team) {
draw_3d_box(x, y, z, 0.85f, 0.35f, 0.55f, team == 1 ? COL_BLU : COL_RED, team == 1 ? 0xFF884828 : 0xFF282888);
draw_3d_box(x, y + 0.22f, z, 0.35f, 0.08f, 0.12f, 0xFFCCCCCC, 0xFF888888);
draw_3d_box(x, y + 0.02f, z, 0.88f, 0.06f, 0.14f, 0xFFEEEEEE, 0xFFAAAAAA);
}
void draw_spinning_ammo(float x, float y, float z, float angle) {
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos); sceGumRotateY(angle);
draw_3d_box(0, 0, 0, 0.72f, 0.52f, 0.72f, 0xFF33CC55, 0xFF227733);
draw_3d_box(0, 0.28f, 0, 0.45f, 0.08f, 0.18f, 0xFF33EEFF, 0xFF22AAFF);
draw_3d_box(0, 0, 0, 0.76f, 0.10f, 0.76f, 0xFF333333, 0xFF222222);
sceGumPopMatrix();
}
void draw_spinning_health(float x, float y, float z, float angle) {
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos); sceGumRotateY(angle);
draw_3d_box(0, 0, 0, 0.68f, 0.48f, 0.48f, 0xFFF2F2F2, 0xFFCCCCCC);
draw_3d_box(0, 0.26f, 0, 0.34f, 0.06f, 0.12f, 0xFF2222EE, 0xFF1111AA);
draw_3d_box(0, 0.26f, 0, 0.12f, 0.06f, 0.34f, 0xFF2222EE, 0xFF1111AA);
draw_3d_box(0, 0, 0.25f, 0.28f, 0.10f, 0.04f, 0xFF2222EE, 0xFF1111AA);
draw_3d_box(0, 0, 0.25f, 0.10f, 0.28f, 0.04f, 0xFF2222EE, 0xFF1111AA);
sceGumPopMatrix();
}
void draw_resupply_locker(float x, float y, float z, int team) {
float off = (team == 1) ? 0.29f : -0.29f;
draw_3d_box(x, y, z, 0.55f, 2.4f, 1.35f, 0xFF8A9098, 0xFF60666E);
draw_3d_box(x + off, y + 0.15f, z, 0.05f, 0.65f, 0.22f, 0xFF2222EE, 0xFF1111AA);
draw_3d_box(x + off, y + 0.15f, z, 0.05f, 0.22f, 0.65f, 0xFF2222EE, 0xFF1111AA);
}
void draw_viewmodel(int class_id, int team, float bob_time, float recoil, int flash, float spin_angle) {
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
float bx = cosf(bob_time) / 65.0f, by = fabsf(sinf(bob_time)) / 65.0f;
unsigned int sl = (team == 1) ? COL_BLU : COL_RED, sk = 0xFF8CB4E0, wr = 0xFFE5E5E5, wd = 0xFF2B4C7E, mt = 0xFF454545;
if (class_id == 0) {
ScePspFVector3 pos = { 0.24f + bx, -0.22f - by + recoil / 25.0f, -0.45f + recoil / 8.0f };
sceGumTranslate(&pos); sceGumRotateY(0.12f); sceGumRotateX(recoil / 3.0f);
draw_3d_box(0.06f,-0.06f,0.22f,0.08f,0.08f,0.18f,sl,sl);
draw_3d_box(0.05f,-0.05f,0.08f,0.06f,0.06f,0.14f,sk,sk);
draw_3d_box(0.04f,-0.04f,0.00f,0.065f,0.065f,0.07f,wr,wr);
draw_3d_box(-0.08f,-0.06f,-0.06f,0.06f,0.06f,0.16f,sk,sk);
draw_3d_box(-0.05f,-0.04f,-0.15f,0.065f,0.065f,0.07f,wr,wr);
draw_3d_box(0.0f,-0.01f,-0.02f,0.06f,0.07f,0.24f,wd,wd);
draw_3d_box(0.0f,0.03f,-0.18f,0.065f,0.045f,0.32f,mt,mt);
draw_3d_box(0.0f,0.02f,-0.06f,0.075f,0.075f,0.10f,0xFF888888,0xFF888888);
if (flash > 0) draw_3d_box(0.0f, 0.03f, -0.38f, 0.14f, 0.14f, 0.08f, 0xFF33EEFF, 0xFF1188FF);
} else if (class_id == 1) {
ScePspFVector3 pos = { 0.25f + bx, -0.16f - by + recoil / 20.0f, -0.42f + recoil / 6.0f };
sceGumTranslate(&pos); sceGumRotateY(0.08f); sceGumRotateX(recoil / 4.0f);
unsigned int olive = 0xFF3A4F3C, dark_m = 0xFF282B2E, glove = 0xFF382C25;
draw_3d_box(0.0f, 0.02f, -0.10f, 0.13f, 0.13f, 0.68f, olive, olive);
draw_3d_box(0.0f, 0.02f, -0.45f, 0.155f, 0.155f, 0.09f, dark_m, dark_m);
draw_3d_box(0.0f, 0.02f, 0.24f, 0.145f, 0.145f, 0.08f, dark_m, dark_m);
draw_3d_box(-0.08f, 0.08f, -0.22f, 0.04f, 0.05f, 0.08f, dark_m, dark_m);
draw_3d_box(0.0f, -0.08f, -0.08f, 0.05f, 0.10f, 0.06f, wd, wd);
draw_3d_box(0.04f, -0.12f, 0.06f, 0.10f, 0.10f, 0.22f, sl, sl);
draw_3d_box(0.01f, -0.10f, -0.08f, 0.08f, 0.08f, 0.09f, glove, glove);
if (flash > 0) draw_3d_box(0.0f, 0.02f, -0.54f, 0.22f, 0.22f, 0.12f, 0xFF2299FF, 0xFF1155FF);
} else if (class_id == 4) {
ScePspFVector3 pos = { 0.22f + bx, -0.25f - by + recoil / 30.0f, -0.44f + recoil / 14.0f };
sceGumTranslate(&pos); sceGumRotateY(0.06f);
unsigned int body_m = 0xFF35383E, barrel_m = 0xFF686E78, drum_c = 0xFF282B30;
draw_3d_box(0.0f, -0.02f, 0.04f, 0.16f, 0.16f, 0.28f, body_m, body_m);
draw_3d_box(0.02f, -0.13f, 0.02f, 0.15f, 0.13f, 0.16f, drum_c, drum_c);
draw_3d_box(-0.04f, 0.09f, -0.04f, 0.12f, 0.03f, 0.04f, mt, mt);
draw_3d_box(-0.14f, 0.04f, 0.06f, 0.11f, 0.11f, 0.20f, sl, sl);
draw_3d_box(-0.09f, 0.08f, -0.04f, 0.08f, 0.08f, 0.08f, sk, sk);
sceGumPushMatrix(); sceGumRotateZ(spin_angle);
draw_3d_box(0.0f, 0.03f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
draw_3d_box(0.0f, -0.05f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
draw_3d_box(0.04f, -0.01f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
draw_3d_box(-0.04f, -0.01f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
draw_3d_box(0.0f, -0.01f, -0.44f, 0.11f, 0.11f, 0.04f, body_m, body_m);
sceGumPopMatrix();
if (flash > 0) draw_3d_box(0.0f, -0.01f, -0.54f, 0.18f, 0.18f, 0.10f, 0xFF33EEFF, 0xFF1188FF);
} else if (class_id == 7) {
ScePspFVector3 pos = { 0.23f + bx, -0.21f - by + recoil / 22.0f, -0.46f + recoil / 7.0f };
sceGumTranslate(&pos); sceGumRotateY(0.10f); sceGumRotateX(recoil / 3.0f);
unsigned int wood_s = 0xFF28487A, scope_m = 0xFF22252A;
draw_3d_box(0.06f, -0.06f, 0.20f, 0.08f, 0.08f, 0.18f, sl, sl);
draw_3d_box(0.04f, -0.05f, 0.05f, 0.06f, 0.06f, 0.12f, sk, sk);
draw_3d_box(-0.07f, -0.06f, -0.08f, 0.06f, 0.06f, 0.16f, sk, sk);
draw_3d_box(0.0f, -0.02f, 0.02f, 0.055f, 0.075f, 0.30f, wood_s, wood_s);
draw_3d_box(0.0f, 0.02f, -0.26f, 0.035f, 0.035f, 0.48f, mt, mt);
draw_3d_box(0.0f, 0.075f, -0.10f, 0.045f, 0.045f, 0.24f, scope_m, scope_m);
draw_3d_box(0.0f, 0.075f, -0.23f, 0.055f, 0.055f, 0.04f, 0xFF33AAEE, 0xFF2288CC);
if (flash > 0) draw_3d_box(0.0f, 0.02f, -0.54f, 0.12f, 0.12f, 0.08f, 0xFF33EEFF, 0xFF1188FF);
}
}
int check_collision(float x, float y, float z, float eye_h, int gates_open, int player_team) {
    float r = 0.45f, feet = y - eye_h + 0.1f, head = y + 0.15f;
    for (int i = 0; i < map_count; i++) {
        if (map_boxes[i].gate_team != 0) {
            if (map_boxes[i].gate_team == player_team && gates_open) continue;
        }
        float min_x = map_boxes[i].x - map_boxes[i].sx / 2.0f - r, max_x = map_boxes[i].x + map_boxes[i].sx / 2.0f + r;
        float min_y = map_boxes[i].y - map_boxes[i].sy / 2.0f, max_y = map_boxes[i].y + map_boxes[i].sy / 2.0f;
        float min_z = map_boxes[i].z - map_boxes[i].sz / 2.0f - r, max_z = map_boxes[i].z + map_boxes[i].sz / 2.0f + r;
        if (x > min_x && x < max_x && z > min_z && z < max_z && head > min_y && feet < max_y) return 1;
    }
    return 0;
}

float get_floor_y(float x, float y, float z, float eye_h) {
    float r = 0.4f, feet = y - eye_h + 0.25f, highest = -50.0f;
    for (int i = 0; i < map_count; i++) {
        if (map_boxes[i].gate_team != 0) continue;
        float min_x = map_boxes[i].x - map_boxes[i].sx / 2.0f - r, max_x = map_boxes[i].x + map_boxes[i].sx / 2.0f + r;
        float min_z = map_boxes[i].z - map_boxes[i].sz / 2.0f - r, max_z = map_boxes[i].z + map_boxes[i].sz / 2.0f + r;
        float top_y = map_boxes[i].y + map_boxes[i].sy / 2.0f;
        if (x > min_x && x < max_x && z > min_z && z < max_z && top_y <= feet && top_y > highest) highest = top_y;
    }
    return highest;
}

int exit_callback(int arg1, int arg2, void* common) { sceKernelExitGame(); return 0; }
int CallbackThread(SceSize args, void* argp) { sceKernelRegisterExitCallback(sceKernelCreateCallback("Exit", exit_callback, NULL)); sceKernelSleepThreadCB(); return 0; }

int main() {
    SceUID thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    void* fbp0 = (void*)0;
    void* fbp1 = (void*)(BUF_WIDTH * SCR_HEIGHT * 4);
    void* zbp  = (void*)(BUF_WIDTH * SCR_HEIGHT * 8);
    unsigned int* list = (unsigned int*)memalign(16, 2097152);
    vbuf_base = (Vertex3D*)memalign(16, MAX_VBUF_VERTS * sizeof(Vertex3D));

    sceGuInit(); sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_WIDTH); sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, fbp1, BUF_WIDTH);
    sceGuDepthBuffer(zbp, BUF_WIDTH); sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT); sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT); sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL); sceGuDisable(GU_CULL_FACE); sceGuShadeModel(GU_FLAT);
    sceGuFinish(); sceGuSync(0, 0); sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);

    Texture* bg_menu = load_texture("menu_bg.png");
    Texture* bg_team = load_texture("team_bg.png");
    Texture* bg_class = load_texture("class_bg.png");
    Texture* bg_settings = load_texture("settings_bg.png");

    int state = 0, timer = 0, menu_idx = 0, team_idx = 0, class_idx = 0, map_idx = 0;
    int player_team = 1, player_class = 0;
    int hp = 125, max_hp = 125, ammo_clip = 6, max_clip = 6, ammo_res = 32, max_res = 32;
    int fire_cd = 0, reload_cd = 0, flash_timer = 0, hurt_flash = 0, jumps_left = 2, crouched = 0, scoped = 0;
    int setup_frames = 3600, dead_timer = 0;
    int blu_intel_stolen = 0, red_intel_stolen = 0, blu_score = 0, red_score = 0;
    int banner_timer = 0, banner_type = 0, win_team = 0, win_choice = 0;
    int sniper_trace = 0;
    float trace_x1 = 0, trace_y1 = 0, trace_z1 = 0, trace_x2 = 0, trace_y2 = 0, trace_z2 = 0;
    float px = -10.5f, py = 1.7f, pz = -28.0f, vx = 0.0f, vy = 0.0f, vz = 0.0f, yaw = -1.5708f, pitch = 0.0f;
    float bob = 0.0f, recoil = 0.0f, pickup_spin = 0.0f, minigun_spin = 0.0f, minigun_vel = 0.0f;
    float shake_x = 0.0f, shake_y = 0.0f;
    const char* classes[9] = { "1. SCOUT", "2. SOLDIER", "3. PYRO (LOCKED)", "4. DEMOMAN (LOCKED)", "5. HEAVY", "6. ENGINEER (LOCKED)", "7. MEDIC (LOCKED)", "8. SNIPER", "9. SPY (LOCKED)" };
    SceCtrlData pad; unsigned int old_b = 0; void* fb = fbp0;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pr = pad.Buttons & ~old_b; old_b = pad.Buttons;
        vbuf_offset = 0;
        sceGuStart(GU_DIRECT, list);

        if (state == 0) {
            sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(20, 16); pspDebugScreenPrintf("Team Fortress 2  PSP Edition");
            if (++timer > 120 || pr) state = 1;
        }
        else if (state == 1) {
            if (bg_menu) draw_fullscreen_texture(bg_menu);
            else { sceGuClearColor(0xFF1F2226); sceGuClear(GU_COLOR_BUFFER_BIT); }
            draw_rect(0, 0, SCR_WIDTH, 32, COL_PANEL);
            draw_rect(0, 32, SCR_WIDTH, 2, COL_ORANGE);
            draw_rect(22, 64, 210, 168, COL_PANEL);
            draw_rect(22, 64, 210, 2, COL_BORDER);
            for (int i = 0; i < 4; i++) {
                draw_rect(32, 78 + i * 36, 190, 26, (menu_idx == i) ? COL_ORANGE : COL_DARKBTN);
                if (menu_idx == i) draw_rect(32, 78 + i * 36, 4, 26, COL_WHITE);
            }
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(3, 1); pspDebugScreenPrintf("TEAM FORTRESS 2");
            pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(45, 1); pspDebugScreenPrintf("PSP EDITION v2.0");
            const char* m_items[4] = { "PLAY", "SETTINGS", "ABOUT GAME", "QUIT" };
            for (int i = 0; i < 4; i++) {
                pspDebugScreenSetTextColor(menu_idx == i ? COL_WHITE : COL_GRAY);
                pspDebugScreenSetXY(7, 10 + i * 4); pspDebugScreenPrintf("%s", m_items[i]);
            }
            if (pr & PSP_CTRL_DOWN) menu_idx = (menu_idx + 1) % 4;
            if (pr & PSP_CTRL_UP) menu_idx = (menu_idx + 3) % 4;
            if (pr & PSP_CTRL_CROSS) {
                if (menu_idx == 0) { map_idx = 0; state = 6; }
                else if (menu_idx == 1) state = 2;
                else if (menu_idx == 2) state = 3;
                else if (menu_idx == 3) sceKernelExitGame();
            }
        }
        else if (state == 6) {
            if (bg_menu) draw_fullscreen_texture(bg_menu);
            else { sceGuClearColor(0xFF1F2226); sceGuClear(GU_COLOR_BUFFER_BIT); }
            draw_rect(40, 22, 400, 226, COL_PANEL);
            draw_rect(40, 22, 400, 3, COL_ORANGE);
            draw_rect(58, 66, 172, 130, (map_idx == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(61, 69, 166, 124, 0xFF282B30);
            draw_rect(68, 76, 152, 54, 0xFF555A62);
            draw_rect(68, 76, 36, 54, COL_BLU);
            draw_rect(184, 76, 36, 54, COL_RED);
            draw_rect(250, 66, 172, 130, (map_idx == 1) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(253, 69, 166, 124, 0xFF282B30);
            draw_rect(260, 76, 152, 54, 0xFF9AC5E8);
            draw_rect(260, 102, 58, 28, COL_BLU);
            draw_rect(354, 102, 58, 28, COL_RED);
            draw_rect(316, 106, 40, 18, 0xFF3D5E82);
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(24, 4); pspDebugScreenPrintf("SELECT MAP (CTF MODE)");
            pspDebugScreenSetTextColor(map_idx == 0 ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(12, 18); pspDebugScreenPrintf("CTF_TURBINE");
            pspDebugScreenSetTextColor(COL_GRAY);
            pspDebugScreenSetXY(10, 20); pspDebugScreenPrintf("INDOOR / TURBINES");
            pspDebugScreenSetTextColor(map_idx == 1 ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(41, 18); pspDebugScreenPrintf("CTF_2FORT");
            pspDebugScreenSetTextColor(COL_GRAY);
            pspDebugScreenSetXY(39, 20); pspDebugScreenPrintf("OUTDOOR / BRIDGE");
            pspDebugScreenSetTextColor(COL_GRAY);
            pspDebugScreenSetXY(16, 28); pspDebugScreenPrintf("[X] SELECT MAP    [O] BACK");
            if (pr & PSP_CTRL_LEFT) map_idx = 0;
            if (pr & PSP_CTRL_RIGHT) map_idx = 1;
            if (pr & PSP_CTRL_CROSS) { current_map = map_idx; build_selected_map(current_map); state = 4; }
            if (pr & PSP_CTRL_CIRCLE) state = 1;
        }
        else if (state == 2) {
            if (bg_settings) draw_fullscreen_texture(bg_settings);
            else { sceGuClearColor(0xFF1F2226); sceGuClear(GU_COLOR_BUFFER_BIT); }
            draw_rect(40, 24, 400, 224, COL_PANEL);
            draw_rect(40, 24, 400, 3, COL_ORANGE);
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(26, 4); pspDebugScreenPrintf("CONTROLS & HELP");
            pspDebugScreenSetTextColor(COL_GRAY);
            pspDebugScreenSetXY(8, 8);  pspDebugScreenPrintf("ANALOG STICK   - LOOK AROUND");
            pspDebugScreenSetXY(8, 10); pspDebugScreenPrintf("TRIANGLE/X/[]/O- MOVE (WASD)");
            pspDebugScreenSetXY(8, 12); pspDebugScreenPrintf("D-PAD UP / DOWN- JUMP / CROUCH");
            pspDebugScreenSetXY(8, 14); pspDebugScreenPrintf("R TRIGGER      - FIRE WEAPON");
            pspDebugScreenSetXY(8, 16); pspDebugScreenPrintf("L TRIGGER      - RELOAD / SCOPE / SPIN");
pspDebugScreenSetXY(8, 18); pspDebugScreenPrintf("SELECT         - MAIN MENU");
pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(22, 27); pspDebugScreenPrintf("PRESS [O] TO RETURN");
if (pr & PSP_CTRL_CIRCLE) state = 1;
}
else if (state == 3) {
if (bg_menu) draw_fullscreen_texture(bg_menu);
else { sceGuClearColor(0xFF1F2226); sceGuClear(GU_COLOR_BUFFER_BIT); }
draw_rect(40, 24, 400, 224, COL_PANEL);
draw_rect(40, 24, 400, 3, COL_ORANGE);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(29, 4); pspDebugScreenPrintf("ABOUT GAME");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(8, 9);  pspDebugScreenPrintf("ORIGINAL GAME BY VALVE SOFTWARE");
pspDebugScreenSetXY(8, 11); pspDebugScreenPrintf("PSP HOMEBREW FAN PORT (C / PSPGU)");
pspDebugScreenSetXY(8, 13); pspDebugScreenPrintf("MAPS: CTF_TURBINE & CTF_2FORT");
pspDebugScreenSetXY(8, 15); pspDebugScreenPrintf("CLASSES: SCOUT, SOLDIER, HEAVY, SNIPER");
pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(22, 27); pspDebugScreenPrintf("PRESS [O] TO RETURN");
if (pr & PSP_CTRL_CIRCLE) state = 1;
}
else if (state == 4) {
if (bg_team) draw_fullscreen_texture(bg_team);
else { sceGuClearColor(0xFF1F2226); sceGuClear(GU_COLOR_BUFFER_BIT); }
draw_rect(44, 24, 392, 224, COL_PANEL);
draw_rect(44, 24, 392, 3, COL_ORANGE);
draw_rect(68, 66, 156, 134, (team_idx == 0) ? COL_BLU : 0xFF453020);
if (team_idx == 0) draw_rect(68, 66, 156, 4, COL_WHITE);
draw_rect(256, 66, 156, 134, (team_idx == 1) ? COL_RED : 0xFF202045);
if (team_idx == 1) draw_rect(256, 66, 156, 4, COL_WHITE);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(27, 4); pspDebugScreenPrintf("SELECT A TEAM");
pspDebugScreenSetTextColor(team_idx == 0 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(16, 14); pspDebugScreenPrintf("BLU");
pspDebugScreenSetXY(14, 17); pspDebugScreenPrintf("BUILDERS");
pspDebugScreenSetTextColor(team_idx == 1 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(44, 14); pspDebugScreenPrintf("RED");
pspDebugScreenSetXY(41, 17); pspDebugScreenPrintf("DEMOLITION");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(17, 28); pspDebugScreenPrintf("[X] CONFIRM    [O] BACK");
if (pr & PSP_CTRL_LEFT) team_idx = 0;
if (pr & PSP_CTRL_RIGHT) team_idx = 1;
if (pr & PSP_CTRL_CIRCLE) state = 6;
if (pr & PSP_CTRL_CROSS) { player_team = (team_idx == 0) ? 1 : 2; class_idx = 0; state = 7; }
}
else if (state == 7) {
if (bg_class) draw_fullscreen_texture(bg_class);
else { sceGuClearColor(0xFF1F2226); sceGuClear(GU_COLOR_BUFFER_BIT); }
draw_rect(18, 14, 214, 244, COL_PANEL);
draw_rect(18, 14, 214, 3, (player_team == 1) ? COL_BLU : COL_RED);
for (int i = 0; i < 9; i++) {
draw_rect(26, 42 + i * 21, 198, 18, (class_idx == i) ? COL_ORANGE : COL_DARKBTN);
}
draw_rect(244, 14, 218, 244, COL_PANEL);
draw_rect(244, 14, 218, 3, COL_ORANGE);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(8, 2); pspDebugScreenPrintf("SELECT A CLASS");
for (int i = 0; i < 9; i++) {
int playable = (i == 0 || i == 1 || i == 4 || i == 7);
pspDebugScreenSetTextColor(class_idx == i ? COL_WHITE : (playable ? COL_GRAY : COL_DARK));
pspDebugScreenSetXY(5, 5 + i * 3);
pspDebugScreenPrintf("%s", classes[i]);
}
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(37, 3);
if (class_idx == 0) {
pspDebugScreenPrintf("SCOUT (PLAYABLE)");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(37, 7);  pspDebugScreenPrintf("HP: 125");
pspDebugScreenSetXY(37, 9);  pspDebugScreenPrintf("SPEED: FAST");
pspDebugScreenSetXY(37, 11); pspDebugScreenPrintf("DOUBLE JUMP: YES");
pspDebugScreenSetXY(37, 13); pspDebugScreenPrintf("WEAPON: SCATTERGUN");
} else if (class_idx == 1) {
pspDebugScreenPrintf("SOLDIER (PLAYABLE)");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(37, 7);  pspDebugScreenPrintf("HP: 200");
pspDebugScreenSetXY(37, 9);  pspDebugScreenPrintf("SPEED: MEDIUM");
pspDebugScreenSetXY(37, 11); pspDebugScreenPrintf("ROCKET JUMP: YES");
pspDebugScreenSetXY(37, 13); pspDebugScreenPrintf("WEAPON: ROCKET LAUNCHER");
} else if (class_idx == 4) {
pspDebugScreenPrintf("HEAVY (PLAYABLE)");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(37, 7);  pspDebugScreenPrintf("HP: 300");
pspDebugScreenSetXY(37, 9);  pspDebugScreenPrintf("SPEED: SLOW");
pspDebugScreenSetXY(37, 11); pspDebugScreenPrintf("WEAPON: MINIGUN (200)");
pspDebugScreenSetXY(37, 13); pspDebugScreenPrintf("HOLD [L] OR [R] TO SPIN");
} else if (class_idx == 7) {
pspDebugScreenPrintf("SNIPER (PLAYABLE)");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(37, 7);  pspDebugScreenPrintf("HP: 125");
pspDebugScreenSetXY(37, 9);  pspDebugScreenPrintf("SPEED: MEDIUM");
pspDebugScreenSetXY(37, 11); pspDebugScreenPrintf("WEAPON: SNIPER RIFLE");
pspDebugScreenSetXY(37, 13); pspDebugScreenPrintf("PRESS [L] TO ZOOM SCOPE");
} else {
pspDebugScreenSetTextColor(COL_DARK);
pspDebugScreenPrintf("CLASS LOCKED");
pspDebugScreenSetXY(37, 8); pspDebugScreenPrintf("AVAILABLE IN NEXT UPDATE");
}
pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(37, 29); pspDebugScreenPrintf("[X] DEPLOY   [O] BACK");
if (pr & PSP_CTRL_DOWN) class_idx = (class_idx + 1) % 9;
if (pr & PSP_CTRL_UP) class_idx = (class_idx + 8) % 9;
if (pr & PSP_CTRL_CIRCLE) state = 4;
if ((pr & PSP_CTRL_CROSS) && (class_idx == 0 || class_idx == 1 || class_idx == 4 || class_idx == 7)) {
player_class = class_idx;
if (player_class == 0)      { max_hp = 125; max_clip = 6;   max_res = 32; }
else if (player_class == 1) { max_hp = 200; max_clip = 4;   max_res = 20; }
else if (player_class == 4) { max_hp = 300; max_clip = 200; max_res = 0;  }
else                        { max_hp = 125; max_clip = 25;  max_res = 0;  }
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0; scoped = 0; minigun_vel = 0.0f;
setup_frames = 3600; dead_timer = 0;
blu_intel_stolen = 0; red_intel_stolen = 0; blu_score = 0; red_score = 0; banner_timer = 0; win_team = 0;
for (int i = 0; i < 6; i++) { ammo_boxes[i].timer = 0; health_boxes[i].timer = 0; }
for (int i = 0; i < 8; i++) { rockets[i].active = 0; explosions[i].timer = 0; }
state = 5;
}
}
else if (state == 5) {
pickup_spin += 0.045f;
if (pickup_spin > 6.28318f) pickup_spin -= 6.28318f;
shake_x = 0.0f; shake_y = 0.0f;
if (win_team == 0) {
if (setup_frames > 0) setup_frames--;
int gates_open = (setup_frames == 0) ? 1 : 0;
if (dead_timer > 0) {
scoped = 0; minigun_vel = 0.0f;
if (--dead_timer == 0) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0; reload_cd = 0; fire_cd = 0;
}
} else {
if (pr & PSP_CTRL_DOWN) {
if (!crouched) { crouched = 1; py -= 0.65f; }
else if (!check_collision(px, py + 0.65f, pz, 1.65f, gates_open, player_team)) { crouched = 0; py += 0.65f; }
}
float eye_h = crouched ? 1.05f : 1.7f;
if (player_class == 7 && (pr & PSP_CTRL_LTRIGGER)) {
scoped = !scoped;
}
int heavy_want_spin = (player_class == 4 && ((pad.Buttons & PSP_CTRL_LTRIGGER) || (pad.Buttons & PSP_CTRL_RTRIGGER)));
if (heavy_want_spin) {
minigun_vel += 0.018f;
if (minigun_vel > 0.42f) minigun_vel = 0.42f;
} else {
minigun_vel -= 0.012f;
if (minigun_vel < 0.0f) minigun_vel = 0.0f;
}
minigun_spin += minigun_vel;
int ax = (int)pad.Lx - 128, ay = (int)pad.Ly - 128;
float sens_div = scoped ? 5600.0f : 2200.0f;
float sens_div_y = scoped ? 6800.0f : 2800.0f;
if (abs(ax) > 18) yaw -= (float)ax / sens_div;
if (abs(ay) > 18) pitch -= (float)ay / sens_div_y;
if (pitch > 1.35f) pitch = 1.35f;
if (pitch < -1.35f) pitch = -1.35f;
float sp = (player_class == 0) ? 0.16f : ((player_class == 1) ? 0.11f : ((player_class == 4) ? 0.095f : 0.125f));
if (crouched || scoped || (player_class == 4 && minigun_vel > 0.15f)) sp *= 0.48f;
float fx = -sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = -sinf(yaw);
float dx = vx, dz = vz;
int mv = 0;
if (pad.Buttons & PSP_CTRL_TRIANGLE) { dx += fx * sp; dz += fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CROSS)    { dx -= fx * sp; dz -= fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_SQUARE)   { dx -= rx * sp; dz -= rz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CIRCLE)   { dx += rx * sp; dz += rz * sp; mv = 1; }
vx /= 1.08f; vz /= 1.08f;
if (fabsf(vx) < 0.002f) vx = 0.0f;
if (fabsf(vz) < 0.002f) vz = 0.0f;
if (!check_collision(px + dx, py, pz, eye_h, gates_open, player_team)) px += dx;
else if (!check_collision(px + dx, py + 0.55f, pz, eye_h, gates_open, player_team)) { px += dx; py += 0.45f; }
else vx = 0.0f;
if (!check_collision(px, py, pz + dz, eye_h, gates_open, player_team)) pz += dz;
else if (!check_collision(px, py + 0.55f, pz + dz, eye_h, gates_open, player_team)) { pz += dz; py += 0.45f; }
else vz = 0.0f;
int max_j = (player_class == 0) ? 2 : 1;
if ((pr & PSP_CTRL_UP) && jumps_left > 0) { vy = 0.22f; jumps_left--; }
py += vy; vy -= 0.012f;
float fl = get_floor_y(px, py, pz, eye_h);
if (py - eye_h <= fl) {
if (vy < -0.34f) { hp -= (int)((-vy - 0.34f) * 260.0f); hurt_flash = 12; }
py = fl + eye_h; vy = 0.0f; jumps_left = max_j; vx /= 1.4f; vz /= 1.4f;
}
if (mv && vy == 0.0f) bob += 0.25f;
if (fire_cd > 0) fire_cd--;
if (flash_timer > 0) flash_timer--;
if (hurt_flash > 0) hurt_flash--;
if (sniper_trace > 0) sniper_trace--;
if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
int trigger_fire = (player_class == 4) ? ((pad.Buttons & PSP_CTRL_RTRIGGER) && minigun_vel >= 0.36f) : (pr & PSP_CTRL_RTRIGGER);
if (trigger_fire && fire_cd == 0 && reload_cd == 0 && ammo_clip > 0) {
ammo_clip--; flash_timer = 3;
if (player_class == 0) {
fire_cd = 28; recoil = 1.0f;
} else if (player_class == 4) {
fire_cd = 5; recoil = 0.35f;
shake_x = ((float)(rand() % 100) / 50.0f - 1.0f) * 0.014f;
shake_y = ((float)(rand() % 100) / 50.0f - 1.0f) * 0.014f;
} else if (player_class == 7) {
fire_cd = 55; recoil = 1.15f;
float c = cosf(pitch);
float dx_s = -sinf(yaw) * c, dy_s = sinf(pitch), dz_s = -cosf(yaw) * c;
trace_x1 = px + dx_s * 0.5f; trace_y1 = py - 0.08f + dy_s * 0.5f; trace_z1 = pz + dz_s * 0.5f;
float dist_hit = 80.0f;
for (float t = 1.0f; t < 80.0f; t += 0.5f) {
if (check_collision(px + dx_s * t, py + dy_s * t, pz + dz_s * t, 0.2f, gates_open, player_team)) {
dist_hit = t; break;
}
}
trace_x2 = px + dx_s * dist_hit; trace_y2 = py + dy_s * dist_hit; trace_z2 = pz + dz_s * dist_hit;
sniper_trace = 10;
scoped = 0;
} else {
fire_cd = 42; recoil = 1.0f;
for (int r = 0; r < 8; r++) {
if (!rockets[r].active) {
float c = cosf(pitch);
rockets[r].vx = -sinf(yaw) * c * 0.65f; rockets[r].vy = sinf(pitch) * 0.65f; rockets[r].vz = -cosf(yaw) * c * 0.65f;
rockets[r].x = px + rockets[r].vx * 0.8f; rockets[r].y = py - 0.12f + rockets[r].vy * 0.8f; rockets[r].z = pz + rockets[r].vz * 0.8f;
rockets[r].active = 1; break;
}
}
}
if (ammo_clip == 0 && ammo_res > 0) reload_cd = 50;
}
if ((player_class == 0 || player_class == 1) && (pr & PSP_CTRL_LTRIGGER) && ammo_clip < max_clip && ammo_res > 0 && reload_cd == 0) {
reload_cd = 50;
}
if (reload_cd > 0 && --reload_cd == 0) {
int need = max_clip - ammo_clip;
if (ammo_res < need) need = ammo_res;
ammo_clip += need; ammo_res -= need;
}
for (int l = 0; l < 2; l++) {
if (lockers[l].cd > 0) lockers[l].cd--;
if (lockers[l].team == player_team && lockers[l].cd == 0 && fabsf(px - lockers[l].x) < 1.9f && fabsf(pz - lockers[l].z) < 1.9f) {
if (hp < max_hp || ammo_clip < max_clip || ammo_res < max_res) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res; reload_cd = 0; lockers[l].cd = 120;
}
}
}
for (int i = 0; i < 6; i++) {
if (ammo_boxes[i].timer == 0 && fabsf(px - ammo_boxes[i].x) < 1.3f && fabsf(pz - ammo_boxes[i].z) < 1.3f && fabsf((py - eye_h + 0.4f) - ammo_boxes[i].y) < 1.5f) {
if (ammo_res < max_res || ammo_clip < max_clip) {
if (player_class == 4) { ammo_clip += 100; if (ammo_clip > max_clip) ammo_clip = max_clip; }
else if (player_class == 7) { ammo_clip += 12; if (ammo_clip > max_clip) ammo_clip = max_clip; }
else ammo_res = max_res;
ammo_boxes[i].timer = 300;
}
}
if (health_boxes[i].timer == 0 && fabsf(px - health_boxes[i].x) < 1.3f && fabsf(pz - health_boxes[i].z) < 1.3f && fabsf((py - eye_h + 0.4f) - health_boxes[i].y) < 1.5f) {
if (hp < max_hp) { hp += max_hp / 2; if (hp > max_hp) hp = max_hp; health_boxes[i].timer = 300; }
}
}
if (player_team == 1) {
if (!red_intel_stolen && fabsf(px - intel_red_x) < 2.2f && fabsf(pz - intel_red_z) < 2.2f) { red_intel_stolen = 1; banner_type = 1; banner_timer = 210; }
if (red_intel_stolen && fabsf(px - intel_blu_x) < 2.5f && fabsf(pz - intel_blu_z) < 2.5f) { red_intel_stolen = 0; blu_score++; banner_type = 2; banner_timer = 210; if (blu_score >= 3) { win_team = 1; win_choice = 0; } }
} else {
if (!blu_intel_stolen && fabsf(px - intel_blu_x) < 2.2f && fabsf(pz - intel_blu_z) < 2.2f) { blu_intel_stolen = 1; banner_type = 1; banner_timer = 210; }
if (blu_intel_stolen && fabsf(px - intel_red_x) < 2.5f && fabsf(pz - intel_red_z) < 2.5f) { blu_intel_stolen = 0; red_score++; banner_type = 2; banner_timer = 210; if (red_score >= 3) { win_team = 2; win_choice = 0; } }
}
}
for (int i = 0; i < 6; i++) {
if (ammo_boxes[i].timer > 0) ammo_boxes[i].timer--;
if (health_boxes[i].timer > 0) health_boxes[i].timer--;
}
if (banner_timer > 0) banner_timer--;
for (int r = 0; r < 8; r++) {
if (!rockets[r].active) continue;
rockets[r].x += rockets[r].vx; rockets[r].y += rockets[r].vy; rockets[r].z += rockets[r].vz;
if (rockets[r].y <= -0.95f || rockets[r].y >= 10.0f || check_collision(rockets[r].x, rockets[r].y + 0.2f, rockets[r].z, 0.4f, gates_open, player_team)) {
rockets[r].active = 0;
for (int e = 0; e < 8; e++) if (explosions[e].timer == 0) { explosions[e] = (Explosion){ rockets[r].x, rockets[r].y, rockets[r].z, 15 }; break; }
if (dead_timer == 0) {
float eye_h = crouched ? 1.05f : 1.7f;
float dx_p = px - rockets[r].x, dy_p = (py - eye_h / 2.0f) - rockets[r].y, dz_p = pz - rockets[r].z;
float dist = sqrtf(dx_p * dx_p + dy_p * dy_p + dz_p * dz_p);
if (dist < 4.5f) {
float force = (4.5f - dist) / 4.5f;
if (dist < 0.1f) dist = 0.1f;
float mult = (vy != 0.0f || crouched) ? 0.44f : 0.30f;
vx += (dx_p / dist) * force * mult; vz += (dz_p / dist) * force * mult;
vy += (0.28f + (dy_p / dist) * 0.18f) * force * (crouched ? 1.25f : 1.0f);
int dmg = (int)(force * 46.0f);
hp -= (dmg < 15) ? 15 : dmg; hurt_flash = 10;
}
}
}
}
for (int e = 0; e < 8; e++) if (explosions[e].timer > 0) explosions[e].timer--;
if (hp <= 0 && dead_timer == 0) {
hp = 0; dead_timer = 600; scoped = 0;
py = get_floor_y(px, py, pz, 1.05f) + 0.35f;
if (player_team == 1) red_intel_stolen = 0; else blu_intel_stolen = 0;
}
if (pr & PSP_CTRL_SELECT) state = 1;
}
int gates_open = (setup_frames == 0) ? 1 : 0;
sceGuClearColor(current_map == 0 ? 0xFF282B30 : 0xFFE5A864);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(scoped ? 26.0f : 72.0f, 16.0f / 9.0f, 0.08f, 350.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-(pitch + shake_y)); sceGumRotateY(-(yaw + shake_x));
ScePspFVector3 cp = { -px, -py, -pz };
sceGumTranslate(&cp);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
if (current_map == 1) draw_2fort_skybox(px, py, pz);
for (int i = 0; i < map_count; i++) if (map_boxes[i].gate_team == 0) draw_subdivided_box(map_boxes[i].x, map_boxes[i].y, map_boxes[i].z, map_boxes[i].sx, map_boxes[i].sy, map_boxes[i].sz, map_boxes[i].ct, map_boxes[i].cs);
for (int l = 0; l < 2; l++) draw_resupply_locker(lockers[l].x, lockers[l].y, lockers[l].z, lockers[l].team);
if (!blu_intel_stolen) draw_intel_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1);
if (!red_intel_stolen) draw_intel_briefcase(intel_red_x, intel_red_y, intel_red_z, 2);
for (int i = 0; i < 6; i++) {
if (ammo_boxes[i].timer == 0) draw_spinning_ammo(ammo_boxes[i].x, ammo_boxes[i].y, ammo_boxes[i].z, pickup_spin);
if (health_boxes[i].timer == 0) draw_spinning_health(health_boxes[i].x, health_boxes[i].y, health_boxes[i].z, pickup_spin);
}
for (int r = 0; r < 8; r++) if (rockets[r].active) draw_3d_box(rockets[r].x, rockets[r].y, rockets[r].z, 0.25f, 0.25f, 0.25f, 0xFF33AAFF, 0xFF2244FF);
for (int e = 0; e < 8; e++) if (explosions[e].timer > 0) { float sz = (16 - explosions[e].timer) * 0.16f; draw_3d_box(explosions[e].x, explosions[e].y, explosions[e].z, sz, sz, sz, 0xFF44EEFF, 0xFF1155FF); }
if (sniper_trace > 0) {
for (int s = 1; s <= 12; s++) {
float t = (float)s / 12.0f;
draw_3d_box(trace_x1 + (trace_x2 - trace_x1) * t, trace_y1 + (trace_y2 - trace_y1) * t, trace_z1 + (trace_z2 - trace_z1) * t, 0.08f, 0.08f, 0.08f, 0xFF88FFFF, 0xFF44DDFF);
}
}
sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
for (int i = 0; i < map_count; i++) {
if (map_boxes[i].gate_team != 0) {
if (map_boxes[i].gate_team != player_team || !gates_open) {
draw_3d_box(map_boxes[i].x, map_boxes[i].y, map_boxes[i].z, map_boxes[i].sx, map_boxes[i].sy, map_boxes[i].sz, map_boxes[i].ct, map_boxes[i].cs);
}
}
}
sceGuDisable(GU_BLEND);
sceGuClear(GU_DEPTH_BUFFER_BIT);
if (dead_timer == 0 && !scoped) draw_viewmodel(player_class, player_team, bob, recoil, flash_timer, minigun_spin);
if (scoped) {
draw_rect(0, 0, 120, SCR_HEIGHT, 0xEE080A0C);
draw_rect(360, 0, 120, SCR_HEIGHT, 0xEE080A0C);
draw_rect(120, 0, 240, 26, 0xEE080A0C);
draw_rect(120, 246, 240, 26, 0xEE080A0C);
draw_rect(120, 135, 240, 2, 0xAA111111);
draw_rect(239, 26, 2, 220, 0xAA111111);
draw_rect(238, 134, 4, 4, 0xFF2222EE);
}
if (hurt_flash > 0 || dead_timer > 0) { draw_rect(0, 0, SCR_WIDTH, 10, 0x881111EE); draw_rect(0, SCR_HEIGHT - 10, SCR_WIDTH, 10, 0x881111EE); }
if (!gates_open) {
draw_rect(162, 4, 44, 18, COL_BLU);
draw_rect(206, 4, 68, 18, COL_PANEL);
draw_rect(274, 4, 44, 18, COL_RED);
draw_rect(206, 4, 68, 2, COL_ORANGE);
} else {
draw_rect(186, 4, 54, 18, COL_BLU);
draw_rect(240, 4, 54, 18, COL_RED);
}
draw_rect(10, 224, 104, 38, COL_PANEL); draw_rect(10, 224, 104, 3, (player_team == 1) ? COL_BLU : COL_RED);
draw_rect(120, 224, 104, 38, COL_PANEL); draw_rect(120, 224, 104, 3, COL_ORANGE);
if (dead_timer > 0) { draw_rect(110, 106, 260, 46, COL_PANEL); draw_rect(110, 106, 260, 2, 0xFF2222EE); }
if (red_intel_stolen || blu_intel_stolen) { draw_rect(230, 238, 240, 24, COL_PANEL); draw_rect(230, 238, 240, 2, (player_team == 1) ? COL_RED : COL_BLU); }
if (banner_timer > 0) { draw_rect(70, 194, 340, 22, COL_PANEL); draw_rect(70, 194, 340, 2, COL_ORANGE); }
if (win_team > 0) {
draw_rect(110, 74, 260, 120, COL_PANEL); draw_rect(110, 74, 260, 3, (win_team == 1) ? COL_BLU : COL_RED);
draw_rect(132, 150, 100, 24, (win_choice == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(248, 150, 100, 24, (win_choice == 1) ? COL_ORANGE : COL_DARKBTN);
}
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
if (!gates_open) {
pspDebugScreenSetXY(24, 1); pspDebugScreenPrintf("BLU:%d", blu_score);
pspDebugScreenSetXY(40, 1); pspDebugScreenPrintf("RED:%d", red_score);
int sec_left = (setup_frames + 59) / 60;
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(32, 1); pspDebugScreenPrintf("%02d:%02d", sec_left / 60, sec_left % 60);
} else {
pspDebugScreenSetXY(28, 1); pspDebugScreenPrintf("BLU:%d", blu_score);
pspDebugScreenSetXY(36, 1); pspDebugScreenPrintf("RED:%d", red_score);
}
if (dead_timer == 0 && !scoped) { pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(34, 16); pspDebugScreenPrintf("+"); }
const char* cname = (player_class == 0) ? "SCOUT" : ((player_class == 1) ? "SOLDIER" : ((player_class == 4) ? "HEAVY" : "SNIPER"));
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(3, 29); pspDebugScreenPrintf("%s", cname);
pspDebugScreenSetTextColor(hp < 50 ? 0xFF3333FF : COL_WHITE);
pspDebugScreenSetXY(3, 31); pspDebugScreenPrintf("HP: %d", hp);
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(18, 29); pspDebugScreenPrintf("AMMO");
if (reload_cd > 0) { pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("RELOAD..."); }
else if (player_class == 4 || player_class == 7) { pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("%d / %d", ammo_clip, max_clip); }
else { pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("%d / %d", ammo_clip, ammo_res); }
if (crouched && dead_timer == 0) { pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(2, 26); pspDebugScreenPrintf("[CROUCH]"); }
if (dead_timer > 0) {
pspDebugScreenSetTextColor(0xFF3333FF); pspDebugScreenSetXY(28, 14); pspDebugScreenPrintf("YOU ARE DEAD!");
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(22, 16); pspDebugScreenPrintf("RESPAWN IN: %d SEC", (dead_timer + 59) / 60);
}
if (red_intel_stolen || blu_intel_stolen) { pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(34, 31); pspDebugScreenPrintf("INTEL TAKEN! RETURN TO BASE!"); }
if (banner_timer > 0) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(14, 25);
pspDebugScreenPrintf(banner_type == 1 ? "WE HAVE TAKEN THE ENEMY INTELLIGENCE!" : "INTELLIGENCE CAPTURED! +1 POINT!");
}
if (!gates_open && win_team == 0) { pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(28, 4); pspDebugScreenPrintf("SPAWN LOCKED"); }
if (win_team > 0) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(24, 11);
pspDebugScreenPrintf(win_team == 1 ? "BLU TEAM VICTORY! (3:0)" : "RED TEAM VICTORY! (3:0)");
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(26, 13); pspDebugScreenPrintf("MATCH FINISHED!");
pspDebugScreenSetTextColor(win_choice == 0 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(20, 20); pspDebugScreenPrintf("PLAY AGAIN");
pspDebugScreenSetTextColor(win_choice == 1 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(37, 20); pspDebugScreenPrintf("MAIN MENU");
if (pr & PSP_CTRL_LEFT) win_choice = 0;
if (pr & PSP_CTRL_RIGHT) win_choice = 1;
if (pr & PSP_CTRL_CROSS) {
if (win_choice == 0) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x; pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f; yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0; scoped = 0; minigun_vel = 0.0f;
setup_frames = 3600; dead_timer = 0;
blu_intel_stolen = 0; red_intel_stolen = 0; blu_score = 0; red_score = 0; banner_timer = 0; win_team = 0;
} else state = 1;
}
}
}
sceDisplayWaitVblankStart();
fb = sceGuSwapBuffers();
}
sceGuTerm(); sceKernelExitGame();
return 0;
}
