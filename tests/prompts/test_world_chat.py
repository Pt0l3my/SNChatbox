"""Render tests for SNChatbox's World chat prompt (and the Skyrim emoji list shared by the DLL and the page).
Usage: python3 -I tests/prompts/test_world_chat.py PATH/TO/render   (build render.cpp as its header says)"""
import copy, json, os, re, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
H = os.path.abspath(sys.argv[1])
PROMPTS = os.path.join(ROOT, "dist", "SKSE", "Plugins", "SkyrimNet", "external", "community.snchatbox", "prompts")
TPL = os.path.join(PROMPTS, "snchatbox_world_chat.prompt")
SUBDIR = os.path.join(PROMPTS, "submodules", "snchatbox_world")
SRC = open(os.path.join(ROOT, "src", "WorldChat.cpp"), encoding="utf-8").read()
PAGE = open(os.path.join(ROOT, "dist", "Magelight", "SNChatbox", "index.html"), encoding="utf-8").read()
tmp = tempfile.mkdtemp()

emojis = re.findall(r'\{ "([a-z]+)", "([^"]+)" \}', SRC[SRC.index("kSkyrimEmojis"):SRC.index("// wcLore")])
lore = re.search(r'kLore =\s*((?:"[^"]*"\s*)+);', SRC).group(1)
lore = "".join(re.findall(r'"([^"]*)"', lore))

BASE = {
    "player_name": "Dragonborn", "location": "Whiterun",
    "roster": [{"name": "Balgruuf the Greater", "role": "Jarl of Whiterun", "group": "court"},
               {"name": "Ulfric Stormcloak", "role": "Jarl of Windhelm", "group": "court"},
               {"name": "Lydia", "role": "travels with Dragonborn as a follower; housecarl of Whiterun", "group": "follower"},
               {"name": "Sheogorath", "role": "Daedric Prince of madness", "group": "divine"}],
    "roster_total": 4, "roster_more": [], "talkative": [], "followups": 0, "speakers": [],
    "followers": ["Lydia"], "profiles": [{"name": "Ulfric Stormcloak", "uuid": 12345678901234567}],
    "chat": [{"who": "Ulfric Stormcloak", "text": "skyrim belongs to the nords", "tag": "Chat"}, {"who": "Dragonborn", "text": "lol", "tag": "Trade"}],
    "events": ["Dragonborn absorbed the soul of a dragon."],
    "trigger": {"kind": "player", "text": "who wants to buy cheese", "to": "", "ad": {}}, "max_lines": 3, "whispers": [],
    "styles": {"wow": True, "brainrot": False, "emoji": True, "ascii": False},
    "skyrim_emojis": [{"code": c, "meaning": m} for c, m in emojis],
    "network": {"aware": True, "lore": True}, "lore_text": lore,
}

for m in BASE["roster"]:
    m["label"] = m["name"] + (" (" + m["role"] + ")" if m["role"] else "")

def ctx(**kw):
    c = copy.deepcopy(BASE)
    for k, v in kw.items():
        if isinstance(v, dict) and isinstance(c.get(k), dict): c[k].update(v)
        else: c[k] = v
    return c

passed = failed = 0
def check(name, c, want=(), absent=()):
    global passed, failed
    p = os.path.join(tmp, "v.json"); json.dump(c, open(p, "w"))
    for trim, nl in ((False, False), (True, False), (False, True), (True, True)):
        r = subprocess.run([H, TPL, p] + (["trim"] if trim else []) + (["nl"] if nl else []), capture_output=True, text=True, timeout=10)
        out = r.stdout
        bad = [s for s in want if s not in out] + [s for s in absent if s in out]
        # what changes every turn is in the user block, so the system block stays cacheable
        for vol in ("## How some of them speak", "The World channel so far", "Recent happenings", "Also in the channel and part", "Talked most lately"):
            if vol in out and "[ user ]" in out and out.index(vol) < out.index("[ user ]"):
                bad.append("in the system block: " + vol)
        if r.returncode == 0 and not bad: passed += 1
        else:
            failed += 1
            print(f"FAIL {name} (trim={trim}, nl={nl}) rc={r.returncode} missing/present: {bad}\n---\n{out[:3000]}\n---")

