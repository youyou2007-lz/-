/*
 * ============================================================================
 *  骰命轮盘 · 四人围桌  ——  raylib 3D 图形版
 * ----------------------------------------------------------------------------
 *  与浏览器版 dice-roulette 规则一致：
 *    - 你 + 酒保/老千/赌徒（3 名 AI）围桌而坐，桌上放一把左轮
 *    - 每人 3 血；弹仓 6 发（3 实 3 空，顺序未知）
 *    - 每轮四人掷骰，点数最小者对自己开枪；平局并列者重掷
 *    - 实弹扣 1 血；空弹无事并跳舞 2 秒；最后存活者获胜
 *
 *  依赖：raylib 4.x / 5.x
 *  编译（把 raylib 头文件和库放到可访问位置）：
 *    Windows/MinGW: gcc dice-roulette-raylib.c -o game.exe -lraylib -lopengl32 -lgdi32 -lwinmm
 *    Linux:         gcc dice-roulette-raylib.c -o game -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
 *  操作：鼠标点击 [摇骰子] / [扣动扳机] / [重新开始] 按钮；键盘空格也可摇骰。
 *
 *  中文字体：程序启动时会依次尝试加载常见系统中文字体；加载失败则自动使用
 *  英文标签（raylib 内置字体不含汉字）。可把任意 .ttf/.otf 字体放到程序
 *  同目录并命名为 chinese.ttf 来指定。
 * ============================================================================
 */

#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include <math.h>

/* ---------- 配置 ---------- */
#define MAX_HP       3
#define CHAMBER_SIZE 6
#define LIVE_ROUNDS  3
#define PLAYER_COUNT 4
#define MAX_LOG      7

/* ---------- 状态 ---------- */
typedef enum {
    ST_READY = 0,    /* 等待摇骰 */
    ST_ROLLING,      /* 骰子滚动 */
    ST_RESULT,       /* 已判输家 */
    ST_SHOOTING,     /* 开枪动画 */
    ST_DANCING,      /* 空弹跳舞 2 秒 */
    ST_OVER          /* 结束 */
} GameState;

typedef struct {
    const char *zh;  /* 中文名 */
    const char *en;  /* 英文名（字体缺失时用） */
    int hp;
    int dice;
    int is_ai;
    Color color;     /* 角色衣服颜色 */
    Vector3 seat;    /* 座位世界坐标 */
    float facing;    /* 朝向桌心的角度 */
    /* 动画用 */
    float bob;       /* 跳舞上下偏移 */
    float sway;      /* 跳舞摇摆角 */
    float turn;      /* 跳舞转身角 */
} Player;

typedef struct {
    Vector3 from, to;        /* 枪的起点与终点（太阳穴） */
    Vector3 curPos;          /* 当前位置 */
    float fromRot, toRot, curRot;
    int loser;               /* 输家索引 */
    int is_live;
    double start;            /* 动画起始时间 */
    int fired;               /* 是否已开火 */
} GunAnim;

/* ---------- 全局 ---------- */
static Player players[PLAYER_COUNT];
static int    chamber[CHAMBER_SIZE];
static int    chamber_count;
static int    round_no;
static GameState state;
static int    loser_id;
static int    game_over;
static char   logs[MAX_LOG][160];
static int    log_count;
static GunAnim gun;
static double state_time;      /* 当前状态起始时间 */
static double dance_time;      /* 跳舞起始时间 */
static int    dice_rolling;     /* 骰子是否在转 */
static int    shot_done;        /* 一次射击流程是否已结算完毕（防止重复推进轮次） */

static Camera3D camera;
static Font    font;
static int     font_ok = 0;    /* 是否成功加载中文字体 */

/* ---------- 工具 ---------- */
static int rand_int(int n) { return rand() % n; }
static double now_s(void) { return GetTime(); }

