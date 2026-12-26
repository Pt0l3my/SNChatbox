# SN Chatbox

A chat window for SkyrimNet that stays on screen. It shows SkyrimNet's lines, the game's own subtitles and corner notifications, and you can type to SkyrimNet from it. It also carries **World chat**: Skyrim's notable people talking in a World of Warcraft style world channel that you can join. Press Enter to type, drag the title bar to move it, and drag the bottom-right corner to resize it. It draws through Magelight UI.

With Magelight, the box you see while playing is a click-through HUD view that holds no menu open, so other UI mods (QuickLoot and the like), Escape and the Journal behave exactly as without it. The interactive view is shown only between Enter and sending or Escape.

## Requirements

- SKSE and Address Library
- SkyrimNet (built against 1.5.0-rc1's plugin API, v22, and works with 1.4.2; its lines need API v5 or later, World chat API v8 or later, quest givers v19)
- Magelight UI 0.30.1 or later (the only UI host since 1.10.0; PrismaUI is no longer used)
- Optional: SKSE Menu Framework (Nexus 120352), for the settings in its in-game menu
- Optional: EnaPoser (Nexus 123007) for selfie, photo and phone poses; a Poser Hotkeys Plus face pack such as Nuance (Nexus 101948) for selfie faces; powerofthree's Photo Mode (Nexus 91701) to post its photos

Disable the old **ChatBox** mod. It also opens on Enter, and both would try to take the key.

## Install

Install the zip with MO2 like any other mod. It contains:

```
SKSE/Plugins/SNChatbox.dll
Magelight/SNChatbox/index.html         the window, in Magelight UI's own folder
SKSE/Plugins/SkyrimNet/external/community.snchatbox/    World chat's SkyrimNet prompt and LLM row (a SkyrimNet plugin bundle)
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
| Header tabs | **General** (the chat), **World** (World chat only, with World chat on) and, with FMR, **FMR** (the tracking report) and **Split** (both side by side) |
| Drag the line in Split | Resizes the two halves (it glows while you hover or drag it) |
| ⇄ on the Split line | Swaps the chat and FMR halves; each half keeps its size and settings |
| Up / Down | Recall lines you sent earlier |
| `@Name text` | Speak to a specific nearby NPC. Tab completes the name |
| `!text` or `/narrate text` | Narration that NPCs react to (SkyrimNet DirectNarration) |
| `/transform text` | Let SkyrimNet rewrite it as your character's speech (TransformDialogue) |
| `/1 text` (or `/chat`, `/world`) | Write in World chat as [Chat]. `/2` or `/trade` writes as [Trade], `/3` `/lfm` as [LFM], `/4` `/lfg` as [LFG], `/5` `/defense` as [Defense], `/6` `/guild` as [Guild]. Alone, each switches the box to World with that chat type; `/s` alone goes back to Say (`/s text` sends one line to SkyrimNet from World). Clicking the channel name left of the input switches between Say and World, and the World tab types in World [Chat] |
| `/w Name text` (or `/whisper`, `/t`, `/tell`) | Whisper to one person in World chat, as in WoW. A first name or the start of a name is enough (`/w balg hi`); Tab completes it. The box then stays on "Tell Name:" until you switch. `/w Name` alone opens the whisper |
| `/r text` | Answer whoever whispered to you last |
| `/who Name` | Who someone in World chat is: their role and group |
| Click a name | Puts `@Name ` in your line, to answer that person in public in World (the box switches to World) |
| Shift+click a name | Whisper to that person (names in World chat, whispers and NPC lines) |
| Right-click a name | WoW's name menu: Whisper, Who Is, Mention (`@Name ` into your line), Ignore / Unignore |
| 📷 by the input, or Ctrl on its own with the box open | Post a picture to World: the box steps aside, aim the camera, press Enter (the open key) to take the screen, then drag to cut a part out (a click takes it all, Esc gives up). It waits by the input, pulsing while SkyrimNet describes it, then shows a green tick; type something or press Enter to post it |
| Close Photo Mode | Your newest Photo Mode photo goes to the picture slot by the input, described; open the box to post it |
| Rest the pointer on a picture in World | Shows what it shows (its description) |
| Click a picture in World | Opens it large with who posted it, its description, its reactions and a box to comment on it; Enter posts the comment to World, tied to the picture |
| Hover a World post, click the face | React with an emoji (👍 ❤️ 😂 🔥 🫡 👏 count as likes, 👎 😡 🤡 🧢 as dislikes, 😮 😢 🤔 neither) or hype it |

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
| `logLevel` | info | `info`, or `debug` to also trace every Enter press (and why an open was refused), each send and its target, SkyrimNet's answer, and every captured line |
| `page` | | Layout, tabs, filters, colours (`palette`: `wow` or `classic`) and styles. The box writes these itself. Defaults: about a fifth of the screen wide, text size 11 (at 1080p; it scales with the screen height). Text size changes only the chat lines. `textOpacity` (0.2 to 1) and `textOutline` (0 to 1, a dark edge that keeps text readable over bright scenes) apply to the chat lines only, separate from the backdrop sliders (`bgIdle`, `bgFocus`) |

## World chat

Skyrim's notable people share a World channel in the box and use it like a World of Warcraft world chat: short lines,
banter, gossip, boasts, offers, questions and feuds. You can join in, and your followers read it and take part too.

**Where it shows.** World chat lines and whispers show in the General tab (the **World chat** and **Whispers** filters
on the gear page hide them there) and on their own in the **World** tab. Every name keeps one WoW class colour, yours
is in your colour, and the Daedric Princes and the Divines are in legendary orange.

**Chat types.** Everything is in the one World channel, but each message carries the chat type of its subject, as WoW
players keep to their channels, and a line reads `[Trade] [Name]: text`:

| Type | For |
|---|---|
| [Chat] | talk, banter, gossip, news, opinions, jokes, questions |
| [Trade] | buying, selling and services: WTS, WTB, training, rooms, rides, swords for hire |
| [LFM] | looking for more: recruiting for a task, a hunt, a dungeon or a job, asking around for someone who can help |
| [LFG] | looking for a group: someone who wants to join others or offers themselves (swords for hire post here) |
| [Defense] | attacks and threats: dragons, bandits, vampires, a town under siege, calls to arms |
| [Guild] | a guild or faction recruiting or speaking for itself |

The prompt tells everyone to use the type that fits the subject; merchants and services post in [Trade], quest givers
in [LFM] (or [Defense] or [Guild] when that fits). Lines saved by older versions show as [Chat].

**Writing in it.** Put `/1` (or `/chat`, `/world`) in front of a line for [Chat], `/2` `/trade` for [Trade], `/3`
`/lfm`, `/4` `/lfg`, `/5` `/defense`, `/6` `/guild`; or switch the box to World: open the World tab, type one of them
alone, or click the channel name left of the input. The box stays on that type until you switch. `/s` goes back to
Say (SkyrimNet as usual).

**Whispers.** `/w Name text` (or Shift+click the name) whispers to one person, as in WoW: `To [Name]: text` and
`[Name] whispers: text` in whisper pink. Only that person sees it and answers, privately, in a line or two. The box
stays on "Tell Name:" after a whisper, so you can go on; `/r` answers whoever whispered last. Anyone can be whispered,
also someone not in the channel. Whispering the dead gets WoW's "No player named ... is currently playing", and
whispering someone you ignore is refused. Whispers never reach World chat, and with "They remember the chat" on each
whisper becomes a memory for the one you whispered.

**What happens in the world.** World chat hears of a few things through SkyrimNet's events, each with its own switch
(SKSE Menu Framework > SNChatbox > World chat > How much they talk):
- **Your quests** (on): quests you take up, move on or end; misc tasks are left out.
- **Dragon souls** (on): each soul you absorb.
- **Deaths** (off, as a death is a spoiler): with it off, a member of the channel who dies only "left the channel"
  (in system yellow) and nobody talks of it. With it on, every notable death is announced the WoW Hardcore way, in
  red: `[Hardcore] Nazeem the level 9 Redguard Merchant has been slain by Uthgerd the Unbroken in Whiterun!` (level
  and race from the game; the occupation from their role, what they sell or teach, or their class), and talked about.

Each becomes a line in the recent happenings every turn sees (the last 12, saved with the game), and new ones get a
turn of their own, at most every 2 minutes: those it names answer first. Of your talks with NPCs it only notes who you
talked to (they join "met"); what is said, and NPCs talking among themselves, stay out.

**Network news.** The first comes 2 to 4 minutes after loading, then about every 8 minutes the Network itself posts a piece of harmless gossip about two people of the
channel who were not in the news lately, in blue: `[News] Maven Black-Briar was served watered-down mead at the Bee
and Barb, and she is furious!` Small, everyday and in character; it changes nothing in the game and gives away no
quest. After news those it names are the first to answer.

**Gods and Princes on mortals.** About every 15 minutes a Daedric Prince or a Divine in the channel speaks of one
mortal, true to their sphere: you, for a recent deed (a quest, a dragon soul), else someone the latest news or
happenings named, else anyone in the channel for what they are known for. Mortals may answer.

**Merchants and trainers.** Skyrim's merchants post WTS ads in World for an item from their actual stock at its value,
and trainers offer their skill and level, about every few minutes:

```
[Trade] [Lucan Valerius]: WTS Steel Battleaxe for 150 gold! heavier than my debts, sharper than Camilla's wit
[Trade] [Faendal]: Adept level Archery for reasonable fees in Riverwood! hit what u aim at, unlike Sven
```

Every unique NPC with a vendor faction that has a merchant chest can advertise, and every NPC whose class trains a
skill. The plugin reads the merchant chest the way SeverActions and SkyrimNet do: the first vendor faction that has
one. From the ten most valuable items it picks one at random and gives the model its name and value. Trainer levels
follow the game's skill tiers: up to 50 is Adept, up to 75 Expert, 90 Master. The model writes the line in the
trader's voice and chat style. If it gets the item, the price or the skill wrong, the plugin posts a plain ad
instead. Nobody dead or ignored advertises, and nobody twice in a row. Recent traders may answer when someone replies
to their ad; they show in the name menu (Who Is: "merchant at Riverwood Trader, Riverwood") and can be ignored. With
"Merchants, trainers and services" on (below), those of your hold are in the channel anyway. Item names keep their
special characters (é, ’, umlauts) and lose the sorting tags some mods add (`[IW]`, `{Potion}`).

**Services** advertise too:
- bards (Sven, Mikael, Lisette, Karita, Lurbuk, Talsgar the Wanderer) offering songs at their inn
- every innkeeper, found from the inn's location: rooms for 10 gold a night
- carriage drivers' rides to every hold
- stable masters' horses for 1000 gold
- Gjalund's boat to Solstheim for 250 gold
- swords for hire (Jenassa, Marcurio, Belrand, Vorstag, Stenvar) for 500 gold, unless already following you
- stewards' houses (Breezehome 5,000 to Proudspire Manor 25,000), until the house is yours
- Maramal's Amulets of Mara and weddings
- fences: any vendor that buys stolen goods, without saying where
- mill owners buying firewood

**Quest givers** of the hold you are in ask for help: "some lowlife broke into the Riverwood Trader and took our golden
claw...". They come from SkyrimNet's quest leads, which read each NPC's dialogue as the game would offer it now. So a
lead is only someone with a line that opens a quest you have not begun (no objective in your journal, not
completed), and whose dialogue conditions hold in your game; main quests are left out. SNChatbox checks the quest
itself too before it is announced. Each quest is announced at most twice a save and not twice within half an hour, and the count
is kept in your save. This needs SkyrimNet's Dialogue Actions on.

Ads and requests show in announcement blue, tag and text (the name keeps its colour), so they stand out from the
chatter. Settings: **Ads and requests** with **One about every** (default 6 minutes), and switches for **Merchants and
trainers**, **Services** and **Quest givers**.

**Mentions and hashtags.** Click a name to put `@Name ` in your line and answer that person in public; the one you
mention is picked to answer. NPCs do the same: `@Ulfric Stormcloak sharpen ur axe, not ur keyboard`, and they @ the
one they answer, not the one they talk about; several answers in a row never all start with the same @Name. A mention
shows in the same font and colour as that person's name, in bold. With **Hashtags** on they add a hashtag meme now and then (`#ulfricsucks`,
`#sweetrollgate`), shown in blue.

