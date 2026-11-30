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
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 512, 256, 512, tex->data);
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
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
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

void draw_scout_viewmodel(int team, float bob_time) {
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    ScePspFVector3 pos = { 0.24f + cosf(bob_time)*0.015f, -0.22f - fabsf(sinf(bob_time))*0.015f, -0.45f };
    sceGumTranslate(&pos); sceGumRotateY(0.12f);
    unsigned int sl = (team == 1) ? COL_BLU : COL_RED, sk = 0xFF8CB4E0, wr = 0xFFE5E5E5, wd = 0xFF2B4C7E, mt = 0xFF454545;
    draw_3d_box(0.06f,-0.06f,0.22f,0.08f,0.08f,0.18f,sl,sl);
    draw_3d_box(0.05f,-0.05f,0.08f,0.06f,0.06f,0.14f,sk,sk);
    draw_3d_box(0.04f,-0.04f,0.00f,0.065f,0.065f,0.07f,wr,wr);
    draw_3d_box(-0.08f,-0.06f,-0.06f,0.06f,0.06f,0.16f,sk,sk);
    draw_3d_box(-0.05f,-0.04f,-0.15f,0.065f,0.065f,0.07f,wr,wr);
    draw_3d_box(0.0f,-0.01f,-0.02f,0.06f,0.07f,0.24f,wd,wd);
    draw_3d_box(0.0f,0.03f,-0.18f,0.065f,0.045f,0.32f,mt,mt);
    draw_3d_box(0.0f,0.02f,-0.06f,0.075f,0.075f,0.10f,0xFF888888,0xFF888888);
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
    unsigned int* list = (unsigned int*)memalign(16, 16384 * sizeof(unsigned int));
    pspDebugScreenInit(); sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST); sceGuDepthRange(65535, 0); sceGuDepthFunc(GU_GEQUAL);
    sceGuFinish(); sceGuSync(0, 0);
    sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);

    Texture* tex_loading = load_texture("loading.png");
    Texture* tex_menu = load_texture("menu.png");

    int state = 0, timer = 0, top_btn = 0, modal = 0, mode_choice = 0, exit_choice = 1;
    int door_choice = 0, player_team = 1, class_choice = 0, jumps_left = 2;
    float px = 0.0f, py = 1.7f, pz = 4.0f, vy = 0.0f, yaw = 0.0f, pitch = 0.0f, bob = 0.0f;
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
pspDebugScreenSetXY(8, 25); pspDebugScreenPrintf("Oruzhie: Scattergun (Obrez)");
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("(X) IGRAT ZA SCOUT");
} else {
pspDebugScreenSetTextColor(COL_DARK); pspDebugScreenSetXY(8, 23); pspDebugScreenPrintf("Klass budet dobavlen v sleduyushih versiyah.");
pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("Vyberite 1. SCOUT");
}
if (pr & PSP_CTRL_LEFT) class_choice = (class_choice + 8) % 9;
if (pr & PSP_CTRL_RIGHT) class_choice = (class_choice + 1) % 9;
if ((pr & PSP_CTRL_CROSS) && class_choice == 0) { px = 0.0f; py = 1.7f; pz = 4.0f; vy = 0.0f; yaw = 0.0f; pitch = 0.0f; jumps_left = 2; state = 5; }
}
else if (state == 5) {
int ax = (int)pad.Lx - 128, ay = (int)pad.Ly - 128;
if (abs(ax) > 18) yaw -= (float)ax * 0.00045f;
if (abs(ay) > 18) pitch -= (float)ay * 0.00035f;
if (pitch > 1.2f) pitch = 1.2f; if (pitch < -1.2f) pitch = -1.2f;
float sp = 0.14f, fx = -sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = -sinf(yaw);
int mv = 0;
if (pad.Buttons & PSP_CTRL_TRIANGLE) { px += fx * sp; pz += fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CROSS)    { px -= fx * sp; pz -= fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_SQUARE)   { px -= rx * sp; pz -= rz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CIRCLE)   { px += rx * sp; pz += rz * sp; mv = 1; }
if ((pr & PSP_CTRL_UP) && jumps_left > 0) { vy = 0.22f; jumps_left--; }
py += vy; vy -= 0.012f;
if (py <= 1.7f) { py = 1.7f; vy = 0.0f; jumps_left = 2; }
if (px > 9.5f) px = 9.5f; if (px < -9.5f) px = -9.5f;
if (pz > 9.5f) pz = 9.5f; if (pz < -9.5f) pz = -9.5f;
if (mv && vy == 0.0f) bob += 0.25f;
if (pr & PSP_CTRL_SELECT) state = 1;
sceGuClearColor(0xFFD8B088); sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(65.0f, 16.0f / 9.0f, 0.1f, 100.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-pitch); sceGumRotateY(-yaw);
ScePspFVector3 cp = { -px, -py, -pz }; sceGumTranslate(&cp);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
draw_3d_box(0.0f, -0.25f, 0.0f, 20.0f, 0.5f, 20.0f, 0xFF757575, 0xFF454545);
draw_3d_box(0.0f, 0.01f, 0.0f, 4.0f, 0.02f, 4.0f, (player_team == 1) ? COL_BLU : COL_RED, COL_DARK);
draw_3d_box(0.0f, 0.5f, -9.0f, 3.0f, 1.0f, 1.0f, COL_ORANGE, 0xFF154599);
draw_3d_box(-7.0f, 0.7f, -5.0f, 1.4f, 1.4f, 1.4f, 0xFF999999, 0xFF555555);
draw_3d_box(7.0f, 0.7f, -5.0f, 1.4f, 1.4f, 1.4f, 0xFF999999, 0xFF555555);
sceGuClear(GU_DEPTH_BUFFER_BIT);
draw_scout_viewmodel(player_team, bob);
draw_rect(10, 224, 96, 38, COL_PANEL);
draw_rect(10, 224, 96, 3, (player_team == 1) ? COL_BLU : COL_RED);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("+");
pspDebugScreenSetXY(3, 29); pspDebugScreenPrintf("SCOUT");
pspDebugScreenSetXY(3, 31); pspDebugScreenPrintf("HP: 125");
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(44, 1); pspDebugScreenPrintf("JUMPS: %d/2 | SELECT: MENU", jumps_left);
}
sceDisplayWaitVblankStart();
fb = sceGuSwapBuffers();
}
sceGuTerm();
sceKernelExitGame();
return 0;
}