check("player turn", ctx(), want=["[ system ]\n", "\n[ user ]\n", "- Balgruuf the Greater (Jarl of Whiterun)\n- Ulfric Stormcloak (Jarl of Windhelm)\n",
      "(Daedric Prince of madness)\n", "\n## How some of them speak\n### Ulfric Stormcloak\n", "\n## Rules\n", "\n## Emojis\n",
      "\n## Output\n", "\nThe World channel so far (oldest first, newest last). All of it is already posted", "## How some of them speak\n", "never write for Dragonborn",
      'Dragonborn just wrote in World: "who wants to buy cheese"', "\n#1 [Chat] Ulfric Stormcloak: skyrim belongs to the nords\n#2 [Trade] Dragonborn: lol\n",
      "\n## Chat types\n", "- [Trade]: buying, selling", "- [LFM]: looking for more", "is always [Trade], never [Chat], even in the middle of a [Chat] conversation.\n", "\n[Type] Name: message\n", "Answers keep the chat type",
      "Never post a message that is already in the channel", "Subjects do not drag on", "Famous lines and catchphrases",
      "Spread the talk across the whole list", "a reply takes the type of the message it answers", "No slang word comes twice in one answer", "\n## Using slang\n", "poggers", "sadge", "copium",
      "Nobody else in the channel knows where Dragonborn is or what Dragonborn is doing.\n", "one voice among many here, not the centre of the channel", "absorbed the soul", "Write 1 to 3 messages", "followers (Lydia)",
      "<speech_style profile of 12345678901234567>", "Dwemer resonators", "carried by the Dwemer machinery beneath Skyrim", ":sweetroll: (a sweetroll)", "## Chat language: WoW", "lol, lmao"],
      absent=["Dragonborn is at Whiterun", "at Whiterun", "brainrot", "No modern slang", "No emojis.", "## Text faces", "more; those who matter", "Also in the channel", "Talked most lately", "RENDER ERROR"])
# 1.13.0: comments on a line of the log ("re #N"), only when there is a log
check("comment instruction", ctx(), want=['it starts with re #N (N that line\'s number above), then the words, as in "re #4 his face lmao".'])
check("no comment instruction on an empty log", ctx(chat=[]), absent=["re #N"])
check("whisper", ctx(trigger={"kind": "whisper", "text": "meet me at the Bannered Mare", "to": "Ulfric Stormcloak"},
      whispers=[{"who": "Dragonborn", "text": "psst"}, {"who": "Ulfric Stormcloak", "text": "what do u want"}]),
      want=["This is a whisper, not World", "[Ulfric Stormcloak]: what do u want\n", 'Dragonborn just whispered to Ulfric Stormcloak: "meet me at the Bannered Mare"',
            "Only Ulfric Stormcloak answers", "\nUlfric Stormcloak: message\nwith nothing in front of the name: no chat type and no [Whisper] tag. Nobody else writes."], absent=["just wrote in World"])
SELL = {"service": "", "facts": "", "fallback": "", "must": "", "quest": "", "misc": False, "pitch": "", "line": "", "reply": "", "type": "sell", "name": "Lucan Valerius", "item": "Steel Battleaxe", "price": 150, "skill": "", "tier": "",
        "place": "Riverwood Trader", "area": "Riverwood", "where": "Riverwood"}
TRAIN = {"service": "", "facts": "", "fallback": "", "must": "", "quest": "", "misc": False, "pitch": "", "line": "", "reply": "", "type": "train", "name": "Faendal", "item": "", "price": 0, "skill": "Archery", "tier": "Adept",
         "place": "Faendal's House", "area": "Riverwood", "where": "Riverwood"}
check("merchant ad", ctx(trigger={"kind": "ad", "text": "", "to": "Lucan Valerius", "ad": SELL}),
      want=["Lucan Valerius advertises in World", "They sell Steel Battleaxe for 150 gold at Riverwood Trader, Riverwood.",
            "\n[Trade] Lucan Valerius: WTS Steel Battleaxe for 150 gold! <a short, catchy extra", "Nobody else writes."],
      absent=["They train", "just wrote in World"])
check("trainer ad", ctx(trigger={"kind": "ad", "text": "", "to": "Faendal", "ad": TRAIN}),
      want=["They train Archery up to Adept level in Riverwood.", "\n[Trade] Faendal: Adept level Archery for reasonable fees in Riverwood! <a short extra"],
      absent=["They sell", "WTS Steel"])
check("trainer ad, nowhere known", ctx(trigger={"kind": "ad", "text": "", "to": "Faendal", "ad": dict(TRAIN, place="", area="", where="")}),
      want=["They train Archery up to Adept level.", "[Trade] Faendal: Adept level Archery for reasonable fees! <"], absent=[" in !"])
def ad(**kw):
    base = {"type": "sell", "name": "", "item": "", "price": 0, "skill": "", "tier": "", "place": "", "area": "", "where": "",
            "service": "", "facts": "", "fallback": "", "must": "", "quest": "", "misc": False, "pitch": "", "line": "", "reply": ""}
    base.update(kw)
    return base
check("service ad", ctx(trigger={"kind": "ad", "text": "", "to": "Sven", "ad": ad(type="service", name="Sven", service="bard",
      facts="plays and sings at Sleeping Giant Inn: songs on request", place="Sleeping Giant Inn", area="Riverwood", where="Riverwood")}),
      want=["Sven advertises in World", "\nSven plays and sings at Sleeping Giant Inn: songs on request.\n", "\n[Trade] Sven: <a short, catchy ad",
            "Keep every price and name exactly as given."], absent=["They sell", "They train", "looking for help"])
