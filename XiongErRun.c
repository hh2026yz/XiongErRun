/* ============================================================================
 *  熊二快跑  (Xiong Er Run)  ——  C 语言 + Win32 GDI 跑酷小游戏 Demo
 * ----------------------------------------------------------------------------
 *  玩法：熊二在三条跑道上向前奔跑，左右换道躲避障碍，吃到蜂蜜加分。
 *        跑得越久，速度越快，障碍出现得越密。
 *
 *  操作：← → / A D   换道（只能在三条跑道之间，不会跑出跑道）
 *        空格 / ↑    跳跃（跳过石头、树桩、蜂巢）
 *        P 暂停      R 重开      Esc 退出
 *
 *  编译：1) 用 Visual Studio 打开 XiongErRun.sln，按 F5
 *        2) 双击 build.bat 一键编译
 *        3) 命令行：cl XiongErRun.c /link user32.lib gdi32.lib /SUBSYSTEM:WINDOWS
 * ==========================================================================*/

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

/* ---------------------------- 画面与规则常量 ---------------------------- */
enum { WINDOW_W = 900, WINDOW_H = 720, RENDER_SCALE = 2 };

#define LANE_COUNT  3
#define ROAD_W      540
#define ROAD_X      ((WINDOW_W - ROAD_W) / 2)
#define LANE_W      (ROAD_W / LANE_COUNT)

#define MAX_OBS     48
#define MAX_HONEY   16

#define SPEED_START   300.0f   /* 起跑速度  px/秒 */
#define SPEED_MAX     980.0f   /* 最高速度  px/秒 */
#define SPEED_GROWTH  9.0f     /* 每秒增加多少速度 */

#define PLAYER_Y      (WINDOW_H - 132)   /* 熊二脚底所在 y */
#define GRAVITY       2300.0f
#define JUMP_V        780.0f
#define JUMP_CLEAR    48.0f    /* 高于这个高度就算“跳过去了” */

/* 游戏状态 */
enum { ST_READY = 0, ST_RUN, ST_PAUSE, ST_OVER };

/* ------------------------------- 数据结构 ------------------------------- */
typedef struct {
    int   active;
    int   lane;      /* 0 / 1 / 2 */
    int   type;      /* 0 石头  1 树桩  2 蜂巢 */
    int   hit;       /* 已经撞过了（避免重复判定） */
    float y;         /* 顶部 y 坐标 */
    float w, h;
} Obstacle;

typedef struct {
    int   active;
    int   lane;
    float y;
    float phase;     /* 上下浮动动画相位 */
} Honey;

/* ------------------------------- 全局状态 ------------------------------- */
static HWND     g_hwnd        = NULL;
static HDC      g_memDC       = NULL;
static HBITMAP  g_memBmp      = NULL;
static int      g_running     = 1;
static int      g_clientW     = WINDOW_W;   /* 实际客户区大小（按屏幕等比缩放） */
static int      g_clientH     = WINDOW_H;

static int      g_state       = ST_READY;
static float    g_time        = 0.0f;   /* 本局已跑时间 */
static float    g_speed       = SPEED_START;
static float    g_score       = 0.0f;
static int      g_best        = 0;
static int      g_honeyGot    = 0;

static int      g_lane        = 1;      /* 当前目标跑道 */
static float    g_playerX     = 0.0f;   /* 熊二实际 x（平滑动画用） */
static float    g_jumpY       = 0.0f;   /* 离地高度 */
static float    g_jumpV       = 0.0f;
static int      g_airborne    = 0;

static float    g_animTime    = 0.0f;
static float    g_scroll      = 0.0f;   /* 路面滚动距离 */
static float    g_spawnTimer  = 0.0f;
static float    g_honeyTimer  = 0.0f;
static float    g_shake       = 0.0f;
static float    g_hitFlash    = 0.0f;
static float    g_pickFlash   = 0.0f;

static Obstacle g_obs[MAX_OBS];
static Honey    g_honey[MAX_HONEY];

static HFONT    g_fontTitle   = NULL;
static HFONT    g_fontBig     = NULL;
static HFONT    g_fontMid     = NULL;
static HFONT    g_fontSmall   = NULL;

/* ------------------------------- 小工具 -------------------------------- */
static int LaneCenter(int lane)
{
    return ROAD_X + LANE_W * lane + LANE_W / 2;
}

static float Clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int   Clampi(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* ------------------------------ 绘图基元 ------------------------------- */
static void FillRectC(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    HBRUSH br, ob;
    HPEN   op;
    if (w <= 0 || h <= 0) return;
    br = CreateSolidBrush(c);
    ob = (HBRUSH)SelectObject(dc, br);
    op = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
    Rectangle(dc, x, y, x + w + 1, y + h + 1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
}

static void FillEllipseC(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    HBRUSH br, ob;
    HPEN   op;
    if (w <= 0 || h <= 0) return;
    br = CreateSolidBrush(c);
    ob = (HBRUSH)SelectObject(dc, br);
    op = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, x, y, x + w + 1, y + h + 1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
}

static void StrokeEllipseC(HDC dc, int x, int y, int w, int h, COLORREF c, int width)
{
    HPEN pn, op;
    pn = CreatePen(PS_SOLID, width, c);
    op = (HPEN)SelectObject(dc, pn);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, x, y, x + w + 1, y + h + 1);
    SelectObject(dc, op);
    DeleteObject(pn);
}

static void PanelC(HDC dc, int x, int y, int w, int h, COLORREF fill, COLORREF border, int rad)
{
    HBRUSH br, ob;
    HPEN   pn, op;
    br = CreateSolidBrush(fill);
    pn = CreatePen(PS_SOLID, 4, border);
    ob = (HBRUSH)SelectObject(dc, br);
    op = (HPEN)SelectObject(dc, pn);
    RoundRect(dc, x, y, x + w, y + h, rad, rad);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pn);
}

