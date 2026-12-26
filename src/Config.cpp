#include "SNChatbox.h"

// Data/SKSE/Plugins/SNChatbox_Settings.json. No mod ships that file, so the first save creates it where the mod
// manager keeps new files (MO2: Overwrite) and an update or reinstall of SNChatbox never resets it. Versions before
// 1.2.3 shipped and wrote SNChatbox.json inside the mod's own folder; when there is no settings file yet, that file is
// taken over once. Missing keys take the defaults below, so an old or hand-trimmed file keeps working; the page's own
// section ("page": layout, filters, style) is written back whenever the player moves, resizes or re-filters the box.

namespace
{
    std::mutex g_mutex;
    json g_cfg;

    const std::filesystem::path kPath = "Data/SKSE/Plugins/SNChatbox_Settings.json";
    const std::filesystem::path kOldPath = "Data/SKSE/Plugins/SNChatbox.json";   // before 1.2.3, inside the mod

    json Defaults()
    {
        return {
            { "openKey", 28 },               // DirectInput scancode, 28 = Enter
            { "pauseGame", false },
            { "openInDialogue", false },     // Enter picks topics in the dialogue menu
            { "closeAfterSend", true },
            { "playerTTS", true },           // speak your line with SkyrimNet's player voice
            { "targetMaxDistance", 2000.0 }, // crosshair / last speaker / @name must be this close
            { "floatingMaxDistance", 2500.0 },
            { "hideInMenus", true },
            { "othersOnTop", true },
            // World chat (WorldChat.cpp)
            { "worldChat", true },
            { "wcAmbientMinutes", 5.0 },      // they start a conversation on their own about this often (0 = never)
            { "wcReplyToPlayer", true },
            { "wcReactToEvents", true },
            { "wcEventDeaths", false },       // deaths: a Hardcore style announcement and talk (a spoiler); off: "X left the channel."
            { "wcEventQuests", true },        // the player's finished quests (taken up or moved on: nobody hears of them)
            { "wcEventDragonSouls", true },   // dragon souls the player absorbs
            { "wcNews", true },               // the Network's own gossip about people in the channel
            { "wcNewsMinutes", 8.0 },         // about every so many minutes (0 = never)
            { "wcDivineComments", true },     // a Prince or a Divine speaks of a mortal and their deeds
            { "wcDivineMinutes", 15.0 },      // about every so many minutes (0 = never)
            { "wcNpcWhispers", true },        // NPCs whisper to the player now and then
            { "wcAsked", true },              // an NPC asked in a talk messages the chat (SkyrimNet action)
            { "wcNpcWhispersBetween", false },// NPCs whisper to each other, shown faded
            { "wcNpcWhisperMinutes", 6.0 },   // a whisper about every so many minutes (0 = never)
            { "wcEventCooldown", 2.0 },       // minutes between turns about world events
            { "wcMomentum", 40 },             // % chance a conversation goes on after a turn
            { "wcReplyCooldown", 45.0 },      // an answer turn's lines spread at random over this many seconds (0 = at once)
            { "wcMaxLines", 3 },
            { "wcAds", true },                // merchants and trainers advertise in World
            { "wcAdMinutes", 6.0 },           // about every so many minutes (0 = never)
            { "wcAdFlare", 1.0 },             // the flare an ad needs to go out as a blue broadcast (with wcFlare on)
            { "wcAdsTrade", true },           // merchants (an item from their stock) and trainers
            { "wcAdsServices", true },        // bards, innkeepers, carriages, horses, the ferry, hirelings, houses, weddings, fences, odd jobs
            { "wcAdsQuests", true },          // quest givers (SkyrimNet's quest leads)              // messages per turn, at most
            { "wcVariant", "" },              // another SkyrimNet LLM row ("" = World chat's own, snchatbox_world_chat)
            { "wcVisionRow", "vision" },      // the SkyrimNet LLM row that describes the player's pictures (Snap)
            { "wcRecall", true },             // NPCs recall the world chat in a talk (their own posts, what was said to them)
            { "wcRecallOwn", 20 },            // how many of their own last posts (up to 50 kept)
            { "wcRecallChannel", 15 },        // the channel's latest lines in their talk
            { "wcEyes", true },               // NPCs near you take pictures of what they see (eye pictures)
            { "wcEyesMinutes", 5 },           // at most one eye picture every this many minutes
            { "wcEyesCount", 12 },            // eye pictures kept per NPC (the oldest go)
            { "wcEyesHold", true },           // the screen holds its last frame while the camera is at the NPC's eyes
            { "wcNsfwPictures", true },       // with NSFW on: some of the NPCs' pictures with clothes off (adults only)
            { "wcEyesPoses", true },          // with EnaPoser: a free NPC holds up the slate in a photo pose for an eye picture
            { "wcSelfies", true },            // NPCs near you take selfies
            { "wcSelfiesMinutes", 8 },        // at most one selfie every this many minutes
            { "wcSelfiesCount", 8 },          // selfies kept per NPC (the oldest go)
            { "wcSelfiePoses", true },        // with EnaPoser: its phone selfie poses; else the arm and hand are snapped
            { "wcSelfieGestures", true },     // the free hand makes a V-sign, a thumbs-up or a wave (snapped selfies)
            { "wcSelfieFaces", true },        // a face from a Poser Hotkeys face pack (Nuance and the like) or SNChatbox's own
            { "wcNsfwSelfies", true },        // with NSFW on: some selfies with a piece of clothing off (adults, out of your sight)
            { "wcSlate", true },              // NPCs near you hold the resonance slate while they write or read in World
            { "wcSlateSound", true },         // typing taps and the sent chime at the NPC
            { "wcSlateRange", 2000 },         // how far from you (game units) NPCs take the slate out
            { "wcSlatePoses", false },        // with EnaPoser: its phone poses for writing instead of the book-reading pose
            { "wcDevicePhone", false },       // with EnaPoser: its smartphone is the device instead of the Dwemer slate
            { "wcPhotoMode", true },          // Photo Mode's photos go to World chat's picture slot when it closes
            { "wcWow", true },
            { "wcBrainrot", false },
            { "wcEmoji", true },
            { "wcRemember", true },           // SkyrimNet memories of the chat for those who wrote and followers
            { "wcAware", true },              // world knowledge: the network exists
            { "wcLore", true },               // world knowledge: why it exists (the Dwemer machinery under Skyrim)
            { "wcCourts", true },
            { "wcFactions", true },
            { "wcLegends", true },
            { "wcDivines", true },
            { "wcFollowers", true },
            { "wcMet", true },
            { "wcNotables", true },           // notable townsfolk (housecarls, great families, smiths, innkeepers...)
            { "wcQuestGivers", true },        // quest givers of the player's hold (SkyrimNet's quest leads)
            { "wcLocals", 1 },                // merchants, trainers, services: 0 none, 1 of the player's hold, 2 all Skyrim
            { "wcAscii", true },
            { "wcTitles", true },
            { "wcFlare", true },              // renown tiers: names flare in the hum (Kindled, Resonant, Aetherium)
            { "wcFlareNotices", true },       // the Network says when someone's flare rises
            { "wcFlareFx", 1.0 },             // your flare's effect: the 1st, 2nd or 3rd your tier offers
            { "wcReactions", true },          // likes, dislikes and hype boosts on World posts (renown comes from them)
            { "wcReactMinutes", 3.0 },        // how often people of the channel react (a model turn; sooner after your post)
            { "wcNpcHype", true },            // people of the channel boost posts they like from their day's hype
            { "wcNsfw", false },              // adult talk in World chat: swearing, crude jokes, adult subjects (children leave the channel)
            { "wcFollowersSee", true },
            { "wcTalkChance", 20.0 },         // % of posts by you or someone beside you that come up out loud in talk (0 = never)       // followers see your world chat: your posts and whispers, and what is written to you
            { "wcPanel", true },              // your panel at one end of the chat window: avatar, flare, renown, likes and hype
            { "wcPanelSide", "right" },       // which end: right or left
            { "wcAvatars", true },            // avatars: a Phantasm portrait of you and of each of the channel's people near you
            { "wcDeeds", true },              // deeds (foes slain, quests finished, places cleared, dragon souls) earn renown, told as news
            { "wcBadges", true },             // faction badges beside names
            { "wcPictures", true },           // meme pictures (taken with Phantasm), posted now and then
            { "wcPictureCount", 12 },         // pictures each NPC gets
            { "wcPictureChance", 45 },        // % of turns whose writers are offered their pictures             // a title in front of a name in the box: Jarl Balgruuf the Greater
            { "wcHashtags", true },           // hashtag memes now and then: #ulfricsucks, #sweetrollgate
            { "wcPromptRoster", 80 },         // most people listed in a World chat prompt (a sample of a bigger channel)              // ASCII and kaomoji faces: ¯\_(ツ)_/¯, (╯°□°)╯︵ ┻━┻, ಠ_ಠ
            { "wcAdded", json::array() },     // names added from the menu
            { "wcRemoved", json::array() },   // names taken out from the menu
            { "prefillHistory", true },
            { "prefillCount", 30 },
            { "maxMessages", 300 },
            { "captureGameSubtitles", true },
            { "captureNotifications", true },
            { "logLevel", "info" },          // "debug" also traces keys, sends, SN answers and captured lines
            { "page",
                { { "layout", { { "x", 0.015 }, { "y", 0.55 }, { "w", 0.21 }, { "h", 0.23 } } },
                  { "filters",
                      { { "sn_npc", true }, { "sn_player", true }, { "sn_narration", true }, { "sn_thought", true },
                        { "game_dialogue", true }, { "game_floating", true }, { "notification", true },
                        { "system", true }, { "world", true }, { "whisper", true } } },
                  { "style",
                      { { "fontSize", 11 }, { "font", "serif" }, { "textOpacity", 1.0 }, { "textOutline", 0.7 },
                        { "bgIdle", 0.30 }, { "bgFocus", 0.80 },
                        { "fadeAfter", 0 }, { "showTimestamps", false } } },
                  // Tabs (General, World, FMR, Split) and the Split tab's divider. Per-tab "styles" and "backdrops" are not
                  // defaulted here: the page seeds them from "style" the first time, so older settings carry over.
                  { "tab", "general" },
                  { "split", 0.5 },
                  { "splitSwap", false },
                  { "fmr", { { "enabled", true }, { "nearDays", 3 }, { "nearbyMeters", 50 }, { "labels", "both" } } },
                  // Hide while Ultimate Immersion Toggle has the UI hidden (when that mod is installed).
                  { "uit", { { "hide", true } } },
                  // Emojis in chat lines, one switch per element.
                  { "emoji",
                      { { "spoken", true }, { "thought", true }, { "narration", true }, { "ambient", true },
                        { "notification", true }, { "system", true }, { "emotion", true }, { "voice", true } } } } }
        };
    }