check("quest ad", ctx(trigger={"kind": "ad", "text": "", "to": "Lucan Valerius", "ad": ad(type="quest", name="Lucan Valerius", quest="The Golden Claw",
      pitch="We had a break-in. They only took the golden claw.", line="Maybe I can help.", reply="Bleak Falls Barrow, they went.", place="Riverwood", where="Riverwood")}),
      want=["Lucan Valerius of Riverwood posts in World looking for help", 'what the journal calls "The Golden Claw"',
            '"We had a break-in. They only took the golden claw." The offer of help: "Maybe I can help." Their answer: "Bleak Falls Barrow, they went."',
            "find them in Riverwood>", "no quest names", "\n[LFM] Lucan Valerius: <their request", "Use [Defense] instead"], absent=["They sell", "advertises in World"])
check("misc quest ad", ctx(trigger={"kind": "ad", "text": "", "to": "Ysolda", "ad": ad(type="quest", name="Ysolda", misc=True, pitch="I want a mammoth tusk.")}),
      want=['they would say: "I want a mammoth tusk."\n', "[LFM] Ysolda: <their request"], absent=["journal calls", "The offer of help", " in >"])
check("first whisper", ctx(trigger={"kind": "whisper", "text": "hi", "to": "Sheogorath"}), want=["Only Sheogorath answers"],
      absent=["Their whispers so far"])
check("event turn", ctx(trigger={"kind": "event", "text": "Kodlak Whitemane died.", "to": ""}),
      want=["Just now: Kodlak Whitemane died.", "Those it concerns"], absent=["just wrote in World"])
check("ambient turn, quiet channel", ctx(trigger={"kind": "ambient", "text": "", "to": ""}, chat=[], events=[], location=""),
      want=["World has been quiet", "(nothing yet)"], absent=["is at", "Recent happenings"])
check("ambient: separate new posts", ctx(trigger={"kind": "ambient", "text": "", "to": ""}, speakers=["Klimmek", "Ysolda"]),
      want=["Each writer posts something new of their own, on a subject of their own", "These are separate posts that come over the next minutes, not answers to each other.\n",
            "This time the messages come from Klimmek, Ysolda"])
check("followup", ctx(trigger={"kind": "followup", "text": "", "to": ""}, followups=1), want=["The conversation goes on", "Nothing already said is said again."],
      absent=["gone on long enough"])
check("long followup", ctx(trigger={"kind": "followup", "text": "", "to": ""}, followups=2), want=["This subject has gone on long enough"],
      absent=["The conversation goes on"])
check("hireling ad", ctx(trigger={"kind": "ad", "text": "", "to": "Jenassa", "ad": ad(type="service", name="Jenassa", service="hireling",
      facts="fights for whoever pays: 500 gold", place="The Drunken Huntsman", area="Whiterun", where="Whiterun")}),
      want=["\n[LFG] Jenassa: <a short, catchy ad"], absent=["[Trade] Jenassa"])
check("big channel", ctx(roster_total=230, roster_more=[{"name": "Nazeem", "role": "a Whiterun snob", "group": "notable", "label": "Nazeem (a Whiterun snob)"}],
      talkative=[{"name": "Galmar Stone-Fist", "count": 3}, {"name": "Ulfric Stormcloak", "count": 2}]),
      want=["- and 226 more; those who matter right now are named with the chat\n", "Also in the channel and part of this: Nazeem (a Whiterun snob).\n",
            "Talked most lately: Galmar Stone-Fist (3), Ulfric Stormcloak (2). At most one of them speaks now"])
check("picked writers", ctx(speakers=["Galmar Stone-Fist", "Klimmek", "Odahviing"]),
      want=["\nThis time the messages come from Galmar Stone-Fist, Klimmek, Odahviing: at most one message each, in any order, and nobody else.\nWrite the next messages now."])
check("news", ctx(speakers=["Maven Black-Briar", "Hulda"], trigger={"kind": "news", "text": "", "to": "", "ad": {}}),
      want=["The Network itself posts a piece of news", "harmless gossip about Maven Black-Briar or Hulda (one of them, or both together)",
            "\n[News] <the news in the Network's own lively voice", "Nobody writes a message: only the news.\n"],
      absent=["This time the messages come from", "Write exactly one message, as\n[Chat]"])
check("divine with a deed", ctx(trigger={"kind": "divine", "text": "", "to": "Sheogorath",
      "ad": {"god": "Sheogorath", "target": "Dragonborn", "deed": "Dragonborn absorbed the soul of Mirmulnir."}}),
      want=["Sheogorath speaks into the hum", "about a mortal: Dragonborn. What it is about: Dragonborn absorbed the soul of Mirmulnir.\n",
            "\n[Chat] Sheogorath: <a comment true to Sheogorath's sphere and manner", "that names or addresses Dragonborn, so everyone knows who is meant>",
            "Mortals do not answer in this message."],
      absent=["This time the messages come from"])
