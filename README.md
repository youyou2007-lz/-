# 骰命轮盘 · C 语言版

由浏览器 3D 游戏 `dice-roulette-v13.html` 移植而来，规则完全一致。提供两个版本：

## 规则（两版相同）

- 四人围桌：你 + 酒保 / 老千 / 赌徒（后三者为 AI），每人 3 血
- 左轮弹仓 6 发：3 实弹 + 3 空弹，顺序未知（界面只显示数量）
- 每轮四人各掷一枚骰子，点数最小者必须拿起枪**对自己开枪**；平局并列者重掷
- 实弹扣 1 血；空弹无事，被枪者原地跳舞 2 秒庆祝；弹仓打空自动重装
- 最后存活者获胜；你出局后进入观战直到分出胜负

---

## 版本一：控制台版（纯标准库，零依赖）

文件：`console/dice-roulette.c`

```bash
# Windows (MinGW)
gcc dice-roulette.c -o dice-roulette.exe

# Linux / macOS
gcc dice-roulette.c -o dice-roulette -lm
```

运行后按屏幕提示操作：摇骰子、扣动扳机按回车；结束后输入 `r` 重新开始。
特点：字符画围桌 + 中文输出 + 心形血条 + 空弹跳舞字符动画，跨平台，不需要任何第三方库。

---

## 版本二：raylib 3D 图形版

文件：`raylib/dice-roulette-raylib.c`

依赖 raylib 4.x / 5.x（https://www.raylib.com）。

```bash
# Windows / MinGW
gcc dice-roulette-raylib.c -o game.exe -lraylib -lopengl32 -lgdi32 -lwinmm

# Linux
gcc dice-roulette-raylib.c -o game -lraylib -lGL -lm -lpthread -ldl -lrt -lX11

# macOS
gcc dice-roulette-raylib.c -o game -lraylib -framework OpenGL -lm
```

操作：鼠标点击右下角 [摇骰子] / [扣动扳机] 按钮，空格键也能摇骰；结束后点击屏幕重开。

画面内容：
- 俯视 3D 圆桌，四名角色坐在椅子上，桌面中央一把左轮 + 绿色判定光圈
- 四颗骰子摇动时升到各自主人头顶，停下后停留在头顶显示点数
- 完整开枪动画：伸手拿枪 → 举到太阳穴 → 开火闪光 → 放回桌面
- 空弹时输家原地跳舞 2 秒（蹦跳 + 扭腰 + 转身）
- 血量 UI、行动日志、规则面板（布局参照网页版）

**中文字体**：程序启动会依次尝试 `chinese.ttf`（程序同目录）、Windows 微软雅黑/黑体、macOS PingFang、Linux 文泉驿/Noto CJK。若都没有，自动切换为英文标签，游戏照常运行。想确保中文显示，把任意 `.ttf` 字体复制到 exe 同目录并命名为 `chinese.ttf` 即可。

---

## 说明

- 本机（编写时）未安装 C 编译器与 raylib，因此未做实际编译；两版均通过括号平衡、函数定义、头文件完整性等静态检查。
- 若编译报错，把错误信息发回即可修正。
- AI 没有做复杂策略（原网页版本身也是随机掷骰决定输家，AI 只体现在自动扣扳机），规则与网页版保持一致。
