/*
 * ============================================================================
 *  STREET BOXING 3D  -  a 1 v 1 boxing game in OpenGL + GLUT/freeglut (C++)
 * ============================================================================
 *
 *  Everything in the game is built from OpenGL primitives: cubes, spheres,
 *  cylinders, tori, quads, lines and the GLUT fonts. No textures or files.
 *  The sound effects are generated in code (Windows only).
 *
 *  BUILD (Code::Blocks / MinGW, Windows, freeglut)
 *    Project -> Build options -> Linker settings -> Link libraries:
 *        freeglut   opengl32   glu32
 *  BUILD (Linux)
 *    g++ main.cpp -o boxing -lglut -lGLU -lGL
 *
 *  CONTROLS
 *    W A S D / Arrow keys .... footwork
 *    J or Z .................. jab, press again for the cross (1-2)
 *    K or X (hold, release) .. power hook: let go when the meter is in the green
 *    L or C .................. uppercut, goes through a guard
 *    SPACE (hold) ............ guard; tap it just before impact to parry
 *    E or SHIFT .............. slip; a clean slip opens a counter window
 *    SPACE (tap fast) ........ get up when you are knocked down
 *    P or ESC ................ pause       M ... sound on/off       F ... full screen
 *
 *  PROJECT REQUIREMENTS -> WHERE THEY ARE
 *    1 Timer ............... round clock, 10-count, corner break (drawHUD)
 *    2 Score display ....... HUD scoreboard + arena jumbotron (drawHUD, drawJumbotron)
 *    3 Patterned background  checkered floor, striped / diamond walls, animated
 *                            LED boards, crowd (buildArenaList, drawRibbons, drawFans)
 *    4 Player object ....... drawHuman(): 50+ primitives on a jointed skeleton,
 *                            moved with WASD / arrows
 *    5 Main menu ........... OpenGL-rendered buttons: Start, Difficulty, Controls, Exit
 *    6 Interactive score / timer:  +1 / +2 per clean punch, +3 per knockdown,
 *                            bonuses for counters, parries and perfect hooks; the
 *                            clock ends rounds, a tie goes to sudden-death overtime
 *    7 3D gameplay ......... perspective camera that follows the fight in a 3D arena
 * ============================================================================
 */

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/glut.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

// Set to 0 if the window fails to open on an old graphics card.
#define USE_MSAA 1
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif

// ----------------------------------------------------------------------------
//  Constants (metres, seconds). X = left/right, Y = up, Z = toward the camera.
// ----------------------------------------------------------------------------
const float PI = 3.14159265f;
const float DEG = 180.0f / PI;
const float RING_HW = 4.6f;          // half width of the canvas inside the ropes
const float RING_Y = 0.95f;          // height of the canvas
const float APRON = 0.85f;           // canvas outside the ropes
const float BODY_GAP = 0.86f;        // the fighters can't stand closer than this
const int   ROUNDS = 3;
const float ROUND_LEN = 60.0f;
const float OT_LEN = 30.0f;
const float BREAK_LEN = 8.0f;        // rest between rounds
const float PARRY_WINDOW = 0.20f;
const float COUNT_STEP = 0.75f;      // seconds per referee count
const int   TKO_COMBO_LIMIT = 7;
const float HOOK_LO = 0.60f, HOOK_HI = 0.80f;   // green zone of the hook meter

enum GameState { MENU, PLAYING, BREAK, PAUSED, GAMEOVER };
enum ButtonId { BTN_START, BTN_DIFF, BTN_CONTROLS, BTN_EXIT, BTN_RESUME, BTN_MENU, BTN_AGAIN, BTN_NEXT };
enum PunchType { P_NONE, P_JAB, P_CROSS, P_HOOK, P_UPPER };
enum SoundId { S_JAB, S_HEAVY, S_BLOCK, S_BELL, S_CROWD, S_COUNT, S_WHOOSH, S_NUM };

struct Difficulty {
    const char* name;
    float speed, punchRate, blockChance, parryChance, slipChance, dmgScale, comboChance;
};
const Difficulty DIFFS[3] = {
    { "EASY",   2.3f, 1.60f, 0.20f, 0.03f, 0.04f, 0.70f, 0.25f },
    { "NORMAL", 2.8f, 1.00f, 0.38f, 0.08f, 0.10f, 0.95f, 0.48f },
    { "HARD",   3.2f, 0.76f, 0.46f, 0.12f, 0.15f, 1.05f, 0.68f }
};

// dur = whole punch, hitA..hitB = part of it (0..1) in which the glove can connect
struct PunchDef { const char* name; float dur, hitA, hitB, reach, dmg, cost; int pts; float stun, push; };
const PunchDef PUNCH[5] = {
    { "",         0.10f, 0.00f, 0.00f, 0.00f,  0.0f,  0.0f, 0, 0.00f, 0.0f },
    { "JAB",      0.27f, 0.30f, 0.55f, 1.42f,  3.0f,  7.0f, 1, 0.16f, 1.5f },
    { "CROSS",    0.34f, 0.34f, 0.58f, 1.46f,  4.5f, 10.0f, 1, 0.22f, 2.4f },
    { "HOOK",     0.48f, 0.36f, 0.62f, 1.38f,  6.2f, 16.0f, 2, 0.36f, 4.2f },
    { "UPPERCUT", 0.50f, 0.38f, 0.62f, 1.26f,  7.4f, 19.0f, 2, 0.42f, 3.4f }
};

struct V3 { float x, y, z; };

struct Rgb { float r, g, b; };

// What a person looks like. The fighters and the referee share one model.
struct Look {
    Rgb skin, main, trim, hair, shoe;
    bool referee, beard;
};

// Joint positions in the person's own space: +z is forward, [0] = left, [1] = right.
struct Pose {
    V3 hip; float twist, lean, roll;
    V3 sh[2], el[2], wr[2], hj[2], kn[2], an[2];
    V3 head; float headPitch, headRoll;
};

struct Fighter {
    float x, y, z, vx, vz, kx, kz, facing;    // kx, kz = knock-back velocity
    float moveAmt, animT;
    float hp, ghostHp, maxHp, stamina;
    int score, combo, maxCombo; float comboT;
    bool guarding, charging;
    float charge, parryT, parryCD, stunT, graceT;
    int punchType, lastPunch, punchSeq; float punchT, punchCharge, sincePunch; bool punchHit, perfect;
    float dodgeT, dodgeCD, dodgeSide, counterT;
    float hitFlash, headSnap, snapSide, bodySnap, guardShake;
    bool knockedDown; float fall, rise; int kdCount, upAtCount;
    int landed, thrown, counters, parries, slips, knockdowns, bigHit;
    float oppDist;
    V3 trail[12]; int trailN;
};

struct Referee { float x, z, facing, animT, moveAmt, side; int mode; };
enum RefMode { R_WATCH, R_START, R_COUNT, R_RAISE, R_WAVE };

struct Particle { float x, y, z, vx, vy, vz, life, maxLife, r, g, b, sz, grav; };
struct Impact { float x, y, z, life, maxLife, size, rot; Rgb c; };
struct FloatTxt { float x, y, z, life; std::string s; Rgb c; float h; };
struct Fan { float x, y, z; Rgb shirt, skin; float phase; };
struct Rope { float amt, vel, pos; };
struct Button { float x, y, w, h; std::string label; int id; };

Fighter fg[2];
Look looks[3];
Referee ref;
Rope ropes[4];                       // 0 back, 1 front, 2 left, 3 right
std::vector<Particle> parts;
std::vector<Impact> impacts;
std::vector<FloatTxt> floats;
std::vector<Fan> fans;
std::vector<Button> buttons;

GameState gstate = MENU;
int winW = 1280, winH = 720;
int difficulty = 1;

int roundNo = 1;
int roundPts[ROUNDS + 1][2];
int roundBase[2];
float roundTime = ROUND_LEN, breakT = 0, introT = 0, freezeT = 0, countT = 0, koT = 0;
int countNum = 0;
int winnerIdx = -1;                  // 0 = player, 1 = CPU, -1 = draw
int stopWinner = -1;                 // set while the referee is ending the bout
std::string winReason, stopReason;
bool overtime = false, showControls = false, fullScreen = false, soundOn = true;

float timeScale = 1.0f, slowT = 0, slowTo = 1.0f;
float shakeT = 0, excite = 0, flashT = 0, globalT = 0, confettiT = 0;
float camX = 0, camY = 3.6f, camZ = 9.0f, lookX = 0, lookY = 2.0f, lookZ = 0, viewShift = 0, camAng = 0;
GLdouble mvMat[16], prMat[16];
GLint viewport[4];

bool keyDown[256] = {}, specDown[256] = {};
float jabBuf = 0, upperBuf = 0, dodgeBuf = 0;
bool hookHeld = false, hookReleased = false, spaceHit = false;
int selBtn = 0;

std::string bigMsg, bigSub, subMsg;
float bigMsgT = 0, subMsgT = 0;
Rgb bigCol = { 1, 1, 1 };

float aiThinkT = 0, aiSide = 1, aiAttackCD = 1, aiGuardT = 0, aiGapT = 0;
int aiMove = 0, aiSeenPunch = 0;
std::vector<int> aiQueue;

GLUquadricObj* quad = 0;
GLuint listRing = 0, listArena = 0, listCube = 0, listBall = 0, listBallLow = 0;
bool shadowPass = false, hasStencil = false;
int lastMs = 0;

// ----------------------------------------------------------------------------
//  Math helpers
// ----------------------------------------------------------------------------
float frand() { return rand() / (float)RAND_MAX; }
float frange(float a, float b) { return a + (b - a) * frand(); }
float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float minf(float a, float b) { return a < b ? a : b; }
float maxf(float a, float b) { return a > b ? a : b; }
float smooth(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
void cool(float& t, float dt) { t = maxf(0.0f, t - dt); }
float hdist(float x0, float z0, float x1, float z1) { float dx = x1 - x0, dz = z1 - z0; return sqrtf(dx * dx + dz * dz); }
float angleTo(float fx, float fz, float tx, float tz) { return atan2f(tx - fx, tz - fz); }
void turnTo(float& a, float target, float k) {
    float d = target - a;
    while (d > PI) d -= 2 * PI;
    while (d < -PI) d += 2 * PI;
    a += d * clampf(k, 0, 1);
}

V3 v3(float x, float y, float z) { V3 v = { x, y, z }; return v; }
V3 operator+(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
V3 operator-(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
V3 operator*(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float vlen(V3 a) { return sqrtf(dot(a, a)); }
V3 vnorm(V3 a) { float l = vlen(a); return l > 1e-5f ? a * (1.0f / l) : v3(0, 1, 0); }
V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
V3 bezier(V3 a, V3 b, V3 c, float t) { return mix(mix(a, b, t), mix(b, c, t), t); }

float hash2(int x, int y) {
    unsigned int h = (unsigned int)x * 374761393u + (unsigned int)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xFFFF) / 65535.0f;
}

V3 toWorld(const Fighter& f, V3 p) {
    float s = sinf(f.facing), c = cosf(f.facing);
    return v3(f.x + p.x * c + p.z * s, f.y + p.y, f.z - p.x * s + p.z * c);
}

// ----------------------------------------------------------------------------
//  Sound: short WAV clips synthesised at start-up and played from memory.
//  winmm is loaded by hand so the project needs no extra linker library.
// ----------------------------------------------------------------------------
std::vector<char> wavs[S_NUM];
float soundBusyT = 0;
int soundPri = 0;

void makeWav(std::vector<char>& out, const std::vector<float>& s, int rate) {
    int n = (int)s.size(), bytes = n * 2;
    out.assign(44 + bytes, 0);
    char* p = &out[0];
    int riff = 36 + bytes, fmtLen = 16, byteRate = rate * 2;
    short pcm = 1, chans = 1, align = 2, bits = 16;
    memcpy(p, "RIFF", 4);      memcpy(p + 4, &riff, 4);   memcpy(p + 8, "WAVEfmt ", 8);
    memcpy(p + 16, &fmtLen, 4); memcpy(p + 20, &pcm, 2);  memcpy(p + 22, &chans, 2);
    memcpy(p + 24, &rate, 4);  memcpy(p + 28, &byteRate, 4);
    memcpy(p + 32, &align, 2); memcpy(p + 34, &bits, 2);
    memcpy(p + 36, "data", 4); memcpy(p + 40, &bytes, 4);
    for (int i = 0; i < n; i++) {
        short v = (short)(clampf(s[i], -1, 1) * 32000);
        memcpy(p + 44 + i * 2, &v, 2);
    }
}
void initSound() {
    const int R = 22050;
    const float len[S_NUM] = { 0.16f, 0.34f, 0.14f, 1.7f, 2.2f, 0.10f, 0.16f };
    for (int k = 0; k < S_NUM; k++) {
        int n = (int)(len[k] * R);
        std::vector<float> s(n);
        float low = 0, ph = 0;
        for (int i = 0; i < n; i++) {
            float t = i / (float)R, u = i / (float)n, noise = frange(-1, 1), v = 0;
            if (k == S_JAB)         { ph += (170 - 90 * u) / R;  low += (noise - low) * 0.35f; v = sinf(ph * 2 * PI) * 0.6f * expf(-t * 28) + low * 0.8f * expf(-t * 45); }
            else if (k == S_HEAVY)  { ph += (120 - 75 * u) / R;  low += (noise - low) * 0.22f; v = sinf(ph * 2 * PI) * 0.95f * expf(-t * 11) + low * 1.2f * expf(-t * 26); }
            else if (k == S_BLOCK)  { low += (noise - low) * 0.12f; v = low * 1.8f * expf(-t * 34); }
            else if (k == S_BELL)   { for (int h = 0; h < 3; h++) { const float fr[3] = { 830, 1390, 2240 }; v += sinf(2 * PI * fr[h] * t) * 0.27f * expf(-t * (2.2f + h * 1.6f)); } }
            else if (k == S_CROWD)  { low += (noise - low) * 0.10f; v = low * 1.5f * sinf(PI * powf(u, 0.45f)) * (0.8f + 0.2f * sinf(t * 23)); }
            else if (k == S_COUNT)  { v = sinf(2 * PI * 520 * t) * 0.35f * expf(-t * 30); }
            else                    { low += (noise - low) * 0.30f; v = low * 0.35f * sinf(PI * u); }
            s[i] = v;
        }
        makeWav(wavs[k], s, R);
    }
}
// One clip plays at a time, so a jab never cuts off the bell or the crowd.
void playSound(SoundId id) {
    const int pri[S_NUM] = { 2, 3, 2, 5, 4, 3, 1 };
    const float hold[S_NUM] = { 0.08f, 0.25f, 0.08f, 1.2f, 1.2f, 0.10f, 0.02f };
    if (!soundOn || (soundBusyT > 0 && pri[id] < soundPri)) return;
    soundPri = pri[id];
    soundBusyT = hold[id];
#ifdef _WIN32
    typedef BOOL (WINAPI *PlayFn)(LPCSTR, HMODULE, DWORD);
    static PlayFn fn = 0;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE lib = LoadLibraryA("winmm.dll");
        if (lib) {
            FARPROC proc = GetProcAddress(lib, "PlaySoundA");
            memcpy(&fn, &proc, sizeof(fn));
        }
    }
    if (fn) fn((LPCSTR)&wavs[id][0], 0, 0x0001 | 0x0002 | 0x0004);   // ASYNC | NODEFAULT | MEMORY
#endif
}

// ----------------------------------------------------------------------------
//  Messages and effects
// ----------------------------------------------------------------------------
void showMsg(const char* s, float r, float g, float b, const char* sub = "") {
    bigMsg = s; bigSub = sub; bigMsgT = 1.7f;
    bigCol.r = r; bigCol.g = g; bigCol.b = b;
}
void setSub(const char* s) { subMsg = s; subMsgT = 1.3f; }
void slowMo(float secs, float scale) { slowT = secs; slowTo = scale; }

void addFloat(V3 p, const char* s, float r, float g, float b, float h) {
    FloatTxt t;
    t.x = p.x + frange(-0.15f, 0.15f); t.y = p.y + 0.25f; t.z = p.z;
    t.life = 0.9f; t.s = s; t.c.r = r; t.c.g = g; t.c.b = b; t.h = h;
    floats.push_back(t);
}
void addImpact(V3 p, float size, float r, float g, float b) {
    Impact i;
    i.x = p.x; i.y = p.y; i.z = p.z;
    i.life = i.maxLife = 0.16f; i.size = size; i.rot = frange(0, 90);
    i.c.r = r; i.c.g = g; i.c.b = b;
    impacts.push_back(i);
}
// Sweat flies off in the direction of the punch.
void spray(V3 p, float dx, float dz, int n, float r, float g, float b) {
    for (int i = 0; i < n; i++) {
        Particle q;
        q.x = p.x; q.y = p.y; q.z = p.z;
        q.vx = dx * frange(0.8f, 4.0f) + frange(-1.2f, 1.2f);
        q.vy = frange(0.2f, 3.0f);
        q.vz = dz * frange(0.8f, 4.0f) + frange(-1.2f, 1.2f);
        q.life = q.maxLife = frange(0.25f, 0.6f);
        q.r = r; q.g = g; q.b = b; q.sz = frange(2.0f, 4.5f); q.grav = 9.0f;
        parts.push_back(q);
    }
}
void confetti(float cx, float cz, int n) {
    for (int i = 0; i < n; i++) {
        Particle q;
        q.x = cx + frange(-3.2f, 3.2f); q.y = RING_Y + frange(3.4f, 4.8f); q.z = cz + frange(-3.0f, 2.2f);
        q.vx = frange(-0.5f, 0.5f); q.vy = frange(-0.6f, 0.3f); q.vz = frange(-0.5f, 0.5f);
        q.life = q.maxLife = frange(2.4f, 3.8f);
        int c = rand() % 4;
        if (c == 0)      { q.r = 1.0f; q.g = 0.84f; q.b = 0.2f; }
        else if (c == 1) { q.r = 1.0f; q.g = 1.0f;  q.b = 1.0f; }
        else             { const Rgb& t = looks[winnerIdx == 1 ? 1 : 0].main; q.r = t.r; q.g = t.g; q.b = t.b; }
        q.sz = frange(4, 8); q.grav = 1.1f;
        parts.push_back(q);
    }
}

// ----------------------------------------------------------------------------
//  Geometry helpers
// ----------------------------------------------------------------------------
void col(float r, float g, float b) { if (!shadowPass) glColor3f(r, g, b); }
void col(const Rgb& c, float k = 1.0f) { if (!shadowPass) glColor3f(c.r * k, c.g * k, c.b * k); }

void specOn(float shiny = 50.0f, float s = 0.6f) {
    GLfloat v[] = { s, s, s, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, v);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shiny);
}
void specOff() {
    GLfloat v[] = { 0, 0, 0, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, v);
}

void box(float cx, float cy, float cz, float sx, float sy, float sz) {
    glPushMatrix();
    glTranslatef(cx, cy, cz);
    glScalef(sx, sy, sz);
    glCallList(listCube);
    glPopMatrix();
}
void boxMM(float x0, float y0, float z0, float x1, float y1, float z1) {
    box((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f, fabsf(x1 - x0), fabsf(y1 - y0), fabsf(z1 - z0));
}
void ball(float cx, float cy, float cz, float rx, float ry, float rz) {
    glPushMatrix();
    glTranslatef(cx, cy, cz);
    glScalef(rx, ry, rz);
    glCallList(listBall);
    glPopMatrix();
}
void ball(V3 p, float r) { ball(p.x, p.y, p.z, r, r, r); }

// Rotates the +z axis onto direction d.
void orient(V3 d) {
    d = vnorm(d);
    glRotatef(atan2f(d.x, d.z) * DEG, 0, 1, 0);
    glRotatef(-asinf(clampf(d.y, -1, 1)) * DEG, 1, 0, 0);
}
// Tapered cylinder between two points: every arm, leg, rope and truss bar uses it.
void limb(V3 a, V3 b, float r0, float r1, int slices = 12) {
    glPushMatrix();
    glTranslatef(a.x, a.y, a.z);
    orient(b - a);
    gluCylinder(quad, r0, r1, vlen(b - a), slices, 1);
    glPopMatrix();
}
void floorQuad(float x0, float z0, float x1, float z1, float y) {   // inside glBegin(GL_QUADS)
    glNormal3f(0, 1, 0);
    glVertex3f(x0, y, z0); glVertex3f(x0, y, z1);
    glVertex3f(x1, y, z1); glVertex3f(x1, y, z0);
}
void floorRing(float x, float z, float r0, float r1, float y) {
    glBegin(GL_QUAD_STRIP);
    glNormal3f(0, 1, 0);
    for (int i = 0; i <= 48; i++) {
        float t = i * 2 * PI / 48;
        glVertex3f(x + cosf(t) * r0, y, z + sinf(t) * r0);
        glVertex3f(x + cosf(t) * r1, y, z + sinf(t) * r1);
    }
    glEnd();
}

void bitmapText(float x, float y, const std::string& s, void* font = GLUT_BITMAP_HELVETICA_18) {
    glRasterPos2f(x, y);
    for (size_t i = 0; i < s.size(); i++) glutBitmapCharacter(font, s[i]);
}
int bitmapWidth(const std::string& s, void* font = GLUT_BITMAP_HELVETICA_18) {
    int w = 0;
    for (size_t i = 0; i < s.size(); i++) w += glutBitmapWidth(font, s[i]);
    return w;
}
void bitmapCentered(float cx, float y, const std::string& s, void* font = GLUT_BITMAP_HELVETICA_18) {
    bitmapText(cx - bitmapWidth(s, font) * 0.5f, y, s, font);
}
void bitmapRight(float x, float y, const std::string& s, void* font = GLUT_BITMAP_HELVETICA_18) {
    bitmapText(x - bitmapWidth(s, font), y, s, font);
}
float strokeWidth(const char* s) {
    float w = 0;
    for (; *s; s++) w += glutStrokeWidth(GLUT_STROKE_ROMAN, *s);
    return w;
}
void strokeText(float x, float y, float h, const char* s, float lw) {
    float sc = h / 119.05f;
    glLineWidth(lw);
    glPushMatrix();
    glTranslatef(x, y, 0);
    glScalef(sc, sc, sc);
    for (; *s; s++) glutStrokeCharacter(GLUT_STROKE_ROMAN, *s);
    glPopMatrix();
}
void strokeCentered(float cx, float y, float h, const char* s, float lw) {
    strokeText(cx - strokeWidth(s) * h / 119.05f * 0.5f, y, h, s, lw);
}
void strokeOutlined(float cx, float y, float h, const char* s, float lw, float r, float g, float b, float a) {
    glColor4f(0, 0, 0, 0.75f * a);
    strokeCentered(cx + 2, y - 2, h, s, lw + 5);
    glColor4f(r, g, b, a);
    strokeCentered(cx, y, h, s, lw);
}

void begin2D() {
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    gluOrtho2D(0, winW, 0, winH);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_FOG);
}
void end2D() {
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glEnable(GL_DEPTH_TEST);
}
void rect2D(float x, float y, float w, float h) {
    glBegin(GL_QUADS);
    glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h);
    glEnd();
}
void gradRect(float x, float y, float w, float h, float r0, float g0, float b0, float a0,
              float r1, float g1, float b1, float a1) {
    glBegin(GL_QUADS);
    glColor4f(r0, g0, b0, a0); glVertex2f(x, y); glVertex2f(x + w, y);
    glColor4f(r1, g1, b1, a1); glVertex2f(x + w, y + h); glVertex2f(x, y + h);
    glEnd();
}
void roundRect(float x, float y, float w, float h, float r, bool fill) {
    float cx[4] = { x + w - r, x + r, x + r, x + w - r };
    float cy[4] = { y + h - r, y + h - r, y + r, y + r };
    glBegin(fill ? GL_POLYGON : GL_LINE_LOOP);
    for (int c = 0; c < 4; c++)
        for (int i = 0; i <= 6; i++) {
            float a = (c * 90.0f + i * 15.0f) / DEG;
            glVertex2f(cx[c] + cosf(a) * r, cy[c] + sinf(a) * r);
        }
    glEnd();
}
void circle2D(float cx, float cy, float r) {
    glBegin(GL_POLYGON);
    for (int i = 0; i < 20; i++) glVertex2f(cx + cosf(i * PI / 10) * r, cy + sinf(i * PI / 10) * r);
    glEnd();
}