check("divine without a deed", ctx(trigger={"kind": "divine", "text": "", "to": "Mara", "ad": {"god": "Mara", "target": "Ysolda", "deed": ""}}),
      want=["about a mortal: Ysolda. About what Ysolda is known for, or has been up to.\n"])
check("network lines in the history", ctx(chat=[{"who": "", "text": "Nazeem left the channel.", "tag": "Channel"},
      {"who": "", "text": "Maven got watered-down mead and is furious!", "tag": "News"}, {"who": "Hulda", "text": "not my mead", "tag": "Chat"}]),
      want=["\n#1 [Channel] Nazeem left the channel.\n#2 [News] Maven got watered-down mead and is furious!\n#3 [Chat] Hulda: not my mead\n",
            "Lines marked [News], [Channel] or [Hardcore] are the Network's own announcements"])
check("no picked writers in a whisper", ctx(speakers=["Klimmek"], trigger={"kind": "whisper", "text": "hi", "to": "Ulfric Stormcloak"}),
      absent=["This time the messages come from"])
check("hashtags", ctx(styles={"hashtags": True}), want=["\n## Hashtags\nNow and then, not in every message, a hashtag meme", "#ulfricsucks"])
check("no hashtags", ctx(styles={"hashtags": False}), absent=["## Hashtags"])
check("emojis: emphasis only", ctx(), want=["\n## Emojis\nAn emoji is for emphasis, never decoration: it stands right after the word or the feeling it stresses, wherever that is in the message",
      "no two messages in a row end with one, and no pair of emojis tacked on at the end. The proud, the stiff and the old rarely use them. Ordinary ones (", ":sweetroll: ("])
check("party and nearby", ctx(party=["Lydia", "Mjoll the Lioness"], nearby=["Hulda", "Ysolda"]),
      want=["Travelling with Dragonborn right now, together in the same place (Whiterun): Lydia, Mjoll the Lioness. They are side by side on the road",
            "no asking where the other is.\nAlso close to Dragonborn: Hulda, Ysolda.\nNobody else in the channel knows where Dragonborn is"])
check("nearby only", ctx(nearby=["Hulda"]), want=["Also close to Dragonborn at Whiterun: Hulda.\nNobody else in the channel knows where Dragonborn is"])
check("no party, nobody near", ctx(), absent=["Travelling with", "Also close to", "Whiterun."])
check("npc whisper to you", ctx(trigger={"kind": "npcwhisper", "text": "", "to": "Ysolda", "ad": {"from": "Ysolda", "target": "Dragonborn", "between": False, "why": "has met Dragonborn"}},
      speakers=["Klimmek"], whispers=[{"who": "Ysolda", "text": "psst"}]),
      want=["This is a whisper, not World: Ysolda whispers privately to Dragonborn, unasked, and nobody else sees it.\nTheir whispers so far (newest last):\n[Ysolda]: psst\n",
            "It comes from what Ysolda actually knows of Dragonborn and wants (Ysolda has met Dragonborn), never from where Dragonborn is or what Dragonborn is doing right now, which only those travelling with Dragonborn or close by know: a tip,", "Write exactly one short message, as\nYsolda: message\n"],
      absent=["This time the messages come from", "Ysolda whispers privately to Dragonborn, and"])
check("npc whisper, no reason", ctx(trigger={"kind": "npcwhisper", "text": "", "to": "Ysolda", "ad": {"from": "Ysolda", "target": "Dragonborn", "between": False, "why": ""}}),
      want=["It comes from what Ysolda actually knows of Dragonborn and wants, never from where Dragonborn is"])
check("npc whisper between", ctx(trigger={"kind": "npcwhisper", "text": "", "to": "Ysolda", "ad": {"from": "Ysolda", "target": "Klimmek", "between": True, "why": ""}}),
      want=["Ysolda whispers privately to Klimmek, and nobody else sees it.\n", "Klimmek whispers back in their own way. Write exactly two short messages, as\nYsolda: message\nKlimmek: answer\n"],
      absent=["unasked"])
check("npc whisper answer", ctx(trigger={"kind": "npcwhisper", "text": "", "to": "Valerica", "ad": {"from": "Valerica", "target": "Serana", "between": True, "answer": True, "why": ""}},
      whispers=[{"who": "Serana", "text": "Mother, how is the Soul Cairn treating you?"}]),
      want=["Serana whispered privately to Valerica, and nobody else sees it.\nTheir whispers so far (newest last):\n[Serana]: Mother, how is the Soul Cairn treating you?\n",
            "Valerica answers privately", "Write exactly one short message, as\nValerica: message\n"], absent=["Write exactly two"])
