A chat window for SkyrimNet that stays on screen. It shows SkyrimNet's lines, the game's own subtitles and corner notifications, and you can type to SkyrimNet from it. It also carries World chat: Skyrim's notable people talking in a World of Warcraft style world channel that you can join.

## Install

Drag `SNChatbox-v*.zip` into Mod Organizer 2 (or install it with any mod manager) and enable it. Disable the old **ChatBox** mod, since it also opens on Enter.

## Requirements

- SKSE and Address Library
- SkyrimNet (built against 1.5.0-rc1's plugin API and works with 1.4.2; World chat needs plugin API 8 or later, quest givers 19)
- Magelight UI 0.30.1 or later

## Use

- **Enter** opens the box for typing; Enter sends, and Enter on an empty line, Esc, or a click outside closes it
- Drag the title bar to move the box, and the bottom-right corner to resize it
- The gear icon opens the settings page inside the box: filters (NPC, You, Narration, Thoughts, Game, Ambient, Notices, System), text size, font, backdrop, timestamps and fading. The gear (now an X) goes back to the chat
- Text opacity and a text outline are set separately from the backdrop, so the text can stay solid over a nearly clear box. System and notice lines are no longer dimmed several times over
- The listener after the arrow on your lines is shown like any other name: same size and weight, in the NPC colour
- Game notifications are bright, upright and in the UI font, so they stay readable on their own; colours set by mods still show
- The text size setting changes only the chat lines; the title bar, input and settings keep their size and follow the screen resolution
- `@Name text` speaks to a nearby NPC (Tab completes the name), `!text` narrates, `/transform text` lets SkyrimNet rewrite your line
- `/1 text` writes in World chat as [Chat] (`/2` Trade, `/3` LFM, `/4` LFG, `/5` Defense, `/6` Guild), `/w Name text` whispers, `/r` answers the last whisper; `/1` to `/6` alone switch the box to World with that chat type and `/s` back to Say
- The camera beside the emoji button posts a picture of your game to World: aim, press Enter, cut a part out, post it with or without words (Ctrl on its own does the same)
- Click a picture in World to see it large and comment on it; rest the pointer on it to read what it shows
- React to World posts with emojis (👍 ❤️ 😂 🔥 🫡 👏 like, 👎 😡 🤡 🧢 dislike, 😮 😢 🤔 neither)

### New in 1.13.1: the whisper crash fixed

- **Whispering someone in World chat no longer crashes the game.** About two seconds after your whisper, when its turn started, the plugin read a field that only NPC whispers carry from your whisper's empty details, and the error ended the game (1.12.0 and 1.13.0). The whisper now gets its answer.
- **No error inside SNChatbox can end the game any more.** Every task on the game thread, every worker thread, the page's messages and the World chat action now catch an error and write it to SNChatbox.log instead. A World chat turn that fails this way frees the channel for the next one instead of blocking it.
- **The picture index is saved safely.** When Mod Organizer refuses to replace `pictures/index.json` ("Access is denied"), the plugin tries again, then writes the file in place, and logs the Windows error. On load, pictures whose file is gone are dropped from the index and taken again.
- **NPC whispers that are not remembered say why** in the log (no one of that exact name in SkyrimNet's actor search, no form id, or SkyrimNet refusing the memory). Names with a typographic apostrophe ("Dro’marash") now match.
- The World chat prompt's notes list every kind of turn and the details each one carries.

### New in 1.13.0: NPCs who remember what they posted, eye pictures, comments on pictures and emoji reactions

- **Fix: the camera button gave up almost at once.** Any menu opening while you aimed counted as Esc, and Phantasm opens an invisible menu (`PhantasmActorCarrier`) whenever SNChatbox takes an NPC's picture in the background: in the 1.12.0 log 11 of 14 aims were given up about 50 ms after the click. Now only a menu you would open yourself gives it up (one that pauses the game or shows the cursor, a dialogue, the console), and NPC pictures wait while you take yours
- **Ctrl** pressed and let go on its own with the box open starts the camera too (Ctrl+A, Ctrl+C and Ctrl+V still work)
- **NPCs remember the world chat in a talk.** When you talk to someone, SkyrimNet is told what they wrote in World themselves (their last 50 posts are kept with the save; 20 go in by default), what was written to or about them, your whispers with them, and the channel's latest 15 lines. In 1.12.0 an innkeeper posted "women are being snatched, come to Bee and Barb", and when you went there and asked, she had no idea: only a memory of mixed lines was stored, and SkyrimNet didn't pick it. Menu: **NPCs recall the world chat in a talk**, **Their own posts**, **The channel's latest**
- **Eye pictures**: now and then, while you roam, a notable NPC near you takes a picture of what is in front of their eyes and keeps it (12 each, the oldest replaced when you are around them again). The game draws three frames from their eyes (a hand's width in front of their head, looking where they look) with the HUD and the box hidden, and keeps the third; the screen holds its last frame meanwhile, so you only see an 80 ms hitch. SkyrimNet's vision row describes it, told who took it, where, when and who was in front of them. They post them in World (offered beside their meme pictures, `[pic:eye1]` the latest), and the **message world chat** action can post them ("post a picture of what you see"). Menu: **NPCs take pictures of what they see**, **At most one every** (5 minutes), **Kept per NPC**, **Hold the screen while the camera is away**
- **Comments on pictures**: click a picture in World to see it large with who posted it, what it shows, its reactions and a box to comment on it; Enter posts your comment to World with a little quote of the picture in front. NPCs comment on pictures too (`re #N` in front of a message comments on that line of the history the model reads), shown the same way
- **Hover a picture** in World to read what it shows
- **Emoji reactions**: 👍 ❤️ 😂 🔥 🫡 👏 count as likes, 👎 😡 🤡 🧢 as dislikes, 😮 😢 🤔 as neither. NPCs react with emojis too (❤️ is a love and may bring hype). Old likes and dislikes in saves show as 👍 and 👎
- **Undressed pictures (NSFW)**: with NSFW on, up to three of each adult NPC's pictures (beyond **Pictures each**) are taken with one or two worn pieces off: the body piece mostly, sometimes with what's under it, or the hands, feet or head. Phantasm draws the real actor, and armour usually carries the body inside it, so the pieces really come off, but only while the NPC is out of your sight (back in sight, they go back on at once and the picture is dropped), for a few seconds, then go back on with the same enchantment and tempering. SkyrimNet and outfit mods aren't told (their equip events are stopped for that moment), and a journal puts the pieces back after a crash or a load. Children never; posted only while NSFW is on. Menu: **Undressed pictures (NSFW)**
- **Picture descriptions read like the world**: your pictures and eye pictures are described as a real place, without "screenshot", "female character" or "adult-oriented mods" (all three appeared in 1.12.0's descriptions), and they are told where and when it was and who is in the picture by name
- **Fix (1.12.0): its one-time cleanup deleted good pictures.** It removed every picture under 20 KB, and a good whole-figure picture is often that small (56 went in one save; they are taken again). Coming from 1.11.0, only the zoomed whole-figure pictures that bug could spoil are removed now. Its first save also failed (the index was saved while still open: "Access is denied"); later saves were fine
- **Fix: a picture session kept going when Phantasm couldn't draw someone.** Drifa's twelve pictures each timed out (two minutes of work for one picture); two timeouts in a row end the session now
- **Fix: a World chat timeout blamed temperature 0.** In this session the server was busy (the row was at temperature 1); the warning now says so and how to raise the row's timeout
- **Fix: lines the model wrote as "[Chat] Chat: ..." were dropped** (four in one turn); they go to the turn's writers who haven't spoken yet
- **Reactions**: dislikes are held back a little more (agreeing with a post is no reason to dislike it, nor is a warning disliked for the danger it warns of)

### New in 1.12.0: the picture button, pictures with words, an NSFW switch and fairer reactions

- **Picture button**: a camera beside the emoji button posts a picture of your game to World. Click it, the box steps aside so the camera moves, aim and press Enter (the open key) to take the screen; the box opens over the frozen screen, where you drag to cut out a part, as with Windows' Snipping Tool (a click takes it all, Esc gives up). The picture waits by the input, pulsing while SkyrimNet describes it, then shows a green tick; type a few words or just press Enter to post it (Enter before the tick posts it as soon as it is ready). SkyrimNet writes the description itself, on its **vision** LLM row (the one OmniSight uses), through a new prompt, `snchatbox_describe_picture`, with the picture in an `[ image ]` block: no extra endpoint or key. People in World read the description, answer and react to it. Menu: **LLM row for your pictures** (`vision`)
- **Fix: followers still didn't message the world chat when asked.** SkyrimNet's action judge picked "none" over the old-style action nearly every time (0.22 to 0.28 against 0.76 in the log), even when the NPC said "I'll do it", and pictures couldn't be asked for at all. **Message world chat** is now a SkyrimNet Actions v2 action (`actions/messageworldchat.yaml`, category world, normal risk, no confidence threshold) carried out by SNChatbox's native handler, with `message`, `to` and `picture` slots; the picture is picked from that person's own meme pictures. Ask a follower to post a picture of themselves. Older SkyrimNet (before plugin API 22) keeps the old registration
- **Pictures with words**: a meme picture can now come with a line beside it, shown to the right of the picture, as people post an image with a few words. The caption stays on the picture in meme letters
- **Fix: meme pictures of a strange object instead of the NPC** (Agmaer's and others'). A zoom key panned the full-figure camera toward the upper part of the frame and the pan stayed, so some pictures showed a bit of wall or a prop. The zoom now stays centred. Pictures already taken that way (they are tiny files, under 20 KB) are deleted once on the first start and taken again
- **Fix: random whispers from people with nothing to do with you** (a Falkreath merchant, again and again). An NPC's own earlier whisper to you counted as "you whispered with them before", so whoever whispered once kept being picked. Only your own whispers count now; someone who only talked about you or whom you met is picked now and then, not every time
- **Fix: the menu's picture checker couldn't switch to another NPC.** The choice was reset right after the list closed
- **NSFW switch** (off by default): **NSFW (adult talk)** lets World chat swear, joke dirty and talk about adult subjects, each in their own way. While it is on, children leave the channel. Off, they keep to Skyrim's mild curses
- **Fairer likes, dislikes and hype.** Reactions came in waves and ordinary posts got liked and disliked for no reason: the reactions prompt asked every reader to react to a post or two, and the last ten posts were shown again every pass, so they kept collecting more. Now each pass judges only the posts written since the last one (a few earlier ones come along as context), most posts get nothing, a like needs a reason from who the reader is (funny, useful, kind, brave, good for their side), a dislike needs a concrete cause (an insult to them or their people, cruelty, a lie, undercutting their trade, spam), never just dullness, and each reaction comes with a short reason the log can show. A reader reacts to two posts at most, about one post in two or three gets anything, and the reactions come in one by one over the next minutes instead of all at once. Hype now follows a **love** (a rare, strong like) most of the time, and a plain like only now and then on a post many like
- **Emojis**: ❤️ and 🫡 first in the picker, more hearts (🤍 🤎 ❤️‍🔥 ❤️‍🩹 💖 💗 💞 💘 💝 ❣️), 🧂 for salty, 🧢 for cap, 🚩 🍿 ☕ 🗿 🫠 🥹 🥲 🤩 🤗 🤌 🫶 🤷 🤦 🙇 🫂 🤑 💸 📈 📉 and more; the World chat prompt knows a few of them too

### New in 1.11.0: reactions, hype, deeds, your panel and followers who see the chat

- **Fix: NPCs never messaged the world chat when asked.** The action was registered with a tag (`world_chat`), which SkyrimNet reads as one of its own tag groups; not finding it, it made the action ineligible for every actor (0 eligible on SkyrimNet's Actions page, "Tag 'world_chat' not found in ActionLibrary" in its log), so it never reached the dialogue model's list. It now has no tag. Ask Serana again
- **Reactions, as on Discord**: World posts carry likes (resonance, +1 renown to the writer), dislikes (dissonance, -1) and hype boosts under them, stacked with counts. Hover a post with the box open and click the face to react, or click a reaction to add yours; hover one to see who gave it. Every few minutes (sooner after you post) the people of the channel react too, through a short model turn (`snchatbox_world_reactions`) that reads the last posts and a dozen of them and says who likes or dislikes what, as each would
- **Hype**: each in-game day everyone is lent hype by their flare (50 without one, 100 at Kindled, up to 1200 at Et'Ada) to boost posts: Spark 10, Ember 20, Soul Gem 50, Tonal Bolt 100, Aetherium Star 200, Thu'um 500, each with its own symbol and an effect that grows with it. Ten hype make one renown for the writer. People boost posts they like, at most once a day each, more often the top posts
- **Renown no longer comes from posting**, being named, or news about you: only from reactions, hype and deeds, the same for you as for everyone. Your standing is now twice your level (it was four times), so you climb no faster than the NPCs
- **Deeds**: what you, your followers and the channel's people do near you is told as Network news with the renown it earned, and reactions to that news credit whom it is about: notable foes slain (a troll 4, a giant 6, a dragon priest 12, a bandit chief 3, a named enemy 5...; not dragons), quests finished (+5, +3 each for your party), places cleared (+3, +2 each), your dragon souls (+4). LLM-written news about someone credits them too
- **Lore**: the world knowledge now tells how the hum answers a voice: resonance, dissonance, hype and deeds make up renown
- **Your panel**: on the General and World tabs, a narrow panel at one end of the chat window (beside the text, never over it, open or closed) shows your avatar, your name in your flare, your tier and a bar to the next, the likes, dislikes and hype your posts got today and in all, your renown, your hype left today and your badges. Switches: **Your panel in the chat window** (on by default) and **Panel side** (right or left)
- **Cards on names**: with the box open, rest the pointer on a name in World and a card shows that person's avatar, name in flare, title and role, badge, tier, renown and the likes and hype their posts got
- **Avatars**: with Phantasm, a portrait of you and of each of the channel's people who comes near you, taken once (head and shoulders on a transparent ground) and kept in `Magelight/SNChatbox/avatars`; without one, a monogram in their colour. **Take the avatars again** in the menu
- **Followers see your world chat**: your posts and whispers, the answers to your posts, posts that name you, whispers to you and news about you go into your followers' recent events in SkyrimNet (theirs and yours only), gathered per exchange, so they know about it when you talk and may comment on their own. SkyrimNet's Events page has a row for it, **World chat seen**. Switch: **Followers see your world chat**
- **You are no longer the centre of the channel.** Nobody brings you up unless they answer a post of yours or you took part in something they heard of (news of your deeds, a finished quest). The prompt no longer tells the whole channel where you are: only your followers and those close by know, and the rest are told they don't, so no more "@Dragonborn be careful in Bleak Falls Barrow". A message that still names or @'s you in a turn that has nothing to do with you (new topics, the talk going on, a happening without you) is left out (logged), except from your followers. Quests you take up or move on are no longer told to the channel, only finished ones. Unasked whispers to you come only from someone with a reason (a follower, someone you whispered or wrote to, someone you met), never from a random person. Gods speak of your deeds no more than a third of the time when others did things too
- **More intense meme pictures**: 37 new memes (138 in all): rage, horror, disbelief, disgust and ugly-crying with the face filling the frame, the hardest side-eye and judging in profile, a maniac grin in firelight, a thousand-yard stare, a villain's smirk in shadow, and gestures: come at me, a fist pump, hands up, a contemptuous slow clap, waving for attention, a manic dance, a meltdown, arms flung to the sky, an accusing finger, doubled over. The catalog gets two camera keys, `turn` (degrees around them) and `zoom` (1 to 3 steps closer), used through Phantasm's view camera, and a `face` key for Phantasm 1.4.0's `face` hint: the face's own FaceGen morphs on top of the expression (brows, eyes up or shut, squints, an open mouth, the shout face), which 21 memes use; five are their face (an eye roll, a battle scream, a jaw on the floor, a wink, a long-suffering sigh) and are taken only with Phantasm 1.4.0. Phantasm 1.3.5 ignores the key and draws the expression alone. New memes go to NPCs with room left; **Take them all again** gives everyone a fresh draw. Not possible: a tongue out (no vanilla .tri has the morph) and finger signs (Skyrim has no such animations; a pose pack can be named with `file:`)
- **Pictures more often, and matching**: offered in 45% of turns (was 25%), twice as often when a follower writes (followers are offered all their pictures and are told they love posting them). The prompt now asks for the picture whose face and pose show the very feeling of the message, with a caption in the same tone, and words only when none matches
- **Posts come up in talk**: a chance (**Posts come up in talk**, 20%, at most one in 90 s) that a post by you or someone beside you is brought up out loud in ordinary dialogue: the poster mentions it to those around, or a follower or someone close by points out they saw it on their resonator (for your posts, with you). A SkyrimNet event type that makes the speaker talk at once and is never stored, and a prompt part in `user_final_instructions` that prints it. Needs SkyrimNet 1.5.0's plugin API 20
- **Menu pictures**: the previews in **Pictures of each NPC** are 224 px (were 128) and a click opens the picture at full size. New previews are made at 320 px
- **Fix: whispers were never remembered.** The lines were queued (moved out) before the memory was written from them, so every NPC whisper was remembered by nobody and yours read `I whispered back: ""`. The memory is now written first, and the log names who got it
- **Fix: names matched inside other words and names.** "delicious" and "Destruction" counted as naming Io, "Old Hroldan Inn" as naming Olda, and news about Fathis Indaryn was pinned on Indaryn. Names now match as whole words, a longer name is taken before a shorter one inside it, and a first name alone counts only when nobody else has it. This decides who answers, who a Prince speaks of, who gets renown and who has a reason to whisper
- **Fix: one-line turns answered with a page of World chat.** The last line of every request said "Write the next messages now", also for whispers, news, ads and divine turns that ask for exactly one line, and a whisper came back as 20 lines of `[Chat]`. Those turns now end with their own closing line (`Write Tuula's one whisper now ... This replaces the output format above`); the system block is unchanged, so the prompt cache stays warm
- **World chat's LLM row starts at temperature 1.0.** `settings/SNChatbox.yaml` seeds a new snchatbox_world_chat row with it again (1.7.0 had dropped the field); max tokens and the rest stay SkyrimNet's base config, and a row already saved keeps its own. When the row shows the signs of temperature 0 (the same ad dropped word for word three times, or a turn that times out), the log and the top of the menu's World chat section say once to set its temperature to about 1.0
- **Blue broadcasts from flare** now defaults to 1 (was 2): at 2, 8 ads in 9 went out as ordinary posts. A value you already saved stays
- **Menu**: switches for reactions, how often people react, NPC hype and deeds; your hype left today in the Flare section; the panel, its side, avatars and the followers' event
- The model's emojis: a proxy or provider dashboard shows the model's raw answer, where they still sit at the end; SNChatbox places them before posting (inside the sentence, beside what they stand for, or not at all), as the chat itself shows

### New in 1.10.0: badges, flare and names that keep their colour

- **Magelight UI only.** SNChatbox no longer uses PrismaUI: one UI mod to install. The page moved to `Magelight/SNChatbox/` (Magelight's own folder), and the meme pictures with it; pictures from 1.9.0 are copied over from the old folder on the first start. The **Drawn by** setting is gone. Delete the old `PrismaUI/views/SNChatbox` folder from Overwrite if you like
- **Badges**: like a Discord server tag, members of a guild, a court or an order carry its badge beside their name: an emblem (the order's sigil on a shaded plate in its colour: roundels for guilds, shields for holds and armies, lozenges for the great families, hexagons for orders, sunbursts for the gods) and a short tag (COMP, CoW, WHRN, SONS, LGN, TG, DB...) in a softly glowing frame, centred on the line. 25 guilds, orders and families, the nine holds' courts, the Princes and the Nine. They come from the NPC's factions, their role and a list of notable members; yours from the factions you join. The Thieves Guild and the Dark Brotherhood show theirs only to fellow members. Switch: **Badges**
- **Flare**: earned, never bought, in **ten tiers with titles**: Kindled, Burnished, Resonant, Harmonic, Crowned, Aetherium, Heartsung, Mythic, Ascendant and Et'Ada. Like Discord's Nitro display name styles, a tier shows as an effect and not as a colour (the name keeps its own): a mark before the name that evolves like the Nitro badge (an ember, a bronze disc, a tuning fork, twin rings, a crown, an Aetherium crystal, a heart-gem, a star-gem, a winged sun, a prismatic star at each side), an effect on the letters (warm glow, bronze toon edge, silver neon, embossed gold, gold neon, cyan neon, ember heartbeat, violet-gold glow, white-gold aura, prism aura) and from Aetherium on a nameplate behind the name (Aetherium, ember, starry, moving rays, moving prism). Standing sets where one starts: jarls Crowned, Ulfric and Elisif Aetherium, the Emperor and living legends Heartsung, demigods (Alduin, Tsun) Mythic, the Divines and Princes Ascendant, and Akatosh, Hermaeus Mora, Molag Bal, Mehrunes Dagon and Sheogorath Et'Ada. Renown in the hum (posting, being named, news, a god speaking of you, and your quests and dragon souls) climbs from there; mortals stop at Mythic. The Network says in yellow when a flare rises. Kept with each save; the prompt knows whose flare burns. From Resonant on, ten Dwemer glyphs wake that only their owner can send; yours are in the emoji picker's new **Flare** tab
- **Blue broadcasts take a flare**: an ad (merchant, trainer, service, quest giver) rings out in the announcement blue only from someone whose flare is at least Burnished (**Blue broadcasts from flare**, 0 to 10); below it the same post goes out as an ordinary one. Network news still rolls for everyone. Each ad adds to its writer's renown, so a merchant who keeps advertising earns the blue in time
- **Effect choices per tier**, like picking an effect on Discord: two plain styles up to Harmonic, then three moving ones from Crowned on, fancier the higher: shines, glints, sparks, Aetherium motes, rising embers and wildfire, lightning arcs (static at Aetherium, a violet storm at Mythic, a golden storm at Ascendant, a tempest at Et'Ada), falling stars, comets circling the name and a halo. NPCs get one at random, kept for good; you pick yours (**Your effect**) in the menu
- **In the menu**: a **Flare** section (your tier and a bar to the next, the ten tiers with who starts where, the most renowned) and a **Badges** section; the list under **Who is in it** now shows each NPC's flare and badge, sortable and searchable
- **The lore** (world knowledge and prompt) now tells how orders tune their sigil into members' resonators, and how the lattice tunes itself to the voices it carries, so renown makes a name burn brighter through the ten degrees
- **Names keep their colour for good**, saved in `SKSE/Plugins/SNChatbox/people.json` and used for the name, @mentions and the name menu in every save and version (edit a `color` there to change one)
- **Emojis where people put them.** In 1.9.0, every emoji the model wrote was still at the end of the message, mostly in pairs. The plugin now places them itself: about one message in three keeps one; an emoji of a thing goes after the sentence or word that names it ("WTS Block training 🛡️ 500 gold"), and one that stands for nothing in the message is dropped; a reaction goes before the message or after the sentence it reacts to, and at the end only now and then, never twice in a row; news has none
- **Fix: asking someone to message the chat never worked.** The action was registered as `SNChatbox_WorldChat` with no event types and never reached the dialogue model's list (in 1.9.0's logs the list had 166 actions, not this one). It is now **message world chat** (`MessageWorldChat`), offered on dialogue like SkyrimNet's own "deliver message". Needs SkyrimNet's actions on
- **Pictures of each NPC** in the menu: pick someone to see their meme pictures with their descriptions, delete one, or have theirs taken again. New pictures also get a small PNG copy for the menu (`pictures/thumbs`)
- Pictures: Phantasm's list of an NPC's idles fills in over the view's first frames, so it is now asked for a few times and the longest answer is used (1.9.0 often got 1 idle and skipped most poses). A picture whose file is gone shows "[picture missing]" and its caption as text instead of over the next lines

### New in 1.9.0: meme pictures

- **NPCs post meme pictures of themselves**, taken with [Phantasm](https://www.nexusmods.com/skyrimspecialedition/mods/197470) (optional). People of the channel who come near you get up to 12 pictures each (**Pictures each**), picked at random from a catalog of about 100 memes: a pose from their own idles (slow clap, wave, salute, dance, laugh, point, drink, lute, kneel, cower...), an expression (smug, dead inside, shocked, side-eye, disgusted, rage, terrified...), a light and a close-up or the whole figure. Phantasm draws them in its own studio, one at a time, without touching the NPC in the world; each is saved as a JPEG in the page's folder with a description of what it shows
- **Posted from anywhere**: in about a quarter of turns (**Offered in**) the turn's writers are told which of their pictures they could post, and one may post one that fits, with a caption of their own. In the box: the name, then the picture with the caption in meme letters; click it to see it large. An NPC far away posts theirs all the same. A picture is not posted twice by its owner within 40 lines, and the model, the memories and the chat history read a posted picture as what it shows
- The catalog is `SKSE/Plugins/SNChatbox/memes.json` and can be edited (poses by words in idle names or an animation file, expressions, lights, descriptions). **Take them all again** retakes everyone's pictures (after new outfits, say). Without Phantasm no pictures are taken; saved ones are still posted

### New in 1.8.3

- **Fix: world knowledge added again on every load.** SkyrimNet lists world knowledge in its own order, up to the count asked for; with a big knowledge pack installed, World chat's two entries were past the first 1000, so SNChatbox never saw them, added them again on every load (twice since 1.8.2's second look) and NPC prompts carried many copies. It now asks for all of them, removes every extra copy on the next load (logged as "old or extra world knowledge ... removed"), and before adding checks what NPCs actually get, so it adds none while copies are there
- **The world chat is common knowledge**: the world knowledge and the lore no longer say common folk only know it as a rumour. Everyone knows it, anyone can join, and resonators are common, copied by smiths and sold by merchants. Who writes in it is still the people in the channel; NPCs are not told that
- **Ask someone to message the chat**: tell Serana to ask her mother how she is doing in the Soul Cairn, and she whispers to Valerica, who answers a little later. SkyrimNet's action list gets SNChatbox_WorldChat (post in World, or whisper one person, wherever they are); the dialogue model writes the message. Switch: **They message the chat when asked** (on; needs SkyrimNet's actions on). Whispers you asked for always show

- **NPC whispers.** NPCs now whisper to you unasked now and then (**NPCs whisper to you**, on by default): a tip, a warning, an offer, gossip, a favour, mostly from someone with a reason (a follower, someone you whispered with or wrote to, someone who talked about you, someone you met). Answer with Shift+click on the name or /r. With **See NPCs whisper to each other** (off by default) two NPCs whisper to each other, one of the last to write in World and someone they spoke of, shown a little faded as "[A] whispers to [B]: ...". **A whisper about every** 6 minutes; with both on, half go to you. Whispers become memories of those who whispered

- **Random intervals, for answers too.** 1.8.2 spread new topics at random but posted answers at a near-fixed 8-second beat. Now every turn's messages come at random intervals that add up to the time until the next turn of their kind: new topics over the conversation timer, answers over the answers' own timer. The slider is now **Answers come over** (default 45 seconds, 0 = as soon as written): one answer turn's messages are spread over it at random (the first soon when it answers you), and more answers may follow after it. It replaces 1.8.2's "Answers, one about every"
- **Your message goes first**: it no longer waits for answers still being posted
- **Followers know they are with you**: each turn is told who travels with you (your followers, keeping the role they are known by, as "travels with you as a follower; housecarl of Whiterun") and the named people close by. Followers write as companions on the road with you and each other, not as strangers far apart ("@Lydia be careful out there" while standing next to her)
- **No more stale answers**: the log showed turns started within 3 seconds of the previous answer getting that answer back word for word (an ad's text handed to the news, a Prince's turn and an idle turn in a row). Automatic turns now start at least 10 seconds after the last answer (yours 5), and a repeated answer that still slips through is set aside and its turn tried again (see below)
- Job titles from mods ("Barkeep", "Innkeeper"...) no longer chat as if they were names

- **Emojis for emphasis, not decoration.** The prompt no longer says "they use emojis often": an emoji now stands by the word or feeling it stresses, at the start, in the middle or after a punchline, and most messages have none. As a backstop, two messages in a row never both end with emojis (the second loses them), and a pair of different emojis at the end keeps only the first. A message of emojis alone, or a few words and an emoji, stays as written
- **Announcements in blue**: the Network's [News] and the ads and requests ([Trade], [LFM], [LFG] from merchants, trainers, services and quest givers) are blue, tag and text, the name keeping its colour. Channel notices ("X left the channel.") stay system yellow, Hardcore deaths red. Hashtags move from blue to lilac
- **News sooner**: the first news comes 2 to 4 minutes after loading (was 3 to 7), and changing a timer in the menu never puts the next post later than it already was (turning the news down from 8 to 2 minutes used to restart the wait)
- **Lost turns tried again**: twice a turn got the previous turn's answer back word for word in under a second (an ad's text handed to the news or idle turn right after it), so the news or the new topic was lost. Such an answer is now set aside and the turn tried again in about half a minute (at most twice in a row)

### New in 1.8.2: pacing

- **New topics no longer arrive all at once.** An idle turn's posts are now separate topics from different people, and they appear at random moments spread over the time until the next idle turn (about 5 minutes by default), so the channel trickles instead of bursting. Nothing waits for them
- **Answers have their own clock**, apart from the topic timer: answers to you, to a subject or to someone called out by @name come about 8 seconds apart (new slider **Answers, one about every**; 0 = as soon as written). Each new topic gets its own chance of an answer (the "Conversations go on" chance; news and a Prince's word 70%; calling someone out 80%)
- While the game is paused, waiting posts wait too

### Also in 1.8.2

- **Titles before names**, as WoW shows them: [Jarl Balgruuf the Greater], [Arch-Mage Savos Aren], [Harbinger Kodlak Whitemane], [Steward Proventus Avenicci], [Housecarl Lydia], [Lord Harkon]. On by default (**Titles before names** under Who is in it). Clicking a name still gives @ and the name alone
- **Emoji button** at the end of the input: opens a panel upwards with Skyrim's own drawings, Faces, Hands and Things. Click to put one at the caret, Shift+click to pick several
- **@mentions** now use the same font as the names in brackets, in that person's colour, in bold
- **@ the one you answer**: the prompt now says @Name means "I am talking to you", so an answer @'s the one who wrote what it answers, not the person it is about, and most messages need no @. Answers in a row that all start with the same @Name keep it only on the first (seen when everyone answering a joke about Balgruuf @'d Balgruuf)
- **Selling in the right channel**: a message that starts with WTS, WTB or WTT, or says WTS/WTB in capitals, goes in [Trade] even when the model tagged it [Chat]; one starting with LFM (or LF2M...) goes in [LFM] and LFG in [LFG]. The prompt now says selling and buying is always [Trade], and no longer invites the "take it to [Trade]" joke that made models post ads in [Chat] on purpose
- **Fix**: World chat's two world knowledge entries could be added again on each load, so NPC prompts carried them twice. SkyrimNet restores its saved entries after SNChatbox first looks, so SNChatbox now looks again about a minute after loading and removes any copy

### New in 1.8.1

- **The roster in the in-game menu is part of the page again**: the whole list, as long as it is, scrolls with the menu instead of sitting in its own small scroll box. Search, filters and sorting stay
- The filters, the Group column and the Remove/Restore buttons are now sized to their text, so nothing is cut off at bigger font sizes ("In the channe", "Remov")
- **@mentions**: click a name to put `@Name ` in your line and answer that person in public (the box switches to World); Shift+click now whispers, right-click still opens the name menu. NPCs answer each other the same way (`@Ulfric Stormcloak ...`), and whoever is mentioned is picked to answer. Mentions show in that person's name colour
- **Hashtags** (new switch, on): now and then a hashtag meme made up for the moment, like `#ulfricsucks` or `#sweetrollgate`, shown in blue
- **Fix**: the "Gods and Princes comment on mortals" and "Ads and requests" sliders moved together (both are labelled "One about every", and the menu took the label as the widget's identity). Every setting's widget now goes by its setting instead

### New in 1.8.0: who writes, Network news, gods on mortals, Hardcore deaths

Tuned with about 1,000 test replies from Gemma 4 31B and 26B (four rounds of the same channel moments, the old prompt against the new):

- **SNChatbox now picks who writes each turn**, as many as the line limit: whoever your line or the event names, or whoever the last line addresses, then people who have not written lately, from the whole channel (the Princes and the Divines seldom). The model kept the same few people talking (26B let the busiest three carry on in over half its lines) and kept bringing in the famous names with their catchphrases (31B had Nazeem ask about the Cloud District in about one line in five). With the picks: no more same three, catchphrases down from about one line in five to about one in a hundred, and only the picked people wrote in nearly every test reply. Their SkyrimNet speech styles now go with the prompt
- **Prompt tuning**: famous lines kept rare, no slang word twice in one answer, a reply takes the chat type of the message it answers (31B: 83% to 95% right), quest requests under 25 words, and a whisper answer with nothing in front of the name. A "[Whisper]" tag some models put there is now taken off instead of the line being dropped
- **Network news** (new, on, about every 8 minutes): the Network itself posts harmless gossip about two people in the channel, in orange: `[News] Maven Black-Briar was served watered-down mead at the Bee and Barb, and she is furious!` Those it names answer first
- **Gods and Princes comment on mortals** (new, on, about every 15 minutes): a Daedric Prince or a Divine speaks of one mortal, true to their sphere: you, for a recent quest or dragon soul, or someone the news or the happenings named
- **Deaths are now a switch, off by default** (they are spoilers): off, a member who dies only "left the channel" and nobody talks of it. On, deaths are announced the WoW Hardcore way, in red, with level, race and occupation: `[Hardcore] Nazeem the level 9 Redguard Merchant has been slain by Uthgerd the Unbroken in Whiterun!`, and talked about
- **Switches for your quests and dragon souls** (both on)
- **Fix**: someone who just died could be picked to write about their own death

### New in 1.7.0: chat types, a fuller channel, no repeats

- **Chat types inside World**: everything is still one World channel, but every message carries the type of its subject, as in WoW: **[Chat]** for talk, **[Trade]** for buying, selling and services, **[LFM]** for recruiting and asking around, **[LFG]** for those looking to join, **[Defense]** for attacks and threats, **[Guild]** for guilds recruiting. Lines read `[Trade] [Name]: text`. The prompt tells everyone to use the type that fits; merchants and services post in [Trade], swords for hire in [LFG], quest givers in [LFM]. You pick yours with `/1` to `/6` (or `/chat`, `/trade`, `/lfm`, `/lfg`, `/defense`, `/guild`); alone they switch the box to that type
- **No more repeats**: the model sometimes posted an earlier message again word for word. Now the history goes to it numbered as already posted, with who has talked most lately; the prompt asks for something new in every message and for subjects to be dropped after a few exchanges (after two follow-ups in a row someone starts something new). And the plugin drops any message that repeats one of the last 80, word for word or nearly, before it is posted
- **Slang for emphasis**: slang no longer gets tacked onto every line. Most messages carry one slang word or none, nobody ends every message with the same tag (lol, fr fr), and the stiff and proud use little. Many more words to pick from: poggers, sadge, copium, hopium, kekw, monkaS, pepega, skill issue, git gud, touch grass... and for brainrot aura, cooked, chopped, rent free, ate and left no crumbs, pookie...
- **Text faces**: new switch **Text faces** for ¯\_(ツ)_/¯, (╯°□°)╯︵ ┻━┻, ( ͡° ͜ʖ ͡°), ಠ_ಠ, (づ｡◕‿‿◕｡)づ, o7 and other kaomoji (on by default)
- **16 more Skyrim emojis**: :chicken: :bucket: :cabbage: :lute: :crown: :wabbajack: :mammoth: :giant: :draugr: :wolf: :fang: :moons: :potion: :lockpick: :sword: :bow:, plus a longer list of ordinary ones
- **A much fuller channel** (it was about 100 people):
  - **Notable townsfolk**: housecarls, the great families' kin, smiths, innkeepers, bards and the people Skyrim's stories keep coming back to (Lydia, Nazeem, Ysolda, Belethor, Mjoll, Erandur, Uthgerd, Viola Giordano...)
  - **More guild and faction members**: the Companions, the College's masters and apprentices, the Thieves Guild, the Dark Brotherhood, the Bards College's teachers, the Greybeards, the Dawnguard, the Volkihar court, Raven Rock
  - **Merchants, trainers and services of your hold** (or of all Skyrim, or none): they change as you travel
  - **Quest givers of your hold** while their quest is not begun
  - Characters the game does not mark as unique (Odahviing, Harkon, the Night Mother...) are now found too
- **The roster in the in-game menu** is a table with a search box, filters by group and by status (in the channel, taken out or ignored, dead) and sorting by any column; Remove and Restore on each row
- **Editable prompt**: the World chat prompt is now in parts, one file each, so each can be opened, edited and restored to the default on SkyrimNet's **Prompts** page (**submodules > snchatbox_world**). SkyrimNet's plugin settings page can only hold single-line values, so it now just points there
- **The LLM fields are gone from Settings > Plugins > SNChatbox.** Set World chat's model, temperature and the rest on its row, `snchatbox_world_chat`, on the **AI > LLMs** page. The old Temperature field's 0 was sent as a temperature of 0, which makes the chat repeat itself; if the row has no temperature of its own, give it one (about 0.9 to 1.1)
- **Big channels stay cheap**: the model gets a sample of the channel ("People named in a prompt", 80 by default) that stays the same for a quarter of an hour so a server's prompt cache keeps it, plus whoever is part of the talk
- **Special characters**: names, places and items now keep their apostrophes, accents and umlauts (Arcadia's Cauldron, not Arcadia�s Cauldron); item names lose mod sorting tags such as `[IW]`
- **The World tab uses the box's full width** again outside Split
- **Lighter on other prompts**: the "everyone knows the network exists" world knowledge entry is shorter, and a duplicate copy that could appear in NPC prompts is removed; the lore entry now only comes up when a conversation touches on it instead of being in every NPC prompt

### New in 1.6.0: services and quest givers

- **Services advertise in World chat**:
  - bards (Sven, Mikael, Lisette, Karita, Lurbuk, Talsgar) offering songs at their inn
  - every innkeeper: rooms for 10 gold a night
  - carriage drivers' rides
  - stable masters' horses for 1000 gold
  - the boat to Solstheim for 250 gold
  - swords for hire for 500 gold, unless already following you
  - stewards' houses until the house is yours
  - Maramal's Amulets of Mara and weddings
  - fences (any vendor that buys stolen goods)
  - mill owners buying firewood
- **Quest givers ask for help**: people of the hold you are in who have a quest you have not begun ("some lowlife broke into the Riverwood Trader and took our golden claw..."). They come from SkyrimNet's quest leads: their dialogue as the game would offer it now, so done, begun or no longer available quests are not announced; main quests are left out. Each quest at most twice a save, and the count is kept in your save. Needs SkyrimNet's Dialogue Actions on
- Settings: **Ads and requests** (One about every, default 6 minutes) with switches for **Merchants and trainers**, **Services** and **Quest givers**
- **SkyrimNet 1.5.0-rc1**: checked; nothing changes for SNChatbox. The plugin API headers are updated to its v22 (no calls changed), and World chat's prompt and LLM row work as before

### New in 1.5.0: merchants and trainers advertise

- **WTS ads in World chat**: Skyrim's merchants advertise an item from their actual stock at its value (`[Lucan Valerius]: WTS Steel Battleaxe for 150 gold! ...`), and trainers their skill and level (`[Faendal]: Adept level Archery for reasonable fees in Riverwood!`). Every unique NPC with a vendor faction and a merchant chest can advertise, and every NPC whose class trains a skill. The merchant chest is read as SeverActions and SkyrimNet read it, and one of the ten most valuable items is picked
- The model writes each ad in the trader's voice and the chosen chat style; when it gets the item, the price or the skill wrong, a plain ad is posted instead
- Nobody dead or ignored advertises, and nobody twice in a row. Whisper a trader to talk to them; recent traders are in the name menu (Who Is, Ignore)
- Settings in SKSE Menu Framework > SNChatbox > World chat: **Merchants and trainers advertise** and **An ad about every** (default 6 minutes, 0 = never)

### New in 1.4.0: WoW chat

- **Whispers**, as in WoW: `/w Name text` (or `/whisper`, `/t`, `/tell`; a first name or the start of a name is enough, Tab completes it) whispers to one person, who answers privately in a line or two. `To [Name]: text` and `[Name] whispers: text` in WoW's whisper pink. The box stays on "Tell Name:" so you can go on, and `/r` answers whoever whispered last. Anyone can be whispered; the dead get "No player named ... is currently playing". Whispers stay out of World chat, and each one becomes a SkyrimNet memory for the one you whispered (with "They remember the chat" on). **`/w` now whispers** (as in WoW): write in World chat with `/1` or `/world`
- **Clickable names**: click a name in World chat, a whisper or an NPC line to whisper them; right-click it (or Shift+click) for WoW's name menu: Whisper, Who Is, Mention, Ignore / Unignore. `/who Name` too
- **WoW's chat colours for every line**: NPC speech in NPC-say yellow, your lines white, narration in emote orange, thoughts in NPC-whisper pink, notifications and the box's own lines in system yellow, skill gains blue, items in loot green, World chat peach, whispers pink. **Colours** on the gear page switches back to SkyrimNet's
- **A lore reason that needs no quest**: World chat now runs on the Dwemer machinery beneath Skyrim. Blackreach and the old tonal works never stopped humming, and Dwemer resonators from the ruins send words through that hum. It is there from the start of a new game. The world knowledge entry updates itself on the next load
- The page gets the channel's list from the plugin (for the name menu, `/who` and Tab completion)

### New in 1.3.1: World chat's own LLM row

- **World chat runs on its own row on SkyrimNet's AI > LLMs page**, `snchatbox_world_chat`. Give it its own model, provider, temperature, token limit, timeout and other settings, apart from NPC dialogue. Until the row has settings of its own it starts from **Settings > Plugins > SNChatbox** (empty or 0 = SkyrimNet's base config). The Advanced field in SKSE Menu Framework > SNChatbox > World chat can still point it at another row
- **Better for prompt caching**: the system message now changes only with the settings and who is in the channel; the speech styles of the people in focus moved to the user message with everything else that changes every turn
- The SNChatbox.log line for each turn names the LLM row it used

### New in 1.3.0: World chat

- **A World channel in the box**, like a World of Warcraft world chat. Jarls and their courts, guild and faction leaders, main quest and DLC figures (Alduin, Paarthurnax, Miraak, Harkon, Valerica, Serana...), the Daedric Princes and the Divines, your followers and the unique NPCs you have talked to write short lines, banter, gossip, boast, trade and feud with each other
- **They react to the world**: quests you take up, move on or end, notable deaths and dragon souls get talked about by those they concern. They answer you when you write, start topics on their own every few minutes, and keep conversations going
- **Join in** with `/1` in front of a line, the new **World** tab, or by clicking the channel name left of the input. Lines read `[World] [Name]: text` (since 1.7.0 `[Chat] [Name]: text` and the other chat types), names in WoW class colours, the Princes and Divines in legendary orange. Your followers read the channel and take part
- **How they write**: switches for WoW chat speak (lol, gg, glhf, nm, brb, wts, lfg...), Brainrot (skibidi, rizz, gigachad, no cap, fr fr...), both or neither, and emojis, including sixteen Skyrim emojis the box draws (:sweetroll:, :fusrodah:, :arrowknee:, :mudcrab:, :skooma:, :elderscroll:...)
- **The network in the world**: switches for SkyrimNet memories of each conversation (for those who wrote and your followers), for every NPC knowing the network exists (SkyrimNet world knowledge), and for a lore reason for it (the Tonal Lattice: Dwemer resonance stones woken by Calcelmo and the College after the Eye of Magnus)
- **Settings** in SKSE Menu Framework's menu, **SNChatbox > World chat**: how often they start topics, answering you, reacting to events and its cooldown, how likely conversations go on, messages per turn, languages, emojis, the network switches, who is in the channel (groups on or off, add the NPC under your crosshair or any name, take out and restore), and the SkyrimNet LLM variant
- The chat, recent events, the NPCs you have met and who has died are kept in your save. Each turn is one LLM call through SkyrimNet; the prompt is a SkyrimNet plugin bundle in the mod (`SKSE/Plugins/SkyrimNet/external/community.snchatbox/`)

### New in 1.2.5: other UI over the box

- **New setting "Let other UI draw over the box"** (`othersOnTop`, on by default, in SKSE Menu Framework's menu). Other mods' Magelight and PrismaUI pages are drawn over the box, and the box steps aside while another mod's menu (a SkyUI or UIExtensions menu, a mod's own menu, a message box), a SKSE Menu Framework window or another mod's page that takes input is open. Game menus and ImGui windows are drawn before Magelight's and PrismaUI's pages, so stepping aside is the only way they can be seen. The dialogue menu and HUD menus such as QuickLoot and TrueHUD never move it; the vanilla full-screen menus still follow "Hide in menus"

### New in 1.2.4: in-game settings menu, steady camera while typing

- **Settings in SKSE Menu Framework's menu** (when that mod, Nexus 120352, is installed): open its menu and pick SNChatbox > Settings. Every setting that was only in the file is there: the open key (press the new key), pausing, closing after sending, your voice, ranges, what the box captures, history, the UI host and the log level. Each change is saved at once and works at once (the UI host after a restart). Without SKSE Menu Framework nothing changes
- **The camera no longer starts circling while you type.** With the game running while the box has input, the game's idle camera (auto-vanity) took over after a while, since it saw no input from you. The box now holds it off while it is open and starts the idle countdown over when it closes

### New in 1.2.3: settings survive updates

- Settings now live in `SKSE/Plugins/SNChatbox_Settings.json`, which the zip no longer ships. The plugin creates it, so MO2 puts it in Overwrite and updating, reinstalling or removing SNChatbox no longer resets your layout, filters and options
- On the first start of 1.2.3 your current settings from the old `SNChatbox.json` are taken over, so nothing has to be set again. The old file is left alone and no longer used

### New in 1.2.2: SNSextras

- While the SNSextras page is open (its settings, or adjusting an NPC's hair), the box is hidden, and it comes back when the page closes. Needs SNSextras 1.5.4 or later; nothing changes without it

### New in 1.2.1: Ultimate Immersion Toggle

- With Ultimate Immersion Toggle installed, the box hides while its hotkey has the UI hidden (setting: Hide with Ultimate Immersion Toggle, on by default). Enter still opens the box to type; it hides again when closed

### New in 1.2.0: emojis

- Chat lines start with an emoji for their type (spoken, you, game dialogue, thought, narration, ambient, notification, system)
- SkyrimNet's emotion tags show as emojis (🤔 contemplation, 😠 anger, 😊 contentment, ...), and its voice and sound tags too (🤫 whispering, 😂 laughter, 😔 sigh, ...)
- One switch per element on the settings page; switched-off tags show their text again
- FMR report: emojis for states, father, insemination, egg timer, distance and potions, with a Labels setting (Text, Emoji or Both)

### New in 1.1.0: Fertility Mode Reloaded

- With FMR installed, the header has **General**, **FMR** and **Split** tabs
- The FMR tab reads FMR's tracking data every 2 seconds and lists the women it tracks, ranked pregnant > ovulating > ovulating soon > nearby > the rest, with a colour and symbol per rank and the father or inseminator under each name
- Entries stack in columns that multiply as the box gets wider, and the list scrolls
- Split shows the chat and the report side by side; drag the glowing divider to resize them, and click ⇄ on it to swap sides
- Text settings per tab and per Split half, backdrop per tab, and an FMR tracking toggle (on when FMR is detected)
- 1.1.2: "Ovulates today" on the ovulation day (FMR releases the egg at its next hourly check), the egg's remaining life while ovulating, and "Egg expired" / "No ovulation this cycle" afterwards; a just-released egg is no longer shown as none

SkyrimNet's own chat commands (`^`, `&`, `/think` and so on) are not available here, because SkyrimNet has no public call for submitting a line through its own chat. Its own chat hotkey still works for those.

Settings are in `SKSE/Plugins/SNChatbox_Settings.json` (MO2: Overwrite), and the log is in `Documents\My Games\Skyrim Special Edition\SKSE\SNChatbox.log`. See `SNChatbox-README.md` in the download for every setting.
