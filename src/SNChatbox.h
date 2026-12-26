#pragma once
// Module interfaces for SN Chatbox. One header keeps the moving parts visible:
//
//   GameCapture --+
//   SkyNet -------+--> Chat (history, dedupe) --> Host (Magelight UI views) --> page
//   Input (Enter) ----> UIState (open/close) ---> Host focus
//   page messages ----> UIState::OnPage (game thread) --> SkyNet::HandleInput / Config::SavePage

namespace Util
{
    // Game strings are not always UTF-8 (localized installs): replace bad bytes instead of throwing.
    inline std::string Dump(const json& j, int indent = -1)
    {
        return j.dump(indent, ' ', false, json::error_handler_t::replace);
    }
    bool OnMainThread();
    // Runs a task, a worker's body or a callback with every exception caught and logged: an uncaught one in an SKSE task
    // or a detached thread ends the game (1.12.0's whisper crash was a json type_error thrown in the world chat's tick).
    template <class F>
    void Safely(const char* a_what, F&& a_fn) noexcept
    {
        try {
            a_fn();
        } catch (const std::exception& e) {
            logger::error("{} failed: {}", a_what, e.what());
        } catch (...) {
            logger::error("{} failed: unknown error", a_what);
        }
    }
    // A detached worker thread whose body runs through Safely.
    template <class F>
    void Spawn(const char* a_what, F&& a_fn)
    {
        std::thread([a_what, fn = std::forward<F>(a_fn)]() mutable { Safely(a_what, fn); }).detach();
    }
    // An SKSE task whose body runs through Safely.
    template <class F>
    void Task(const char* a_what, F&& a_fn)
    {
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([a_what, fn = std::forward<F>(a_fn)]() mutable { Safely(a_what, fn); });
        }
    }
    // Reads a field of a json object without throwing: the fallback when j is not an object (null included), the key
    // is missing or the value has another type.
    std::string JStr(const json& j, const char* key, std::string fallback = {});
    bool JBool(const json& j, const char* key, bool fallback = false);
    // Runs fn on the game thread: inline when already there, else as an SKSE task. Never call from inside a
    // Magelight render-thread callback (use the host's own poster there).
    void RunOnGameThread(std::function<void()> fn);
    std::string Trim(std::string_view s);
    std::string Lower(std::string_view s);
    // Text from game data (names, items, places, subtitles) as UTF-8: kept when it already is, else read as
    // Windows-1252, the code page of English and most Western plugins ("Arcadia's Cauldron" with a curly apostrophe).
    std::string GameText(std::string_view s);
    std::string PlayerName();
    float DistanceToPlayer(RE::TESObjectREFR* ref);
    // The instance of a Papyrus script attached to a form (a quest), or null. Game thread.
    RE::BSTSmartPointer<RE::BSScript::Object> BoundScript(RE::TESForm* form, const char* script);
}

namespace Config
{
    void Load();
    void SavePage(const json& page);   // merges the page's own section (layout, tabs, styles, filters, fmr) and writes the file
    json PageSettings();               // what the page gets at init
    json Values();                     // every setting but the page's own section (for the in-game menu)
    json Get(const std::string& key);  // one of those (its default when missing); any thread
    bool OthersOnTop();                // other mods' UI draws over the box, and it steps aside for their menus
    void Set(const std::string& key, const json& value);   // one of those, saved at once; any thread

    int   OpenKey();
    bool  PauseGame();
    bool  OpenInDialogue();
    bool  CloseAfterSend();
    bool  PlayerTTS();
    float TargetMaxDistance();
    float FloatingMaxDistance();
    bool  HideInMenus();
    bool  PrefillHistory();
    int   PrefillCount();
    int   MaxMessages();
    bool  CaptureGameSubtitles();
    bool  CaptureNotifications();
}

// The settings in SKSE Menu Framework's menu (when that mod is installed). kDataLoaded.
namespace Menu
{
    void Register();
    bool WindowOpen();   // a SKSE Menu Framework window that blocks input is open (false without that mod)
    std::string KeyName(std::uint32_t code);   // a DirectInput scan code's name ("Enter")
}