check("pictures offered", ctx(pictures=[{"who": "Nazeem", "items": [{"id": "smug", "description": "Nazeem with a smug little grin, close up (gloating)"},
                                                                      {"id": "slow_clap", "description": "Nazeem slow-clapping (sarcastic approval)"}]},
                                       {"who": "Lydia", "follower": True, "items": [{"id": "rage_closeup", "description": "Lydia's face twisted in pure rage (rage)"}]}]),
      want=["\nPictures they could post: meme pictures of themselves, pictures they took of what they saw ([pic:eyeN]: real moments from their day, good for news, a warning, a brag or a laugh about where they are), and selfies they took on their slate ([pic:selfieN]: themselves, good for showing off, a mood, an outfit, where they are or who they are with). What each shows, and in brackets when it fits:\n- Nazeem: [pic:smug] Nazeem with a smug little grin, close up (gloating); [pic:slow_clap] Nazeem slow-clapping (sarcastic approval)\n",
            "- Lydia (travels with Dragonborn and loves posting these): [pic:rage_closeup] Lydia's face twisted in pure rage (rage)\nOne of them posts a picture this turn when one matches",
            "pick the one whose face and pose show the very feeling of the message", "if none of theirs matches, they post words only",
            "the writer's message starts with [pic:id|caption]: the caption goes on the picture in meme letters, under 10 words (or [pic:id] for none), and anything after it is a chat message shown beside the picture"],
      absent=["Nazeem (travels with"])
check("whisper closing line", ctx(trigger={"kind": "whisper", "text": "hi", "to": "Ulfric Stormcloak"}),
      want=["Write Ulfric Stormcloak's whispered answer now: 1 or 2 lines, each as Ulfric Stormcloak: message. This replaces the output format above"],
      absent=["Write the next messages now."])
check("news closing line", ctx(trigger={"kind": "news", "text": "", "to": ""}, speakers=["Hulda"]),
      want=["Write the one [News] line now. This replaces the output format above: one line only."], absent=["Write the next messages now."])
check("talk closing line", ctx(), want=["Write the next messages now."], absent=["This replaces the output format above"])
check("no pictures offered", ctx(), absent=["Meme pictures of themselves"])
FLARE_EMO = [{"code": "aetherium", "meaning": "an Aetherium shard: pride, triumph"}, {"code": "cog", "meaning": "a Dwemer cog: work, cleverness"}]
check("flare with glyphs", ctx(flare=[{"name": "Balgruuf the Greater", "tier": "Crowned"}, {"name": "Dragonborn", "tier": "Kindled"}],
      flared=["Balgruuf the Greater"], flare_emojis=FLARE_EMO),
      want=["\nFlare (renown that makes a name burn in the hum, ten degrees from Kindled to Et'Ada): Balgruuf the Greater (Crowned), Dragonborn (Kindled). It is earned",
            "\nOnly Balgruuf the Greater can send the Dwemer glyphs, written exactly as the code between colons: :aetherium: (an Aetherium shard: pride, triumph), :cog: (a Dwemer cog: work, cleverness). They are rare"])
check("flare without glyphs", ctx(flare=[{"name": "Dragonborn", "tier": "Kindled"}], flared=[], flare_emojis=[]),
      want=["Flare (renown that makes a name burn in the hum", "Dragonborn (Kindled)"], absent=["can send the Dwemer glyphs"])
check("no flare", ctx(), absent=["Flare (renown", "can send the Dwemer glyphs"])
check("mentions", ctx(), want=["- @Name means \"I am talking to you\". To answer someone in particular, in public, a message can start with @ and the name of the one it answers, as in the list (@Ulfric Stormcloak ...), or @Dragonborn to answer Dragonborn. Answering what someone said about another person, @ the one who said it, not the one it is about: talk about others by name, without @. Most messages need no @ at all, and several in a row never start with the same @Name."])
check("text faces", ctx(styles={"ascii": True}), want=["\n## Text faces\n", "¯\\_(ツ)_/¯ (shrug)", "(╯°□°)╯︵ ┻━┻", "ಠ_ಠ", ":sweetroll:"])
check("text faces, no emojis", ctx(styles={"ascii": True, "emoji": False}), want=["No emojis.", "## Text faces"], absent=[":sweetroll:"])
check("brainrot only", ctx(styles={"wow": False, "brainrot": True}), want=["## Chat language: brainrot", "skibidi", "soygoi", "## Using slang", "rent free"],
      absent=["## Chat language: WoW", "No modern slang"])
check("both languages", ctx(styles={"wow": True, "brainrot": True}), want=["## Chat language: WoW", "## Chat language: brainrot"])
check("plain language, no emojis", ctx(styles={"wow": False, "brainrot": False, "emoji": False}),
      want=["No modern slang", "No emojis."], absent=[":sweetroll:", "lol, lmao", "skibidi", "## Using slang", "## Text faces"])
