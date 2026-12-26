#include "SNChatbox.h"

namespace
{
    // Enter (or the configured key) opens the box. Only the press edge counts (IsDown: value > 0 and no hold time),
    // so holding the key or its auto-repeat can never toggle it back.
    class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        static KeySink* Get()
        {
            static KeySink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
        {
            if (!a_events) return RE::BSEventNotifyControl::kContinue;
            const auto openKey = static_cast<std::uint32_t>(Config::OpenKey());
            for (auto* e = *a_events; e; e = e->next) {
                if (e->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) continue;
                const auto* b = e->AsButtonEvent();
                if (!b || b->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !b->IsDown()) continue;
                if (b->GetIDCode() != openKey) continue;
                if (Snap::Aiming()) Snap::Shoot();   // the picture button: the open key takes the picture
                else if (!UIState::IsOpen()) UIState::TryOpen();
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // The vanilla full-screen menus: hideInMenus decides about these.
    constexpr std::string_view kFullScreenMenus[] = {
        RE::InventoryMenu::MENU_NAME, RE::MagicMenu::MENU_NAME, RE::MapMenu::MENU_NAME,
        RE::StatsMenu::MENU_NAME, RE::JournalMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME,
        RE::BarterMenu::MENU_NAME, RE::GiftMenu::MENU_NAME, RE::CraftingMenu::MENU_NAME,
        RE::LockpickingMenu::MENU_NAME, RE::BookMenu::MENU_NAME, RE::TweenMenu::MENU_NAME,
        RE::SleepWaitMenu::MENU_NAME, RE::TrainingMenu::MENU_NAME, RE::LoadingMenu::MENU_NAME,
        RE::MainMenu::MENU_NAME, RE::RaceSexMenu::MENU_NAME, RE::FavoritesMenu::MENU_NAME,
        RE::LevelUpMenu::MENU_NAME, RE::Console::MENU_NAME, RE::TutorialMenu::MENU_NAME,
        RE::CreditsMenu::MENU_NAME,
    };

    // othersOnTop. Game thread. What the box steps aside for, or "": another mod's menu (one that pauses the game,
    // shows the cursor, is modal or takes menu controls, such as a SkyUI or UIExtensions menu, a mod's own menu or a
    // message box), a SKSE Menu Framework window, or another mod's page that has input. Not the vanilla full-screen
    // menus (hideInMenus), the dialogue menu (the box stays up for it), HUD menus (QuickLoot, TrueHUD) or Magelight's
    // own carrier menus. Magelight pages of other mods are drawn over the box instead (SetBelowOthers);
    // anything else (Scaleform menus, ImGui windows) is drawn before Magelight's overlay, so the box
    // can only get out of its way.
    std::string OthersUp()
    {
        if (!Config::OthersOnTop()) return {};
        if (auto* ui = RE::UI::GetSingleton()) {
            static const std::unordered_set<std::string_view> kSkip = [] {
                std::unordered_set<std::string_view> s(std::begin(kFullScreenMenus), std::end(kFullScreenMenus));
                s.insert({ RE::DialogueMenu::MENU_NAME, "HUD Menu", "Fader Menu", "Cursor Menu", "Kinect Menu",
                    "LoadWaitSpinner", "Mist Menu", "MagelightFocus", "MagelightOverlay" });
                return s;
            }();
            for (const auto& menu : ui->menuStack) {
                if (!menu || menu->AlwaysOpen() ||
                    !(menu->PausesGame() || menu->UsesCursor() || menu->Modal() || menu->UsesMenuContext())) {
                    continue;
                }
                std::string name;
                for (const auto& [menuName, entry] : ui->menuMap) {
                    if (entry.menu.get() == menu.get()) {
                        name = menuName.c_str();
                        break;
                    }
                }
                if (!name.empty() && !kSkip.contains(name)) return "menu '" + name + "'";
            }
        }
        if (Menu::WindowOpen()) return "a SKSE Menu Framework window";
        if (auto* host = Hosts::Get(); host && host->OtherUIActive()) return "another mod's page";
        return {};
    }

    // Game thread: both halves of othersOnTop, from the setting as it is now.
    void UpdateOthers()
    {
        if (auto* host = Hosts::Get()) host->SetBelowOthers(Config::OthersOnTop());
        UIState::SetOthersHidden(OthersUp());
    }

    // Full-screen menus hide the box (like SN's own subtitles); the dialogue menu does not.
    class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        static MenuSink* Get()
        {
            static MenuSink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            // Aiming a picture: a menu you open (Esc, Tab, a dialogue, the console) gives it up. Only menus that pause
            // the game, take the cursor or are modal count: invisible ones (Phantasm's PhantasmActorCarrier, open while
            // a picture of an NPC is taken; the HUD; faders) open and close all the time, and in 1.12.0 they gave up
            // nearly every aim 50 ms after it started.
            if (a_event && a_event->opening && Snap::Aiming() && CancelsAim(a_event->menuName)) Snap::Cancel(a_event->menuName.c_str());
            UIState::SetMenuHidden(Config::HideInMenus() && AnyHidingMenuOpen());
            UpdateOthers();
            return RE::BSEventNotifyControl::kContinue;
        }

    private:
        static bool CancelsAim(const RE::BSFixedString& a_name)
        {
            const std::string_view name(a_name.c_str());
            if (name == "Dialogue Menu" || name == "Console" || name == "Loading Menu" || name == "Journal Menu" || name == "TweenMenu") return true;
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(name) : nullptr;
            return menu && (menu->PausesGame() || menu->UsesCursor() || menu->Modal());
        }

        static bool AnyHidingMenuOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return false;
            for (const auto& name : kFullScreenMenus) {
                if (ui->IsMenuOpen(name)) return true;
            }
            return false;
        }
    };
}

namespace Input
{
    void Register()
    {
        static bool keys = false;
        static bool menus = false;
        if (!keys) {
            if (auto* mgr = RE::BSInputDeviceManager::GetSingleton()) {
                mgr->AddEventSink(KeySink::Get());
                keys = true;
                logger::info("Key sink registered (open key scancode {})", Config::OpenKey());
            }
        }
        if (!menus) {
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
                menus = true;
                // SKSE Menu Framework windows and other mods' pages open without a menu event: looked at 5 times a
                // second too.
                std::thread([]() {
                    while (true) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(200));
                        if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask(UpdateOthers);
                    }
                }).detach();
            }
        }
    }
}
