# Farland Saga engine reimplementation

[繁體中文](README.md) | **English** | [日本語](README.ja.md)

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue?style=flat&logo=gnu&logoColor=white" alt="License: GPL-3.0-or-later"></a>
  <a href="https://github.com/Eujenz/sdlfarland/releases"><img src="https://img.shields.io/github/v/release/Eujenz/sdlfarland?style=flat&logo=github&logoColor=white" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/language-C99-A8B9CC?style=flat&logo=c&logoColor=white" alt="Language: C99">
  <img src="https://img.shields.io/badge/library-SDL2%20(sdl2--compat%20on%20SDL3)-1d4f91?style=flat" alt="Library: SDL2 (sdl2-compat on SDL3)">
  <a href="docs/DEVELOPMENT.md"><img src="https://img.shields.io/badge/build-CMake%20%2B%20Ninja-064F8C?style=flat&logo=cmake&logoColor=white" alt="Build: CMake + Ninja"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2064--bit%20(tested)-0078D6?style=flat" alt="Platform: Windows 64-bit (tested)">
  <img src="https://img.shields.io/badge/Linux%20%C2%B7%20macOS-builds-blue?style=flat&logo=linux&logoColor=white" alt="Linux, macOS: builds (CI), not play-tested">
  <a href="docs/ROADMAP.md"><img src="https://img.shields.io/badge/tests-3632%20rules%20%C2%B7%2072%20regress%20%C2%B7%20531%20UI-brightgreen?style=flat" alt="Tests: 3632 rules, 72 regress, 531 UI"></a>
</p>

> Translated from [README.md](README.md) (Traditional Chinese), which is authoritative if the two differ. See [docs/TRANSLATING.md](docs/TRANSLATING.md).