/* align: 0 左对齐, 1 居中, 2 右对齐（x 为基准点） */
static void TextC(HDC dc, const wchar_t *s, int x, int y, int size, HFONT font,
                  COLORREF col, int align, int shadow)
{
    HFONT of;
    SIZE  sz;
    int   len = lstrlenW(s);

    of = (HFONT)SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    GetTextExtentPoint32W(dc, s, len, &sz);

    if (align == 1)      x -= sz.cx / 2;
    else if (align == 2) x -= sz.cx;

    if (shadow) {
        SetTextColor(dc, RGB(28, 26, 34));
        TextOutW(dc, x + 3, y + 3, s, len);
    }
    SetTextColor(dc, col);
    TextOutW(dc, x, y, s, len);

    SelectObject(dc, of);
}

/* ============================== 游戏逻辑 ============================== */

static void ResetGame(void)
{
    int i;
    g_time = 0.0f;
    g_speed = SPEED_START;
    g_score = 0.0f;
    g_honeyGot = 0;
    g_lane = 1;
    g_playerX = (float)LaneCenter(1);
    g_jumpY = 0.0f;
    g_jumpV = 0.0f;
    g_airborne = 0;
    g_scroll = 0.0f;
    g_spawnTimer = 1.1f;
    g_honeyTimer = 2.0f;
    g_shake = 0.0f;
    g_hitFlash = 0.0f;
    g_pickFlash = 0.0f;
    for (i = 0; i < MAX_OBS; ++i)   g_obs[i].active = 0;
    for (i = 0; i < MAX_HONEY; ++i) g_honey[i].active = 0;
}

/* 某条跑道在 [y0,y1] 区间内是否已经有障碍（防止不公平重叠） */
static int LaneBusyNear(int lane, float y0, float y1)
{
    int i;
    for (i = 0; i < MAX_OBS; ++i) {
        Obstacle *o = &g_obs[i];
        if (!o->active || o->lane != lane) continue;
        if (o->y + o->h > y0 && o->y < y1) return 1;
    }
    return 0;
}

/* 障碍越跑越密：间隔缩短 + 一次出现 1~2 个 */
static float SpawnInterval(void)
{
    float iv = 1.45f - g_time * 0.0115f;
    if (iv < 0.60f) iv = 0.60f;
    return iv;
}

static void SpawnWave(void)
{
    int order[3] = { 0, 1, 2 };
    int count = 1, i, j, tmp;
    float p2 = 0.0f, r;

    if (g_time > 10.0f) p2 = 0.22f;
    if (g_time > 25.0f) p2 = 0.42f;
    if (g_time > 45.0f) p2 = 0.62f;
    if (g_time > 70.0f) p2 = 0.80f;

    r = (float)rand() / (float)RAND_MAX;
    if (r < p2) count = 2;

    for (i = 2; i > 0; --i) {           /* 洗牌，随机选跑道 */
        j = rand() % (i + 1);
        tmp = order[i]; order[i] = order[j]; order[j] = tmp;
    }

    for (i = 0; i < count; ++i) {
        int lane = order[i];
        int k;
        if (LaneBusyNear(lane, -180.0f, 60.0f)) continue;
        for (k = 0; k < MAX_OBS; ++k) {
            if (!g_obs[k].active) {
                Obstacle *o = &g_obs[k];
                o->active = 1;
                o->lane = lane;
                o->type = rand() % 3;
                o->hit = 0;
                o->y = -150.0f - (float)(i * 46);
                if (o->type == 0)      { o->w = 96.0f; o->h = 82.0f; }
                else if (o->type == 1) { o->w = 86.0f; o->h = 84.0f; }
                else                   { o->w = 82.0f; o->h = 86.0f; }
                break;
            }
        }
    }
}

static void SpawnHoney(void)
{
    int k, lane;
    lane = rand() % LANE_COUNT;
    if (LaneBusyNear(lane, -240.0f, 40.0f)) return;
    for (k = 0; k < MAX_HONEY; ++k) {
        if (!g_honey[k].active) {
            g_honey[k].active = 1;
            g_honey[k].lane = lane;
            g_honey[k].y = -110.0f;
            g_honey[k].phase = 0.0f;
            break;
        }
    }
}

static int HitTestObstacle(const Obstacle *o)
{
    float px = g_playerX;
    float pTop, pBot, pL, pR;
    float oL, oR, oTop, oBot;

    if (g_jumpY > JUMP_CLEAR) return 0;      /* 跳在空中，越过去了 */

    pBot = (float)PLAYER_Y;
    pTop = pBot - 78.0f;
    pL = px - 26.0f;
    pR = px + 26.0f;

    oL = (float)LaneCenter(o->lane) - o->w * 0.40f;
    oR = (float)LaneCenter(o->lane) + o->w * 0.40f;
    oTop = o->y + o->h * 0.22f;
    oBot = o->y + o->h * 0.92f;

    if (pR < oL || pL > oR) return 0;
    if (pBot < oTop || pTop > oBot) return 0;
    return 1;
}