namespace Chat
{
    // Categories the page filters on.
    inline constexpr auto kSnNpc = "sn_npc";
    inline constexpr auto kSnPlayer = "sn_player";
    inline constexpr auto kSnNarration = "sn_narration";
    inline constexpr auto kSnThought = "sn_thought";
    inline constexpr auto kGameDialogue = "game_dialogue";
    inline constexpr auto kGameFloating = "game_floating";
    inline constexpr auto kNotification = "notification";
    inline constexpr auto kSystem = "system";
    inline constexpr auto kWorld = "world";   // the World channel (WorldChat); target "you" or "divine" marks the poster
    inline constexpr auto kWhisper = "whisper";   // World chat whispers; speaker = the other person, target "to" (yours)
                                                  // or "from" (theirs), ":divine" added for a Prince or a Divine

    // Thread-safe. Drops a line the same speaker said within the last few seconds (SN and the game can both
    // report one line; the player's own line is echoed locally and comes back as an SN event).
    void Add(std::string_view category, std::string_view speaker, std::string_view text,
             std::string_view target = {}, bool old = false);
    void System(std::string_view text);
    void Clear();
    json Backlog();
}

class Host
{
public:
    virtual ~Host() = default;
    virtual const char* Name() const = 0;
    virtual bool Create() = 0;
    virtual void Call(const char* fn, const std::string& arg) = 0;   // window.<fn>(arg) on every view; any thread
    // window.<fn>(arg) on one view: "feed" / "input" (Magelight's two views).
    virtual void CallRole(const std::string& role, const char* fn, const std::string& arg) = 0;
    virtual void Focus(bool pauseGame) = 0;                          // game thread
    virtual void Unfocus() = 0;                                       // game thread
    virtual void SetVisible(bool visible) = 0;                        // game thread
    virtual bool OtherUIActive() = 0;                                 // another page holds input
    // Below other mods' pages (true) or at the host's own place (false). The box being typed into stays on top. Game thread.
    virtual void SetBelowOthers(bool below) = 0;
};

namespace Hosts
{
    Host* CreateMagelight();   // nullptr when Magelight UI is absent or too old
    Host* Get();
    void Set(Host* host);
    std::string PagePathAbsolute();             // UTF-8: Data/Magelight/SNChatbox/index.html
}

namespace UIState
{
    bool TryOpen();                                  // game thread (input sink); false when refused at once
    void Close();                                    // game thread
    bool IsOpen();
    void OnFocused();                                // host says the page has input
    void OnUnfocused();                              // host says it lost it (Escape, load, release)
    // role: which page sent it ("feed", "input" or "single"). Game thread.
    void OnPage(const std::string& command, const std::string& arg, const std::string& role);
    void SetMenuHidden(bool hidden);                 // game thread
    void SetImmersionHidden(bool hidden);            // game thread: Ultimate Immersion Toggle has the UI hidden
    void SetSNSextrasHidden(bool hidden);            // game thread: the SNSextras page is open
    void SetOthersHidden(const std::string& why);    // game thread: another mod's menu or window is up ("" = none)
    void HideForSnap(bool hidden);                   // game thread: out of the player's screenshot for a moment
    void OnPreLoad();
    // The page's one listener channel. Both hosts install window.sncb for it; the page calls
    // window.sncb("<command>\x1f<payload>") with command = ready | send | close | settings | clear.
    inline constexpr auto kChannel = "sncb";
    // Splits a tagged page message and runs it. Game thread.
    void OnPageRaw(const std::string& raw, const std::string& role);
}

namespace SkyNet
{
    void Init();                                     // kDataLoaded
    bool Available();
    void Prefill();                                  // after a load; runs on a worker thread
    void HandleInput(const std::string& text);       // game thread
    std::vector<std::string> NearbyNames();          // game thread, for @ autocomplete
}

namespace GameCapture
{
    void InstallHooks();                             // kDataLoaded
    void StartPolling();
    void SetWorldReady(bool ready);
}

namespace FMR
{
    // Fertility Mode Reloaded's tracking report for the page's FMR tab (window.cbFmr). Read through the Papyrus VM.
    void Init();                                     // kDataLoaded, after Config::Load
    bool Detected();                                 // Fertility Mode.esm is loaded
    void ApplySettings();                            // reads page.fmr.enabled; game thread
    void StartPolling();                             // every 2 s while the world is up and tracking is on
    void SetWorldReady(bool ready);
    std::string Snapshot();                          // the last report, for a page that just loaded
}

