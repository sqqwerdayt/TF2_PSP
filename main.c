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
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int is_gate; } MapBox;
typedef struct { float x, y, z; int timer; } AmmoBox;

MapBox* map_boxes = NULL;
int map_count = 0;
AmmoBox* ammo_boxes = NULL;

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate) {
    if (map_count >= 90 || !map_boxes) return;
    MapBox* b = map_boxes + map_count;
    b->x = x; b->y = y; b->z = z;
    b->sx = sx; b->sy = sy; b->sz = sz;
    b->ct = ct; b->cs = cs;
    b->is_gate = gate;
    map_count++;
}

void set_ammo(int i, float x, float z) {
    AmmoBox* a = ammo_boxes + i;
    a->x = x; a->y = 0.35f; a->z = z; a->timer = 0;
}

void build_turbine_map() {
    map_boxes = (MapBox*)malloc(90 * sizeof(MapBox));
    ammo_boxes = (AmmoBox*)malloc(6 * sizeof(AmmoBox));
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_c = 0xCC22AAFF;

    // 1. Center Turbine Room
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

    // 2. BLU Base & Spawn Room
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

    // BLU Intel Room & Capture Zone Pad
    add_box(8.0f, 4.0f, -31.0f, 12, 8, 1, w_blu, w_blu, 0);
    add_box(8.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(8.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);

    // 3. RED Base & Spawn Room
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

    // RED Intel Room & Capture Zone Pad
    add_box(-8.0f, 4.0f, 31.0f, 12, 8, 1, w_red, w_red, 0);
    add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);

    set_ammo(0, -11.5f, 12.5f);
    set_ammo(1, 11.5f, -12.5f);
    set_ammo(2, 0.0f, -22.0f);
    set_ammo(3, 0.0f, 22.0f);
    set_ammo(4, 5.5f, -38.0f);
    set_ammo(5, -5.5f, 38.0f);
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
    sceGuTexFlush();
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 512, 256, 512, (void*)((unsigned int)tex->data | 0x40000000));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    float mu = (float)tex->width / 512.0f, mv = (float)tex->height / 256.0f;
    for (int x = 0; x < SCR_WIDTH; x += 64) {
        int w = (x + 64 > SCR_WIDTH) ? (SCR_WIDTH - x) : 64;
        TexVertex* v = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
        v->u = ((float)x / SCR_WIDTH) * mu; v->v = 0.0f; v->x = x; v->y = 0; v->z = 0;
        (v + 1)->u = ((float)(x + w) / SCR_WIDTH) * mu; (v + 1)->v = mv; (v + 1)->x = x + w; (v + 1)->y = SCR_HEIGHT; (v + 1)->z = 0;
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    }
}