static void GameOver(void)
{
    int sc = (int)g_score;
    if (sc > g_best) g_best = sc;
    g_state = ST_OVER;
    g_shake = 16.0f;
    g_hitFlash = 1.0f;
}

static void UpdateGame(float dt)
{
    int i;

    g_animTime += dt;
    if (g_shake > 0.0f)     g_shake = (g_shake > dt * 60.0f) ? g_shake - dt * 60.0f : 0.0f;
    if (g_hitFlash > 0.0f)  g_hitFlash -= dt * 1.6f;
    if (g_pickFlash > 0.0f) g_pickFlash -= dt * 3.0f;

    if (g_state == ST_READY) {                /* 标题界面：路面缓慢滚动 */
        g_scroll += 110.0f * dt;
        return;
    }
    if (g_state != ST_RUN) return;

    /* ---- 难度随时间增长 ---- */
    g_time += dt;
    g_speed = SPEED_START + g_time * SPEED_GROWTH;
    if (g_speed > SPEED_MAX) g_speed = SPEED_MAX;

    g_scroll += g_speed * dt;
    g_score += g_speed * dt * 0.05f;

    /* ---- 左右换道（限制在 0~2 条跑道内，绝不会跑出跑道） ---- */
    {
        float tx = (float)LaneCenter(g_lane);
        float k = 1.0f - (float)exp(-16.0 * (double)dt);
        g_playerX += (tx - g_playerX) * k;
        if (fabsf(tx - g_playerX) < 0.4f) g_playerX = tx;
    }

    /* ---- 跳跃 ---- */
    if (g_airborne) {
        g_jumpV -= GRAVITY * dt;
        g_jumpY += g_jumpV * dt;
        if (g_jumpY <= 0.0f) {
            g_jumpY = 0.0f;
            g_jumpV = 0.0f;
            g_airborne = 0;
        }
    }

    /* ---- 生成障碍 / 蜂蜜 ---- */
    g_spawnTimer -= dt;
    if (g_spawnTimer <= 0.0f) {
        SpawnWave();
        g_spawnTimer = SpawnInterval() * (0.85f + (float)(rand() % 30) / 100.0f);
    }
    g_honeyTimer -= dt;
    if (g_honeyTimer <= 0.0f) {
        SpawnHoney();
        g_honeyTimer = 2.2f + (float)(rand() % 160) / 100.0f;
    }

    /* ---- 障碍前进 + 碰撞 ---- */
    for (i = 0; i < MAX_OBS; ++i) {
        Obstacle *o = &g_obs[i];
        if (!o->active) continue;
        o->y += g_speed * dt;
        if (o->y > WINDOW_H + 160) { o->active = 0; continue; }
        if (!o->hit && HitTestObstacle(o)) {
            o->hit = 1;
            GameOver();
            return;
        }
    }

    /* ---- 蜂蜜前进 + 收集 ---- */
    for (i = 0; i < MAX_HONEY; ++i) {
        Honey *h = &g_honey[i];
        if (!h->active) continue;
        h->y += g_speed * dt;
        h->phase += dt * 6.0f;
        if (h->y > WINDOW_H + 100) { h->active = 0; continue; }
        if (fabsf(g_playerX - (float)LaneCenter(h->lane)) < 52.0f &&
            h->y + 30.0f > (float)(PLAYER_Y - 78) && h->y < (float)PLAYER_Y &&
            g_jumpY < 70.0f) {
            h->active = 0;
            g_score += 60.0f;
            g_honeyGot++;
            g_pickFlash = 1.0f;
        }
    }
}

/* ============================== 画面绘制 ============================== */

/* 草地上的灌木（提供速度感） */
static void DrawBush(HDC dc, int x, int y, float s)
{
    int r = (int)(34 * s);
    FillRectC(dc, x - 5, y, 10, (int)(20 * s), RGB(104, 74, 44));
    FillEllipseC(dc, x - r, y - r, r * 2, r * 2, RGB(62, 132, 74));
    FillEllipseC(dc, x - r - (int)(14 * s), y - r + (int)(8 * s), (int)(r * 1.5f), (int)(r * 1.5f), RGB(78, 152, 88));
    FillEllipseC(dc, x - (int)(6 * s), y - r - (int)(10 * s), (int)(r * 1.8f), (int)(r * 1.7f), RGB(88, 164, 96));
}

static void DrawFlower(HDC dc, int x, int y)
{
    FillEllipseC(dc, x - 4, y, 8, 16, RGB(70, 140, 80));
    FillEllipseC(dc, x - 7, y - 6, 14, 14, RGB(246, 236, 158));
    FillEllipseC(dc, x - 3, y - 2, 6, 6, RGB(238, 146, 76));
}