namespace Immersion
{
    // Ultimate Immersion Toggle: hides the box while its hotkey has the UI hidden (page.uit.hide).
    void Init();                                     // kDataLoaded, after Config::Load
    bool Detected();
    void ApplySettings();
    void StartPolling();                             // four times a second while the world is up
    void SetWorldReady(bool ready);
}

namespace WorldChat
{
    // The World channel: Skyrim's notable people chat like a World of Warcraft world chat, through SkyrimNet custom
    // prompts. Settings are the wc* keys (and worldChat) in SNChatbox_Settings.json, in SKSE Menu Framework's menu.
    void Init();                                     // kDataLoaded, after SkyNet::Init
    void SetWorldReady(bool ready);                  // load events (game thread)
    void PlayerSays(const std::string& text, const std::string& type = "chat", const std::string& pic = {}, std::uint32_t re = 0);   // a line the player wrote to World, in a chat type
    void PlayerWhispers(const std::string& to, const std::string& text);   // a whisper to one person (WoW's /w)
    void WhisperCommand(const std::string& rest);    // "Name text" after /w: the longest name in the channel first
    void Reply(const std::string& text);             // WoW's /r: to whoever whispered last
    void Ignore(const std::string& name);            // out of the channel (wcRemoved), with WoW's notice
    void Unignore(const std::string& name);
    bool Enabled();
    void PushPage();                                 // window.cbWorld({enabled, roster, ignored, dead})
    void OnSetting(const std::string& key);          // after Config::Set of a World chat setting; any thread
    struct RosterRow
    {
        std::string name, role, group;
        int flare = 0;                       // flare tier (0 none, 1 to 10)
        std::string badge, badgeColor;       // badge label and colour ("" none)
    };
    std::vector<RosterRow> Roster();                 // as of the last rebuild; any thread
    std::string RowNote();                           // a warning about World chat's LLM row ("" = none)
    json FlareStatus();                              // the player's flare and badges, the most renowned (for the menu)
    void PlayerReacts(const std::string& json);      // the page: {id, r: like | dislike | boost, b: boost kind}
    std::vector<std::string> Dead();
    std::string MenuNote();
    void Add(const std::string& name);
    void AddCrosshair();
    void Remove(const std::string& name);
    void Restore(const std::string& name);
    void ClearDead();
    void OnSave(SKSE::SerializationInterface* intfc);
    void OnLoad(SKSE::SerializationInterface* intfc);
    void OnRevert(SKSE::SerializationInterface* intfc);
}

namespace Pictures
{
    // Meme pictures of NPCs, taken with Phantasm while they are near and kept on disk (Pictures.cpp).
    struct Pic
    {
        std::string id, file, description;   // file: under the page's pictures/ folder
    };
    void Init();                                     // kDataLoaded
    void SetWorldReady(bool ready);
    void Tick(const std::unordered_set<std::string>& wanted);   // game thread; wanted: lower-case names of the channel
    bool Available();                                // Phantasm found and taking pictures
    constexpr unsigned kHoldSnap = 1, kHoldEyes = 2;
    void Hold(unsigned who, bool held);              // no new picture starts while anyone holds (the player's, an eye picture)
    bool AdultNpc(RE::Actor* actor);
    bool InSightOfPlayer(RE::Actor* actor);          // game thread: in the camera's view, nothing in between
    std::string UndressNpc(RE::Actor* actor);        // game thread: a piece or two off for a selfie; what came off, or ""
    void RedressNpc();                               // game thread: back on
    std::vector<Pic> Of(const std::string& name);    // an NPC's pictures; any thread
    std::string Describe(const std::string& file);   // what a picture shows
    void Forget();                                   // every NPC's pictures are taken again
    std::string Status();                            // for the menu
    std::vector<std::pair<std::string, std::vector<Pic>>> All();   // everyone with pictures, by name
    std::string PathOf(const std::string& file);     // a picture's preview for the menu (game-folder relative), "" if none
    std::string FullOf(const std::string& file);     // the picture itself (game-folder relative), "" if gone
    std::string FolderPath();                        // the pictures folder
    std::filesystem::path FolderFs();                // the same, as a path
    std::vector<std::uint8_t> Jpeg(const std::uint8_t* rgba, int w, int h, int quality);   // empty on failure; any thread
    void ForgetPerson(const std::string& name);      // one NPC's pictures are taken again
    void Remove(const std::string& name, const std::string& id);   // one picture out
    std::string AvatarOf(const std::string& name);   // "avatars/<slug>.png" (beside the page) or "" (none yet)
    void ForgetAvatars();                            // every avatar is taken again
    std::size_t AvatarCount();
}