// ----------------------------------------------------------------------------
//  Static geometry: the ring
// ----------------------------------------------------------------------------
void flatText(float x, float y, float z, float h, const char* s, float lw, bool onFloor) {
    glPushMatrix();
    glTranslatef(x, y, z);
    if (onFloor) glRotatef(-90, 1, 0, 0);
    strokeCentered(0, 0, h, s, lw);
    glPopMatrix();
}

void buildRingList() {
    const float E = RING_HW + APRON;
    listRing = glGenLists(1);
    glNewList(listRing, GL_COMPILE);
    glEnable(GL_LIGHTING);

    // Platform skirt: alternating cloth panels on all four sides
    const int N = 14;
    float w = 2 * E / N;
    glBegin(GL_QUADS);
    for (int i = 0; i < N; i++) {
        float a = -E + i * w, b = a + w, y1 = RING_Y - 0.10f;
        if (i & 1) glColor3f(0.10f, 0.11f, 0.20f); else glColor3f(0.14f, 0.16f, 0.30f);
        glNormal3f(0, 0, 1);  glVertex3f(a, 0, E);  glVertex3f(b, 0, E);  glVertex3f(b, y1, E);  glVertex3f(a, y1, E);
        glNormal3f(0, 0, -1); glVertex3f(b, 0, -E); glVertex3f(a, 0, -E); glVertex3f(a, y1, -E); glVertex3f(b, y1, -E);
        glNormal3f(1, 0, 0);  glVertex3f(E, 0, b);  glVertex3f(E, 0, a);  glVertex3f(E, y1, a);  glVertex3f(E, y1, b);
        glNormal3f(-1, 0, 0); glVertex3f(-E, 0, a); glVertex3f(-E, 0, b); glVertex3f(-E, y1, b); glVertex3f(-E, y1, a);
    }
    glEnd();
    glColor3f(0.80f, 0.16f, 0.12f);
    boxMM(-E - 0.02f, RING_Y - 0.12f, -E - 0.02f, E + 0.02f, RING_Y - 0.02f, E + 0.02f);

    // Apron, then the canvas as small tiles so the spotlight falls off smoothly
    glBegin(GL_QUADS);
    const int M = 28;
    float s = 2 * E / M;
    for (int i = 0; i < M; i++)
        for (int j = 0; j < M; j++) {
            float x0 = -E + i * s, z0 = -E + j * s, cx = x0 + s * 0.5f, cz = z0 + s * 0.5f;
            float v = hash2(i, j) * 0.02f;
            if (fabsf(cx) > RING_HW || fabsf(cz) > RING_HW) glColor3f(0.10f + v, 0.15f + v, 0.34f + v);
            else glColor3f(0.36f + v, 0.42f + v, 0.52f + v);
            floorQuad(x0, z0, x0 + s, z0 + s, RING_Y);
        }
    // blue border just inside the ropes
    glColor3f(0.12f, 0.24f, 0.56f);
    float o = RING_HW + 0.05f, n = RING_HW - 0.45f, y = RING_Y + 0.004f;
    for (int i = 0; i < 12; i++) {
        float a = -o + i * o / 6, b = a + o / 6;
        floorQuad(a, -o, b, -n, y); floorQuad(a, n, b, o, y);
        floorQuad(-o, a, -n, b, y); floorQuad(n, a, o, b, y);
    }
    glEnd();

    // Red and blue corner triangles
    const float T = 1.5f, ty = RING_Y + 0.006f;
    glNormal3f(0, 1, 0);
    glBegin(GL_TRIANGLES);
    glColor3f(0.80f, 0.16f, 0.12f);
    glVertex3f(-o, ty, -o); glVertex3f(-o, ty, -o + T); glVertex3f(-o + T, ty, -o);
    glColor3f(0.14f, 0.38f, 0.90f);
    glVertex3f(o, ty, -o); glVertex3f(o - T, ty, -o); glVertex3f(o, ty, -o + T);
    glColor3f(0.85f, 0.86f, 0.90f);
    glVertex3f(-o, ty, o); glVertex3f(-o + T, ty, o); glVertex3f(-o, ty, o - T);
    glVertex3f(o, ty, o); glVertex3f(o, ty, o - T); glVertex3f(o - T, ty, o);
    glEnd();

    // Centre emblem
    glColor3f(0.12f, 0.24f, 0.56f);
    floorRing(0, 0, 1.52f, 1.68f, RING_Y + 0.006f);
    glColor3f(0.80f, 0.16f, 0.12f);
    floorRing(0, 0, 1.38f, 1.46f, RING_Y + 0.006f);
    glDisable(GL_LIGHTING);
    glColor4f(0.10f, 0.18f, 0.42f, 0.85f);
    flatText(0, RING_Y + 0.010f, 0.02f, 0.42f, "STREET", 5, true);
    glColor4f(0.70f, 0.13f, 0.10f, 0.85f);
    flatText(0, RING_Y + 0.010f, 0.62f, 0.42f, "BOXING", 5, true);
    // Skirt lettering that faces the camera
    glColor3f(1.0f, 0.82f, 0.30f);
    flatText(0, 0.27f, E + 0.02f, 0.36f, "STREET BOXING 3D", 4, false);
    glEnable(GL_LIGHTING);

    // Corner posts and pads. Red corner back-left, blue back-right, neutral in front.
    for (int c = 0; c < 4; c++) {
        float cx = (c & 1) ? RING_HW : -RING_HW, cz = (c & 2) ? RING_HW : -RING_HW;
        float sx = cx > 0 ? 1.0f : -1.0f, sz = cz > 0 ? 1.0f : -1.0f;
        float px = cx + sx * 0.22f, pz = cz + sz * 0.22f;
        glColor3f(0.30f, 0.32f, 0.36f);
        limb(v3(px, 0, pz), v3(px, RING_Y + 1.52f, pz), 0.075f, 0.075f, 14);
        ball(px, RING_Y + 1.54f, pz, 0.10f, 0.08f, 0.10f);
        if (c == 0)      glColor3f(0.88f, 0.15f, 0.11f);
        else if (c == 1) glColor3f(0.14f, 0.38f, 0.92f);
        else             glColor3f(0.90f, 0.90f, 0.93f);
        glPushMatrix();
        glTranslatef(cx, RING_Y + 0.86f, cz);
        glRotatef(45, 0, 1, 0);
        box(0, 0, 0, 0.20f, 1.18f, 0.20f);
        glPopMatrix();
    }

    // Steps at the red and blue corners, and the timekeeper's bell
    for (int sd = -1; sd <= 1; sd += 2)
        for (int k = 0; k < 3; k++) {
            glColor3f(0.22f + k * 0.03f, 0.24f + k * 0.03f, 0.30f + k * 0.03f);
            float x0 = sd * (E + 0.02f), x1 = sd * (E + 1.05f - k * 0.34f);
            boxMM(x0, 0, -3.9f, x1, (k + 1) * RING_Y / 3.4f, -2.9f);
        }
    glEndList();
}

// ----------------------------------------------------------------------------
//  REQUIREMENT 3 - patterned background
//  Checkered floor, tiered stands with coloured seat rows, striped walls with a
//  diamond band, ceiling light panels. The moving parts are in drawRibbons/drawFans.
// ----------------------------------------------------------------------------
void buildArenaList() {
    listArena = glGenLists(1);
    glNewList(listArena, GL_COMPILE);
    glEnable(GL_LIGHTING);

    glBegin(GL_QUADS);
    for (int i = -18; i < 18; i++)
        for (int j = -18; j < 18; j++) {
            float v = hash2(i, j) * 0.03f;
            if ((i + j) & 1) glColor3f(0.13f + v, 0.14f + v, 0.24f + v);
            else             glColor3f(0.20f + v, 0.21f + v, 0.35f + v);
            floorQuad((float)i, (float)j, i + 1.0f, j + 1.0f, 0);
        }
    glEnd();

    for (int k = 0; k < 7; k++) {
        float top = 0.45f + k * 0.55f, d0 = k * 0.9f, d1 = d0 + 0.9f;
        float sh = (k % 2) ? 0.85f : 1.0f;
        glColor3f(0.20f * sh, 0.22f * sh, 0.30f * sh);
        boxMM(-17.0f, 0, -9.5f - d1, 17.0f, top, -9.5f - d0);
        boxMM(-17.0f, 0, 9.5f + d0, 17.0f, top, 9.5f + d1);
        boxMM(-10.0f - d1, 0, -9.5f, -10.0f - d0, top, 9.5f);
        boxMM(10.0f + d0, 0, -9.5f, 10.0f + d1, top, 9.5f);
        if (k % 2) glColor3f(0.50f, 0.11f, 0.09f); else glColor3f(0.10f, 0.19f, 0.46f);
        boxMM(-17.0f, top, -10.2f - d0, 17.0f, top + 0.18f, -9.9f - d0);
        boxMM(-17.0f, top, 9.9f + d0, 17.0f, top + 0.18f, 10.2f + d0);
        boxMM(-10.7f - d0, top, -9.5f, -10.4f - d0, top + 0.18f, 9.5f);
        boxMM(10.4f + d0, top, -9.5f, 10.7f + d0, top + 0.18f, 9.5f);
    }

    // Three judges at ringside
    for (int j = -1; j <= 1; j++) {
        float x = j * 2.6f, z = -7.3f;
        glColor3f(0.42f, 0.10f, 0.09f);
        boxMM(x - 0.8f, 0, z - 0.02f, x + 0.8f, 0.80f, z + 0.55f);
        glColor3f(0.92f, 0.92f, 0.95f);
        boxMM(x - 0.22f, 0.80f, z + 0.12f, x + 0.22f, 0.83f, z + 0.42f);
        glColor3f(0.10f, 0.11f, 0.16f);
        ball(x, 0.95f, z - 0.45f, 0.27f, 0.42f, 0.19f);
        glColor3f(0.84f, 0.64f, 0.50f);
        ball(x, 1.48f, z - 0.45f, 0.13f, 0.16f, 0.14f);
        glColor3f(0.30f, 0.27f, 0.25f);
        ball(x, 1.54f, z - 0.48f, 0.135f, 0.12f, 0.14f);
    }

    glDisable(GL_LIGHTING);
    glBegin(GL_QUADS);
    const float W = 18.0f, D = 17.95f;
    for (int i = -9; i < 9; i++) {
        float a0 = i * 2.0f, a1 = a0 + 2.0f, c = (i & 1) ? 0.075f : 0.115f;
        float lo[3] = { c * 0.9f, c * 0.85f, c * 1.8f }, hi[3] = { c * 0.4f, c * 0.4f, c * 0.9f };
        glColor3fv(lo); glVertex3f(a0, 0, -W); glVertex3f(a1, 0, -W);
        glColor3fv(hi); glVertex3f(a1, 16, -W); glVertex3f(a0, 16, -W);
        glColor3fv(lo); glVertex3f(a1, 0, W); glVertex3f(a0, 0, W);
        glColor3fv(hi); glVertex3f(a0, 16, W); glVertex3f(a1, 16, W);
        glColor3fv(lo); glVertex3f(-W, 0, a1); glVertex3f(-W, 0, a0);
        glColor3fv(hi); glVertex3f(-W, 16, a0); glVertex3f(-W, 16, a1);
        glColor3fv(lo); glVertex3f(W, 0, a0); glVertex3f(W, 0, a1);
        glColor3fv(hi); glVertex3f(W, 16, a1); glVertex3f(W, 16, a0);
        float m = a0 + 1.0f, yc = 12.2f, d = 0.8f;
        if (i & 1) glColor3f(0.42f, 0.09f, 0.07f); else glColor3f(0.07f, 0.18f, 0.46f);
        glVertex3f(m, yc - d, -D); glVertex3f(m + 1, yc, -D); glVertex3f(m, yc + d, -D); glVertex3f(m - 1, yc, -D);
        glVertex3f(m, yc - d, D);  glVertex3f(m - 1, yc, D);  glVertex3f(m, yc + d, D);  glVertex3f(m + 1, yc, D);
        glVertex3f(-D, yc - d, m); glVertex3f(-D, yc, m - 1); glVertex3f(-D, yc + d, m); glVertex3f(-D, yc, m + 1);
        glVertex3f(D, yc - d, m);  glVertex3f(D, yc, m + 1);  glVertex3f(D, yc + d, m);  glVertex3f(D, yc, m - 1);
    }
    glColor3f(0.03f, 0.03f, 0.06f);
    glVertex3f(-W, 16, -W); glVertex3f(W, 16, -W); glVertex3f(W, 16, W); glVertex3f(-W, 16, W);
    for (int i = -2; i <= 2; i++)
        for (int j = -2; j <= 2; j++) {
            float x = i * 6.0f, z = j * 6.0f;
            glColor4f(1.0f, 0.95f, 0.8f, 0.15f);
            glVertex3f(x - 1.6f, 15.96f, z - 1.6f); glVertex3f(x + 1.6f, 15.96f, z - 1.6f);
            glVertex3f(x + 1.6f, 15.96f, z + 1.6f); glVertex3f(x - 1.6f, 15.96f, z + 1.6f);
            glColor3f(1.0f, 0.96f, 0.85f);
            glVertex3f(x - 0.8f, 15.95f, z - 0.8f); glVertex3f(x + 0.8f, 15.95f, z - 0.8f);
            glVertex3f(x + 0.8f, 15.95f, z + 0.8f); glVertex3f(x - 0.8f, 15.95f, z + 0.8f);
        }
    glEnd();
    glEnable(GL_LIGHTING);

    // Lighting truss over the ring: two rails per side, zig-zag bracing, lamp cans
    glColor3f(0.34f, 0.36f, 0.42f);
    const float Q = 4.2f, Y0 = 6.7f, Y1 = 7.1f;
    for (int side = 0; side < 4; side++) {
        glPushMatrix();
        glRotatef(side * 90.0f, 0, 1, 0);
        limb(v3(-Q, Y0, -Q), v3(Q, Y0, -Q), 0.05f, 0.05f, 6);
        limb(v3(-Q, Y1, -Q), v3(Q, Y1, -Q), 0.05f, 0.05f, 6);
        for (int i = 0; i < 12; i++) {
            float a = -Q + i * Q / 6;
            limb(v3(a, (i & 1) ? Y1 : Y0, -Q), v3(a + Q / 6, (i & 1) ? Y0 : Y1, -Q), 0.025f, 0.025f, 5);
        }
        glPopMatrix();
    }
    glEndList();
}

void addFan(float x, float y, float z) {
    if (frand() < 0.10f) return;
    static const Rgb shirt[6] = {
        { 0.50f, 0.13f, 0.11f }, { 0.13f, 0.23f, 0.48f }, { 0.48f, 0.48f, 0.52f },
        { 0.11f, 0.11f, 0.15f }, { 0.54f, 0.41f, 0.13f }, { 0.17f, 0.30f, 0.26f }
    };
    static const Rgb skin[4] = {
        { 0.36f, 0.24f, 0.17f }, { 0.56f, 0.42f, 0.32f }, { 0.27f, 0.18f, 0.12f }, { 0.62f, 0.49f, 0.39f }
    };
    Fan f;
    f.x = x; f.y = y; f.z = z;
    f.shirt = shirt[rand() % 6]; f.skin = skin[rand() % 4];
    f.phase = frand() * 2 * PI;
    fans.push_back(f);
}
void initFans() {
    fans.clear();
    for (int k = 0; k < 7; k++) {
        float top = 0.45f + k * 0.55f, d = k * 0.9f + 0.55f;
        for (float x = -16.0f; x <= 16.0f; x += 0.9f) { addFan(x, top, -9.5f - d); addFan(x, top, 9.5f + d); }
        for (float z = -9.0f; z <= 9.0f; z += 0.9f)   { addFan(-10.0f - d, top, z); addFan(10.0f + d, top, z); }
    }
}

