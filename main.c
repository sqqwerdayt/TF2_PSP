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

int sceDveDevSetDisplayMode(int unk, int mode1, int mode2) {
    return -1;
}

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH 768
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

int out_w = 480;
int out_h = 272;
int tv_fullscreen = 0;

typedef struct { float u, v; short x, y, z; } TexVertex;
typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { unsigned int* data; int width; int height; } Texture;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int is_gate; } MapBox;
typedef struct { float x, y, z; int timer; } AmmoBox;
typedef struct { float x, y, z, vx, vy, vz; int active; } Rocket;

MapBox* map_boxes = NULL;
int map_count = 0;
AmmoBox* ammo_boxes = NULL;
Rocket* rockets = NULL;
int current_map = 0;

float spawn_blu_x = -10.5f, spawn_blu_z = -28.0f, spawn_blu_yaw = -1.5708f;
float spawn_red_x = 10.5f, spawn_red_z = 28.0f, spawn_red_yaw = 1.5708f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

short sx_scale(short x) { return (short)(((int)x * out_w) / SCR_WIDTH); }
short sy_scale(short y) { return (short)(((int)y * out_h) / SCR_HEIGHT); }

void apply_video_mode(int enable_tv, unsigned int* list) {
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    if (enable_tv) {
        if (sceDveDevSetDisplayMode(0, 0x1d1, 0x1d2) == 0) {
            out_w = 720;
            out_h = 480;
            tv_fullscreen = 1;
            sceDisplaySetMode(0, out_w, out_h);
            sceDisplaySetFrameBuf((void*)0x44000000, BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
        } else {
            out_w = 480;
            out_h = 272;
            tv_fullscreen = 0;
        }
    } else {
        sceDveDevSetDisplayMode(0, 0, 0);
        out_w = 480;
        out_h = 272;
        tv_fullscreen = 0;
        sceDisplaySetMode(0, out_w, out_h);
        sceDisplaySetFrameBuf((void*)0x44000000, BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    }

    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(out_w, out_h, (void*)(BUF_WIDTH * 480 * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * 480 * 8), BUF_WIDTH);
    sceGuOffset(2048 - (out_w / 2), 2048 - (out_h / 2));
    sceGuViewport(2048, 2048, out_w, out_h);
    sceGuScissor(0, 0, out_w, out_h);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuFinish();
    sceGuSync(0, 0);
}

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate) {
    if (map_count >= 130 || !map_boxes) return;
    MapBox* b = map_boxes + map_count;
    b->x = x; b->y = y; b->z = z;
    b->sx = sx; b->sy = sy; b->sz = sz;
    b->ct = ct; b->cs = cs;
    b->is_gate = gate;
    map_count++;
}

void set_ammo(int i, float x, float y, float z) {
    AmmoBox* a = ammo_boxes + i;
    a->x = x; a->y = y; a->z = z; a->timer = 0;
}

void build_turbine_map() {
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_c = 0xCC22AAFF;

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
    add_box(-5.0f, 2.2f, -28.0f, 0.6f, 4.4f, 4.0f, gate_c, gate_c, 1);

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
    add_box(5.0f, 2.2f, 28.0f, 0.6f, 4.4f, 4.0f, gate_c, gate_c, 1);

    add_box(-8.0f, 4.0f, 31.0f, 12, 8, 1, w_red, w_red, 0);
    add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);

    set_ammo(0, -11.5f, 0.35f, 12.5f);
    set_ammo(1, 11.5f, 0.35f, -12.5f);
    set_ammo(2, 0.0f, 0.35f, -22.0f);
    set_ammo(3, 0.0f, 0.35f, 22.0f);
    set_ammo(4, 5.5f, 0.35f, -38.0f);
    set_ammo(5, -5.5f, 0.35f, 38.0f);
}