namespace Flare
{
    // Standing in the world chat (Flare.cpp): name colours kept for good, faction badges, renown tiers.
    void Init();                                          // kDataLoaded: the kept colours
    std::string ColorOf(const std::string& name);         // the name's colour, chosen once and kept
    void SaveColorsIfDue(bool now);
    std::string BadgeOf(const std::string& name, const std::string& role, const std::string& group, RE::FormID base);   // game thread
    std::vector<std::string> PlayerBadges();              // game thread
    json BadgeCatalog();                                  // id -> {label, color}
    // Ten tiers: Kindled, Burnished, Resonant, Harmonic, Crowned, Aetherium, Heartsung, Mythic (the mortal limit),
    // Ascendant and Et'Ada (the gods').
    constexpr int kMortalCap = 8;
    void AddRenown(const std::string& name, int points, int standing, int cap = kMortalCap);   // "" = the player
    int Renown(const std::string& name);
    int Tier(int points);                                 // 0 none, 1 to 10
    const char* TierName(int tier);
    int StandingFor(int tier);                            // the score that tier starts at
    int LoreTier(const std::string& name);                // a god's, Prince's, demigod's or legend's tier by lore, else -1
    int NextNeed(int points, int cap = kMortalCap);       // the score of the next tier (0 at the cap)
    json Ladder();                                        // [{tier, title, need}]
    int FxOf(const std::string& name);                    // an NPC's flare effect choice (0 to 2), picked once and kept
    // Hype: lent daily (by in-game day) to spend boosting posts; 10 hype = 1 renown for the post's writer.
    int HypeDaily(int tier);
    int HypeLeft(const std::string& name, int tier, int day);    // "" = the player
    int HypeSpent(const std::string& name, int day);
    bool SpendHype(const std::string& name, int tier, int day, int cost);
    int BoostCount();                                     // Spark, Ember, Soul Gem, Tonal Bolt, Aetherium Star, Thu'um
    const char* BoostId(int i);
    const char* BoostName(int i);
    int BoostCost(int i);
    json SaveHype();
    void LoadHype(const json& hype);
    // What a person's posts received (likes, dislikes, hype), today and in all: {likes, dislikes, hype, likesToday...}.
    void NoteReceived(const std::string& name, int likes, int dislikes, int hype, int day);   // "" = the player
    json ReceivedOf(const std::string& name, int day);
    json SaveReceived();
    void LoadReceived(const json& received);
    std::vector<std::string> FxNames(int tier);           // the effects that tier offers
    std::optional<std::pair<std::string, int>> TakeTierUp();
    std::vector<std::pair<std::string, int>> Top(std::size_t max);
    json Save();
    void Load(const json& renown);
    void Clear();
    void Know(const std::string& name, int tier);
}

namespace Snap
{
    // The picture button by the input: aim, take the screen, cut a part out, have SkyrimNet describe it (Snap.cpp).
    void Begin();                                    // game thread: the page's button
    bool Aiming();                                   // the open key takes the picture now
    void Shoot();                                    // game thread
    void Cancel(const char* why);                    // game thread
    void Cut(const std::string& argJson);            // game thread: {x, y, w, h} as parts of the screen
    void Drop(const std::string& file);              // the page took the attachment off
    bool Owns(const std::string& file);              // a picture the player took
    std::string Describe(const std::string& file);   // what it shows ("" not yet or never); any thread
    // Game thread: a picture from elsewhere (Photo Mode) put in the box's picture slot and described; false when the
    // picture button is in use.
    bool Attach(std::vector<std::uint8_t> rgba, int w, int h, const std::string& from);
}

