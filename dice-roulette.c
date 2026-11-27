/*
 * ============================================================================
 *  骰命轮盘 · 四人围桌  ——  控制台版 (纯 C 标准库)
 * ----------------------------------------------------------------------------
 *  规则（与浏览器版 dice-roulette 一致）：
 *    - 四人围桌：你 + 酒保 / 老千 / 赌徒（后三者为电脑 AI）
 *    - 每人 3 点血；左轮弹仓 6 发：3 实弹 + 3 空弹，顺序未知只显示数量
 *    - 每轮四人各掷一枚骰子，点数最小者输，必须拿起枪对自己开枪
 *    - 平局（并列最小）则并列者重掷
 *    - 实弹：输家扣 1 血；空弹：无事，输家原地跳舞 2 秒庆祝
 *    - 弹仓打空则重新装填；最后存活者获胜
 *    - 你出局后进入观战，直到分出胜负
 *
 *  编译运行：
 *    Windows (MinGW/MSVC):  gcc dice-roulette.c -o dice-roulette.exe
 *    Linux / macOS:         gcc dice-roulette.c -o dice-roulette -lm
 *  运行后按屏幕提示输入即可（摇骰子 / 扣动扳机 按回车，重开输入 r）。
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>

/* ---------- 跨平台：清屏、sleep、键盘输入 ---------- */
#if defined(_WIN32)
  #include <windows.h>
  #include <conio.h>
  static void clear_screen(void) { system("cls"); }
  static void sleep_ms(long ms) { Sleep(ms); }
  /* Windows 控制台切到 UTF-8，保证中文显示正常 */
  static void setup_console(void) { SetConsoleOutputCP(65001); SetConsoleCP(65001); }
#else
  #include <unistd.h>
  static void clear_screen(void) { system("clear"); }
  static void sleep_ms(long ms) { usleep((useconds_t)ms * 1000); }
  static void setup_console(void) { }
#endif

/* 等待用户按回车（跨平台） */
static void wait_enter(void)
{
    int c;
    while ((c = getchar()) != '\n' && c != EOF) { }
}

/* ---------- 配置常量 ---------- */
#define MAX_HP        3     /* 每人初始血量 */
#define CHAMBER_SIZE  6     /* 弹仓容量 */
#define LIVE_ROUNDS   3     /* 实弹数量（其余为空弹） */
#define PLAYER_COUNT  4     /* 人数 */
#define MAX_LOG       7     /* 日志最多显示行数 */

/* ---------- 数据结构 ---------- */
typedef struct {
    const char *name;   /* 名字 */
    int hp;             /* 血量 */
    int dice;           /* 本轮点数，0 表示还没掷 */
    int is_ai;          /* 是否电脑 */
} Player;

typedef enum {
    PHASE_READY = 0,    /* 等待摇骰 */
    PHASE_ROLLING,      /* 骰子滚动中 */
    PHASE_RESULT,       /* 已判出输家 */
    PHASE_SHOOTING,     /* 开火进行中 */
    PHASE_OVER          /* 对局结束 */
} Phase;

/* ---------- 全局状态 ---------- */
static Player players[PLAYER_COUNT];
static int    chamber[CHAMBER_SIZE];  /* 1=实弹 0=空弹；chamber[0] 为下一发 */
static int    chamber_count;          /* 弹仓剩余发数 */
static int    round_no;
static Phase  phase;
static int    loser_id;               /* 输家索引，-1 表示无 */
static int    game_over;
static char   logs[MAX_LOG][128];     /* 环形日志缓冲 */
static int    log_count;