// ----------------------------------------------------------------------------
//  Moving scenery
// ----------------------------------------------------------------------------
void drawFans() {
    float sp = 3.0f + excite * 9.0f, amp = 0.03f + excite * 0.28f;
    float dx = lookX - camX, dz = lookZ - camZ;
    for (size_t i = 0; i < fans.size(); i++) {
        const Fan& f = fans[i];
        if ((f.x - camX) * dx + (f.z - camZ) * dz < 0) continue;       // behind the camera
        float y = f.y + 0.18f + (sinf(globalT * sp + f.phase) * 0.5f + 0.5f) * amp;
        glColor3f(f.shirt.r, f.shirt.g, f.shirt.b);
        box(f.x, y + 0.26f, f.z, 0.40f, 0.50f, 0.28f);
        if (excite > 0.35f && f.phase > 3.0f) {
            box(f.x - 0.23f, y + 0.66f, f.z, 0.09f, 0.42f, 0.09f);
            box(f.x + 0.23f, y + 0.66f, f.z, 0.09f, 0.42f, 0.09f);
        }
        glColor3f(f.skin.r, f.skin.g, f.skin.b);
        glPushMatrix();
        glTranslatef(f.x, y + 0.65f, f.z);
        glScalef(0.13f, 0.16f, 0.13f);
        glCallList(listBallLow);
        glPopMatrix();
    }
    // Camera flashes, more of them when the crowd is excited
    if (fans.empty()) return;
    glDisable(GL_LIGHTING);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    int slot = (int)(globalT * 9.0f), n = 1 + (int)(excite * 12);
    for (int i = 0; i < n; i++) {
        const Fan& f = fans[(size_t)(hash2(slot, i) * (fans.size() - 1))];
        float a = 1.0f - fmodf(globalT * 9.0f, 1.0f);
        glPointSize(16); glBegin(GL_POINTS); glColor4f(0.8f, 0.9f, 1.0f, 0.30f * a); glVertex3f(f.x, f.y + 1.0f, f.z); glEnd();
        glPointSize(6);  glBegin(GL_POINTS); glColor4f(1, 1, 1, a);                  glVertex3f(f.x, f.y + 1.0f, f.z); glEnd();
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LIGHTING);
}

// Colour of an LED board at distance u along it: red/blue wave cut into chevrons
void ribbonColor(float u, float& r, float& g, float& b) {
    float w = 0.5f + 0.5f * sinf(u * 0.9f - globalT * 3.0f);
    float st = fmodf(u * 1.2f - globalT * 4.0f, 1.0f);
    if (st < 0) st += 1;
    float br = st < 0.5f ? 1.0f : 0.5f;
    r = lerpf(0.95f, 0.10f, w) * br;
    g = lerpf(0.18f, 0.45f, w) * br;
    b = lerpf(0.12f, 1.00f, w) * br;
    if (excite > 0.05f) {
        float e = excite * (0.6f + 0.4f * sinf(globalT * 30));
        r = lerpf(r, 1.0f, e); g = lerpf(g, 0.85f, e); b = lerpf(b, 0.2f, e);
    }
}
void ribbon(float x0, float z0, float x1, float z1, float y0, float y1, int segs) {
    float len = hdist(x0, z0, x1, z1);
    glBegin(GL_QUADS);
    for (int s = 0; s < segs; s++) {
        float t0 = s / (float)segs, t1 = (s + 1) / (float)segs, r, g, b;
        ribbonColor(t0 * len, r, g, b);
        glColor3f(r, g, b);
        glVertex3f(lerpf(x0, x1, t0), y0, lerpf(z0, z1, t0));
        glVertex3f(lerpf(x0, x1, t1), y0, lerpf(z0, z1, t1));
        glVertex3f(lerpf(x0, x1, t1), y1, lerpf(z0, z1, t1));
        glVertex3f(lerpf(x0, x1, t0), y1, lerpf(z0, z1, t0));
    }
    glEnd();
}
void drawRibbons() {
    glDisable(GL_LIGHTING);
    glColor3f(0.05f, 0.05f, 0.06f);
    boxMM(-9.6f, 0, -9.4f, 9.6f, 0.9f, -9.2f);
    boxMM(-9.6f, 0, 9.2f, 9.6f, 0.9f, 9.4f);
    boxMM(-9.75f, 0, -9.0f, -9.55f, 0.9f, 9.0f);
    boxMM(9.55f, 0, -9.0f, 9.75f, 0.9f, 9.0f);
    ribbon(-9.5f, -9.18f, 9.5f, -9.18f, 0.08f, 0.82f, 60);
    ribbon(9.5f, 9.18f, -9.5f, 9.18f, 0.08f, 0.82f, 60);
    ribbon(-9.53f, -8.9f, -9.53f, 8.9f, 0.08f, 0.82f, 56);
    ribbon(9.53f, 8.9f, 9.53f, -8.9f, 0.08f, 0.82f, 56);
    ribbon(-17.9f, -17.9f, 17.9f, -17.9f, 4.9f, 5.4f, 80);
    ribbon(17.9f, 17.9f, -17.9f, 17.9f, 4.9f, 5.4f, 80);
    ribbon(-17.9f, 17.9f, -17.9f, -17.9f, 4.9f, 5.4f, 80);
    ribbon(17.9f, -17.9f, 17.9f, 17.9f, 4.9f, 5.4f, 80);
    glEnable(GL_LIGHTING);
}

void formatClock(char* buf, size_t n, float t) {
    if (t < 10.0f && t > 0) snprintf(buf, n, "%.1f", t);
    else { int s = (int)ceilf(t); snprintf(buf, n, "%d:%02d", s / 60, s % 60); }
}

void drawJumbotron() {
    glDisable(GL_LIGHTING);
    glColor3f(0.07f, 0.07f, 0.09f);
    boxMM(-6.4f, 5.6f, -17.95f, 6.4f, 11.2f, -17.5f);
    glBegin(GL_QUADS);
    glColor3f(0.03f, 0.02f, 0.07f); glVertex3f(-6.1f, 5.9f, -17.48f); glVertex3f(6.1f, 5.9f, -17.48f);
    glColor3f(0.07f, 0.07f, 0.20f); glVertex3f(6.1f, 10.9f, -17.48f); glVertex3f(-6.1f, 10.9f, -17.48f);
    glEnd();
    ribbon(-6.1f, -17.46f, 6.1f, -17.46f, 5.95f, 6.3f, 40);

    glPushMatrix();
    glTranslatef(0, 0, -17.45f);
    char buf[32];
    if (gstate == MENU) {
        glColor3f(1.0f, 0.32f, 0.2f);
        strokeCentered(0, 8.6f, 1.15f, "STREET BOXING", 4);
        glColor3f(0.35f, 0.70f, 1.0f);
        strokeCentered(0, 7.0f, 0.9f, "1 v 1", 3);
    } else {
        glColor3f(1.0f, 0.35f, 0.25f); strokeCentered(-4.0f, 9.8f, 0.55f, "RED", 3);
        glColor3f(0.35f, 0.65f, 1.0f); strokeCentered(4.0f, 9.8f, 0.55f, "BLUE", 3);
        glColor3f(1, 1, 1);
        snprintf(buf, sizeof(buf), "%d", fg[0].score); strokeCentered(-4.0f, 7.0f, 2.0f, buf, 5);
        snprintf(buf, sizeof(buf), "%d", fg[1].score); strokeCentered(4.0f, 7.0f, 2.0f, buf, 5);
        formatClock(buf, sizeof(buf), roundTime);
        glColor3f(1.0f, 0.9f, 0.3f); strokeCentered(0, 8.3f, 1.1f, buf, 4);
        if (overtime) snprintf(buf, sizeof(buf), "OT"); else snprintf(buf, sizeof(buf), "ROUND %d", roundNo);
        glColor3f(0.8f, 0.85f, 1.0f); strokeCentered(0, 7.0f, 0.55f, buf, 3);
    }
    glPopMatrix();
    glEnable(GL_LIGHTING);
}

// --- ropes ---
// Each side of the ring is a damped spring. A fighter who hits the ropes stretches
// them at that spot, and the bulge follows a bell curve along the rope.
void hitRope(int side, float pos, float force) {
    ropes[side].pos = pos;
    ropes[side].vel = maxf(ropes[side].vel, force);
}
void updateRopes(float dt) {
    for (int i = 0; i < 4; i++) {
        Rope& r = ropes[i];
        r.vel += (-260.0f * r.amt - 7.0f * r.vel) * dt;
        r.amt = clampf(r.amt + r.vel * dt, -0.18f, 0.34f);
    }
}
void drawRopeSide(int side, float alpha) {
    static const Rgb c[4] = { { 0.86f, 0.14f, 0.11f }, { 0.92f, 0.92f, 0.95f }, { 0.92f, 0.92f, 0.95f }, { 0.14f, 0.36f, 0.90f } };
    const int N = 12;
    float sgn = (side == 0 || side == 2) ? -1.0f : 1.0f;
    for (int k = 0; k < 4; k++) {
        glColor4f(c[k].r, c[k].g, c[k].b, alpha);
        V3 prev = v3(0, 0, 0);
        for (int i = 0; i <= N; i++) {
            float s = -RING_HW + 2 * RING_HW * i / N, d = (s - ropes[side].pos) / 1.3f;
            float edge = 1.0f - powf(fabsf(s) / RING_HW, 4.0f);
            float off = sgn * (RING_HW + ropes[side].amt * expf(-d * d) * edge * (0.5f + k * 0.22f));
            float y = RING_Y + 0.36f + k * 0.33f - 0.02f * edge;
            V3 p = side < 2 ? v3(s, y, off) : v3(off, y, s);
            if (i > 0) limb(prev, p, 0.024f, 0.024f, 8);
            prev = p;
        }
    }
    // Vertical rope ties
    glColor4f(0.75f, 0.76f, 0.80f, alpha);
    for (int i = -1; i <= 1; i += 2) {
        float s = i * 1.6f, d = (s - ropes[side].pos) / 1.3f;
        float off = sgn * (RING_HW + ropes[side].amt * expf(-d * d) * 0.8f);
        V3 a = side < 2 ? v3(s, RING_Y + 0.35f, off) : v3(off, RING_Y + 0.35f, s), b = a;
        b.y = RING_Y + 1.36f;
        limb(a, b, 0.012f, 0.012f, 6);
    }
}
// Sides between the camera and the ring are drawn last and see-through.
bool ropeInFront(int side) {
    if (side == 0) return camZ < -RING_HW;
    if (side == 1) return camZ > RING_HW;
    if (side == 2) return camX < -RING_HW;
    return camX > RING_HW;
}

