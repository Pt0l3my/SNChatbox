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
        Host* host = Hosts::CreateMagelight();
        if (!host) {
            logger::error("No UI host: SNChatbox needs Magelight UI (0.30.1 or later)");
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
            Pictures::Init();
            Flare::Init();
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
            Pictures::SetWorldReady(false);
            Eyes::SetWorldReady(false);
            Slate::SetWorldReady(false);
            Chat::Clear();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            GameCapture::SetWorldReady(true);
            FMR::SetWorldReady(true);
            Immersion::SetWorldReady(true);
            WorldChat::SetWorldReady(true);
            Pictures::SetWorldReady(true);
            Eyes::SetWorldReady(true);
            Slate::SetWorldReady(true);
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
            Safely("A game-thread task", fn);
            return;
        }
        Task("A game-thread task", std::move(fn));
    }

    std::string JStr(const json& j, const char* key, std::string fallback)
    {
        if (!j.is_object()) return fallback;
        const auto it = j.find(key);
        return it != j.end() && it->is_string() ? it->get<std::string>() : fallback;
    }

    bool JBool(const json& j, const char* key, bool fallback)
    {
        if (!j.is_object()) return fallback;
        const auto it = j.find(key);
        return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
    }

    std::string Trim(std::string_view s)
    {
        const auto ws = " \t\r\n"sv;
        const auto b = s.find_first_not_of(ws);
        if (b == std::string_view::npos) return {};
        const auto e = s.find_last_not_of(ws);
        return std::string(s.substr(b, e - b + 1));
    }

    namespace
    {
        bool ValidUtf8(std::string_view s)
        {
            for (std::size_t i = 0; i < s.size();) {
                const auto c = static_cast<unsigned char>(s[i]);
                std::size_t n = 0;
                if (c < 0x80) n = 0;
                else if (c >= 0xC2 && c <= 0xDF) n = 1;
                else if (c >= 0xE0 && c <= 0xEF) n = 2;
                else if (c >= 0xF0 && c <= 0xF4) n = 3;
                else return false;
                if (n && i + n >= s.size()) return false;
                for (std::size_t k = 1; k <= n; ++k) {
                    if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
                }
                i += n + 1;
            }
            return true;
        }

        void PutUtf8(std::string& a_out, std::uint32_t a_cp)
        {
            if (a_cp < 0x80) {
                a_out += static_cast<char>(a_cp);
            } else if (a_cp < 0x800) {
                a_out += static_cast<char>(0xC0 | (a_cp >> 6));
                a_out += static_cast<char>(0x80 | (a_cp & 0x3F));
            } else {
                a_out += static_cast<char>(0xE0 | (a_cp >> 12));
                a_out += static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F));
                a_out += static_cast<char>(0x80 | (a_cp & 0x3F));
            }
        }
    }

    std::string GameText(std::string_view s)
    {
        if (ValidUtf8(s)) return std::string(s);
        // Windows-1252: 0x80-0x9F are punctuation (curly quotes, dashes, the euro sign...), the rest is Latin-1.
        static constexpr std::uint16_t k80[32] = { 0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6,
            0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013,
            0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178 };
        std::string out;
        out.reserve(s.size() + 8);
        for (const char ch : s) {
            const auto c = static_cast<unsigned char>(ch);
            PutUtf8(out, c < 0x80 ? c : c < 0xA0 ? k80[c - 0x80] : c);
        }
        return out;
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
            if (const char* n = player->GetDisplayFullName(); n && *n) return GameText(n);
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
