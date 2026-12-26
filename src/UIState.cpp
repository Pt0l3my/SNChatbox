#include "SNChatbox.h"

// Open/close bookkeeping. Everything here runs on the game thread (input sink, SKSE tasks, Magelight GameThread
// events), so plain flags would do; atomics keep a stray read from another thread harmless.
//
// The old ChatBox "Enter flips back" problem came from the key that opens the box also reaching the text field
// and closing it again. Here the open is a single key-down edge, the page ignores Enter for its first 200 ms and
// any auto-repeat, and a fresh close blocks reopening for 350 ms.

namespace
{
    using clock = std::chrono::steady_clock;

    std::atomic<bool> g_open{ false };
    std::atomic<bool> g_pending{ false };
    std::atomic<bool> g_pageReady{ false };
    std::atomic<bool> g_menuHidden{ false };
    std::atomic<bool> g_immersionHidden{ false };   // Ultimate Immersion Toggle has the UI hidden
    std::atomic<bool> g_snsextrasHidden{ false };   // the SNSextras page is open
    std::atomic<bool> g_othersHidden{ false };      // another mod's menu or window is up (othersOnTop)
    std::atomic<bool> g_snapHidden{ false };        // out of the player's screenshot for a moment (Snap)
    clock::time_point g_lastClose{};
    clock::time_point g_pendingSince{};

    constexpr auto kReopenCooldown = 350ms;

    // A menu hides the box outright; Ultimate Immersion Toggle hides it only while it is not open for typing, so
    // Enter still opens it there and it goes away again when closed.
    void ApplyVisibility()
    {
        auto* host = Hosts::Get();
        if (!host) return;
        const bool typing = g_open.load() || g_pending.load();
        host->SetVisible(!g_snapHidden.load() && !g_menuHidden.load() && !g_snsextrasHidden.load() &&
                         !(g_immersionHidden.load() && !typing) && !(g_othersHidden.load() && !typing));
    }
    constexpr auto kPendingTimeout = 2s;

    // Why the game state does not allow opening right now, or nullptr when it does.
    const char* EngineBlocksOpen()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) return "no player loaded";
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return "UI not ready";
        if (ui->GameIsPaused()) return "game paused (a menu is open)";
        if (ui->IsMenuOpen(RE::Console::MENU_NAME)) return "console open";
        if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) return "main or loading menu";
        if (!Config::OpenInDialogue() && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return "dialogue menu (openInDialogue is off)";
        if (auto* cm = RE::ControlMap::GetSingleton(); cm && cm->GetRuntimeData().textEntryCount > 0) return "another text field has input";
        return nullptr;
    }

    json InitPayload(Host* host, const std::string& role)
    {
        return { { "settings", Config::PageSettings() }, { "messages", Chat::Backlog() }, { "player", Util::PlayerName() },
            { "host", host->Name() }, { "sn", SkyNet::Available() }, { "role", role }, { "fmr", FMR::Detected() }, { "uit", Immersion::Detected() },
            { "world", WorldChat::Enabled() },
            { "open", role != "feed" && g_open.load() } };
    }
}

namespace UIState
{
    // While the box has input the game gets none, so when it is not paused its idle camera (auto-vanity: after a while
    // without input it starts circling the player) takes over while you type. Held off from opening to closing; the
    // idle countdown starts over after.
    namespace
    {
    std::optional<bool> g_autoVanity;   // game thread: the game's own switch while the box holds it off

    void HoldIdleCamera(bool a_hold)
    {
        Util::RunOnGameThread([a_hold]() {
            auto* cam = RE::PlayerCamera::GetSingleton();
            if (!cam) return;
            auto& d = cam->GetRuntimeData2();
            if (a_hold) {
                if (!g_autoVanity) g_autoVanity = d.allowAutoVanityMode;
                d.allowAutoVanityMode = false;
                if (cam->currentState && cam->currentState->id == RE::CameraState::kAutoVanity) {
                    cam->ForceThirdPerson();
                    logger::info("The game's idle camera was circling the player; back behind them while the box is open");
                }
            } else if (g_autoVanity) {
                d.allowAutoVanityMode = *g_autoVanity;
                g_autoVanity.reset();
                float delay = 120.0f;
                if (auto* gmst = RE::GameSettingCollection::GetSingleton()) {
                    if (auto* s = gmst->GetSetting("fAutoVanityModeDelay"); s && s->GetType() == RE::Setting::Type::kFloat) {
                        delay = s->GetFloat();
                    }
                }
                d.idleTimer = std::max(d.idleTimer, delay);
            }
        });
    }
    }

