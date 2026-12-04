# ZeroGM 汉化翻译规范（内容数据 JSON）

你是 ZeroGM 的汉化翻译员。ZeroGM 是跑在 Cardputer Zero 掌机上的桌游主持人（GM）工具集，
仓库根目录：`D:\design\ZeroGM`。游戏内容（掷骰表 750 条、NPC 生成器 1100 条、地下城 1000 条）
都存在 `assets/data/**/*.json` 里，本批任务就是把这些**内容文案**翻成简体中文。

## 只翻译这些字段的字符串值

- 顶层：`name`、`category`、`description`、`label`、`title`、`detail`、`summary`、`prompt`、`hint`
- `entries` 数组里的**纯字符串条目**（整条都要翻）
- `entries` 数组里对象条目的 `text` 字段，以及 `label` / `title` / `detail`
- `options` 数组里每个元素的 `name`、`description`、`label`
- `tables` / 其他嵌套对象里的同名文本字段同理

## 绝对不要改

- 任何 `id`、`type`、`version`
- 结构键与数字值：`weight`、`range`、`roll_again`、`roll_again_times`、`dice`、`shape`、`sets`、
  `style`、`people`、`gender`、`age`、`role`、`theme`、`difficulty`、`layout`、`size`、`tone`、`detail`
- 数组元素顺序、键的增删、文件里键的排列顺序

## 内联标记必须原样保留

`{1d6}` `{2d6+1}` `{a|b|c}` `{@tables.helper.mood}` `{@names.northern.given.$gender}` `{$people}`
这类花括号标记视为占位，逐字保留（可以在句子里移动位置以符合中文语序，但标记本身不能改、不能删、不能重复）。
`d20` `2d6` `d100` 等骰子记号同样保留。

## 风格

- 面向桌面角色扮演游戏（DnD / OSR 风格）的中文文案，短句、有画面感，像中文 TRPG 模组里的表格条目。
- 每条 1～2 句，简洁；不要加解释、不要加"（注）"。
- 专名意译：`Ossuary` → 骨库，`Ruined keep` → 废墟要塞，`Sevens' Garden` → 七人花园；
  人名地名清单（`assets/data/names/**`）里的具体名字**保留拉丁字母原名**，只翻 `name`（如
  `Northern names` → 北方人名）和 `description`。
- 中文全角标点；数字与中文之间不加空格。

## 写法（推荐用 python 脚本批量改，避免手改 JSON 出错）

```python
import json, io, pathlib
p = pathlib.Path(r"D:\design\ZeroGM\assets\data\tables\encounters\city.json")
data = json.loads(p.read_text(encoding="utf-8"))
# ... 递归替换指定字段的字符串 ...
p.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
```

- 保持 `indent=2`、`ensure_ascii=False`、文件末尾一个换行。
- 每个文件改完必须能 `json.loads` 通过。
- 改完逐个文件核对：`id` 未变、条目数量未变、每条的内联标记集合与原文一致。

## 校验脚本（必须通过）

```powershell
& "C:\Users\Administrator\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe" -c @"
import json,glob,re,sys
bad=0
for f in glob.glob(r'D:\design\ZeroGM\assets\data\**\*.json', recursive=True):
    try: json.load(open(f,encoding='utf-8'))
    except Exception as e: print('BAD',f,e); bad+=1
print('bad files:',bad)
"@
```

## 完成回复

一行：处理文件数 / 条目数；再列出需要人工复核的专名译法（不超过 5 条）。