static void log_msg(const char *fmt, ...)
{
    va_list ap;
    char buf[160];
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (log_count < MAX_LOG) {
        snprintf(logs[log_count], sizeof(logs[log_count]), "%s", buf);
        log_count++;
    } else {
        int i;
        for (i = 0; i < MAX_LOG - 1; i++)
            snprintf(logs[i], sizeof(logs[i]), "%s", logs[i + 1]);
        snprintf(logs[MAX_LOG - 1], sizeof(logs[MAX_LOG - 1]), "%s", buf);
    }
}

/* 文本绘制：有中文字体用 DrawTextEx，否则退回内置字体（英文） */
static void draw_text(const char *zh, const char *en, int x, int y, int size, Color c)
{
    if (font_ok) DrawTextEx(font, zh, (Vector2){ (float)x, (float)y }, (float)size, 1.0f, c);
    else         DrawText(en, x, y, size, c);
}

/* ---------- 字体加载 ---------- */
static void load_font(void)
{
    const char *candidates[] = {
        "chinese.ttf",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "/System/Library/Fonts/PingFang.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
    };
    int i;
    for (i = 0; i < (int)(sizeof(candidates) / sizeof(candidates[0])); i++) {
        font = LoadFontEx(candidates[i], 32, 0, 0);
        if (font.texture.id != 0) { font_ok = 1; break; }
    }
}

/* ---------- 初始化 ---------- */
static void init_players(void)
{
    /* 座位：你=近端(0,3.2)，酒保=左，老千=对面，赌徒=右 */
    static const char *zh[PLAYER_COUNT] = { "你", "酒保", "老千", "赌徒" };
    static const char *en[PLAYER_COUNT] = { "You", "Bartender", "Scammer", "Gambler" };
    static Color colors[PLAYER_COUNT] = {
        (Color){ 70,130,180,255 },   /* 你：钢蓝 */
        (Color){ 46,139,110,255 },   /* 酒保：墨绿 */
        (Color){ 139,71,110,255 },   /* 老千：紫红 */
        (Color){ 150,110,50,255 }    /* 赌徒：棕黄 */
    };
    static Vector3 seats[PLAYER_COUNT] = {
        {  0.0f, 0.0f,  3.4f },
        { -3.4f, 0.0f,  0.0f },
        {  0.0f, 0.0f, -3.4f },
        {  3.4f, 0.0f,  0.0f }
    };
    static float facing[PLAYER_COUNT] = { 0.0f, 1.5708f, 3.1416f, -1.5708f };
    int i;
    for (i = 0; i < PLAYER_COUNT; i++) {
        players[i].zh = zh[i];
        players[i].en = en[i];
        players[i].hp = MAX_HP;
        players[i].dice = 0;
        players[i].is_ai = (i == 0) ? 0 : 1;
        players[i].color = colors[i];
        players[i].seat = seats[i];
        players[i].facing = facing[i];
        players[i].bob = players[i].sway = players[i].turn = 0.0f;
    }
}

static void reload_chamber(void)
{
    int i;
    for (i = 0; i < CHAMBER_SIZE; i++)
        chamber[i] = (i < LIVE_ROUNDS) ? 1 : 0;
    for (i = CHAMBER_SIZE - 1; i > 0; i--) {
        int j = rand_int(i + 1);
        int t = chamber[i]; chamber[i] = chamber[j]; chamber[j] = t;
    }
    chamber_count = CHAMBER_SIZE;
}

static void start_game(void)
{
    init_players();
    reload_chamber();
    round_no = 1;
    state = ST_READY;
    loser_id = -1;
    game_over = 0;
    log_count = 0;
    dice_rolling = 0;
    shot_done = 0;
    state_time = now_s();
    log_msg("新的一局：四人围桌，弹仓 3 实弹 + 3 空弹。");
}