void drawBeams() {
    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    for (int i = 0; i < 6; i++) {
        float a = i * PI / 3 + PI / 6, lx = cosf(a) * 4.1f, lz = sinf(a) * 4.1f, ly = 6.65f;
        float sway = sinf(globalT * 0.7f + i * 1.7f) * (0.4f + excite * 1.4f);
        float tx = cosf(a) * 1.3f + sway, tz = sinf(a) * 1.3f - sway * 0.5f;
        glBegin(GL_TRIANGLE_FAN);
        if (i & 1) glColor4f(0.55f, 0.70f, 1.0f, 0.075f); else glColor4f(1.0f, 0.88f, 0.65f, 0.075f);
        glVertex3f(lx, ly, lz);
        glColor4f(1, 0.95f, 0.85f, 0.0f);
        for (int k = 0; k <= 18; k++) {
            float t = k * 2 * PI / 18;
            glVertex3f(tx + cosf(t) * 1.5f, RING_Y, tz + sinf(t) * 1.5f);
        }
        glEnd();
        glPointSize(13);
        glBegin(GL_POINTS); glColor4f(1.0f, 0.95f, 0.8f, 0.9f); glVertex3f(lx, ly, lz); glEnd();
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
}

// ----------------------------------------------------------------------------
//  Skeleton
// ----------------------------------------------------------------------------
const float THIGH = 0.43f, SHIN = 0.42f, UPPER_ARM = 0.29f, FOREARM = 0.27f;

// --- two-bone IK ---
// Only the hands and feet are animated. The elbow or knee is found with the law of
// cosines from the two bone lengths; "pole" picks the side the joint bends toward.
// A target that is out of reach is pulled back onto the limb's maximum length.
V3 solveJoint(V3 a, V3& t, float l1, float l2, V3 pole) {
    V3 d = t - a;
    float L = vlen(d), mx = (l1 + l2) * 0.998f;
    if (L > mx) { d = d * (mx / L); t = a + d; L = mx; }
    if (L < 0.06f) L = 0.06f;
    V3 n = vnorm(d);
    float c = clampf((l1 * l1 + L * L - l2 * l2) / (2 * l1 * L), -1, 1);
    V3 side = vnorm(pole - n * dot(pole, n));
    return a + n * (c * l1) + side * (sqrtf(1 - c * c) * l1);
}

// Chest space -> body space: roll, then lean forward, then twist around the spine
V3 chestPoint(const Pose& p, V3 v) {
    float c = cosf(p.roll), s = sinf(p.roll);
    v = v3(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
    c = cosf(p.lean); s = sinf(p.lean);
    v = v3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
    c = cosf(p.twist); s = sinf(p.twist);
    return p.hip + v3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

// Fills in shoulders, elbows, hips and knees once hip, spine, wrists and ankles are set
void finishPose(Pose& p, float elbowOut) {
    for (int i = 0; i < 2; i++) {
        float sd = i == 0 ? 1.0f : -1.0f;
        p.sh[i] = chestPoint(p, v3(sd * 0.205f, 0.435f, 0));
        p.el[i] = solveJoint(p.sh[i], p.wr[i], UPPER_ARM, FOREARM, v3(sd * (0.35f + elbowOut), -1.0f + elbowOut, -0.15f));
        p.hj[i] = p.hip + v3(sd * 0.095f, -0.03f, 0);
        p.kn[i] = solveJoint(p.hj[i], p.an[i], THIGH, SHIN, v3(sd * 0.28f, 0.1f, 1));
    }
}

// Extension of a punch over its life: fast out, short hold, slower back
float punchReach(float p, float hitA) {
    if (p < hitA) return smooth(p / hitA);
    if (p < hitA + 0.14f) return 1.0f;
    return 1.0f - smooth((p - hitA - 0.14f) / (0.86f - hitA));
}

float punchProg(const Fighter& f) {
    if (f.punchType == P_NONE) return 0;
    return clampf(1.0f - f.punchT / PUNCH[f.punchType].dur, 0, 1);
}

Pose fighterPose(const Fighter& f, int idx) {
    Pose p;
    bool celebrate = gstate == GAMEOVER && idx == winnerIdx && !f.knockedDown;
    bool gloomy = gstate == GAMEOVER && idx != winnerIdx && !f.knockedDown;
    bool sitting = gstate == BREAK;
    float slip = f.dodgeT > 0 ? sinf(clampf(f.dodgeT / 0.34f, 0, 1) * PI) : 0;
    float stun = clampf(f.stunT * 3.0f, 0, 1), tired = 1.0f - clampf(f.stamina / 35.0f, 0, 1);
    float breathe = sinf(globalT * (2.2f + tired * 3.0f) + idx) * (0.006f + tired * 0.010f);
    float bounce = fabsf(sinf(f.animT)) * 0.025f * (1 - stun);

    p.hip = v3(slip * f.dodgeSide * 0.24f, 0.885f + bounce + breathe - slip * 0.20f - (f.guarding ? 0.05f : 0), 0);
    p.twist = -0.42f; p.lean = 0.13f; p.roll = slip * f.dodgeSide * -0.40f;
    p.headPitch = 6; p.headRoll = 0;

    // Feet: orthodox stance, stepping along the direction of travel
    float s = sinf(f.facing), c = cosf(f.facing);
    float fwd = clampf((f.vx * s + f.vz * c) / 3.2f, -1, 1), lat = clampf((f.vx * c - f.vz * s) / 3.2f, -1, 1);
    for (int i = 0; i < 2; i++) {
        float ph = f.animT + i * PI, st = sinf(ph) * 0.17f, lift = maxf(0.0f, cosf(ph)) * 0.07f * f.moveAmt;
        V3 base = i == 0 ? v3(0.13f, 0.09f, 0.19f) : v3(-0.15f, 0.10f, -0.20f);
        p.an[i] = base + v3(lat * st, lift, fwd * st);
    }

    // Gloves in guard; +x is the lead (left) hand
    V3 g0 = v3(0.13f, 1.40f + breathe, 0.40f), g1 = v3(-0.12f, 1.41f + breathe, 0.29f);
    if (f.guarding) {
        float k = f.guardShake * sinf(globalT * 60) * 0.02f;
        g0 = v3(0.085f + k, 1.52f, 0.30f - f.guardShake * 0.06f); g1 = v3(-0.085f + k, 1.52f, 0.29f - f.guardShake * 0.06f);
        p.twist = -0.12f; p.lean = 0.22f;
    }
    if (tired > 0.3f && !f.guarding) { g0.y -= 0.12f * tired; g1.y -= 0.10f * tired; p.lean += 0.08f * tired; }
    float elbowOut = 0;

    // --- punches ---
    // The glove travels on a curve from the guard to the opponent's head and the hips
    // step in just enough to close the gap, so the glove really lands on the target.
    if (f.punchType != P_NONE) {
        const PunchDef& d = PUNCH[f.punchType];
        float prog = punchProg(f), u = punchReach(prog, d.hitA);
        float aimZ = clampf(f.oppDist, 0.7f, 1.35f) - 0.20f;
        float arm = f.punchType == P_JAB ? 0.60f : (f.punchType == P_CROSS ? 0.64f : 0.44f);
        float lunge = clampf(aimZ - arm, 0, 0.55f) * u;
        p.hip.z += lunge; p.an[0].z += lunge * 0.9f; p.an[1].z += lunge * 0.35f;
        V3 aim = v3(0, 1.53f, aimZ);
        if (f.punchType == P_JAB) {
            g0 = mix(g0, aim, u); p.twist = lerpf(p.twist, -0.85f, u); p.lean += 0.06f * u;
        } else if (f.punchType == P_CROSS) {
            g1 = mix(g1, aim, u); p.twist = lerpf(p.twist, 0.70f, u); p.lean += 0.12f * u;
        } else if (f.punchType == P_HOOK) {
            g1 = bezier(g1, v3(-0.75f, 1.50f, aimZ * 0.55f), v3(0.02f, 1.54f, aimZ), u);
            p.twist = lerpf(-0.75f, 0.95f, u); elbowOut = 0.95f * u;
            p.roll += 0.10f * u;
        } else {
            g0 = bezier(g0, v3(0.20f, 0.85f, aimZ * 0.45f), v3(0.02f, 1.56f, aimZ), u);
            float dip = sinf(clampf(prog / d.hitA, 0, 1) * PI);
            p.hip.y -= 0.13f * dip; p.twist = lerpf(p.twist, 0.35f - dip * 0.3f, u); p.lean += 0.10f - 0.18f * u;
        }
    } else if (f.charging) {
        float k = smooth(f.charge / 0.35f), shake = f.charge > HOOK_HI ? sinf(globalT * 70) * 0.012f : 0;
        g1 = mix(g1, v3(-0.44f + shake, 1.34f, -0.02f), k);
        p.twist = lerpf(p.twist, -0.95f, k); p.hip.y -= 0.05f * k; elbowOut = 0.7f * k;
    }

    // Getting hit: head whips back, body folds, gloves drop
    p.lean -= f.headSnap * 0.26f; p.hip.z -= f.headSnap * 0.05f;
    p.lean += f.bodySnap * 0.30f;
    p.headPitch -= f.headSnap * 42; p.headRoll = f.headSnap * f.snapSide * 26;
    if (stun > 0) {
        g0 = mix(g0, v3(0.24f, 1.18f, 0.32f), stun * 0.8f); g1 = mix(g1, v3(-0.25f, 1.16f, 0.26f), stun * 0.8f);
        p.roll += sinf(globalT * 9) * 0.10f * stun;
    }

    if (celebrate) {
        float j = fabsf(sinf(globalT * 5));
        p.twist = 0; p.lean = -0.05f; p.hip.y = 0.88f + j * 0.05f;
        g0 = v3(0.30f, 1.98f + j * 0.05f, 0.06f); g1 = v3(-0.30f, 1.98f + (1 - j) * 0.05f, 0.06f);
        p.headPitch = -14; p.an[0] = v3(0.15f, 0.09f, 0.02f); p.an[1] = v3(-0.15f, 0.09f, 0.02f);
        elbowOut = 0.5f;
    } else if (gloomy) {
        p.twist = 0; p.lean = 0.12f; p.headPitch = 26;
        g0 = v3(0.25f, 0.92f, 0.10f); g1 = v3(-0.25f, 0.92f, 0.10f);
        p.an[0] = v3(0.12f, 0.09f, 0.03f); p.an[1] = v3(-0.12f, 0.09f, -0.03f);
    } else if (sitting) {
        p.hip = v3(0, 0.56f + breathe, 0); p.twist = 0; p.lean = 0.10f; p.headPitch = 2; p.roll = 0;
        p.an[0] = v3(0.20f, 0.09f, 0.42f); p.an[1] = v3(-0.20f, 0.09f, 0.42f);
        g0 = v3(0.25f, 0.66f, 0.40f); g1 = v3(-0.25f, 0.66f, 0.40f);
    }

    // Falling and lying on the canvas; the body itself is tipped over in drawFighter
    if (f.fall > 0) {
        float k = smooth(f.fall), push = f.rise * 0.35f * k;
        p.hip = mix(p.hip, v3(0, 0.90f, 0.02f + push * 0.4f), k);
        p.twist *= 1 - k; p.lean = lerpf(p.lean, push, k); p.roll *= 1 - k;
        p.headPitch = lerpf(p.headPitch, push * 60, k);
        p.an[0] = mix(p.an[0], v3(0.19f, 0.10f, 0.02f), k); p.an[1] = mix(p.an[1], v3(-0.17f, 0.20f, 0.17f * k), k);
        g0 = mix(g0, v3(0.58f, 1.30f, 0.02f), k); g1 = mix(g1, v3(-0.50f, 1.12f, 0.03f), k);
        elbowOut = lerpf(elbowOut, 0.6f, k);
    }
    p.wr[0] = g0; p.wr[1] = g1;
    finishPose(p, elbowOut);
    p.head = chestPoint(p, v3(0, 0.665f, 0.015f - f.headSnap * 0.06f));
    if (f.guarding) p.head.y -= 0.02f;
    return p;
}

Pose refereePose(const Referee& r) {
    Pose p;
    p.hip = v3(0, 0.90f + fabsf(sinf(r.animT)) * 0.015f, 0);
    p.twist = 0; p.lean = 0.05f; p.roll = 0; p.headPitch = 4; p.headRoll = 0;
    for (int i = 0; i < 2; i++) {
        float ph = r.animT + i * PI;
        p.an[i] = v3(i == 0 ? 0.12f : -0.12f, 0.09f + maxf(0.0f, cosf(ph)) * 0.07f * r.moveAmt, sinf(ph) * 0.20f * r.moveAmt);
    }
    V3 a = v3(0.24f, 0.98f, 0.20f), b = v3(-0.24f, 0.98f, 0.20f);
    float out = 0;
    if (r.mode == R_START) {                       // both arms out, then chop together
        float k = smooth(1.0f - introT / 0.5f);
        a = v3(lerpf(0.55f, 0.10f, k), 1.40f, lerpf(0.25f, 0.48f, k));
        b = v3(lerpf(-0.55f, -0.10f, k), 1.40f, lerpf(0.25f, 0.48f, k));
    } else if (r.mode == R_COUNT) {                // counting hand swings down on every number
        float k = clampf(countT / COUNT_STEP, 0, 1);
        b = v3(-0.22f, lerpf(1.95f, 1.15f, smooth(k * 2.5f)), 0.35f);
        a = v3(0.45f, 1.05f, 0.05f);
        p.lean = 0.25f;
    } else if (r.mode == R_RAISE) {
        b = v3(-0.36f, 1.98f, 0.05f);
        p.headPitch = -6;
    } else if (r.mode == R_WAVE) {
        float k = sinf(globalT * 11) * 0.36f;
        a = v3(k, 1.86f, 0.24f); b = v3(-k, 1.80f, 0.30f); out = 0.6f;
    }
    p.wr[0] = a; p.wr[1] = b;
    finishPose(p, out);
    p.head = chestPoint(p, v3(0, 0.665f, 0.015f));
    return p;
}

// ============================================================================
//  REQUIREMENT 4 - player object built from many shapes
//  One jointed body for both boxers and the referee. The boxer the player moves
//  is drawn from ellipsoids, tapered cylinders and cubes placed on the skeleton.
// ============================================================================
void drawHead(const Pose& p, const Look& k, float hurt, float flash) {
    glPushMatrix();
    glTranslatef(p.head.x, p.head.y, p.head.z);
    glRotatef(p.twist * DEG * 0.35f, 0, 1, 0);
    glRotatef(p.headRoll, 0, 0, 1);
    glRotatef(p.headPitch, 1, 0, 0);
    Rgb sk = { lerpf(k.skin.r, 1, flash * 0.5f), lerpf(k.skin.g, 0.45f, flash * 0.5f), lerpf(k.skin.b, 0.4f, flash * 0.5f) };
    col(sk);
    ball(0, 0.02f, 0, 0.103f, 0.130f, 0.115f);                 // skull
    ball(0, -0.055f, 0.018f, 0.080f, 0.082f, 0.088f);          // jaw
    ball(0, -0.012f, 0.120f, 0.018f, 0.026f, 0.022f);          // nose
    for (int s = -1; s <= 1; s += 2) ball(s * 0.103f, 0.0f, -0.005f, 0.018f, 0.032f, 0.024f);
    if (!shadowPass) {
        for (int s = -1; s <= 1; s += 2) {
            col(0.96f, 0.96f, 0.96f); ball(s * 0.040f, 0.022f, 0.098f, 0.022f, 0.015f, 0.014f);
            col(0.06f, 0.04f, 0.03f); ball(s * 0.040f, 0.022f, 0.109f, 0.010f, 0.011f, 0.008f);
            col(k.hair); glPushMatrix(); glTranslatef(s * 0.042f, 0.050f, 0.103f); glRotatef(s * -12.0f, 0, 0, 1); box(0, 0, 0, 0.046f, 0.011f, 0.016f); glPopMatrix();
        }
        col(0.45f, 0.16f, 0.14f); box(0, -0.062f, 0.101f, 0.046f, 0.010f, 0.012f);
        // Swelling and a cut show up as the fighter loses health
        if (hurt > 0.40f) { col(sk.r * 0.78f, sk.g * 0.42f, sk.b * 0.45f); ball(0.052f, 0.000f, 0.088f, 0.030f, 0.024f, 0.022f); }
        if (hurt > 0.65f) { col(sk.r * 0.70f, sk.g * 0.35f, sk.b * 0.42f); ball(-0.044f, 0.032f, 0.092f, 0.030f, 0.020f, 0.022f);
                            col(0.62f, 0.05f, 0.05f); box(-0.050f, 0.062f, 0.104f, 0.030f, 0.007f, 0.010f); }
    }
    col(k.hair);
    ball(0, 0.052f, -0.016f, 0.107f, 0.108f, 0.112f);
    if (k.beard) ball(0, -0.085f, 0.030f, 0.074f, 0.056f, 0.080f);
    glPopMatrix();
}

void drawGlove(V3 wrist, V3 elbow, const Look& k, float glow) {
    glPushMatrix();
    glTranslatef(wrist.x, wrist.y, wrist.z);
    orient(wrist - elbow);
    col(k.trim); glPushMatrix(); glTranslatef(0, 0, -0.085f); gluCylinder(quad, 0.056, 0.062, 0.075, 12, 1); glPopMatrix();
    if (!shadowPass) specOn(60, 0.7f);
    col(lerpf(k.main.r, 1.0f, glow), lerpf(k.main.g, 0.82f, glow), lerpf(k.main.b, 0.25f, glow));
    ball(0, 0, 0.055f, 0.088f, 0.092f, 0.108f);
    ball(0, 0.034f, 0.085f, 0.078f, 0.060f, 0.075f);
    ball(0.0f, 0.062f, 0.030f, 0.030f, 0.034f, 0.058f);        // thumb
    if (!shadowPass) specOff();
    glPopMatrix();
}

void drawHuman(const Pose& p, const Look& k, float hurt, float flash, float glow) {
    Rgb sk = { lerpf(k.skin.r, 1, flash * 0.35f), lerpf(k.skin.g, 0.5f, flash * 0.35f), lerpf(k.skin.b, 0.45f, flash * 0.35f) };

    // Legs
    for (int i = 0; i < 2; i++) {
        V3 toe = p.an[i] + v3(i == 0 ? 0.02f : -0.02f, 0, 0);
        if (k.referee) {
            col(k.main);
            limb(p.hj[i], p.kn[i], 0.095f, 0.070f); ball(p.kn[i], 0.070f); limb(p.kn[i], p.an[i], 0.070f, 0.060f);
        } else {
            col(sk);
            limb(p.hj[i], p.kn[i], 0.090f, 0.062f); ball(p.kn[i], 0.063f);
            limb(p.kn[i], p.an[i], 0.060f, 0.042f);
            V3 calf = mix(p.kn[i], p.an[i], 0.32f); ball(calf.x, calf.y, calf.z - 0.018f, 0.058f, 0.10f, 0.058f);
            // boot shaft with a contrasting cuff, then the trunk leg
            V3 top = mix(p.kn[i], p.an[i], 0.48f);
            col(k.shoe); limb(top, p.an[i], 0.063f, 0.056f);
            col(k.trim); limb(mix(p.kn[i], p.an[i], 0.43f), top, 0.066f, 0.066f);
            V3 hem = mix(p.hj[i], p.kn[i], 0.72f);
            col(k.main); limb(p.hj[i], hem, 0.122f, 0.128f, 16);
            col(k.trim); limb(mix(p.hj[i], p.kn[i], 0.66f), hem, 0.131f, 0.131f, 16);
        }
        col(k.shoe);
        ball(toe.x, toe.y - 0.035f, toe.z + 0.055f, 0.055f, 0.052f, 0.125f);
        if (!shadowPass) { col(0.92f, 0.92f, 0.92f); box(toe.x, toe.y - 0.078f, toe.z + 0.055f, 0.10f, 0.018f, 0.23f); }
    }

    // Torso, drawn in chest space
    glPushMatrix();
    glTranslatef(p.hip.x, p.hip.y, p.hip.z);
    glRotatef(p.twist * DEG, 0, 1, 0);
    glRotatef(p.lean * DEG, 1, 0, 0);
    glRotatef(p.roll * DEG, 0, 0, 1);
    if (k.referee) {
        col(k.main); ball(0, 0, 0, 0.165f, 0.13f, 0.125f);
        col(0.93f, 0.93f, 0.95f);
        ball(0, 0.20f, 0, 0.170f, 0.20f, 0.120f); ball(0, 0.36f, 0, 0.198f, 0.135f, 0.122f);
        if (!shadowPass) {
            col(0.07f, 0.07f, 0.09f);
            for (int s = -2; s <= 2; s++) {
                float x = s * 0.068f, bulge = 0.124f * sqrtf(1 - x * x / 0.045f);
                box(x, 0.24f, 0, 0.030f, 0.34f, bulge * 2 + 0.006f);
            }
            ball(-0.030f, 0.462f, 0.095f, 0.030f, 0.020f, 0.015f); ball(0.030f, 0.462f, 0.095f, 0.030f, 0.020f, 0.015f);
        }
    } else {
        col(k.main); ball(0, -0.02f, 0, 0.178f, 0.145f, 0.140f);
        col(sk);
        ball(0, 0.185f, 0, 0.142f, 0.190f, 0.098f);                               // waist
        ball(0, 0.350f, -0.005f, 0.196f, 0.150f, 0.118f);                         // rib cage
        ball(0, 0.475f, -0.015f, 0.130f, 0.058f, 0.072f);                         // traps
        for (int s = -1; s <= 1; s += 2) {
            ball(s * 0.078f, 0.375f, 0.074f, 0.084f, 0.066f, 0.048f);             // chest
            if (!shadowPass) for (int r = 0; r < 3; r++) ball(s * 0.036f, 0.155f + r * 0.062f, 0.080f, 0.034f, 0.029f, 0.022f);   // abs
        }
        // waistband and buckle
        col(k.trim);
        glPushMatrix(); glTranslatef(0, 0.040f, 0); glScalef(1, 1, 0.78f); glRotatef(-90, 1, 0, 0); gluCylinder(quad, 0.176, 0.160, 0.070, 20, 1); glPopMatrix();
        if (!shadowPass) { col(1.0f, 0.82f, 0.25f); box(0, 0.075f, 0.130f, 0.10f, 0.050f, 0.016f); }
    }
    glPopMatrix();

    V3 neck = chestPoint(p, v3(0, 0.46f, 0));
    col(sk); limb(neck, p.head, 0.066f, 0.058f);
    drawHead(p, k, hurt, flash);

    // Arms
    for (int i = 0; i < 2; i++) {
        if (k.referee) col(0.93f, 0.93f, 0.95f); else col(sk);
        ball(p.sh[i], k.referee ? 0.068f : 0.086f);
        limb(p.sh[i], p.el[i], k.referee ? 0.062f : 0.064f, 0.048f);
        V3 bic = mix(p.sh[i], p.el[i], 0.5f);
        if (!k.referee) ball(bic, 0.062f);
        col(sk);
        ball(p.el[i], 0.047f);
        limb(p.el[i], p.wr[i], 0.050f, 0.036f);
        if (k.referee) { col(0.45f, 0.72f, 0.92f); ball(p.wr[i], 0.052f); }        // latex gloves
        else drawGlove(p.wr[i], p.el[i], k, glow);
    }
}

float gloveGlow(const Fighter& f, int idx) {
    if (gstate == GAMEOVER && idx == winnerIdx) return 0.8f;
    if (f.parryT > 0 || f.counterT > 0) return 0.85f;
    if (f.charging && f.charge >= HOOK_LO && f.charge <= HOOK_HI) return 0.9f;
    if (f.punchType == P_HOOK && f.perfect) return 0.9f;
    return 0;
}

void drawFighter(const Fighter& f, int idx) {
    glPushMatrix();
    glTranslatef(f.x, f.y, f.z);
    glRotatef(f.facing * DEG, 0, 1, 0);
    if (f.fall > 0) {
        float k = f.fall * f.fall * (f.knockedDown ? 1.0f : f.fall);   // accelerate toward the canvas
        glTranslatef(0, 0.115f * k, 0);
        glRotatef(-87.0f * k, 1, 0, 0);
    }
    drawHuman(fighterPose(f, idx), looks[idx], 1.0f - f.hp / f.maxHp, shadowPass ? 0 : f.hitFlash, gloveGlow(f, idx));
    glPopMatrix();
}
void drawReferee() {
    glPushMatrix();
    glTranslatef(ref.x, RING_Y, ref.z);
    glRotatef(ref.facing * DEG, 0, 1, 0);
    drawHuman(refereePose(ref), looks[2], 0, 0, 0);
    glPopMatrix();
}
void drawPeople() {
    drawFighter(fg[0], 0);
    drawFighter(fg[1], 1);
    drawReferee();
}

// --- planar shadows ---
// The people are drawn a second time through a matrix that projects every vertex from
// the lamp L onto the canvas plane y = h. The stencil buffer lets each pixel darken only
// once, otherwise overlapping arms and legs would leave darker patches.
void drawShadows() {
    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
    if (hasStencil) {
        const float L[3] = { 0.0f, 9.0f, 3.2f }, h = RING_Y + 0.014f, d = L[1] - h;
        GLfloat m[16] = { d, 0, 0, 0,   -L[0], -h, -L[2], -1,   0, 0, d, 0,   L[0] * h, h * L[1], L[2] * h, L[1] };
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_EQUAL, 0, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
        glColor4f(0.02f, 0.03f, 0.08f, 0.50f);
        glPushMatrix();
        glMultMatrixf(m);
        shadowPass = true;
        drawPeople();
        shadowPass = false;
        glPopMatrix();
        glDisable(GL_STENCIL_TEST);
    } else {
        float px[3] = { fg[0].x, fg[1].x, ref.x }, pz[3] = { fg[0].z, fg[1].z, ref.z };
        for (int i = 0; i < 3; i++) {
            glBegin(GL_TRIANGLE_FAN);
            glColor4f(0, 0, 0, 0.55f); glVertex3f(px[i], RING_Y + 0.014f, pz[i]);
            glColor4f(0, 0, 0, 0);
            for (int k = 0; k <= 24; k++) glVertex3f(px[i] + cosf(k * PI / 12) * 0.6f, RING_Y + 0.014f, pz[i] + sinf(k * PI / 12) * 0.6f);
            glEnd();
        }
    }
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
}

void drawFloorMarks() {
    if (gstate == BREAK || gstate == GAMEOVER) return;
    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
    float pulse = 0.50f + 0.2f * sinf(globalT * 6);
    for (int i = 0; i < 2; i++) {
        if (fg[i].knockedDown) continue;
        const Rgb& c = looks[i].main;
        glColor4f(c.r, c.g, c.b, pulse);
        floorRing(fg[i].x, fg[i].z, 0.46f, 0.53f, RING_Y + 0.010f);
    }
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
}

void drawStools() {
    if (gstate != BREAK) return;
    for (int i = 0; i < 2; i++) {
        col(looks[i].main);
        ball(fg[i].x, RING_Y + 0.42f, fg[i].z, 0.20f, 0.05f, 0.20f);
        col(0.55f, 0.57f, 0.62f);
        for (int k = 0; k < 4; k++) {
            float a = k * PI / 2 + PI / 4;
            limb(v3(fg[i].x + cosf(a) * 0.10f, RING_Y + 0.40f, fg[i].z + sinf(a) * 0.10f),
                 v3(fg[i].x + cosf(a) * 0.19f, RING_Y, fg[i].z + sinf(a) * 0.19f), 0.018f, 0.018f, 6);
        }
    }
}

// ----------------------------------------------------------------------------
//  Effects in the world
// ----------------------------------------------------------------------------
void drawTrails() {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    for (int i = 0; i < 2; i++) {
        const Fighter& f = fg[i];
        if (f.trailN < 2) continue;
        Rgb c = looks[i].main;
        if (f.perfect || f.counterT > 0) { c.r = 1.0f; c.g = 0.8f; c.b = 0.25f; }
        glBegin(GL_QUAD_STRIP);
        for (int k = 0; k < f.trailN; k++) {
            float a = 1.0f - k / (float)(f.trailN - 1);
            glColor4f(c.r, c.g, c.b, 0.55f * a);
            glVertex3f(f.trail[k].x, f.trail[k].y + 0.085f * a, f.trail[k].z);
            glVertex3f(f.trail[k].x, f.trail[k].y - 0.085f * a, f.trail[k].z);
        }
        glEnd();
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void drawEffects() {
    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
    drawTrails();
    // Impact star: spikes that always face the camera
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float yaw = atan2f(camX - lookX, camZ - lookZ) * DEG;
    for (size_t i = 0; i < impacts.size(); i++) {
        const Impact& m = impacts[i];
        float a = m.life / m.maxLife, r = m.size * (1.25f - a * 0.7f);
        glPushMatrix();
        glTranslatef(m.x, m.y, m.z);
        glRotatef(yaw, 0, 1, 0);
        glRotatef(m.rot, 0, 0, 1);
        glBegin(GL_TRIANGLES);
        for (int k = 0; k < 10; k++) {
            float t = k * PI / 5, len = (k & 1) ? r * 0.55f : r;
            glColor4f(1, 1, 1, a);
            glVertex3f(cosf(t - 0.22f) * r * 0.22f, sinf(t - 0.22f) * r * 0.22f, 0.25f);
            glVertex3f(cosf(t + 0.22f) * r * 0.22f, sinf(t + 0.22f) * r * 0.22f, 0.25f);
            glColor4f(m.c.r, m.c.g, m.c.b, 0);
            glVertex3f(cosf(t) * len, sinf(t) * len, 0.25f);
        }
        glEnd();
        glPopMatrix();
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (size_t i = 0; i < parts.size(); i++) {
        const Particle& q = parts[i];
        glPointSize(q.sz);
        glBegin(GL_POINTS);
        glColor4f(q.r, q.g, q.b, clampf(q.life / q.maxLife * 1.5f, 0, 1));
        glVertex3f(q.x, q.y, q.z);
        glEnd();
    }
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
}

// Speech bubble with the referee's count
void drawCountBubble() {
    if (countNum < 1 || stopWinner >= 0 || gstate == GAMEOVER) return;
    if (!fg[0].knockedDown && !fg[1].knockedDown) return;
    char s[16];
    snprintf(s, sizeof(s), "%d!", countNum);
    float yaw = atan2f(camX - ref.x, camZ - ref.z) * DEG, pop = 1.15f + 0.45f * maxf(0.0f, 1 - countT / 0.15f);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glPushMatrix();
    glTranslatef(ref.x, RING_Y + 2.26f, ref.z);
    glRotatef(yaw, 0, 1, 0);
    glScalef(pop, pop, pop);
    glColor4f(0.98f, 0.98f, 0.96f, 0.96f);
    glBegin(GL_TRIANGLES);
    glVertex3f(-0.10f, -0.15f, 0); glVertex3f(0.10f, -0.15f, 0); glVertex3f(0, -0.34f, 0);
    glEnd();
    roundRect(-0.36f, -0.22f, 0.72f, 0.46f, 0.12f, true);
    glLineWidth(2.5f);
    glColor3f(0.1f, 0.1f, 0.12f);
    roundRect(-0.36f, -0.22f, 0.72f, 0.46f, 0.12f, false);
    glColor3f(0.85f, 0.12f, 0.10f);
    strokeCentered(0, -0.13f, 0.28f, s, 4);
    glPopMatrix();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
}

// ----------------------------------------------------------------------------
//  Match flow
// ----------------------------------------------------------------------------
void initLooks() {
    const Look red   = { { 0.76f, 0.53f, 0.39f }, { 0.86f, 0.13f, 0.10f }, { 0.96f, 0.93f, 0.86f }, { 0.13f, 0.09f, 0.07f }, { 0.93f, 0.93f, 0.95f }, false, false };
    const Look blue  = { { 0.44f, 0.29f, 0.20f }, { 0.12f, 0.33f, 0.88f }, { 0.95f, 0.78f, 0.25f }, { 0.05f, 0.04f, 0.04f }, { 0.12f, 0.13f, 0.18f }, false, true };
    const Look judge = { { 0.72f, 0.52f, 0.40f }, { 0.09f, 0.09f, 0.12f }, { 0.10f, 0.10f, 0.12f }, { 0.36f, 0.33f, 0.31f }, { 0.05f, 0.05f, 0.06f }, true, false };
    looks[0] = red; looks[1] = blue; looks[2] = judge;
}

void clearAction(Fighter& f) {
    f.vx = f.vz = f.kx = f.kz = 0;
    f.guarding = f.charging = false;
    f.charge = f.stunT = f.punchT = f.dodgeT = f.counterT = f.parryT = f.graceT = 0;
    f.punchType = P_NONE; f.trailN = 0;
    f.combo = 0; f.comboT = 0;
    f.knockedDown = false; f.fall = f.rise = 0;
    f.headSnap = f.bodySnap = f.hitFlash = f.guardShake = 0;
}
void placeFighters(float gap) {
    for (int i = 0; i < 2; i++) {
        clearAction(fg[i]);
        fg[i].x = i == 0 ? -gap : gap; fg[i].y = RING_Y; fg[i].z = 0;
        fg[i].facing = i == 0 ? PI * 0.5f : -PI * 0.5f;
        fg[i].oppDist = gap * 2;
    }
    ref.x = 0; ref.z = -1.5f; ref.facing = 0; ref.mode = R_START;
}
void clearInput() {
    memset(keyDown, 0, sizeof(keyDown));
    memset(specDown, 0, sizeof(specDown));
    jabBuf = upperBuf = dodgeBuf = 0;
    hookHeld = hookReleased = spaceHit = false;
}

void beginRound() {
    placeFighters(1.55f);
    for (int i = 0; i < 2; i++) { roundBase[i] = fg[i].score; fg[i].stamina = 100; }
    roundTime = overtime ? OT_LEN : ROUND_LEN;
    introT = 1.9f;
    freezeT = slowT = 0; timeScale = 1;
    stopWinner = -1; camAng = 0;
    aiQueue.clear(); aiGuardT = 0; aiAttackCD = 1.0f; aiThinkT = 0;
    clearInput();
    gstate = PLAYING;
    char s[32];
    snprintf(s, sizeof(s), "ROUND %d", roundNo);
    if (overtime) showMsg("OVERTIME", 1.0f, 0.4f, 0.3f, "Sudden death: any knockdown wins");
    else showMsg(s, 1.0f, 0.85f, 0.3f, roundNo == ROUNDS ? "Final round" : "");
}

void startGame() {
    fg[0] = Fighter(); fg[1] = Fighter(); ref = Referee();
    for (int i = 0; i < 2; i++) fg[i].hp = fg[i].ghostHp = fg[i].maxHp = 165;
    memset(roundPts, 0, sizeof(roundPts));
    overtime = false; roundNo = 1; winnerIdx = -1;
    parts.clear(); floats.clear(); impacts.clear();
    showControls = false; excite = 0.5f;
    beginRound();
    // the camera sweeps in from the side
    camX = -6.5f; camY = 5.2f; camZ = 6.5f;
}

void saveRoundPoints() {
    int r = overtime ? ROUNDS : roundNo - 1;
    for (int i = 0; i < 2; i++) roundPts[r][i] = fg[i].score - roundBase[i];
}

void finishBout(int w, const std::string& reason) {
    saveRoundPoints();
    gstate = GAMEOVER;
    winnerIdx = w; winReason = reason;
    selBtn = 0; showControls = false;
    bigMsgT = subMsgT = 0; slowT = 0; timeScale = 1;
    for (int i = 0; i < 2; i++) {
        fg[i].charging = fg[i].guarding = false;
        fg[i].punchType = P_NONE; fg[i].punchT = fg[i].stunT = 0; fg[i].trailN = 0;
        fg[i].vx = fg[i].vz = fg[i].kx = fg[i].kz = 0;
    }
    excite = 1; confettiT = 0;
    playSound(S_BELL);
}

// The referee waves the fight off; the result screen follows a moment later
void stopBout(int w, const char* reason) {
    if (stopWinner >= 0) return;
    stopWinner = w; stopReason = reason; koT = 2.6f;
    aiQueue.clear();
    playSound(S_CROWD);
}

void endRound() {
    playSound(S_BELL);
    if (!overtime && roundNo < ROUNDS) {
        saveRoundPoints();
        gstate = BREAK; breakT = BREAK_LEN; selBtn = 0;
        placeFighters(3.80f);
        for (int i = 0; i < 2; i++) { fg[i].z = -3.80f; fg[i].facing = i == 0 ? PI * 0.25f : -PI * 0.25f; }
        ref.mode = R_WATCH;
        bigMsgT = subMsgT = 0;
        return;
    }
    if (fg[0].score == fg[1].score && !overtime) {
        saveRoundPoints();
        overtime = true;
        beginRound();
        return;
    }
    finishBout(fg[0].score > fg[1].score ? 0 : (fg[1].score > fg[0].score ? 1 : -1), "Points decision");
}

// ----------------------------------------------------------------------------
//  Punches and hits
// ----------------------------------------------------------------------------
bool canAct(const Fighter& f) { return !f.knockedDown && f.fall <= 0 && f.stunT <= 0 && f.punchT <= 0 && f.dodgeT <= 0; }

bool startPunch(int idx, int type, float charge = 0) {
    Fighter& f = fg[idx];
    if (!canAct(f)) return false;
    float cost = PUNCH[type].cost + charge * 8;
    if (f.stamina < cost) { if (idx == 0) setSub("Too tired - back off and breathe"); return false; }
    f.stamina -= cost;
    f.punchType = f.lastPunch = type;
    f.punchT = PUNCH[type].dur;
    f.punchCharge = charge;
    f.perfect = type == P_HOOK && charge >= HOOK_LO && charge <= HOOK_HI;
    f.punchHit = f.guarding = f.charging = false;
    f.trailN = 0; f.sincePunch = 0;
    f.punchSeq++; f.thrown++;
    playSound(S_WHOOSH);
    return true;
}

bool startSlip(int idx, float side) {
    Fighter& f = fg[idx];
    if (!canAct(f) || f.dodgeCD > 0 || f.stamina < 12) return false;
    f.stamina -= 12;
    f.dodgeT = 0.34f; f.dodgeCD = 0.75f; f.dodgeSide = side;
    f.charging = f.guarding = false;
    return true;
}

void knockDown(int down, bool heavy) {
    Fighter& o = fg[down];
    Fighter& f = fg[1 - down];
    o.hp = 0; o.knockedDown = true; o.rise = 0; o.kdCount++;
    o.charging = o.guarding = false; o.punchT = 0; o.punchType = P_NONE;
    o.upAtCount = o.kdCount == 1 ? 5 + rand() % 4 : 7 + rand() % 3;
    f.knockdowns++; f.score += 3;
    countNum = 0; countT = 0;
    aiQueue.clear(); aiGuardT = 0;
    excite = 1; flashT = 0.5f; shakeT = 0.35f;
    playSound(S_CROWD);
    if (overtime || o.kdCount >= 3) {
        slowMo(1.5f, 0.22f); freezeT = 0.13f;
        showMsg("KNOCKOUT!", 1.0f, 0.80f, 0.2f, heavy ? "What a finish" : "");
        stopBout(1 - down, overtime ? "Knockdown in overtime" : "TKO - three knockdowns");
    } else {
        slowMo(0.8f, 0.30f); freezeT = 0.09f;
        showMsg(down == 1 ? "KNOCKDOWN!" : "YOU'RE DOWN!", 1.0f, 0.35f, 0.25f, down == 1 ? "+3" : "Tap SPACE fast to get up");
    }
}

// --- hit test ---
// Runs only inside the punch's active window. The glove connects when the opponent is
// within reach and in front of the puncher (dot product of the facing and the direction).
// Order matters: slip first, then parry, then guard, then a clean hit.
void resolvePunch(int idx) {
    Fighter& f = fg[idx];
    Fighter& o = fg[1 - idx];
    const PunchDef& d = PUNCH[f.punchType];
    float prog = punchProg(f);
    if (f.punchHit || prog < d.hitA || prog > d.hitB || o.knockedDown || o.fall > 0) return;
    float dx = o.x - f.x, dz = o.z - f.z, dist = maxf(1e-4f, sqrtf(dx * dx + dz * dz));
    dx /= dist; dz /= dist;
    if (dist > d.reach || dx * sinf(f.facing) + dz * cosf(f.facing) < 0.5f) return;
    f.punchHit = true;

    bool heavy = f.punchType >= P_HOOK;
    V3 hit = v3(o.x - dx * 0.12f, RING_Y + 1.55f, o.z - dz * 0.12f);
    if (o.dodgeT > 0) {
        o.slips++; o.counterT = 0.9f; o.dodgeCD = 0.2f;
        slowMo(0.30f, 0.40f);
        excite = minf(1, excite + 0.2f);
        addFloat(hit, "SLIP", 0.6f, 1.0f, 0.7f, 0.17f);
        if (idx == 1) setSub("Clean slip - counter now!");
        return;
    }
    if (o.parryT > 0) {
        f.stunT = 0.70f; f.punchT = 0; f.punchType = P_NONE;
        o.parries++; o.score++; o.counterT = 0.8f;
        o.stamina = minf(100, o.stamina + 20);
        excite = minf(1, excite + 0.35f);
        freezeT = 0.05f;
        addImpact(hit, 0.55f, 1.0f, 0.85f, 0.3f);
        addFloat(hit, "PARRY +1", 1.0f, 0.88f, 0.3f, 0.18f);
        playSound(S_BLOCK);
        return;
    }

    float dmg = d.dmg + (f.punchType == P_HOOK ? minf(f.punchCharge, HOOK_HI) * 6.0f : 0);
    if (f.perfect) dmg *= 1.25f;
    if (idx == 1) dmg *= DIFFS[difficulty].dmgScale;
    if (o.graceT > 0) dmg *= 0.5f;
    f.landed++;

    if (o.guarding) {
        float through = f.punchType == P_UPPER ? 0.65f : (f.punchType == P_HOOK ? 0.35f : 0.12f);
        o.hp = maxf(1, o.hp - dmg * through);
        o.stamina -= dmg * 1.15f;
        o.guardShake = 1;
        o.kx += dx * d.push * 0.6f; o.kz += dz * d.push * 0.6f;
        addImpact(hit, heavy ? 0.40f : 0.26f, 0.5f, 0.75f, 1.0f);
        playSound(S_BLOCK);
        if (o.stamina <= 0) {
            o.stamina = 0; o.guarding = false; o.stunT = 0.95f; aiGuardT = 0;
            addFloat(hit, "GUARD BROKEN", 1.0f, 0.5f, 0.2f, 0.18f);
        } else if (f.punchType == P_UPPER) {
            o.headSnap = 0.6f; f.score++;
            addFloat(hit, "+1", 1, 1, 1, 0.17f);
        } else addFloat(hit, "BLOCK", 0.6f, 0.8f, 1.0f, 0.12f);
        return;
    }

    // Clean hit
    bool counter = f.counterT > 0 || (o.punchT > 0 && !o.punchHit) || o.charging;
    int pts = d.pts;
    if (counter) { dmg *= 1.30f; pts++; f.counters++; f.counterT = 0; }
    if (f.perfect) pts++;
    o.hp -= dmg;
    o.hitFlash = 1; o.headSnap = heavy ? 1.0f : 0.55f + 0.1f * d.pts;
    o.snapSide = f.punchType == P_HOOK ? -1.0f : (f.punchType == P_CROSS ? -0.4f : 0.3f);
    o.stunT = maxf(o.stunT, d.stun);
    o.charging = false; o.charge = 0;
    if (!o.punchHit) { o.punchT = 0; o.punchType = P_NONE; }          // the faster punch wins
    o.combo = 0; o.comboT = 0;
    o.kx += dx * d.push * (f.perfect ? 1.4f : 1.0f); o.kz += dz * d.push * (f.perfect ? 1.4f : 1.0f);
    f.combo++; f.comboT = 1.5f;
    f.maxCombo = f.combo > f.maxCombo ? f.combo : f.maxCombo;
    f.bigHit = (int)dmg > f.bigHit ? (int)dmg : f.bigHit;
    f.score += pts;
    if (idx == 1) hookReleased = false;

    excite = minf(1, excite + (heavy ? 0.35f : 0.12f));
    shakeT = maxf(shakeT, heavy ? 0.22f : 0.07f);
    freezeT = heavy ? 0.075f : 0.030f;                                 // hit-stop
    addImpact(hit, heavy ? 0.75f : 0.42f, 1.0f, heavy ? 0.65f : 0.85f, 0.25f);
    spray(hit, dx, dz, heavy ? 22 : 9, 0.80f, 0.90f, 1.0f);
    playSound(heavy ? S_HEAVY : S_JAB);
    char s[40];
    snprintf(s, sizeof(s), "%s+%d", f.perfect ? "PERFECT " : (counter ? "COUNTER " : ""), pts);
    if (counter || f.perfect) addFloat(hit, s, 1.0f, 0.82f, 0.25f, 0.20f);
    else addFloat(hit, s, 1, 1, 1, 0.17f);

    if (o.hp <= 0) {
        if (o.graceT > 0) o.hp = 1;
        else knockDown(1 - idx, heavy);
    } else if (f.combo >= TKO_COMBO_LIMIT && o.hp < o.maxHp * 0.25f && o.kdCount > 0 && stopWinner < 0) {
        showMsg("REFEREE STOPPAGE!", 1.0f, 0.4f, 0.2f, "He can't defend himself");
        slowMo(1.0f, 0.35f);
        excite = 1;
        stopBout(idx, "TKO - referee stoppage");
    }
}

// ----------------------------------------------------------------------------
//  Fighters
// ----------------------------------------------------------------------------
void updateFighter(int idx, float dt) {
    Fighter& f = fg[idx];
    Fighter& o = fg[1 - idx];
    cool(f.hitFlash, dt * 4.5f); cool(f.headSnap, dt * 3.2f); cool(f.bodySnap, dt * 3); cool(f.guardShake, dt * 4);
    cool(f.stunT, dt); cool(f.graceT, dt); cool(f.parryT, dt); cool(f.parryCD, dt);
    cool(f.dodgeT, dt); cool(f.dodgeCD, dt); cool(f.counterT, dt); cool(f.comboT, dt);
    f.sincePunch += dt;
    if (f.comboT <= 0) f.combo = 0;
    float regen = f.punchT > 0 ? 5.0f : (f.guarding ? 9.0f : (f.charging ? 7.0f : 21.0f));
    f.stamina = minf(100, f.stamina + regen * dt);
    if (f.ghostHp > f.hp) f.ghostHp = maxf(f.hp, f.ghostHp - dt * 45); else f.ghostHp = f.hp;

    // Fall quickly, get up slowly
    if (f.knockedDown) f.fall = minf(1, f.fall + dt * 2.1f);
    else f.fall = maxf(0, f.fall - dt * 1.3f);

    float bound = RING_HW - 0.42f;
    if (f.fall > 0) {
        // keep the whole body inside the ropes while it lies on the canvas
        float hx = f.x - sinf(f.facing) * 1.75f, hz = f.z - cosf(f.facing) * 1.75f, k = minf(1, dt * 6);
        f.x += (clampf(hx, -bound, bound) - hx) * k;
        f.z += (clampf(hz, -bound, bound) - hz) * k;
        f.vx = f.vz = 0;
    } else {
        turnTo(f.facing, angleTo(f.x, f.z, o.x, o.z), dt * 10);
    }
    float speed = f.guarding ? 0.5f : (f.charging ? 0.55f : (f.stunT > 0 ? 0.15f : (f.punchT > 0 ? 0.45f : 1.0f)));
    float mx = f.vx * speed + f.kx, mz = f.vz * speed + f.kz;
    f.x += mx * dt; f.z += mz * dt;
    float damp = powf(0.004f, dt);
    f.kx *= damp; f.kz *= damp;
    if (f.x < -bound) { f.x = -bound; if (mx < -0.8f) hitRope(2, f.z, -mx * 0.9f); f.kx = fabsf(f.kx) * 0.4f; }
    if (f.x >  bound) { f.x =  bound; if (mx >  0.8f) hitRope(3, f.z,  mx * 0.9f); f.kx = -fabsf(f.kx) * 0.4f; }
    if (f.z < -bound) { f.z = -bound; if (mz < -0.8f) hitRope(0, f.x, -mz * 0.9f); f.kz = fabsf(f.kz) * 0.4f; }
    if (f.z >  bound) { f.z =  bound; if (mz >  0.8f) hitRope(1, f.x,  mz * 0.9f); f.kz = -fabsf(f.kz) * 0.4f; }

    float dx = o.x - f.x, dz = o.z - f.z, d = sqrtf(dx * dx + dz * dz);
    if (d < BODY_GAP && d > 1e-4f && f.fall <= 0 && o.fall <= 0) {
        float push = (BODY_GAP - d) * 0.5f;
        f.x -= dx / d * push; f.z -= dz / d * push;
        o.x += dx / d * push; o.z += dz / d * push;
        d = BODY_GAP;
    }
    f.oppDist = d;

    float spd = sqrtf(f.vx * f.vx + f.vz * f.vz) * speed;
    f.moveAmt = lerpf(f.moveAmt, clampf(spd / 2.4f, 0, 1), minf(1, dt * 10));
    f.animT += dt * (3.0f + spd * 3.4f);

    if (f.punchT > 0) {
        f.punchT -= dt;
        if (stopWinner < 0 && gstate == PLAYING) resolvePunch(idx);
        if (f.punchType != P_NONE && punchProg(f) < 0.7f) {
            Pose p = fighterPose(f, idx);
            int hand = (f.punchType == P_JAB || f.punchType == P_UPPER) ? 0 : 1;
            for (int k = 11; k > 0; k--) f.trail[k] = f.trail[k - 1];
            f.trail[0] = toWorld(f, p.wr[hand]);
            if (f.trailN < 12) f.trailN++;
        }
        if (f.punchT <= 0) { f.punchT = 0; f.punchType = P_NONE; f.punchCharge = 0; f.perfect = false; }
    }
    if ((f.punchT <= 0 || punchProg(f) >= 0.7f) && f.trailN > 0) f.trailN--;
}

void updateHuman(float dt) {
    Fighter& f = fg[0];
    float mx = 0, mz = 0;
    if (keyDown['a'] || specDown[GLUT_KEY_LEFT])  mx -= 1;
    if (keyDown['d'] || specDown[GLUT_KEY_RIGHT]) mx += 1;
    if (keyDown['w'] || specDown[GLUT_KEY_UP])    mz -= 1;
    if (keyDown['s'] || specDown[GLUT_KEY_DOWN])  mz += 1;
    float l = sqrtf(mx * mx + mz * mz);
    if (l > 0) { mx /= l; mz /= l; }
    // the keys follow the camera: "up" is always away from the viewer
    float ca = cosf(camAng), sa = sinf(camAng), kx = mx;
    mx = kx * ca + mz * sa; mz = -kx * sa + mz * ca;
    f.vx = lerpf(f.vx, mx * 3.3f, minf(1, dt * 11));
    f.vz = lerpf(f.vz, mz * 3.3f, minf(1, dt * 11));

    if (spaceHit && f.parryCD <= 0 && canAct(f)) { f.parryT = PARRY_WINDOW; f.parryCD = 0.55f; }
    f.guarding = keyDown[' '] && canAct(f);
    if (f.guarding) f.charging = false;

    // Key presses are kept for a moment so a slightly early press still counts
    if (jabBuf > 0) {
        bool cross = f.lastPunch == P_JAB && f.sincePunch < 0.75f;
        if (startPunch(0, cross ? P_CROSS : P_JAB)) jabBuf = 0;
    }
    if (upperBuf > 0 && startPunch(0, P_UPPER)) upperBuf = 0;
    if (dodgeBuf > 0) {
        float side = mx * cosf(f.facing) - mz * sinf(f.facing);        // which way that key is for the body
        if (fabsf(side) < 0.2f) side = frand() < 0.5f ? -1.0f : 1.0f;
        if (startSlip(0, side > 0 ? 1.0f : -1.0f)) dodgeBuf = 0;
    }

    // Hook meter: fills while the key is held
    if (hookHeld && !f.guarding && canAct(f)) {
        if (!f.charging) f.charge = 0;
        f.charging = true;
        f.charge = minf(1, f.charge + dt * 1.25f);
    }
    if (hookReleased) {
        if (f.charging) { f.charging = false; startPunch(0, P_HOOK, f.charge); }
        hookReleased = false;
    }
}

// ----------------------------------------------------------------------------
//  Computer opponent
// ----------------------------------------------------------------------------
void aiPlanAttack(const Difficulty& d) {
    const Fighter& pl = fg[0];
    aiQueue.clear();
    float r = frand();
    if (pl.guarding && r < 0.45f) { aiQueue.push_back(P_UPPER); return; }
    if (frand() < d.comboChance) {
        static const int combos[5][4] = {
            { P_JAB, P_CROSS, 0, 0 }, { P_JAB, P_JAB, P_CROSS, 0 }, { P_JAB, P_CROSS, P_HOOK, 0 },
            { P_JAB, P_UPPER, 0, 0 }, { P_JAB, P_CROSS, P_UPPER, P_HOOK }
        };
        int c = rand() % (difficulty == 2 ? 5 : 4);
        for (int i = 0; i < 4 && combos[c][i]; i++) aiQueue.push_back(combos[c][i]);
    } else aiQueue.push_back(r < 0.55f ? P_JAB : (r < 0.75f ? P_CROSS : (r < 0.9f ? P_HOOK : P_UPPER)));
}

void updateAI(float dt) {
    Fighter& ai = fg[1];
    Fighter& pl = fg[0];
    const Difficulty& d = DIFFS[difficulty];
    float dx = pl.x - ai.x, dz = pl.z - ai.z, dist = maxf(0.01f, sqrtf(dx * dx + dz * dz));
    dx /= dist; dz /= dist;
    cool(aiThinkT, dt); cool(aiAttackCD, dt); cool(aiGuardT, dt); cool(aiGapT, dt);

    // Footwork: 0 circle, 1 close in, 2 back off
    if (aiThinkT <= 0) {
        aiThinkT = frange(0.35f, 0.85f);
        if (ai.stamina < 25) aiMove = 2;
        else if (dist > 1.7f) aiMove = 1;
        else aiMove = frand() < 0.55f ? 1 : (frand() < 0.65f ? 0 : 2);
        if (frand() < 0.4f) aiSide = -aiSide;
        if (fabsf(ai.x) > 3.4f || fabsf(ai.z) > 3.4f) aiSide = (ai.x * dz - ai.z * dx) > 0 ? 1.0f : -1.0f;   // work off the ropes
    }
    float in = aiMove == 1 ? (dist > 1.15f ? 0.9f : 0.0f) : (aiMove == 2 ? -0.75f : (dist > 1.6f ? 0.35f : 0.0f));
    float round = aiMove == 1 ? 0.3f : 0.65f;
    float tx = (dx * in - dz * aiSide * round) * d.speed, tz = (dz * in + dx * aiSide * round) * d.speed;
    ai.vx = lerpf(ai.vx, tx, minf(1, dt * 7));
    ai.vz = lerpf(ai.vz, tz, minf(1, dt * 7));

    // Defence: one decision for every punch the player throws
    if (pl.punchT > 0 && pl.punchSeq != aiSeenPunch) {
        aiSeenPunch = pl.punchSeq;
        if (dist < 1.75f && canAct(ai)) {
            float r = frand();
            if (r < d.parryChance) { ai.parryT = 0.30f; aiGuardT = 0.30f; }
            else if (r < d.parryChance + d.slipChance) startSlip(1, frand() < 0.5f ? -1.0f : 1.0f);
            else if (r < d.parryChance + d.slipChance + d.blockChance) aiGuardT = frange(0.35f, 0.7f);
        }
    }
    ai.guarding = aiGuardT > 0 && canAct(ai);

    // Offence: combinations are queued and thrown one after another
    if (ai.guarding || ai.stunT > 0) { if (ai.stunT > 0) aiQueue.clear(); return; }
    if (ai.counterT > 0 && aiQueue.empty()) { aiQueue.push_back(P_CROSS); aiGapT = 0; }
    if (aiQueue.empty() && aiAttackCD <= 0 && dist < 1.42f && ai.stamina > 22) {
        aiPlanAttack(d);
        aiAttackCD = d.punchRate * frange(0.7f, 1.4f) + aiQueue.size() * 0.22f;
    }
    if (!aiQueue.empty() && canAct(ai) && aiGapT <= 0) {
        if (dist < 1.60f && startPunch(1, aiQueue[0], aiQueue[0] == P_HOOK ? frange(0.1f, 0.5f) : 0)) {
            aiQueue.erase(aiQueue.begin());
            aiGapT = PUNCH[ai.punchType].dur + frange(0.02f, 0.10f);
        } else aiQueue.clear();
    }
}

// ----------------------------------------------------------------------------
//  Referee and the 10-count
// ----------------------------------------------------------------------------
void updateReferee(float dt) {
    float mx = (fg[0].x + fg[1].x) * 0.5f, mz = (fg[0].z + fg[1].z) * 0.5f;
    // Stays on the far side of the fight as seen by the camera, on the side nearer
    // the middle of the ring, so he never blocks the view
    float ca = cosf(camAng), sa = sinf(camAng), across = mx * ca - mz * sa;
    if (ref.side == 0 || fabsf(across) > 1.2f) ref.side = across > 0 ? -1.0f : 1.0f;
    float tx = clampf(mx + ca * ref.side * 1.7f - sa * 1.5f, -3.9f, 3.9f);
    float tz = clampf(mz - sa * ref.side * 1.7f - ca * 1.5f, -3.9f, 3.9f);
    float lx = mx, lz = mz, k = 3.4f;
    if (gstate == GAMEOVER) {
        ref.mode = winnerIdx >= 0 ? R_RAISE : R_WATCH;
        if (winnerIdx >= 0) { tx = fg[winnerIdx].x + 0.62f; tz = fg[winnerIdx].z - 0.02f; }
        else { tx = 0; tz = 0.9f; }
        lx = tx; lz = tz + 5; k = 5;
    } else if (gstate == BREAK) {
        tx = 0; tz = -2.6f; lx = 0; lz = 5; ref.mode = R_WATCH;
    } else if (stopWinner >= 0) {
        const Fighter& l = fg[1 - stopWinner];
        const Fighter& w = fg[stopWinner];
        ref.mode = R_WAVE; k = 6;
        float a = angleTo(l.x, l.z, w.x, w.z);
        tx = l.x + sinf(a) * 0.75f; tz = l.z + cosf(a) * 0.75f - 0.5f;
        lx = l.x; lz = l.z + 1.5f;
    } else if (introT > 0) {
        tx = 0; tz = -1.3f; lx = 0; lz = 5; ref.mode = R_START;
    } else if (fg[0].knockedDown || fg[1].knockedDown) {
        const Fighter& l = fg[fg[0].knockedDown ? 0 : 1];
        ref.mode = R_COUNT; k = 5;
        tx = l.x - sinf(l.facing) * 0.9f; tz = l.z - cosf(l.facing) * 0.9f - 1.0f;
        lx = l.x - sinf(l.facing) * 0.9f; lz = l.z;
    } else ref.mode = R_WATCH;
    tx = clampf(tx, -4.1f, 4.1f); tz = clampf(tz, -4.1f, 4.1f);

    float dx = tx - ref.x, dz = tz - ref.z, d = sqrtf(dx * dx + dz * dz);
    float step = minf(d, minf(d * k, 3.6f) * dt);
    if (d > 0.02f) { ref.x += dx / d * step; ref.z += dz / d * step; }
    float spd = dt > 0 ? step / dt : 0;
    ref.moveAmt = lerpf(ref.moveAmt, clampf(spd / 1.6f, 0, 1), minf(1, dt * 8));
    ref.animT += dt * (1.5f + spd * 4.0f);
    turnTo(ref.facing, angleTo(ref.x, ref.z, lx, lz), dt * 7);
}

// The standing fighter waits near a corner while the referee counts. The player
// gets up by tapping SPACE; the CPU gets up on a number picked when it went down.
void updateCount(float dt) {
    int down = fg[0].knockedDown ? 0 : 1;
    Fighter& l = fg[down];
    Fighter& w = fg[1 - down];
    // the corner is picked on the far side of the ring, away from the fallen fighter
    float ca = cosf(camAng), sa = sinf(camAng), sd = l.x * ca - l.z * sa > 0 ? -1.0f : 1.0f;
    float cx = clampf(ca * sd * 3.3f - sa * 1.8f, -3.7f, 3.7f), cz = clampf(-sa * sd * 3.3f - ca * 1.8f, -3.7f, 3.7f);
    float dx = cx - w.x, dz = cz - w.z, d = sqrtf(dx * dx + dz * dz);
    float s = d > 0.15f ? 2.4f : 0;
    w.vx = lerpf(w.vx, d > 0 ? dx / d * s : 0, minf(1, dt * 6));
    w.vz = lerpf(w.vz, d > 0 ? dz / d * s : 0, minf(1, dt * 6));
    w.guarding = w.charging = false;
    if (l.fall < 1) return;

    countT += dt;
    if (countT >= COUNT_STEP || countNum == 0) { countT = 0; countNum++; if (countNum <= 10) playSound(S_COUNT); }
    if (down == 0) {
        if (spaceHit) l.rise += l.kdCount == 1 ? 1.0f / 11 : 1.0f / 17;
        l.rise = clampf(l.rise - dt * 0.07f, 0, 1);
    } else l.rise = clampf((countNum - 1 + countT / COUNT_STEP) / (float)l.upAtCount, 0, 1);

    if (countNum > 10) {
        countNum = 10;
        showMsg("KNOCKOUT!", 1.0f, 0.80f, 0.2f, "Counted out");
        stopBout(1 - down, "KO - counted out");
    } else if (l.rise >= 1) {
        l.knockedDown = false;
        l.hp = l.ghostHp = l.maxHp * (l.kdCount == 1 ? 0.75f : 0.60f);
        l.stamina = 80; l.graceT = 2.2f; l.stunT = 0; l.rise = 0;
        countNum = 0;
        excite = 0.8f;
        aiAttackCD = 1.4f;
        showMsg(down == 0 ? "YOU'RE UP!" : "HE'S UP!", 0.4f, 0.9f, 1.0f, "Box!");
    }
}

// ----------------------------------------------------------------------------
//  Per-frame update
// ----------------------------------------------------------------------------
void updateEffects(float dt) {
    for (size_t i = 0; i < parts.size();) {
        Particle& q = parts[i];
        q.vy -= q.grav * dt;
        if (q.grav < 2) { q.vy = maxf(q.vy, -1.3f); q.x += sinf(globalT * 4 + i) * 0.35f * dt; }   // confetti flutters
        q.x += q.vx * dt; q.y += q.vy * dt; q.z += q.vz * dt;
        if (q.y < RING_Y + 0.02f) { q.y = RING_Y + 0.02f; q.vy = 0; q.vx *= 0.5f; q.vz *= 0.5f; }
        q.life -= dt;
        if (q.life <= 0) { parts[i] = parts.back(); parts.pop_back(); } else i++;
    }
    for (size_t i = 0; i < impacts.size();) { impacts[i].life -= dt; if (impacts[i].life <= 0) impacts.erase(impacts.begin() + i); else i++; }
    for (size_t i = 0; i < floats.size();) {
        floats[i].life -= dt; floats[i].y += dt * 0.7f;
        if (floats[i].life <= 0) floats.erase(floats.begin() + i); else i++;
    }
}

// ============================================================================
//  REQUIREMENT 6 - score and timer that change the game
//  The clock ends rounds and, on a tie, starts sudden-death overtime. Points come
//  from resolvePunch and knockDown and decide the fight if it goes the distance.
// ============================================================================
void updatePlaying(float raw, float dt) {
    if (freezeT > 0) { freezeT -= raw; return; }
    if (introT > 0) {
        introT -= dt;
        if (introT <= 0) { showMsg("BOX!", 1.0f, 0.85f, 0.25f); bigMsgT = 0.9f; playSound(S_BELL); clearInput(); }
        for (int i = 0; i < 2; i++) updateFighter(i, dt);
        return;
    }
    if (stopWinner >= 0) {
        for (int i = 0; i < 2; i++) { fg[i].vx = fg[i].vz = 0; fg[i].guarding = fg[i].charging = false; updateFighter(i, dt); }
        koT -= raw;
        if (koT <= 0) finishBout(stopWinner, stopReason);
        return;
    }
    if (fg[0].knockedDown || fg[1].knockedDown) updateCount(dt);
    else {
        float before = roundTime;
        roundTime -= dt;
        if (before > 10 && roundTime <= 10) { setSub("10 seconds!"); playSound(S_COUNT); }
        if (roundTime <= 0) { roundTime = 0; endRound(); return; }
        updateHuman(dt);
        if (fg[1].fall <= 0) updateAI(dt);
    }
    updateFighter(0, dt);
    if (gstate == PLAYING) updateFighter(1, dt);
}

// Two fighters sparring behind the main menu
void updateMenuScene(float dt) {
    for (int i = 0; i < 2; i++) {
        Fighter& f = fg[i];
        float a = globalT * 0.25f + i * PI;
        f.vx = (cosf(a) * 0.62f - f.x) * 2.5f; f.vz = (sinf(a) * 0.62f - f.z) * 2.5f;
        f.stamina = 100; f.hp = f.ghostHp = f.maxHp = 165;
        if (f.punchT <= 0 && fg[1 - i].punchT <= 0 && frand() < dt * 0.9f) startPunch(i, 1 + rand() % 4);
        const Fighter& o = fg[1 - i];
        f.guarding = f.punchT <= 0 && o.punchT > 0;
        updateFighter(i, dt);
    }
    updateReferee(dt);
}

void updateCeremony(float dt) {
    for (int i = 0; i < 2; i++) {
        Fighter& f = fg[i];
        f.animT += dt * 3; f.moveAmt = 0;
        f.ghostHp = f.hp;
        if (f.knockedDown) { f.fall = minf(1, f.fall + dt * 2); continue; }
        f.fall = maxf(0, f.fall - dt * 1.3f);
        bool win = i == winnerIdx;
        const Fighter& o = fg[1 - i];
        float tx = winnerIdx < 0 ? (i == 0 ? -0.9f : 0.9f) : (win ? 0.0f : -1.5f), tz = win ? 1.2f : 0.5f;
        if (win && o.knockedDown && hdist(tx, tz, o.x - sinf(o.facing), o.z - cosf(o.facing)) < 1.9f) tx = o.x > 0 ? -2.0f : 2.0f;
        f.x = lerpf(f.x, tx, minf(1, dt * 2.5f)); f.z = lerpf(f.z, tz, minf(1, dt * 2.5f));
        turnTo(f.facing, 0, dt * 5);
    }
    excite = maxf(excite, 0.7f);
    confettiT -= dt;
    if (winnerIdx >= 0 && confettiT <= 0 && parts.size() < 420) { confettiT = 0.08f; confetti(fg[winnerIdx].x, fg[winnerIdx].z, 7); }
}

void updateBreak(float dt) {
    breakT -= dt;
    for (int i = 0; i < 2; i++) {
        Fighter& f = fg[i];
        f.stamina = minf(100, f.stamina + dt * 30);
        f.hp = minf(f.maxHp, f.hp + dt * f.maxHp * 0.28f / BREAK_LEN);
        f.ghostHp = f.hp;
    }
    if (breakT <= 0) { roundNo++; beginRound(); }
}

// ============================================================================
//  REQUIREMENT 7 - 3D camera
//  Follows the midpoint between the fighters and moves back as they separate. When
//  they turn, it swings round so that one never hides behind the other.
//  A final knockdown swings it closer and around the fallen fighter.
// ============================================================================
void updateCamera(float raw) {
    float ex, ey, ez, tx, ty, tz, shift = 0, k = clampf(raw * 4.0f, 0, 1);
    if (gstate == MENU) {
        float a = sinf(globalT * 0.16f) * 0.55f;
        tx = 0; ty = RING_Y + 1.0f; tz = 0;
        ex = sinf(a) * 5.6f; ey = RING_Y + 1.9f; ez = cosf(a) * 5.6f;
        shift = 0.42f;
    } else if (gstate == GAMEOVER) {
        float a = sinf(globalT * 0.4f) * 0.35f;
        const float wx = winnerIdx >= 0 ? fg[winnerIdx].x : 0, wz = winnerIdx >= 0 ? fg[winnerIdx].z : 0.5f;
        tx = wx + 0.2f; ty = RING_Y + 1.15f; tz = wz;
        ex = wx + sinf(a) * 4.6f; ey = RING_Y + 1.5f; ez = wz + cosf(a) * 4.6f;
        shift = 0.45f;
    } else if (gstate == BREAK) {
        tx = 0; ty = RING_Y + 0.9f; tz = -3.8f; ex = 0; ey = RING_Y + 2.1f; ez = 3.4f;
    } else {
        float mx = (fg[0].x + fg[1].x) * 0.5f, mz = (fg[0].z + fg[1].z) * 0.5f;
        float spread = hdist(fg[0].x, fg[0].z, fg[1].x, fg[1].z);
        if (introT <= 0 && stopWinner < 0 && !fg[0].knockedDown && !fg[1].knockedDown) {
            // side-on view: perpendicular to the line between them, from the nearer side
            float off = angleTo(fg[0].x, fg[0].z, fg[1].x, fg[1].z) - PI * 0.5f - camAng;
            while (off > PI * 0.5f) off -= PI;
            while (off < -PI * 0.5f) off += PI;
            const float FREE = 0.30f;                    // small turns don't move the camera
            if (off > FREE) camAng += (off - FREE) * minf(1, raw * 3.2f);
            if (off < -FREE) camAng += (off + FREE) * minf(1, raw * 3.2f);
        }
        float dist = 3.6f + spread * 0.80f, ang = 0, up = 1.60f + spread * 0.14f;
        ty = RING_Y + 1.02f;
        int down = fg[0].knockedDown ? 0 : (fg[1].knockedDown ? 1 : -1);
        if (stopWinner >= 0) {
            if (down < 0) down = 1 - stopWinner;
            ang = (down == 0 ? 0.6f : -0.6f) * smooth(1 - koT / 2.6f); dist *= 0.80f; up = 1.3f;
        }
        if (down >= 0) {
            const Fighter& l = fg[down];
            mx = lerpf(mx, l.x - sinf(l.facing) * 0.8f, 0.6f); mz = lerpf(mz, l.z, 0.6f);
            dist = minf(dist, 6.2f); ty -= 0.25f;
        }
        if (introT > 0.9f) { ang = -0.7f; dist += 1.0f; k *= 0.4f; }
        ang += camAng;
        tx = mx * 0.92f; tz = mz * 0.92f;
        ex = tx + sinf(ang) * dist; ez = tz + cosf(ang) * dist; ey = RING_Y + up;
    }
    camX = lerpf(camX, ex, k); camY = lerpf(camY, ey, k); camZ = lerpf(camZ, ez, k);
    lookX = lerpf(lookX, tx, k * 1.2f); lookY = lerpf(lookY, ty, k * 1.2f); lookZ = lerpf(lookZ, tz, k * 1.2f);
    viewShift = lerpf(viewShift, shift, k);
}

void update(float raw) {
    if (gstate == PAUSED) return;
    if (slowT > 0) { slowT -= raw; if (slowT <= 0) slowTo = 1; }
    timeScale = lerpf(timeScale, slowT > 0 ? slowTo : 1.0f, minf(1, raw * 14));
    float dt = gstate == PLAYING ? raw * timeScale : raw;

    globalT += dt;
    excite = maxf(gstate == PLAYING ? 0.08f : 0.0f, excite - raw * 0.35f);
    cool(shakeT, raw); cool(flashT, raw * 1.6f); cool(bigMsgT, raw); cool(subMsgT, raw); cool(soundBusyT, raw);
    cool(jabBuf, raw); cool(upperBuf, raw); cool(dodgeBuf, raw);

    if (gstate == MENU) updateMenuScene(dt);
    else {
        if (gstate == PLAYING) updatePlaying(raw, dt);
        else if (gstate == BREAK) updateBreak(dt);
        else if (gstate == GAMEOVER) updateCeremony(dt);
        updateReferee(dt);
    }
    updateRopes(dt);
    updateEffects(dt);
    updateCamera(raw);
    spaceHit = false;
}

// ----------------------------------------------------------------------------
//  Scene
// ----------------------------------------------------------------------------
void setupLights() {
    // 0: warm lamp over the ring, fades with distance so the crowd stays darker
    // 1: soft fill from the camera side, 2: blue rim light from behind
    GLfloat p0[] = { 0, 9.0f, 3.2f, 1 }, d0[] = { 1.02f, 0.95f, 0.86f, 1 }, a0[] = { 0.24f, 0.25f, 0.32f, 1 };
    GLfloat p1[] = { -0.3f, 0.45f, 1.0f, 0 }, d1[] = { 0.34f, 0.36f, 0.42f, 1 };
    GLfloat p2[] = { 0.5f, 0.6f, -1.0f, 0 }, d2[] = { 0.18f, 0.28f, 0.52f, 1 };
    GLfloat none[] = { 0, 0, 0, 1 };
    glLightfv(GL_LIGHT0, GL_POSITION, p0); glLightfv(GL_LIGHT0, GL_DIFFUSE, d0); glLightfv(GL_LIGHT0, GL_AMBIENT, a0);
    glLightfv(GL_LIGHT0, GL_SPECULAR, d0);
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 0.62f);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 0.0062f);
    glLightfv(GL_LIGHT1, GL_POSITION, p1); glLightfv(GL_LIGHT1, GL_DIFFUSE, d1); glLightfv(GL_LIGHT1, GL_SPECULAR, none);
    glLightfv(GL_LIGHT2, GL_POSITION, p2); glLightfv(GL_LIGHT2, GL_DIFFUSE, d2); glLightfv(GL_LIGHT2, GL_SPECULAR, none);
}

void drawScene() {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glTranslatef(viewShift, 0, 0);                 // slides the picture aside to make room for a panel
    gluPerspective(45.0, winW / (double)winH, 0.2, 120.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    float sx = 0, sy = 0;
    if (shakeT > 0 && gstate == PLAYING) { sx = frange(-1, 1) * shakeT * 0.22f; sy = frange(-1, 1) * shakeT * 0.18f; }
    gluLookAt(camX + sx, camY + sy, camZ, lookX + sx, lookY + sy, lookZ, 0, 1, 0);
    glGetDoublev(GL_MODELVIEW_MATRIX, mvMat);
    glGetDoublev(GL_PROJECTION_MATRIX, prMat);
    glGetIntegerv(GL_VIEWPORT, viewport);

    setupLights();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_FOG);

    glCallList(listArena);
    drawFans();
    drawRibbons();
    drawJumbotron();
    glCallList(listRing);
    drawFloorMarks();
    drawShadows();
    drawStools();
    for (int s = 0; s < 4; s++) if (!ropeInFront(s)) drawRopeSide(s, 1.0f);
    drawPeople();
    drawBeams();
    drawEffects();
    for (int s = 0; s < 4; s++) if (ropeInFront(s)) drawRopeSide(s, 0.30f);
    drawCountBubble();
}

bool project(float x, float y, float z, float& sx, float& sy) {
    GLdouble a, b, c;
    if (!gluProject(x, y, z, mvMat, prMat, viewport, &a, &b, &c) || c > 1) return false;
    sx = (float)a; sy = (float)b;
    return true;
}

// ============================================================================
//  REQUIREMENT 5 - main menu drawn with OpenGL (Start, Difficulty, Controls, Exit)
// ============================================================================
float panelX() { return winW * 0.28f; }

void layoutButtons() {
    buttons.clear();
    std::vector<int> ids;
    std::vector<std::string> labels;
    float cx = winW * 0.5f, top = winH * 0.5f, bw = 340, bh = 54, gap = 14;
    if (gstate == MENU) {
        ids.push_back(BTN_START);    labels.push_back("START FIGHT");
        ids.push_back(BTN_DIFF);     labels.push_back(std::string("DIFFICULTY: ") + DIFFS[difficulty].name);
        ids.push_back(BTN_CONTROLS); labels.push_back(showControls ? "HIDE CONTROLS" : "CONTROLS");
        ids.push_back(BTN_EXIT);     labels.push_back("EXIT");
        cx = panelX(); top = winH * 0.56f;
    } else if (gstate == PAUSED) {
        ids.push_back(BTN_RESUME); labels.push_back("RESUME");
        ids.push_back(BTN_MENU);   labels.push_back("MAIN MENU");
        top = winH * 0.52f;
    } else if (gstate == BREAK) {
        ids.push_back(BTN_NEXT);   labels.push_back("NEXT ROUND");
        bw = 260; bh = 46; top = winH * 0.5f - 104;
    } else if (gstate == GAMEOVER) {
        ids.push_back(BTN_AGAIN);  labels.push_back("REMATCH");
        ids.push_back(BTN_MENU);   labels.push_back("MAIN MENU");
        cx = panelX(); top = winH * 0.5f - 62 - (overtime ? ROUNDS + 1 : roundNo) * 22.0f; bh = 46; gap = 10;
    }
    for (size_t i = 0; i < ids.size(); i++) {
        Button b;
        b.x = cx - bw * 0.5f; b.y = top - i * (bh + gap) - bh;
        b.w = bw; b.h = bh; b.label = labels[i]; b.id = ids[i];
        buttons.push_back(b);
    }
    if (selBtn >= (int)buttons.size()) selBtn = 0;
}

void drawButtons() {
    for (size_t i = 0; i < buttons.size(); i++) {
        const Button& b = buttons[i];
        bool hl = (int)i == selBtn;
        if (hl) {
            glColor4f(1.0f, 0.25f, 0.15f, 0.2f + 0.1f * sinf(globalT * 6));
            roundRect(b.x - 7, b.y - 7, b.w + 14, b.h + 14, 18, true);
            glColor4f(0.86f, 0.15f, 0.11f, 0.95f);
        } else glColor4f(0.06f, 0.08f, 0.16f, 0.88f);
        roundRect(b.x, b.y, b.w, b.h, 12, true);
        glLineWidth(2);
        glColor4f(1, 1, 1, hl ? 0.9f : 0.25f);
        roundRect(b.x, b.y, b.w, b.h, 12, false);
        glColor3f(1, 1, 1);
        strokeCentered(b.x + b.w * 0.5f, b.y + b.h * 0.5f - 9, 20, b.label.c_str(), hl ? 3.0f : 2.2f);
    }
}

void drawControlsPanel(float x, float y) {
    const char* rows[9][2] = {
        { "W A S D / Arrows", "Footwork" },
        { "J or Z", "Jab, press again for the cross" },
        { "K or X  (hold)", "Power hook: release in the green" },
        { "L or C", "Uppercut, goes through a guard" },
        { "SPACE  (hold)", "Guard. Tap at impact to parry" },
        { "E or SHIFT", "Slip a punch, then counter" },
        { "SPACE  (tap fast)", "Get up from a knockdown" },
        { "P or ESC", "Pause" },
        { "M  /  F", "Sound  /  full screen" } };
    const char* rules[6] = {
        "Three 60-second rounds, most points wins",
        "Jab or cross +1, hook or uppercut +2, knockdown +3",
        "Counter, parry or perfect hook: +1 bonus",
        "Punching costs stamina, and so does blocking",
        "Three knockdowns or a full 10-count ends the fight",
        "Level after round 3: sudden-death overtime" };
    float w = 480, h = 440;
    glColor4f(0.04f, 0.05f, 0.12f, 0.93f);
    roundRect(x, y - h, w, h, 14, true);
    glLineWidth(2);
    glColor4f(1.0f, 0.30f, 0.20f, 0.8f);
    roundRect(x, y - h, w, h, 14, false);
    float ty = y - 36;
    glColor3f(1.0f, 0.45f, 0.30f);
    bitmapText(x + 24, ty, "CONTROLS");
    ty -= 28;
    for (int i = 0; i < 9; i++, ty -= 21) {
        glColor3f(1, 1, 1);            bitmapText(x + 24, ty, rows[i][0], GLUT_BITMAP_HELVETICA_12);
        glColor3f(0.75f, 0.8f, 0.9f);  bitmapText(x + 180, ty, rows[i][1], GLUT_BITMAP_HELVETICA_12);
    }
    ty -= 14;
    glColor3f(0.40f, 0.68f, 1.0f);
    bitmapText(x + 24, ty, "RULES");
    ty -= 26;
    for (int i = 0; i < 6; i++, ty -= 21) { glColor3f(0.85f, 0.88f, 0.95f); bitmapText(x + 24, ty, rules[i], GLUT_BITMAP_HELVETICA_12); }
}

void drawMenu() {
    begin2D();
    // dark on the left where the text is, clear on the right where the fight is
    glBegin(GL_QUADS);
    glColor4f(0.02f, 0.02f, 0.06f, 0.88f); glVertex2f(0, 0);
    glColor4f(0.02f, 0.02f, 0.06f, 0.0f); glVertex2f(winW * 0.72f, 0); glVertex2f(winW * 0.72f, (float)winH);
    glColor4f(0.02f, 0.02f, 0.06f, 0.88f); glVertex2f(0, (float)winH);
    glEnd();
    float cx = panelX(), bandY = winH * 0.66f, bandH = 150, bandW = winW * 0.56f;
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, (int)bandY, (int)bandW, (int)bandH);
    glColor4f(0.90f, 0.20f, 0.14f, 0.14f);
    glBegin(GL_QUADS);
    for (float x = -300 + fmodf(globalT * 40.0f, 40.0f); x < bandW + 100; x += 40) {
        glVertex2f(x, bandY); glVertex2f(x + 18, bandY);
        glVertex2f(x + 18 + bandH * 0.6f, bandY + bandH); glVertex2f(x + bandH * 0.6f, bandY + bandH);
    }
    glEnd();
    glDisable(GL_SCISSOR_TEST);
    glColor4f(1.0f, 0.30f, 0.20f, 0.8f);
    rect2D(0, bandY - 3, bandW, 3);
    rect2D(0, bandY + bandH, bandW, 3);
    float th = minf(66, winW * 0.052f);
    strokeOutlined(cx, bandY + 66, th, "STREET BOXING", 6, 1.0f, 0.36f, 0.22f, 1);
    strokeOutlined(cx, bandY + 20, th * 0.42f, "3D   -   1 v 1", 3, 0.45f, 0.75f, 1.0f, 1);
    drawButtons();
    glColor4f(1, 1, 1, 0.55f);
    bitmapCentered(cx, 24, "Mouse, or Arrow keys + Enter", GLUT_BITMAP_HELVETICA_12);
    if (showControls) drawControlsPanel(maxf(winW * 0.55f, cx + 200), winH * 0.5f + 230);
    end2D();
}

// ----------------------------------------------------------------------------
//  HUD
// ----------------------------------------------------------------------------
// Bars drain toward the outside edge of the screen; the pale strip behind the health
// bar is ghostHp, which lags so a big hit can be read.
void drawFighterBars(int i, float inner, float w, float top) {
    const Fighter& f = fg[i];
    const Rgb& c = looks[i].main;
    float x = i == 0 ? inner - w : inner;
    glColor4f(0.03f, 0.04f, 0.09f, 0.90f);
    roundRect(x - 6, top - 66, w + 12, 62, 8, true);
    // name plate
    glColor4f(c.r, c.g, c.b, 0.95f);
    float px = i == 0 ? x : x + w - 74;
    roundRect(px, top - 27, 74, 19, 4, true);
    glColor3f(1, 1, 1);
    bitmapCentered(px + 37, top - 22, i == 0 ? "YOU" : "CPU", GLUT_BITMAP_HELVETICA_12);
    // one pip for every knockdown suffered
    for (int k = 0; k < 3; k++) {
        float cx = i == 0 ? x + 92 + k * 18 : x + w - 92 - k * 18;
        if (k < f.kdCount) glColor3f(1.0f, 0.75f, 0.2f); else glColor4f(1, 1, 1, 0.16f);
        circle2D(cx, top - 18, 5.5f);
    }
    char s[32];
    snprintf(s, sizeof(s), "%d HP", (int)ceilf(maxf(0, f.hp)));
    glColor4f(1, 1, 1, 0.75f);
    if (i == 0) bitmapRight(inner - 2, top - 22, s, GLUT_BITMAP_HELVETICA_12);
    else bitmapText(inner + 2, top - 22, s, GLUT_BITMAP_HELVETICA_12);

    float hp = clampf(f.hp / f.maxHp, 0, 1), gh = clampf(f.ghostHp / f.maxHp, 0, 1), st = clampf(f.stamina / 100, 0, 1);
    float y = top - 49;
    glColor4f(0.16f, 0.17f, 0.24f, 1); rect2D(x, y, w, 17);
    glColor4f(1.0f, 0.90f, 0.75f, 0.9f); rect2D(i == 0 ? inner - w * gh : inner, y, w * gh, 17);
    float low = hp < 0.3f ? 0.75f + 0.25f * sinf(globalT * 12) : 1.0f;
    float x0 = i == 0 ? inner - w * hp : inner;
    gradRect(x0, y, w * hp, 17, c.r * 0.75f * low, c.g * 0.75f * low, c.b * 0.75f * low, 1,
             minf(1, c.r * 1.15f + 0.1f) * low, minf(1, c.g * 1.15f + 0.1f) * low, minf(1, c.b * 1.15f + 0.1f) * low, 1);
    y -= 11;
    glColor4f(0.16f, 0.17f, 0.24f, 1); rect2D(x, y, w, 7);
    if (st < 0.25f) glColor3f(1.0f, 0.45f, 0.15f); else glColor3f(0.35f, 0.88f, 0.50f);
    rect2D(i == 0 ? inner - w * st : inner, y, w * st, 7);
}

// ============================================================================
//  REQUIREMENTS 1 and 2 - round timer and score display
// ============================================================================
void drawScoreboard() {
    float cx = winW * 0.5f, top = winH - 10.0f, half = 122;
    float w = minf(430, cx - half - 34);
    drawFighterBars(0, cx - half - 14, w, top);
    drawFighterBars(1, cx + half + 14, w, top);

    glColor4f(0.03f, 0.04f, 0.09f, 0.94f);
    roundRect(cx - half, top - 90, half * 2, 86, 12, true);
    glLineWidth(2);
    glColor4f(1, 1, 1, 0.16f);
    roundRect(cx - half, top - 90, half * 2, 86, 12, false);
    glColor4f(looks[0].main.r, looks[0].main.g, looks[0].main.b, 0.95f);
    roundRect(cx - half + 7, top - 83, 62, 52, 8, true);
    glColor4f(looks[1].main.r, looks[1].main.g, looks[1].main.b, 0.95f);
    roundRect(cx + half - 69, top - 83, 62, 52, 8, true);
    char s[48];
    snprintf(s, sizeof(s), "%d", fg[0].score); strokeOutlined(cx - half + 38, top - 70, 27, s, 3.2f, 1, 1, 1, 1);
    snprintf(s, sizeof(s), "%d", fg[1].score); strokeOutlined(cx + half - 38, top - 70, 27, s, 3.2f, 1, 1, 1, 1);
    formatClock(s, sizeof(s), roundTime);
    if (roundTime < 10) strokeOutlined(cx, top - 70, 28, s, 3.4f, 1.0f, 0.35f, 0.3f, 1);
    else strokeOutlined(cx, top - 70, 28, s, 3.4f, 1.0f, 0.9f, 0.35f, 1);
    if (overtime) snprintf(s, sizeof(s), "OVERTIME"); else snprintf(s, sizeof(s), "ROUND %d OF %d", roundNo, ROUNDS);
    glColor3f(0.80f, 0.85f, 1.0f);
    bitmapCentered(cx, top - 23, s, GLUT_BITMAP_HELVETICA_12);
    glColor4f(1, 1, 1, 0.45f);
    bitmapCentered(cx, top - 86, "POINTS", GLUT_BITMAP_HELVETICA_10);
}

void drawHookMeter() {
    const Fighter& f = fg[0];
    float sx, sy;
    if (!f.charging || !project(f.x, RING_Y + 1.0f, f.z, sx, sy)) return;
    float bw = 18, bh = 130, x = sx - 96, y = sy - 50;
    glColor4f(0, 0, 0, 0.65f);
    roundRect(x - 5, y - 5, bw + 10, bh + 10, 6, true);
    glColor4f(0.2f, 1.0f, 0.4f, 0.35f);
    rect2D(x, y + HOOK_LO * bh, bw, (HOOK_HI - HOOK_LO) * bh);
    if (f.charge < HOOK_LO) glColor3f(1.0f, 0.85f, 0.25f);
    else if (f.charge <= HOOK_HI) glColor3f(0.25f, 1.0f, 0.45f);
    else glColor3f(1.0f, 0.3f, 0.25f);
    rect2D(x, y, bw, f.charge * bh);
    glColor3f(0.25f, 1.0f, 0.45f);
    glLineWidth(2);
    glBegin(GL_LINES);
    glVertex2f(x - 6, y + HOOK_LO * bh); glVertex2f(x + bw + 6, y + HOOK_LO * bh);
    glVertex2f(x - 6, y + HOOK_HI * bh); glVertex2f(x + bw + 6, y + HOOK_HI * bh);
    glEnd();
}

void drawHUD() {
    begin2D();
    gradRect(0, winH - 130.0f, (float)winW, 130, 0, 0, 0, 0, 0, 0, 0, 0.55f);
    gradRect(0, 0, (float)winW, 80, 0, 0, 0, 0.5f, 0, 0, 0, 0);
    if (flashT > 0) { glColor4f(1, 0.97f, 0.9f, flashT * 0.7f); rect2D(0, 0, (float)winW, (float)winH); }

    // Low health: red edges pulse
    float danger = clampf(1 - fg[0].hp / (fg[0].maxHp * 0.3f), 0, 1);
    if (danger > 0 && gstate == PLAYING) {
        float a = danger * (0.30f + 0.12f * sinf(globalT * 7));
        glBegin(GL_QUADS);
        for (int s = 0; s < 2; s++) {
            float x0 = s ? (float)winW : 0.0f, x1 = s ? winW * 0.82f : winW * 0.18f;
            glColor4f(0.8f, 0.03f, 0.02f, a); glVertex2f(x0, 0);
            glColor4f(0.8f, 0.03f, 0.02f, 0); glVertex2f(x1, 0); glVertex2f(x1, (float)winH);
            glColor4f(0.8f, 0.03f, 0.02f, a); glVertex2f(x0, (float)winH);
        }
        glEnd();
    }
    drawScoreboard();

    float cx = winW * 0.5f, sx, sy;
    char s[96];
    for (size_t i = 0; i < floats.size(); i++) {
        const FloatTxt& t = floats[i];
        if (project(t.x, t.y, t.z, sx, sy)) strokeOutlined(sx, sy, t.h * 130, t.s.c_str(), 2.8f, t.c.r, t.c.g, t.c.b, clampf(t.life * 2.5f, 0, 1));
    }
    for (int i = 0; i < 2; i++)
        if (fg[i].combo >= 2) {
            float pop = 1 + clampf(fg[i].comboT - 1.3f, 0, 0.2f) * 2, a = clampf(fg[i].comboT * 3, 0, 1);
            float x = i == 0 ? 120.0f : winW - 120.0f;
            snprintf(s, sizeof(s), "%d HITS", fg[i].combo);
            strokeOutlined(x, winH - 142.0f, 32 * pop, s, 3.6f, 1.0f, 0.80f, 0.25f, a);
        }
    drawHookMeter();

    if (fg[0].knockedDown && stopWinner < 0) {
        float w = 360, x = cx - w * 0.5f, y = winH * 0.20f;
        glColor4f(0.03f, 0.04f, 0.09f, 0.92f); roundRect(x - 10, y - 12, w + 20, 74, 12, true);
        glColor4f(0.2f, 0.2f, 0.28f, 1); rect2D(x, y, w, 20);
        glColor3f(0.30f, 0.90f, 0.50f); rect2D(x, y, w * fg[0].rise, 20);
        strokeOutlined(cx, y + 31, 20 + 2 * sinf(globalT * 16), "TAP SPACE TO GET UP", 3, 1, 1, 1, 1);
    }
    if (bigMsgT > 0) {
        float a = clampf(bigMsgT / 0.4f, 0, 1), pop = 1 + clampf((bigMsgT - 1.5f) * 1.6f, 0, 0.5f);
        strokeOutlined(cx, winH * 0.72f, 54 * pop, bigMsg.c_str(), 5, bigCol.r, bigCol.g, bigCol.b, a);
        if (!bigSub.empty()) { glColor4f(1, 1, 1, a); bitmapCentered(cx, winH * 0.72f - 32, bigSub); }
    }
    if (subMsgT > 0) { glColor4f(1, 1, 0.85f, clampf(subMsgT / 0.4f, 0, 1)); bitmapCentered(cx, winH - 128.0f, subMsg); }

    glColor4f(1, 1, 1, 0.60f);
    bitmapText(16, 16, "J: jab / cross     K: hold for hook     L: uppercut     SPACE: guard     E: slip     P: pause", GLUT_BITMAP_HELVETICA_12);
    snprintf(s, sizeof(s), "%s     Sound: %s", DIFFS[difficulty].name, soundOn ? "on" : "off");
    bitmapRight(winW - 16.0f, 16, s, GLUT_BITMAP_HELVETICA_12);
    end2D();
}

void statRow(float cx, float y, const char* name, int kind) {
    char s[32];
    for (int i = 0; i < 2; i++) {
        const Fighter& f = fg[i];
        if (kind == 0) snprintf(s, sizeof(s), "%d / %d", f.landed, f.thrown);
        else snprintf(s, sizeof(s), "%d", kind == 1 ? f.knockdowns : (kind == 2 ? f.counters : (kind == 3 ? f.parries + f.slips : (kind == 4 ? f.maxCombo : f.bigHit))));
        glColor3f(1, 1, 1);
        bitmapCentered(cx + (i == 0 ? -160 : 160), y, s);
    }
    glColor3f(0.72f, 0.76f, 0.88f);
    bitmapCentered(cx, y + 2, name, GLUT_BITMAP_HELVETICA_12);
}
void statHeader(float cx, float y) {
    glColor3f(1.0f, 0.42f, 0.32f); bitmapCentered(cx - 160, y, "YOU");
    glColor3f(0.45f, 0.68f, 1.0f); bitmapCentered(cx + 160, y, "CPU");
}

void drawBreak() {
    begin2D();
    float cx = winW * 0.5f, cy = winH * 0.5f;
    char s[64];
    drawScoreboard();
    glColor4f(0.03f, 0.04f, 0.09f, 0.90f);
    roundRect(cx - 230, cy - 165, 460, 330, 16, true);
    glLineWidth(2); glColor4f(1, 1, 1, 0.18f);
    roundRect(cx - 230, cy - 165, 460, 330, 16, false);
    snprintf(s, sizeof(s), "END OF ROUND %d", roundNo);
    strokeOutlined(cx, cy + 112, 30, s, 3.6f, 1.0f, 0.85f, 0.3f, 1);
    statHeader(cx, cy + 74);
    for (int i = 0; i < 2; i++) {
        snprintf(s, sizeof(s), "%d", roundPts[roundNo - 1][i]);
        glColor3f(1, 1, 1);
        bitmapCentered(cx + (i == 0 ? -160 : 160), cy + 44, s);
    }
    glColor3f(0.72f, 0.76f, 0.88f);
    bitmapCentered(cx, cy + 46, "ROUND POINTS", GLUT_BITMAP_HELVETICA_12);
    statRow(cx, cy + 18, "PUNCHES LANDED", 0);
    statRow(cx, cy - 8, "KNOCKDOWNS", 1);
    statRow(cx, cy - 34, "COUNTERS", 2);
    snprintf(s, sizeof(s), "Recovering in the corner... next round in %d", (int)ceilf(maxf(0, breakT)));
    glColor4f(1, 1, 1, 0.7f);
    bitmapCentered(cx, cy - 72, s, GLUT_BITMAP_HELVETICA_12);
    drawButtons();
    end2D();
}

void drawPause() {
    begin2D();
    glColor4f(0, 0, 0, 0.55f);
    rect2D(0, 0, (float)winW, (float)winH);
    strokeOutlined(winW * 0.5f, winH * 0.62f, 66, "PAUSED", 6, 1.0f, 0.36f, 0.22f, 1);
    drawButtons();
    end2D();
}

void drawGameOver() {
    begin2D();
    float cx = panelX(), cy = winH * 0.5f;
    glBegin(GL_QUADS);
    glColor4f(0.01f, 0.02f, 0.05f, 0.85f); glVertex2f(0, 0);
    glColor4f(0.01f, 0.02f, 0.05f, 0.0f);  glVertex2f(winW * 0.70f, 0); glVertex2f(winW * 0.70f, (float)winH);
    glColor4f(0.01f, 0.02f, 0.05f, 0.85f); glVertex2f(0, (float)winH);
    glEnd();
    if (winnerIdx == 0) strokeOutlined(cx, cy + 245, 66, "YOU WIN!", 6, 1.0f, 0.8f, 0.2f, 1);
    else if (winnerIdx == 1) strokeOutlined(cx, cy + 245, 66, "CPU WINS", 6, 0.45f, 0.68f, 1.0f, 1);
    else strokeOutlined(cx, cy + 245, 66, "DRAW", 6, 1, 1, 1, 1);
    glColor3f(1.0f, 0.9f, 0.6f);
    bitmapCentered(cx, cy + 212, winReason);

    glColor4f(0.03f, 0.04f, 0.09f, 0.82f);
    int rows = overtime ? ROUNDS + 1 : roundNo;
    float ph = 244 + rows * 22.0f;
    roundRect(cx - 230, cy + 196 - ph, 460, ph, 14, true);
    char s[64];
    snprintf(s, sizeof(s), "%d  -  %d", fg[0].score, fg[1].score);
    strokeOutlined(cx, cy + 152, 30, s, 3.4f, 1, 1, 1, 1);
    statHeader(cx, cy + 158);

    // Points round by round
    float y = cy + 122;
    for (int r = 0; r < rows; r++, y -= 22) {
        for (int i = 0; i < 2; i++) {
            bool best = roundPts[r][i] > roundPts[r][1 - i];
            snprintf(s, sizeof(s), "%d", roundPts[r][i]);
            if (best) glColor3f(1.0f, 0.85f, 0.35f); else glColor3f(0.8f, 0.8f, 0.85f);
            bitmapCentered(cx + (i == 0 ? -160 : 160), y, s);
        }
        if (r == ROUNDS) snprintf(s, sizeof(s), "OVERTIME"); else snprintf(s, sizeof(s), "ROUND %d", r + 1);
        glColor3f(0.72f, 0.76f, 0.88f);
        bitmapCentered(cx, y + 2, s, GLUT_BITMAP_HELVETICA_12);
    }
    y -= 6;
    glColor4f(1, 1, 1, 0.18f); rect2D(cx - 205, y + 14, 410, 1);
    y -= 8;
    const char* names[6] = { "PUNCHES LANDED", "KNOCKDOWNS", "COUNTERS", "PARRIES + SLIPS", "BEST COMBO", "HARDEST PUNCH" };
    for (int k = 0; k < 6; k++, y -= 23) statRow(cx, y, names[k], k);
    drawButtons();
    end2D();
}

// ----------------------------------------------------------------------------
//  GLUT callbacks
// ----------------------------------------------------------------------------
void display() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    layoutButtons();
    drawScene();
    if (gstate == MENU) drawMenu();
    else if (gstate == BREAK) drawBreak();
    else if (gstate == GAMEOVER) drawGameOver();
    else {
        drawHUD();
        if (gstate == PAUSED) drawPause();
    }
    glutSwapBuffers();
}

void goToMenu() {
    startGame();
    gstate = MENU;
    introT = 0; bigMsgT = 0; selBtn = 0; excite = 0;
    placeFighters(0.6f);
    camX = 0; camY = RING_Y + 2.4f; camZ = 6.4f; lookX = 0; lookY = 2; lookZ = 0; viewShift = 0.42f;
}

void activate(int id) {
    if (id == BTN_START || id == BTN_AGAIN) { startGame(); viewShift = 0; }
    else if (id == BTN_DIFF) difficulty = (difficulty + 1) % 3;
    else if (id == BTN_CONTROLS) showControls = !showControls;
    else if (id == BTN_EXIT) exit(0);
    else if (id == BTN_RESUME) { clearInput(); gstate = PLAYING; }
    else if (id == BTN_MENU) goToMenu();
    else if (id == BTN_NEXT) breakT = 0;
}

void moveSelection(int d) {
    int n = (int)buttons.size();
    if (n > 0) selBtn = (selBtn + d + n) % n;
}

void keyDownCB(unsigned char k, int, int) {
    // Lower-case every key, so holding SHIFT or CAPS LOCK can't leave a direction stuck
    if (k >= 'A' && k <= 'Z') k = (unsigned char)(k + 32);
    if (k == 'm') { soundOn = !soundOn; return; }
    if (k == 'f') {
        fullScreen = !fullScreen;
        if (fullScreen) glutFullScreen();
        else { glutPositionWindow(60, 40); glutReshapeWindow(1280, 720); }
        return;
    }
    if (k == 27 || k == 'p') {
        if (gstate == PLAYING) { gstate = PAUSED; selBtn = 0; }
        else if (gstate == PAUSED) activate(BTN_RESUME);
        return;
    }
    if (gstate != PLAYING) {
        if (k == 'w') moveSelection(-1);
        else if (k == 's') moveSelection(1);
        else if ((k == 13 || k == 10 || k == ' ') && !buttons.empty()) activate(buttons[selBtn].id);
        return;
    }
    keyDown[k] = true;
    if (k == ' ') spaceHit = true;
    if (k == 'j' || k == 'z') jabBuf = 0.20f;
    if (k == 'l' || k == 'c') upperBuf = 0.20f;
    if (k == 'e') dodgeBuf = 0.15f;
    if (k == 'k' || k == 'x') hookHeld = true;
}
void keyUpCB(unsigned char k, int, int) {
    if (k >= 'A' && k <= 'Z') k = (unsigned char)(k + 32);
    keyDown[k] = false;
    if ((k == 'k' || k == 'x') && hookHeld) { hookHeld = false; hookReleased = true; }
}
void specialDownCB(int k, int, int) {
    if (gstate != PLAYING) {
        if (k == GLUT_KEY_UP || k == GLUT_KEY_LEFT) moveSelection(-1);
        if (k == GLUT_KEY_DOWN || k == GLUT_KEY_RIGHT) moveSelection(1);
        return;
    }
    if (k >= 0 && k < 256) specDown[k] = true;
    if (k == 112 || k == 113) dodgeBuf = 0.15f;       // left / right SHIFT in freeglut
}
void specialUpCB(int k, int, int) { if (k >= 0 && k < 256) specDown[k] = false; }

int buttonAt(int x, int y) {
    float my = (float)(winH - y);
    for (size_t i = 0; i < buttons.size(); i++) {
        const Button& b = buttons[i];
        if (x >= b.x && x <= b.x + b.w && my >= b.y && my <= b.y + b.h) return (int)i;
    }
    return -1;
}
void mouseCB(int button, int state, int x, int y) {
    if (button != GLUT_LEFT_BUTTON || state != GLUT_DOWN || gstate == PLAYING) return;
    layoutButtons();
    int i = buttonAt(x, y);
    if (i >= 0) { selBtn = i; activate(buttons[i].id); }
}
void motionCB(int x, int y) {
    if (gstate == PLAYING) return;
    int i = buttonAt(x, y);
    if (i >= 0) selBtn = i;
}
void reshapeCB(int w, int h) {
    winW = w > 0 ? w : 1;
    winH = h > 0 ? h : 1;
    glViewport(0, 0, winW, winH);
}
void timerCB(int) {
    int now = glutGet(GLUT_ELAPSED_TIME);
    float dt = clampf((now - lastMs) / 1000.0f, 0, 0.05f);
    lastMs = now;
    update(dt);
    glutPostRedisplay();
    glutTimerFunc(16, timerCB, 0);
}

void initGL() {
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0); glEnable(GL_LIGHT1); glEnable(GL_LIGHT2);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_NORMALIZE);          // glScalef stretches normals; without this scaled shapes light wrongly
    glShadeModel(GL_SMOOTH);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LINE_SMOOTH);
    glEnable(GL_POINT_SMOOTH);
