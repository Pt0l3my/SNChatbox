#include "SNChatbox.h"

// Ultimate Immersion Toggle support: hides the box while that mod's hotkey has the UI hidden.
//
// The mod is a Papyrus script (Luca_HideUIConfigMenu, on its quest UltimateImmersionToggle.esp|D63) whose hotkey runs
// HideHUD(), which flips the script's own hudHidden variable and fades the HUD menus. That variable is read here through
// the Papyrus VM, four times a second on the game thread; nothing in the mod is changed.

namespace
{
    using namespace std::chrono_literals;

    // SNC:UIT-HUDHIDDEN: the plugin, quest script and variable read here.
    constexpr auto kPluginFile = "UltimateImmersionToggle.esp";
    constexpr auto kScript = "Luca_HideUIConfigMenu";
    constexpr RE::FormID kQuestId = 0xD63;

    std::atomic<bool> g_detected{ false };
    std::atomic<bool> g_enabled{ true };
    std::atomic<bool> g_worldReady{ false };
    std::atomic<bool> g_pollStarted{ false };
    std::vector<RE::TESQuest*> g_quests;   // the plugin's quests, its known one first
    RE::TESQuest* g_quest = nullptr;        // the one carrying the script, once seen
    bool g_lastHidden = false;

    // Game thread.
    void Poll()
    {
        if (!g_detected.load() || !g_worldReady.load()) return;
        bool hidden = false;
        if (g_enabled.load()) {
            auto script = Util::BoundScript(g_quest, kScript);
            for (std::size_t i = 0; !script && i < g_quests.size(); ++i) {
                if ((script = Util::BoundScript(g_quests[i], kScript))) g_quest = g_quests[i];
            }
            const auto* var = script ? script->GetVariable(RE::BSFixedString("hudHidden")) : nullptr;
            hidden = var && var->IsBool() && var->GetBool();
        }
        if (hidden != g_lastHidden) {
            g_lastHidden = hidden;
            logger::info("Ultimate Immersion Toggle: UI {}; box {}", hidden ? "hidden" : "shown", hidden ? "hidden" : "shown");
        }
        UIState::SetImmersionHidden(hidden);
    }
}

namespace Immersion
{
    void Init()
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        const auto* file = dh ? dh->LookupModByName(kPluginFile) : nullptr;
        if (!file) return;
        // Its known quest first; a later version may move it, so the poll also tries the plugin's other quests.
        if (auto* q = dh->LookupForm<RE::TESQuest>(kQuestId, kPluginFile)) g_quests.push_back(q);
        for (auto* q : dh->GetFormArray<RE::TESQuest>()) {
            if (q && q->GetFile(0) == file && (g_quests.empty() || q != g_quests.front())) g_quests.push_back(q);
        }
        if (g_quests.empty()) {
            logger::warn("Ultimate Immersion Toggle: {} is loaded but has no quest; not following it", kPluginFile);
            return;
        }
        g_detected = true;
        logger::info("Ultimate Immersion Toggle detected");
    }

    bool Detected() { return g_detected.load(); }

    void ApplySettings()
    {
        const auto page = Config::PageSettings();
        bool enabled = true;
        if (page.contains("uit") && page["uit"].is_object() && page["uit"].contains("hide") && page["uit"]["hide"].is_boolean()) {
            enabled = page["uit"]["hide"].get<bool>();
        }
        if (g_enabled.exchange(enabled) != enabled) logger::info("Ultimate Immersion Toggle: hide with it {}", enabled ? "on" : "off");
    }

    void StartPolling()
    {
        if (!g_detected.load() || g_pollStarted.exchange(true)) return;
        std::thread([]() {
            while (true) {
                std::this_thread::sleep_for(250ms);
                if (!g_worldReady.load()) continue;
                if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask(Poll);
            }
        }).detach();
    }

    void SetWorldReady(bool ready)
    {
        g_worldReady = ready;
        if (!ready) {
            g_lastHidden = false;
            UIState::SetImmersionHidden(false);   // the next save's own state is read once it is loaded
        }
    }
}
