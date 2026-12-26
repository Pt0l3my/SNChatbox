#include "SNChatbox.h"

// SNC:SN-PUBLICAPI-HEADER SNC:SN-EVENT-API: vendored dev-kit headers; the Public* calls this file makes.
#include "PublicAPI.h"

// SkyrimNet side.
//  - Lines: SN's public event callbacks (its own dialogue, the player's lines, narration, thoughts). Vanilla dialogue
//    events (dialogue_npc / dialogue_background) are left to GameCapture, which reads the game's subtitles directly.
//  - Sending: SkyrimNetApi's Papyrus natives, the same route the old ChatBox took through SN's MinAI bridge:
//    RegisterDialogueToListener (or RegisterDialogue with no one to address) plus TriggerPlayerTTS for the voice.
//    SN exposes no call that runs a line through its own chat overlay, so its @/^/&/slash handling is not
//    available; @Name, /transform and ! (narration) are handled here.

namespace
{
    std::atomic<bool> g_available{ false };
    std::atomic<std::uint32_t> g_lastNpcSpeaker{ 0 };
    std::atomic<std::int64_t> g_lastNpcAt{ 0 };
    std::atomic<bool> g_firstEventLogged{ false };

    constexpr std::uint32_t kPlayerFormId = 0x14;
    constexpr auto kLastSpeakerWindow = 180s;

    // SNC:SN-EVENT-TYPES: SkyrimNet event types the chatbox subscribes to.
    constexpr const char* kTypes[] = {
        "dialogue", "dialogue_player", "dialogue_player_text", "dialogue_player_stt", "dialogue_player_monologue",
        "dialogue_player_telepathy", "dialogue_npc_telepathy", "direct_narration", "narration", "npc_thoughts",
        "player_thoughts",
    };

    std::int64_t SteadyMs()
    {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }

    std::uint64_t U64(const json& j, const char* key)
    {
        if (!j.contains(key)) return 0;
        const auto& v = j[key];
        if (v.is_number_unsigned()) return v.get<std::uint64_t>();
        if (v.is_number_integer()) return static_cast<std::uint64_t>(v.get<std::int64_t>());
        if (v.is_string()) {
            try {
                return std::stoull(v.get<std::string>());
            } catch (...) {}
        }
        return 0;
    }

    std::string Str(const json& j, const char* key)
    {
        if (j.is_object() && j.contains(key) && j[key].is_string()) return j[key].get<std::string>();
        return {};
    }

    // The callback hands "data" over as JSON text, PublicGetRecentEvents as a parsed object; plain text is a line.
    json DataOf(const json& ev)
    {
        if (!ev.contains("data")) return json::object();
        const auto& d = ev["data"];
        if (d.is_object()) return d;
        if (d.is_string()) {
            const auto s = d.get<std::string>();
            try {
                auto parsed = json::parse(s);
                if (parsed.is_object()) return parsed;
            } catch (...) {}
            return { { "text", s } };
        }
        return json::object();
    }

    std::string TextOf(const json& data)
    {
        for (const char* key : { "dialogue", "text", "line", "narration", "message", "thoughts", "thought", "content", "description" }) {
            if (auto s = Str(data, key); !s.empty()) return s;
        }
        return {};
    }

    std::string NameByUuid(std::uint64_t uuid)
    {
        if (!uuid || !PublicGetActorNameByUUID) return {};
        try {
            return PublicGetActorNameByUUID(uuid);
        } catch (...) {
            return {};
        }
    }

    const char* CategoryOf(const std::string& type, bool fromPlayer)
    {
        if (type == "direct_narration" || type == "narration") return Chat::kSnNarration;
        if (type == "npc_thoughts" || type == "player_thoughts") return Chat::kSnThought;
        return fromPlayer ? Chat::kSnPlayer : Chat::kSnNpc;
    }

    void Handle(const json& ev, bool old)
    {
        const auto type = Str(ev, "type");
        const auto data = DataOf(ev);
        const auto text = TextOf(data);
        if (text.empty()) return;

        const std::uint64_t originUuid = std::max(U64(ev, "originatingActorUUID"), U64(ev, "originatingActor"));
        const std::uint64_t targetUuid = std::max(U64(ev, "targetActorUUID"), U64(ev, "targetActor"));
        std::uint32_t origin = static_cast<std::uint32_t>(U64(ev, "originatingActorFormId"));
        if (!origin && originUuid && PublicUUIDToFormID) origin = PublicUUIDToFormID(originUuid);

        const bool fromPlayer = origin == kPlayerFormId || type.starts_with("dialogue_player") || type == "player_thoughts";

        std::string speaker = Str(data, "speaker");
        if (speaker.empty()) speaker = Str(ev, "originatingActorName");
        if (speaker.empty()) speaker = NameByUuid(originUuid);

        std::string target = Str(data, "listener");
        if (target.empty()) target = Str(ev, "targetActorName");
        if (target.empty()) target = NameByUuid(targetUuid);

        const char* cat = CategoryOf(type, fromPlayer);
        if (!old && !g_firstEventLogged.exchange(true)) {
            logger::info("SkyrimNet events are arriving (first: '{}')", type);
        }
        logger::debug("SN {}{}: [{}] {} -> {}: {} chars", old ? "history " : "", type, cat, speaker.empty() ? "-" : speaker,
            target.empty() ? "-" : target, text.size());
        if (std::string_view(cat) == Chat::kSnNpc && origin && !old) {
            g_lastNpcSpeaker = origin;
            g_lastNpcAt = SteadyMs();
        }
        Chat::Add(cat, speaker, text, target, old);
    }