void draw_rect(short x, short y, short w, short h, unsigned int color) {
    sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST); sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
    v->color = color; v->x = x; v->y = y; v->z = 0;
    (v + 1)->color = color; (v + 1)->x = x + w; (v + 1)->y = y + h; (v + 1)->z = 0;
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
    int nx = (sx > 8.0f) ? (int)(sx / 6.0f) + 1 : 1;
    int nz = (sz > 8.0f) ? (int)(sz / 6.0f) + 1 : 1;
    if (nx == 1 && nz == 1) {
        draw_3d_box(cx, cy, cz, sx, sy, sz, ct, cs);
        return;
    }
    float step_x = sx / (float)nx;
    float step_z = sz / (float)nz;
    float start_x = cx - (sx / 2.0f) + (step_x / 2.0f);
    float start_z = cz - (sz / 2.0f) + (step_z / 2.0f);
    for (int ix = 0; ix < nx; ix++) {
        for (int iz = 0; iz < nz; iz++) {

draw_3d_box(start_x + ix * step_x, cy, start_z + iz * step_z, step_x, sy, step_z, ct, cs);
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
void draw_scout_viewmodel(int team, float bob_time, float recoil, int flash) {
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
ScePspFVector3 pos = { 0.24f + cosf(bob_time)0.015f, -0.22f - fabsf(sinf(bob_time))0.015f + recoil0.04f, -0.45f + recoil0.12f };
sceGumTranslate(&pos);
sceGumRotateY(0.12f);
sceGumRotateX(recoil * 0.35f);
unsigned int sl = (team == 1) ? COL_BLU : COL_RED, sk = 0xFF8CB4E0, wr = 0xFFE5E5E5, wd = 0xFF2B4C7E, mt = 0xFF454545;
draw_3d_box(0.06f,-0.06f,0.22f,0.08f,0.08f,0.18f,sl,sl);
draw_3d_box(0.05f,-0.05f,0.08f,0.06f,0.06f,0.14f,sk,sk);
draw_3d_box(0.04f,-0.04f,0.00f,0.065f,0.065f,0.07f,wr,wr);
draw_3d_box(-0.08f,-0.06f,-0.06f,0.06f,0.06f,0.16f,sk,sk);
draw_3d_box(-0.05f,-0.04f,-0.15f,0.065f,0.065f,0.07f,wr,wr);
draw_3d_box(0.0f,-0.01f,-0.02f,0.06f,0.07f,0.24f,wd,wd);
draw_3d_box(0.0f,0.03f,-0.18f,0.065f,0.045f,0.32f,mt,mt);
draw_3d_box(0.0f,0.02f,-0.06f,0.075f,0.075f,0.10f,0xFF888888,0xFF888888);
if (flash > 0) {
draw_3d_box(0.0f, 0.03f, -0.38f, 0.14f, 0.14f, 0.08f, 0xFF33EEFF, 0xFF1188FF);
}
}
int check_collision(float x, float y, float z, int gates_open) {
float r = 0.55f;
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate && gates_open) continue;
float hx = b->sx / 2.0f;
float hy = b->sy / 2.0f;
float hz = b->sz / 2.0f;
if (x + r > b->x - hx && x - r < b->x + hx &&
z + r > b->z - hz && z - r < b->z + hz &&
y > b->y - hy && y - 1.6f < b->y + hy) {
return 1;
}
}
return 0;
}
float get_floor_y(float x, float y, float z) {
float r = 0.45f, max_y = -10.0f;
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate) continue;
float hx = b->sx / 2.0f;
float hz = b->sz / 2.0f;
float top = b->y + (b->sy / 2.0f);
if (x + r > b->x - hx && x - r < b->x + hx &&
z + r > b->z - hz && z - r < b->z + hz &&
y - 1.2f >= top - 0.1f && top > max_y) {
max_y = top;
}
}
return max_y;
}
const char* get_class_name(int i) {
if (i == 0) return "1. SCOUT (DOSTUPEN)";
if (i == 1) return "2. SOLDIER (LOCKED)";
if (i == 2) return "3. PYRO (LOCKED)";
if (i == 3) return "4. DEMOMAN (LOCKED)";
if (i == 4) return "5. HEAVY (LOCKED)";
if (i == 5) return "6. ENGINEER (LOCKED)";
if (i == 6) return "7. MEDIC (LOCKED)";
if (i == 7) return "8. SNIPER (LOCKED)";
return "9. SPY (LOCKED)";
}
int main() {
unsigned int* list = (unsigned int*)memalign(16, 65536 * sizeof(unsigned int));
pspDebugScreenInit();
sceDisplaySetMode(0, SCR_WIDTH, SCR_HEIGHT);
sceDisplaySetFrameBuf((void*)0x44000000, BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
sceGuInit();
sceGuStart(GU_DIRECT, list);
sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
sceGuEnable(GU_SCISSOR_TEST);
sceGuEnable(GU_CLIP_PLANES);
sceGuDepthRange(65535, 0);
sceGuDepthFunc(GU_GEQUAL);
sceGuFinish(); sceGuSync(0, 0);
sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);
Texture* tex_loading = load_texture("loading.png");
Texture* tex_menu = load_texture("menu.png");
build_turbine_map();
int state = 0, timer = 0, top_btn = 0, modal = 0, mode_choice = 0, exit_choice = 1;
int door_choice = 0, player_team = 1, class_choice = 0, jumps_left = 2;
int ammo_clip = 6, ammo_res = 32, fire_cd = 0, reload_cd = 0, flash_timer = 0;
int setup_frames = 3600;
// CTF Intel & Score State
int blu_intel_stolen = 0;
int red_intel_stolen = 0;
int blu_score = 0;
int red_score = 0;
int banner_timer = 0;
int banner_type = 0; // 1 = Stole enemy intel, 2 = Captured point
int win_team = 0;    // 1 = BLU won, 2 = RED won
int win_choice = 0;  // 0 = Replay, 1 = Menu
float px = 0.0f, py = 1.7f, pz = 0.0f, vy = 0.0f, yaw = 0.0f, pitch = 0.0f, bob = 0.0f, recoil = 0.0f;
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
pspDebugScreenSetXY(28, 30); pspDebugScreenPrintf("Zagruzka...");
if (state == 2) { pspDebugScreenSetXY(22, 32); pspDebugScreenPrintf("Karta: ctf_turbine"); }
if (++timer > 150) { timer = 0; state = (state == 0) ? 1 : 3; }
}
else if (state == 1) {
sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
draw_fullscreen_texture(tex_menu);
draw_rect(0, 0, SCR_WIDTH, 28, COL_PANEL); draw_rect(0, 28, SCR_WIDTH, 2, COL_BORDER);
draw_rect(310, 4, 96, 20, (top_btn == 0 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(412, 4, 62, 20, (top_btn == 1 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
if (modal == 1) {
draw_rect(236, 32, 240, 236, COL_PANEL); draw_rect(236, 32, 240, 2, COL_ORANGE);
draw_rect(244, 64, 224, 44, (mode_choice == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(244, 116, 224, 44, (mode_choice == 1) ? COL_ORANGE : COL_DARKBTN);
} else if (modal == 2) {
draw_rect(110, 84, 260, 104, COL_PANEL); draw_rect(110, 84, 260, 2, COL_ORANGE);
draw_rect(136, 144, 90, 24, (exit_choice == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(254, 144, 90, 24, (exit_choice == 1) ? COL_ORANGE : COL_DARKBTN);
}
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(2, 1); pspDebugScreenPrintf("TEAM FORTRESS 2");
pspDebugScreenSetTextColor((top_btn == 0 && modal == 0) ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(46, 1); pspDebugScreenPrintf("IGRAT");
pspDebugScreenSetTextColor((top_btn == 1 && modal == 0) ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(60, 1); pspDebugScreenPrintf("VYHOD");
if (modal == 0) {
if (pr & PSP_CTRL_LEFT) top_btn = 0;
if (pr & PSP_CTRL_RIGHT) top_btn = 1;
if (pr & PSP_CTRL_CROSS) { if (top_btn == 0) { mode_choice = 0; modal = 1; } else { exit_choice = 1; modal = 2; } }
} else if (modal == 1) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(35, 5); pspDebugScreenPrintf("VYBOR REZHIMA");
pspDebugScreenSetXY(36, 9); pspDebugScreenPrintf("SVOBODNAYA IGRA");
pspDebugScreenSetTextColor(mode_choice == 0 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(36, 11); pspDebugScreenPrintf("Karta: ctf_turbine (CTF)");
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(36, 15); pspDebugScreenPrintf("TRENIROVKA");
pspDebugScreenSetTextColor(mode_choice == 1 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(36, 17); pspDebugScreenPrintf("Match s botami (Turbine)");
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(36, 31); pspDebugScreenPrintf("(X) START    (O) ZAKRYT");
if (pr & PSP_CTRL_UP) mode_choice = 0;
if (pr & PSP_CTRL_DOWN) mode_choice = 1;
if (pr & PSP_CTRL_CIRCLE) modal = 0;
if (pr & PSP_CTRL_CROSS) { modal = 0; timer = 0; state = 2; }
} else if (modal == 2) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(18, 12); pspDebugScreenPrintf("VY TOCHNO HOTITE VYITI?");
pspDebugScreenSetTextColor(exit_choice == 0 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(24, 19); pspDebugScreenPrintf("DA");
pspDebugScreenSetTextColor(exit_choice == 1 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(41, 19); pspDebugScreenPrintf("NET");
if (pr & PSP_CTRL_LEFT) exit_choice = 0;
if (pr & PSP_CTRL_RIGHT) exit_choice = 1;
if (pr & PSP_CTRL_CIRCLE) modal = 0;
if (pr & PSP_CTRL_CROSS) { if (exit_choice == 0) break; else modal = 0; }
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
pspDebugScreenSetXY(20, 3); pspDebugScreenPrintf("VYBERITE KOMANDU (DVER)");
pspDebugScreenSetTextColor(door_choice == 0 ? COL_ORANGE : COL_GRAY); pspDebugScreenSetXY(9, 29); pspDebugScreenPrintf("RANDOM");
pspDebugScreenSetTextColor(door_choice == 1 ? COL_ORANGE : COL_GRAY); pspDebugScreenSetXY(32, 29); pspDebugScreenPrintf("BLU");
pspDebugScreenSetTextColor(door_choice == 2 ? COL_ORANGE : COL_GRAY); pspDebugScreenSetXY(52, 29); pspDebugScreenPrintf("RED");
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(18, 32); pspDebugScreenPrintf("(< / >) VYBOR    (X) VOITI");
if (pr & PSP_CTRL_LEFT) door_choice = (door_choice + 2) % 3;
if (pr & PSP_CTRL_RIGHT) door_choice = (door_choice + 1) % 3;
if (pr & PSP_CTRL_CROSS) { player_team = (door_choice == 0) ? ((rand() % 2) + 1) : door_choice; class_choice = 0; state = 4; }
}
else if (state == 4) {
sceGuClearColor(0xFF16181C); sceGuClear(GU_COLOR_BUFFER_BIT);
draw_rect(0, 0, SCR_WIDTH, 26, (player_team == 1) ? COL_BLU : COL_RED);
for (int i = 0; i < 9; i++) {
short bx = 18 + i * 50;
draw_rect(bx, 60, 42, 70, (i == class_choice) ? COL_WHITE : ((i == 0) ? COL_DARKBTN : 0xFF25282C));
if (i == class_choice) draw_rect(bx + 3, 63, 36, 64, (i == 0) ? COL_ORANGE : 0xFF333333);
}
draw_rect(40, 150, 400, 86, COL_PANEL); draw_rect(40, 150, 400, 2, COL_WHITE);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(2, 1); pspDebugScreenPrintf(player_team == 1 ? "KOMANDA: BLU | VYBOR NAEMNIKA" : "KOMANDA: RED | VYBOR NAEMNIKA");
for (int i = 0; i < 9; i++) { pspDebugScreenSetTextColor(i == class_choice ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(5 + i * 7, 11); pspDebugScreenPrintf("%d", i + 1); }
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(8, 20); pspDebugScreenPrintf("%s", get_class_name(class_choice));
if (class_choice == 0) {
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(8, 23); pspDebugScreenPrintf("HP: 125 | SKOROST: 133%% | DOUBLE JUMP");
pspDebugScreenSetXY(8, 25); pspDebugScreenPrintf("Oruzhie: Scattergun (6 / 32)");
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("(X) IGRAT ZA SCOUT");
} else {
pspDebugScreenSetTextColor(COL_DARK); pspDebugScreenSetXY(8, 23); pspDebugScreenPrintf("Klass budet dobavlen v sleduyushih versiyah.");
pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("Vyberite 1. SCOUT");
}
if (pr & PSP_CTRL_LEFT) class_choice = (class_choice + 8) % 9;
if (pr & PSP_CTRL_RIGHT) class_choice = (class_choice + 1) % 9;
if ((pr & PSP_CTRL_CROSS) && class_choice == 0) {
px = (player_team == 1) ? -10.5f : 10.5f;
pz = (player_team == 1) ? -28.0f : 28.0f;
py = 1.7f; vy = 0.0f;
yaw = (player_team == 1) ? -1.5708f : 1.5708f;
pitch = 0.0f; jumps_left = 2;
ammo_clip = 6; ammo_res = 32; fire_cd = 0; reload_cd = 0;
setup_frames = 3600;
blu_intel_stolen = 0; red_intel_stolen = 0;
blu_score = 0; red_score = 0;
banner_timer = 0; win_team = 0;
state = 5;
}
}
else if (state == 5) {
if (win_team == 0) {
if (setup_frames > 0) setup_frames--;
int gates_open = (setup_frames == 0) ? 1 : 0;
int ax = (int)pad.Lx - 128, ay = (int)pad.Ly - 128;
if (abs(ax) > 18) yaw -= (float)ax * 0.00045f;
if (abs(ay) > 18) pitch -= (float)ay * 0.00035f;
if (pitch > 1.2f) pitch = 1.2f;
if (pitch < -1.2f) pitch = -1.2f;
float sp = 0.16f, fx = -sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = -sinf(yaw);
float dx = 0.0f, dz = 0.0f;
int mv = 0;
if (pad.Buttons & PSP_CTRL_TRIANGLE) { dx += fx * sp; dz += fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CROSS)    { dx -= fx * sp; dz -= fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_SQUARE)   { dx -= rx * sp; dz -= rz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CIRCLE)   { dx += rx * sp; dz += rz * sp; mv = 1; }
if (!check_collision(px + dx, py, pz, gates_open)) px += dx;
else if (!check_collision(px + dx, py + 0.55f, pz, gates_open)) { px += dx; py += 0.45f; }
if (!check_collision(px, py, pz + dz, gates_open)) pz += dz;
else if (!check_collision(px, py + 0.55f, pz + dz, gates_open)) { pz += dz; py += 0.45f; }
if ((pr & PSP_CTRL_UP) && jumps_left > 0) { vy = 0.22f; jumps_left--; }
py += vy; vy -= 0.012f;
float fl = get_floor_y(px, py, pz);
if (py - 1.7f <= fl) {
py = fl + 1.7f;
vy = 0.0f;
jumps_left = 2;
}
if (mv && vy == 0.0f) bob += 0.25f;
if (fire_cd > 0) fire_cd--;
if (flash_timer > 0) flash_timer--;
if (banner_timer > 0) banner_timer--;
if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
if ((pr & PSP_CTRL_RTRIGGER) && fire_cd == 0 && reload_cd == 0 && ammo_clip > 0) {
ammo_clip--;
fire_cd = 28;
flash_timer = 4;
recoil = 1.0f;
if (ammo_clip == 0 && ammo_res > 0) reload_cd = 45;
}
if ((pr & PSP_CTRL_LTRIGGER) && ammo_clip < 6 && ammo_res > 0 && reload_cd == 0) {
reload_cd = 45;
}
if (reload_cd > 0) {
reload_cd--;
if (reload_cd == 0) {
int need = 6 - ammo_clip;
if (ammo_res < need) need = ammo_res;
ammo_clip += need;
ammo_res -= need;
}
}
// Ammo Boxes Pickup
for (int i = 0; i < 6; i++) {
AmmoBox* ab = ammo_boxes + i;
if (ab->timer > 0) {
ab->timer--;
} else {
if (fabsf(px - ab->x) < 1.3f && fabsf(pz - ab->z) < 1.3f && fabsf((py - 1.3f) - ab->y) < 1.5f) {
if (ammo_res < 32 || ammo_clip < 6) {
ammo_res = 32;
ab->timer = 300;
}
}
}
}
// CTF Intel Steal & Capture Logic
// BLU Intel Desk is at (8.0f, -38.0f), RED Intel Desk is at (-8.0f, 38.0f)
if (player_team == 1) {
// BLU Player steals RED Intel
if (!red_intel_stolen && fabsf(px - (-8.0f)) < 2.2f && fabsf(pz - 38.0f) < 2.2f) {
red_intel_stolen = 1;
banner_type = 1;
banner_timer = 210;
}
// BLU Player captures RED Intel on BLU Desk
if (red_intel_stolen && fabsf(px - 8.0f) < 2.5f && fabsf(pz - (-38.0f)) < 2.5f) {
red_intel_stolen = 0;
blu_score++;
banner_type = 2;
banner_timer = 210;
if (blu_score >= 3) { win_team = 1; win_choice = 0; }
}
} else {
// RED Player steals BLU Intel
if (!blu_intel_stolen && fabsf(px - 8.0f) < 2.2f && fabsf(pz - (-38.0f)) < 2.2f) {
blu_intel_stolen = 1;
banner_type = 1;
banner_timer = 210;
}
// RED Player captures BLU Intel on RED Desk
if (blu_intel_stolen && fabsf(px - (-8.0f)) < 2.5f && fabsf(pz - 38.0f) < 2.5f) {
blu_intel_stolen = 0;
red_score++;
banner_type = 2;
banner_timer = 210;
if (red_score >= 3) { win_team = 2; win_choice = 0; }
}
}
if (pr & PSP_CTRL_SELECT) state = 1;
}
int gates_open = (setup_frames == 0) ? 1 : 0;
sceGuClearColor(0xFF282B30); sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
sceGuEnable(GU_CLIP_PLANES);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(65.0f, 16.0f / 9.0f, 0.35f, 300.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-pitch); sceGumRotateY(-yaw);
ScePspFVector3 cp = { -px, -py, -pz }; sceGumTranslate(&cp);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->is_gate) continue;
draw_subdivided_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
// Render BLU & RED Briefcases on desks if not currently stolen
if (!blu_intel_stolen) draw_intel_briefcase(8.0f, 1.18f, -38.0f, 1);
if (!red_intel_stolen) draw_intel_briefcase(-8.0f, 1.18f, 38.0f, 2);
for (int i = 0; i < 6; i++) {
AmmoBox* ab = ammo_boxes + i;
if (ab->timer == 0) {
draw_3d_box(ab->x, ab->y, ab->z, 0.8f, 0.6f, 0.8f, 0xFF33CC55, 0xFF227733);
draw_3d_box(ab->x, ab->y + 0.32f, ab->z, 0.5f, 0.08f, 0.2f, 0xFF33EEFF, 0xFF22AAFF);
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
draw_scout_viewmodel(player_team, bob, recoil, flash_timer);
// Top-Center Timer & CTF Scoreboard (BLU 0 : 0 RED)
draw_rect(164, 4, 42, 18, COL_BLU);
draw_rect(206, 4, 68, 18, COL_PANEL);
draw_rect(274, 4, 42, 18, COL_RED);
draw_rect(206, 4, 68, 2, gates_open ? 0xFF33CC55 : COL_ORANGE);
// Bottom-Left HUD: HP & Ammo
draw_rect(10, 224, 92, 38, COL_PANEL);
draw_rect(10, 224, 92, 3, (player_team == 1) ? COL_BLU : COL_RED);
draw_rect(108, 224, 108, 38, COL_PANEL);
draw_rect(108, 224, 108, 3, COL_ORANGE);
// Bottom-Center Intel Status & Banner Notification
if (red_intel_stolen || blu_intel_stolen) {
draw_rect(226, 238, 244, 24, COL_PANEL);
draw_rect(226, 238, 244, 2, (player_team == 1) ? COL_RED : COL_BLU);
}
if (banner_timer > 0) {
draw_rect(80, 194, 320, 22, COL_PANEL);
draw_rect(80, 194, 320, 2, COL_ORANGE);
}
// Match End Screen (when score reaches 3)
if (win_team > 0) {
draw_rect(110, 74, 260, 120, COL_PANEL);
draw_rect(110, 74, 260, 3, (win_team == 1) ? COL_BLU : COL_RED);
draw_rect(132, 150, 100, 24, (win_choice == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(248, 150, 100, 24, (win_choice == 1) ? COL_ORANGE : COL_DARKBTN);
}
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0);
// Top Score & Timer Text
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(24, 1); pspDebugScreenPrintf("BLU:%d", blu_score);
pspDebugScreenSetXY(40, 1); pspDebugScreenPrintf("RED:%d", red_score);
int sec_left = (setup_frames + 59) / 60;
pspDebugScreenSetTextColor(gates_open ? 0xFF33FF66 : COL_WHITE);
pspDebugScreenSetXY(31, 1);
pspDebugScreenPrintf("%02d:%02d", sec_left / 60, sec_left % 60);
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("+");
pspDebugScreenSetXY(3, 29); pspDebugScreenPrintf("SCOUT");
pspDebugScreenSetXY(3, 31); pspDebugScreenPrintf("HP: 125");
pspDebugScreenSetXY(17, 29); pspDebugScreenPrintf("AMMO");
if (reload_cd > 0) {
pspDebugScreenSetTextColor(COL_ORANGE);
pspDebugScreenSetXY(17, 31); pspDebugScreenPrintf("RELOAD...");
} else {
pspDebugScreenSetXY(17, 31); pspDebugScreenPrintf("%d / %d", ammo_clip, ammo_res);
}
if (red_intel_stolen || blu_intel_stolen) {
pspDebugScreenSetTextColor(COL_ORANGE);
pspDebugScreenSetXY(33, 31);
pspDebugScreenPrintf("INTEL U VAS! NESITE NA BAZU!");
}
if (banner_timer > 0) {
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(13, 25);
if (banner_type == 1) pspDebugScreenPrintf("MY ZAHVATILI VRAZHESKIE RAZVEDDANNYE!");
else pspDebugScreenPrintf("RAZVEDDANNYE DOSTAVLENY! +1 BALL KOMANDE!");
}
if (!gates_open && win_team == 0) {
pspDebugScreenSetTextColor(COL_ORANGE);
pspDebugScreenSetXY(27, 4);
pspDebugScreenPrintf("SPAWN LOCKED");
}
if (win_team > 0) {
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(23, 11);
pspDebugScreenPrintf(win_team == 1 ? "POBEDA KOMANDY BLU! (3:0)" : "POBEDA KOMANDY RED! (3:0)");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(22, 13);
pspDebugScreenPrintf("MATCH ZAVERSHEN!");
pspDebugScreenSetTextColor(win_choice == 0 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(21, 20); pspDebugScreenPrintf("ZANOVO");
pspDebugScreenSetTextColor(win_choice == 1 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(38, 20); pspDebugScreenPrintf("V MENU");
if (pr & PSP_CTRL_LEFT) win_choice = 0;
if (pr & PSP_CTRL_RIGHT) win_choice = 1;
if (pr & PSP_CTRL_CROSS) {
if (win_choice == 0) {
px = (player_team == 1) ? -10.5f : 10.5f;
pz = (player_team == 1) ? -28.0f : 28.0f;
py = 1.7f; vy = 0.0f;
yaw = (player_team == 1) ? -1.5708f : 1.5708f;
pitch = 0.0f; jumps_left = 2;
ammo_clip = 6; ammo_res = 32;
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