static void DrawBackground(HDC dc)
{
    int off, y, i;

    /* 草地 */
    FillRectC(dc, 0, 0, WINDOW_W, WINDOW_H, RGB(110, 178, 100));

    /* 草地横纹，随滚动移动 —— 速度感来源之一 */
    off = (int)fmodf(g_scroll * 0.85f, 120.0f);
    for (y = -120; y < WINDOW_H + 120; y += 120) {
        FillRectC(dc, 0, y + off, WINDOW_W, 58, RGB(100, 168, 92));
    }

    /* 两侧灌木、小花 */
    off = (int)fmodf(g_scroll * 0.85f, 232.0f);
    for (y = -232; y < WINDOW_H + 232; y += 232) {
        DrawBush(dc, ROAD_X - 62, y + off + 60, 1.0f);
        DrawBush(dc, ROAD_X + ROAD_W + 62, y + off + 176, 1.1f);
        DrawFlower(dc, ROAD_X - 112, y + off + 150);
        DrawFlower(dc, ROAD_X + ROAD_W + 128, y + off + 40);
    }

    /* 路肩 */
    FillRectC(dc, ROAD_X - 12, 0, ROAD_W + 24, WINDOW_H, RGB(196, 192, 182));
    FillRectC(dc, ROAD_X - 6, 0, ROAD_W + 12, WINDOW_H, RGB(228, 226, 218));

    /* 路面 */
    FillRectC(dc, ROAD_X, 0, ROAD_W, WINDOW_H, RGB(74, 76, 86));

    /* 车道内的车辙，让路面不那么平 */
    for (i = 0; i < LANE_COUNT; ++i) {
        int cx = LaneCenter(i);
        FillRectC(dc, cx - 58, 0, 12, WINDOW_H, RGB(68, 70, 80));
        FillRectC(dc, cx + 46, 0, 12, WINDOW_H, RGB(68, 70, 80));
    }

    /* 车道分隔虚线（滚动） */
    {
        int dash = 46, gap = 32, step = dash + gap;
        int o = (int)fmodf(g_scroll, (float)step);
        int lx;
        for (i = 1; i < LANE_COUNT; ++i) {
            lx = ROAD_X + LANE_W * i;
            for (y = -step; y < WINDOW_H + step; y += step) {
                FillRectC(dc, lx - 4, y + o, 8, dash, RGB(238, 236, 228));
            }
        }
    }

    /* 跑道外边框 */
    FillRectC(dc, ROAD_X + 4, 0, 6, WINDOW_H, RGB(246, 244, 236));
    FillRectC(dc, ROAD_X + ROAD_W - 10, 0, 6, WINDOW_H, RGB(246, 244, 236));
}

/* -------------------------------- 熊二 -------------------------------- */
#define FUR       RGB(172, 118, 66)
#define FUR_DARK  RGB(140, 92, 48)
#define BELLY     RGB(232, 200, 152)
#define MUZZLE    RGB(244, 222, 184)

static void DrawBear(HDC dc, float cx, float footY, float lift, float anim, int dead)
{
    int x = (int)cx;
    int base = (int)(footY - lift);
    int swing = (int)(sinf(anim * 15.0f) * 9.0f);
    int bob = (int)(sinf(anim * 15.0f + 1.2f) * 3.0f);
    int headY, earR = 15, i;

    /* 影子（跳起来时变小变淡） */
    {
        float k = 1.0f - Clampf(lift / 150.0f, 0.0f, 0.55f);
        int sw = (int)(78 * k), sh = (int)(20 * k);
        FillEllipseC(dc, x - sw / 2, (int)footY - sh / 2 + 6, sw, sh, RGB(62, 118, 66));
    }

    /* 腿 */
    FillEllipseC(dc, x - 30, base - 40 + swing / 2, 30, 46, FUR_DARK);
    FillEllipseC(dc, x + 2,  base - 40 - swing / 2, 30, 46, FUR);
    FillEllipseC(dc, x - 32, base - 14 + swing / 3, 32, 20, RGB(84, 56, 34));
    FillEllipseC(dc, x + 2,  base - 14 - swing / 3, 32, 20, RGB(84, 56, 34));

    /* 身体 */
    FillEllipseC(dc, x - 40, base - 96 + bob, 80, 74, FUR);
    FillEllipseC(dc, x - 26, base - 84 + bob, 52, 54, BELLY);

    /* 手臂 */
    FillEllipseC(dc, x - 52, base - 82 - swing / 2 + bob, 24, 44, FUR);
    FillEllipseC(dc, x + 28, base - 82 + swing / 2 + bob, 24, 44, FUR_DARK);

    /* 头 */
    headY = base - 108 + bob;
    FillEllipseC(dc, x - 26, headY - 42, earR * 2 + 4, earR * 2 + 4, FUR_DARK);
    FillEllipseC(dc, x + 26 - earR, headY - 42, earR * 2 + 4, earR * 2 + 4, FUR);
    FillEllipseC(dc, x - 22, headY - 36, earR + 4, earR + 4, RGB(196, 140, 96));
    FillEllipseC(dc, x + 30 - earR, headY - 36, earR + 4, earR + 4, RGB(196, 140, 96));

    FillEllipseC(dc, x - 40, headY - 40, 80, 78, FUR);

    /* 嘴部 */
    FillEllipseC(dc, x - 24, headY + 2, 48, 36, MUZZLE);
    /* 鼻子 */
    FillEllipseC(dc, x - 11, headY - 10, 22, 16, RGB(70, 46, 34));
    FillEllipseC(dc, x - 5, headY - 8, 7, 6, RGB(120, 92, 76));

    /* 眼睛 */
    if (dead) {
        /* X 形眼睛：用两条粗线画 */
        HPEN pn = CreatePen(PS_SOLID, 5, RGB(46, 34, 30));
        HPEN op = (HPEN)SelectObject(dc, pn);
        int ex, ey;
        for (i = 0; i < 2; ++i) {
            ex = x - 18 + i * 30;
            ey = headY - 18;
            MoveToEx(dc, ex - 7, ey - 7, NULL);
            LineTo(dc, ex + 7, ey + 7);
            MoveToEx(dc, ex + 7, ey - 7, NULL);
            LineTo(dc, ex - 7, ey + 7);
        }
        SelectObject(dc, op);
        DeleteObject(pn);
    } else {
        FillEllipseC(dc, x - 22, headY - 24, 15, 19, RGB(48, 36, 32));
        FillEllipseC(dc, x + 8,  headY - 24, 15, 19, RGB(48, 36, 32));
        FillEllipseC(dc, x - 18, headY - 22, 6, 7, RGB(255, 255, 255));
        FillEllipseC(dc, x + 12, headY - 22, 6, 7, RGB(255, 255, 255));
        /* 腮红 */
        FillEllipseC(dc, x - 34, headY - 2, 16, 10, RGB(228, 148, 122));
        FillEllipseC(dc, x + 20, headY - 2, 16, 10, RGB(228, 148, 122));
    }

    /* 跑动时身后的小尘土 */
    if (!dead && lift < 8.0f) {
        int p;
        for (i = 0; i < 3; ++i) {
            p = (int)fmodf(anim * 100.0f + i * 16.0f, 48.0f);
            FillEllipseC(dc, x - 40 - p, (int)footY - 6 - (p / 6), 14 - i * 2, 9, RGB(126, 128, 138));
        }
    }
}

