#include "SNChatbox.h"

#undef GetObject   // windows.h maps it to GetObjectW, which hides BSScript::Variable::GetObject

// Fertility Mode Reloaded support: reads FMR's tracking data from its Papyrus scripts and hands the page a report.
//
// FMR keeps everything in parallel arrays on the _JSW_BB_Storage quest script (TrackedActors, LastConception,
// LastOvulation, CurrentFather, ...) and its cycle settings in GlobalVariables referenced by _JSW_BB_Utility. Both are
// read here on the game thread, every 2 seconds while tracking is on, through the Papyrus VM (no FMR code runs). The
// page applies FMR's own rules to these facts (the same ones FMR's MCM tracking page uses) and sorts the result.

namespace
{
    using namespace std::chrono_literals;
    using Var = RE::BSScript::Variable;
    using ObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;
    using ArrayPtr = RE::BSTSmartPointer<RE::BSScript::Array>;

    constexpr auto kPluginFile = "Fertility Mode.esm";
    constexpr auto kStorageScript = "_JSW_BB_Storage";
    constexpr auto kUtilityScript = "_JSW_BB_Utility";

    std::atomic<bool> g_detected{ false };
    std::atomic<bool> g_enabled{ true };
    std::atomic<bool> g_worldReady{ false };
    std::atomic<bool> g_pollStarted{ false };

    std::vector<RE::TESQuest*> g_candidates;   // FMR's quests, found at data load (game thread)
    RE::TESQuest* g_storageQuest = nullptr;     // where the scripts were found; forms outlive save loads
    RE::TESQuest* g_utilityQuest = nullptr;
    bool g_loggedFirstRead = false;
    bool g_loggedMissing = false;

    std::mutex g_snapMutex;
    std::string g_snapshot;                     // last payload sent to the page

    const Var* Prop(const ObjectPtr& obj, std::string_view name)
    {
        if (!obj) return nullptr;
        // Auto properties keep their value in a hidden variable named ::<Name>_var.
        if (auto* v = obj->GetVariable(RE::BSFixedString(fmt::format("::{}_var", name)))) return v;
        return obj->GetProperty(RE::BSFixedString(name));
    }

    // A Papyrus object variable holding a form: its VM handle carries the form ID in the low 32 bits.
    RE::TESForm* FormOf(const Var& v)
    {
        if (!v.IsObject()) return nullptr;
        const auto obj = v.GetObject();
        if (!obj) return nullptr;
        const auto id = static_cast<RE::FormID>(obj->GetHandle() & 0xFFFFFFFFull);
        return id ? RE::TESForm::LookupByID(id) : nullptr;
    }

    ArrayPtr ArrayOf(const ObjectPtr& obj, std::string_view name)
    {
        const auto* v = Prop(obj, name);
        if (!v || !(v->IsArray() || v->IsObjectArray())) return nullptr;
        return v->GetArray();
    }

    float FloatAt(const ArrayPtr& a, std::size_t i, float fallback = 0.0f)
    {
        if (!a || i >= a->size()) return fallback;
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        if (v.IsFloat()) return v.GetFloat();
        if (v.IsInt()) return static_cast<float>(v.GetSInt());
        return fallback;
    }

    std::int32_t IntAt(const ArrayPtr& a, std::size_t i, std::int32_t fallback = 0)
    {
        if (!a || i >= a->size()) return fallback;
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        if (v.IsInt()) return v.GetSInt();
        if (v.IsFloat()) return static_cast<std::int32_t>(v.GetFloat());
        return fallback;
    }

