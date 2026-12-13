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
                if (b->GetIDCode() == openKey && !UIState::IsOpen()) {
                    UIState::TryOpen();
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // Full-screen menus hide the box (like SN's own subtitles); the dialogue menu does not.
    class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        static MenuSink* Get()
        {
            static MenuSink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent*, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            UIState::SetMenuHidden(Config::HideInMenus() && AnyHidingMenuOpen());
            return RE::BSEventNotifyControl::kContinue;
        }

    private:
        static bool AnyHidingMenuOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return false;
            static constexpr std::string_view kMenus[] = {
                RE::InventoryMenu::MENU_NAME, RE::MagicMenu::MENU_NAME, RE::MapMenu::MENU_NAME,
                RE::StatsMenu::MENU_NAME, RE::JournalMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME,
                RE::BarterMenu::MENU_NAME, RE::GiftMenu::MENU_NAME, RE::CraftingMenu::MENU_NAME,
                RE::LockpickingMenu::MENU_NAME, RE::BookMenu::MENU_NAME, RE::TweenMenu::MENU_NAME,
                RE::SleepWaitMenu::MENU_NAME, RE::TrainingMenu::MENU_NAME, RE::LoadingMenu::MENU_NAME,
                RE::MainMenu::MENU_NAME, RE::RaceSexMenu::MENU_NAME, RE::FavoritesMenu::MENU_NAME,
                RE::LevelUpMenu::MENU_NAME, RE::Console::MENU_NAME, RE::TutorialMenu::MENU_NAME,
                RE::CreditsMenu::MENU_NAME,
            };
            for (const auto& name : kMenus) {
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
            }
        }
    }
}