/* ---------- 3D 场景绘制 ---------- */
static void draw_character(Player *p)
{
    Vector3 base = p->seat;
    /* 椅子 */
    DrawCube((Vector3){ base.x, 0.28f, base.z }, 0.9f, 0.5f, 0.9f,
             (Color){ 90, 60, 35, 255 });
    DrawCube((Vector3){ base.x, 0.62f, base.z - 0.42f }, 0.9f, 1.0f, 0.12f,
             (Color){ 70, 45, 25, 255 });
    /* 身体（坐姿），叠加跳舞的上下蹦跳 / 左右摇摆 / 转身 */
    rlPushMatrix();
    {
        Vector3 body = { base.x, 1.05f + p->bob, base.z };
        /* 以角色自身为轴心旋转：sway=绕Z摇摆，turn=绕Y转身 */
        rlTranslatef(body.x, body.y, body.z);
        rlRotatef(p->turn * 57.3f, 0, 1, 0);       /* 弧度转角度 */
        rlRotatef(p->sway * 57.3f, 0, 0, 1);
        rlTranslatef(-body.x, -body.y, -body.z);

        DrawCylinder(body, 0.30f, 0.40f, 0.75f, 12, p->color);
        /* 头 */
        DrawSphere((Vector3){ body.x, body.y + 0.62f, body.z }, 0.26f,
                   (Color){ 216, 170, 128, 255 });
    }
    rlPopMatrix();
    /* 输家红环 */
    if (state == ST_RESULT && loser_id >= 0 && &players[loser_id] == p)
        DrawTorus((Vector3){ base.x, 1.95f + p->bob, base.z }, 0.34f, 0.03f, 6, 24,
                  (Color){ 255, 60, 45, 255 });
}

static void draw_scene(void)
{
    int i;

    BeginMode3D(camera);

    /* 地面与圆桌 */
    DrawPlane((Vector3){ 0, -0.05f, 0 }, (Vector2){ 30, 30 }, (Color){ 30, 22, 16, 255 });
    DrawCylinder((Vector3){ 0, 0.35f, 0 }, 2.6f, 2.6f, 0.25f, 32, (Color){ 92, 58, 32, 255 });
    DrawCylinder((Vector3){ 0, 0.49f, 0 }, 2.5f, 2.5f, 0.04f, 32, (Color){ 120, 78, 42, 255 });
    /* 中央绿色判定光圈 */
    DrawRing((Vector3){ 0, 0.53f, 0 }, 0.55f, 0.62f, 0, 360, 48, (Color){ 40, 200, 120, 160 });

    /* 四人 */
    for (i = 0; i < PLAYER_COUNT; i++)
        if (players[i].hp > 0) draw_character(&players[i]);

    /* 桌上左轮（开枪动画中会移动） */
    {
        Vector3 g = gun.curPos;
        DrawCube(g, 0.55f, 0.14f, 0.18f, (Color){ 140, 140, 150, 255 }); /* 枪身 */
        DrawCylinder((Vector3){ g.x + 0.28f, g.y, g.z }, 0.13f, 0.13f, 0.22f, 10,
                     (Color){ 110, 110, 120, 255 });                       /* 转轮 */
        DrawCube((Vector3){ g.x - 0.34f, g.y - 0.12f, g.z }, 0.18f, 0.34f, 0.16f,
                 (Color){ 100, 60, 30, 255 });                              /* 木质握把 */
        /* 枪口闪光：开火后 0.2 秒窗口内（空弹已切到跳舞状态，故不依赖 state） */
        if (gun.fired && now_s() - gun.start > 1.30 &&
            now_s() - gun.start < 1.52) {
            DrawSphere((Vector3){ g.x + 0.5f, g.y, g.z }, 0.22f, (Color){ 255, 230, 120, 220 });
        }
    }

    /* 四颗骰子：摇动时升到对应人物头顶，停下后停留在头顶显示点数 */
    for (i = 0; i < PLAYER_COUNT; i++) {
        if (players[i].hp <= 0 || players[i].dice == 0) continue;
        {
            Vector3 dpos = { players[i].seat.x,
                             dice_rolling ? 2.45f : 2.25f,
                             players[i].seat.z };
            DrawCube(dpos, 0.34f, 0.34f, 0.34f, (Color){ 235, 228, 210, 255 });
            DrawCubeWires(dpos, 0.34f, 0.34f, 0.34f, (Color){ 60, 45, 30, 255 });
        }
    }

    EndMode3D();
}