    std::string TypesCsv()
    {
        std::string csv;
        for (const char* t : kTypes) {
            if (!csv.empty()) csv += ',';
            csv += t;
        }
        return csv;
    }

    // Receives a SkyrimNetApi function's int result (0 = success, 1 = failure) when the Papyrus call finishes.
    class ResultLogger final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        explicit ResultLogger(std::string fn) : _fn(std::move(fn)) {}

        void operator()(RE::BSScript::Variable a_result) override
        {
            if (a_result.IsInt() && a_result.GetSInt() == 0) {
                logger::debug("SkyrimNetApi.{} -> accepted", _fn);
                return;
            }
            const int code = a_result.IsInt() ? a_result.GetSInt() : -1;
            logger::warn("SkyrimNetApi.{} -> refused (returned {})", _fn, code);
            Chat::System("SkyrimNet did not accept that (" + _fn + ").");
        }

        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        std::string _fn;
    };

    // Calls a global native on SkyrimNetApi. Arguments must be prvalues (Actor* / BSFixedString). The VM copies them
    // into the call while queueing it; the small argument object is left to the VM, as CommonLib code usually does.
    template <class... Args>
    void CallApi(const char* fn, Args&&... args)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) {
            logger::warn("SkyrimNetApi.{}: Papyrus VM not available", fn);
            return;
        }
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback(new ResultLogger(fn));
        auto* fnArgs = RE::MakeFunctionArguments(std::forward<Args>(args)...);
        if (!vm->DispatchStaticCall("SkyrimNetApi", fn, fnArgs, callback)) {
            logger::warn("SkyrimNetApi.{} could not be dispatched (is SkyrimNetApi.pex installed?)", fn);
            Chat::System(std::string("Could not reach SkyrimNet (") + fn + ").");
        } else {
            logger::debug("SkyrimNetApi.{} dispatched", fn);
        }
    }

    std::string Describe(RE::Actor* actor)
    {
        if (!actor) return "nobody";
        const char* n = actor->GetDisplayFullName();
        return fmt::format("{} ({:08X})", n ? n : "?", actor->GetFormID());
    }

    bool Usable(RE::Actor* actor, float maxDist)
    {
        return actor && !actor->IsPlayerRef() && actor->Is3DLoaded() && !actor->IsDisabled() && !actor->IsDead() &&
               Util::DistanceToPlayer(actor) <= maxDist;
    }

    std::vector<RE::Actor*> NearbyActors(float maxDist)
    {
        std::vector<std::pair<float, RE::Actor*>> found;
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            for (auto& handle : lists->highActorHandles) {
                auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!Usable(actor, maxDist)) continue;
                const char* name = actor->GetDisplayFullName();
                if (!name || !*name) continue;
                found.emplace_back(Util::DistanceToPlayer(actor), actor);
            }
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<RE::Actor*> out;
        for (auto& [d, a] : found) out.push_back(a);
        return out;
    }

    // "@Ulfric Stormcloak hello": the longest nearby name the text starts with; else a nearby name that starts with
    // the first word ("@ulf hello"). Returns the actor and the rest of the line.
    std::pair<RE::Actor*, std::string> ResolveAt(const std::string& afterAt)
    {
        const auto actors = NearbyActors(Config::TargetMaxDistance());
        const auto lower = Util::Lower(afterAt);
        RE::Actor* best = nullptr;
        std::size_t bestLen = 0;
        for (auto* a : actors) {
            const auto name = Util::Lower(a->GetDisplayFullName());
            if (name.size() > bestLen && lower.starts_with(name) && (lower.size() == name.size() || lower[name.size()] == ' ')) {
                best = a;
                bestLen = name.size();
            }
        }
        if (best) return { best, Util::Trim(std::string_view(afterAt).substr(bestLen)) };

        const auto space = lower.find(' ');
        const auto word = lower.substr(0, space);
        if (word.empty()) return { nullptr, {} };
        for (auto* a : actors) {   // nearest first
            if (Util::Lower(a->GetDisplayFullName()).starts_with(word)) {
                return { a, space == std::string::npos ? std::string() : Util::Trim(std::string_view(afterAt).substr(space)) };
            }
        }
        return { nullptr, {} };
    }

    RE::Actor* CrosshairActor()
    {
        auto* pick = RE::CrosshairPickData::GetSingleton();
        if (!pick) return nullptr;
        auto ref = pick->GetActiveTarget().get();
        auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
        return Usable(actor, Config::TargetMaxDistance()) ? actor : nullptr;
    }

    RE::Actor* LastSpeaker()
    {
        const auto id = g_lastNpcSpeaker.load();
        if (!id || SteadyMs() - g_lastNpcAt.load() > std::chrono::duration_cast<std::chrono::milliseconds>(kLastSpeakerWindow).count()) {
            return nullptr;
        }
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
        return Usable(actor, Config::TargetMaxDistance()) ? actor : nullptr;
    }

    std::string After(const std::string& text, std::size_t n) { return Util::Trim(std::string_view(text).substr(std::min(n, text.size()))); }
}