#if USE_MSAA
    glEnable(GL_MULTISAMPLE);
#endif
    GLfloat amb[] = { 0.10f, 0.10f, 0.14f, 1 }, fogCol[] = { 0.02f, 0.02f, 0.06f, 1 };
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogfv(GL_FOG_COLOR, fogCol);
    glFogf(GL_FOG_START, 14.0f);
    glFogf(GL_FOG_END, 60.0f);
    GLint sb = 0;
    glGetIntegerv(GL_STENCIL_BITS, &sb);
    hasStencil = sb > 0;

    quad = gluNewQuadric();
    gluQuadricNormals(quad, GLU_SMOOTH);
    listCube = glGenLists(1);
    glNewList(listCube, GL_COMPILE); glutSolidCube(1.0); glEndList();
    listBall = glGenLists(1);
    glNewList(listBall, GL_COMPILE); glutSolidSphere(1.0, 18, 14); glEndList();
    listBallLow = glGenLists(1);
    glNewList(listBallLow, GL_COMPILE); glutSolidSphere(1.0, 8, 6); glEndList();
    buildRingList();
    buildArenaList();
    initFans();
}

int main(int argc, char** argv) {
    srand((unsigned)time(0));
    glutInit(&argc, argv);
    unsigned int mode = GLUT_DOUBLE | GLUT_RGBA | GLUT_DEPTH | GLUT_STENCIL;
#if USE_MSAA
    mode |= GLUT_MULTISAMPLE;
#endif
    glutInitDisplayMode(mode);
    glutInitWindowSize(winW, winH);
    glutInitWindowPosition(60, 40);
    glutCreateWindow("Street Boxing 3D");
    glutIgnoreKeyRepeat(1);
    initLooks();
    initSound();
    initGL();
    goToMenu();

    glutDisplayFunc(display);
    glutReshapeFunc(reshapeCB);
    glutKeyboardFunc(keyDownCB);
    glutKeyboardUpFunc(keyUpCB);
    glutSpecialFunc(specialDownCB);
    glutSpecialUpFunc(specialUpCB);
    glutMouseFunc(mouseCB);
    glutPassiveMotionFunc(motionCB);
    glutMotionFunc(motionCB);
    lastMs = glutGet(GLUT_ELAPSED_TIME);
    glutTimerFunc(16, timerCB, 0);
    glutMainLoop();
    return 0;
}