/* 把世界坐标投影到屏幕，画角色名字/血量/骰子点数 */
static void draw_labels(void)
{
    int i;
    char hpstr[32], dicebuf[8];
    for (i = 0; i < PLAYER_COUNT; i++) {
        Vector3 world;
        Vector2 scr;
        int px, py;
        if (players[i].hp <= 0) continue;

        world = (Vector3){ players[i].seat.x, 1.05f + players[i].bob, players[i].seat.z };
        scr = GetWorldToScreen(world, camera);
        px = (int)scr.x;
        py = (int)scr.y;

        /* 老千在对面：血量放头顶上方；其余放人物下方 */
        {
            int is_laoqian = (i == 2);
            int ly = is_laoqian ? py - 96 : py + 56;
            hpstr[0] = '\0';
            {
                int k;
                for (k = 0; k < MAX_HP; k++)
                    strcat(hpstr, (k < players[i].hp) ? "♥" : "♡");
            }
            draw_text(players[i].zh, players[i].en, px - 46, ly, 16,
                      (Color){ 240, 220, 180, 255 });
            if (font_ok) {
                DrawTextEx(font, hpstr, (Vector2){ (float)(px - 40), (float)(ly + 20) },
                           18, 1, (Color){ 230, 90, 82, 255 });
            } else {
                /* 英文模式用血条代替心形 */
                DrawRectangle(px - 40, ly + 22, 80, 8, (Color){ 60, 30, 30, 255 });
                DrawRectangle(px - 40, ly + 22, 80 * players[i].hp / MAX_HP, 8,
                              (Color){ 230, 90, 82, 255 });
            }
            /* 骰子点数：显示在头顶骰子旁 */
            if (players[i].dice) {
                snprintf(dicebuf, sizeof(dicebuf), "%d", players[i].dice);
                DrawText(dicebuf, px - 4, py - 74, 20, (Color){ 255, 240, 200, 255 });
            }
        }
    }
}

/* ---------- 2D UI ---------- */
static Rectangle btn_roll, btn_trigger, btn_restart;
static int point_in_rect(Vector2 p, Rectangle r)
{
    return p.x >= r.x && p.x <= r.x + r.width && p.y >= r.y && p.y <= r.y + r.height;
}

static void draw_button(Rectangle r, const char *zh, const char *en, Color c)
{
    Vector2 m = GetMousePosition();
    Color fill = point_in_rect(m, r) ? (Color){ c.r + 30, c.g + 30, c.b + 30, 255 } : c;
    DrawRectangleRounded(r, 0.2f, 6, fill);
    DrawRectangleRoundedLines(r, 0.2f, 6, (Color){ 230, 190, 120, 200 });
    draw_text(zh, en, (int)(r.x + 14), (int)(r.y + 8), 18, WHITE);
}

