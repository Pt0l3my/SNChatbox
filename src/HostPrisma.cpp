#include "SNChatbox.h"

// SNC:PRISMAUI-API: vendored PrismaUI API header.
#include "PrismaUI_API.h"

// Fallback when Magelight UI is not installed. PrismaUI views are fullscreen and only take input while focused, so
// the page draws the box and nothing else; while focused the page closes itself on Escape or a click outside the box.

namespace
{
    class PrismaHost final : public Host
    {
    public:
        explicit PrismaHost(PRISMA_UI_API::IVPrismaUI1* api) : _api(api) {}

        const char* Name() const override { return "PrismaUI"; }

        bool Create() override
        {
            _view = _api->CreateView(Hosts::kPageRelative, &PrismaHost::OnDomReady);
            if (!_view || !_api->IsValid(_view)) {
                logger::error("PrismaUI: CreateView({}) failed", Hosts::kPageRelative);
                return false;
            }
            _api->RegisterJSListener(_view, UIState::kChannel, &PrismaHost::OnListener);
            logger::info("PrismaUI: view {} on Data/PrismaUI/views/{}", _view, Hosts::kPageRelative);
            return true;
        }

        void Call(const char* fn, const std::string& arg) override
        {
            if (!_view) return;
            std::string name(fn);
            Util::RunOnGameThread([this, name, arg]() { _api->InteropCall(_view, name.c_str(), arg.c_str()); });
        }

        void CallRole(const std::string&, const char* fn, const std::string& arg) override { Call(fn, arg); }

        void Focus(bool pauseGame) override
        {
            ApplyOrder(true);
            if (_api->Focus(_view, pauseGame, false)) {
                UIState::OnFocused();
            } else {
                logger::info("PrismaUI: focus refused");
                UIState::OnUnfocused();
            }
        }

        void Unfocus() override
        {
            if (_api->HasFocus(_view)) _api->Unfocus(_view);
            UIState::OnUnfocused();
            ApplyOrder(false);
        }

        // PrismaUI draws higher orders over lower ones: below others, the box takes an order under theirs, and its own
        // again while it is typed into.
        void SetBelowOthers(bool below) override
        {
            if (!_view || below == _below) return;
            _below = below;
            ApplyOrder(_api->HasFocus(_view));
            logger::info("PrismaUI: box {}", below ? "under other mods' views" : "at its own place");
        }

        void SetVisible(bool visible) override
        {
            if (!_view) return;
            if (visible) {
                _api->Show(_view);
            } else {
                _api->Hide(_view);
            }
        }

        bool OtherUIActive() override
        {
            if (_api->HasAnyActiveFocus() && !_api->HasFocus(_view)) return true;
            if (const auto* ml = GetModuleHandleW(L"Magelight.dll"); ml) {
                // SN may draw through Magelight while this box uses PrismaUI: its chat then shows as a UI-mode page.
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen("MagelightFocus")) return true;
            }
            return false;
        }

    private:
        static void OnDomReady(PrismaView)
        {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([]() {
                    if (auto* host = Hosts::Get()) host->Call("cbPing", "");
                });
            }
        }

        // Called by PrismaUI inside its frame: copy and defer, never re-enter PrismaUI from here.
        static void OnListener(const char* argument)
        {
            std::string text(argument ? argument : "");
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([text = std::move(text)]() { UIState::OnPageRaw(text, "single"); });
            }
        }

        PRISMA_UI_API::IVPrismaUI1* _api;
        PrismaView _view = 0;
        bool _below = false;
        std::optional<int> _ownOrder;

        void ApplyOrder(bool typing)
        {
            if (!_view) return;
            if (!_ownOrder) _ownOrder = _api->GetOrder(_view);
            _api->SetOrder(_view, _below && !typing ? *_ownOrder - 1000 : *_ownOrder);
        }
    };
}

namespace Hosts
{
    namespace
    {
        Host* g_host = nullptr;
    }

    Host* CreatePrisma()
    {
        auto* api = static_cast<PRISMA_UI_API::IVPrismaUI1*>(PRISMA_UI_API::RequestPluginAPI(PRISMA_UI_API::InterfaceVersion::V1));
        if (!api) {
            logger::info("PrismaUI not found");
            return nullptr;
        }
        return new PrismaHost(api);
    }

    Host* Get() { return g_host; }
    void Set(Host* host) { g_host = host; }

    std::string PagePathAbsolute()
    {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        const auto p = std::filesystem::path(buf).parent_path() / L"Data" / L"PrismaUI" / L"views" / L"SNChatbox" / L"index.html";
        const auto u8 = p.u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
}
