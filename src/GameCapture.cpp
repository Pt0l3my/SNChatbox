#include "SNChatbox.h"

// Vanilla text:
//  - Subtitles: SubtitleManager holds every subtitle currently active (all speakers, not just the one the HUD
//    shows), so it is read every 150 ms on the game thread and each newly appeared (speaker, line) is logged. A line
//    from the NPC you are in a dialogue menu with is "game_dialogue"; any other is "game_floating". Works whether or
//    not the game's own subtitles are switched on in Settings.
//  - Notifications: HUDMenu::ProcessMessage (vtable slot 4) sees each HUDData message; kNotification carries the
//    corner text. The original function always runs.

namespace
{
    std::atomic<bool> g_worldReady{ false };
    std::atomic<bool> g_pollStarted{ false };
    std::atomic<bool> g_firstSubtitle{ false };
    std::atomic<bool> g_firstNotification{ false };

    struct Seen
    {
        std::uint32_t speaker;
        std::string text;
        bool operator==(const Seen&) const = default;
    };
    std::vector<Seen> g_previous;   // game thread only

    void PollSubtitles()
    {
        if (!g_worldReady.load() || !Config::CaptureGameSubtitles()) return;
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) return;
        auto* mgr = RE::SubtitleManager::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!mgr || !player || !player->Is3DLoaded()) return;

        std::vector<std::pair<RE::ObjectRefHandle, std::string>> active;
        {
            RE::BSSpinLockGuard guard(mgr->lock);
            for (auto& s : mgr->subtitles) {
                const char* t = s.subtitle.c_str();
                if (t && *t) active.emplace_back(s.speaker, t);
            }
        }

        auto* topics = RE::MenuTopicManager::GetSingleton();
        const float maxDist = Config::FloatingMaxDistance();
        std::vector<Seen> current;
        current.reserve(active.size());
        for (auto& [handle, text] : active) {
            Seen key{ handle.native_handle(), text };
            const bool wasThere = std::find(g_previous.begin(), g_previous.end(), key) != g_previous.end();
            auto ref = handle.get();
            if (!ref) continue;
            const bool dialogue = ref->IsPlayerRef() ||
                                  (topics && topics->menuOpen && (handle == topics->speaker || handle == topics->lastSpeaker));
            if (!dialogue && Util::DistanceToPlayer(ref.get()) > maxDist) continue;   // too far: log it if it comes closer
            current.push_back(key);
            if (wasThere) continue;
            const char* name = ref->GetDisplayFullName();
            if (!g_firstSubtitle.exchange(true)) logger::info("Game subtitles are being captured");
            logger::debug("Subtitle [{}] {}: {} chars", dialogue ? "dialogue" : "ambient", name ? name : "?", text.size());
            Chat::Add(dialogue ? Chat::kGameDialogue : Chat::kGameFloating, name ? name : "", text);
        }
        g_previous = std::move(current);
    }

    struct HUDProcessMessage
    {
        static RE::UI_MESSAGE_RESULTS thunk(RE::IMenu* a_this, RE::UIMessage& a_message)
        {
            if (a_message.data && Config::CaptureNotifications()) {
                if (auto* hud = skyrim_cast<RE::HUDData*>(a_message.data); hud && hud->type == RE::HUD_MESSAGE_TYPE::kNotification) {
                    if (const char* t = hud->text.c_str(); t && *t) {
                        if (!g_firstNotification.exchange(true)) logger::info("Notifications are being captured");
                        logger::debug("Notification: {}", t);
                        Chat::Add(Chat::kNotification, "", t);
                    }
                }
            }
            return func(a_this, a_message);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };
}

namespace GameCapture
{
    void InstallHooks()
    {
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_HUDMenu[0] };
        HUDProcessMessage::func = vtbl.write_vfunc(0x4, HUDProcessMessage::thunk);
        logger::info("HUD notification hook installed");
    }

    void StartPolling()
    {
        if (g_pollStarted.exchange(true)) return;
        // A thread of our own posts the poll as an SKSE task, so the read itself runs on the game thread.
        Util::Spawn("GameCapture.cpp:98 worker", []() {
            while (true) {
                std::this_thread::sleep_for(150ms);
                if (!g_worldReady.load()) continue;
                Util::Task("GameCapture.cpp:102 task", PollSubtitles);
            }
        });
    }

    void SetWorldReady(bool ready)
    {
        g_worldReady = ready;
        if (!ready) {
            Util::RunOnGameThread([]() { g_previous.clear(); });
        }
    }
}