static void draw_ui(void)
{
    int i, live = 0;
    char buf[128];
    int hpw, h;

    for (i = 0; i < chamber_count; i++) if (chamber[i]) live++;

    /* 顶部标题 */
    draw_text("骰命轮盘 · 四人围桌", "DICE ROULETTE - 4 PLAYERS",
              20, 14, 24, (Color){ 235, 200, 140, 255 });
    snprintf(buf, sizeof(buf), "第 %d 轮", round_no);
    DrawText(TextFormat("Round %d", round_no), 24, 48, 16, (Color){ 190, 170, 140, 255 });
    (void)buf;

    /* 左上：你的生命 + 弹仓 */
    DrawRectangleRounded((Rectangle){ 20, 78, 210, 92 }, 0.15f, 6, (Color){ 18, 13, 9, 210 });
    draw_text("你的生命", "Your HP", 32, 86, 15, (Color){ 200, 180, 150, 255 });
    DrawRectangle(32, 110, 180, 14, (Color){ 60, 30, 30, 255 });
    DrawRectangle(32, 110, 180 * players[0].hp / MAX_HP, 14, (Color){ 230, 90, 82, 255 });
    snprintf(buf, sizeof(buf), "弹仓 %d/6  实弹%d 空弹%d", chamber_count, live, chamber_count - live);
    if (font_ok) DrawTextEx(font, buf, (Vector2){ 32, 132 }, 15, 1, (Color){ 210, 195, 165, 255 });
    else DrawText(TextFormat("Chamber %d/6  Live %d  Blank %d", chamber_count, live, chamber_count - live),
                  32, 132, 14, (Color){ 210, 195, 165, 255 });

    /* 右上：规则（小字号靠边） */
    DrawRectangleRounded((Rectangle){ GetScreenWidth() - 200, 78, 186, 96 }, 0.15f, 6,
                         (Color){ 18, 13, 9, 200 });
    draw_text("规则", "Rules", GetScreenWidth() - 188, 84, 14, (Color){ 230, 190, 120, 255 });
    if (font_ok) {
        DrawTextEx(font, "四人掷骰，点数最小者", (Vector2){ GetScreenWidth()-188, 106 }, 12, 1, (Color){185,170,145,255});
        DrawTextEx(font, "用左轮对自己开枪。", (Vector2){ GetScreenWidth()-188, 124 }, 12, 1, (Color){185,170,145,255});
        DrawTextEx(font, "实弹扣血，空弹跳舞。", (Vector2){ GetScreenWidth()-188, 142 }, 12, 1, (Color){185,170,145,255});
    } else {
        DrawText("Lowest die shoots self.", GetScreenWidth()-188, 106, 12, (Color){185,170,145,255});
        DrawText("Live=-1HP  Blank=dance", GetScreenWidth()-188, 124, 12, (Color){185,170,145,255});
    }

    /* 中央横幅 */
    if (state == ST_RESULT && loser_id >= 0) {
        const char *nm = font_ok ? players[loser_id].zh : players[loser_id].en;
        DrawRectangleRounded((Rectangle){ GetScreenWidth()/2 - 230, 182, 460, 44 }, 0.15f, 6,
                             (Color){ 70, 20, 16, 220 });
        DrawText(TextFormat("%s  %d  ->  SHOOT", nm, players[loser_id].dice),
                 GetScreenWidth()/2 - 210, 194, 18, (Color){ 255, 200, 170, 255 });
    } else if (state == ST_ROLLING) {
        DrawText("Rolling dice...", GetScreenWidth()/2 - 70, 194, 18, (Color){ 240, 220, 180, 255 });
    }

    /* 左下：日志（缩小） */
    DrawRectangleRounded((Rectangle){ 20, GetScreenHeight() - 150, 230, 132 }, 0.1f, 6,
                         (Color){ 18, 13, 9, 200 });
    h = 12;
    for (i = 0; i < log_count; i++) {
        if (font_ok)
            DrawTextEx(font, logs[i], (Vector2){ 30, (float)(GetScreenHeight()-144+i*16) }, 12, 1,
                       (Color){ 190, 175, 150, 255 });
        else
            DrawText(logs[i], 30, GetScreenHeight()-144+i*16, 12, (Color){ 190, 175, 150, 255 });
    }
    (void)h;

    /* 右下：按钮 */
    btn_roll = (Rectangle){ GetScreenWidth() - 300, GetScreenHeight() - 56, 130, 40 };
    btn_trigger = (Rectangle){ GetScreenWidth() - 160, GetScreenHeight() - 56, 140, 40 };
    btn_restart = (Rectangle){ GetScreenWidth() - 120, 56, 100, 34 };

    if (state == ST_READY && !game_over && players[0].hp > 0)
        draw_button(btn_roll, "摇骰子", "ROLL", (Color){ 45, 105, 80, 255 });
    if (state == ST_RESULT && loser_id == 0 && !game_over)
        draw_button(btn_trigger, "扣动扳机", "FIRE", (Color){ 150, 45, 35, 255 });
    if (game_over)
        draw_button((Rectangle){ GetScreenWidth()/2 - 80, GetScreenHeight()/2 + 60, 160, 44 },
                    "重新开始", "RESTART", (Color){ 45, 85, 130, 255 });

    /* 观战提示 */
    if (players[0].hp <= 0 && !game_over)
        DrawText("You are out - spectating...", 20, 130, 14, (Color){ 200, 140, 120, 255 });

    /* 结束画面 */
    if (game_over) {
        int winner = -1, alive = 0;
        for (i = 0; i < PLAYER_COUNT; i++) if (players[i].hp > 0) { winner = i; alive++; }
        DrawText("GAME OVER", GetScreenWidth()/2 - 90, GetScreenHeight()/2 - 80, 36,
                 (Color){ 235, 190, 130, 255 });
        if (alive == 0) DrawText("Nobody survived.", GetScreenWidth()/2 - 90, GetScreenHeight()/2 - 30, 20, WHITE);
        else if (winner == 0) DrawText("You survived!", GetScreenWidth()/2 - 70, GetScreenHeight()/2 - 30, 20, WHITE);
        else DrawText(TextFormat("%s wins.", players[winner].en), GetScreenWidth()/2 - 90,
                      GetScreenHeight()/2 - 30, 20, WHITE);
    }
}

