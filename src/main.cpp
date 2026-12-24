#include "SNChatbox.h"

SKSEPluginInfo(
    .Version = { PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH, 0 },
    .Name = "SNChatbox",
    .Author = PLUGIN_AUTHOR,
    .SupportEmail = "",
    .StructCompatibility = SKSE::StructCompatibility::Independent,
    .RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary,
    .MinimumSKSEVersion = { 2, 0, 0, 0 }
)

namespace
{
    std::thread::id g_mainThread;

    void PickHost()
    {
        const auto pref = Config::HostPreference();
        Host* host = nullptr;
        if (pref != "prismaui") {
            host = Hosts::CreateMagelight();
        }
        if (!host && pref != "magelight") {
            host = Hosts::CreatePrisma();
        }
        if (!host) {
            logger::error("No UI host: install Magelight UI (preferred) or PrismaUI. host preference = '{}'", pref);
            return;
        }
        if (!host->Create()) {
            logger::error("{}: the chat view could not be created", host->Name());
            delete host;
            return;
        }
        Hosts::Set(host);
        logger::info("Rendering through {}", host->Name());
    }

    void OnMessage(SKSE::MessagingInterface::Message* msg)
    {
        if (!msg) return;
        switch (msg->type) {
        case SKSE::MessagingInterface::kInputLoaded:
            Input::Register();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            Config::Load();
            Input::Register();
            GameCapture::InstallHooks();
            SkyNet::Init();
            WorldChat::Init();
            FMR::Init();
            FMR::ApplySettings();
            Immersion::Init();
            Immersion::ApplySettings();
            PickHost();
            Menu::Register();
            GameCapture::StartPolling();
            FMR::StartPolling();
            Immersion::StartPolling();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            GameCapture::SetWorldReady(false);
            FMR::SetWorldReady(false);
            Immersion::SetWorldReady(false);
            UIState::OnPreLoad();
            WorldChat::SetWorldReady(false);
            Chat::Clear();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            GameCapture::SetWorldReady(true);
            FMR::SetWorldReady(true);
            Immersion::SetWorldReady(true);
            WorldChat::SetWorldReady(true);
            SkyNet::Prefill();
            break;
        default:
            break;
        }
    }
}

namespace Util
{
    bool OnMainThread() { return std::this_thread::get_id() == g_mainThread; }

    void RunOnGameThread(std::function<void()> fn)
    {
        if (OnMainThread()) {
            fn();
            return;
        }
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(fn));
        }
    }

    std::string Trim(std::string_view s)
    {
        const auto ws = " \t\r\n"sv;
        const auto b = s.find_first_not_of(ws);
        if (b == std::string_view::npos) return {};
        const auto e = s.find_last_not_of(ws);
        return std::string(s.substr(b, e - b + 1));
    }

    std::string Lower(std::string_view s)
    {
        std::string out(s);
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    std::string PlayerName()
    {
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (const char* n = player->GetDisplayFullName(); n && *n) return n;
        }
        return "You";
    }

    float DistanceToPlayer(RE::TESObjectREFR* ref)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !ref) return std::numeric_limits<float>::max();
        return player->GetPosition().GetDistance(ref->GetPosition());
    }

    RE::BSTSmartPointer<RE::BSScript::Object> BoundScript(RE::TESForm* form, const char* script)
    {
        RE::BSTSmartPointer<RE::BSScript::Object> out;
        if (!form) return out;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy) return out;
        const auto handle = policy->GetHandleForObject(form->GetFormType(), form);
        if (handle == policy->EmptyHandle()) return out;
        vm->FindBoundObject(handle, script, out);
        return out;
    }
}

namespace
{
    // SNC:SNSEXTRAS-PAGE: SNSextras sends an SKSE message, type 'SXPG' with one bool (true = open), when its page opens
    // and closes. Without SNSextras nothing ever arrives.
    constexpr std::uint32_t kSNSextrasPage = 0x53585047;   // 'SXPG'

    void OnSNSextras(SKSE::MessagingInterface::Message* msg)
    {
        if (!msg || msg->type != kSNSextrasPage || !msg->data || msg->dataLen < sizeof(bool)) return;
        const bool open = *static_cast<const bool*>(msg->data);
        Util::RunOnGameThread([open]() { UIState::SetSNSextrasHidden(open); });
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);   // logs to My Games\Skyrim Special Edition\SKSE\SNChatbox.log
    g_mainThread = std::this_thread::get_id();
    logger::info("SNChatbox {} loading", PLUGIN_VERSION);

    // World chat's lines, recent events, NPCs met and the dead are saved with the game.
    if (auto* serial = SKSE::GetSerializationInterface()) {
        serial->SetUniqueID(0x534E4342);   // 'SNCB'
        serial->SetSaveCallback(WorldChat::OnSave);
        serial->SetLoadCallback(WorldChat::OnLoad);
        serial->SetRevertCallback(WorldChat::OnRevert);
    }

    if (auto* messaging = SKSE::GetMessagingInterface()) {
        messaging->RegisterListener(OnMessage);
        messaging->RegisterListener("SNSextras", OnSNSextras);   // hide while the SNSextras page is open
    }
    return true;
}
