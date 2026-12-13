#include "SNChatbox.h"

#include "MagelightUI_API.h"

// One fullscreen Panel view, shown all the time. Content hit testing lets the pointer through everywhere except the
// box itself, so while the box holds UI mode the rest of the screen stays clickable for other pages. Outside UI mode
// a Panel view only draws: the game keeps all input. UI mode is asked for on Enter and given back on send/Escape;
// ReleaseUIMode never hides the view, so the chat stays on screen.

namespace
{
    using namespace MAGELIGHT_API;

    constexpr std::uint32_t kMinHost = PackVersion(0, 30, 1);   // PostGameTask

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
            ViewDesc vd{};
            vd.size = sizeof(vd);
            vd.name = "chat";
            vd.htmlPath = page.c_str();
            vd.anchor = Anchor::TopLeft;
            vd.fullscreen = true;
            vd.clickThrough = false;   // a click-through view is refused UI mode
            vd.startVisible = true;
            vd.layer = Layer::Panel;
            vd.uiScale = 0.0f;
            if (const auto r = _api->CreateViewEx(_mod, &vd, &_view); r != Result::Ok || !_view) {
                logger::error("Magelight: CreateViewEx({}) failed: {}", page, _api->GetLastErrorMessage(_mod));
                return false;
            }
            if (_api->hostVersionNumber >= PackVersion(1, 9, 2) && _api->QueryCapability("hitTest") == 1) {
                _api->SetViewHitTest(_view, kHitTestContent);
            }
            if (_api->RegisterJSListenerEx(_view, UIState::kChannel, &MagelightHost::OnListener, this) != Result::Ok) {
                logger::error("Magelight: listener refused: {}", _api->GetLastErrorMessage(_mod));
                return false;
            }
            logger::info("Magelight {}: view {} on {}", _api->hostVersion ? _api->hostVersion : "?", _view, page);
            return true;
        }

        void Call(const char* fn, const std::string& arg) override
        {
            if (!_view) return;
            const auto r = _api->InteropCall(_view, fn, arg.c_str());
            if (r != Result::Ok) {
                // Rate-limited: a dead view would otherwise log every line.
                const auto n = ++_callFailures;
                if (n <= 5 || n % 100 == 0) logger::warn("Magelight: {}() not delivered ({}), failure #{}", fn, static_cast<int>(r), n);
            }
        }

        void Focus(bool pauseGame) override
        {
            const auto r = _api->RequestUIMode(_view, pauseGame ? kUIModeFlagPause : kUIModeFlagNone);
            if (r != Result::Ok) {
                logger::info("Magelight: UI mode not granted ({})", static_cast<int>(r));
                UIState::OnUnfocused();
            }
        }

        void Unfocus() override
        {
            // An entry still queued is withdrawn; otherwise release it. UIModeExited then calls OnUnfocused.
            if (_api->hostVersionNumber >= PackVersion(1, 1, 0) && _api->QueryCapability("uiModeCancel") == 1 &&
                _api->CancelUIModeRequest(_mod) == Result::Ok) {
                UIState::OnUnfocused();
                return;
            }
            if (_api->ReleaseUIMode(_mod) != Result::Ok) UIState::OnUnfocused();
        }

        void SetVisible(bool visible) override
        {
            if (_view) _api->ShowView(_view, visible);
        }

        bool OtherUIActive() override
        {
            return _api->IsUIModeActive() && _api->GetUIModeOwner() != _mod;
        }

    private:
        // Game thread (CallbackThread::GameThread).
        static void OnEvent(const EventData* ev, void* user)
        {
            auto* self = static_cast<MagelightHost*>(user);
            if (!ev || !self || (ev->view && ev->view != self->_view)) return;
            switch (ev->type) {
            case Event::UIModeEntered:
                UIState::OnFocused();
                break;
            case Event::UIModeExited:
                UIState::OnUnfocused();
                break;
            case Event::UIModeRefused:
                logger::info("Magelight refused UI mode: {}", ev->detail ? ev->detail : "another page holds it");
                UIState::OnUnfocused();
                break;
            case Event::ViewDomReady:
            case Event::ViewReloaded:
                self->Call("cbPing", "");   // the page answers with "ready" if it has not yet
                break;
            case Event::ViewLoadFailed:
                logger::error("Magelight: page failed to load: {}", ev->detail ? ev->detail : "");
                break;
            case Event::ConsoleMessage:
                if (ev->x >= 2) {
                    logger::error("page console: {}", ev->detail ? ev->detail : "");
                } else if (ev->x == 1) {
                    logger::warn("page console: {}", ev->detail ? ev->detail : "");
                } else {
                    logger::debug("page console: {}", ev->detail ? ev->detail : "");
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
            auto* self = static_cast<MagelightHost*>(user);
            if (!self) return;
            auto* boxed = new std::string(argument ? argument : "");
            auto run = [](void* p) {
                std::unique_ptr<std::string> text(static_cast<std::string*>(p));
                UIState::OnPageRaw(*text);
            };
            if (self->_api->PostGameTask(run, boxed) != Result::Ok) delete boxed;
        }

        const MagelightApi4* _api;
        ModId _mod = 0;
        ViewId _view = 0;
        std::atomic<std::uint32_t> _callFailures{ 0 };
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