/* ---------- 动画更新 ---------- */
/*
 * 枪的动画完全按「开火后经过的时间」推进，与 state 无关：
 *   伸手(0~0.6s) -> 举枪瞄准(0.6~1.3s) -> 开火结算(1.3s) -> 放回(1.4~2.2s)
 * 这样空弹进入跳舞状态后，枪仍会继续放回桌面。
 * 此函数在 ST_SHOOTING 与 ST_DANCING 下每帧调用。
 */
static void update_gun_anim(void)
{
    double t = now_s() - gun.start;
    float k;

    if (t < 0.0) return;

    if (t < 0.6) {
        k = (float)(t / 0.6);
        gun.curPos = (Vector3){ gun.from.x + (gun.to.x-gun.from.x)*k,
                                gun.from.y + (gun.to.y-gun.from.y)*k,
                                gun.from.z + (gun.to.z-gun.from.z)*k };
        gun.curRot = gun.fromRot + (gun.toRot - gun.fromRot) * k;
    } else if (t < 1.3) {
        gun.curPos = gun.to;
        gun.curRot = gun.toRot;
    } else {
        /* 开火瞬间：只结算一次 */
        if (!gun.fired) {
            gun.fired = 1;
            if (gun.is_live) {
                players[gun.loser].hp--;
                if (players[gun.loser].hp < 0) players[gun.loser].hp = 0;
                log_msg("实弹！%s 受到 1 点伤害。",
                        font_ok ? players[gun.loser].zh : players[gun.loser].en);
            } else {
                log_msg("空弹！%s 侥幸无事，跳起庆祝舞。",
                        font_ok ? players[gun.loser].zh : players[gun.loser].en);
                /* 空弹：切到跳舞状态 2 秒（枪回位 continues via update_gun_anim） */
                state = ST_DANCING;
                dance_time = now_s();
            }
        }
        /* 枪口停留 -> 放回桌面 */
        if (t < 1.4) {
            gun.curPos = gun.to;
        } else if (t < 2.2) {
            k = (float)((t - 1.4) / 0.8);
            gun.curPos = (Vector3){ gun.to.x + (gun.from.x-gun.to.x)*k,
                                    gun.to.y + (gun.from.y-gun.to.y)*k,
                                    gun.to.z + (gun.from.z-gun.to.z)*k };
            gun.curRot = gun.toRot + (gun.fromRot - gun.toRot) * k;
        } else {
            gun.curPos = gun.from;
            gun.curRot = gun.fromRot;
            /* 实弹分支：枪放回桌面即完成本次射击 */
            if (state == ST_SHOOTING) shot_done = 1;
        }
    }
}