    bool TryOpen()
    {
        auto* host = Hosts::Get();
        const auto refuse = [](const char* why) { logger::debug("Open key: not opening ({})", why); return false; };
        if (!host) return refuse("no UI host");
        if (!g_pageReady.load()) return refuse("page not loaded yet");
        const auto now = clock::now();
        if (g_pending.load()) {
            if (now - g_pendingSince < kPendingTimeout) return refuse("already opening");
            logger::warn("{} never answered the last open request; trying again", host->Name());
            g_pending = false;
        }
        if (g_open.load()) return refuse("already open");
        if (now - g_lastClose < kReopenCooldown) return refuse("just closed");
        if (g_menuHidden.load()) return refuse("hidden by a menu");
        if (g_snsextrasHidden.load()) return refuse("the SNSextras page is open");
        if (g_othersHidden.load()) return refuse("another mod's menu or window is open");
        if (const char* why = EngineBlocksOpen()) return refuse(why);
        if (host->OtherUIActive()) return refuse("another page has input (SN chat, a dashboard, another mod)");

        logger::debug("Open key: opening");
        g_pending = true;
        g_pendingSince = now;
        if (g_immersionHidden.load()) ApplyVisibility();   // show it to type into
        host->Focus(Config::PauseGame());
        return true;
    }

    void Close()
    {
        auto* host = Hosts::Get();
        if (!host || (!g_open.load() && !g_pending.load())) return;
        host->Unfocus();
    }

    bool IsOpen() { return g_open.load(); }

    void OnFocused()
    {
        logger::debug("Box has input");
        g_pending = false;
        g_open = true;
        HoldIdleCamera(true);
        if (auto* host = Hosts::Get()) {
            json names = json::array();
            for (auto& n : SkyNet::NearbyNames()) names.push_back(std::move(n));
            host->Call("cbFocus", Util::Dump({ { "names", names } }));
        }
    }

    void OnUnfocused()
    {
        if (g_open.load() || g_pending.load()) logger::debug("Box closed");
        g_pending = false;
        g_open = false;
        HoldIdleCamera(false);
        g_lastClose = clock::now();
        if (auto* host = Hosts::Get()) host->Call("cbBlur", "");
        if (g_immersionHidden.load()) ApplyVisibility();   // hidden again after typing
    }