namespace Eyes
{
    // NPCs near the player take pictures of what they see and selfies, kept per NPC for World chat (Eyes.cpp).
    void SetWorldReady(bool ready);
    void Tick(const std::unordered_set<std::string>& wanted);   // game thread
    std::vector<Pictures::Pic> Of(const std::string& name);     // newest first (ids eye1, eye2..., selfie1, selfie2...)
    std::string Describe(const std::string& file);              // an eye picture's or selfie's description, "" if not one
    std::size_t Count(bool selfies);
    void Forget(bool selfies);                                  // every eye picture (or selfie) deleted
    bool Busy(RE::Actor* actor);                                // game thread: striking a pose for a picture, or in one
    std::string Place(RE::Actor* actor);                        // game thread: "Bee and Barb, Riften"
    std::string When();                                         // game thread: "in the evening, in the rain"
    RE::NiPoint3 Head(RE::Actor* actor);                        // the head bone's place (or about it)
}

namespace Poses
{
    // Faces (Poser Hotkeys face packs such as Nuance, else SNChatbox's own), EnaPoser's poses, a pose's props and the
    // snapped selfie pose (Poses.cpp). Game thread unless noted.
    enum class Use { Selfie, Photo, Typing };
    struct SnapPlan
    {
        RE::NiPoint3 lens;
        std::string gesture;   // "vsign", "thumbsup", "wave" or "" (the free hand as it is)
    };
    std::string FacePacks();                                    // any thread: the packs found, for the menu
    std::size_t FaceCount();                                    // any thread
    std::string PickSelfieFace();                               // any thread: a face's name, "" if none
    bool SetFace(RE::Actor* actor, const std::string& name, bool toLens);
    void ClearFace(RE::Actor* actor);
    bool EnaPoser();                                            // any thread: EnaPoser and its pose list found
    std::vector<std::string> EnaPoses(Use use);                 // any thread: its poses for that use, in the install
    bool Play(RE::Actor* actor, const std::string& animEvent);
    void Stop(RE::Actor* actor);
    std::vector<RE::NiAVObject*> Props(RE::Actor* actor);       // what the pose holds (under the AnimObject nodes)
    std::optional<RE::NiPoint3> PropCenter(RE::Actor* actor);
    void HideProps(RE::Actor* actor, bool hide);
    void ApplySnap(RE::Actor* actor, const SnapPlan& plan);     // a drawn frame of a snapped selfie
}

namespace Slate
{
    // The resonance slate in NPCs' hands while they write or read in World chat (Slate.cpp).
    void SetWorldReady(bool ready);
    void Writes(const std::string& name, std::chrono::steady_clock::time_point at, float seconds);   // any thread: a post at `at`
    void Posted(const std::string& writer, const std::string& text);   // any thread: a post appeared
    void Frame();                                               // game thread, every drawn frame
    bool Holds(RE::Actor* actor);                               // game thread
    bool Free(RE::Actor* actor, float range);                   // game thread: standing, idle, near enough
    void Swap(RE::Actor* actor);                                // game thread: a picture's pose prop becomes the slate
    void Release(RE::Actor* actor);
    void Show(RE::Actor* actor, bool show);
    std::optional<RE::NiPoint3> Where(RE::Actor* actor);       // game thread: the slate's middle, if it is held
    std::string Device();                                       // any thread: "slate", or "phone" (EnaPoser's smartphone)
}

namespace PhotoMode
{
    // powerofthree's Photo Mode: the photos taken in it, offered for World chat when it closes (PhotoMode.cpp).
    void Tick();                                                // game thread, once a second
    std::string Status();                                       // for the menu
}

namespace Screen
{
    // The game's screen, read at its swap chain's Present (Snap.cpp), for the picture button and NPCs' eye pictures.
    using Pixels = std::function<void(std::vector<std::uint8_t> rgba, int w, int h, std::string error)>;
    bool Hook();                                     // game thread: Present hooked (once)
    // An eye picture: the frames the camera hook marks (MarkHopFrame) are counted; the third is read and handed to
    // a_done on a worker thread (RGBA8, or an error). With a_hold none of them is shown. False if busy or unhooked.
    bool BeginHop(bool hold, Pixels done);
    void MarkHopFrame();                             // the camera hook: this frame is drawn from the NPC's eyes
    bool HopActive();
    void EndHop();                                   // give up a hop
    std::vector<std::uint8_t> Fit(const std::vector<std::uint8_t>& rgba, int w, int x, int y, int cw, int ch, int max, int& ow, int& oh);
    std::string Base64Of(const std::vector<std::uint8_t>& bytes);
    bool Write(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes);
}

namespace Input
{
    void Register();                                 // kInputLoaded / kDataLoaded
}
