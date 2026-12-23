#include "SNChatbox.h"

// SNC:MAGELIGHT-API: vendored Magelight UI API header.
#include "MagelightUI_API.h"

// Two views on the same page:
//   feed  - Layer::Hud, click-through, always shown. Displays the log and never takes input.
//   input - Layer::Panel, interactive, shown only while typing (Enter until send/Escape).
// Magelight keeps an invisible carrier menu ("MagelightOverlay") open whenever an interactive view is visible. Left
// open over gameplay it reads to the engine and to other mods as an open menu: QuickLoot refuses to show, Escape stops
// opening the Journal. So only the click-through feed stays up; the interactive view exists on screen just while the
// player types, which is when a menu-like state is correct anyway.

namespace
{
    using namespace MAGELIGHT_API;

    constexpr std::uint32_t kMinHost = PackVersion(0, 30, 1);   // PostGameTask

    class MagelightHost;

    struct ListenerCtx
    {
        MagelightHost* host;
        const char* role;
    };

    class MagelightHost final : public Host
    {
    public:
        explicit MagelightHost(const MagelightApi4* api) : _api(api) {}

        const char* Name() const override { return "Magelight UI"; }

        bool Create() override
        {
            ModDesc desc{};
            desc.size = sizeof(desc);
            desc.modId = "SNChatbox";
            desc.displayName = "SN Chatbox";
            desc.modVersion = PackVersion(PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH);
            desc.minHostVersion = kMinHost;
            desc.callbackThread = CallbackThread::GameThread;
            desc.onEvent = &MagelightHost::OnEvent;
            desc.user = this;
            if (const auto r = _api->RegisterMod(&desc, &_mod); r != Result::Ok) {
                logger::error("Magelight: RegisterMod failed ({})", static_cast<int>(r));
                return false;
            }

            const auto page = Hosts::PagePathAbsolute();
            _feed = MakeView(page, "feed", Layer::Hud, true, true);
            _input = MakeView(page, "input", Layer::Panel, false, false);
            if (!_feed || !_input) return false;

            if (_api->hostVersionNumber >= PackVersion(1, 9, 2) && _api->QueryCapability("hitTest") == 1) {
                _api->SetViewHitTest(_input, kHitTestContent);   // clicks outside the box reach nothing else
            }
            // Painted while hidden, so the first frame after Enter is never blank.
            if (_api->hostVersionNumber >= PackVersion(0, 31, 11) && _api->QueryCapability("prepaint") == 1) {
                _api->SetViewPrepaint(_input, true);
            }
            if (!Listen(_feed, &_feedCtx) || !Listen(_input, &_inputCtx)) return false;
            _canOrder = _api->QueryCapability("viewOrder") == 1 && _api->GetViewOrder(_feed, &_feedOrder) == Result::Ok;

            logger::info("Magelight {}: feed view {} (HUD, click-through), input view {} (panel, shown while typing) on {}",
                _api->hostVersion ? _api->hostVersion : "?", _feed, _input, page);
            return true;
        }

        void Call(const char* fn, const std::string& arg) override
        {
            if (_feed) _api->InteropCall(_feed, fn, arg.c_str());
            if (_input) _api->InteropCall(_input, fn, arg.c_str());
        }

        void CallRole(const std::string& role, const char* fn, const std::string& arg) override
        {
            const ViewId v = role == "feed" ? _feed : role == "input" ? _input : 0;
            if (v) _api->InteropCall(v, fn, arg.c_str());
        }

        void Focus(bool pauseGame) override
        {
            // The input view must be visible before UI mode is asked for it. The feed stays up until the entry lands,
            // so the box never blinks out.
            _api->ShowView(_input, true);
            const auto r = _api->RequestUIMode(_input, pauseGame ? kUIModeFlagPause : kUIModeFlagNone);
            if (r != Result::Ok) {
                logger::info("Magelight: UI mode not granted ({})", static_cast<int>(r));
                _api->ShowView(_input, false);
                UIState::OnUnfocused();
            }
        }

        void Unfocus() override
        {
            // An entry still queued is withdrawn; otherwise release it. UIModeExited then swaps the views back.
            if (_api->hostVersionNumber >= PackVersion(1, 1, 0) && _api->QueryCapability("uiModeCancel") == 1 &&
                _api->CancelUIModeRequest(_mod) == Result::Ok) {
                ShowIdle();
                UIState::OnUnfocused();
                return;
            }
            if (_api->ReleaseUIMode(_mod) != Result::Ok) {
                ShowIdle();
                UIState::OnUnfocused();
            }
        }

        void SetVisible(bool visible) override
        {
            _hidden = !visible;
            if (!visible) {
                _api->ShowView(_feed, false);
                _api->ShowView(_input, false);
            } else if (!_typing) {
                _api->ShowView(_feed, true);
            }
        }

        bool OtherUIActive() override
        {
            return _api->IsUIModeActive() && _api->GetUIModeOwner() != _mod;
        }