/* ------------------------------- 障碍物 ------------------------------- */
static void DrawObstacle(HDC dc, const Obstacle *o)
{
    int cx = LaneCenter(o->lane);
    int y = (int)o->y;
    int w = (int)o->w, h = (int)o->h;
    int x = cx - w / 2;

    FillEllipseC(dc, x - 6, y + h - 20, w + 12, 24, RGB(60, 112, 64));

    if (o->type == 0) {          /* 石头 */
        FillEllipseC(dc, x, y + (int)(h * 0.28f), w, (int)(h * 0.74f), RGB(124, 128, 138));
        FillEllipseC(dc, x + (int)(w * 0.08f), y, (int)(w * 0.84f), (int)(h * 0.62f), RGB(158, 164, 176));
        FillEllipseC(dc, x + (int)(w * 0.22f), y + (int)(h * 0.08f), (int)(w * 0.30f), (int)(h * 0.22f), RGB(202, 208, 218));
        FillEllipseC(dc, x + (int)(w * 0.60f), y + (int)(h * 0.34f), (int)(w * 0.16f), (int)(h * 0.12f), RGB(104, 108, 118));
    } else if (o->type == 1) {   /* 树桩 */
        FillRectC(dc, x + (int)(w * 0.14f), y + (int)(h * 0.24f), (int)(w * 0.72f), (int)(h * 0.68f), RGB(122, 80, 46));
        FillEllipseC(dc, x + (int)(w * 0.14f), y + (int)(h * 0.62f), (int)(w * 0.72f), (int)(h * 0.28f), RGB(104, 66, 38));
        FillEllipseC(dc, x + (int)(w * 0.10f), y + (int)(h * 0.04f), (int)(w * 0.80f), (int)(h * 0.36f), RGB(198, 150, 98));
        FillEllipseC(dc, x + (int)(w * 0.26f), y + (int)(h * 0.13f), (int)(w * 0.48f), (int)(h * 0.20f), RGB(172, 124, 76));
        FillEllipseC(dc, x + (int)(w * 0.42f), y + (int)(h * 0.19f), (int)(w * 0.16f), (int)(h * 0.09f), RGB(146, 100, 60));
    } else {                     /* 蜂巢 */
        FillEllipseC(dc, x + (int)(w * 0.08f), y + (int)(h * 0.06f), (int)(w * 0.84f), (int)(h * 0.30f), RGB(230, 172, 52));
        FillEllipseC(dc, x, y + (int)(h * 0.24f), w, (int)(h * 0.40f), RGB(244, 190, 66));
        FillEllipseC(dc, x + (int)(w * 0.08f), y + (int)(h * 0.50f), (int)(w * 0.84f), (int)(h * 0.38f), RGB(230, 172, 52));
        FillEllipseC(dc, x + (int)(w * 0.30f), y + (int)(h * 0.04f), (int)(w * 0.40f), (int)(h * 0.18f), RGB(160, 110, 42));
        FillEllipseC(dc, x + (int)(w * 0.20f), y + (int)(h * 0.30f), (int)(w * 0.22f), (int)(h * 0.12f), RGB(252, 214, 120));
    }
}

/* ------------------------------- 蜂蜜罐 ------------------------------- */
static void DrawHoney(HDC dc, const Honey *h)
{
    int cx = LaneCenter(h->lane);
    int y = (int)(h->y + sinf(h->phase) * 4.0f);
    int w = 54, hh = 60;
    int x = cx - w / 2;

    FillEllipseC(dc, x + 4, y + hh - 12, w - 8, 16, RGB(60, 112, 64));
    FillRectC(dc, x + 6, y + 14, w - 12, hh - 22, RGB(238, 168, 38));
    FillEllipseC(dc, x + 6, y + 8, w - 12, 20, RGB(252, 198, 72));
    FillEllipseC(dc, x + 2, y + hh - 24, w - 4, 20, RGB(222, 152, 30));
    /* 盖子 */
    FillRectC(dc, x + 10, y + 2, w - 20, 10, RGB(150, 104, 44));
    FillEllipseC(dc, x + 10, y - 2, w - 20, 10, RGB(176, 126, 56));
    /* 高光 */
    FillEllipseC(dc, x + 14, y + 22, 8, 18, RGB(255, 226, 150));
}

