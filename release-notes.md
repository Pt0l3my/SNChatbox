A chat window for SkyrimNet that stays on screen. It shows SkyrimNet's lines, the game's own subtitles and corner notifications, and you can type to SkyrimNet from it.

## Install

Drag `SNChatbox-v*.zip` into Mod Organizer 2 (or install it with any mod manager) and enable it. Disable the old **ChatBox** mod, since it also opens on Enter.

## Requirements

- SKSE and Address Library
- SkyrimNet (built against 1.4.2's plugin API)
- Magelight UI 0.30.1 or later (recommended), or PrismaUI

## Use

- **Enter** opens the box for typing; Enter sends, and Enter on an empty line, Esc, or a click outside closes it
- Drag the title bar to move the box, and the bottom-right corner to resize it
- The gear icon opens the settings page inside the box: filters (NPC, You, Narration, Thoughts, Game, Ambient, Notices, System), text size, font, backdrop, timestamps and fading. The gear (now an X) goes back to the chat
- Text opacity and a text outline are set separately from the backdrop, so the text can stay solid over a nearly clear box. System and notice lines are no longer dimmed several times over
- The listener after the arrow on your lines is shown like any other name: same size and weight, in the NPC colour
- Game notifications are bright, upright and in the UI font, so they stay readable on their own; colours set by mods still show
- The text size setting changes only the chat lines; the title bar, input and settings keep their size and follow the screen resolution
- `@Name text` speaks to a nearby NPC (Tab completes the name), `!text` narrates, `/transform text` lets SkyrimNet rewrite your line

SkyrimNet's own chat commands (`^`, `&`, `/think` and so on) are not available here, because SkyrimNet has no public call for submitting a line through its own chat. Its own chat hotkey still works for those.

Settings are in `SKSE/Plugins/SNChatbox.json`, and the log is in `Documents\My Games\Skyrim Special Edition\SKSE\SNChatbox.log`. See `SNChatbox-README.md` in the download for every setting.