    // Defaults first, file on top: objects merge key by key, anything else replaces.
    void MergeInto(json& base, const json& over)
    {
        if (!over.is_object()) return;
        for (auto it = over.begin(); it != over.end(); ++it) {
            if (base.contains(it.key()) && base[it.key()].is_object() && it.value().is_object()) {
                MergeInto(base[it.key()], it.value());
            } else {
                base[it.key()] = it.value();
            }
        }
    }

    void MergeIntoCfg(const json& a_over) { MergeInto(g_cfg, a_over); }

    // Merges a settings file over g_cfg; false when there is none (or it is not JSON).
    bool ReadInto(const std::filesystem::path& a_path)
    {
        try {
            std::ifstream in(a_path, std::ios::binary);
            if (!in) return false;
            MergeIntoCfg(json::parse(in, nullptr, true, true));   // comments allowed
            return true;
        } catch (const std::exception& e) {
            logger::warn("Config: {} is not valid JSON ({}); not used", a_path.string(), e.what());
            return false;
        }
    }

    void WriteLocked()
    {
        try {
            std::ofstream out(kPath, std::ios::binary | std::ios::trunc);
            out << Util::Dump(g_cfg, 2);
        } catch (const std::exception& e) {
            logger::warn("Config: could not write {}: {}", kPath.string(), e.what());
        }
    }