A free engine for replaying *Farland Saga* (神奇傳說, TGL, 2001) parts 1 and 2 on current Windows, in the spirit of [SDLPAL](https://github.com/sdlpal/sdlpal).
It reads the original game files directly, with no conversion; the story, battles, enemy behaviour and save format are reimplemented after the original and compared with it item by item.
**No game content is included**: use your own copy of the original game. Development and verification used the Traditional Chinese release; the Japanese release is untested, and the engine's own menus are in Traditional Chinese.

## License

Engine code: **GPL-3.0-or-later** ([LICENSE](LICENSE)); authors and credits in [AUTHORS.md](AUTHORS.md). No fonts are included; text uses the fonts on your computer.
This project contains **none** of the original game's programs or data (pictures, music, voices, scripts and so on); they are not covered by this license.
*Farland Saga* is copyright **TGL**. This project is not affiliated with, authorised or endorsed by TGL. Please use a legally obtained copy of the original game.

## What you need

1. **The original game's installation folder**: the one with `FS.EXE` and `DATA` (both parts name their executable `FS.EXE`). One part alone is fine.
2. (Optional) **The music CD image** `.CUE` / `.BIN`, for the original CD music; without it, MIDI music plays.

## Download and install

- **Windows 10/11 64-bit (tested)**: download the zip from [Releases](https://github.com/Eujenz/sdlfarland/releases), put all of its files in the original game folder (next to `FS.EXE`) and double-click `farland.exe`. Nothing else needs installing.
- **Build it yourself** (MSYS2 UCRT64):

  ```shell
  pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,SDL2_ttf,SDL2_mixer,pkgconf}
  cmake -S . -B build -G Ninja && cmake --build build
  ```

- **Changelog**: what changed in each version is in [CHANGELOG.md](CHANGELOG.md) (Chinese).
- **Linux, macOS**: builds, but **untested**; steps in [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## Running

`farland.exe` plays part 1 or part 2 depending on the folder it is in. Alternatively:

- name the game folders `FS` and `FS2` and put them next to `farland.exe` or one level up (`--fs2` plays part 2);
- set `game_dir=` in `farland.cfg` (example: [farland.cfg.example](farland.cfg.example));
- give the folder on the command line: `farland.exe "D:\Games\TGL\FS"`.

Put CD images in the game folder or an `ISO` subfolder: a name containing `FS2` is used for part 2, any other for part 1; or pass `--cd file.CUE`.
When started by double-click, the original's settings dialog appears first (full screen, music source, sound effects); "取消" (Cancel) quits. In the game, **F11** opens the options; settings are saved to `farland.cfg` automatically.

**Saves are shared with the original**: they are stored where the original keeps them, and each can read the other's. **Back up your existing save folder first.**

### Controls (as in the original)

| Key | Action |
|---|---|
| Left / right button or any key in the story | Next page (hold Ctrl to fast-forward) |
| Left button in battle | Click a party member, then a tile to move or an enemy to attack |
| Right button | Menu (act, magic, items, map, character list ...); cancels inside a mode |
| Shift + drag | Scroll the map |
| Arrow keys, Enter, Esc | Move the cursor, confirm, same as right button |
| F1 / F5 | Load / save |
| F2 / F3 | Character list / whole map |
| F4 | Full screen on/off |
| F8 | Select the next unit that can act |
| F10 | End turn |
| F11 | Options |
| F12, Alt+F4 | Quit (Esc only closes dialogs) |

### Extras of this engine (not in the original, off by default)

Turn them on in the F11 options or in `farland.cfg`:

- Quick save / load (`quick_save=1`): during your battle turn and in the FS2 towns, F6 saves and F9 loads `SAVE/QUICK.DAT`. That file is not shown in the save / load lists, and the original cannot read it.
- Double battle experience (`exp_double=1`).
- The part 1 hero is called 里昂 (Leon) (`hero_leon=1`): every 雷龍 on screen is shown as 里昂; the game data and the saves do not change.

## Settings

Common `farland.cfg` entries (full description in [farland.cfg.example](farland.cfg.example)):

- `music`: `cd`, `midi`, `off`. MIDI plays through the system synthesizer, so it sounds different on each computer.
- `fullscreen`, `window_scale` (1-4), `keep_aspect` (keep 4:3).
- `scale_filter`: `sharp` (default), `nearest`, `linear`; `border`: `blur` (default), `black`.
- `master_volume`, `bgm_volume`, `voice_volume`, `sfx_volume` (0-100); `swap_mouse`: swap the buttons.
- `font`, `ui_font`: fonts for game text and for the Windows 95 style windows; by default the system's Microsoft JhengHei and MingLiU are found automatically.
- No text visible (a message at start says no Chinese font was found): install the Traditional Chinese fonts (Windows optional feature "Chinese (Traditional) Supplemental Fonts"), or set `font=` to a TTF/TTC file with Chinese characters.
- Without a sound device (or when it cannot be opened) the game still runs, silently.

## Verified

The original (running in DOSBox) and this engine were made to do the same things and compared item by item: characters and positions on entry, the part 2 town screen (pixel-identical), damage / hit / experience and level-ups, spells and items, enemy movement in the first turns, Game Over, story effects, the layout and position of dialogue text (mixed text sizes and line spacing, measured point by point against screenshots of the original), the whole-map view (F3: unit positions and backdrops), and the timing and pictures of the opening, ending and staff credits.
Automatic tests: all 50 chapters of part 1 and 18 of part 2 can be played through, and all 531 interface-flow tests pass. Details in [docs/ROADMAP.md](docs/ROADMAP.md) and `docs/verify/`.

## Known differences

- Tested only on Windows 10/11.
- Some targeted spells of part 2 are not yet fully compared with the original; the values of the other spells and items match.
- Enemies act as in the original for the first turns, then diverge because the random numbers differ.
- In battle, 移動 (Move) in the unit list (or a double click on a unit at the left) scrolls the map to the unit and then selects it, showing its move range; the original only scrolls the map.
- In the equipment popup of the unit list, 用○○販賣 (sell) is the last entry, to avoid a wrong click; in the original it is the second.
- A new voice line interrupts the one playing (the original overlaps them; deliberately not copied).
- In the identity window of named units and bosses (the large dialog) the race description joins its hard line breaks, uses the full width under the portrait and shows up to 3 lines; the original wraps about every 10 characters and shows only about 3 lines, cutting the rest off. Deliberately not copied, so the whole text can be read.
- In the description boxes for items, equipment and skills (the roster pages and the shops) the text joins its hard line breaks and wraps at the full width of the box; the lines saying who can equip an item and its bonuses stay on lines of their own. The original shows the line breaks stored in the data, about 10 to 18 characters a line, and often leaves the right side empty. Deliberately not copied, so the box is filled.
- In the item and equipment description boxes (the roster 裝備 / 道具 pages and the shop) the text keeps clear of the frame (at least 3 px above and 4 px to the left); the original's text touches it, 1 px below and 2 px right of the frame. The roster's description box is therefore 2 px taller than the original's. Deliberately not copied, so the text does not touch the frame.
- The full-width plus "＋" in description texts (for example "防禦力＋20點") is drawn by the 12 and 13 px MingLiU bitmap strikes as a glyph identical to "十"; it is replaced by a symmetric plus (equal arms, centred on the digits' mid-line, same advance, so wrapping is unchanged). Sizes of 14 px and up, the game font and every other character are untouched. Deliberately not copied, so "＋" can be told from "十".
- In the identity window of ordinary enemies (the small dialog), when a hard line break in the race description is followed by 。 ， or 、, the original starts the next line with the punctuation mark; here the mark moves to the end of the previous line, the break stays where it is, and the previous line is never pushed past the box width (otherwise the text is left as in the data). Deliberately not copied, so no line starts with punctuation.
- The staff list at the end of part 1's hidden chapters (chapter 50) is shown. The original shows only a black screen with music because of a bug (an incomplete layer order puts the black layer over the text); deliberately not copied.
- The save and load lists show the whole date and time (for example "12/ 2  1:08") in the date column. The original draws the date at x 470 of the row, where the scroll bar clips the time, so only "12/ 2" is visible; deliberately not copied, so the full save time can be read.
- Of the well-known part 1 cheats, item transfer, infinite items and infinite money rely on bugs of the original and do not work here: the load dialog's New Game (重新開始) does not clear the items; removing items uses the limit check of adding them, so nothing is removed at 99 (or whenever the count plus the amount exceeds 99) and selling still pays. Deliberately not copied. The secret treasure chests and the hidden chapters are ordinary game content and work as usual.
  - Trade-off: this project reproduces the original's game content and rules, but not its program bugs (as with the hidden chapter's credits above). These three cheats are not designed features; keeping them would mean writing item removal and New Game wrong on purpose, and the bugs also show up in normal play (for example, an item at 99 is not used up). Players who want an easier game can turn on double battle experience and quick save / load in the F11 options.
- The F11 options window follows the original's style, but it is larger because it also holds this engine's own settings; some lists are this engine's own design; part 2's save and load windows are not compared pixel by pixel (part 2's shop has been compared pixel by pixel with the original).

Please report problems, ideally with a save and the steps.

## Development and contributing

- **Bug reports**: open an issue on [GitHub](https://github.com/Eujenz/sdlfarland), in Chinese or English.
- **Code**: pull requests are welcome; the license must be compatible with GPL-3.0-or-later. **Never submit original game data.**
- **Building, testing, source layout**: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) (in Chinese). Before submitting, run `bash tools/check_all.sh` in MSYS2 UCRT64. `tools/` holds developers' comparison tools; players do not need it.
- **Translating the README**: see [docs/TRANSLATING.md](docs/TRANSLATING.md).
