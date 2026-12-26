#include "SNChatbox.h"

#include <cmath>
#include <format>
#include <random>

// The resonance slate (1.14.0): the Dwemer device people of the world chat write and read on. Nobody carries
// it as an item: while an NPC near the player writes a post (from a few seconds before it appears) or reads one that
// names them, the plugin puts the slate in their hands and takes it away after, so SkyrimNet sees no equip events.
//
//  - The pose: the game's standing book-reading idle (IdleBook_Reading, both hands at the chest, head down); with
//    EnaPoser installed and wcSlatePoses on, its phone poses instead. The pose's own prop (the book, EnaPoser's phone)
//    is hidden and the slate takes its place: where the prop's middle is, its screen turned to the NPC's face, sized to
//    the prop. If no prop shows within a second and a half, the slate goes in the right hand.
//  - Who: an NPC whose 3D is loaded within wcSlateRange of the player, standing (not walking, sitting, sleeping, on a
//    horse, swimming or in furniture), not in combat, with no weapon out, not talking to the player, not in a scene's
//    animation, no child; at most two at a time, each at most once a minute.
//  - wcDevicePhone: with EnaPoser, its smartphone (its poses' own prop) is the device instead: NPCs write and read in its
//    phone poses, and its selfie and photo poses keep their phone.
//  - Sound (wcSlateSound): soft taps while they type, a short chime when the post goes out, at the NPC.
//  - Meshes/SNChatbox/resonanceslate.nif and its textures are SNChatbox's own (tools/slate in the source).

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    enum class Why { Typing, Reading };
    enum class How { Book, Ena, Hand };

    struct Plan
    {
        std::string key;   // lower-case name
        Clock::time_point start, end;
        Why why = Why::Typing;
    };
    struct User
    {
        RE::FormID fid = 0;
        std::string key, name;
        Why why = Why::Typing;
        How how = How::Book;
        Clock::time_point started{}, until{};
        RE::NiPointer<RE::NiAVObject> slate;
        RE::NiPointer<RE::NiNode> parent;
        bool sent = false;
        bool external = false;   // held for a picture's pose (Eyes.cpp): it keeps the pose and ends it
        bool phone = false;      // EnaPoser's smartphone kept instead of the slate (wcDevicePhone)
        bool onProp = false;     // the slate took a prop's place (when the prop goes, the pose has ended)
        RE::BSSoundHandle sound;
        Clock::time_point soundAt{};   // the next try at the typing sound
    };

    std::mutex g_mx;                  // g_plans (any thread)
    std::vector<Plan> g_plans;
    std::vector<User> g_users;        // game thread
    std::map<std::string, Clock::time_point> g_lastUse;   // game thread
    std::atomic<bool> g_worldReady{ false };
    RE::NiPointer<RE::NiNode> g_model;   // the loaded mesh, cloned for each user
    bool g_modelTried = false;
    RE::TESIdleForm* g_readIdle = nullptr;
    bool g_idleTried = false;
    std::string g_soundPrefix;           // what the audio manager takes before "Sound\\FX\\..." ("" or "Data\\")
    bool g_soundTried = false;
    constexpr float kSlateRadius = 10.4f;   // the mesh's own size (12 x 17 units)

    bool Flag(const char* a_key, bool a_default)
    {
        const auto v = Config::Get(a_key);
        return v.is_boolean() ? v.get<bool>() : a_default;
    }
    int Num(const char* a_key, int a_default, int a_lo, int a_hi)
    {
        const auto v = Config::Get(a_key);
        return std::clamp(v.is_number() ? v.get<int>() : a_default, a_lo, a_hi);
    }
    bool On() { return Flag("wcSlate", true) && Config::Get("worldChat") != json(false); }
    // wcDevicePhone: EnaPoser's smartphone (its poses' own prop) instead of the slate, when EnaPoser is installed.
    bool PhoneMode() { return Flag("wcDevicePhone", false) && !Poses::EnaPoses(Poses::Use::Typing).empty(); }

    float Len(const RE::NiPoint3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    RE::NiPoint3 Unit(const RE::NiPoint3& a, const RE::NiPoint3& a_else = { 0.0f, 0.0f, 1.0f })
    {
        const float l = Len(a);
        return l > 1e-5f ? RE::NiPoint3{ a.x / l, a.y / l, a.z / l } : a_else;
    }
    RE::NiPoint3 Cross(const RE::NiPoint3& a, const RE::NiPoint3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    float Dot(const RE::NiPoint3& a, const RE::NiPoint3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    RE::NiNode* Model()
    {
        if (g_model || g_modelTried) return g_model.get();
        g_modelTried = true;
        RE::BSModelDB::DBTraits::ArgsType args{};
        auto err = RE::BSModelDB::Demand("SNChatbox\\resonanceslate.nif", g_model, args);
        if (!g_model) err = RE::BSModelDB::Demand("Meshes\\SNChatbox\\resonanceslate.nif", g_model, args);
        logger::info("Slate: the mesh {}", g_model ? "is loaded" : std::format("could not be loaded (error {})", static_cast<int>(err)));
        return g_model.get();
    }

    // The game's standing book-reading idle, found once among all forms by its editor ID (idles keep theirs).
    RE::TESIdleForm* ReadIdle()
    {
        if (g_readIdle || g_idleTried) return g_readIdle;
        g_idleTried = true;
        auto [map, lock] = RE::TESForm::GetAllForms();
        RE::BSReadLockGuard guard(lock);
        if (map) {
            for (auto& [id, form] : *map) {
                auto* idle = form ? form->As<RE::TESIdleForm>() : nullptr;
                if (idle && _stricmp(idle->GetFormEditorID(), "IdleBook_Reading") == 0) {
                    g_readIdle = idle;
                    break;
                }
            }
        }
        logger::info("Slate: the book-reading idle {}", g_readIdle ? "is found" : "was not found (the slate goes in the hand)");
        return g_readIdle;
    }

    // A sound file at an NPC (the audio manager is asked once which spelling of the path it takes).
    bool PlayAt(RE::BSSoundHandle& a_handle, const char* a_file, RE::Actor* a_actor, float a_volume)
    {
        if (!Flag("wcSlateSound", true)) return false;
        auto* audio = RE::BSAudioManager::GetSingleton();
        if (!audio || !a_actor) return false;
        const auto tryPath = [&](const std::string& a_prefix) {
            RE::BSResource::ID id;
            const auto path = a_prefix + "Sound\\FX\\SNChatbox\\" + a_file;
            id.GenerateFromPath(path.c_str());
            a_handle = RE::BSSoundHandle{};
            audio->GetSoundHandleByFile(a_handle, id, 0x1A, 0);
            return a_handle.IsValid();
        };
        bool ok = false;
        if (!g_soundTried) {
            g_soundTried = true;
            for (const char* p : { "Data\\", "" }) {
                if (tryPath(p)) { g_soundPrefix = p; ok = true; break; }
            }
            logger::info("Slate: sounds {}", ok ? std::format("play (path '{}Sound\\FX\\...')", g_soundPrefix) : "could not be played");
            if (!ok) g_soundPrefix = "-";
        } else if (g_soundPrefix != "-") {
            ok = tryPath(g_soundPrefix);
        }
        if (!ok) return false;
        if (auto* root = a_actor->Get3D(false)) {
            auto* head = root->GetObjectByName("NPC Head [Head]");
            a_handle.SetObjectToFollow(head ? head : root);
        }
        a_handle.SetVolume(a_volume);
        return a_handle.Play();
    }

    // Whether an NPC is free to take the slate out now (a_range: how far from the player at most).
    bool FreeNpc(RE::Actor* a_actor, float a_range)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!a_actor || !player || a_actor->IsDead() || !a_actor->Is3DLoaded() || a_actor->IsChild() || a_actor->IsInCombat()) return false;
        if (a_actor->IsOnMount() || a_actor->IsMoving() || a_actor->GetOccupiedFurniture().get()) return false;
        const auto* state = a_actor->AsActorState();
        if (!state || state->IsWeaponDrawn() || state->IsSwimming() || state->IsBleedingOut() || state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) return false;
        bool driven = false;
        if (a_actor->GetGraphVariableBool("bAnimationDriven", driven) && driven) return false;   // a scene's animation (OStim and the like)
        if (auto* topics = RE::MenuTopicManager::GetSingleton(); topics && topics->speaker && topics->speaker.get().get() == a_actor) return false;
        if (a_actor->GetPosition().GetDistance(player->GetPosition()) > a_range) return false;
        return true;
    }

    RE::Actor* FindNear(const std::string& a_key)
    {
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!lists) return nullptr;
        for (auto& handle : lists->highActorHandles) {
            auto a = handle.get();
            if (!a) continue;
            const char* raw = a->GetDisplayFullName();
            if (raw && *raw && Util::Lower(Util::GameText(raw)) == a_key) return a.get();
        }
        return nullptr;
    }

    void Detach(User& a_u)
    {
        if (a_u.slate && a_u.parent && a_u.slate->parent == a_u.parent.get()) a_u.parent->DetachChild(a_u.slate.get());
        a_u.slate.reset();
        a_u.parent.reset();
    }

    void Finish(User& a_u, bool a_stopPose)
    {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_u.fid);
        if (a_u.sound.IsValid()) a_u.sound.FadeOutAndRelease(200);
        if (actor && actor->Is3DLoaded()) {
            Detach(a_u);
            Poses::HideProps(actor, false);
            if (a_stopPose) Poses::Stop(actor);
        } else {
            a_u.slate.reset();
            a_u.parent.reset();
        }
        g_lastUse[a_u.key] = Clock::now();
        logger::debug("Slate: {} puts the slate away", a_u.name);
    }

    // Puts the slate where the pose's prop is (its screen to the face, its size), or in the right hand.
    bool Attach(User& a_u, RE::Actor* a_actor)
    {
        auto* model = Model();
        auto* root = a_actor->Get3D(false);
        if (!model || !root) return false;
        RE::NiAVObject* anchor = nullptr;
        RE::NiPoint3 center;
        float scale = 0.62f;
        const auto props = Poses::Props(a_actor);
        if (!props.empty()) {
            anchor = props.front();
            center = anchor->worldBound.radius > 0.5f ? anchor->worldBound.center : anchor->world.translate;
            scale = std::clamp(anchor->worldBound.radius / kSlateRadius, 0.45f, 1.4f);
        } else if (Clock::now() - a_u.started > 1500ms) {
            anchor = root->GetObjectByName("NPC R Hand [RHnd]");
            if (!anchor) return false;
            a_u.how = How::Hand;
            const auto up = RE::NiPoint3{ 0.0f, 0.0f, 1.0f };
            center = anchor->world.translate + Unit(Eyes::Head(a_actor) - anchor->world.translate) * 3.0f + up * 4.0f;
        } else {
            return false;   // the pose's prop may still come
        }
        auto* parent = props.empty() ? anchor->AsNode() : anchor->parent;
        if (!parent) return false;
        auto* cloned = model->Clone();
        RE::NiPointer<RE::NiAVObject> slate(cloned ? cloned->AsNode() : nullptr);
        if (!slate) return false;
        slate->name = "SNChatboxSlate";
        // The screen (+Z) toward the face, upright (+Y) as the world's up allows.
        const auto head = Eyes::Head(a_actor);
        const auto z = Unit(head - center);
        auto y = RE::NiPoint3{ 0.0f, 0.0f, 1.0f } - z * Dot(RE::NiPoint3{ 0.0f, 0.0f, 1.0f }, z);
        y = Unit(y, RE::NiPoint3{ 0.0f, 1.0f, 0.0f });
        const auto x = Cross(y, z);
        RE::NiTransform world;
        world.rotate.entry[0][0] = x.x, world.rotate.entry[1][0] = x.y, world.rotate.entry[2][0] = x.z;
        world.rotate.entry[0][1] = y.x, world.rotate.entry[1][1] = y.y, world.rotate.entry[2][1] = y.z;
        world.rotate.entry[0][2] = z.x, world.rotate.entry[1][2] = z.y, world.rotate.entry[2][2] = z.z;
        world.translate = center;
        world.scale = scale;
        slate->local = parent->world.Invert() * world;
        parent->AttachChild(slate.get(), true);
        RE::NiUpdateData ud{};
        slate->Update(ud);
        for (auto* p : props) p->SetAppCulled(true);
        a_u.onProp = !props.empty();
        a_u.slate = slate;
        a_u.parent.reset(parent);
        logger::debug("Slate: {} holds the slate ({}, size {:.2f})", a_u.name, a_u.how == How::Hand ? "in the hand" : "in place of the pose's prop", scale);
        return true;
    }

    // Game thread: a plan whose time has come, if the NPC is near and free.
    void Start(const Plan& a_plan)
    {
        if (g_users.size() >= 2) return;
        if (std::any_of(g_users.begin(), g_users.end(), [&](const User& u) { return u.key == a_plan.key; })) return;
        if (const auto it = g_lastUse.find(a_plan.key); it != g_lastUse.end() && Clock::now() - it->second < 60s) return;
        auto* actor = FindNear(a_plan.key);
        if (!FreeNpc(actor, static_cast<float>(Num("wcSlateRange", 2000, 300, 6000))) || Eyes::Busy(actor)) return;
        User u;
        u.fid = actor->GetFormID();
        u.key = a_plan.key;
        u.name = Util::GameText(actor->GetDisplayFullName());
        u.why = a_plan.why;
        u.started = Clock::now();
        u.until = a_plan.end;
        static std::mt19937 rng{ std::random_device{}() };
        bool posed = false;
        const bool phone = PhoneMode();
        if (phone || Flag("wcSlatePoses", false)) {   // EnaPoser's phone poses, when chosen and installed
            const auto poses = Poses::EnaPoses(Poses::Use::Typing);
            if (!poses.empty()) {
                posed = Poses::Play(actor, poses[std::uniform_int_distribution<std::size_t>(0, poses.size() - 1)(rng)]);
                if (posed) {
                    u.how = How::Ena;
                    u.phone = phone;   // its smartphone stays; no slate
                }
            }
        }
        if (!posed) {
            auto* process = actor->GetActorRuntimeData().currentProcess;
            if (auto* idle = ReadIdle(); idle && process) {
                posed = process->PlayIdle(actor, idle, nullptr);
                if (!posed && idle->animEventName.c_str() && *idle->animEventName.c_str()) posed = actor->NotifyAnimationGraph(idle->animEventName);
            }
            u.how = posed ? How::Book : How::Hand;
        }
        logger::debug("Slate: {} takes the slate out to {} ({})", u.name, u.why == Why::Typing ? "write" : "read",
            u.how == How::Ena ? "EnaPoser's phone pose" : u.how == How::Book ? "the reading pose" : "in the hand");
        g_users.push_back(std::move(u));
    }
}