static void update_dance(void)
{
    double t = now_s() - dance_time;
    int i;
    if (t > 2.0) {
        /* 跳舞结束，复位姿态 */
        for (i = 0; i < PLAYER_COUNT; i++) {
            players[i].bob = players[i].sway = players[i].turn = 0.0f;
        }
        /* 弹仓打空则重装 */
        if (chamber_count == 0) {
            reload_chamber();
            log_msg("弹仓打空，重新装填：3 实弹 + 3 空弹。");
        }
        if (!game_over) shot_done = 1;   /* 跳舞结束，本次射击流程结束 */
        state = ST_READY;
        return;
    }
    /* 只有输家跳舞：上下蹦 + 左右扭 + 转身 */
    for (i = 0; i < PLAYER_COUNT; i++) {
        if (i == loser_id && players[i].hp > 0) {
            players[i].bob = (float)(fabs(sin(t * 11)) * 0.18);
            players[i].sway = (float)(sin(t * 8) * 0.16);
            players[i].turn = (float)(sin(t * 5) * 0.5);
        } else {
            players[i].bob = players[i].sway = players[i].turn = 0.0f;
        }
    }
}

/* ---------- 游戏流程 ---------- */
static void roll_dice(void)
{
    int i;
    if (state != ST_READY || game_over) return;
    state = ST_ROLLING;
    dice_rolling = 1;
    state_time = now_s();

    /* 存活者掷骰 */
    for (i = 0; i < PLAYER_COUNT; i++) {
        if (players[i].hp > 0) players[i].dice = rand_int(6) + 1;
        else players[i].dice = 0;
    }
    log_msg("第 %d 轮 —— 骰子落桌。", round_no);
}

static void finish_rolling(void)
{
    int i, guard = 0;
    dice_rolling = 0;

    /* 平局重掷（简化：并列最小者重掷最多 5 次） */
    while (guard++ < 5) {
        int min_d = 7, tied[PLAYER_COUNT], tc = 0;
        for (i = 0; i < PLAYER_COUNT; i++)
            if (players[i].hp > 0 && players[i].dice < min_d) min_d = players[i].dice;
        for (i = 0; i < PLAYER_COUNT; i++)
            if (players[i].hp > 0 && players[i].dice == min_d) tied[tc++] = i;
        if (tc == 1) { loser_id = tied[0]; break; }
        if (tc == 0) { loser_id = -1; break; }
        log_msg("平局，并列者重掷。");
        for (i = 0; i < tc; i++) players[tied[i]].dice = rand_int(6) + 1;
    }
    if (loser_id < 0) { state = ST_READY; return; }

    state = ST_RESULT;
    state_time = now_s();
    log_msg("%s 掷出 %d 点，点数最小，必须对自己开枪！",
            font_ok ? players[loser_id].zh : players[loser_id].en,
            players[loser_id].dice);
}

static void do_shoot(void)
{
    int is_live;
    int loser = loser_id;
    if (loser < 0 || game_over) return;

    if (chamber_count == 0) {
        reload_chamber();
        log_msg("弹仓打空，重新装填：3 实弹 + 3 空弹。");
    }

    is_live = chamber[0];
    { int i; for (i = 0; i < chamber_count - 1; i++) chamber[i] = chamber[i+1]; }
    chamber_count--;

    /* 设置枪的动画：从桌心 -> 输家太阳穴 */
    {
        Player *p = &players[loser];
        gun.from = (Vector3){ 0.0f, 0.62f, 0.0f };
        gun.to = (Vector3){ p->seat.x, 1.55f, p->seat.z };
        gun.curPos = gun.from;
        gun.fromRot = 0.0f;
        gun.toRot = p->facing;
        gun.curRot = gun.fromRot;
        gun.loser = loser;
        gun.is_live = is_live;
        gun.start = now_s();
        gun.fired = 0;
    }
    state = ST_SHOOTING;
    log_msg("%s 拿起桌上的左轮，缓缓指向自己……",
            font_ok ? players[loser].zh : players[loser].en);
}

