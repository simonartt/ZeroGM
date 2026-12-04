<p align="center">
  <picture>
    <source
      media="(prefers-color-scheme: dark)"
      srcset="./screenshot/zerogm-simulator-dark.png"
    />
    <source
      media="(prefers-color-scheme: light)"
      srcset="./screenshot/zerogm-simulator-light.png"
    />
  <img
    src="./screenshot/zerogm-simulator-light.png"
    alt="ZeroGM home launcher running in the desktop simulator"
    width="315"
  />
  </picture>
</p>

<div align="center">
    <h1>ZeroGM</h1>
</div>

<div align="center">
  <p>A system-agnostic game master toolkit for tabletop RPGs, for the CardputerZero.</p>
</div>

ZeroGM puts the tools a game master reaches for at the table on a pocket device. It
works offline, uses neutral language instead of any one game's rules, and keeps its
content in plain JSON files you can extend with your own tables.

ZeroGM 1.0 is built on the [CardputerZero app template](https://github.com/CardputerZero/Template).
How it got here, milestone by milestone, is in [ROADMAP.md](ROADMAP.md).

> [!NOTE]
> 这个分支是**简体中文汉化版**：界面文字、掷骰表 / NPC / 地下城内容、字体回退都已本地化，
> 设置里可以在中文和英文界面之间切换。汉化怎么做的、怎么改译文、怎么还原成英文版，
> 见 [i18n/README.md](i18n/README.md)。

## Features

- **Dice roller**: any formula (`4d6kh3`, `3d6!`, `6d10>=8`, `4dF`...), quick keys for
  d4 to d100, advantage and disadvantage, animated dice, history, presets, shake to roll.
- **Timers and counters**: named countdowns and stopwatches with alarms that also ring
  when ZeroGM is closed, counters for hit points and torches, and an initiative tracker.
- **Roll tables**: encounters by location, strange events, camp events, weather,
  taverns, rumours, trinkets and loot, with nested and inline rolls. Add your own.
- **Campaign hub**: characters, NPCs, locations, factions, dungeons and sessions, with
  fields, tags, links, search, a timestamped session log, and Markdown / JSON export.
- **NPC generator**: name, look, voice, trait, motive, secret and hook, with options,
  locks and rerolls, twelve naming styles and a name generator.
- **Dungeon generator**: themed, seeded dungeons with a zoomable map, rooms, threats,
  traps, treasure, clues and wandering encounters.
- **Settings**: theme, roll sounds, timer alarms, how the dice roller starts, and data reset.
- **Help on every screen**: press Help (Fn+H) for every key the current screen uses.

## Install

Download the `.deb` from the [releases](https://github.com/Dagamant/ZeroGM/releases)
(or from a pull request's `zerogm-deb` build artifact), copy it to the Cardputer Zero
and install it:

```sh
sudo apt install --no-install-recommends ./ZeroGM_1.0.0_rev1_arm64.deb
```

ZeroGM then shows up in the launcher. Every pull request and every push to `main`
builds an arm64 `.deb` in GitHub Actions, and pushing a tag such as `v1.0.0` attaches
it to a GitHub release. To build one yourself see
[CardputerZero cross build](#cardputerzero-cross-build).

## Using ZeroGM

<p>
  <img src="./screenshot/zerogm-home-dark.png" alt="Home launcher in dark mode" width="320" />
  <img src="./screenshot/zerogm-help-dark.png" alt="Key help popup for the dice roller" width="320" />
</p>

Each tool has a number on the home launcher. The bottom bar always shows the main keys
for what is on screen, and **Help (Fn+H)** opens a list of every key; F / X scroll it.

| Key | Where | Action |
| --- | --- | --- |
| F / X (or Fn+F / Fn+X) | lists | Move up / down |
| Z / C (or Fn+Z / Fn+C) | settings, pages | Change an option, previous / next |
| Enter | lists | Open / activate |
| Fn + F/X/Z/C | while typing | Arrow keys (plain F/X/Z/C type letters) |
| Fn+L / Fn+M | lists, long text | Page up / page down |
| 1 to 7 | home | Open a tool, 7 is Settings |
| T | home | Switch light and dark theme |
| Esc | any tool | Back, and from a tool's main view, home |
| Hold Esc | home | Quit |
| Help (Fn+H) | anywhere | Every key for the current screen |
| PrtSc (Fn+J) | anywhere | Save a screenshot to `~/Pictures/Screenshots` |

Keys that delete or clear something ask twice: press them again within three seconds.

## Dice roller

<p>
  <img src="./screenshot/zerogm-dice-light.png" alt="Dice roller showing 4d6kh3+2" width="320" />
  <img src="./screenshot/zerogm-dice-dark.png" alt="Dice roller in dark mode" width="320" />
</p>

Type any formula, or use the quick keys. Each die is drawn as its own shape (d4
triangle, d6 square, d8 diamond, d10 and d100 kite, d12 pentagon, d20 hexagon) and
bounces around the table before lining up. Natural max results turn green, natural 1s
turn red and dropped dice are greyed out. The main screen shows only the latest roll;
press H for the history with every die, or ? for a notation guide.

| Notation | Meaning | Example |
| --- | --- | --- |
| `NdX` | N dice with X sides, plus or minus more groups and numbers | `2d6+1d4+3` |
| `d%`, `dF` | Percentile die, Fudge die (-1, 0, +1) | `d%`, `4dF` |
| `khN` `klN` | Keep the N highest / lowest | `4d6kh3`, `2d20kl1` |
| `dhN` `dlN` | Drop the N highest / lowest | `4d6dl1` |
| `!` `!>=N` | Exploding: a max (or N or more) adds another die | `3d6!`, `d10!>=9` |
| `rN` `r<N` | Reroll once when the die matches | `2d6r1`, `d20r<3` |
| `>=N` `<=N` ... | Count successes instead of adding | `6d10>=8` |

| Key | Action |
| --- | --- |
| 1 to 8 | Roll d4, d6, d8, d10, d12, d20, d100 or dF |
| Z / C or - / = | Change how many dice the quick keys roll (0 resets to 1) |
| A / D | Roll with advantage / disadvantage (2d20 keep highest / lowest, modifiers kept) |
| Enter or Space | Roll the formula again |
| E | Type a formula; Enter rolls it, Esc cancels |
| H | History: Enter rolls an entry again, Backspace twice clears it |
| P | Presets: Enter rolls, N new, E edit formula, R rename, `,` / `.` reorder, Backspace twice deletes |
| S | Save the current formula as a preset |
| ? or N | Dice notation guide (Tab while typing a formula) |
| M | Sound on / off |
| K | Shake to roll on / off |

**Shake to roll** works when the device exposes its accelerometer through Linux IIO
(`/sys/bus/iio/devices`, e.g. the BMI270). Roll sounds play through miniaudio. History,
presets and settings are saved in `dice.json` in the data folder.

## Timers and counters

<p>
  <img src="./screenshot/zerogm-timers-light.png" alt="Timers tab with a running torch" width="320" />
  <img src="./screenshot/zerogm-rounds-dark.png" alt="Rounds tab in dark mode" width="320" />
</p>

Three tabs (1, 2, 3 or Tab to switch). The list on the left is short; the selected
item is shown large on the right. H opens a full guide for the tab.

**Timers.** Several named countdowns and stopwatches at once. They run on the wall
clock, so they keep going when you leave the screen or close ZeroGM. When a countdown
reaches 0:00 an alarm plays and a message shows on any screen; the timer blinks
TIME'S UP until you press Enter. N adds one from a template (countdown, stopwatch,
torch 1 h, lantern 4 h, short rest 10 min, effect 1 min, turn limit 30 s, break 15 min).
Lengths can be typed as `10` (minutes), `90s`, `10m`, `1h30m`, `1:30` or `1:00:00`.

**Alarm sounds.** Beeps, chime, bell, gong, horn, war drums or silent. S on the
Timers tab picks the default for all timers; E, then Alarm sound, gives one timer its
own. Each sound plays as you move over it, so you can hear it before you pick it.

**In the background.** The package installs a small service, `zerogm-alarmd`, that
starts with the device. When ZeroGM is closed, or you are in another app, it plays the
timer's sound (twice) when a countdown ends. The "time's up" message shows the next
time you open ZeroGM. Limits: the service can only play sound, not draw over another
app's screen; if the other app holds the speaker exclusively, the sound may not play;
and the device has to be on (not powered off). Check it with
`systemctl status zerogm-alarmd`. The service does not run as root: it runs as a
throwaway system user in the `audio` group and never reads your home folder. ZeroGM
copies its timers to `/var/lib/zerogm/alarms/` for it (one file per data folder;
the folder comes from `/usr/lib/tmpfiles.d/zerogm.conf`).

**Counters.** Hit points, torches, ammo, rations, gold, uses per day or anything else,
each with a step, an optional lowest and highest value, and a start value to reset to.
Enter takes `7` (set), `+3` / `-5` (change) or dice: `-2d6` rolls the damage.

**Rounds.** A round counter and an initiative order, highest first. Add combatants
with a number or a dice roll for initiative (`d20+2`, empty rolls d20); Enter moves
to the next turn and starts a new round after the last one.

| Key | Timers | Counters | Rounds |
| --- | --- | --- | --- |
| F / X | Choose | Choose | Choose |
| Enter or Space | Start / pause (reset when done) | Type a value | Next turn |
| Z / C or - / = | One minute less / more | Down / up by the step | Back / next turn |
| N | New timer | New counter | Add a combatant |
| E | Rename, length | Name, value, start, step, limits | Name, initiative |
| R | Reset | Reset to start | Twice: back to round 1 |
| D | Duplicate | Duplicate | Duplicate (Goblin 2...) |
| Backspace twice | Delete | Delete | Remove |
| Other | S default sound, M sound on / off | | I initiative, B back, W twice clears |

Everything is saved in `timers.json` in the data folder.

## Roll tables

<p>
  <img src="./screenshot/zerogm-tables-dark.png" alt="Roll table categories" width="320" />
  <img src="./screenshot/zerogm-tables-result-dark.png" alt="A roll on the omens table" width="320" />
</p>

26 system-agnostic tables with about 750 original entries, in six categories:

- **Encounters**: non-combat encounters for the city, a town, a village, on the road,
  wilderness, forest, mountains, swamp, coast and sea, and underground.
- **Events**: strange events, omens and portents (2d6), camp and long rest events (d20),
  dreams in the night.
- **Travel**: weather (2d6), harsh weather, sights on the way, travel complications.
- **Towns**: tavern happenings, tavern names, market stalls.
- **Rumours**: rumours, and "Is it true?" (d6) to decide how much of one is true.
- **Loot**: trinkets, pocket contents, minor treasure (d20).

Pick a category, then a table; Enter rolls and opens the result on its own screen.
Enter (or R) rolls again on the same table, Z / C step to older / newer results, and
L opens the log of earlier results (saved in `roll_history.json`; Backspace twice
clears it). S saves the result to the session log of your campaign. Dice tables show the roll, such as `d20: 14`, at the top right. Many
entries roll inline dice (`{2d6} coins`), pick from choices or roll on other tables
for details, and some roll twice and list both results. H opens the full guide, M
turns the roll sound on or off.

**Your own tables.** Put `roll_table` files in `<data dir>/content/` (see below) and
press U on the tables screen to load them without restarting. A file with the id of
a built-in table replaces it. Problems in your files are listed at the end of the H
guide. The format is described in [`assets/data/README.md`](assets/data/README.md).

## Campaign hub

<p>
  <img src="./screenshot/zerogm-campaign-hub-light.png" alt="Campaign hub with six entry types" width="320" />
  <img src="./screenshot/zerogm-campaign-entry-dark.png" alt="An NPC entry in dark mode" width="320" />
</p>
<p>
  <img src="./screenshot/zerogm-campaign-notes-light.png" alt="Writing notes in the full-screen editor" width="320" />
  <img src="./screenshot/zerogm-campaign-log-dark.png" alt="Session log with timestamped notes" width="320" />
</p>

Notes for your campaign in six types: **characters, NPCs, locations, factions,
dungeons and sessions**. The hub shows them as tiles with counts (1 to 6 or the
arrows, then Enter). Each type opens a list, and each entry a clean read view:
its fields, tags and notes. Details live on their own screens: E edits, N writes
notes, L shows links. ESC always goes back one step, and every change is saved
straight away.

**Fields.** Each type has its own: an NPC has role, location, faction, attitude,
looks, voice, wants, secret and status; a faction has goal, leader, base, resources
and attitude; a session has number, date, game date and location. Fields like
Faction or Location link to another entry: Enter on one opens a list you narrow by
typing, and if nothing fits, the last row makes the new entry on the spot.

**Writing notes.** N opens a full-screen editor that uses the whole display. Enter
starts a new line, Fn+F/X/Z/C move the cursor, Fn+K / Fn+N jump to the start / end
of the line (press again for the whole note), Fn+L pages up. TAB saves. ESC closes,
and if you changed something it asks for a second ESC before throwing the changes
away. Type `[[` to link another entry: pick it and its name goes in as `[[Name]]`.

**Links** work both ways: L on an entry lists the entries it links to (fields,
Related links added with A, `[[mentions]]`) and the ones that link to it.

**Search** (S or `/`) looks through names, fields, tags, notes and session logs as
you type. All words must match; `#word` finds tags. With nothing typed it shows the
entries you changed last.

**Session log.** L on the hub: type a note and press Enter, it is stamped with the
time. The first note starts the next session (Session 1, 2, ...). TAB moves to the
lines to edit or delete them; D twice ends the session. In the roll tables, S saves
a result to the log.

**Campaigns, export and import.** P lists your campaigns: Enter opens, N new, R
rename, Backspace twice deletes (the file is moved to `campaigns/deleted/`). E
exports the chosen campaign as Markdown and JSON into `<data dir>/export/`. The
Markdown is meant to be read and edited on a computer: entries are `### Name`
under `## NPCs` and so on, fields are `- Label: value` lines, links are `[[Name]]`.
Put a `.md` or `.json` file in `<data dir>/import/` and press I to import it; a
file with the id of an existing campaign replaces it after a second Enter.

| Key | Hub | List | Entry |
| --- | --- | --- | --- |
| Enter | Open the type | Open the entry | Edit |
| N | New entry | New entry | Write notes |
| S or / | Search | Search | Search |
| Other | L session log, P campaigns | Backspace twice deletes | L links, T tags, R rename, Z / C previous / next, Backspace twice deletes |

Campaigns are saved in `campaigns/<id>.json` in the data folder. Other tools can add
to them: the roll tables save results to the session log, and the NPC and dungeon
generator saves NPCs as entries, and the dungeon generator saves dungeons.

## NPC generator

<p>
  <img src="./screenshot/zerogm-npc-sheet-dark.png" alt="A generated NPC with locked fields" width="320" />
  <img src="./screenshot/zerogm-npc-field-light.png" alt="One field of an NPC in full" width="320" />
</p>
<p>
  <img src="./screenshot/zerogm-npc-options-dark.png" alt="NPC generator options" width="320" />
  <img src="./screenshot/zerogm-npc-names-light.png" alt="The name generator" width="320" />
</p>

System-agnostic NPCs in one key press. Each NPC gets a **name, role, attitude,
looks, personality, wants, voice, secret**, and with Full detail a **hook** for the
party, **what they carry** and their **ties** to others, plus the people, gender
and age that were picked. All original content: 145 tables with about 1,100 entries,
12 naming styles, 10 peoples and 9 role groups.

**The sheet** shows one line per field; Enter opens a field in full and V the whole
NPC. N (or Space) makes a new NPC. **L locks** the selected field so N keeps it,
**R rerolls** just that field and **E** lets you write it yourself (it gets
locked). Rerolling People picks another people and rerolls the unlocked fields
that depend on it, such as the name and the looks. Z / C step through the last 40
NPCs.

**Options (O):** people, gender, age, role group, disposition, naming style, tone
and detail. Any picks at random each time; Z / C change an option, Enter lists every
choice with a description, Backspace sets it back to Any. Names on Any follow the
people, so dwarves get dwarvish names. Tone colours the wants, secrets and hooks
(everyday, grim, light-hearted or strange). Detail: Quick, Standard (adds voice and
secret) or Full.

**Name generator (G):** ten names in a style and gender at a time; N for more,
Enter on a name uses it for the NPC on the sheet. The naming styles are also on the
roll tables screen under Names, and NPC parts (motives, secrets, hooks, a quick
one-line NPC) under NPCs.

**Saving (S)** adds the NPC to the current campaign in the campaign hub: name, role,
attitude, looks, voice, wants and secret go in the NPC fields, the rest in the
notes, and the people and role group become tags. Saving the same NPC twice asks
first. The options and earlier NPCs are kept in `npc_generator.json`.

**Your own peoples, roles and tables.** Everything is content in
[`assets/data/npc/`](assets/data/npc) and [`assets/data/names/`](assets/data/names).
Table ids can hold the options as variables, such as `npc.looks.people.$people`,
and fall back to the `.any` table when there is none for a pick, so a new people
only needs its option entry to work. Details in
[`assets/data/README.md`](assets/data/README.md); U reloads, H lists problems.

## Dungeon generator

<p>
  <img src="./screenshot/zerogm-dungeon-map-dark.png" alt="A generated crypt on the map" width="320" />
  <img src="./screenshot/zerogm-dungeon-room-dark.png" alt="One room of a dungeon" width="320" />
</p>
<p>
  <img src="./screenshot/zerogm-dungeon-map-light.png" alt="The same map in light mode, with doors and room marks" width="320" />
  <img src="./screenshot/zerogm-dungeon-wander-light.png" alt="A wandering encounter roll" width="320" />
</p>

System-agnostic dungeons in one key press: a map, every room stocked, a story and
a wandering table. Ten themes (crypt, cave, ruined keep, sewer, wizard tower,
temple, mine, bandit hideout, sunken ruin, fungal deep), four sizes from 5 to 24
rooms, four difficulties and four layouts (branching, winding, looping, hub). All
original content: about 1,000 entries in 150 tables.

**The map** shows the whole dungeon. The arrow keys walk from room to room (1 to 9
jump to a room by number), and the line under the map says what the selected room
holds. M (or + and -) zooms in to near and close, and the map glides to follow you.
A new dungeon draws itself in from the entrance. The arrow under room 1 is the way
in, the goal room has an amber outline, blocks on corridors are doors (amber locked,
red trapped), a dashed corridor is a secret door, and zoomed in, dots show an
encounter, a trap or hazard, treasure or someone to talk to. V marks a room visited
and shades it.

**Rooms** (Enter) have a description, the exits with their doors, a feature, and
by chance an encounter, a hazard, a trap (with its tell and what it costs),
treasure, a clue that can point to other rooms, or someone to meet: a person from
the NPC generator, with a reason to be there. Encounters say who, what they are
doing and how hard a fight it would be: trivial, easy, fair fight, tough or deadly,
with no stat blocks. The goal room holds the dungeon's goal, a tougher guardian and
a hoard. Z / C step through the rooms, R rerolls one room and leaves the rest.

**Overview (I)**: what it was built as, what happened, who is there now, the goal,
a hook, a rumour (and whether it is true) and the d6 wandering table. **W** rolls
on it with a bouncing d6. **L** lists the rooms, **D** the last 12 dungeons.

**Options (O):** theme, size, difficulty and layout (Any picks at random), and the
**seed**. The same seed and options always build the same dungeon; Enter on the Seed
row types one, and any word works as a seed.

**Saving (S)** adds a Dungeon entry to the current campaign: theme, difficulty,
status (rooms visited) and seed in the fields, the overview and every room in the
notes, and the theme as a tag. Saving again asks first. Options and earlier
dungeons are kept in `dungeon_generator.json`.

| Key | Map | Room |
| --- | --- | --- |
| F / X / Z / C | Walk to the next room | Scroll, previous / next room |
| Enter | Open the room | Back to the map |
| N or Space | New dungeon | |
| R  V | Reroll the room, mark visited | Reroll, visited |
| M, + / - | Zoom | |
| Other | L rooms, I overview, W wandering, O options, D earlier, S save | W wandering, S save |

**Your own themes and tables** go in the content folder like the other tools; see
[`assets/data/README.md`](assets/data/README.md). U reloads, H lists problems.

## Settings

<p>
  <img src="./screenshot/zerogm-settings-light.png" alt="Settings in light mode" width="320" />
  <img src="./screenshot/zerogm-settings-dark.png" alt="Settings in dark mode" width="320" />
</p>

Press 7 on the home launcher. F / X choose a row; Z / C or Enter change it.

| Setting | What it does |
| --- | --- |
| Theme | Light or dark (T on the home launcher does the same). |
| Roll sounds | The roll sound in the dice roller and roll tables. M in either tool flips the same switch. |
| Timer alarms | Whether a countdown plays its alarm when it ends (M on the Timers tab). |
| Alarm sound | The default alarm for timers without their own. Each sound plays as you change it. |
| Dice start with | The formula the dice roller opens with: the last one you used, or a fixed one such as `1d20` or `4d6kh3`. |
| Shake to roll | Roll by shaking the device, when it has a motion sensor (K in the dice roller). |
| Erase ... | Clears saved data: dice history and presets, the roll table log, timers and counters, NPC and dungeon history, all campaigns, or everything. Press Enter twice. Campaigns are moved to `campaigns/deleted/` rather than erased, and your own tables in `content/` are always kept. |

The last row shows the version and where your data is saved.

## Data and content

- **Your data** is saved as JSON under `$XDG_DATA_HOME/zerogm/`, or
  `~/.local/share/zerogm/` when that is not set. Set `ZEROGM_DATA_DIR` to use another
  folder (handy for the simulator and tests). To back up, copy that folder; campaigns
  can also be exported one at a time as Markdown and JSON from the campaign hub (P, then E).

  | File or folder | Holds |
  | --- | --- |
  | `settings.json` | Roll sounds and the dice start formula |
  | `dice.json` | Dice history, presets, quick count, shake to roll |
  | `timers.json` | Timers, counters, the round tracker and alarm settings |
  | `roll_history.json` | Roll table results |
  | `npc_generator.json`, `dungeon_generator.json` | Generator history and options |
  | `campaigns/` | One file per campaign; `deleted/` keeps removed ones |
  | `export/`, `import/` | Campaign export and import |
  | `content/` | Your own tables and generator content |

  The theme is kept in `~/.config/zerogm/zerogm.conf`.
- **Content** (roll tables, option lists, name styles and the NPC and dungeon generators) lives in
  [`assets/data/`](assets/data/README.md). Put your own files, or replacements for
  built-in ones, in `<data dir>/content/`. Files with mistakes are skipped, and the log
  names the file, the field and the problem.

### Adding your own roll table

Save a file such as `~/.local/share/zerogm/content/market_day.json` on the device
(one table per file), then press U in roll tables or restart ZeroGM:

```json
{
  "id": "my.market_day",
  "type": "roll_table",
  "version": 1,
  "name": "Market day",
  "category": "Towns",
  "description": "What is going on at the market",
  "dice": "d6",
  "entries": [
    { "range": "1-2", "text": "A pickpocket works the crowd." },
    { "range": "3-4", "text": "{1d4+1} merchants argue over a {fish|spice|cloth} stall." },
    { "range": "5", "text": "A {@tables.helper.trade} offers a strange bargain." },
    { "range": "6", "text": "Two things at once:", "roll_again": 2 }
  ]
}
```

Leave out `dice` and `range` for a table where every entry is equally likely (or
give entries a `weight`). `{1d4+1}` rolls dice, `{a|b|c}` picks one, and
`{@table.id}` rolls on another table. The full format, the helper tables you can
roll on, and NPC and dungeon content are in [`assets/data/README.md`](assets/data/README.md).
H in roll tables shows what was loaded and any problems.

## Performance

Measured in the desktop simulator: the home screen is drawn about 15 ms after the
display is ready (content files load in under 10 ms), opening any tool takes under
70 ms in a debug build, and the LVGL heap stays flat at about 55 KiB after cycling
through every tool many times, so moving between tools does not leak. ZeroGM logs the
same numbers on the device at startup and on every screen switch:

```text
startup: content loaded at ... ms
startup: first frame at ... ms, rss ... KiB
screen 1: built in ... ms, lvgl heap ... KiB used (peak ... KiB), rss ... KiB
```

Run `zerogm` from a terminal on the device to see them.

## Project Overview

ZeroGM keeps the template's MVVM structure around LVGL:

- **Services** (`src/services`, no LVGL): `Random` (one seedable source of all
  randomness), `DataStore` (atomic JSON save/load in the data dir) and
  `ContentLibrary` (loads and validates `assets/data` JSON). Covered by unit tests.
- **Model** (`src/model`): dice, roll tables, timers, campaigns, NPC and dungeon
  generators, settings, and the tool catalog shown on the launcher. Covered by unit tests.
- **View model** (`src/viewmodel`): exposes the current page, title and theme as LVGL
  subjects, with actions such as `open_page()` and `go_home()`.
- **Screens** (`src/view/screens`): derive from `BaseScreen`, receive keys through
  `handle_key()`, and declare the hints shown in the bottom bar and help popup.
- **Widgets** (`src/view/widgets`): `ListView`, `DetailView`, `OptionPicker`,
  `TextInput` (single and multi-line) and `TextPrompt` (modal text entry), plus the
  template's title bar, toast and help popup.
- **Platform** (`src/platform`): evdev keyboard input on the device (full keyboard,
  Shift and Caps Lock), screenshots and device status.

Key flow: input -> global shortcuts (help, screenshot, hold Esc) -> active screen's
`handle_key()` -> Esc falls back to "go home".

## Tests

Unit tests for the services and model build with the desktop preset:

```sh
cmake --preset linux-x86-64
cmake --build --preset linux-x86-64-dbg
ctest --test-dir build/linux-x86-64 -C Debug --output-on-failure
```

## Repository Layout

```text
.
├── assets/                 # Runtime assets used by the app
│   ├── applications/       # Desktop/app launcher metadata
│   ├── audio/              # Audio resources
│   ├── data/               # JSON content: roll tables, NPC and dungeon generators
│   ├── fonts/              # TTF fonts loaded through FreeType
│   └── images/             # Image resources
├── screenshot/             # Simulator and store screenshots
├── tests/                  # Unit tests (doctest) for services and model
├── src/
│   ├── app/                # Application lifecycle, asset loading, screen management
│   ├── config/             # LVGL config headers for desktop and device builds
│   ├── logger/             # Project logging wrapper
│   ├── model/              # Base application data model
│   ├── platform/           # Platform input/hardware integration
│   ├── reactive/           # LVGL observer subjects and binding helpers
│   ├── services/           # Random, DataStore, ContentLibrary (no LVGL)
│   ├── view/               # Theme, UI constants, screens, and widgets
│   │   ├── screens/        # Page-level LVGL screens
│   │   └── widgets/        # Reusable widgets: list, detail, option picker, text input
│   ├── viewmodel/          # BaseViewModel and UI-facing actions/state subjects
│   └── main.cpp            # Program entry point
├── CMakeLists.txt          # Build graph, dependencies, options, targets
├── CMakePresets.json       # Desktop/device configure and build presets
└── README.md
```

### Modules

- `src/app/asset_manager.*`: resolves runtime assets from the optional CMake asset root, source tree `assets/`, and installed `/usr/share/<APP_NAME>/` path.
- `src/app/screen_manager.*`: creates the screen for the current page, switches LVGL screens when the page subject changes, and forwards keys to the active screen.
- `src/app/desktop_simulator_frame.*`: owns the desktop SDL window, renderer, high-resolution shell textures, input, and LVGL texture composition.
- `src/config/lv_conf_desktop.h`: desktop LVGL rendering settings.
- `src/config/lv_conf_cm0.h`: embedded Linux/CardputerZero LVGL settings.
- `src/platform/linux_input.*`: Linux evdev keyboard support (characters, Shift, Caps Lock, arrows and paging) and key routing to global listeners.
- `src/reactive/subjects.*`: typed wrappers around LVGL subjects.
- `src/reactive/bindings.*`: helper bindings for labels, theme, widget values, flags, states, and events.
- `src/view/widgets/navbar.*`: bottom bar showing the current screen's key hints.
- `src/view/widgets/icon_button.*`: transparent icon button with font/color/theme support.

## Build Options

Common CMake cache options:

| Option | Default | Description |
| --- | --- | --- |
| `USE_DESKTOP` | `ON` | Build SDL desktop simulator when `ON`; build embedded Linux target when `OFF`. |
| `APP_NAME` | `zerogm` | Application name used by installed asset lookup. |
| `APP_ASSETS_ROOT` | empty | Optional runtime asset root. Expected layout includes `fonts/`, `images/`, etc. |
| `APP_CONFIG_FILE` | platform default | Optional config path. Defaults to `config/zerogm.conf` for desktop builds and `/etc/zerogm.conf` for device builds. |
| `APP_KEY_INPUT_DEVICE` | empty | Optional Linux evdev device path, e.g. `/dev/input/event0`. Empty means auto-scan `/dev/input/event*`. |
| `APP_FRAMEBUFFER_DEVICE` | `/dev/fb0` | Linux framebuffer device used by embedded builds when `APP_USE_DRM=OFF`. |
| `APP_USE_DRM` | `OFF` | Use LVGL's Linux DRM/KMS backend instead of fbdev for embedded builds. |
| `APP_DRM_DEVICE` | `/dev/dri/card0` | DRM device path used when `APP_USE_DRM=ON`. |
| `APP_DRM_CONNECTOR_ID` | `-1` | DRM connector id used when `APP_USE_DRM=ON`; `-1` auto-selects. |
| `ZEROGM_DEV_TOOLS` | `OFF` | Adds the widget gallery (key 0) to the home launcher, a test bench for the shared widgets. |

Asset lookup order:

1. `APP_ASSETS_ROOT` when provided by CMake
2. source-tree `assets/` for development
3. `/usr/share/<APP_NAME>/` for installed deployments

Theme startup behavior is configured in `config/zerogm.conf`:

```ini
[application]
dark_mode=yes
```

Set `dark_mode` to `yes` or `no`. The parser also accepts `true`/`false` and `1`/`0`.
Installed device builds use `/etc/zerogm.conf` as the system default. Changing the theme
(T on the home launcher, or Settings) writes a per-user override to
`$XDG_CONFIG_HOME/zerogm/zerogm.conf`, or `~/.config/zerogm/zerogm.conf`
when `XDG_CONFIG_HOME` is not set. The per-user file takes precedence on the next launch.

## Desktop Builds

Desktop builds are intended for fast UI development. LVGL renders at the device-native `320x170` resolution, while SDL composites that texture into a hardware-accelerated, high-DPI simulator window with the full-resolution device shell.

Current dependencies info:

| Dependency | Version | Source | Notes |
| --- | --- | --- | --- |
| LVGL | `v9.5.0` | `CMakeLists.txt` FetchContent | Main GUI framework. |
| fmt | `12.1.0` | System package manager or `vcpkg.json` override | Logging and formatted strings. |
| libpng | `1.6.48` | System package manager or `vcpkg.json` override | PNG image decoding support for LVGL. |
| libjpeg-turbo | `3.1.3` | System package manager or `vcpkg.json` override | JPEG image decoding support for LVGL. |
| zlib | `1.3.1` | System package manager or `vcpkg.json` override | Compression dependency used by image libraries. |
| SDL2 | `2.32.54` | System package manager or `vcpkg.json` override | Desktop simulator display and input backend. |
| FreeType | `2.13.3` | System package manager or `vcpkg.json` override | Runtime TTF font rendering. |

> Windows vcpkg installs use the versions above through manifest mode, with the registry baseline pinned in `vcpkg-configuration.json`.

### Linux Desktop

Debian/Ubuntu dependencies:

```shell
sudo apt update
sudo apt install -y \
  build-essential \
  cmake \
  ninja-build \
  libpng-dev \
  libjpeg-dev \
  libfmt-dev \
  libsdl2-dev \
  libfreetype-dev \
  zlib1g-dev
```

> [!NOTE]
> Minimal CMake version is 3.31.0 (in coordinate with Debian 13 trixie), for Ubuntu user you can install latest cmake via `snap`
> and run following cmake command with `/snap/bin/cmake`.


Configure:

```shell
cmake --preset linux-x86-64
```

Build:

```shell
cmake --build --preset linux-x86-64-dbg
# alternatively, you can run release build
# cmake --build --preset linux-x86-64-rel
```

Run:

```shell
./build/linux-x86-64/Debug/zerogm
# or launch release build
# ./build/linux-x86-64/Release/zerogm
```

### macOS Desktop

Install the Apple command-line tools:

```shell
xcode-select --install
```

Install dependencies with Homebrew:

```shell
brew install \
  cmake \
  ninja \
  libpng \
  jpeg \
  fmt \
  sdl2 \
  freetype \
  dpkg \
  zlib
```

Configure for Apple Silicon:

```shell
cmake --preset darwin-arm64
```

Build:

```shell
cmake --build --preset darwin-arm64-dbg
# alternatively, you can run release build
# cmake --build --preset darwin-arm64-rel
```

Run:

```shell
./build/darwin-arm64/Debug/zerogm
# or launch release build
# ./build/darwin-arm64/Release/zerogm
```

For Intel macOS, use the `darwin-x86-64` configure preset and matching build preset:

```shell
cmake --preset darwin-x86-64
cmake --build --preset darwin-x86-64-dbg
# alternatively, you can run release build
# cmake --build --preset darwin-x86-64-rel
./build/darwin-x86-64/Debug/zerogm
# or launch release build
# ./build/darwin-x86-64/Release/zerogm
```

### Windows Desktop

Install CMake and Ninja:

```powershell
winget install Kitware.CMake
winget install Ninja-build.Ninja
```

Install a C++ toolchain. Choose one of the following.

MSVC Build Tools:

```powershell
winget install Microsoft.VisualStudio.BuildTools
```

In the Visual Studio installer, enable **Desktop development with C++** and make sure MSVC and a Windows SDK are selected.

MinGW-w64:

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```
Alternatively, you can download from [`winlibs`](https://winlibs.com/). 

Install vcpkg:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

Configure environmental variables for current terminal:

```
$env:VCPKG_ROOT="C:\vcpkg"
$env:PATH="$env:VCPKG_ROOT;$env:PATH"
```

> [!TIP]
> Change `VCPKG_ROOT` to your vcpkg installation directory if it is located elsewhere.
>
> These environment variables are **session-scoped**, meaning they only apply to the current terminal session.
> Once the terminal is closed, the variables will be lost and need to be set again in a new session.
> If you want to a persist environment variable
> ```powershell
> setx VCPKG_ROOT "C:\vcpkg"
> ```


Configure and build with MSVC:

> [!IMPORTANT]
> These steps require launching CMake from a **Developer Command Prompt** or **Developer PowerShell** provided by Visual Studio.
>
> This ensures that the MSVC environment (compiler, linker, and Windows SDK paths) is properly initialized.
>
> Without this environment setup, CMake may fail to detect or correctly configure the MSVC toolchain.

```powershell
cmake --preset win32-msvc
cmake --build --preset win32-msvc-dbg
.\build\msvc\Debug\zerogm.exe

# alternatively for release build
# cmake --build --preset win32-msvc-rel
# .\build\msvc\Release\zerogm.exe
```

Configure and build with MinGW-w64:

> [!IMPORTANT]
> These steps require a properly configured MinGW-w64 toolchain in your system PATH.
>
> Please ensure the following compilers are available in the current terminal session:
> - gcc
> - g++
> - ld
> - ar
>
> You can verify the setup by running:
> ```powershell
> gcc --version
> g++ --version
> ```
>
> If these commands are not recognized, you must add MinGW-w64 `bin` directory to your PATH before configuring CMake.

```powershell
cmake --preset win32-mingw64
cmake --build --preset win32-mingw64-dbg
.\build\mingw64\Debug\zerogm.exe

# alternatively for release build
# cmake --build --preset win32-mingw64-rel
#.\build\mingw64\Release\zerogm.exe
```
> [!NOTE]
> `VCPKG` will handle the dependencies during CMake configuration process automatically, 
> this may take several minutes depend on you network connection.

## CardputerZero Cross Build

This preset builds an aarch64 Linux target from a host machine with an `aarch64-linux-gnu-gcc/g++` toolchain.
The BSP at `.cache/sdk_bsp-src` is treated as a sysroot: headers, libraries, startup objects, and pkg-config metadata are resolved from that directory first.
If that directory does not exist on the first configure, the toolchain downloads and extracts `sdk_bsp.tar.gz` automatically before CMake runs compiler checks.

Install a cross compile toolchain:

+ Debian

```shell
sudo apt install crossbuild-essential-arm64
```
+ MacOS

```shell
brew install aarch64-unknown-linux-gnu
```

> [!NOTE]
> On Windows, it's recommended to use WSL for cross build
> or you can download [cross compile tools](https://sysprogs.com/getfile/2542/raspberry64-gcc14.2.0.exe) and configure the `PATH` yourself

Configure:

```shell
cmake --preset cp0-cross
```

Build:

```shell
cmake --build --preset cp0-cross-dbg
# or release build
# cmake --build --preset cp0-cross-rel
```

Deploy the release package to your device after filling in your device user and IP:

```shell
REMOTE_USER=<user> REMOTE_HOST=<device-ip> ./deploy.sh
```

By default, the debian package is copied to '$HOME' folder, normally it's under '/home/\<user\>'.

On your device, install the copied package with `apt` and replace the package file name with the one you copied:

```shell
sudo apt install --no-install-recommends ./ZeroGM_1.0.0_rev1_arm64.deb
```


## Development Guide

### Adding a Screen

1. Add a page to `model::AppPage` in `src/model/tools.h`, and a `ToolInfo` entry in
   `src/model/tools.cpp` if it should appear on the home launcher.
2. Create a screen under `src/view/screens/` deriving from `BaseScreen`. Build the
   page in `build_content()`, handle keys in `handle_key()` (return `true` when a key
   is used), and list key hints in `hints()` / `help()`.
3. Return the new screen from `ScreenManager::create_screen()`.
4. Use `services()` for randomness, saved data and content files.

### Adding a Widget

1. Derive from `BaseWidgets`.
2. Implement `build()` and create LVGL objects under `parent_`.
3. Use `reactive::bind_*` helpers for text, style, state, or event bindings.
4. Keep LVGL observer lifetimes object-bound whenever possible with `lv_subject_add_observer_obj` or `reactive::observe_obj`.

### Fonts and Assets

Device builds use Noto Sans CJK Medium for the default bold text and Noto Sans CJK Regular for regular-weight text. They are loaded through FreeType from:

```text
/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc
/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc
```

When either system font is unavailable, the UI falls back to LVGL's built-in Montserrat fonts. Desktop builds always use the fallback fonts. Runtime icon and other asset fonts remain under:

```text
assets/fonts/
/usr/share/<APP_NAME>/fonts/
```

You can also provide an asset root at configure time:

```shell
cmake --preset darwin-arm64 -DAPP_ASSETS_ROOT=/path/to/assets
```


## Debian Package

Debian packages are produced with CPack and written to `dist/`. The package file name follows:

```text
<AppName>_<Version>_<Revision>_arm64.deb
```

Default example:

```text
dist/ZeroGM_1.0.0_rev1_arm64.deb
```

Package layout:

| Path | Content |
| --- | --- |
| `/usr/bin/zerogm` | Application executable. |
| `/etc/zerogm.conf` | System-default application settings, including the startup theme. |
| `/usr/share/zerogm/` | Runtime assets: fonts, images, audio. |
| `/usr/share/APPLaunch/applications/zerogm.desktop` | APPLaunch launcher entry. |
| `/usr/share/APPLaunch/share/images/zerogm*.png` | APPLaunch launcher icons/fallbacks. |
| `/usr/lib/systemd/system/zerogm.service` | Optional systemd service for embedded autostart. |
| `/usr/share/doc/zerogm/` | README and third-party asset license notes. |

Build and package:

```shell
cmake --preset cp0-cross
cmake --build --preset cp0-cross-rel
cpack --preset cp0-cross-deb
```

Or run the full configure, release build, and package flow with one workflow preset:

```shell
cmake --workflow --preset cp0-cross-package
```

> [!NOTE]
> Use Debian based Linux host with CPack generator 
> as other OS may not resolve the dependencies correctly
> no full dpkg, dpkg-shlibdeps, objdump and readelf support

# Contributing

If you have better framework designs on Embedded Linux or build system practice, feel free to let us know.

# License

Project released under MIT license. More license information can be found in assets folder. 