namespace Slate
{
    void SetWorldReady(bool a_ready)
    {
        g_worldReady = a_ready;
        {
            std::scoped_lock lock(g_mx);
            g_plans.clear();
        }
        if (!a_ready) {
            Util::RunOnGameThread([]() {
                for (auto& u : g_users) Finish(u, false);
                g_users.clear();
            });
        }
    }

    void Writes(const std::string& a_name, std::chrono::steady_clock::time_point a_at, float a_seconds)
    {
        if (!On() || a_name.empty() || Util::Lower(a_name) == Util::Lower(Util::PlayerName())) return;
        const auto secs = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(std::clamp(a_seconds, 2.5f, 10.0f)));
        std::scoped_lock lock(g_mx);
        g_plans.push_back({ Util::Lower(a_name), a_at - secs, a_at + 1200ms, Why::Typing });
        if (g_plans.size() > 40) g_plans.erase(g_plans.begin());
    }

    void Posted(const std::string& a_writer, const std::string& a_text)
    {
        if (!On()) return;
        const auto writer = Util::Lower(a_writer), text = Util::Lower(a_text);
        Util::RunOnGameThread([writer, text]() {
            for (auto& u : g_users) {   // the writer's chime; they keep the slate out a moment longer
                if (u.key != writer || u.why != Why::Typing || u.sent) continue;
                u.sent = true;
                u.until = std::min(u.until, Clock::now() + 1200ms);
                if (u.sound.IsValid()) u.sound.FadeOutAndRelease(100);
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(u.fid)) PlayAt(u.sound, "slate_sent.wav", actor, 0.7f);
            }
            // Someone near who is named reads it; now and then someone near checks the hum anyway.
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return;
            static std::mt19937 rng{ std::random_device{}() };
            std::vector<std::string> named, others;
            for (auto& handle : lists->highActorHandles) {
                auto a = handle.get();
                if (!a || !a->Is3DLoaded()) continue;
                const char* raw = a->GetDisplayFullName();
                if (!raw || !*raw) continue;
                const auto key = Util::Lower(Util::GameText(raw));
                if (key == writer) continue;
                const auto first = key.substr(0, key.find(' '));
                if (text.find(key) != std::string::npos || (first.size() >= 4 && text.find(first) != std::string::npos)) named.push_back(key);
                else others.push_back(key);
            }
            const auto now = Clock::now();
            std::scoped_lock lock(g_mx);
            for (const auto& k : named) {
                g_plans.push_back({ k, now + 800ms, now + std::chrono::milliseconds(std::uniform_int_distribution<int>(4000, 7000)(rng)), Why::Reading });
            }
            if (!others.empty() && std::uniform_int_distribution<int>(0, 99)(rng) < 12) {
                const auto& k = others[std::uniform_int_distribution<std::size_t>(0, others.size() - 1)(rng)];
                g_plans.push_back({ k, now + 1500ms, now + std::chrono::milliseconds(std::uniform_int_distribution<int>(4000, 6500)(rng)), Why::Reading });
            }
        });
    }

    // Game thread, every drawn frame (the camera's update).
    void Frame()
    {
        if (!g_worldReady.load()) return;
        const auto now = Clock::now();
        std::vector<Plan> due;
        {
            std::scoped_lock lock(g_mx);
            std::erase_if(g_plans, [&](const Plan& p) {
                if (p.end <= now) return true;
                if (p.start > now) return false;
                due.push_back(p);
                return true;
            });
        }
        if (On()) {
            for (const auto& p : due) Start(p);
        }
        for (auto& u : g_users) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(u.fid);
            const bool gone = !actor || !actor->Is3DLoaded() || actor->IsDead();
            const bool broken = !gone && !u.external && (actor->IsInCombat() || actor->IsMoving() || (actor->AsActorState() && actor->AsActorState()->IsWeaponDrawn()));
            if (gone || broken || now >= u.until || (!On() && !u.external)) {
                Finish(u, !gone && !u.external);
                u.fid = 0;
                continue;
            }
            if (u.phone) {
                // EnaPoser's smartphone is the device: nothing to put in place
            } else if (!u.slate) {
                Attach(u, actor);
            } else {
                const auto props = Poses::Props(actor);
                if (u.onProp && props.empty() && !u.external) {   // the pose ended on its own (the NPC's AI moved on)
                    Finish(u, false);
                    u.fid = 0;
                    continue;
                }
                for (auto* p : props) p->SetAppCulled(true);   // the pose may bring its prop back
            }
            if (u.why == Why::Typing && !u.sent && !u.external && (u.slate || u.phone) && now >= u.soundAt && !u.sound.IsPlaying()) {
                PlayAt(u.sound, "slate_typing.wav", actor, 0.55f);
                u.soundAt = now + 3s;   // the clip is 3.2 s; tried again then if it stopped or never started
            }
        }
        std::erase_if(g_users, [](const User& u) { return u.fid == 0; });
    }

    bool Holds(RE::Actor* a_actor)
    {
        return a_actor && std::any_of(g_users.begin(), g_users.end(), [&](const User& u) { return u.fid == a_actor->GetFormID(); });
    }

    bool Free(RE::Actor* a_actor, float a_range) { return FreeNpc(a_actor, a_range); }

    std::string Device() { return PhoneMode() ? "phone" : "slate"; }

    // A picture's pose (Eyes.cpp): the pose's prop (EnaPoser's phone) becomes the slate until Release.
    void Swap(RE::Actor* a_actor)
    {
        if (!a_actor || !Flag("wcSlate", true) || PhoneMode() || Holds(a_actor)) return;   // with the smartphone chosen, it stays
        User u;
        u.fid = a_actor->GetFormID();
        u.name = Util::GameText(a_actor->GetDisplayFullName());
        u.key = Util::Lower(u.name);
        u.why = Why::Reading;
        u.how = How::Ena;
        u.external = true;
        u.started = Clock::now();
        u.until = u.started + 12s;
        g_users.push_back(std::move(u));
    }

    void Release(RE::Actor* a_actor)
    {
        if (!a_actor) return;
        for (auto& u : g_users) {
            if (u.fid != a_actor->GetFormID() || !u.external) continue;
            Finish(u, false);
            u.fid = 0;
        }
        std::erase_if(g_users, [](const User& u) { return u.fid == 0; });
    }

    std::optional<RE::NiPoint3> Where(RE::Actor* a_actor)
    {
        if (!a_actor) return std::nullopt;
        for (const auto& u : g_users) {
            if (u.fid == a_actor->GetFormID() && u.slate) return u.slate->world.translate;
        }
        return std::nullopt;
    }

    void Show(RE::Actor* a_actor, bool a_show)
    {
        if (!a_actor) return;
        for (auto& u : g_users) {
            if (u.fid == a_actor->GetFormID() && u.slate) u.slate->SetAppCulled(!a_show);
        }
    }
}