namespace SkyNet
{
    void Init()
    {
        if (!FindFunctions() || !PublicGetVersion) {
            logger::info("SkyrimNet not found: SN lines and sending are off");
            return;
        }
        const int version = PublicGetVersion();
        logger::info("SkyrimNet API v{}", version);
        if (version < 5 || !PublicRegisterEventCallback) {
            logger::warn("SkyrimNet API v{} has no event callbacks (needs 5+)", version);
        } else {
            for (const char* type : kTypes) {
                const auto id = PublicRegisterEventCallback(type, [](const char* text) {
                    if (!text) return;
                    try {
                        Handle(json::parse(text), false);
                    } catch (const std::exception& e) {
                        logger::warn("SN event not readable: {}", e.what());
                    }
                });
                if (!id) logger::warn("SN refused a callback for '{}'", type);
            }
        }
        g_available = true;
    }

    bool Available() { return g_available.load(); }

    void Prefill()
    {
        if (!g_available.load() || !Config::PrefillHistory() || !PublicGetRecentEvents) return;
        Util::Spawn("SkyNet.cpp:302 worker", []() {
            for (int i = 0; i < 40; ++i) {
                if (!PublicIsMemorySystemReady || PublicIsMemorySystemReady()) break;
                std::this_thread::sleep_for(500ms);
            }
            try {
                const auto text = PublicGetRecentEvents(0, Config::PrefillCount(), TypesCsv().c_str());
                auto arr = json::parse(text);
                if (!arr.is_array()) return;
                std::vector<json> events(arr.begin(), arr.end());
                std::sort(events.begin(), events.end(), [](const json& a, const json& b) { return U64(a, "id") < U64(b, "id"); });
                for (const auto& ev : events) Handle(ev, true);
            } catch (const std::exception& e) {
                logger::warn("SN history not readable: {}", e.what());
            }
        });
    }

    void HandleInput(const std::string& raw)
    {
        const auto text = Util::Trim(raw);
        if (text.empty()) return;
        if (!g_available.load()) {
            Chat::System("SkyrimNet was not found, so nothing was sent.");
            return;
        }
        const auto lower = Util::Lower(text);

        if (lower.starts_with("/transform ")) {
            logger::debug("Send: /transform, {} chars", After(text, 11).size());
            CallApi("TransformDialogue", RE::BSFixedString(After(text, 11)));
            return;
        }
        if (lower.starts_with("/narrate ") || text.starts_with('!')) {
            const auto line = text.starts_with('!') ? After(text, 1) : After(text, 9);
            if (line.empty()) return;
            logger::debug("Send: narration, {} chars", line.size());
            CallApi("DirectNarration", RE::BSFixedString(line), static_cast<RE::Actor*>(nullptr), static_cast<RE::Actor*>(nullptr));
            return;
        }

        std::string line = text;
        RE::Actor* target = nullptr;
        const char* how = "none: SkyrimNet picks";
        if (text.starts_with('@')) {
            auto [actor, rest] = ResolveAt(text.substr(1));
            if (!actor) {
                logger::debug("Send: '@' name not found nearby");
                Chat::System("No one by that name is close enough to hear you.");
                return;
            }
            target = actor;
            how = "@name";
            line = rest;
            if (line.empty()) return;
        }
        if (!target) {
            target = CrosshairActor();
            if (target) how = "crosshair";
        }
        if (!target) {
            target = LastSpeaker();
            if (target) how = "last speaker";
        }
        logger::debug("Send: say, {} chars, target {} [{}], playerTTS {}", line.size(), Describe(target), how, Config::PlayerTTS());

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        if (Config::PlayerTTS()) {
            CallApi("TriggerPlayerTTS", RE::BSFixedString(line));
        }
        if (target) {
            CallApi("RegisterDialogueToListener", static_cast<RE::Actor*>(player), static_cast<RE::Actor*>(target), RE::BSFixedString(line));
        } else {
            CallApi("RegisterDialogue", static_cast<RE::Actor*>(player), RE::BSFixedString(line));
        }
        Chat::Add(Chat::kSnPlayer, Util::PlayerName(), line, target ? target->GetDisplayFullName() : "");
    }

    std::vector<std::string> NearbyNames()
    {
        std::vector<std::string> names;
        std::unordered_set<std::string> seen;
        for (auto* a : NearbyActors(Config::TargetMaxDistance())) {
            std::string n = a->GetDisplayFullName();
            if (seen.insert(n).second) names.push_back(std::move(n));
            if (names.size() >= 24) break;
        }
        return names;
    }
}
