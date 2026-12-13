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
    clock::time_point g_lastClose{};
    clock::time_point g_pendingSince{};

    constexpr auto kReopenCooldown = 350ms;
    constexpr auto kPendingTimeout = 2s;

    bool EngineBlocksOpen()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) return true;
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return true;
        if (ui->GameIsPaused()) return true;
        if (ui->IsMenuOpen(RE::Console::MENU_NAME)) return true;
        if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) return true;
        if (!Config::OpenInDialogue() && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return true;
        if (auto* cm = RE::ControlMap::GetSingleton(); cm && cm->GetRuntimeData().textEntryCount > 0) return true;
        return false;
    }

    json InitPayload(Host* host)
    {
        return { { "settings", Config::PageSettings() }, { "messages", Chat::Backlog() }, { "player", Util::PlayerName() },
            { "host", host->Name() }, { "sn", SkyNet::Available() }, { "open", g_open.load() } };
    }
}

namespace UIState
{
    void TryOpen()
    {
        auto* host = Hosts::Get();
        if (!host || !g_pageReady.load()) return;
        const auto now = clock::now();
        if (g_pending.load()) {
            if (now - g_pendingSince < kPendingTimeout) return;
            g_pending = false;   // the host never answered; let the key try again
        }
        if (g_open.load()) return;
        if (now - g_lastClose < kReopenCooldown) return;
        if (g_menuHidden.load()) return;
        if (EngineBlocksOpen()) return;
        if (host->OtherUIActive()) return;   // SN's own chat, a dashboard, another mod's page

        g_pending = true;
        g_pendingSince = now;
        host->Focus(Config::PauseGame());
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
        g_pending = false;
        g_open = true;
        if (auto* host = Hosts::Get()) {
            json names = json::array();
            for (auto& n : SkyNet::NearbyNames()) names.push_back(std::move(n));
            host->Call("cbFocus", Util::Dump({ { "names", names } }));
        }
    }

    void OnUnfocused()
    {
        g_pending = false;
        g_open = false;
        g_lastClose = clock::now();
        if (auto* host = Hosts::Get()) host->Call("cbBlur", "");
    }

    void OnPage(const std::string& command, const std::string& arg)
    {
        auto* host = Hosts::Get();
        if (!host) return;
        if (command == "ready") {
            g_pageReady = true;
            host->Call("cbInit", Util::Dump(InitPayload(host)));
            host->SetVisible(!g_menuHidden.load());
        } else if (command == "send") {
            if (!g_open.load()) return;   // a stale send after Escape
            SkyNet::HandleInput(arg);
            if (Config::CloseAfterSend()) Close();
        } else if (command == "close") {
            Close();
        } else if (command == "settings") {
            try {
                Config::SavePage(json::parse(arg));
            } catch (const std::exception& e) {
                logger::warn("Page settings were not JSON: {}", e.what());
            }
        } else if (command == "clear") {
            Chat::Clear();
        }
    }

    void OnPageRaw(const std::string& raw)
    {
        const auto sep = raw.find('\x1f');
        if (sep == std::string::npos) return;
        OnPage(raw.substr(0, sep), raw.substr(sep + 1));
    }

    void SetMenuHidden(bool hidden)
    {
        if (g_menuHidden.exchange(hidden) == hidden) return;
        if (hidden) Close();
        if (auto* host = Hosts::Get()) host->SetVisible(!hidden);
    }

    void OnPreLoad()
    {
        Close();
        g_pending = false;
    }
}