/* -------------------------------- HUD -------------------------------- */
static void DrawHud(HDC dc)
{
    wchar_t buf[128];
    int barX = WINDOW_W - 42 - 190;
    int barY = 30;
    float p;

    FillRectC(dc, 0, 0, WINDOW_W, 72, RGB(30, 36, 48));
    FillRectC(dc, 0, 72, WINDOW_W, 4, RGB(52, 62, 80));

    /* 分数 */
    wsprintfW(buf, L"%d", (int)g_score);
    TextC(dc, L"\u5206\u6570", 26, 10, 22, g_fontSmall, RGB(150, 162, 182), 0, 0);
    TextC(dc, buf, 26, 30, 34, g_fontBig, RGB(255, 255, 255), 0, 0);

    /* 最高分 */
    wsprintfW(buf, L"%d", g_best);
    TextC(dc, L"\u6700\u9AD8", 178, 10, 22, g_fontSmall, RGB(150, 162, 182), 0, 0);
    TextC(dc, buf, 178, 30, 34, g_fontMid, RGB(255, 214, 102), 0, 0);

    /* 时间（wsprintf 不支持 %f，这里用整数拼小数） */
    wsprintfW(buf, L"%d.%d s", (int)g_time, (int)(g_time * 10.0f) % 10);
    TextC(dc, L"\u65F6\u95F4", 320, 10, 22, g_fontSmall, RGB(150, 162, 182), 0, 0);
    TextC(dc, buf, 320, 30, 34, g_fontMid, RGB(178, 226, 250), 0, 0);

    /* 蜂蜜数 */
    wsprintfW(buf, L"x %d", g_honeyGot);
    TextC(dc, L"\u8702\u871C", 452, 10, 22, g_fontSmall, RGB(150, 162, 182), 0, 0);
    TextC(dc, buf, 452, 30, 32, g_fontMid,
          g_pickFlash > 0.0f ? RGB(255, 236, 120) : RGB(255, 255, 255), 0, 0);

    /* 速度条 */
    p = (g_speed - SPEED_START) / (SPEED_MAX - SPEED_START);
    p = Clampf(p, 0.0f, 1.0f);
    TextC(dc, L"\u901F\u5EA6", barX, 8, 20, g_fontSmall, RGB(150, 162, 182), 0, 0);
    wsprintfW(buf, L"%d", (int)(g_speed + 0.5f));
    TextC(dc, buf, barX + 190, 6, 24, g_fontMid, RGB(255, 255, 255), 2, 0);
    FillRectC(dc, barX, barY, 190, 16, RGB(22, 26, 36));
    FillRectC(dc, barX + 2, barY + 2, (int)((190 - 4) * p), 12, RGB(240, 132, 60));
    if (p > 0.98f) {
        FillRectC(dc, barX + 2, barY + 2, 186, 12,
                  (int)(g_animTime * 6.0f) % 2 ? RGB(255, 96, 64) : RGB(240, 132, 60));
    }
    TextC(dc, L"P \u6682\u505C", barX, barY + 22, 18, g_fontSmall, RGB(120, 132, 152), 0, 0);
}

/* ------------------------------ 各种界面 ------------------------------ */
static void DrawReadyScreen(HDC dc)
{
    int blink = ((int)(g_animTime * 2.0f) % 2);

    PanelC(dc, 130, 150, 640, 420, RGB(36, 44, 60), RGB(96, 112, 140), 26);
    PanelC(dc, 146, 166, 608, 388, RGB(44, 54, 74), RGB(120, 138, 170), 20);

    TextC(dc, L"\u718A\u4E8C\u5FEB\u8DD1", 450, 190, 68, g_fontTitle, RGB(255, 206, 92), 1, 1);
    TextC(dc, L"\u4E09\u6761\u8DD1\u9053 \u00B7 \u8D8A\u8DD1\u8D8A\u5FEB \u00B7 \u969C\u788D\u8D8A\u6765\u8D8A\u591A",
          450, 276, 26, g_fontMid, RGB(186, 202, 224), 1, 0);

    TextC(dc, L"\u2190 \u2192  \u6216  A / D   \u5DE6\u53F3\u6362\u9053", 450, 336, 26, g_fontMid, RGB(232, 238, 248), 1, 0);
    TextC(dc, L"\u7A7A\u683C  /  \u2191   \u8DF3\u8DC3\u8EB2\u969C\u788D", 450, 376, 26, g_fontMid, RGB(232, 238, 248), 1, 0);
    TextC(dc, L"\u5403\u5230\u8702\u871C\u7F50 +60 \u5206", 450, 416, 24, g_fontSmall, RGB(255, 214, 102), 1, 0);
    TextC(dc, L"P \u6682\u505C    R \u91CD\u5F00    Esc \u9000\u51FA", 450, 456, 22, g_fontSmall, RGB(140, 154, 176), 1, 0);

    if (blink) {
        TextC(dc, L"\u6309 \u7A7A\u683C \u5F00\u59CB\u5954\u8DD1", 450, 510, 36, g_fontBig, RGB(126, 226, 146), 1, 1);
    }
}

static void DrawPauseScreen(HDC dc)
{
    PanelC(dc, 270, 250, 360, 200, RGB(36, 44, 60), RGB(96, 112, 140), 24);
    TextC(dc, L"\u5DF2\u6682\u505C", 450, 282, 52, g_fontTitle, RGB(255, 255, 255), 1, 1);
    TextC(dc, L"\u6309 P \u7EE7\u7EED\u5954\u8DD1", 450, 370, 26, g_fontMid, RGB(170, 190, 216), 1, 0);
}