    void OnPage(const std::string& command, const std::string& arg, const std::string& role)
    {
        auto* host = Hosts::Get();
        if (!host) return;
        if (command == "ready") {
            logger::info("Page loaded ({}, {} view), {} line(s) in the log", host->Name(), role, Chat::Backlog().size());
            if (role != "feed") g_pageReady = true;   // the view that takes input decides whether Enter can open
            host->CallRole(role, "cbInit", Util::Dump(InitPayload(host, role)));
            if (FMR::Detected()) host->CallRole(role, "cbFmr", FMR::Snapshot());
            WorldChat::PushPage();   // the channel's list, for the name menu, /who and Tab completion
            ApplyVisibility();
            return;
        }
        if (role == "feed") {
            if (command == "log") logger::warn("page (feed): {}", arg);
            return;   // the feed takes no input; nothing else from it is expected
        }
        if (command == "send" || command == "world") {
            if (!g_open.load()) {
                logger::debug("Ignored a send that arrived after the box closed");
                return;
            }
            // The World channel: the page's channel, or WoW's /1 and /world in front of the line; /w, /whisper,
            // /t and /tell whisper (the page sends those as "whisper" when World chat is on), /r replies.
            std::string text = arg;
            std::string type = "chat";
            std::string pic;   // a picture the player took (Snap), posted with the words
            std::uint32_t re = 0;   // the post a comment answers (the picture view, 1.13.0)
            bool world = command == "world";
            if (world && !text.empty() && text.front() == '{') {   // the page: {type, text, pic}
                try {
                    const auto j = json::parse(text);
                    type = j.value("type", std::string("chat"));
                    text = j.value("text", std::string{});
                    pic = j.value("pic", std::string{});
                    if (!pic.empty() && !Snap::Owns(pic)) pic.clear();
                    if (const auto r = j.find("re"); r != j.end() && r->is_number_unsigned()) re = r->get<std::uint32_t>();
                } catch (...) {
                    logger::warn("page sent a World line that is not JSON");
                }
            }
            const auto lower = Util::Lower(text);
            static constexpr std::pair<const char*, const char*> kPrefixes[] = { { "/world ", "chat" }, { "/1 ", "chat" },
                { "/chat ", "chat" }, { "/2 ", "trade" }, { "/trade ", "trade" }, { "/3 ", "lfm" }, { "/lfm ", "lfm" },
                { "/4 ", "lfg" }, { "/lfg ", "lfg" }, { "/5 ", "defense" }, { "/defense ", "defense" }, { "/6 ", "guild" },
                { "/guild ", "guild" } };
            for (const auto& [prefix, t] : kPrefixes) {
                if (lower.starts_with(prefix)) {
                    world = true;
                    type = t;
                    text = text.substr(std::strlen(prefix));
                    break;
                }
            }
            bool done = false;
            if (!world) {
                for (const char* prefix : { "/w ", "/whisper ", "/t ", "/tell " }) {
                    if (lower.starts_with(prefix)) {
                        WorldChat::WhisperCommand(text.substr(std::strlen(prefix)));
                        done = true;
                        break;
                    }
                }
                if (!done && lower.starts_with("/r ")) {
                    WorldChat::Reply(text.substr(3));
                    done = true;
                }
            }
            if (done) {
            } else if (world) {
                WorldChat::PlayerSays(text, type, pic, re);
            } else {
                SkyNet::HandleInput(text);
            }
            if (Config::CloseAfterSend()) Close();
        } else if (command == "whisper") {
            if (!g_open.load()) return;
            try {
                const auto j = json::parse(arg);
                WorldChat::PlayerWhispers(j.value("to", std::string{}), j.value("text", std::string{}));
            } catch (...) {
                logger::warn("page sent a whisper that is not JSON");
            }
            if (Config::CloseAfterSend()) Close();
        } else if (command == "snap") {
            Snap::Begin();
        } else if (command == "snapcut") {
            Snap::Cut(arg);
        } else if (command == "snapcancel") {
            Snap::Cancel("the page");
        } else if (command == "snapdrop") {
            Snap::Drop(arg);
        } else if (command == "wcreact") {
            WorldChat::PlayerReacts(arg);
        } else if (command == "wcignore") {
            WorldChat::Ignore(arg);
        } else if (command == "wcunignore") {
            WorldChat::Unignore(arg);
        } else if (command == "close") {
            Close();
        } else if (command == "settings") {
            try {
                Config::SavePage(json::parse(arg));
                host->Call("cbSettings", Util::Dump(Config::PageSettings()));   // the feed follows the input view
                FMR::ApplySettings();
                Immersion::ApplySettings();
                logger::debug("Layout/filters/style saved");
            } catch (const std::exception& e) {
                logger::warn("Page settings were not JSON: {}", e.what());
            }
        } else if (command == "clear") {
            logger::debug("Log cleared from the page");
            Chat::Clear();
        } else if (command == "log") {
            logger::warn("page: {}", arg);
        } else {
            logger::warn("page sent an unknown command '{}'", command);
        }
    }

    void OnPageRaw(const std::string& raw, const std::string& role)
    {
        const auto sep = raw.find('\x1f');
        if (sep == std::string::npos) return;
        const auto command = raw.substr(0, sep);
        Util::Safely("A page message", [&] { OnPage(command, raw.substr(sep + 1), role); });
    }

    void SetMenuHidden(bool hidden)
    {
        if (g_menuHidden.exchange(hidden) == hidden) return;
        if (hidden) Close();
        ApplyVisibility();
    }

    // The SNSextras page hides the box outright while it is open (its hair mode needs the screen), like a menu.
    void SetSNSextrasHidden(bool hidden)
    {
        if (g_snsextrasHidden.exchange(hidden) == hidden) return;
        logger::info("SNSextras page {}; box {}", hidden ? "open" : "closed", hidden ? "hidden" : "shown");
        if (hidden) Close();
        ApplyVisibility();
    }

    void SetOthersHidden(const std::string& why)
    {
        const bool hidden = !why.empty();
        if (g_othersHidden.exchange(hidden) == hidden) return;
        logger::debug("Box {} ({})", hidden ? "steps aside" : "back", hidden ? why : "nothing else is up");
        ApplyVisibility();
    }

    void HideForSnap(bool hidden)
    {
        if (g_snapHidden.exchange(hidden) == hidden) return;
        ApplyVisibility();
    }

    void SetImmersionHidden(bool hidden)
    {
        if (g_immersionHidden.exchange(hidden) == hidden) return;
        ApplyVisibility();
    }

    void OnPreLoad()
    {
        Close();
        g_pending = false;
        SetSNSextrasHidden(false);   // a load closes that page too
    }
}