static void check_game_over(void)
{
    int i, alive = 0, winner = -1;
    for (i = 0; i < PLAYER_COUNT; i++)
        if (players[i].hp > 0) { alive++; winner = i; }
    if (alive > 1) return;
    game_over = 1;
    state = ST_OVER;
    if (alive == 0) log_msg("对局结束：全员出局。");
    else log_msg("对局结束：%s 是唯一的幸存者。",
                 font_ok ? players[winner].zh : players[winner].en);
}

/* ---------- 主程序 ---------- */
int main(void)
{
    Vector2 mouse;
    int i;

    InitWindow(1100, 720, "骰命轮盘 - 四人围桌 (Dice Roulette)");
    SetTargetFPS(60);
    load_font();

    /* 相机：侧后方俯视，四人围桌全可见 */
    camera.position = (Vector3){ 0.0f, 7.5f, 9.0f };
    camera.target = (Vector3){ 0.0f, 0.9f, 0.0f };
    camera.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    camera.fov = 50.0f;
    camera.type = CAMERA_PERSPECTIVE;

    srand((unsigned int)time(NULL));
    gun.curPos = (Vector3){ 0, 0.62f, 0 };
    gun.curRot = 0.0f;
    start_game();

    while (!WindowShouldClose()) {
        double t = now_s();
        mouse = GetMousePosition();

        /* ---- 输入 ---- */
        if (IsKeyPressed(KEY_SPACE) && state == ST_READY && !game_over && players[0].hp > 0)
            roll_dice();

        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            if (state == ST_READY && !game_over && players[0].hp > 0 && point_in_rect(mouse, btn_roll))
                roll_dice();
            else if (state == ST_RESULT && loser_id == 0 && !game_over && point_in_rect(mouse, btn_trigger))
                do_shoot();
            else if (game_over)
                start_game();   /* 结束画面点击任意处重开 */
        }

        /* ---- 状态推进 ---- */
        if (state == ST_ROLLING && t - state_time > 1.1) {
            finish_rolling();
        } else if (state == ST_RESULT && loser_id != 0 && t - state_time > 1.4) {
            do_shoot();                       /* AI 输家自动开枪 */
        }

        /* 开枪 / 跳舞期间都推进枪的动画，保证空弹时枪也能放回桌面 */
        if (state == ST_SHOOTING || state == ST_DANCING) update_gun_anim();
        if (state == ST_DANCING) update_dance();

        /* 一次射击（含可能的跳舞）结算完毕：判定胜负、进入下一轮 */
        if (shot_done) {
            shot_done = 0;
            check_game_over();
            if (!game_over) {
                round_no++;
                loser_id = -1;
                for (i = 0; i < PLAYER_COUNT; i++) players[i].dice = 0;
                state = ST_READY;
                state_time = now_s();
            }
        }

        /* 玩家已出局：观战模式下到 ready 后自动摇骰 */
        if (!game_over && state == ST_READY && players[0].hp <= 0 &&
            t - state_time > 1.3) {
            roll_dice();
        }

        /* ---- 渲染 ---- */
        BeginDrawing();
            ClearBackground((Color){ 12, 9, 7, 255 });
            draw_scene();
            draw_labels();
            draw_ui();
        EndDrawing();
    }

    if (font_ok) UnloadFont(font);
    CloseWindow();
    return 0;
}