    void ApplyLogLevelLocked()
    {
        const auto level = Util::Lower(g_cfg.value("logLevel", std::string("info")));
        const auto spdLevel = level == "debug" || level == "trace" ? spdlog::level::debug : spdlog::level::info;
        if (auto log = spdlog::default_logger()) {
            log->set_level(spdLevel);
            log->flush_on(spdLevel);   // every line reaches the file, even if the game crashes right after
        }
    }

    template <class T>
    T Value(const char* key)
    {
        std::lock_guard lk(g_mutex);
        try {
            return g_cfg.at(key).get<T>();
        } catch (...) {
            return Defaults().at(key).get<T>();
        }
    }
}

namespace Config
{
    void Load()
    {
        std::lock_guard lk(g_mutex);
        g_cfg = Defaults();
        if (!ReadInto(kPath)) {
            if (ReadInto(kOldPath)) {
                logger::info("Config: settings taken over from SNChatbox.json (older versions); from now on they are kept in {}", kPath.string());
            }
            WriteLocked();   // creates the settings file outside the mod's folder
        }

        ApplyLogLevelLocked();
        logger::info("Config loaded (openKey {}, logLevel '{}')", g_cfg.value("openKey", 28), g_cfg.value("logLevel", std::string("info")));
    }

    void SavePage(const json& page)
    {
        std::lock_guard lk(g_mutex);
        json allowed = json::object();
        for (const char* key : { "layout", "filters", "style", "styles", "backdrops", "fmr", "emoji", "uit" }) {
            if (page.contains(key) && page[key].is_object()) allowed[key] = page[key];
        }
        if (page.contains("tab") && page["tab"].is_string()) {
            const auto tab = page["tab"].get<std::string>();
            if (tab == "general" || tab == "world" || tab == "fmr" || tab == "split") allowed["tab"] = tab;
        }
        if (page.contains("palette") && page["palette"].is_string()) {
            const auto pal = page["palette"].get<std::string>();
            if (pal == "wow" || pal == "classic") allowed["palette"] = pal;
        }
        if (page.contains("splitSwap") && page["splitSwap"].is_boolean()) allowed["splitSwap"] = page["splitSwap"];
        if (page.contains("split") && page["split"].is_number()) {
            allowed["split"] = std::clamp(page["split"].get<double>(), 0.15, 0.85);
        }
        MergeInto(g_cfg["page"], allowed);
        WriteLocked();
    }