check("no lore", ctx(network={"aware": True, "lore": False}), absent=["Dwemer resonators", "Dwemer machinery", "## The network"])
check("no profiles, no followers", ctx(profiles=[], followers=[]), absent=["## How some of them speak"], want=["none right now"])
# 1.12.0: the NSFW switch (off by default: no key at all is off too)
check("nsfw off", ctx(), want=["## Keep it decent", "by Ysmir"], absent=["## An adults' channel"])
check("nsfw on", ctx(styles={"nsfw": True}), want=["## An adults' channel", "Nothing sexual ever involves a child."], absent=["## Keep it decent"])
check("nsfw on, plain language", ctx(styles={"wow": False, "brainrot": False, "nsfw": True}), want=["## Chat language\n", "## An adults' channel"])

# The Skyrim emojis the prompt offers are the ones the page draws.
_sky = PAGE[PAGE.index("var SKYRIM_EMOJI"):]
page_codes = set(re.findall(r"^\s+([a-z]+): '<svg", _sky[:_sky.index("\n  };")], re.M))
dll_codes = {c for c, _ in emojis}
if dll_codes == page_codes and len(dll_codes) >= 12: passed += 1
else:
    failed += 1
    print("FAIL emoji lists differ: DLL only", sorted(dll_codes - page_codes), "page only", sorted(page_codes - dll_codes))
# The flare glyphs and the badge sigils: the plugin's lists and the page's drawings agree.
_src = open(os.path.join(ROOT, "src", "WorldChat.cpp"), encoding="utf-8").read()
_fl = _src[_src.index("kFlareEmojis[] = {"):]
dll_flare = set(re.findall(r'"([a-z]+)"', _fl[:_fl.index("};")]))
_pf = PAGE[PAGE.index("var FLARE_EMOJI"):]
page_flare = set(re.findall(r"^\s+([a-z]+): '<svg", _pf[:_pf.index("\n  };")], re.M))
_fsrc = open(os.path.join(ROOT, "src", "Flare.cpp"), encoding="utf-8").read()
dll_badges = set(re.findall(r'^\s+\{ "([a-z]+)", "[^"]+", "[A-Za-z]+", (?:true|false),', _fsrc, re.M))
_pb = PAGE[PAGE.index("var BADGE_ICON"):]
page_badges = set(re.findall(r"^\s+([a-z]+): '<svg", _pb[:_pb.index("\n  };")], re.M))
for what, a, b in (("flare glyphs", dll_flare, page_flare), ("badge sigils", dll_badges, page_badges)):
    if a == b and len(a) >= 10: passed += 1
    else:
        failed += 1
        print("FAIL", what, "differ: DLL only", sorted(a - b), "page only", sorted(b - a))

SETTINGS = open(os.path.join(ROOT, "dist", "SKSE", "Plugins", "SkyrimNet", "external", "community.snchatbox", "settings",
                             "SNChatbox.yaml"), encoding="utf-8").read()
declared = re.findall(r"^  - name: ([a-z0-9_]+)$", SETTINGS, re.M)
sent = re.search(r'constexpr auto kVariant = "([^"]+)"', SRC).group(1)
if declared == [sent]: passed += 1
else:
    failed += 1
    print("FAIL the LLM row the DLL uses", sent, "is not the one settings/SNChatbox.yaml declares", declared)

# A starting temperature for a new row (1.11.0), and nothing else of the row (max tokens, endpoint, key, model stay
# SkyrimNet's base config).
paths = re.findall(r'^      path: "([^"]+)"$', SETTINGS, re.M)
temp = re.search(r'path: "llm.temperature"\n(?:      .*\n)*?      defaultValue: ([0-9.]+)', SETTINGS)
if paths == ["llm.temperature"] and temp and float(temp.group(1)) == 1.0: passed += 1
else:
    failed += 1
    print("FAIL settings/SNChatbox.yaml should seed only llm.temperature 1.0:", paths, temp and temp.group(1))

# Each part prints in one block only: every file checks render_mode.
for f in sorted(os.listdir(SUBDIR)):
    body = open(os.path.join(SUBDIR, f), encoding="utf-8").read()
    mode = "system" if f[0] == "0" else "user"
    if f.endswith(".prompt") and f'render_mode == "{mode}"' in body: passed += 1
    else:
        failed += 1
        print("FAIL", f, "does not check render_mode ==", mode)

# The reactions prompt (snchatbox_world_reactions.prompt): posts and readers in, "Name: like N" lines out.
TPL_R = os.path.join(PROMPTS, "snchatbox_world_reactions.prompt")
RCTX = {"player_name": "Dragonborn",
        "posts": [{"n": 1, "who": "Ulfric Stormcloak", "about": [], "badge": "Stormcloaks", "flare": "Aetherium", "type": "Chat",
                   "text": "Skyrim belongs to the Nords", "likes": 2, "dislikes": 1},
                  {"n": 2, "who": "The Network", "about": ["Lydia"], "badge": "", "flare": "", "type": "News",
                   "text": "Lydia slew a frost troll in Bleak Falls Barrow (+5 renown).", "likes": 0, "dislikes": 0},
                  {"n": 3, "who": "Belethor", "about": [], "badge": "", "flare": "", "type": "Trade", "text": "WTS everything", "likes": 0, "dislikes": 0}],
        "readers": [{"name": "Galmar Stone-Fist", "role": "Stormcloak housecarl", "badge": "Stormcloaks", "flare": "Heartsung"},
                    {"name": "Nazeem", "role": "", "badge": "", "flare": ""}]}
