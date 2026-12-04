# ZeroGM 汉化翻译规范（UI 字符串）

你是 ZeroGM 的汉化翻译员。ZeroGM 是跑在 Cardputer Zero 掌机（320x170 屏，LVGL 9，C++）上的
桌游主持人（GM）工具集。仓库根目录：`D:\design\ZeroGM`。

本批任务：**只产出「英文原文 → 简体中文译文」对照 JSON**。
**绝对不要修改 `src/` 下任何文件**，也不要动 `assets/` 下的素材文件。你只写一个 JSON 文件。

## 做法

1. 读任务指定的源码文件，找出所有**会显示给玩家**的字符串字面量：屏幕标题、列表行标题/副标题/徽标、
   详情页标签、帮助与按键提示、Toast 提示、输入框占位、选项名称、单位说明等。
2. 忽略这些（不是 UI 文本）：`#include` 行、`LOG_*` 日志、文件名/路径（含 `/` 或 `\` 或 `.json` 等扩展名）、
   纯小写 id（如 `"dice"`、`"settings"`）、全大写常量、JSON key、图标码点（`"\uE1EE"`）、
   纯数字、纯格式串（`"%02d"`、`"%H:%M"`）、单元测试样例。
3. 输出**扁平 JSON 对象**：原文为 key，译文为 value。
   ```json
   { "Roll tables": "掷骰表", "Move": "移动" }
   ```
4. 写入 `D:\design\ZeroGM\i18n\parts\<批名>.json`（UTF-8 无 BOM，2 空格缩进，key 按源码出现顺序）。

## 硬性要求

- key 必须与源码字面量**完全一致**：首尾空格（如 `"Erase "` 尾部空格必须保留）、大小写、标点、转义。
  JSON 里原文中的双引号写成 `\"`。
- 占位符原样保留，数量与顺序不能变：`{}` `{0}` `{name}` `{1d6}` `{a|b|c}` `{@tables.x}` `{2d6+1}`、
  `%d` `%s` `%02d`、`\n`。
- 按键名保持英文原样：`F/X` `Z/C` `ESC` `ENT` `ENTER` `SPACE` `TAB` `Fn+H` `PRTSC` `BKSP`
  `HOLD ESC` `1-8` `1-7` `x2`。骰子记号保持原样：`d4` `d6` `d20` `d100` `dF` `d%` `4d6kh3` `6d10>=8`。
- **版面很短**：标题尽量 ≤8 个汉字，副标题 ≤16 个汉字，帮助条目一行放得下。宁可砍字，不要破坏版式。
- 中文用全角标点；数字与中文之间不加空格；原文没有句末句号就不要加。
- 语气：掌机上的工具界面，简洁、命令式（"移动"、"新建"、"继续掷骰"），不要书面腔。

## 术语表（全项目统一，必须遵守）

| 英文 | 中文 |
| --- | --- |
| GM / DM | 主持人 |
| dice / die | 骰子 |
| roll | 掷骰 |
| roll table / table | 掷骰表 / 表格 |
| category | 分类 |
| encounter | 遭遇 |
| event | 事件 |
| travel | 旅行 |
| town / tavern | 城镇 / 酒馆 |
| rumour | 传闻 |
| loot / treasure / trinket | 战利品 / 财宝 / 小物件 |
| campaign | 战役 |
| session / session log | 场次 / 日志 |
| NPC | NPC |
| character | 角色 |
| faction | 势力 |
| location | 地点 |
| dungeon / room / theme | 地下城 / 房间 / 主题 |
| difficulty / layout / seed | 难度 / 布局 / 种子 |
| hazard / trap / clue | 危险 / 陷阱 / 线索 |
| hoard / guardian | 宝藏 / 守卫 |
| initiative / hit points | 先攻 / 生命值 |
| counter / timer / countdown / stopwatch | 计数器 / 计时器 / 倒计时 / 秒表 |
| alarm | 闹钟 |
| preset / history | 预设 / 历史 |
| notes / tag / link / field | 笔记 / 标签 / 链接 / 字段 |
| export / import / search / settings / help | 导出 / 导入 / 搜索 / 设置 / 帮助 |
| advantage / disadvantage | 优势 / 劣势 |
| people / role / attitude / looks | 种族 / 身份 / 态度 / 外貌 |
| voice / wants / secret / hook | 声音 / 想要 / 秘密 / 钩子 |
| tone / disposition / naming style | 语气 / 心性 / 命名风格 |
| generator / name generator | 生成器 / 名字生成器 |
| wandering | 漫游 |

## 校验

写完用 python 自检（必须通过）：

```powershell
& "C:\Users\Administrator\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe" -c "import json,sys;d=json.load(open(r'D:\design\ZeroGM\i18n\parts\BATCH.json',encoding='utf-8'));print(len(d))"
```

## 完成回复

一行：写入路径、条目数；再列出你觉得译文需要人工复核的地方（不超过 5 条）。