/* ---------- 工具函数 ---------- */
static void log_msg(const char *fmt, ...)
{
    va_list ap;
    char buf[128];
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    /* 环形缓冲：写满后整体左移，保持最新 MAX_LOG 条 */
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

/* 生成 [0, n) 随机整数 */
static int rand_int(int n) { return rand() % n; }

/* 血量字符串：♥ 表示当前血，♡ 表示已失去 */
static void hp_string(int hp, char *out, size_t size)
{
    int i, pos = 0;
    for (i = 0; i < MAX_HP; i++) {
        const char *s = (i < hp) ? "\xE2\x99\xA5" : "\xE2\x99\xA1"; /* ♥ / ♡ */
        pos += snprintf(out + pos, size - (size_t)pos, "%s", s);
    }
}

/* ---------- 初始化 ---------- */
static void init_players(void)
{
    static const char *names[PLAYER_COUNT] = { "你(近端)", "酒保(左)", "老千(对面)", "赌徒(右)" };
    int i;
    for (i = 0; i < PLAYER_COUNT; i++) {
        players[i].name = names[i];
        players[i].hp = MAX_HP;
        players[i].dice = 0;
        players[i].is_ai = (i == 0) ? 0 : 1;  /* 0 号是玩家 */
    }
}

/* 装填弹仓：3 实 3 空并洗牌，只保留数量信息展示 */
static void reload_chamber(void)
{
    int i;
    for (i = 0; i < CHAMBER_SIZE; i++)
        chamber[i] = (i < LIVE_ROUNDS) ? 1 : 0;   /* 前 3 实，后 3 空 */
    /* Fisher-Yates 洗牌 */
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
    phase = PHASE_READY;
    loser_id = -1;
    game_over = 0;
    log_count = 0;
    log_msg("新的一局：四人围桌，弹仓已装填 3 实弹 + 3 空弹。");
}

/* ---------- 绘制 ---------- */
/* 画围桌示意（字符画），并标出各人的血量与点数 */
static void draw_table(void)
{
    char hpbuf[32];
    int i;

    printf("\n");
    printf("                       [ 老千 ]\n");
    printf("                          O\n");
    printf("                          |\n");
    printf("         [ 酒保 ]  O -----+----- O  [ 赌徒 ]\n");
    printf("                          |\n");
    printf("                       ╭─────╮\n");
    printf("                       │  ●  │  <- 桌上左轮\n");
    printf("                       ╰─────╯\n");
    printf("                          O\n");
    printf("                       [ 你 ]\n");
    printf("\n");

    printf("  %-14s %-14s %-10s %s\n", "座位", "血量", "本轮点数", "状态");
    printf("  --------------------------------------------------------\n");
    for (i = 0; i < PLAYER_COUNT; i++) {
        char pipsym[8];
        const char *status;
        hp_string(players[i].hp, hpbuf, sizeof(hpbuf));
        if (players[i].dice) snprintf(pipsym, sizeof(pipsym), "%d 点", players[i].dice);
        else snprintf(pipsym, sizeof(pipsym), "-");

        if (players[i].hp <= 0) status = "已出局";
        else if (phase == PHASE_RESULT && loser_id == i) status = "点数最小！必须开枪";
        else status = players[i].is_ai ? "等待中" : "你的回合";

        printf("  %-14s %-14s %-10s %s\n",
               players[i].name, hpbuf, pipsym, status);
    }
    printf("  --------------------------------------------------------\n\n");
}

static void draw_hud(void)
{
    int i, live = 0;
    for (i = 0; i < chamber_count; i++) if (chamber[i]) live++;

    printf("  ==================== 骰命轮盘 · 四人围桌 ====================\n");
    printf("  第 %d 轮    |    左轮弹仓 %d/6 发    |    实弹 %d · 空弹 %d（顺序未知）\n",
           round_no, chamber_count, live, chamber_count - live);
    printf("  ==============================================================\n");
    draw_table();

    /* 中央横幅 */
    if (phase == PHASE_RESULT && loser_id >= 0) {
        printf("  >>> %s 掷出 %d 点，点数最小 —— 必须对自己开枪！ <<<\n\n",
               players[loser_id].name, players[loser_id].dice);
    } else if (phase == PHASE_ROLLING) {
        printf("  >>> 骰子滚动中…… <<<\n\n");
    } else if (phase == PHASE_SHOOTING) {
        printf("  >>> 枪声响起…… <<<\n\n");
    }

    /* 日志 */
    printf("  ---- 行动日志 ----\n");
    for (i = 0; i < log_count; i++) printf("  > %s\n", logs[i]);
    printf("\n");

    /* 提示 */
    if (game_over) {
        /* 结算由调用方打印 */
    } else if (players[0].hp <= 0) {
        printf("  [ 你已出局 · 观战中 ]\n");
    } else if (phase == PHASE_READY) {
        printf("  按 [回车] 摇骰子开始本轮\n");
    } else if (phase == PHASE_RESULT && loser_id == 0) {
        printf("  轮到你了 —— 按 [回车] 扣动扳机，听天由命\n");
    }
}

/* ---------- 空弹跳舞：2 秒字符动画 ---------- */
static void play_dance(int loser)
{
    /* 4 帧跳舞姿势，循环 8 次 ≈ 2 秒 */
    static const char *frames[4] = {
        "   \\O/    ",
        "(   >   <   )",
        "   /O\\    ",
        "(  <   >  )"
    };
    int i;
    log_msg("空弹！%s 侥幸无事，跳起庆祝舞……", players[loser].name);
    for (i = 0; i < 8; i++) {
        printf("\r  %s  %s   ", players[loser].name, frames[i % 4]);
        fflush(stdout);
        sleep_ms(250);   /* 8 × 250ms = 2000ms = 2 秒 */
    }
    printf("\r                                          \r");
}

/* ---------- 核心流程 ---------- */
/* 所有人掷骰；返回本轮输家索引 */
static int roll_and_pick_loser(void)
{
    int i, guard = 0;
    int alive[PLAYER_COUNT], alive_count = 0;

    /* 只有存活者参与掷骰 */
    for (i = 0; i < PLAYER_COUNT; i++) {
        if (players[i].hp > 0) {
            players[i].dice = rand_int(6) + 1;   /* 1~6 */
            alive[alive_count++] = i;
        } else {
            players[i].dice = 0;
        }
    }
    log_msg("第 %d 轮 —— 骰子落桌。", round_no);

    /* 平局重掷：并列最小者重掷，最多 5 次防死循环 */
    while (alive_count > 1 && guard < 5) {
        int min_dice = 7, tied[PLAYER_COUNT], tied_count = 0;
        for (i = 0; i < alive_count; i++)
            if (players[alive[i]].dice < min_dice) min_dice = players[alive[i]].dice;
        for (i = 0; i < alive_count; i++)
            if (players[alive[i]].dice == min_dice) tied[tied_count++] = alive[i];

        if (tied_count == 1) return tied[0];   /* 分出胜负 */

        /* 打印平局信息 */
        {
            char s[128] = "平局：";
            for (i = 0; i < tied_count; i++) {
                char part[48];
                snprintf(part, sizeof(part), "%s %d点%s",
                         players[tied[i]].name, players[tied[i]].dice,
                         (i < tied_count - 1) ? "、" : "");
                strncat(s, part, sizeof(s) - strlen(s) - 1);
            }
            strncat(s, "，并列者重掷。", sizeof(s) - strlen(s) - 1);
            log_msg("%s", s);
        }
        /* 并列者重掷 */
        for (i = 0; i < tied_count; i++)
            players[tied[i]].dice = rand_int(6) + 1;
        guard++;
        sleep_ms(600);
    }

    /* guard 用尽仍平局：取存活者中第一个（极端情况兜底） */
    {
        int idx = -1, min_dice = 7;
        for (i = 0; i < PLAYER_COUNT; i++)
            if (players[i].hp > 0 && players[i].dice < min_dice) {
                min_dice = players[i].dice; idx = i;
            }
        return idx;
    }
}

/* 开枪：输家对自己；实弹扣血，空弹跳舞 2 秒 */
static void do_shoot(int loser)
{
    int is_live;

    if (chamber_count == 0) {
        reload_chamber();
        log_msg("弹仓打空，重新装填：3 实弹 + 3 空弹。");
    }

    /* 只取下一发，不展示顺序 */
    is_live = chamber[0];
    {
        int i;
        for (i = 0; i < chamber_count - 1; i++) chamber[i] = chamber[i + 1];
    }
    chamber_count--;

    phase = PHASE_SHOOTING;

    /* 举枪的慢动作提示 */
    log_msg("%s 拿起桌上的左轮，缓缓指向自己……", players[loser].name);
    clear_screen(); draw_hud();
    sleep_ms(900);

    if (is_live) {
        players[loser].hp--;
        if (players[loser].hp < 0) players[loser].hp = 0;
        log_msg("实弹！%s 受到 1 点伤害，剩余 %d 血。",
                players[loser].name, players[loser].hp);
        clear_screen(); draw_hud();
        sleep_ms(900);
    } else {
        clear_screen(); draw_hud();
        play_dance(loser);       /* 空弹：跳舞 2 秒 */
        sleep_ms(400);
    }
}

/* 胜负判定：存活 <= 1 则结束；返回结果文本索引 */
static int check_game_over(void)
{
    int i, alive_count = 0, winner = -1;
    for (i = 0; i < PLAYER_COUNT; i++) {
        if (players[i].hp > 0) { alive_count++; winner = i; }
    }
    if (alive_count > 1) return 0;

    phase = PHASE_OVER;
    game_over = 1;
    if (alive_count == 0)
        log_msg("对局结束：全员出局，无人生还。");
    else
        log_msg("对局结束：%s 是唯一的幸存者。", players[winner].name);
    return 1;
}

/* ---------- 主程序 ---------- */
int main(void)
{
    char input[16];

    setup_console();
    srand((unsigned int)time(NULL));
    start_game();

    while (1) {
        /* ---- 等待摇骰 ---- */
        clear_screen();
        draw_hud();
        if (players[0].hp <= 0) {
            /* 玩家出局：自动推进，观战 */
            printf("  [ 观战中，自动进行下一轮…… ]\n");
            sleep_ms(1000);
        } else {
            printf("  按 [回车] 摇骰子开始本轮：");
            fflush(stdout);
            wait_enter();
        }

        /* ---- 摇骰（滚动动画） ---- */
        phase = PHASE_ROLLING;
        clear_screen(); draw_hud();
        {
            int k;
            for (k = 0; k < 6; k++) {
                printf("\r  骰子滚动中 %s", (k % 2) ? "…  " : "….");
                fflush(stdout);
                sleep_ms(150);
            }
            printf("\r                    \r");
        }

        loser_id = roll_and_pick_loser();
        log_msg("%s 掷出 %d 点，点数最小，必须对自己开枪！",
                players[loser_id].name, players[loser_id].dice);
        phase = PHASE_RESULT;

        clear_screen(); draw_hud();

        /* ---- 输家扣扳机 ---- */
        if (!players[loser_id].is_ai) {
            /* 玩家是输家：等待玩家自己按回车 */
            printf("  轮到你了 —— 按 [回车] 扣动扳机：");
            fflush(stdout);
            wait_enter();
        } else {
            /* AI 输家：停顿一下自动开枪 */
            sleep_ms(1000);
        }
        do_shoot(loser_id);

        /* ---- 胜负判定 ---- */
        if (check_game_over()) {
            clear_screen(); draw_hud();
            {
                int i, winner = -1, alive = 0;
                for (i = 0; i < PLAYER_COUNT; i++)
                    if (players[i].hp > 0) { winner = i; alive++; }
                printf("\n  ============ 对局结束 ============\n");
                if (alive == 0) printf("  全员出局，无人生还。\n");
                else if (winner == 0) printf("  你活到了最后！\n");
                else printf("  %s 获胜，你已出局。\n", players[winner].name);
                printf("  ==================================\n\n");
            }
            printf("  输入 r 重新开始，其它键退出：");
            fflush(stdout);
            if (scanf("%15s", input) != 1) break;
            if (input[0] == 'r' || input[0] == 'R') {
                start_game();
                continue;
            }
            break;
        }

        /* ---- 进入下一轮 ---- */
        round_no++;
        loser_id = -1;
        phase = PHASE_READY;
    }

    printf("\n  再见！\n");
    return 0;
}
