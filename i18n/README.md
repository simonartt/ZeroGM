# ZeroGM 汉化说明 / Chinese localisation

> **构建状态**：GitHub Actions 已跑通——`Build`（桌面编译 + 全部单元测试，含 338 个内容文件的校验）
> 与 `Device package`（aarch64 交叉编译 + `ZeroGM_1.0.0_rev1_arm64.deb`）均通过，产物在 Action 的
> `zerogm-deb` artifact 里。

这个仓库是 [ZeroGM](https://github.com/Dagamant/ZeroGM) 的简体中文分支。原版是给 Cardputer Zero
掌机做的桌游主持人（GM）工具集：掷骰、计时器、掷骰表、战役笔记、NPC 生成器、地下城生成器。

汉化分三层，互不影响：

| 层 | 位置 | 内容 |
| --- | --- | --- |
| 界面文字 | `src/**` 里的 `i18n::tr("...")` + `i18n/zh.json` | 所有屏幕标题、列表行、帮助页、提示、按键说明 |
| 内容数据 | `assets/data/**/*.json` | 750 条掷骰表条目、1100 条 NPC 素材、1000 条地下城素材、选项与名字风格 |
| 字体 | `src/app/asset_manager.cpp` | 设备用系统 Noto Sans CJK；桌面模拟器自动挑系统中文字体 |

## 界面文字怎么工作

代码里所有给玩家看的字面量都包了一层 `i18n::tr()`：

```cpp
item.title = i18n::tr("Roll tables");
```

`tr()` 在编译进程序的词表（`src/model/i18n_zh.inc`）里查中文；查不到就原样返回英文。
所以漏翻不会崩、不会显示空行，也允许一条一条补。

- 语言存在 `settings.json` 的 `language` 字段（`"zh"` / `"en"`），默认 `zh`。
- 运行时可在「设置 → 语言」切换；切换后个别在启动时构造好的静态标签要重开 ZeroGM 才更新。
- 读的是词表快照，不读磁盘，设备上没有额外 IO 开销。
- `tests/i18n_test.cpp` 覆盖了词表命中、未知串透传、英文模式、语言 id 往返和 `settings.json` 持久化。

## 目录

```text
i18n/
├── zh.json              合并后的词表（源文件，排序，UTF-8）
├── manual.json          手写覆盖：改译文、补漏、统一术语都改这里
├── parts/               分批翻译稿（按源文件分组），合并时排在 manual.json 之前
├── BRIEF_ui.md          界面翻译规范（术语表、版式限制、占位符规则）
├── BRIEF_data.md        内容数据翻译规范（只翻哪些字段、内联标记规则）
└── tools/
    ├── extract.py       从源码抽取候选 UI 字符串（调研用）
    ├── build_table.py   parts/*.json + manual.json → zh.json + src/model/i18n_zh.inc
    ├── apply.py         给源码字面量套 i18n::tr()，并把 fmt 串改成 fmt::runtime()
    ├── coverage.py      报表：还有哪些 UI 字面量没翻译
    └── verify_content.py 对比 git HEAD，检查内容 JSON 的结构与内联标记有没有被改坏
```

## 改译文 / 加新串

1. 想改已有译法：在 `i18n/manual.json` 里加 `"英文原文": "新的中文"`，它优先级最高。
2. 想翻新加的字面量：先在代码里写 `i18n::tr("English text")`，再在 `manual.json` 里补一条。
3. 重新生成词表（这一步会重写 `zh.json` 和 `src/model/i18n_zh.inc`）：

   ```powershell
   python i18n/tools/build_table.py
   ```

   脚本会检查占位符一致性（`{}` `{1d6}` `{@table.id}` `%d` `\n`）、首尾空格是否丢失、有没有漏翻，
   有问题的条目会打印警告但不阻断。
4. 构建（Linux / 设备）：

   ```sh
   cmake --preset linux-x86-64 && cmake --build --preset linux-x86-64-dbg
   ctest --test-dir build/linux-x86-64 -C Debug --output-on-failure
   ```

   Windows 桌面模拟器见上游 README 的 `win32-msvc` / `win32-mingw64` 预设。

## 想切回英文

设置 → 语言 → English；或者把 `settings.json` 里的 `language` 改成 `"en"` 再启动。
内容数据（掷骰表等）是就地汉化的，切回英文只影响界面文字。

## 字体

- 设备：`/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc`（Medium）与
  `NotoSansCJK-Regular.ttc`，系统没有就退回 LVGL 内置 Montserrat（中文会变成空白方块）。
- 桌面模拟器：按顺序找 `NotoSansCJK*`、`PingFang.ttc`、`msyh.ttc`、`simhei.ttf`、`simsun.ttc` 等，
  找到就用。想指定字体：

  ```sh
  ZEROGM_FONT=/path/to/NotoSansSC-Regular.otf ./build/linux-x86-64/Debug/zerogm
  ```

  屏幕只有 320x170，中文字宽、行高比英文大，个别长句会被 `LV_LABEL_LONG_DOT` 截成省略号。
  译文规范里要求标题 ≤8 字、副标题 ≤16 字，就是为了这个；真机上看到截断就缩短该条译文。

## 内容数据

`assets/data/**` 下的 JSON 直接就地汉化，只改这些字段：`name`、`category`、`description`、
`label`、`title`、`detail`、`entries[].text` 以及 `entries` 里的纯字符串条目。

不动的部分：`id`、`type`、`version`、`weight`、`range`、`roll_again`、`dice`、`sets`、`shape`，
以及正文里的内联标记 `{1d6}`、`{a|b|c}`、`{@tables.helper.mood}`、`{$people}`。

`assets/data/names/**` 里的人名清单保留拉丁字母（奇幻人名音译反而更难读），只翻了风格名与说明。

改完内容后可以用脚本自查，它拿 `git HEAD` 的原始版本逐节点对比，只允许文本变化：

```powershell
python i18n/tools/verify_content.py
```

运行时按 **U** 可以在不重启的情况重载内容文件（掷骰表、地下城、NPC 生成器都支持）。

## 已知限制

0. **版式是按字体行高算的**：中文（Noto Sans CJK）的行框约为 1.45 em，比原版 Montserrat 的 1.2 高不少，
   所以列表行高、副标题位置、帮助弹层行高都改成 `lv_font_get_line_height()` 推导，不再用固定像素。
   改译文时仍要记住屏幕只有 320×170：标题 ≤8 字、副标题 ≤16 字，超了会被 `LV_LABEL_LONG_DOT` 截断。

1. **内容文件校验提示仍是英文**：用户自己写的 JSON 出错时，`roll tables` / `dungeon generator`
   的帮助页会列出问题（`services/content.cpp` 里的 `must be a string` 之类）。
   那层库在 `i18n` 之下，改它要动依赖方向，本次没做。
2. **Markdown 导出**：战役导出的段名（`## NPCs`）、字段行（`- Label: value`）会跟着界面语言变中文，
   中文模式导出的 `.md` 只能用中文模式再导入；JSON 备份不受影响。
3. **切换语言后**，启动时就构造好的少量静态标签（工具目录、计时器模板名、重置项说明）要重开程序才更新。
4. **骰子记号说明**里的例子（`4d6kh3` 等）保持英文，这是规则记法，不该翻。
5. 本机没有 C++ 工具链，**这一版没有在真机或模拟器上编译验证过**：改动是按上游构建图逐个文件核对的
   （字面量包裹、`tr()` 返回 `const char*`、头文件包含、词表生成）。第一次构建时如果报错，大概率是
   `i18n::tr(` 包到了不该包的位置，把那一处还原成纯字面量即可。
   `i18n/tools/apply.py` 可重复运行：已包裹的不再包，`r["visited"]`、`value("goal")`、`add("goal", ...)`
   这类**兼作查找 key 的位置**会自动跳过。

## 还原成原版

```sh
git checkout -- src assets tests CMakeLists.txt
rm -rf i18n src/model/i18n.h src/model/i18n.cpp src/model/i18n_zh.inc
```

或者直接 `git revert` 对应提交。