def check_r(name, c, want=(), absent=()):
    global passed, failed
    p = os.path.join(tmp, "r.json"); json.dump(c, open(p, "w"))
    for trim, nl in ((False, False), (True, False), (False, True), (True, True)):
        r = subprocess.run([H, TPL_R, p] + (["trim"] if trim else []) + (["nl"] if nl else []), capture_output=True, text=True, timeout=10)
        bad = [x for x in want if x not in r.stdout] + [x for x in absent if x in r.stdout]
        if r.returncode == 0 and not bad: passed += 1
        else:
            failed += 1
            print(f"FAIL {name} (trim={trim}, nl={nl}) rc={r.returncode} missing/present: {bad}\n---\n{r.stdout[:2500]}\n---")
check_r("reactions", RCTX,
        want=["\n#1 Ulfric Stormcloak [Stormcloaks]: Skyrim belongs to the Nords (2 likes, 1 dislikes so far)\n",
              "\n#2 [News] The Network (about Lydia): Lydia slew a frost troll in Bleak Falls Barrow (+5 renown).\n",
              "\n#3 [Trade] Belethor: WTS everything\n",
              "\n- Galmar Stone-Fist, Stormcloak housecarl [Stormcloaks]\n", "\n- Nazeem\n", "Readers (Dragonborn is not among them):",
              "Name: like N | reason\nName: love N | reason\nName: dislike N | reason\n", "If nobody would react, answer only: none",
              "Most posts get no reaction at all.", "New posts in World:", "[ system ]", "[ user ]",
              "for a like \U0001F602 (funny)", "Agreeing with a post is never a reason to dislike it"],
        absent=["{{", "{%", "Earlier in World"])
# 1.12.0: the posts before the new ones, for context only (no numbers, never reacted to)
check_r("reactions with earlier posts", dict(RCTX, earlier=[{"n": 0, "who": "Lydia", "about": [], "badge": "", "flare": "", "type": "Chat",
                                                        "text": "anyone seen my sword", "likes": 0, "dislikes": 0},
                                                       {"n": 0, "who": "Belethor", "about": [], "badge": "", "flare": "", "type": "Trade",
                                                        "text": "selling a sword", "likes": 1, "dislikes": 0}]),
        want=["Earlier in World (context only, do not react to these):\nLydia: anyone seen my sword\n[Trade] Belethor: selling a sword\n\nNew posts in World:\n#1 "],
        absent=["{{", "{%", "#0"])

# The picture description prompt (snchatbox_describe_picture.prompt): the player's snip in an [ image ] block.
TPL_D = os.path.join(PROMPTS, "snchatbox_describe_picture.prompt")
def check_d(name, c, want=(), absent=()):
    global passed, failed
    p = os.path.join(tmp, "d.json"); json.dump(c, open(p, "w"))
    for trim, nl in ((False, False), (True, False), (False, True), (True, True)):
        r = subprocess.run([H, TPL_D, p] + (["trim"] if trim else []) + (["nl"] if nl else []), capture_output=True, text=True, timeout=10)
        bad = [x for x in want if x not in r.stdout] + [x for x in absent if x in r.stdout]
        if r.returncode == 0 and not bad: passed += 1
        else:
            failed += 1
            print(f"FAIL {name} (trim={trim}, nl={nl}) rc={r.returncode} missing/present: {bad}\n---\n{r.stdout[:2500]}\n---")
DCTX = {"imageDataUrl": "data:image/jpeg;base64,QUJD", "player_name": "Dragonborn", "nsfw": False}
check_d("describe picture", DCTX,
        want=["[ system ]", "[ end system ]", "[ user ]", "Dragonborn took this picture and posted it in the chat.",
              "[ image ]\ndata:image/jpeg;base64,QUJD\n[ end image ]\n[ end user ]", "say so in a few neutral words without detail"],
        absent=["{{", "{%", "say plainly if it shows nudity"])
check_d("describe picture nsfw", dict(DCTX, nsfw=True), want=["say plainly if it shows nudity, gore or anything adult"],
        absent=["neutral words without detail"])
check_d("describe picture no nsfw key", {k: v for k, v in DCTX.items() if k != "nsfw"}, want=["neutral words without detail"])
# 1.13.0: where, when and who is in the cut; in-world words only
check_d("describe picture with place and people", dict(DCTX, place="Bee and Barb, Riften", time="in the evening, in the rain", people=["Keerava", "Talen-Jei"]),
        want=["Dragonborn took this picture at Bee and Barb, Riften in the evening, in the rain and posted it in the chat.",
              "People in it, from left to right: Keerava, Talen-Jei.", 'never "screenshot", "image", "game", "character"'],
        absent=["{{", "{%"])