static void DrawOverScreen(HDC dc)
{
    wchar_t buf[128];

    PanelC(dc, 210, 128, 480, 312, RGB(36, 44, 60), RGB(180, 96, 96), 24);
    TextC(dc, L"\u6E38\u620F\u7ED3\u675F", 450, 152, 50, g_fontTitle, RGB(255, 128, 110), 1, 1);

    TextC(dc, L"\u672C\u5C40\u5206\u6570", 450, 232, 24, g_fontSmall, RGB(160, 176, 198), 1, 0);
    wsprintfW(buf, L"%d", (int)g_score);
    TextC(dc, buf, 450, 256, 56, g_fontBig, RGB(255, 255, 255), 1, 1);

    wsprintfW(buf, L"\u6700\u9AD8\u5206\u6570  %d", g_best);
    TextC(dc, buf, 450, 328, 24, g_fontMid, RGB(255, 214, 102), 1, 0);

    wsprintfW(buf, L"\u8DD1\u4E86 %d.%d \u79D2 \u00B7 \u6700\u9AD8\u901F\u5EA6 %d",
              (int)g_time, (int)(g_time * 10.0f) % 10, (int)(g_speed + 0.5f));
    TextC(dc, buf, 450, 360, 22, g_fontSmall, RGB(150, 166, 190), 1, 0);

    if ((int)(g_animTime * 2.0f) % 2) {
        TextC(dc, L"\u518D\u6309 \u7A7A\u683C \u6765\u4E00\u5C40", 450, 396, 26, g_fontMid, RGB(126, 226, 146), 1, 0);
    }
}

static void Render(void)
{
    HDC     hdc = GetDC(g_hwnd);
    HDC     dc = g_memDC;
    int     i;
    XFORM   xf, id;
    int     sx = 0, sy = 0;

    /* 2 倍分辨率绘制，最后缩小 —— 用超采样换取平滑边缘 */
    xf.eM11 = (FLOAT)RENDER_SCALE; xf.eM12 = 0.0f;
    xf.eM21 = 0.0f;                xf.eM22 = (FLOAT)RENDER_SCALE;
    xf.eDx = 0.0f;                 xf.eDy = 0.0f;
    SetGraphicsMode(dc, GM_ADVANCED);
    SetWorldTransform(dc, &xf);

    DrawBackground(dc);

    /* 玩家后方（更远的）障碍先画 */
    for (i = 0; i < MAX_OBS; ++i) {
        if (g_obs[i].active && g_obs[i].y + g_obs[i].h < (float)PLAYER_Y) {
            DrawObstacle(dc, &g_obs[i]);
        }
    }
    for (i = 0; i < MAX_HONEY; ++i) {
        if (g_honey[i].active && g_honey[i].y + 60.0f < (float)PLAYER_Y) {
            DrawHoney(dc, &g_honey[i]);
        }
    }

    DrawBear(dc, g_playerX, (float)PLAYER_Y, g_jumpY, g_animTime, g_state == ST_OVER);

    /* 已经越过玩家的障碍画在熊二前面（更近） */
    for (i = 0; i < MAX_OBS; ++i) {
        if (g_obs[i].active && g_obs[i].y + g_obs[i].h >= (float)PLAYER_Y) {
            DrawObstacle(dc, &g_obs[i]);
        }
    }
    for (i = 0; i < MAX_HONEY; ++i) {
        if (g_honey[i].active && g_honey[i].y + 60.0f >= (float)PLAYER_Y) {
            DrawHoney(dc, &g_honey[i]);
        }
    }

    DrawHud(dc);

    if (g_state == ST_READY)      DrawReadyScreen(dc);
    else if (g_state == ST_PAUSE) DrawPauseScreen(dc);
    else if (g_state == ST_OVER)  DrawOverScreen(dc);

    /* 撞到障碍时的红色边框闪烁 */
    if (g_hitFlash > 0.0f) {
        int k = (int)(g_hitFlash * 22.0f) + 2;
        COLORREF rc = RGB(255, 70, 60);
        FillRectC(dc, 0, 0, WINDOW_W, k, rc);
        FillRectC(dc, 0, WINDOW_H - k, WINDOW_W, k, rc);
        FillRectC(dc, 0, 0, k, WINDOW_H, rc);
        FillRectC(dc, WINDOW_W - k, 0, k, WINDOW_H, rc);
    }

    /* 复位变换，缩小贴回窗口 */
    id.eM11 = 1.0f; id.eM12 = 0.0f;
    id.eM21 = 0.0f; id.eM22 = 1.0f;
    id.eDx = 0.0f;  id.eDy = 0.0f;
    SetWorldTransform(dc, &id);

    if (g_shake > 0.5f) {
        sx = (rand() % 7) - 3;
        sy = (rand() % 7) - 3;
    }

    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, NULL);
    StretchBlt(hdc, sx, sy, g_clientW, g_clientH,
               dc, 0, 0, WINDOW_W * RENDER_SCALE, WINDOW_H * RENDER_SCALE, SRCCOPY);
    if (sx || sy) {
        /* 抖动时补一下边缘，别露出底色 */
        StretchBlt(hdc, 0, g_clientH - 10, g_clientW, 10, dc, 0, 0, 4, 4, BLACKNESS);
        StretchBlt(hdc, g_clientW - 10, 0, 10, g_clientH, dc, 0, 0, 4, 4, BLACKNESS);
    }

    ReleaseDC(g_hwnd, hdc);
}