    json Values()
    {
        std::lock_guard lk(g_mutex);
        json out = g_cfg;
        out.erase("page");
        return out;
    }

    json Get(const std::string& key)
    {
        {
            std::lock_guard lk(g_mutex);
            if (g_cfg.contains(key)) return g_cfg[key];
        }
        const auto defaults = Defaults();
        return defaults.contains(key) ? defaults[key] : json();
    }

    void Set(const std::string& key, const json& value)
    {
        const auto defaults = Defaults();
        if (key == "page" || !defaults.contains(key)) return;
        const auto& d = defaults[key];
        const bool sameKind = (d.is_boolean() && value.is_boolean()) || (d.is_number() && value.is_number()) ||
                              (d.is_string() && value.is_string()) || (d.is_array() && value.is_array());
        if (!sameKind) return;
        std::lock_guard lk(g_mutex);
        if (g_cfg.contains(key) && g_cfg[key] == value) return;
        g_cfg[key] = value;
        WriteLocked();
        if (key == "logLevel") ApplyLogLevelLocked();
        logger::info("Config: {} set to {} (in-game menu)", key, Util::Dump(value));
    }

    json PageSettings()
    {
        std::lock_guard lk(g_mutex);
        return g_cfg.value("page", json::object());
    }

    int   OpenKey() { return Value<int>("openKey"); }
    bool  PauseGame() { return Value<bool>("pauseGame"); }
    bool  OpenInDialogue() { return Value<bool>("openInDialogue"); }
    bool  CloseAfterSend() { return Value<bool>("closeAfterSend"); }
    bool  PlayerTTS() { return Value<bool>("playerTTS"); }
    float TargetMaxDistance() { return Value<float>("targetMaxDistance"); }
    float FloatingMaxDistance() { return Value<float>("floatingMaxDistance"); }
    bool  HideInMenus() { return Value<bool>("hideInMenus"); }
    bool  OthersOnTop() { return Value<bool>("othersOnTop"); }
    bool  PrefillHistory() { return Value<bool>("prefillHistory"); }
    int   PrefillCount() { return Value<int>("prefillCount"); }
    int   MaxMessages() { return std::clamp(Value<int>("maxMessages"), 20, 2000); }
    bool  CaptureGameSubtitles() { return Value<bool>("captureGameSubtitles"); }
    bool  CaptureNotifications() { return Value<bool>("captureNotifications"); }
}
