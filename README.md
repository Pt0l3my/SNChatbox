# SN Chatbox

A chat window for SkyrimNet that stays on screen. It shows SkyrimNet's lines, the game's own subtitles and corner notifications, and you can type to SkyrimNet from it. Press Enter to type, drag the title bar to move it, and drag the bottom-right corner to resize it. It draws through Magelight UI when that is installed and falls back to PrismaUI otherwise.

With Magelight, the box you see while playing is a click-through HUD view that holds no menu open, so other UI mods (QuickLoot and the like), Escape and the Journal behave exactly as without it. The interactive view is shown only between Enter and sending or Escape.

## Requirements

- SKSE and Address Library
- SkyrimNet (built against 1.4.2's plugin API, v19; its lines need API v5 or later)
- Magelight UI 0.30.1 or later (recommended), or PrismaUI
- Optional: SKSE Menu Framework (Nexus 120352), for the settings in its in-game menu

Disable the old **ChatBox** mod. It also opens on Enter, and both would try to take the key.

## Install

Install the zip with MO2 like any other mod. It contains:

```
SKSE/Plugins/SNChatbox.dll
PrismaUI/views/SNChatbox/index.html    the window (Magelight loads it from here too)
```

Settings are kept in `SKSE/Plugins/SNChatbox_Settings.json`. The zip does not contain that file: the plugin creates it on the first start, so under MO2 it lands in **Overwrite** (or in whichever mod you move it to) and survives updating, reinstalling or removing SNChatbox. Versions before 1.2.3 kept the settings in `SNChatbox.json` inside the mod's own folder, so every update replaced them; if `SNChatbox_Settings.json` does not exist yet, those settings are taken over once.

## Use

| Key or action | What it does |
|---|---|
| Enter | Opens the box for typing (not in menus, the console or the dialogue menu) |
| Enter again | Sends the line. On an empty line it closes the box |
| Esc, or a click outside the box | Closes it |
| Drag the title bar | Moves the box |
| Drag the bottom-right corner | Resizes the box |
| Gear icon | Opens the settings page inside the box: filters (NPC, You, Narration, Thoughts, Game, Ambient, Notices, System), text size, font, backdrop strength, timestamps, fading, clearing the log, and the Fertility Mode Reloaded options. With FMR, "Settings for" picks which tab or Split half the text and backdrop settings apply to. Click the gear again (X) to go back |
| Header tabs (with FMR) | **General** (the chat), **FMR** (the tracking report) and **Split** (both side by side) |
| Drag the line in Split | Resizes the two halves (it glows while you hover or drag it) |
| ⇄ on the Split line | Swaps the chat and FMR halves; each half keeps its size and settings |
| Up / Down | Recall lines you sent earlier |
| `@Name text` | Speak to a specific nearby NPC. Tab completes the name |
| `!text` or `/narrate text` | Narration that NPCs react to (SkyrimNet DirectNarration) |
| `/transform text` | Let SkyrimNet rewrite it as your character's speech (TransformDialogue) |

A plain line goes to the NPC under your crosshair. With nobody there, it goes to the last NPC who spoke to you within the last 3 minutes, if they are still close. Otherwise SkyrimNet picks who answers.

SkyrimNet has no public call for submitting a line through its own chat overlay. This box uses the same route the old ChatBox did: `SkyrimNetApi.RegisterDialogueToListener` plus `TriggerPlayerTTS` for your voice. SkyrimNet's own chat commands (`^` whisper, `&` group, `/think`, `/compose` and so on) are therefore not available here. SkyrimNet's own chat hotkey still opens its overlay when you need them.

## Settings

With **SKSE Menu Framework** installed, open its menu (its own hotkey) and pick **SNChatbox > Settings**: every setting
below is there, with the open key set by pressing it, and each change is saved at once and takes effect at once (the
UI host after a restart). The box's look (fonts, colours, filters, tabs) stays on its own gear page. Without that mod
the settings are edited in the file:

| Key in SNChatbox_Settings.json | Default | Meaning |
|---|---|---|
| `openKey` | 28 | DirectInput scancode of the open key (28 = Enter) |
| `pauseGame` | false | Pause the game while typing |
| `openInDialogue` | false | Allow opening in the dialogue menu (Enter also picks topics there) |
| `closeAfterSend` | true | Close the box after sending a line |
| `playerTTS` | true | Speak your line with SkyrimNet's player voice |
| `targetMaxDistance` | 2000 | How close the crosshair target, the last speaker or an `@Name` must be |
| `floatingMaxDistance` | 2500 | Ambient subtitles from farther away are not logged |
| `hideInMenus` | true | Hide the box in inventory, map, console and similar menus |
| `othersOnTop` | true | Let other UI draw over the box (see below) |
| `prefillHistory` | true | After loading a save, show SkyrimNet's last `prefillCount` lines |
| `maxMessages` | 300 | Lines kept in the log |
| `captureGameSubtitles` | true | Log vanilla subtitles (read from the game's subtitle list, not the HUD) |
| `captureNotifications` | true | Log corner notifications |
| `host` | auto | `auto`, `magelight` or `prismaui` |
| `logLevel` | info | `info`, or `debug` to also trace every Enter press (and why an open was refused), each send and its target, SkyrimNet's answer, and every captured line |
| `page` | | Layout, tabs, filters and styles. The box writes these itself. Defaults: about a fifth of the screen wide, text size 11 (at 1080p; it scales with the screen height). Text size changes only the chat lines. `textOpacity` (0.2 to 1) and `textOutline` (0 to 1, a dark edge that keeps text readable over bright scenes) apply to the chat lines only, separate from the backdrop sliders (`bgIdle`, `bgFocus`) |

## Emojis

Each chat line starts with an emoji for its type: 🗣️ an NPC speaking, 💬 you, 🗨️ game dialogue, 💭 a thought, 📖 narration, 👂 an overheard line, 🔔 a notification, ⚙️ a message from the box itself. SkyrimNet's emotion tags in a line (`[emotion-contemplation]`, `[EMOTION_ANGER]`, `<|emotion:anger|>`) show as the emotion's emoji (🤔, 😠, ...), and its voice and sound tags (`[style-whispering]`, `[laughs]`, `[sighs]`) as 🤫, 😂, 😔 and so on. Hover an emoji for its name. Text in brackets that is not one of those tags (a name such as `[Bandit]`) stays as it is.

The settings page has one switch per element: spoken lines, thoughts, narration, ambient, notifications, system, emotions, and voice and sounds. With emotions or voice switched off, the tag's own text shows again. The switches apply at once, also to lines already in the log.

How emojis look depends on the emoji font Windows provides to the UI host (Segoe UI Emoji).

## Fertility Mode Reloaded

When `Fertility Mode.esm` is loaded, the header gets three tabs: **General**, **FMR** and **Split**. The FMR tab lists every woman FMR tracks, read from FMR's own tracking data every 2 seconds (the same data its MCM Tracking page shows). Nothing in FMR is changed.

Each entry shows the name and day, then the state and, where FMR has one, the father (pregnant) or who inseminated her. The list is sorted by rank, and each rank has its own colour and symbol:

| Symbol | Rank | Order inside the rank |
|---|---|---|
| ◉ rose | Pregnant (day = days pregnant) | furthest along first |
| ● green | Ovulating (an egg FMR still counts as alive), with the egg's remaining life | nearest first |
| ◆ amber | Ovulates today, or within the chosen number of days | soonest first |
| ◇ blue | Nearby (loaded and within the chosen distance) | nearest first |
| ○ | Everyone else (cycle, menstruating, recovering, with baby) | nearest first, then by name |

A ⊘ after the name means a contraception effect, ✚ a fertility effect. Names in blue are the player.

How FMR's ovulation works (and so what the report shows): the ovulation day is the middle of FMR's OvulationBegin–OvulationEnd setting (day 10 with FMR's defaults of 7–13). FMR checks every tracked woman once per game hour and releases one egg at its first check on that day ("X is ovulating"), so "Ovulates today" turns into "Ovulating" within about an hour. The egg lives EggLife days (FMR's default 2) and conception is only possible while it does. After that she shows "Egg expired" until her next menstruation clears it. If FMR's checks skip the ovulation day (sleeping or waiting across it), no egg is released that cycle and she shows "No ovulation this cycle".

Entries stack down a column. A new column appears each time the box is wide enough for one, and the list scrolls when it is longer than the box. In Split, drag the line between the halves to resize them, and click ⇄ on it to swap sides.

With **Labels** set to Emoji or Both (the default), states, father and insemination show as emojis too: 🤰 pregnant, 👶 with baby, 🩹 recovering, 🥚 ovulating, 🌕 ovulates today, ⏳ ovulates soon, 🩸 menstruating, 🥀 egg expired, 🚫 no ovulation this cycle, 🌙 cycle, 👨 father, 💦 inseminated by, ⏱️ egg life left, 📍 distance, 🛡️ contraception, 🧪 fertility. Text keeps the words only, Emoji the emojis only.

The settings page has the FMR options: **Tracking** (on by default when FMR is detected; off hides the FMR tabs and stops reading FMR), **Labels** (Text, Emoji or Both), **Ovulating soon within** (1 to 7 days) and **Nearby within** (10 to 200 m). "Settings for" sets text size, opacity, outline and font separately for General, FMR, the chat half of Split and the FMR half of Split, and the backdrop separately for each tab.

## Ultimate Immersion Toggle

With [Ultimate Immersion Toggle](https://www.nexusmods.com/skyrimspecialedition/mods/62117) installed, the box hides while that mod's hotkey has the UI hidden, and comes back with it. The box follows the mod's own on/off state, read from its script four times a second. Enter still opens the box while the UI is hidden, so you can type to SkyrimNet; it hides again when you close it. Turn this off with **Hide with Ultimate Immersion Toggle** on the settings page (`page.uit.hide`), which only shows when the mod is installed.

## SNSextras

While the SNSextras page is open (its settings, or adjusting an NPC's hair), the
box is hidden, and it comes back when the page closes. SNSextras (1.5.4 or later) announces its page with an SKSE message
(sender `SNSextras`, type `'SXPG'`, one bool); without it nothing changes.

## Other UI over the box (`othersOnTop`, on by default)

Magelight UI and PrismaUI draw their pages over the finished game frame, so the game's own menus and ImGui windows
cannot be drawn over the box. With this on:

- Other mods' Magelight and PrismaUI pages are drawn over the box (on Magelight its feed goes under other mods' HUD
  views too; their panels and popups are above it anyway). The box you are typing into stays on top.
- The box steps aside while another mod's menu is open (one that pauses the game, shows the cursor, is modal or takes
  menu controls: a SkyUI or UIExtensions menu, a mod's own menu, a message box), while a SKSE Menu Framework window is
  open, and while another mod's page has input. It comes back when they close. The vanilla full-screen menus follow
  `hideInMenus`; the dialogue menu and HUD menus (QuickLoot, TrueHUD) never move it. Enter does not open it then.

Off, the box stays where it is over everything, as before 1.2.5.

## The game's idle camera while typing

When the game is not paused while you type (the default), it gets no input from you, so after a while its idle camera
(auto-vanity: it starts circling your character) would take over. The box holds that camera off from the moment it
takes input until it closes, puts your character's camera back if it was already circling, and starts the idle
countdown over after.

## Known issue: one blink after another Magelight menu closes

With Magelight UI as the host, the box can blink once a second or two after another Magelight page that takes the mouse (SkyrimNet's chat, for example) closes. Magelight draws click-through pages in its menu pass while such a page is open and at the end of the frame otherwise, and for up to two frames after the switch neither path draws. Every click-through Magelight page blinks there, not only this one. Setting `"composite": "engine"` in `Documents\My Games\Skyrim Special Edition\SKSE\Magelight.json` keeps Magelight on one path and removes the blink; Magelight's own notes say that mode has not been tried with frame generation.

## Logs

`Documents\My Games\Skyrim Special Edition\SKSE\SNChatbox.log`.

- **Always:** which UI host was picked, the SkyrimNet API version, page loads, a one-time line when SkyrimNet events, game subtitles and notifications first arrive, and every warning and error (including page errors, and SkyrimNet refusing a line).
- **With `"logLevel": "debug"`** (Log: Detailed in the in-game menu): every open-key press and why it did not open, each line sent and to whom (crosshair, last speaker or `@name`), SkyrimNet's answer to each call, every captured line, and page console output.

## Building

Push the repository to GitHub. The `Build` workflow compiles the DLL on Windows and uploads a ready-to-install MO2 folder as the `SNChatbox-mod` artifact. Locally you need Visual Studio 2022 or later with C++, CMake, Ninja and vcpkg:

```
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

`ports/commonlibsse-ng` is Magelight UI's pinned CommonLibSSE-NG port (MinLL/CommonLibVR, MIT). It supports the 1.7.x address library.

## Licences

MIT for this mod. Vendored headers: Magelight UI API (MIT, `include/magelight`), SkyrimNet plugin API (MIT, `include/skyrimnet`), PrismaUI modder API (`include/prismaui`, provided by PrismaUI for mods to copy), SKSE Menu Framework API (MIT, `include/smf`).

## Maintenance

`compat/` tracks every point where SN Chatbox depends on another mod (SkyrimNet, Magelight UI, PrismaUI, Fertility
Mode Reloaded, Ultimate Immersion Toggle, SKSE Menu Framework), with labels (`SNC:...`) in the code. When one of them updates,
`compat/check.py` reports what changed and which files to revisit; see `compat/README.md`.