    bool BoolAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) return false;
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        return v.IsBool() && v.GetBool();
    }

    std::string StringAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) return {};
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        return v.IsString() ? std::string(v.GetString()) : std::string();
    }

    RE::TESForm* FormAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) return nullptr;
        return FormOf((*a)[static_cast<std::uint32_t>(i)]);
    }

    float GlobalOf(const ObjectPtr& obj, std::string_view name, float fallback)
    {
        const auto* v = Prop(obj, name);
        auto* form = v ? FormOf(*v) : nullptr;
        auto* global = form ? form->As<RE::TESGlobal>() : nullptr;
        return global ? global->value : fallback;
    }

    RE::EffectSetting* EffectOf(const ObjectPtr& obj, std::string_view name)
    {
        const auto* v = Prop(obj, name);
        auto* form = v ? FormOf(*v) : nullptr;
        return form ? form->As<RE::EffectSetting>() : nullptr;
    }

    ObjectPtr BoundScript(RE::TESQuest* quest, const char* script)
    {
        ObjectPtr out;
        if (!quest) return out;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy) return out;
        const auto handle = policy->GetHandleForObject(RE::FormType::Quest, quest);
        if (handle == policy->EmptyHandle()) return out;
        vm->FindBoundObject(handle, script, out);
        return out;
    }

    // Finds the quests carrying FMR's two scripts: FMR's own quests first, every quest once if FMR's file has none.
    void Locate()
    {
        const auto search = [](const std::vector<RE::TESQuest*>& quests) {
            for (auto* q : quests) {
                if (!g_storageQuest && BoundScript(q, kStorageScript)) g_storageQuest = q;
                if (!g_utilityQuest && BoundScript(q, kUtilityScript)) g_utilityQuest = q;
                if (g_storageQuest && g_utilityQuest) return;
            }
        };
        search(g_candidates);
        if (g_storageQuest) return;
        static bool s_scannedAll = false;
        if (s_scannedAll) return;
        s_scannedAll = true;
        std::vector<RE::TESQuest*> all;
        if (auto* dh = RE::TESDataHandler::GetSingleton()) {
            for (auto* q : dh->GetFormArray<RE::TESQuest>()) if (q) all.push_back(q);
        }
        search(all);
    }

    double Round(double v, double step) { return std::round(v / step) * step; }

    std::string ActorName(RE::Actor* actor)
    {
        if (!actor) return {};
        if (actor->IsPlayerRef()) return Util::PlayerName();
        const char* name = actor->GetDisplayFullName();
        return name ? std::string(name) : std::string();
    }

    void Publish(const json& payload)
    {
        auto text = Util::Dump(payload);
        {
            std::lock_guard lk(g_snapMutex);
            if (text == g_snapshot) return;
            g_snapshot = text;
        }
        if (auto* host = Hosts::Get()) host->Call("cbFmr", text);
    }

    json BasePayload()
    {
        return { { "detected", g_detected.load() }, { "enabled", g_enabled.load() } };
    }

    // Game thread.
    void Poll()
    {
        if (!g_detected.load() || !g_enabled.load() || !g_worldReady.load()) return;

        Locate();
        const auto storage = BoundScript(g_storageQuest, kStorageScript);
        const auto utility = BoundScript(g_utilityQuest, kUtilityScript);
        if (!storage) {
            if (!g_loggedMissing) {
                g_loggedMissing = true;
                logger::warn("FMR: {} is loaded but its storage script ({}) was not found; the FMR tab stays empty",
                    kPluginFile, kStorageScript);
            }
            auto p = BasePayload();
            p["status"] = "waiting";
            Publish(p);
            return;
        }

        const auto actors = ArrayOf(storage, "TrackedActors");
        const auto dead = ArrayOf(storage, "ActorDead");
        const auto lastHours = ArrayOf(storage, "LastGameHours");
        const auto hoursDelta = ArrayOf(storage, "LastGameHoursDelta");
        const auto ovulation = ArrayOf(storage, "LastOvulation");
        const auto conception = ArrayOf(storage, "LastConception");
        const auto insemination = ArrayOf(storage, "LastInsemination");
        const auto birth = ArrayOf(storage, "LastBirth");
        const auto babyAdded = ArrayOf(storage, "BabyAdded");
        const auto father = ArrayOf(storage, "CurrentFather");
        const auto fatherRef = ArrayOf(storage, "CurrentFatherRef");
        const auto lastFather = ArrayOf(storage, "LastFather");
        const auto lastFatherRef = ArrayOf(storage, "LastFatherRef");
        const auto location = ArrayOf(storage, "LastMotherLocation");
        const auto blackList = ArrayOf(storage, "ActorBlackList");

        // The same globals FMR's MCM reads (defaults are FMR's own).
        const json params = {
            { "cycle", static_cast<int>(GlobalOf(storage, "CycleDuration", GlobalOf(utility, "CycleDuration", 28.0f))) },
            { "ovBegin", static_cast<int>(GlobalOf(utility, "OvulationBegin", 12.0f)) },
            { "ovEnd", static_cast<int>(GlobalOf(utility, "OvulationEnd", 16.0f)) },
            { "mensBegin", static_cast<int>(GlobalOf(utility, "MenstruationBegin", 1.0f)) },
            { "mensEnd", static_cast<int>(GlobalOf(utility, "MenstruationEnd", 5.0f)) },
            { "eggLife", GlobalOf(storage, "EggLife", GlobalOf(utility, "EggLife", 1.0f)) },
            { "spermLife", GlobalOf(utility, "SpermLife", 3.0f) },
            { "babyDur", GlobalOf(storage, "BabyDuration", GlobalOf(utility, "BabyDuration", 7.0f)) },
            { "recoveryDur", GlobalOf(storage, "RecoveryDuration", GlobalOf(utility, "RecoveryDuration", 7.0f)) },
        };
        auto* effFertility = EffectOf(utility, "EffectFertility");
        auto* effContra = EffectOf(utility, "EffectContraception");

        std::unordered_set<RE::FormID> blocked;
        for (std::size_t i = 0; blackList && i < blackList->size(); ++i) {
            if (auto* f = FormAt(blackList, i)) blocked.insert(f->GetFormID());
        }

        const auto* calendar = RE::Calendar::GetSingleton();
        const double now = calendar ? calendar->GetCurrentGameTime() : 0.0;
        const auto sinceOrNone = [now](float stamp) -> json {
            return stamp > 0.0f ? json(Round(now - stamp, 0.1)) : json(nullptr);
        };

        json list = json::array();
        const std::size_t count = actors ? actors->size() : 0;
        for (std::size_t i = 0; i < count; ++i) {
            auto* form = FormAt(actors, i);
            auto* actor = form ? form->As<RE::Actor>() : nullptr;
            if (!form) continue;                               // empty slot
            if (BoolAt(dead, i)) continue;
            if (blocked.contains(form->GetFormID())) continue;
            if (actor && actor->IsChild()) continue;           // FMR tracks adult women; never list a child

            const bool loaded = actor && actor->Is3DLoaded();
            const float dist = loaded ? Util::DistanceToPlayer(actor) : -1.0f;

            // FMR: cycleDay = Ceiling(LastGameHours + LastGameHoursDelta) % (CycleDuration + 1)
            const double cyclePos = FloatAt(lastHours, i) + static_cast<double>(IntAt(hoursDelta, i));
            const int cycleLen = params["cycle"].get<int>() + 1;
            const int cycleDay = cycleLen > 0 ? static_cast<int>(std::ceil(cyclePos)) % cycleLen : 0;

            json fatherName = StringAt(father, i);
            bool fatherIsPlayer = false;
            if (auto* fa = FormAt(fatherRef, i); fa && fa->As<RE::Actor>()) {
                auto* fatherActor = fa->As<RE::Actor>();
                fatherIsPlayer = fatherActor->IsPlayerRef();
                if (auto n = ActorName(fatherActor); !n.empty()) fatherName = n;   // current name (name mods rename)
            }
            json prevFather = StringAt(lastFather, i);
            bool prevFatherIsPlayer = false;
            if (auto* fa = FormAt(lastFatherRef, i); fa && fa->As<RE::Actor>()) {
                prevFatherIsPlayer = fa->As<RE::Actor>()->IsPlayerRef();
                if (auto n = ActorName(fa->As<RE::Actor>()); !n.empty()) prevFather = n;
            }

            bool contra = false, fertility = false;
            if (loaded) {
                if (auto* mt = actor->AsMagicTarget()) {
                    contra = effContra && mt->HasMagicEffect(effContra);
                    fertility = !contra && effFertility && mt->HasMagicEffect(effFertility);
                }
            }

            list.push_back({
                { "id", fmt::format("{:08X}", form->GetFormID()) },
                { "name", actor ? ActorName(actor) : std::string() },
                { "player", actor && actor->IsPlayerRef() },
                { "loaded", loaded },
                { "dist", loaded ? json(Round(dist, 50.0)) : json(nullptr) },
                { "loc", StringAt(location, i) },
                { "cycleDay", cycleDay },
                // Egg age in days, 0 = none. FMR stores a new egg as 0.001, so keep three decimals.
                { "egg", Round(FloatAt(ovulation, i), 0.001) },
                { "conceived", sinceOrNone(FloatAt(conception, i)) },     // days pregnant
                { "insem", sinceOrNone(FloatAt(insemination, i)) },       // days since insemination
                { "birth", sinceOrNone(FloatAt(birth, i)) },
                { "baby", sinceOrNone(FloatAt(babyAdded, i)) },
                { "father", fatherName },
                { "fatherPlayer", fatherIsPlayer },
                { "lastFather", prevFather },
                { "lastFatherPlayer", prevFatherIsPlayer },
                { "contra", contra },
                { "fertility", fertility },
            });
        }

        if (!g_loggedFirstRead) {
            g_loggedFirstRead = true;
            logger::info("FMR: reading tracking data ({} tracked, {} listed)", count, list.size());
        }
        auto p = BasePayload();
        p["status"] = "ok";
        p["params"] = params;
        p["actors"] = std::move(list);
        Publish(p);
    }
}