# The character bio part (submodules/character_bio/7150_snchatbox_world_recall.prompt): what the speaker recalls of World.
TPL_D_SAVE = TPL_D
TPL_D = os.path.join(PROMPTS, "submodules", "character_bio", "7150_snchatbox_world_recall.prompt")
RECALL = "What Keerava wrote in the world chat themselves, oldest first:\n- [today, LFM] Women are being snatched. Come to Bee and Barb.\n"
check_d("recall full", {"render_mode": "full", "actorUUID": 7, "npc_name": "Keerava", "recall": RECALL},
        want=["### Keerava in the World Chat\n", "- [today, LFM] Women are being snatched. Come to Bee and Barb."], absent=["{{", "{%"])
check_d("recall stable split", {"render_mode": "full", "stable_split": True, "actorUUID": 7, "npc_name": "Keerava", "recall": RECALL},
        want=["## Keerava in the World Chat\n"], absent=["### "])
check_d("recall thoughts", {"render_mode": "thoughts", "actorUUID": 7, "npc_name": "Keerava", "recall": RECALL}, want=["### Keerava in the World Chat"])
check_d("recall other modes", {"render_mode": "dialogue_target", "actorUUID": 7, "npc_name": "Keerava", "recall": RECALL},
        absent=["World Chat", "snatched"])
check_d("recall empty", {"render_mode": "full", "actorUUID": 7, "npc_name": "Keerava", "recall": ""}, absent=["World Chat"])
TPL_D = TPL_D_SAVE

# The eye picture prompt (snchatbox_describe_eye.prompt): what an NPC saw.
TPL_D_SAVE = TPL_D
TPL_D = os.path.join(PROMPTS, "snchatbox_describe_eye.prompt")
ECTX = {"imageDataUrl": "data:image/jpeg;base64,QUJD", "npc_name": "Lydia", "place": "Breezehome, Whiterun", "time": "in the morning",
        "people": ["Dragonborn (close)", "Belethor (far off)"], "player_name": "Dragonborn", "nsfw": False}
check_d("describe eye", ECTX,
        want=["This is what Lydia saw at Breezehome, Whiterun in the morning.", "In front of them, from left to right: Dragonborn (close), Belethor (far off).",
              "[ image ]\ndata:image/jpeg;base64,QUJD\n[ end image ]\n[ end user ]", "neutral words without detail"],
        absent=["{{", "{%", "Nobody they know"])
check_d("describe eye, nobody, no place", dict(ECTX, people=[], place="", time=""),
        want=["This is what Lydia saw.", "Nobody they know is in front of them."], absent=["{{", "{%", " at ."])
check_d("describe eye nsfw", dict(ECTX, nsfw=True), want=["say plainly if it shows nudity"])

# 1.14.0: the selfie prompt (snchatbox_describe_selfie.prompt)
TPL_D = os.path.join(PROMPTS, "snchatbox_describe_selfie.prompt")
SCTX = {"imageDataUrl": "data:image/jpeg;base64,QUJD", "npc_name": "Lydia", "place": "Breezehome, Whiterun", "time": "in the morning",
        "people": ["Dragonborn (close)"], "face": "wink", "gesture": "vsign", "posed": False, "undressed": "", "player_name": "Dragonborn", "nsfw": False}
check_d("describe selfie", SCTX,
        want=["This is a selfie Lydia took at Breezehome, Whiterun in the morning.", 'They were pulling a face they would call "wink" and making a V sign with their other hand.',
              "Behind or beside them, from left to right: Dragonborn (close).", "their resonator, the glowing Dwemer slate the world chat runs on",
              "[ image ]\ndata:image/jpeg;base64,QUJD\n[ end image ]\n[ end user ]", "neutral words without detail"],
        absent=["{{", "{%", "off for it", "say plainly what they are wearing"])
check_d("describe selfie, gesture only", dict(SCTX, face="", gesture="thumbsup", people=[]),
        want=["They were giving a thumbs-up."], absent=["pulling a face", "Behind or beside", "{{"])
check_d("describe selfie, wave with face", dict(SCTX, gesture="wave"), want=['would call "wink" and waving.'])
check_d("describe selfie, nothing", dict(SCTX, face="", gesture="", people=[], place="", time=""),
        want=["This is a selfie Lydia took.\n"], absent=["They were", " at .", "{{"])
check_d("describe selfie, phone", dict(SCTX, device="phone"), want=["their resonator, a sleek phone-like Dwemer device, to post"], absent=["glowing Dwemer slate"])
check_d("describe selfie nsfw undressed", dict(SCTX, nsfw=True, undressed="cuirass and boots"),
        want=["They had their cuirass and boots off for it.", "say plainly what they are wearing or showing, nudity included"],
        absent=["neutral words without detail"])
TPL_D = TPL_D_SAVE
print(f"{passed} passed, {failed} failed")
sys.exit(1 if failed else 0)