        // SNC:MAGELIGHT-API: the feed is already on the lowest tier (Hud); order 0 puts it under other mods' Hud views
        // too, and their panels and popups are on higher tiers. The input view (Panel) keeps its place.
        void SetBelowOthers(bool below) override
        {
            if (!_canOrder || below == _below) return;
            _below = below;
            const auto r = _api->SetViewOrder(_feed, below ? 0 : _feedOrder);
            logger::info("Magelight: feed {} ({})", below ? "under other mods' views" : "at its own place", static_cast<int>(r));
        }

    private:
        bool _canOrder = false;
        bool _below = false;
        std::uint64_t _feedOrder = 0;

        ViewId MakeView(const std::string& page, const char* name, Layer layer, bool clickThrough, bool visible)
        {
            ViewDesc vd{};
            vd.size = sizeof(vd);
            vd.name = name;
            vd.htmlPath = page.c_str();
            vd.anchor = Anchor::TopLeft;
            vd.fullscreen = true;
            vd.clickThrough = clickThrough;
            vd.startVisible = visible;
            vd.layer = layer;
            vd.uiScale = 0.0f;
            ViewId id = 0;
            if (const auto r = _api->CreateViewEx(_mod, &vd, &id); r != Result::Ok || !id) {
                logger::error("Magelight: CreateViewEx({}, {}) failed: {}", name, page, _api->GetLastErrorMessage(_mod));
                return 0;
            }
            return id;
        }

        bool Listen(ViewId view, ListenerCtx* ctx)
        {
            if (_api->RegisterJSListenerEx(view, UIState::kChannel, &MagelightHost::OnListener, ctx) != Result::Ok) {
                logger::error("Magelight: listener refused on view {}: {}", view, _api->GetLastErrorMessage(_mod));
                return false;
            }
            return true;
        }

        void ShowIdle()
        {
            _typing = false;
            if (!_hidden) _api->ShowView(_feed, true);
            _api->ShowView(_input, false);
        }

        const char* RoleOf(ViewId v) const { return v == _feed ? "feed" : v == _input ? "input" : "?"; }

        // Game thread (CallbackThread::GameThread).
        static void OnEvent(const EventData* ev, void* user)
        {
            auto* self = static_cast<MagelightHost*>(user);
            if (!ev || !self) return;
            if (ev->view && ev->view != self->_feed && ev->view != self->_input) return;
            switch (ev->type) {
            case Event::UIModeEntered:
                if (ev->view != self->_input) break;
                self->_typing = true;
                self->_api->ShowView(self->_feed, false);
                UIState::OnFocused();
                break;
            case Event::UIModeExited:
                self->ShowIdle();
                UIState::OnUnfocused();
                break;
            case Event::UIModeRefused:
                logger::info("Magelight refused UI mode: {}", ev->detail ? ev->detail : "another page holds it");
                self->ShowIdle();
                UIState::OnUnfocused();
                break;
            case Event::ViewDomReady:
            case Event::ViewReloaded:
                self->_api->InteropCall(ev->view, "cbPing", "");   // the page answers with "ready" if it has not yet
                break;
            case Event::ViewLoadFailed:
                logger::error("Magelight: {} page failed to load: {}", self->RoleOf(ev->view), ev->detail ? ev->detail : "");
                break;
            case Event::ConsoleMessage:
                if (ev->x >= 2) {
                    logger::error("page console ({}): {}", self->RoleOf(ev->view), ev->detail ? ev->detail : "");
                } else if (ev->x == 1) {
                    logger::warn("page console ({}): {}", self->RoleOf(ev->view), ev->detail ? ev->detail : "");
                } else {
                    logger::debug("page console ({}): {}", self->RoleOf(ev->view), ev->detail ? ev->detail : "");
                }
                break;
            case Event::RenderDead:
                logger::error("Magelight: renderer disabled for this session");
                break;
            default:
                break;
            }
        }

        // Render/page thread: copy the argument (valid only for this call) and hand it to the game thread through
        // Magelight's poster, never SKSE's AddTask (that can hang from inside a frame).
        static void OnListener(ViewId, const char* argument, void* user)
        {
            auto* ctx = static_cast<ListenerCtx*>(user);
            if (!ctx || !ctx->host) return;
            struct Job
            {
                std::string text;
                const char* role;
            };
            auto* job = new Job{ argument ? argument : "", ctx->role };
            auto run = [](void* p) {
                std::unique_ptr<Job> j(static_cast<Job*>(p));
                UIState::OnPageRaw(j->text, j->role);
            };
            if (ctx->host->_api->PostGameTask(run, job) != Result::Ok) delete job;
        }

        const MagelightApi4* _api;
        ModId _mod = 0;
        ViewId _feed = 0;
        ViewId _input = 0;
        bool _typing = false;   // game thread
        bool _hidden = false;   // game thread
        ListenerCtx _feedCtx{ this, "feed" };
        ListenerCtx _inputCtx{ this, "input" };
    };
}

namespace Hosts
{
    Host* CreateMagelight()
    {
        const auto* api = RequestApi4();
        if (!api) {
            logger::info("Magelight UI not found");
            return nullptr;
        }
        if (api->hostVersionNumber < kMinHost) {
            logger::warn("Magelight UI {} is older than 0.30.1; not using it", api->hostVersion ? api->hostVersion : "?");
            return nullptr;
        }
        return new MagelightHost(api);
    }
}