/* ============================== 窗口与主循环 ============================== */

static void InitFonts(void)
{
    const wchar_t *face = L"\u5FAE\u8F6F\u96C5\u9ED1";   /* 微软雅黑 */
    g_fontTitle = CreateFontW(-72, 0, 0, 0, FW_HEAVY, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, face);
    g_fontBig   = CreateFontW(-36, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, face);
    g_fontMid   = CreateFontW(-26, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, face);
    g_fontSmall = CreateFontW(-22, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, face);
}

static void InitBackBuffer(HWND hwnd)
{
    HDC hdc = GetDC(hwnd);
    if (g_memDC) {
        DeleteObject(g_memBmp);
        DeleteDC(g_memDC);
    }
    g_memDC = CreateCompatibleDC(hdc);
    g_memBmp = CreateCompatibleBitmap(hdc, WINDOW_W * RENDER_SCALE, WINDOW_H * RENDER_SCALE);
    SelectObject(g_memDC, g_memBmp);
    ReleaseDC(hwnd, hdc);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_KEYDOWN:
        switch (wp) {
        case VK_LEFT:
        case 'A':
            if (g_state == ST_RUN || g_state == ST_READY) g_lane = Clampi(g_lane - 1, 0, LANE_COUNT - 1);
            break;
        case VK_RIGHT:
        case 'D':
            if (g_state == ST_RUN || g_state == ST_READY) g_lane = Clampi(g_lane + 1, 0, LANE_COUNT - 1);
            break;
        case VK_SPACE:
        case VK_UP:
        case 'W':
            if (g_state == ST_READY || g_state == ST_OVER) {
                ResetGame();
                g_state = ST_RUN;
            } else if (g_state == ST_PAUSE) {
                g_state = ST_RUN;
            } else if (!g_airborne) {
                g_airborne = 1;
                g_jumpV = JUMP_V;
            }
            break;
        case 'P':
            if (g_state == ST_RUN)        g_state = ST_PAUSE;
            else if (g_state == ST_PAUSE) g_state = ST_RUN;
            break;
        case 'R':
            ResetGame();
            g_state = ST_RUN;
            break;
        case VK_ESCAPE:
            g_running = 0;
            break;
        default:
            break;
        }
        return 0;

    case WM_PAINT:
        Render();
        ValidateRect(hwnd, NULL);
        return 0;

    case WM_SIZE:
        g_clientW = LOWORD(lp);
        g_clientH = HIWORD(lp);
        if (g_clientW < 1) g_clientW = 1;
        if (g_clientH < 1) g_clientH = 1;
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_DESTROY:
        g_running = 0;
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HWND CreateGameWindow(HINSTANCE hInst)
{
    WNDCLASSW wc;
    RECT      rc, wa;
    DWORD     style = WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX;
    int       winW, winH, posX = 0, posY = 0;
    int       availW = WINDOW_W, availH = WINDOW_H;
    float     s = 1.0f;

    ZeroMemory(&wc, sizeof(wc));
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"XiongErRunWnd";
    RegisterClassW(&wc);

    /* 按屏幕工作区等比缩放，保证窗在任何分辨率 / 缩放比例下都能完整显示 */
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        availW = (wa.right - wa.left) - 60;
        availH = (wa.bottom - wa.top) - 90;
        if (availW < 480) availW = 480;
        if (availH < 400) availH = 400;
        s = (float)availW / (float)WINDOW_W;
        if ((float)availH / (float)WINDOW_H < s) s = (float)availH / (float)WINDOW_H;
        if (s > 1.0f) s = 1.0f;
    }
    g_clientW = (int)(WINDOW_W * s);
    g_clientH = g_clientW * WINDOW_H / WINDOW_W;

    rc.left = 0; rc.top = 0; rc.right = g_clientW; rc.bottom = g_clientH;
    AdjustWindowRect(&rc, style, FALSE);
    winW = rc.right - rc.left;
    winH = rc.bottom - rc.top;

    /* 居中 */
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        posX = wa.left + ((wa.right - wa.left) - winW) / 2;
        posY = wa.top + ((wa.bottom - wa.top) - winH) / 2;
        if (posX < wa.left) posX = wa.left;
        if (posY < wa.top)  posY = wa.top;
    }

    return CreateWindowExW(0, L"XiongErRunWnd", L"\u718A\u4E8C\u5FEB\u8DD1  \u00B7  C \u8BED\u8A00 Demo",
                           style, posX, posY, winW, winH,
                           NULL, NULL, hInst, NULL);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmd, int show)
{
    MSG           msg;
    LARGE_INTEGER freq, prev, now;
    double        dt;

    (void)hPrev; (void)cmd;

    srand((unsigned)time(NULL));
    SetProcessDPIAware();

    g_hwnd = CreateGameWindow(hInst);
    if (!g_hwnd) return 0;

    InitFonts();
    InitBackBuffer(g_hwnd);
    ResetGame();
    g_lane = 1;
    g_playerX = (float)LaneCenter(1);

    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);

    while (g_running) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { g_running = 0; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g_running) break;

        QueryPerformanceCounter(&now);
        dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        prev = now;
        if (dt > 0.05) dt = 0.05;          /* 卡顿时不要一步跳太远 */
        if (dt < 0.0)  dt = 0.0;

        UpdateGame((float)dt);
        Render();

        Sleep(6);
    }

    if (g_memDC) { DeleteObject(g_memBmp); DeleteDC(g_memDC); }
    return 0;
}