namespace FMR
{
    void Init()
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        const auto* file = dh ? dh->LookupModByName(kPluginFile) : nullptr;
        if (!file) {
            logger::info("FMR: {} not loaded; FMR tabs are off", kPluginFile);
            return;
        }
        for (auto* q : dh->GetFormArray<RE::TESQuest>()) {
            if (q && q->GetFile(0) == file) g_candidates.push_back(q);
        }
        g_detected = true;
        logger::info("FMR: {} detected ({} quest(s))", kPluginFile, g_candidates.size());
    }

    bool Detected() { return g_detected.load(); }

    void ApplySettings()
    {
        const auto page = Config::PageSettings();
        bool enabled = true;
        if (page.contains("fmr") && page["fmr"].is_object() && page["fmr"].contains("enabled") && page["fmr"]["enabled"].is_boolean()) {
            enabled = page["fmr"]["enabled"].get<bool>();
        }
        if (g_enabled.exchange(enabled) == enabled) return;
        logger::info("FMR: tracking {}", enabled ? "on" : "off");
        if (!enabled) {
            Publish(BasePayload());
        } else if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(Poll);
        }
    }

    void StartPolling()
    {
        if (!g_detected.load() || g_pollStarted.exchange(true)) return;
        std::thread([]() {
            while (true) {
                std::this_thread::sleep_for(2s);
                if (!g_worldReady.load() || !g_enabled.load()) continue;
                if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask(Poll);
            }
        }).detach();
    }

    void SetWorldReady(bool ready)
    {
        g_worldReady = ready;
        if (ready && g_detected.load() && g_enabled.load()) {
            if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask(Poll);
        }
    }

    std::string Snapshot()
    {
        std::lock_guard lk(g_snapMutex);
        if (!g_snapshot.empty()) return g_snapshot;
        return Util::Dump(BasePayload());
    }
}