void build_2fort_map() {
    map_count = 0;
    unsigned int dirt = 0xFF4A6075, water = 0xFF886530, wood_t = 0xFF3D5E82, wood_s = 0xFF28405C;
    unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, conc = 0xFF787C82, met = 0xFF60666E;
    unsigned int gate_c = 0xCC22AAFF;

    spawn_blu_x = -9.5f; spawn_blu_z = -24.0f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 9.5f;  spawn_red_z = 24.0f;  spawn_red_yaw = 1.5708f;
    intel_blu_x = 8.0f;  intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
    intel_red_x = -8.0f; intel_red_y = 1.18f;  intel_red_z = 38.0f;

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

    for (int s = 0; s < 8; s++) {
        add_box(12.5f, 0.2f + s * 0.4f, -21.0f + s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
    }

    add_box(-5.5f, 4.0f, -20.0f, 1, 8, 8, blu_w, blu_w, 0);
    add_box(-5.5f, 6.2f, -25.5f, 1, 3.6f, 3, blu_w, blu_w, 0);
    add_box(-5.5f, 4.0f, -29.0f, 1, 8, 4, blu_w, blu_w, 0);
    add_box(-10.5f, 4.0f, -31.0f, 11, 8, 1, blu_w, blu_w, 0);
    add_box(-5.5f, 2.2f, -25.5f, 0.6f, 4.4f, 3.0f, gate_c, gate_c, 1);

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
for (int s = 0; s < 8; s++) {
add_box(-12.5f, 0.2f + s * 0.4f, 21.0f - s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
}
add_box(5.5f, 4.0f, 20.0f, 1, 8, 8, red_w, red_w, 0);
add_box(5.5f, 6.2f, 25.5f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 29.0f, 1, 8, 4, red_w, red_w, 0);
add_box(10.5f, 4.0f, 31.0f, 11, 8, 1, red_w, red_w, 0);
add_box(5.5f, 2.2f, 25.5f, 0.6f, 4.4f, 3.0f, gate_c, gate_c, 1);
add_box(-7.0f, 4.0f, 31.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_ammo(0, -6.5f, -0.65f, 0.0f);
set_ammo(1, 6.5f, -0.65f, 0.0f);
set_ammo(2, -12.0f, 3.75f, -12.5f);
set_ammo(3, 12.0f, 3.75f, 12.5f);
set_ammo(4, 4.5f, 0.35f, -38.0f);
set_ammo(5, -4.5f, 0.35f, 38.0f);
}
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(130 * sizeof(MapBox));
if (!ammo_boxes) ammo_boxes = (AmmoBox*)malloc(6 * sizeof(AmmoBox));
if (!rockets) rockets = (Rocket*)malloc(8 * sizeof(Rocket));
for (int i = 0; i < 8; i++) (rockets + i)->active = 0;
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
sceGuEnable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND);
sceGuDisable(GU_DEPTH_TEST);
sceGuTexFlush();
sceGuTexMode(GU_PSM_8888, 0, 0, 0);
sceGuTexImage(0, 512, 256, 512, (void*)((unsigned int)tex->data | 0x40000000));
sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
sceGuTexFilter(GU_LINEAR, GU_LINEAR);
float mu = (float)tex->width / 512.0f, mv = (float)tex->height / 256.0f;
for (int x = 0; x < out_w; x += 64) {
int w = (x + 64 > out_w) ? (out_w - x) : 64;
TexVertex* v = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
v->u = ((float)x / out_w) * mu; v->v = 0.0f; v->x = x; v->y = 0; v->z = 0;
(v + 1)->u = ((float)(x + w) / out_w) * mu; (v + 1)->v = mv; (v + 1)->x = x + w; (v + 1)->y = out_h; (v + 1)->z = 0;
sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
}
void draw_rect(short x, short y, short w, short h, unsigned int color) {
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST); sceGuEnable(GU_BLEND);
sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
v->color = color; v->x = sx_scale(x); v->y = sy_scale(y); v->z = 0;
(v + 1)->color = color; (v + 1)->x = sx_scale(x + w); (v + 1)->y = sy_scale(y + h); (v + 1)->z = 0;
sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
void set_v3(Vertex3D* v, int i, unsigned int c, float x, float y, float z) {
(v + i)->color = c; (v + i)->x = x; (v + i)->y = y; (v + i)->z = z;
}
void draw_3d_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
float hx = sx / 2.0f, hy = sy / 2.0f, hz = sz / 2.0f;
Vertex3D* v = (Vertex3D*)sceGuGetMemory(36 * sizeof(Vertex3D));
set_v3(v,0,ct,cx-hx,cy+hy,cz-hz); set_v3(v,1,ct,cx+hx,cy+hy,cz-hz); set_v3(v,2,ct,cx+hx,cy+hy,cz+hz);
set_v3(v,3,ct,cx-hx,cy+hy,cz-hz); set_v3(v,4,ct,cx+hx,cy+hy,cz+hz); set_v3(v,5,ct,cx-hx,cy+hy,cz+hz);
set_v3(v,6,cs,cx-hx,cy-hy,cz+hz); set_v3(v,7,cs,cx+hx,cy-hy,cz+hz); set_v3(v,8,cs,cx+hx,cy-hy,cz-hz);
set_v3(v,9,cs,cx-hx,cy-hy,cz+hz); set_v3(v,10,cs,cx+hx,cy-hy,cz-hz); set_v3(v,11,cs,cx-hx,cy-hy,cz-hz);
set_v3(v,12,cs,cx-hx,cy-hy,cz+hz); set_v3(v,13,cs,cx+hx,cy-hy,cz+hz); set_v3(v,14,cs,cx+hx,cy+hy,cz+hz);
set_v3(v,15,cs,cx-hx,cy-hy,cz+hz); set_v3(v,16,cs,cx+hx,cy+hy,cz+hz); set_v3(v,17,cs,cx-hx,cy+hy,cz+hz);
set_v3(v,18,cs,cx+hx,cy-hy,cz-hz); set_v3(v,19,cs,cx-hx,cy-hy,cz-hz); set_v3(v,20,cs,cx-hx,cy+hy,cz-hz);
set_v3(v,21,cs,cx+hx,cy-hy,cz-hz); set_v3(v,22,cs,cx-hx,cy+hy,cz-hz); set_v3(v,23,cs,cx+hx,cy+hy,cz-hz);
set_v3(v,24,cs,cx-hx,cy-hy,cz-hz); set_v3(v,25,cs,cx-hx,cy-hy,cz+hz); set_v3(v,26,cs,cx-hx,cy+hy,cz+hz);
set_v3(v,27,cs,cx-hx,cy-hy,cz-hz); set_v3(v,28,cs,cx-hx,cy+hy,cz+hz); set_v3(v,29,cs,cx-hx,cy+hy,cz-hz);
set_v3(v,30,cs,cx+hx,cy-hy,cz+hz); set_v3(v,31,cs,cx+hx,cy-hy,cz-hz); set_v3(v,32,cs,cx+hx,cy+hy,cz-hz);
set_v3(v,33,cs,cx+hx,cy-hy,cz+hz); set_v3(v,34,cs,cx+hx,cy+hy,cz-hz); set_v3(v,35,cs,cx+hx,cy+hy,cz+hz);
sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);
}
void draw_subdivided_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
int nx = (sx > 3.5f) ? (int)(sx / 3.0f) + 1 : 1;
int ny = (sy > 4.5f) ? (int)(sy / 3.5f) + 1 : 1;
int nz = (sz > 3.5f) ? (int)(sz / 3.0f) + 1 : 1;
if (nx == 1 && ny == 1 && nz == 1) {
draw_3d_box(cx, cy, cz, sx, sy, sz, ct, cs);
return;
}
float step_x = sx / (float)nx;
float step_y = sy / (float)ny;
float step_z = sz / (float)nz;
float start_x = cx - (sx / 2.0f) + (step_x / 2.0f);
float start_y = cy - (sy / 2.0f) + (step_y / 2.0f);
float start_z = cz - (sz / 2.0f) + (step_z / 2.0f);
for (int ix = 0; ix < nx; ix++) {
for (int iy = 0; iy < ny; iy++) {
for (int iz = 0; iz < nz; iz++) {
draw_3d_box(start_x + ix * step_x, start_y + iy * step_y, start_z + iz * step_z, step_x, step_y, step_z, ct, cs);
}
}
}
}
void draw_intel_briefcase(float x, float y, float z, int team) {
unsigned int c_main = (team == 1) ? COL_BLU : COL_RED;
unsigned int c_dark = (team == 1) ? 0xFF884828 : 0xFF282888;
draw_3d_box(x, y, z, 0.85f, 0.35f, 0.55f, c_main, c_dark);
draw_3d_box(x, y + 0.22f, z, 0.35f, 0.08f, 0.12f, 0xFFCCCCCC, 0xFF888888);
draw_3d_box(x, y + 0.02f, z, 0.88f, 0.06f, 0.14f, 0xFFEEEEEE, 0xFFAAAAAA);
}
void draw_viewmodel(int class_id, int team, float bob_time, float recoil, int flash) {
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
float bx = cosf(bob_time) / 65.0f;
float by = fabsf(sinf(bob_time)) / 65.0f;
unsigned int sl = (team == 1) ? COL_BLU : COL_RED, sk = 0xFF8CB4E0, wr = 0xFFE5E5E5, wd = 0xFF2B4C7E, mt = 0xFF454545;
if (class_id == 0) {
ScePspFVector3 pos = { 0.24f + bx, -0.22f - by + (recoil / 25.0f), -0.45f + (recoil / 8.0f) };
sceGumTranslate(&pos);
sceGumRotateY(0.12f);
sceGumRotateX(recoil / 3.0f);
draw_3d_box(0.06f,-0.06f,0.22f,0.08f,0.08f,0.18f,sl,sl);
draw_3d_box(0.05f,-0.05f,0.08f,0.06f,0.06f,0.14f,sk,sk);
draw_3d_box(0.04f,-0.04f,0.00f,0.065f,0.065f,0.07f,wr,wr);
draw_3d_box(-0.08f,-0.06f,-0.06f,0.06f,0.06f,0.16f,sk,sk);
draw_3d_box(-0.05f,-0.04f,-0.15f,0.065f,0.065f,0.07f,wr,wr);
draw_3d_box(0.0f,-0.01f,-0.02f,0.06f,0.07f,0.24f,wd,wd);
draw_3d_box(0.0f,0.03f,-0.18f,0.065f,0.045f,0.32f,mt,mt);
draw_3d_box(0.0f,0.02f,-0.06f,0.075f,0.075f,0.10f,0xFF888888,0xFF888888);
if (flash > 0) draw_3d_box(0.0f, 0.03f, -0.38f, 0.14f, 0.14f, 0.08f, 0xFF33EEFF, 0xFF1188FF);
} else {
ScePspFVector3 pos = { 0.25f + bx, -0.16f - by + (recoil / 20.0f), -0.42f + (recoil / 6.0f) };
sceGumTranslate(&pos);
sceGumRotateY(0.08f);
sceGumRotateX(recoil / 4.0f);
unsigned int olive = 0xFF3A4F3C, dark_m = 0xFF282B2E, glove = 0xFF382C25;
draw_3d_box(0.0f, 0.02f, -0.10f, 0.13f, 0.13f, 0.68f, olive, olive);
draw_3d_box(0.0f, 0.02f, -0.45f, 0.155f, 0.155f, 0.09f, dark_m, dark_m);
draw_3d_box(0.0f, 0.02f, 0.24f, 0.145f, 0.145f, 0.08f, dark_m, dark_m);
draw_3d_box(-0.08f, 0.08f, -0.22f, 0.04f, 0.05f, 0.08f, dark_m, dark_m);
draw_3d_box(0.0f, -0.08f, -0.08f, 0.05f, 0.10f, 0.06f, wd, wd);
draw_3d_box(0.04f, -0.12f, 0.06f, 0.10f, 0.10f, 0.22f, sl, sl);
draw_3d_box(0.01f, -0.10f, -0.08f, 0.08f, 0.08f, 0.09f, glove, glove);
if (flash > 0) draw_3d_box(0.0f, 0.02f, -0.54f, 0.22f, 0.22f, 0.12f, 0xFF2299FF, 0xFF1155FF);
}
}
int check_collision(float x, float y, float z, float h_player, int gates_open) {
float r = 0.55f;
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate && gates_open) continue;
float hx = b->sx / 2.0f;
float hy = b->sy / 2.0f;
float hz = b->sz / 2.0f;
if (x + r > b->x - hx && x - r < b->x + hx &&
z + r > b->z - hz && z - r < b->z + hz &&
y > b->y - hy && y - h_player < b->y + hy) {
return 1;
}
}
return 0;
}
float get_floor_y(float x, float y, float z, float h_player) {
float r = 0.45f, max_y = -10.0f;
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate) continue;
float hx = b->sx / 2.0f;
float hz = b->sz / 2.0f;
float top = b->y + (b->sy / 2.0f);
if (x + r > b->x - hx && x - r < b->x + hx &&
z + r > b->z - hz && z - r < b->z + hz &&
y - (h_player - 0.5f) >= top - 0.15f && top > max_y) {
max_y = top;
}
}
return max_y;
}
const char* get_class_name(int i) {
if (i == 0) return "1. SCOUT (DOSTUPEN)";
if (i == 1) return "2. SOLDIER (DOSTUPEN)";
if (i == 2) return "3. PYRO (LOCKED)";
if (i == 3) return "4. DEMOMAN (LOCKED)";
if (i == 4) return "5. HEAVY (LOCKED)";
if (i == 5) return "6. ENGINEER (LOCKED)";
if (i == 6) return "7. MEDIC (LOCKED)";
if (i == 7) return "8. SNIPER (LOCKED)";
return "9. SPY (LOCKED)";
}
void txt_xy(int x, int y) {
int tx = tv_fullscreen ? ((x * 90) / 60) : x;
int ty = tv_fullscreen ? ((y * 60) / 34) : y;
pspDebugScreenSetXY(tx, ty);
}
int main() {
    unsigned int* list = (unsigned int*)memalign(16, 131072 * sizeof(unsigned int));
    pspDebugScreenInit();
    sceDisplaySetMode(0, out_w, out_h);
    sceDisplaySetFrameBuf((void*)0x44000000, BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(out_w, out_h, (void*)(BUF_WIDTH * 480 * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * 480 * 8), BUF_WIDTH);
    sceGuOffset(2048 - (out_w / 2), 2048 - (out_h / 2));
    sceGuViewport(2048, 2048, out_w, out_h);
    sceGuScissor(0, 0, out_w, out_h);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuDepthRange(65535, 0);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuFinish(); sceGuSync(0, 0);
    sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);

    Texture* tex_loading = load_texture("loading.png");
    Texture* tex_menu = load_texture("menu.png");

    int state = 0, timer = 0, top_btn = 0, modal = 0, mode_choice = 0, exit_choice = 1;
    int map_choice = 0;
    int door_choice = 0, player_team = 1, class_choice = 0, player_class = 0, jumps_left = 2;
    int hp = 125, max_hp = 125;
    int ammo_clip = 6, max_clip = 6, ammo_res = 32, max_res = 32;
    int fire_cd = 0, reload_cd = 0, flash_timer = 0, hurt_flash = 0;
    int setup_frames = 3600;
    int crouched = 0;
    int blu_intel_stolen = 0, red_intel_stolen = 0;
    int blu_score = 0, red_score = 0;
    int banner_timer = 0, banner_type = 0, win_team = 0, win_choice = 0;

    float px = 0.0f, py = 1.7f, pz = 0.0f;
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float yaw = 0.0f, pitch = 0.0f, bob = 0.0f, recoil = 0.0f;
    void* fb = (void*)0;

    SceCtrlData pad, old_pad;
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    sceCtrlReadBufferPositive(&old_pad, 1);

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pr = pad.Buttons & ~old_pad.Buttons;
        old_pad = pad;

        sceGuStart(GU_DIRECT, list);

        if (state == 0 || state == 2) {
            sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
            draw_fullscreen_texture(tex_loading);
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            txt_xy(28, 30); pspDebugScreenPrintf("Zagruzka...");
            if (state == 2) {
                txt_xy(22, 32);
                pspDebugScreenPrintf(current_map == 0 ? "Karta: ctf_turbine" : "Karta: ctf_2fort");
            }
            if (++timer > 150) { timer = 0; state = (state == 0) ? 1 : 3; }
        }
        else if (state == 1) {
            sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
            draw_fullscreen_texture(tex_menu);
            draw_rect(0, 0, SCR_WIDTH, 28, COL_PANEL); draw_rect(0, 28, SCR_WIDTH, 2, COL_BORDER);
            draw_rect(318, 4, 86, 20, (top_btn == 0 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(410, 4, 64, 20, (top_btn == 2 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(374, 244, 98, 22, (top_btn == 1 && modal == 0) ? COL_ORANGE : COL_DARKBTN);

            if (modal == 1) {
                draw_rect(236, 32, 240, 236, COL_PANEL); draw_rect(236, 32, 240, 2, COL_ORANGE);
                draw_rect(244, 64, 224, 44, (mode_choice == 0) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(244, 116, 224, 44, (mode_choice == 1) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(244, 174, 224, 34, COL_DARKBTN);
            } else if (modal == 2) {
                draw_rect(110, 84, 260, 104, COL_PANEL); draw_rect(110, 84, 260, 2, COL_ORANGE);
                draw_rect(136, 144, 90, 24, (exit_choice == 0) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(254, 144, 90, 24, (exit_choice == 1) ? COL_ORANGE : COL_DARKBTN);
            } else if (modal == 3) {
                draw_rect(80, 68, 320, 136, COL_PANEL); draw_rect(80, 68, 320, 2, COL_ORANGE);
                draw_rect(100, 112, 280, 28, COL_ORANGE);
            }

            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            txt_xy(2, 1); pspDebugScreenPrintf("TEAM FORTRESS 2");
            pspDebugScreenSetTextColor((top_btn == 0 && modal == 0) ? COL_WHITE : COL_GRAY);
            txt_xy(48, 1); pspDebugScreenPrintf("IGRAT");
            pspDebugScreenSetTextColor((top_btn == 2 && modal == 0) ? COL_WHITE : COL_GRAY);
            txt_xy(60, 1); pspDebugScreenPrintf("VYHOD");
            if (modal == 0) {
                pspDebugScreenSetTextColor(top_btn == 1 ? COL_WHITE : COL_GRAY);
                txt_xy(55, 31); pspDebugScreenPrintf("NASTROIKI");
            }

            if (modal == 0) {
                if (pr & PSP_CTRL_LEFT) top_btn = (top_btn == 2) ? 0 : 2;
                if (pr & PSP_CTRL_RIGHT) top_btn = (top_btn == 0) ? 2 : 0;
                if (pr & PSP_CTRL_DOWN) top_btn = 1;
                if (pr & PSP_CTRL_UP) top_btn = 0;
                if (pr & PSP_CTRL_CROSS) {
                    if (top_btn == 0) { mode_choice = 0; modal = 1; }
                    else if (top_btn == 1) { modal = 3; }
                    else { exit_choice = 1; modal = 2; }
                }
            } else if (modal == 1) {
                pspDebugScreenSetTextColor(COL_WHITE); txt_xy(35, 5); pspDebugScreenPrintf("VYBOR REZHIMA");
                txt_xy(36, 9); pspDebugScreenPrintf("SVOBODNAYA IGRA");
                pspDebugScreenSetTextColor(mode_choice == 0 ? COL_WHITE : COL_GRAY);
                txt_xy(36, 11); pspDebugScreenPrintf("Rezhim: Capture The Flag");
                pspDebugScreenSetTextColor(COL_WHITE); txt_xy(36, 15); pspDebugScreenPrintf("TRENIROVKA");
                pspDebugScreenSetTextColor(mode_choice == 1 ? COL_WHITE : COL_GRAY);
                txt_xy(36, 17); pspDebugScreenPrintf("Match s botami (CTF)");
                pspDebugScreenSetTextColor(COL_ORANGE);
                txt_xy(36, 23);
                pspDebugScreenPrintf(map_choice == 0 ? "KARTA: < ctf_turbine >" : "KARTA: < ctf_2fort >");
                pspDebugScreenSetTextColor(COL_GRAY); txt_xy(36, 31); pspDebugScreenPrintf("(X) START    (O) ZAKRYT");

                if (pr & PSP_CTRL_UP) mode_choice = 0;
                if (pr & PSP_CTRL_DOWN) mode_choice = 1;
                if (pr & PSP_CTRL_LEFT) map_choice = (map_choice + 1) % 2;
                if (pr & PSP_CTRL_RIGHT) map_choice = (map_choice + 1) % 2;
                if (pr & PSP_CTRL_CIRCLE) modal = 0;
                if (pr & PSP_CTRL_CROSS) {
                    current_map = map_choice;
                    build_selected_map(current_map);
                    modal = 0; timer = 0; state = 2;
                }
            } else if (modal == 2) {
                pspDebugScreenSetTextColor(COL_WHITE); txt_xy(18, 12); pspDebugScreenPrintf("VY TOCHNO HOTITE VYITI?");
                pspDebugScreenSetTextColor(exit_choice == 0 ? COL_WHITE : COL_GRAY); txt_xy(24, 19); pspDebugScreenPrintf("DA");
                pspDebugScreenSetTextColor(exit_choice == 1 ? COL_WHITE : COL_GRAY); txt_xy(41, 19); pspDebugScreenPrintf("NET");
                if (pr & PSP_CTRL_LEFT) exit_choice = 0;
                if (pr & PSP_CTRL_RIGHT) exit_choice = 1;
                if (pr & PSP_CTRL_CIRCLE) modal = 0;
                if (pr & PSP_CTRL_CROSS) { if (exit_choice == 0) break; else modal = 0; }
            } else if (modal == 3) {
                pspDebugScreenSetTextColor(COL_WHITE);
                txt_xy(23, 10); pspDebugScreenPrintf("NASTROIKI TV (5 TYULPANOV)");
                txt_xy(16, 15);
                pspDebugScreenPrintf(tv_fullscreen ? "EKRAN: < TV FULLSCREEN 720x480 >" : "EKRAN: < PSP LCD 480x272 >");
                pspDebugScreenSetTextColor(COL_GRAY);
                txt_xy(15, 19); pspDebugScreenPrintf("Dlya TV podklyuchite 5-tyulpanny kabel");
                txt_xy(19, 23); pspDebugScreenPrintf("(< / >) PEREKLYUCHIT   (O) NAZAD");
                if ((pr & PSP_CTRL_LEFT) || (pr & PSP_CTRL_RIGHT) || (pr & PSP_CTRL_CROSS)) {
                    apply_video_mode(1 - tv_fullscreen, list);
                }
                if (pr & PSP_CTRL_CIRCLE) modal = 0;
            }
        }
        else if (state == 3) {
            sceGuClearColor(0xFF16181C); sceGuClear(GU_COLOR_BUFFER_BIT);
            draw_rect(44 + door_choice * 140, 54, 112, 172, COL_ORANGE);
            draw_rect(50, 60, 100, 160, (door_choice == 0) ? 0xFFFFFFFF : 0xFF999999); draw_rect(134, 136, 8, 14, 0xFF333333);
            draw_rect(190, 60, 100, 160, (door_choice == 1) ? 0xFFFF8833 : 0xFF995522); draw_rect(274, 136, 8, 14, 0xFF222222);
            draw_rect(330, 60, 100, 160, (door_choice == 2) ? 0xFF3333FF : 0xFF222299); draw_rect(414, 136, 8, 14, 0xFF222222);
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            txt_xy(20, 3); pspDebugScreenPrintf("VYBERITE KOMANDU (DVER)");
            pspDebugScreenSetTextColor(door_choice == 0 ? COL_ORANGE : COL_GRAY); txt_xy(9, 29); pspDebugScreenPrintf("RANDOM");
            pspDebugScreenSetTextColor(door_choice == 1 ? COL_ORANGE : COL_GRAY); txt_xy(32, 29); pspDebugScreenPrintf("BLU");
            pspDebugScreenSetTextColor(door_choice == 2 ? COL_ORANGE : COL_GRAY); txt_xy(52, 29); pspDebugScreenPrintf("RED");
            pspDebugScreenSetTextColor(COL_GRAY); txt_xy(18, 32); pspDebugScreenPrintf("(< / >) VYBOR    (X) VOITI");
            if (pr & PSP_CTRL_LEFT) door_choice = (door_choice + 2) % 3;
if (pr & PSP_CTRL_RIGHT) door_choice = (door_choice + 1) % 3;
if (pr & PSP_CTRL_CROSS) { player_team = (door_choice == 0) ? ((rand() % 2) + 1) : door_choice; class_choice = 0; state = 4; }
}
else if (state == 4) {
sceGuClearColor(0xFF16181C); sceGuClear(GU_COLOR_BUFFER_BIT);
draw_rect(0, 0, SCR_WIDTH, 26, (player_team
== 1) ? COL_BLU : COL_RED);
for (int i = 0; i < 9; i++) {
short bx = 18 + i * 50;
int unlocked = (i == 0 || i == 1);
draw_rect(bx, 60, 42, 70, (i == class_choice) ? COL_WHITE : (unlocked ? COL_DARKBTN : 0xFF25282C));
if (i == class_choice) draw_rect(bx + 3, 63, 36, 64, unlocked ? COL_ORANGE : 0xFF333333);
}
draw_rect(40, 150, 400, 86, COL_PANEL); draw_rect(40, 150, 400, 2, COL_WHITE);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
txt_xy(2, 1); pspDebugScreenPrintf(player_team == 1 ? "KOMANDA: BLU | VYBOR NAEMNIKA" : "KOMANDA: RED | VYBOR NAEMNIKA");
for (int i = 0; i < 9; i++) { pspDebugScreenSetTextColor(i == class_choice ? COL_WHITE : COL_GRAY); txt_xy(5 + i * 7, 11); pspDebugScreenPrintf("%d", i + 1); }
pspDebugScreenSetTextColor(COL_WHITE); txt_xy(8, 20); pspDebugScreenPrintf("%s", get_class_name(class_choice));
if (class_choice == 0) {
pspDebugScreenSetTextColor(COL_GRAY); txt_xy(8, 23); pspDebugScreenPrintf("HP: 125 | SKOROST: 133%% | DOUBLE JUMP");
txt_xy(8, 25); pspDebugScreenPrintf("Oruzhie: Scattergun (6 / 32)");
pspDebugScreenSetTextColor(COL_WHITE); txt_xy(18, 31); pspDebugScreenPrintf("(X) IGRAT ZA SCOUT");
} else if (class_choice == 1) {
pspDebugScreenSetTextColor(COL_GRAY); txt_xy(8, 23); pspDebugScreenPrintf("HP: 200 | SKOROST: 80%% | ROCKET JUMP");
txt_xy(8, 25); pspDebugScreenPrintf("Oruzhie: Rocket Launcher (4 / 20)");
pspDebugScreenSetTextColor(COL_WHITE); txt_xy(18, 31); pspDebugScreenPrintf("(X) IGRAT ZA SOLDIER");
} else {
pspDebugScreenSetTextColor(COL_DARK); txt_xy(8, 23); pspDebugScreenPrintf("Klass budet dobavlen v sleduyushih versiyah.");
txt_xy(18, 31); pspDebugScreenPrintf("Vyberite 1. SCOUT ili 2. SOLDIER");
}
if (pr & PSP_CTRL_LEFT) class_choice = (class_choice + 8) % 9;
if (pr & PSP_CTRL_RIGHT) class_choice = (class_choice + 1) % 9;
if ((pr & PSP_CTRL_CROSS) && (class_choice == 0 || class_choice == 1)) {
player_class = class_choice;
if (player_class == 0) {
max_hp = 125; max_clip = 6; max_res = 32; jumps_left = 2;
} else {
max_hp = 200; max_clip = 4; max_res = 20; jumps_left = 1;
}
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0;
fire_cd = 0; reload_cd = 0; hurt_flash = 0;
setup_frames = 3600;
blu_intel_stolen = 0; red_intel_stolen = 0;
blu_score = 0; red_score = 0;
banner_timer = 0; win_team = 0;
for (int r = 0; r < 8; r++) (rockets + r)->active = 0;
state = 5;
}
}
else if (state == 5) {
if (win_team == 0) {
if (setup_frames > 0) setup_frames--;
int gates_open = (setup_frames == 0) ? 1 : 0;
if (pr & PSP_CTRL_DOWN) {
if (!crouched) {
crouched = 1;
py -= 0.65f;
} else {
if (!check_collision(px, py + 0.65f, pz, 1.7f, gates_open)) {
crouched = 0;
py += 0.65f;
}
}
}
float eye_h = crouched ? 1.05f : 1.7f;
int ax = (int)pad.Lx - 128, ay = (int)pad.Ly - 128;
if (abs(ax) > 18) yaw -= (float)ax / 2200.0f;
if (abs(ay) > 18) pitch -= (float)ay / 2800.0f;
if (pitch > 1.35f) pitch = 1.35f;
if (pitch < -1.35f) pitch = -1.35f;
float sp = (player_class == 0) ? 0.16f : 0.11f;
if (crouched) sp /= 2.0f;
float fx = -sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = -sinf(yaw);
float dx = vx, dz = vz;
int mv = 0;
if (pad.Buttons & PSP_CTRL_TRIANGLE) { dx += fx * sp; dz += fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CROSS)    { dx -= fx * sp; dz -= fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_SQUARE)   { dx -= rx * sp; dz -= rz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CIRCLE)   { dx += rx * sp; dz += rz * sp; mv = 1; }
vx = vx / 1.08f;
vz = vz / 1.08f;
if (fabsf(vx) < 0.002f) vx = 0.0f;
if (fabsf(vz) < 0.002f) vz = 0.0f;
if (!check_collision(px + dx, py, pz, eye_h, gates_open)) px += dx;
else if (!check_collision(px + dx, py + 0.55f, pz, eye_h, gates_open)) { px += dx; py += 0.45f; }
else vx = 0.0f;
if (!check_collision(px, py, pz + dz, eye_h, gates_open)) pz += dz;
else if (!check_collision(px, py + 0.55f, pz + dz, eye_h, gates_open)) { pz += dz; py += 0.45f; }
else vz = 0.0f;
int max_j = (player_class == 0) ? 2 : 1;
if ((pr & PSP_CTRL_UP) && jumps_left > 0) {
vy = 0.22f;
jumps_left--;
}
py += vy;
vy -= 0.012f;
float fl = get_floor_y(px, py, pz, eye_h);
if (py - eye_h <= fl) {
if (vy < -0.34f) {
int fall_dmg = (int)((-vy - 0.34f) * 260.0f);
hp -= fall_dmg;
hurt_flash = 12;
}
py = fl + eye_h;
vy = 0.0f;
jumps_left = max_j;
vx = vx / 1.4f;
vz = vz / 1.4f;
}
if (mv && vy == 0.0f) bob += 0.25f;
if (fire_cd > 0) fire_cd--;
if (flash_timer > 0) flash_timer--;
if (hurt_flash > 0) hurt_flash--;
if (banner_timer > 0) banner_timer--;
if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
if ((pr & PSP_CTRL_RTRIGGER) && fire_cd == 0 && reload_cd == 0 && ammo_clip > 0) {
ammo_clip--;
flash_timer = 4;
recoil = 1.0f;
if (player_class == 0) {
fire_cd = 28;
} else {
fire_cd = 42;
for (int r = 0; r < 8; r++) {
Rocket* rk = rockets + r;
if (!rk->active) {
float cp_cos = cosf(pitch);
rk->vx = -sinf(yaw) * cp_cos * 0.65f;
rk->vy = sinf(pitch) * 0.65f;
rk->vz = -cosf(yaw) * cp_cos * 0.65f;
rk->x = px + rk->vx * 0.8f;
rk->y = py - 0.12f + rk->vy * 0.8f;
rk->z = pz + rk->vz * 0.8f;
rk->active = 1;
break;
}
}
}
if (ammo_clip == 0 && ammo_res > 0) reload_cd = 50;
}
for (int r = 0; r < 8; r++) {
Rocket* rk = rockets + r;
if (!rk->active) continue;
rk->x += rk->vx;
rk->y += rk->vy;
rk->z += rk->vz;
int hit = 0;
if (rk->y <= -0.95f || rk->y >= 10.0f) hit = 1;
if (check_collision(rk->x, rk->y + 0.2f, rk->z, 0.4f, gates_open)) hit = 1;
if (hit) {
rk->active = 0;
float dx_p = px - rk->x;
float dy_p = (py - (eye_h / 2.0f)) - rk->y;
float dz_p = pz - rk->z;
float dist = sqrtf(dx_p * dx_p + dy_p * dy_p + dz_p * dz_p);
if (dist < 4.5f) {
float force = (4.5f - dist) / 4.5f;
if (dist < 0.1f) dist = 0.1f;
float mult = (vy != 0.0f || crouched) ? 0.44f : 0.30f;
vx += (dx_p / dist) * force * mult;
vz += (dz_p / dist) * force * mult;
vy += (0.28f + (dy_p / dist) * 0.18f) * force * (crouched ? 1.25f : 1.0f);
int self_dmg = (int)(force * 46.0f);
if (self_dmg < 15) self_dmg = 15;
hp -= self_dmg;
hurt_flash = 10;
}
}
}
if (hp <= 0) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
crouched = 0;
if (player_team == 1) red_intel_stolen = 0;
else blu_intel_stolen = 0;
}
if ((pr & PSP_CTRL_LTRIGGER) && ammo_clip < max_clip && ammo_res > 0 && reload_cd == 0) {
reload_cd = 50;
}
if (reload_cd > 0) {
reload_cd--;
if (reload_cd == 0) {
int need = max_clip - ammo_clip;
if (ammo_res < need) need = ammo_res;
ammo_clip += need;
ammo_res -= need;
}
}
for (int i = 0; i < 6; i++) {
AmmoBox* ab = ammo_boxes + i;
if (ab->timer > 0) {
ab->timer--;
} else {
if (fabsf(px - ab->x) < 1.3f && fabsf(pz - ab->z) < 1.3f && fabsf((py - eye_h + 0.4f) - ab->y) < 1.5f) {
if (ammo_res < max_res || ammo_clip < max_clip) {
ammo_res = max_res;
ab->timer = 300;
}
}
}
}
if (player_team == 1) {
if (!red_intel_stolen && fabsf(px - intel_red_x) < 2.2f && fabsf(pz - intel_red_z) < 2.2f) {
red_intel_stolen = 1;
banner_type = 1; banner_timer = 210;
}
if (red_intel_stolen && fabsf(px - intel_blu_x) < 2.5f && fabsf(pz - intel_blu_z) < 2.5f) {
red_intel_stolen = 0; blu_score++;
banner_type = 2; banner_timer = 210;
if (blu_score >= 3) { win_team = 1; win_choice = 0; }
}
} else {
if (!blu_intel_stolen && fabsf(px - intel_blu_x) < 2.2f && fabsf(pz - intel_blu_z) < 2.2f) {
blu_intel_stolen = 1;
banner_type = 1; banner_timer = 210;
}
if (blu_intel_stolen && fabsf(px - intel_red_x) < 2.5f && fabsf(pz - intel_red_z) < 2.5f) {
blu_intel_stolen = 0; red_score++;
banner_type = 2; banner_timer = 210;
if (red_score >= 3) { win_team = 2; win_choice = 0; }
}
}
if (pr & PSP_CTRL_SELECT) state = 1;
}
int gates_open = (setup_frames == 0) ? 1 : 0;
sceGuClearColor(current_map == 0 ? 0xFF282B30 : 0xFFD6B594);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
sceGuEnable(GU_CLIP_PLANES);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(72.0f, 16.0f / 9.0f, 0.15f, 350.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-pitch); sceGumRotateY(-yaw);
ScePspFVector3 cp = { -px, -py, -pz };
sceGumTranslate(&cp);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate) continue;
draw_subdivided_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
if (!blu_intel_stolen) draw_intel_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1);
if (!red_intel_stolen) draw_intel_briefcase(intel_red_x, intel_red_y, intel_red_z, 2);
for (int i = 0; i < 6; i++) {
AmmoBox* ab = ammo_boxes + i;
if (ab->timer == 0) {
draw_3d_box(ab->x, ab->y, ab->z, 0.8f, 0.6f, 0.8f, 0xFF33CC55, 0xFF227733);
draw_3d_box(ab->x, ab->y + 0.32f, ab->z, 0.5f, 0.08f, 0.2f, 0xFF33EEFF, 0xFF22AAFF);
}
}
for (int r = 0; r < 8; r++) {
Rocket* rk = rockets + r;
if (rk->active) {
draw_3d_box(rk->x, rk->y, rk->z, 0.25f, 0.25f, 0.25f, 0xFF33AAFF, 0xFF2244FF);
}
}
if (!gates_open) {
sceGuEnable(GU_BLEND);
sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate) draw_3d_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
sceGuDisable(GU_BLEND);
}
sceGuClear(GU_DEPTH_BUFFER_BIT);
draw_viewmodel(player_class, player_team, bob, recoil, flash_timer);
if (hurt_flash > 0) {
draw_rect(0, 0, SCR_WIDTH, 10, 0x881111EE);
draw_rect(0, SCR_HEIGHT - 10, SCR_WIDTH, 10, 0x881111EE);
}
draw_rect(164, 4, 42, 18, COL_BLU);
draw_rect(206, 4, 68, 18, COL_PANEL);
draw_rect(274, 4, 42, 18, COL_RED);
draw_rect(206, 4, 68, 2, gates_open ? 0xFF33CC55 : COL_ORANGE);
draw_rect(10, 224, 92, 38, COL_PANEL);
draw_rect(10, 224, 92, 3, (player_team == 1) ? COL_BLU : COL_RED);
draw_rect(108, 224, 108, 38, COL_PANEL);
draw_rect(108, 224, 108, 3, COL_ORANGE);
if (red_intel_stolen || blu_intel_stolen) {
draw_rect(226, 238, 244, 24, COL_PANEL);
draw_rect(226, 238, 244, 2, (player_team == 1) ? COL_RED : COL_BLU);
}
if (banner_timer > 0) {
draw_rect(80, 194, 320, 22, COL_PANEL);
draw_rect(80, 194, 320, 2, COL_ORANGE);
}
if (win_team > 0) {
draw_rect(110, 74, 260, 120, COL_PANEL);
draw_rect(110, 74, 260, 3, (win_team == 1) ? COL_BLU : COL_RED);
draw_rect(132, 150, 100, 24, (win_choice == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(248, 150, 100, 24, (win_choice == 1) ? COL_ORANGE : COL_DARKBTN);
}
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0);
pspDebugScreenSetTextColor(COL_WHITE);
txt_xy(24, 1); pspDebugScreenPrintf("BLU:%d", blu_score);
txt_xy(40, 1); pspDebugScreenPrintf("RED:%d", red_score);
int sec_left = (setup_frames + 59) / 60;
pspDebugScreenSetTextColor(gates_open ? 0xFF33FF66 : COL_WHITE);
txt_xy(31, 1);
pspDebugScreenPrintf("%02d:%02d", sec_left / 60, sec_left % 60);
pspDebugScreenSetTextColor(COL_WHITE);
txt_xy(33, 16); pspDebugScreenPrintf("+");
txt_xy(3, 29); pspDebugScreenPrintf(player_class == 0 ? "SCOUT" : "SOLDIER");
pspDebugScreenSetTextColor(hp < 50 ? 0xFF3333FF : COL_WHITE);
txt_xy(3, 31); pspDebugScreenPrintf("HP: %d", hp);
pspDebugScreenSetTextColor(COL_WHITE);
txt_xy(17, 29); pspDebugScreenPrintf("AMMO");
if (reload_cd > 0) {
pspDebugScreenSetTextColor(COL_ORANGE);
txt_xy(17, 31); pspDebugScreenPrintf("RELOAD...");
} else {
txt_xy(17, 31); pspDebugScreenPrintf("%d / %d", ammo_clip, ammo_res);
}
if (crouched) {
pspDebugScreenSetTextColor(COL_GRAY);
txt_xy(2, 26); pspDebugScreenPrintf("[CROUCH]");
}
if (red_intel_stolen || blu_intel_stolen) {
pspDebugScreenSetTextColor(COL_ORANGE);
txt_xy(33, 31);
pspDebugScreenPrintf("INTEL U VAS! NESITE NA BAZU!");
}
if (banner_timer > 0) {
pspDebugScreenSetTextColor(COL_WHITE);
txt_xy(13, 25);
if (banner_type == 1) pspDebugScreenPrintf("MY ZAHVATILI VRAZHESKIE RAZVEDDANNYE!");
else pspDebugScreenPrintf("RAZVEDDANNYE DOSTAVLENY! +1 BALL KOMANDE!");
}
if (!gates_open && win_team == 0) {
pspDebugScreenSetTextColor(COL_ORANGE);
txt_xy(27, 4);
pspDebugScreenPrintf("SPAWN LOCKED");
}
if (win_team > 0) {
pspDebugScreenSetTextColor(COL_WHITE);
txt_xy(23, 11);
pspDebugScreenPrintf(win_team == 1 ? "POBEDA KOMANDY BLU! (3:0)" : "POBEDA KOMANDY RED! (3:0)");
pspDebugScreenSetTextColor(COL_GRAY);
txt_xy(22, 13);
pspDebugScreenPrintf("MATCH ZAVERSHEN!");
pspDebugScreenSetTextColor(win_choice == 0 ? COL_WHITE : COL_GRAY);
txt_xy(21, 20); pspDebugScreenPrintf("ZANOVO");
pspDebugScreenSetTextColor(win_choice == 1 ? COL_WHITE : COL_GRAY);
txt_xy(38, 20); pspDebugScreenPrintf("V MENU");
if (pr & PSP_CTRL_LEFT) win_choice = 0;
if (pr & PSP_CTRL_RIGHT) win_choice = 1;
if (pr & PSP_CTRL_CROSS) {
if (win_choice == 0) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0;
setup_frames = 3600;
blu_intel_stolen = 0; red_intel_stolen = 0;
blu_score = 0; red_score = 0;
banner_timer = 0; win_team = 0;
} else {
state = 1;
}
}
}
}
sceDisplayWaitVblankStart();
fb = sceGuSwapBuffers();
}
sceGuTerm();
sceKernelExitGame();
return 0;
}