**Titles.** With **Titles before names** on (the default), names in World show a title in front, as WoW does:
`[Jarl Balgruuf the Greater]`, `[Arch-Mage Savos Aren]`, `[Harbinger Kodlak Whitemane]`, `[Steward Proventus
Avenicci]`, `[Housecarl Lydia]`, `[Lord Harkon]`. Jarls, stewards, housecarls, court wizards and thanes get theirs from
their place at court, and the heads of the guilds and orders (Arch-Mage, Harbinger, Guild Master, Nightingale, Keeper,
Headmaster, First Emissary, Justiciar, the Greybeards' Master, King in Rags Madanach as King) have their own. Clicking a
name still gives `@` and the name alone. Titles follow the game's start: a jarl replaced in the civil war keeps the
title.

**Emoji button.** The ☺ button at the end of the input opens a panel of emojis upwards: Skyrim (the box's 32 own
drawings, put in as `:code:`), Faces, Hands and Things (since 1.12.0 with ❤️ and 🫡 first, more hearts, 🧂 for salty,
🧢 for cap, 🚩, 🍿, 🗿, 🫠, 🥹, 🤌, 🫶, 🤷, 🤦 and others that were missing). Click one to put it at the caret; Shift+click to pick several
before the panel closes. Esc or a click elsewhere closes it.

**Picture button (1.12.0).** The camera beside the emoji button posts a picture of your game to World (Ctrl pressed and
let go on its own with the box open does the same, since 1.13.0; Ctrl+A, Ctrl+C and Ctrl+V still work). Click it and the
box steps aside so the camera moves again; a hint at the top of the screen says what to do. Aim, then press the open key
(Enter by default) to take the screen: the chat box is left out of it, the game's HUD is in it as you see it. The box
opens over the frozen screen: drag to cut out a part (as with Windows' Snipping Tool), click once to take it all, or
press Esc (or open any menu you would open yourself while aiming: one that pauses the game or shows the cursor, a
dialogue, the console) to give up. In 1.12.0 any menu did, invisible ones included, and Phantasm's (open while an NPC's
picture is taken) gave up nearly every aim at once; NPC pictures now also wait while you take yours. The picture then waits by the input, pulsing while SkyrimNet looks
at it, and gets a green tick when it is described; type a few words to go beside it, or just press Enter to post the
picture alone (Enter before the tick posts it as soon as it is ready). An amber "!" means no description came: it can
still be posted, but people only read that you posted a picture. Hover the waiting picture for its description, click it
to see it large, and click its × to take it off. The description is written by SkyrimNet itself, through the prompt
`snchatbox_describe_picture` with the picture in an `[ image ]` block (as SkyrimNet's OmniSight prompts carry theirs),
on the LLM row named in **LLM row for your pictures** (`vision` by default, SkyrimNet's own vision row; it needs a model
that sees images). Since 1.13.0 the description is told where and when you took it and who is in your cut (the people on
screen when you pressed the key, by name, left to right), and it is written about a real place: no "screenshot",
"character" or "mod". People in World read that description, answer it, react to it and remember it, as with the NPCs'
meme pictures. The cut is saved at up to 1280 px as `player_snap_<time>.jpg` beside the meme pictures, with its
description in `snaps.json`. The screen is read from the game's swap chain on the next frame after you press the key
(its Present is hooked the first time you take a picture, and the hook does nothing at other times); HDR and 10-bit
screens are converted.

**Comments on pictures (1.13.0).** Click a picture in World to see it large: beside it are who posted it and their words,
what it shows, its reactions (react from there too) and a box to comment on it. Enter posts the comment to World with a
small quote of the picture in front (↪, its thumbnail, whose picture it was; click it to open the picture), and the
people of the channel read it as "(on Nazeem's picture: ...) your words". They comment on pictures too: the chat history
the model reads is numbered, and a message that starts with `re #4` is a comment on line 4 of it (most of all a
picture), shown with the same quote. Rest the pointer on any picture in World to read what it shows.

**NPC whispers.** With **NPCs whisper to you** on (the default), now and then someone whispers to you unasked: a tip,
a warning, an offer, gossip, a favour. Only someone with a reason: a follower, someone you whispered to before,
someone you wrote to or about in World, and now and then (with nobody like that) someone who talked about you or whom you
met; with nobody at all, no whisper comes. Since 1.12.0 an NPC's own earlier whisper is no reason (one merchant who once
whispered you kept being picked again), and never about where you are, which only your followers and those close by know. Answer with Shift+click on the
name or `/r`. With **See NPCs whisper to each other** on (off by default), two NPCs now and then whisper to each other,
one of the last to write in World and someone they spoke of: `[Galmar Stone-Fist] whispers to [Ulfric Stormcloak]: ...`
and the answer, shown a little faded. **A whisper about every** (6 minutes) sets how often; with both on, half go to
you. Whispers become memories of those who whispered (with **Memories** on).

**Asking someone to message the chat.** With **They message the chat when asked** on (the default), SkyrimNet's
action list gets **message world chat** (`MessageWorldChat`, offered on dialogue like SkyrimNet's own "deliver message"):
ask someone in a talk to message someone ("tell your mother how you are"), to post in World, or to post one of their
meme pictures ("post a picture of you on the chat"), and they do it, in their own words, through SkyrimNet's action
system (needs SkyrimNet's actions on). Since 1.12.0 it is a SkyrimNet Actions v2 action, `actions/messageworldchat.yaml`
in SNChatbox's bundle (category world, normal risk, no confidence threshold), carried out by SNChatbox's native handler
`SNChatbox.MessageWorldChat`, with three slots the model fills: `message`, `to` and `picture` (picked from that
person's own pictures, listed by the decorator `snchatbox_pictures`, their eye pictures included since 1.13.0: "post a
picture of what you see"). In 1.11.0 it was an old-style action that
SkyrimNet checked at medium risk: its action judge chose "none" over it nearly every time (0.22 to 0.28 against 0.76),
even when the NPC answered "I'll do it", and pictures could not be asked for at all. With SkyrimNet before plugin API 22
the old registration is still used.
A whisper to an NPC gets an answer from that NPC a little later. Whispers you asked for always show, even with **See
NPCs whisper to each other** off.

**Meme pictures (needs [Phantasm](https://www.nexusmods.com/skyrimspecialedition/mods/197470)).** People of the
channel who come near you get meme pictures taken of themselves: up to 12 each (**Pictures each**), picked at random
from a catalog of 138 (`SKSE/Plugins/SNChatbox/memes.json`: a pose from their own idles, an expression, a light,
a close-up or the whole figure, a camera swing and how close, and what it shows; since 1.11.0 also intense ones: rage,
horror, disbelief and ugly-crying filling the frame, side-eye and judging in profile, a maniac grin in firelight, a
thousand-yard stare, and gestures such as come at me, a fist pump, hands up, a contemptuous slow clap, waving for
attention, a meltdown, arms flung to the sky and an accusing finger). Phantasm draws them in its own studio, one at a time, with no
effect on the NPC in the world; SNChatbox saves each as a JPEG under the page's folder (`Magelight/SNChatbox/pictures`,
with `index.json`; pictures from before 1.10.0 are copied over from the old `PrismaUI/views/SNChatbox/pictures` once) and writes down what it shows. From then on, in about 45% of turns (**Offered
in**; twice as often when a follower writes, and followers are offered all their pictures), a turn's writers are told
which of their pictures they could post, and one of them posts the one whose face and pose match the feeling of the
message, with a caption in the same tone (no cheerful picture under grim news), or none if nothing matches: `[Chat] [Nazeem]:` and the picture, caption in meme letters; click it to see it large. Since 1.12.0 a picture can come with a few words, shown to the right of it, as people post an image with a line (`[pic:id|caption] words` in the model's answer). They do
this from anywhere, far away included. Only poses an NPC can play are taken (found by words in their idles' names), a
picture is not posted twice by its owner within 40 lines, and the model sees a posted picture as what it shows.
**Take them all again** forgets every picture so they are taken anew (after new outfits, say). **Pictures of each NPC**
in the menu shows everyone with pictures: pick a name to see their pictures (hover one for its description, click it to
see it at full size), delete one, or have theirs taken again. The menu shows a PNG copy of each (`pictures/thumbs`, 320
px since 1.11.0, 160 before); pictures taken before 1.10.0 have none and show their JPEG, or "no preview". New memes in
the catalog go to NPCs who still have room; **Take them all again** gives everyone a fresh draw that includes them. Without Phantasm
nothing is taken, and pictures already saved are still posted. The catalog can be edited: ids, poses (words in idle
names, or `file:<animation path>`), expressions (neutral, happy, sad, angry, afraid, surprised, puzzled, disgusted),
lights (studio, daylight, hearth, torchlight, moonlight, here), `turn` (degrees the camera swings around them, up to
90 either way), `zoom` (1 to 3 steps closer; 3 fills the frame with the face), `face` and `needsFace`, and the
descriptions. `face` is for Phantasm 1.4.0's `face` hint: morphs of the face's FaceGen .tri on top of the expression,
as the game's MFG sliders would set them (`LookUp:1,BigAah:0.8,BrowUpLeft:1,BrowUpRight:1`; `mood:1` for the
expression at full strength), so brows rise, eyes roll up, squint or shut and the mouth opens; Phantasm 1.3.5 and older
ignore it and draw the expression alone. 21 memes use it, and five of them are their face (an eye roll, a battle
scream, a jaw on the floor, a wink, a long-suffering sigh: `needsFace`), taken only with Phantasm 1.4.0. Not possible
either way: a tongue out (no vanilla .tri has that morph) and finger signs (peace sign, horns, thumbs up: Skyrim has no
such animations; a pose or gesture pack's animation files can be named with `file:`).

**Eye pictures (1.13.0).** With **NPCs take pictures of what they see** on (the default), now and then while you roam
(at most one every **At most one every**, 5 minutes by default) a notable NPC of the channel near you (3 to 35 m away,
not fighting, not talking to you, no menu open) takes a picture of what is in front of their eyes, and keeps it: each
keeps their newest ones (**Kept per NPC**, 12), the oldest replaced when you are around them again. The picture is drawn
by the game itself from their eyes: for three frames the camera is put a hand's width in front of their head, looking
where they look (whom their head tracks, else their heading), with the HUD, the box and your first-person arms hidden,
and the third frame is kept (16:9 from the middle, at most 1280 px wide). No camera mode changes (no `tfc`). With **Hold
the screen while the camera is away** on (the default) none of those frames is shown, nor the two after, so the screen
just holds its last frame for about 80 ms; off, you see a flash of their view. SkyrimNet's vision row (**LLM row for
your pictures**) then describes it through `snchatbox_describe_eye`, told who took it, where and when, and who was in
front of them (people in their view and in their line of sight, left to right). Writers of a turn are offered up to three
of their newest eye pictures besides their meme pictures (`[pic:eye1]` is the latest), and the **message world chat**
action offers them too, so someone who was with you can post what they saw, from anywhere, later. They are kept as
`pictures/eye_<name>_<time>.jpg`, listed in `pictures/eyes.json`; **Delete the eye pictures** clears them. If the camera
does not follow three times in a row (another camera mod holding it), they wait half an hour.

**Undressed pictures (NSFW, 1.13.0).** With **NSFW (adult talk)** and **Undressed pictures (NSFW)** on, up to three of
each adult NPC's meme pictures (beyond **Pictures each**) are taken with one or two worn pieces off: the body piece
mostly, sometimes with what is under it (slots 49, 52, 54 and 56) or with the hands or feet, otherwise the hands, feet or
head. Phantasm draws the real actor, and armour meshes usually carry the body under them, so the pieces are really taken
off: only while the NPC is out of your sight (in your view and in line of sight again, they go back on at once and that
picture is dropped), for a few seconds, then put back on with the same enchantment and tempering. Phantasm's view is
frozen around each change, as it wants for outfit changes. Their equip events in that window are stopped by a sink placed
first in the game's event source, so SkyrimNet writes no "unequipped" event into anyone's history and outfit mods do not
react. A journal (`Data/SKSE/Plugins/SNChatbox/redress.json`) puts the pieces back if a load or a crash comes in
between. Children never, and the pictures are only offered and posted while NSFW is on. Their description says what is
off ("Serana has Vampire Armor off").

**Selfies (1.14.0).** With **NPCs take selfies** on (the default), now and then (**At most one every**, 8 minutes) a free
NPC of the channel near you takes a selfie and keeps it (**Kept per NPC**, 8; `[pic:selfie1]` is the latest). Free means
standing and idle: not walking, sitting, on a horse, swimming, fighting, holding a weapon, talking to you or in a scene's
animation, and no child. First they strike the pose:

- With **EnaPoser** (Nexus 123007) installed and **EnaPoser's selfie poses** on, one of its phone selfies (ObjPose 58, 59
  or 94), played by its animation event as Poser Hotkeys does; its phone is swapped for the resonance slate.
- Otherwise the plugin snaps the pose itself for the frames that are drawn: the right arm reaches for the lens (two-bone
  IK on the NPC's own skeleton, so any body or race fits), and with **Hand gestures** the other hand makes a V-sign, a
  thumbs-up or a wave (finger bones bent toward the palm), or stays as it is. No animation file is used.

With **Faces** on, a face goes on: one from a Poser Hotkeys Plus face pack you have (`SKSE/Plugins/PoserHotKeys/FaceData`,
such as **Nuance**, Nexus 101948: its smile, grin, wink, smug, pouty, puckered and the like are picked), else SNChatbox's
own six. Faces are set the way MFG and Photo Mode set them and cleared after; the pack's own eye directions are replaced
by a look toward the lens. The head turns to the lens; then the camera goes to the lens (at the slate held up, or at arm's
length in front of the face, a little above and to the right), looking back at them, the same way as an eye picture, and
the picture is kept upright (4:5). SkyrimNet's vision row describes it through `snchatbox_describe_selfie`, told who took
it, where, when, the face and gesture, and who else is in view. **Undressed selfies (NSFW)**: with NSFW on, an adult NPC
out of your sight may take one with a piece or two off (the same undressing as the undressed pictures, put back right
after; in sight, the selfie is given up). Kept as `pictures/selfie_<name>_<time>.jpg` in `pictures/eyes.json`; **Delete
the selfies** clears them.

**The resonance slate (1.14.0).** The device the world chat runs on, a Dwemer slate with a glowing glass face. Nobody
carries it as an item: with **NPCs hold the slate while they write and read** on (the default), an NPC near you (within
**Within**, 2000 units) who writes a post takes it out a few seconds before the post appears and puts it away after, and
NPCs named in a post (and now and then someone else near) read it on theirs. Only free NPCs (as for selfies), two at a
time, each at most once a minute. The pose is the game's standing book-reading idle with the slate in place of the book
(where the book's middle is, its screen to the face, its size); with EnaPoser and **EnaPoser's phone poses for writing**
on, its standing phone poses instead. If no prop shows within a second and a half, the slate goes in the right hand. With
**Typing sounds**, soft taps play at the NPC while they write and a short chime when the post goes out. SkyrimNet sees
no equip events: the slate is only drawn. The mesh, textures and sounds are SNChatbox's own (made by the scripts in
`tools/slate`). With EnaPoser and **Use EnaPoser's smartphone instead of the slate**, its smartphone is the device
instead: NPCs write and read in its phone poses, and its selfie and photo poses keep their phone. With EnaPoser and **Hold up the slate first (EnaPoser)**, a free NPC taking an eye picture holds up the
slate in one of its photo poses first, and the picture is taken from it.

**Photo Mode (1.14.0).** With powerofthree's **Photo Mode** (Nexus 91701) and **Your Photo Mode photos go to World chat**
on, when you close Photo Mode your newest photo from it (its `Photos` folder in `Documents\My Games\Skyrim Special
Edition`, or the game's screenshot folder) is put in World chat's picture slot and described; open the box, add words
and post it as with the picture button. Nothing of Photo Mode is called; only its photos are read.

**NPCs recall the world chat in a talk (1.13.0).** With **NPCs recall the world chat in a talk** on (the default), the
character bio of whoever is speaking in a SkyrimNet talk gets a part, `character_bio/7150_snchatbox_world_recall`, from
SNChatbox's decorator `snchatbox_world_recall`: what they wrote in World themselves (their last 50 posts are kept with the
save; **Their own posts**, 20 by default, go in, each with when it was and its chat type), what was written to or about
them lately, your whispers with them, and the channel's latest lines (**The channel's latest**, 15), which everyone with
a resonator reads. So whoever asked for help in World knows it when you come to them: in 1.12.0 an NPC who had posted
"women are being snatched, come to Bee and Barb" did not know it when asked there, as SNChatbox only stored a memory of
mixed lines that SkyrimNet did not pick. Their own thoughts get a shorter version. Saves from before 1.13.0 start from
what the log still holds.

**Posts come up in talk.** Now and then (**Posts come up in talk**, 20% by default, at most one in 90 seconds) a post
by you or by someone beside you is brought up out loud in ordinary SkyrimNet dialogue: the one who posted mentions it
to those around, or a follower or someone close by points out they saw it on their resonator; for your posts, one of
them brings it up with you. Needs SkyrimNet's plugin API 20 (SkyrimNet 1.5.0); 0% turns it off.

**Name colours.** Each name keeps one colour for good: the first time a name is seen its colour is chosen and saved in
`SKSE/Plugins/SNChatbox/people.json`, and the box uses it everywhere (the name, @mentions, the name menu), in every
save and every version. Edit a `color` there to give someone another.

**Badges.** Like a Discord server tag beside a name, members of a guild, a court or an order carry its badge: an emblem
(the order's sigil on a shaded plate in its colour: a roundel for guilds, a shield for holds and armies, a lozenge for the
great families, a hexagon for orders, a sunburst for the gods) and a short tag, in a glowing frame of its colour (COMP
the Companions, CoW the College of Winterhold, TG the Thieves Guild, DB the Dark Brotherhood, BARD the Bards College,
LGN the Legion, SONS the Stormcloaks, THLM the Thalmor, DAWN the Dawnguard, VOLK the Volkihar, GREY the Greybeards, BLDS
the Blades, FRSW the Forsworn, VIGL the Vigilants, SLVH the Silver Hand, EEC, the Silver-Blood, Black-Briar, Battle-Born
and Gray-Mane families, the Skaal, Telvanni, Redoran, the Psijics, the Orc strongholds, each hold's court, and the
Princes and the Nine). They come from the NPC's factions, their role (a jarl's court) and a list of the notable members.
In the lore, each order tunes its sigil into its members' resonators, so a badge cannot be claimed, only given. The
Thieves Guild and the Dark Brotherhood show theirs only to fellow members: you see them once you are one. Yours come from
the factions you are in (up to three; the first shows). Hover a badge for its name; Who Is names it. Switch: **Badges**.

**Flare.** Ten tiers, each with a title, set apart the way Discord's Nitro display name styles are: by an effect, not
by the name's colour (that stays the person's own). Each tier has its own mark before the name, evolving like the Nitro
badge, its own effect on the letters, and from Aetherium on a nameplate behind the name; the higher, the livelier. The
lore: the Dwemer lattice under Skyrim tunes itself to the voices it carries, so each time a name is spoken in the hum or
a deed is told of it, it resonates a little more and the name burns brighter in every resonator.

| Tier | Title | Score | Mark | Effect | Who starts there |
| --- | --- | --- | --- | --- | --- |
| 1 | Kindled | 20 | an ember | a warm under-glow | |
| 2 | Burnished | 50 | a bronze disc | a bronze toon edge | notable townsfolk talked about |
| 3 | Resonant | 100 | a tuning fork | silver neon, pulsing; the Dwemer glyphs wake | guild members of note |
| 4 | Harmonic | 180 | twin rings | embossed gold | courts, guild masters, the great families' heads |
| 5 | Crowned | 300 | a crown | gold neon, spaced letters | jarls, generals, the King in Rags |
| 6 | Aetherium | 480 | an Aetherium crystal | cyan neon on an Aetherium nameplate | Ulfric, Elisif, Tullius, Elenwen, Serana |
| 7 | Heartsung | 750 | a heart-gem | an ember heartbeat on an ember nameplate | the Emperor, Paarthurnax, Miraak, Ysgramor, Harkon, the Night Mother |
| 8 | Mythic | 1100 | a star-gem | a violet-gold glow on a starry nameplate, small capitals (the mortal limit) | demigods: Alduin, Tsun, Barbas |
| 9 | Ascendant | 1600 | a winged sun | a white-gold aura on a nameplate of moving rays | the Divines and the Princes |
| 10 | Et'Ada | 2200 | a prismatic star at each side | a prism aura on a moving prism nameplate | Akatosh, Hermaeus Mora, Molag Bal, Mehrunes Dagon, Sheogorath |

**Effect choices.** Each tier offers its own effects, as Discord lets you pick one: two plain styles up to Harmonic,
three moving ones from Crowned on, fancier the higher. NPCs get one of their tier's at random, kept for good with their
colour in `people.json`; you pick yours in the menu's **Flare** section (**Your effect**). Only the last 40 lines move.

| Tier | Choices |
| --- | --- |
| 1 Kindled | Ember glow, Candle glow |
| 2 Burnished | Bronze edge, Copper glow |
| 3 Resonant | Silver neon, Frost neon |
| 4 Harmonic | Gilded, Twin tone |
| 5 Crowned | Gleam (a shine sweeps the name), Glint (a star flashes at its corner), Sparks |
| 6 Aetherium | Aether shine, Static (small cyan arcs), Crystal motes (drifting Aetherium dust) |
| 7 Heartsung | Heartbeat, Embers (sparks rising), Wildfire (embers and flickering flame) |
| 8 Mythic | Starfall (twinkling stars and a falling star), Violet storm (lightning arcs), Comet (a spark circling the name) |
| 9 Ascendant | Radiance (shine and glint), Golden storm (lightning and flashes), Halo (a halo above the name and a shine) |
| 10 Et'Ada | Prism (shine and sparks), Tempest (lightning all round, flashes and a quick shine), Cosmos (stars and two comets) |

**Blue broadcasts take a flare.** An ad from a merchant, trainer, service or quest giver rings out in the announcement
blue only if its writer's flare is at least **Blue broadcasts from flare** (2, Burnished, by default; 0 makes every ad
blue); below it the same post goes out as an ordinary [Trade] or [LFM] line. In the lore, a resonator must burn at
least Burnished to ring the hum's broadcast tone. Network news is not affected. Each ad adds to its writer's renown,
so a merchant who keeps advertising earns the blue in time.

A score is renown plus standing (the score of the tier one starts at; yours is twice your level). Renown never comes
from posting alone: it comes from reactions, hype and deeds (below), the same for you as for everyone, so you climb no
faster than the NPCs. Mortals stop at Mythic; the gods keep theirs.

**Reactions.** Like Discord, World posts carry emoji reactions under them, stacked with counts, and hype boosts. Since
1.13.0 the reaction is an emoji: 👍 ❤️ 😂 🔥 🫡 👏 count as likes (**resonance**, +1 renown to the writer), 👎 😡 🤡 🧢 as
dislikes (**dissonance**, -1), and 😮 😢 🤔 as neither (no renown either way). Each person gives one reaction to a post.
Hover a post with the box open and click the face at its right to react, or click a reaction under a post to give the
same (a second click on yours takes it back); hover a reaction to see who gave it. Yours are outlined in gold. The people of the channel react too: every few minutes
(**People react every**, sooner after you post) a short model turn (`snchatbox_world_reactions` on SkyrimNet's Prompts
page) reads the posts written since its last look (with a few before them, for context only) and a dozen people of the
channel (those the posts name first, then the writers, your party, others at random, now and then a god) and says who
likes, loves or dislikes which, each with a short reason from who they are, and with which emoji (😂 for funny, 🔥
impressive, 🫡 respect, 👏 well done, ❤️ a love, 😡 angry, 🤡 ridiculous, 🧢 a lie, 😮 😢 🤔 for a post that strikes
them without being good or bad for them). Agreeing with a post is never a reason to dislike it, and a warning about a
danger is not disliked for the danger. Most posts get nothing: greetings, small
talk, routine trade and ordinary news stay at zero; a like needs a post to be funny, useful, kind, brave or good for that
reader's side, and a dislike needs a concrete cause (it insults or threatens them or their people, faith, guild or hold,
is cruel, lies, undercuts their trade, or is spam), never just dullness. A reader reacts to two posts at most, about one
post in two or three gets anything, and a post is judged once (before 1.12.0 the last ten posts were shown again every
pass, so ordinary posts kept collecting reactions, all landing at once). The reactions come in one by one over the next
minutes. Nobody reacts to their own post. Switch: **Likes, dislikes and hype**.

**Hype.** Each day (in game) everyone is lent hype to boost posts with, more for a brighter flare: 50 without a flare,
then 100, 150, 200, 300, 400, 500, 650, 800, 1000 and 1200 at Et'Ada. Unspent hype does not carry over. Ten hype make
one renown for the post's writer. The boosts, plainest to flashiest, each with its own symbol and an effect that grows
with it: **Spark** 10 hype (+1), **Ember** 20 (+2, flickers), **Soul Gem** 50 (+5, glints), **Tonal Bolt** 100 (+10,
crackles), **Aetherium Star** 200 (+20, shines), **Thu'um** 500 (+50, a shout ring). Boosts stack under the post like
reactions. Someone who loves a post (rarer than a like: a post they would shout about) usually boosts it from their own
hype, and a plain like does now and then on a post many already like; at most one boost a day each (switch **They hype
posts they like**). Your hype left today is in the picker and the menu.

**Deeds.** What you, your followers and the channel's people do near you is told as Network news, with the renown it
earned, and reactions to that news credit whom it is about: notable foes slain, gathered for a minute into one piece of
news per person ("Lydia slew a frost troll and a giant in Bleak Falls Barrow (+10 renown)": a troll 4, a frost troll 5, a
giant 6, a dragon priest 12, a centurion 8, a bandit chief 3, a named enemy 5...; dragons are not foes here, they are
the Dragonborn's), quests finished (+5 for you, +3 each for the party with you), places cleared (+3, +2 each), and your
dragon souls (+4). Switch: **Deeds earn renown**. When a flare rises the Network says so in yellow ("Lydia's resonator now burns Burnished (flare
2).", at most one in 90 seconds, switch **Say when a flare rises**). Renown is kept with each save. The prompt tells
the model whose flare burns and who may send the ten Dwemer glyphs (the plugin takes them out of anyone else's message),
and the lore entry explains it all. Your glyphs are in the emoji picker's **Flare** tab, locked until your flare is
Resonant. In the menu, the **Flare** section shows your tier, a bar to the next, the ladder and the most renowned, and the
list under **Who is in it** has each NPC's flare and badge (sortable, searchable). Switch: **Flare**.

**Not the centre of the channel.** People bring you up only to answer a post of yours or over something you took part
in that they heard of (news of your deeds, a finished quest). Only your followers and those close by know where you are;
the rest are told they don't. A message that still names or @'s you in a turn that has nothing to do with you is left
out (logged as "brings you up for no reason"), unless a follower wrote it. Quests you take up or move on are not told to
the channel.

**Your panel.** On the General and World tabs a narrow panel sits at one end of the chat window, beside the text and
never over it, open or closed: your avatar in a ring of your tier's colour, your name with your flare's mark and effect,
your tier and a bar to the next, then what your posts got (likes, dislikes and hype, today and in all), your renown, your
hype left today and your badges. It updates as reactions come in. Switches: **Your panel in the chat window** (on by
default) and **Panel side** (right or left).

**Cards on names.** With the box open, rest the pointer on a name in World for a moment and a card shows that person:
their avatar, their name in their flare, title and role, badge, tier, renown, and the likes, dislikes and hype their
posts got today and in all.

**Avatars.** With [Phantasm](https://www.nexusmods.com/skyrimspecialedition/mods/197470), SNChatbox takes a portrait of
you and of each of the channel's people who comes near you, once (head and shoulders on a transparent ground, taken
between meme pictures and only out of combat), and keeps it in `Magelight/SNChatbox/avatars`. Without one, the avatar is
a monogram in the person's colour. **Take the avatars again** retakes them (after a new haircut, say). Switch:
**Avatars (Phantasm)**.

**Followers see your world chat.** Your followers see what you write in the world chat and what is written to you:
your posts and whispers, the answers to a post of yours, posts that name you, whispers to you and news about you. A
moment's exchange is gathered into one SkyrimNet event of World chat's own type (**World chat seen** on SkyrimNet's
Events page) in their recent events and yours only, so they know about it when you talk to them, and they may comment on
it on their own as with any event (turn that down on that Events row). Switch: **Followers see your world chat**. Needs
SkyrimNet's plugin API 18 for its own event type; older ones get a plain event with the same audience.

**Emojis where they belong.** Models hang one or two emojis on the end of most messages however they are told. The
plugin takes the model's emoji as a hint of which one and places it: about one message in three keeps one; an emoji of
a thing goes right after the sentence or the word that names it ("WTS Block training 🛡️ 500 gold", "I'll pay a premium
💰 for ebony"), and one the message never names is left out; a face or a gesture goes before the message (after the
@name) or after the sentence it reacts to, and at the end only now and then, never at the end of two posts in a row. Two
different emojis become one; three of the same laugh stay once a turn. A short message ("lmao 💀") keeps its emoji where
it is. News and Network lines have none.

**The name menu.** Right-click a name for Whisper, Who Is (their role, group, badge and flare), Mention (`@Name ` into your line)
and Ignore or Unignore. Shift+click a name to whisper them. Ignoring takes them out of the channel ("Name is now being ignored.") and puts
them on the Taken out or ignored list in the in-game menu.

**Who is in it.** By default:
- jarls and their courts (stewards, housecarls, court wizards, the great families)
- guilds and factions: their leaders and members (Companions, College of Winterhold, Thieves Guild, Dark Brotherhood,
  Bards College, Legion, Stormcloaks, Thalmor, Greybeards, Blades, Dawnguard, Volkihar, Silver Hand, Raven Rock)
- notable townsfolk: housecarls, the great families' kin, smiths, innkeepers, bards and the people Skyrim's stories
  keep coming back to (Lydia, Nazeem, Ysolda, Belethor, Mjoll, Erandur, Uthgerd, Viola Giordano and many more)
- the main quest, DLC and legends (Alduin, Paarthurnax, Odahviing, Miraak, Harkon, Valerica, Serana, Neloth, Frea, the
  heroes of Sovngarde, Lucien Lachance, the Night Mother, M'aiq, a few named dragons and others)
- all seventeen Daedric Princes and the Nine Divines (they post rarely)
- your followers while they follow you
- the last 40 unique NPCs you have talked to through SkyrimNet
- the merchants, trainers and services of the hold you are in (or of all Skyrim, or none): they change as you travel
- the quest givers of the hold you are in, while their quest is not begun (SkyrimNet's quest leads)

That is a few hundred people. Whoever dies leaves the channel. Each group can be switched off, anyone can be taken out
and restored, and anyone can be added: the NPC under your crosshair, or any name, even someone who is not in the game.
The in-game menu lists the whole roster in a table on the page (it scrolls with the menu) with a search box, filters by group and by status (in the channel, taken
out or ignored, dead) and sorting by any column (click its header).

The model gets the people with their roles. A big channel is listed by a sample ("People named in a prompt", 80),
the same for a quarter of an hour so a server's prompt cache keeps it; whoever is part of the talk (recent speakers,
followers, anyone named or whispered) is always named too, and anyone in the channel may write. For the people being
written to or about, it also gets their SkyrimNet speech style.

**When they talk.** A turn is one LLM call through SkyrimNet that writes up to "Messages at a time" lines, posted a few
seconds apart as people type. A turn starts:
- when you write: whoever is addressed answers
- when SkyrimNet reports something: a quest starts, moves on or ends, a notable person dies, you absorb a dragon soul.
  At most once per cooldown; what happens in between is talked about together
- on its own, about every few minutes (it waits while the game is paused)
- as a follow-up that keeps a conversation going, less likely each time

**How they write.** **WoW chat speak** (lol, gg, glhf, nm, brb, wts, lfg, noob, typos, caps, and gamer slang: poggers,
sadge, copium, kekw, monkaS, skill issue, git gud...), **Brainrot** (skibidi, rizz, gigachad, sigma, no cap, fr fr,
aura, cooked, rent free...), both together, or neither for plain words. Slang is for emphasis: most messages carry one
slang word or none, nobody ends every line with the same tag, and the stiff and proud use little. **Emojis** are for
emphasis too: one stands by the word or feeling it stresses, at the start, in the middle or after a punchline, and most
messages have none. Two messages in a row never both end with emojis (the box takes them off the second), and a pair of
different ones at the end keeps only the first. Ordinary ones plus 32 Skyrim emojis the box draws itself: `:sweetroll:` `:cheese:` `:fusrodah:` `:dragon:` `:skooma:`
`:septim:` `:arrowknee:` `:mudcrab:` `:horker:` `:dwemer:` `:mead:` `:nordhelm:` `:elderscroll:` `:soulgem:`
`:daedra:` `:nirnroot:` `:chicken:` `:bucket:` `:cabbage:` `:lute:` `:crown:` `:wabbajack:` `:mammoth:` `:giant:`
`:draugr:` `:wolf:` `:fang:` `:moons:` `:potion:` `:lockpick:` `:sword:` `:bow:`. **Text faces**: `¯\_(ツ)_/¯`,
`(╯°□°)╯︵ ┻━┻`, `( ͡° ͜ʖ ͡°)`, `ಠ_ಠ`, `(づ｡◕‿‿◕｡)づ`, `o7` and other kaomoji, now and then. SkyrimNet's universal
translator rewrites one NPC's spoken line at a time and offers no call to other plugins, so World chat has the model
write in the chosen style directly, in the same call that writes the messages.

**Pacing.** No turn's messages come all at once, and none at a fixed beat: they come at random intervals that add up
to the time until the next turn of their kind. An idle turn's posts, separate topics from different people, are spread
that way over the conversation timer (about 5 minutes), and nothing waits for them. Answers (to you, to a subject, or
to someone called out by @name) have their own timer, **Answers come over** (45 seconds; 0 = as soon as written),
whatever the topic timer says: one answer turn's messages are spread over it, the first soon when it answers you, and
more answers may follow after it. Each new topic has its chance of being answered (the "Conversations go on" chance;
news and a Prince's word 70%; calling someone out 80%), and an answer can lead to more, less likely each time. Your own
message never waits for answers still being posted. While the game is paused, the waiting posts wait too. Changing one
of the timers in the menu never makes the next one come later than it already would.

**Who is with you.** Each turn is told who travels with you (your followers, with the role they are known by) and the
named people close by. Followers write as companions on the road with you and with each other, not as strangers far
apart.

**Who writes each turn.** Left to itself the model keeps the same few people talking (the busiest of the last lines, or
the famous names with their catchphrases), so SNChatbox picks the writers of each turn (as many as the line limit):
whoever your line or the event names, or whoever the last line addresses (else one of the last writers, to answer it),
then people who have not written in the last 12 lines, from the whole channel, the Princes and the Divines seldom. The
prompt names them and nobody else writes; their SkyrimNet speech styles go with it. Whispers and ads are unchanged.

**No repeats.** The chat history goes to the model numbered, as already posted, with who has talked most lately, and
the prompt asks for something new in every message and for subjects to be let go after a few exchanges (after two
follow-ups in a row, someone starts something new). Famous lines (the Cloud District, an arrow to the knee) are kept
rare, and no slang word comes twice in one answer. The plugin also drops any message that repeats one of the last
80, word for word or nearly (most of the same words: 60% from the same person, 75% from anyone), before it is posted.

**Special characters.** Names, places and items from the game are converted to UTF-8 when the game has them in its
own 8-bit encoding (Windows-1252), so apostrophes, accents and umlauts show as they should (Arcadia's Cauldron, not Arcadia�s Cauldron).

**The network in the world.**
- **They remember the chat**: each conversation (after a minute of quiet, or 12 lines) becomes a SkyrimNet memory for
  those who wrote in it and for your followers, and each whisper a memory for the one you whispered, so they can bring
  it up face to face.
- **Everyone knows the network exists**: a short SkyrimNet world knowledge entry (always in every NPC's prompt, about
  60 tokens) tells them that Skyrim has a world chat everyone knows and anyone can join. Copies left by earlier
  versions are removed.
- **With a lore reason for it**: the Dwemer machinery beneath Skyrim never stopped when the Dwemer vanished.
  Blackreach and the tonal works between the old Dwemer cities still hum, and Dwemer resonators, small brass devices
  found in the ruins, send words through that hum to every other resonator, or to a single one for a whisper.
  Resonators are common now, copied by smiths and sold by merchants, so anyone can join; scholars like Calcelmo and
  the College study them without fully understanding them.
  It is already there in a new game: nothing has to be found or done first. Told to those in the chat in every turn;
  for other NPCs it is a world knowledge entry that comes up when a talk touches on it (not in every prompt).
  (Resonators and the hum are this mod's invention, built from Skyrim's Dwemer lore.)

The world knowledge entries are named "SNChatbox: World chat" and "SNChatbox: World chat lore" and are removed when
switched off.

**Settings** are in SKSE Menu Framework's menu under **SNChatbox > World chat**, or in the file:

| Key in SNChatbox_Settings.json | Default | Meaning |
|---|---|---|
| `worldChat` | true | World chat on or off |
| `wcAmbientMinutes` | 5 | About how often new topics start on their own (0 = never); their messages come at random moments over that time |
| `wcReplyCooldown` | 45 | Seconds one answer turn's messages are spread over at random, before more answers may come; apart from the topic timer (0 = as soon as written) |
| `wcReplyToPlayer` | true | Answer you when you write in World |
| `wcReactToEvents` | true | Talk about what happens (the three below) |
| `wcEventQuests`, `wcEventDragonSouls` | true | Quests you finish (without deeds); dragon souls you absorb |
| `wcEventDeaths` | false | Deaths: Hardcore announcement and talk (spoilers); off: "X left the channel." only |
| `wcNews`, `wcNewsMinutes` | true, 8 | Network news about people in the channel, about every so many minutes |
| `wcDivineComments`, `wcDivineMinutes` | true, 15 | A Prince or a Divine speaks of a mortal, about every so many minutes |
| `wcNpcWhispers`, `wcNpcWhispersBetween`, `wcNpcWhisperMinutes` | true, false, 6 | NPCs whisper to you; NPCs whisper to each other (shown faded); about every so many minutes |
| `wcEventCooldown` | 2 | Minutes between event turns (0.5 to 15) |
| `wcMomentum` | 40 | Chance in % that a conversation goes on after a turn, lower each time |
| `wcMaxLines` | 3 | Messages one turn writes at most (1 to 6) |
| `wcAds` | true | Ads and requests in World |
| `wcAdMinutes` | 6 | About how often one is posted (0 = never) |
| `wcAdsTrade`, `wcAdsServices`, `wcAdsQuests` | true | Merchants and trainers; services; quest givers |
| `wcWow`, `wcBrainrot`, `wcEmoji`, `wcAscii`, `wcHashtags` | true, false, true, true, true | How they write (`wcAscii`: text faces) |
| `wcNsfw` | false | **NSFW (adult talk)**: swearing, crude words, dirty jokes and adult subjects in World chat; off, they keep to Skyrim's mild curses. While it is on, children leave the channel |
| `wcTitles` | true | A title in front of a name in World: Jarl Balgruuf the Greater |
| `wcPictures`, `wcPictureCount`, `wcPictureChance` | true, 12, 45 | Meme pictures (with Phantasm); pictures each NPC gets; % of turns whose writers are offered theirs |
| `wcBadges`, `wcFlare`, `wcFlareNotices` | true | Badges beside names; flare tiers; a Network line when a flare rises |
| `wcAdFlare` | 1 | The flare an ad needs to go out as a blue broadcast (0 = every ad) |
| `wcFlareFx` | 1 | Your flare's effect: the 1st, 2nd or 3rd your tier offers |
| `wcReactions`, `wcReactMinutes` | true, 3 | Likes, dislikes and hype on World posts; how often the channel's people react (minutes) |
| `wcNpcHype` | true | People of the channel boost posts they like from their day's hype |
| `wcDeeds` | true | Deeds (foes slain, quests finished, places cleared, dragon souls) earn renown, told as news |
| `wcPanel`, `wcPanelSide` | true, "right" | Your panel at one end of the chat window; which end (right or left) |
| `wcAvatars` | true | Avatars: a Phantasm portrait of you and of the channel's people near you |
| `wcTalkChance` | 20 | % of posts by you or someone beside you that come up out loud in talk (0 = never) |
| `wcFollowersSee` | true | Followers see your world chat (your posts and whispers, and what is written to you) as a SkyrimNet event |
| `wcRemember`, `wcAware`, `wcLore` | true | Memories, world knowledge, the lore reason |
| `wcCourts`, `wcFactions`, `wcNotables`, `wcLegends`, `wcDivines`, `wcFollowers`, `wcMet`, `wcQuestGivers` | true | Who is in it |
| `wcLocals` | 1 | Merchants, trainers and services in the channel: 0 none, 1 of your hold, 2 all of Skyrim |
| `wcPromptRoster` | 80 | Most people named in one prompt (20 to 400) |
| `wcAdded`, `wcRemoved` | [] | Names you added or took out |
| `wcVariant` | "" | Another SkyrimNet LLM row for World chat (empty = its own, `snchatbox_world_chat`) |
| `wcVisionRow` | "vision" | The SkyrimNet LLM row that describes your pictures (the picture button) and the NPCs' eye pictures; it needs a model that sees images |
| `wcRecall`, `wcRecallOwn`, `wcRecallChannel` | true, 20, 15 | NPCs recall the world chat in a talk: how many of their own last posts (up to 50 kept) and of the channel's latest lines |
| `wcEyes`, `wcEyesMinutes`, `wcEyesCount`, `wcEyesHold` | true, 5, 12, true | Eye pictures: on, at most one every so many minutes, kept per NPC, the screen held while the camera is at their eyes |
| `wcNsfwPictures` | true | With `wcNsfw` on: up to three undressed pictures per adult NPC |
| `wcEyesPoses` | true | With EnaPoser: a free NPC holds up the slate in a photo pose for an eye picture |
| `wcSelfies`, `wcSelfiesMinutes`, `wcSelfiesCount` | true, 8, 8 | Selfies: on, at most one every so many minutes, kept per NPC |
| `wcSelfiePoses`, `wcSelfieGestures`, `wcSelfieFaces` | true, true, true | EnaPoser's selfie poses (else the snapped pose), the free hand's gesture, a face |
| `wcNsfwSelfies` | true | With `wcNsfw` on: some selfies with a piece of clothing off (adults, out of your sight) |
| `wcSlate`, `wcSlateSound`, `wcSlateRange`, `wcSlatePoses` | true, true, 2000, false | The resonance slate while NPCs write and read: on, typing sounds, how far from you, EnaPoser's phone poses instead of the reading pose |
| `wcDevicePhone` | false | With EnaPoser: its smartphone is the device instead of the Dwemer slate (its phone poses for writing and reading, its phone kept in selfies) |
| `wcPhotoMode` | true | Photo Mode's newest photo goes to World chat's picture slot when it closes |

The chat, recent events, the NPCs you have met and who has died are kept in your save (SKSE co-save).

**Its own LLM row.** World chat has its own row on SkyrimNet's **AI > LLMs** page, `snchatbox_world_chat`, so it can
run on its own model and provider with its own temperature, token limit, timeout and other settings, apart from NPC
dialogue. Until you change the row it uses SkyrimNet's base model; set it there. A short, warm setup suits it:
temperature around 0.9 to 1.1 (at 0 the chat repeats itself), no reasoning. Each request is a
system message that changes only with the settings and who is in the channel (so a local server's prompt cache keeps
it) and a user message with what changes every turn. To send World chat on another row instead, type that row's name
in SKSE Menu Framework > SNChatbox > World chat > Advanced. A SkyrimNet that does not know the row uses its default
config.

**Editing the prompt.** The prompt is in parts, each its own file, so each can be edited and restored on its own: on
SkyrimNet's **Prompts** page, open **submodules > snchatbox_world** and click a part to read or edit it. Deleting your
edit restores the default. The parts are 0100 intro, 0200 network (the lore), 0300 people, 0400 rules, 0500 chat
types, 0600 language (WoW, brainrot, using slang), 0700 emojis and text faces, 0800 output (the system message), and
1100 speech styles, 1200 scene, 1300 channel (the history), 1400 task (the user message). SkyrimNet's
**Settings > Plugins > SNChatbox** page only holds single-line values, so it has no fields; it points here.

**Needs** SkyrimNet with plugin API 8 or later (1.4.2 has it). The prompt is a SkyrimNet plugin bundle in this mod,
`SKSE/Plugins/SkyrimNet/external/community.snchatbox/` (template `prompts/snchatbox_world_chat.prompt` with its parts
in `prompts/submodules/snchatbox_world/`, LLM row `settings/SNChatbox.yaml`).

**Limits.** Roles are fixed: a jarl replaced in the civil war keeps the title until you take them out. The Princes and
Divines are names only, with no actor behind them. Every turn is an LLM call, so the interval and the follow-up chance
set how much World chat costs.

## Colours

By default every line takes the colour of its World of Warcraft chat type, name and text alike, as WoW's chat frame
shows them. **Colours** on the gear page switches back to SkyrimNet's colours (**SkyrimNet**).

| Line | WoW chat type | Colour |
|---|---|---|
| NPC speaking, game dialogue, overheard lines | NPC say | light yellow `#FFFF9F` |
| You | say | white `#FFFFFF` |
| Narration | emote | orange `#FF8040` |
| Thoughts | NPC whisper | light pink `#FFB5EB` |
| Notifications, the box's own lines | system | yellow `#FFFF00` |
| Skill gains ("... increased to 34") | skill | blue `#5555FF` |
| Items added or removed | loot | green `#00AA00` |
| World chat | channel | peach `#FFC0C0` |
| Whispers | whisper | pink `#FF80FF` |
| Daedric Princes and the Divines | legendary | orange `#FF8000` |

Names in World chat and whispers keep their class colours in both.

## Emojis

World chat lines have their own emojis (see World chat above). Every other chat line starts with an emoji for its type: 🗣️ an NPC speaking, 💬 you, 🗨️ game dialogue, 💭 a thought, 📖 narration, 👂 an overheard line, 🔔 a notification, ⚙️ a message from the box itself. SkyrimNet's emotion tags in a line (`[emotion-contemplation]`, `[EMOTION_ANGER]`, `<|emotion:anger|>`) show as the emotion's emoji (🤔, 😠, ...), and its voice and sound tags (`[style-whispering]`, `[laughs]`, `[sighs]`) as 🤫, 😂, 😔 and so on. Hover an emoji for its name. Text in brackets that is not one of those tags (a name such as `[Bandit]`) stays as it is.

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

Magelight UI draws its pages over the finished game frame, so the game's own menus and ImGui windows
cannot be drawn over the box. With this on:

- Other mods' Magelight pages are drawn over the box (on Magelight its feed goes under other mods' HUD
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

- **Always:** which UI host was picked, the SkyrimNet API version, page loads, a one-time line when SkyrimNet events, game subtitles and notifications first arrive, and every warning and error (including page errors, and SkyrimNet refusing a line). World chat logs each turn (why it started, how many messages came back), memories and world knowledge it writes, and who left the channel.
- **With `"logLevel": "debug"`** (Log: Detailed in the in-game menu): every open-key press and why it did not open, each line sent and to whom (crosshair, last speaker or `@name`), SkyrimNet's answer to each call, every captured line, page console output, and World chat lines dropped from a reply (and why).

## Building

Push the repository to GitHub. The `Build` workflow compiles the DLL on Windows and uploads a ready-to-install MO2 folder as the `SNChatbox-mod` artifact. Locally you need Visual Studio 2022 or later with C++, CMake, Ninja and vcpkg:

```
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

`ports/commonlibsse-ng` is Magelight UI's pinned CommonLibSSE-NG port (MinLL/CommonLibVR, MIT). It supports the 1.7.x address library.

## Licences

MIT for this mod. Vendored headers: Magelight UI API (MIT, `include/magelight`), SkyrimNet plugin API (MIT, `include/skyrimnet`), SKSE Menu Framework API (MIT, `include/smf`), Phantasm API by Severause (MIT, `include/phantasm`), stb_image and stb_image_write by Sean Barrett (public domain or MIT, `include/stb`).

## Maintenance

`compat/` tracks every point where SN Chatbox depends on another mod (SkyrimNet, Magelight UI, Fertility
Mode Reloaded, Ultimate Immersion Toggle, SKSE Menu Framework), with labels (`SNC:...`) in the code. When one of them updates,
`compat/check.py` reports what changed and which files to revisit; see `compat/README.md`.
