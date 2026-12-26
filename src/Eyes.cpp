#include "SNChatbox.h"

#include "PublicAPI.h"

#include <cmath>
#include <format>
#include <map>
#include <random>
#include <set>

// SNC:SN-SNAP Eye pictures (1.13.0): now and then, while the player roams, a notable NPC near them takes a picture of
// what they see, kept in their own small bank (wcEyesCount, the oldest replaced) for World chat and the post action.
//
//  - Who and when: an NPC of the channel whose 3D is loaded 3-35 m away, not in combat, not talking to the player, no
//    menu open, the player not in combat or a talk; at most one picture every wcEyesMinutes.
//  - How: the player camera's per-frame update (PlayerCamera vfunc 2) is hooked once. For an eye picture, after the
//    game has placed the camera, the camera root is moved to the NPC's eyes (a hand's width in front of the head, looking
//    where they look: their head-tracking target if they have one, else their heading) and updated, so the frame is
//    drawn from there. No camera state changes (no tfc). The HUD, SNChatbox's views and the player's first-person arms
//    are hidden for those frames. The swap chain's Present (Screen, in Snap.cpp) counts the frames drawn that way and
//    reads the third (temporal anti-aliasing has settled); with wcEyesHold none of them is shown, nor the two after, so
//    the screen keeps its last frame for about 80 ms instead of jumping. Then the camera follows the game again.
//  - The picture (16:9 from the middle, at most 1280 px wide) goes to SkyrimNet's vision row with the prompt
//    snchatbox_describe_eye: who took it, where, when, and who was in front of them (people in their view with a line
//    of sight, left to right). The description is what everyone reads when it is posted.
//  - Kept as pictures/eye_<name>_<time>.jpg, listed in pictures/eyes.json.
//
// Selfies (1.14.0): now and then (wcSelfiesMinutes) a free NPC of the channel near the player takes a selfie, kept in
// the same bank as a picture of its own kind (wcSelfiesCount per NPC, ids selfie1, selfie2...). The NPC first strikes
// the pose: one of EnaPoser's phone selfies when it is installed (wcSelfiePoses), its phone swapped for the slate; else
// the plugin snaps the arm toward the lens and the other hand into a V-sign, a thumbs-up or a wave for the frames that
// are drawn (Poses.cpp). A face from a Poser Hotkeys face pack (Nuance and the like) or SNChatbox's own goes on, the head
// turns to the lens; then the camera hops to the lens (at the phone, or at arm's length in front of the face, a little
// above and to the side), looking back at them, the same way as an eye picture. With the NSFW switch and
// wcNsfwSelfies, an adult NPC out of the player's sight may take one with a piece or two of clothing off (Pictures.cpp's
// undressing: put back right after, the equip events stopped, a journal for a crash). The vision row describes it with
// snchatbox_describe_selfie.
// With EnaPoser, an eye picture is taken the same way when the NPC is free: they hold up the slate in one of its photo
// poses, and the picture is taken from it.

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    struct EyePic
    {
        std::string file, description, place;
        int day = 0;
        bool selfie = false, nsfw = false;
    };
    std::mutex g_mx;   // g_bank, g_names, g_loaded
    std::map<std::string, std::deque<EyePic>> g_bank;   // lower-case name -> their eye pictures, oldest first
    std::map<std::string, std::string> g_names;          // lower-case name -> as written
    bool g_loaded = false;

    // The hop (game thread only, but for g_hopOn).
    std::atomic<bool> g_hopOn{ false };
    RE::NiPoint3 g_eye, g_fwd;
    bool g_menusShown = true;
    RE::NiAVObject* g_firstPerson = nullptr;
    std::uint32_t g_serial = 0;
    Clock::time_point g_next{}, g_hopStarted{};
    std::atomic<bool> g_worldReady{ false };
    std::atomic<bool> g_describing{ false };
    int g_cameraDrift = 0;   // hops whose frame was not where the camera was put (another mod moving the camera)

    struct Shot
    {
        std::string name, key, place, when;
        std::vector<std::string> people;
        std::uint32_t serial = 0;
        bool selfie = false;
        std::string face, gesture, pose, off;   // a selfie: the face, the free hand, EnaPoser's pose, what was taken off
    };
    Shot g_shot;

    // A pose struck before the shot (a selfie; an eye picture in EnaPoser's photo pose). Game thread.
    struct Prep
    {
        bool on = false;
        RE::FormID fid = 0;
        bool ena = false, undressed = false;
        Clock::time_point started{}, shootAt{};
        Shot shot;
    };
    Prep g_prep;
    std::atomic<bool> g_snapOn{ false };   // the hop draws a snapped selfie: arm and hand set each frame
    RE::FormID g_snapFid = 0;
    Poses::SnapPlan g_snapPlan;
    Clock::time_point g_nextSelfie{};

    std::filesystem::path BankFile() { return Pictures::FolderFs() / L"eyes.json"; }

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
    bool On() { return Flag("wcEyes", true) && Flag("wcPictures", true) && Config::Get("worldChat") != json(false); }

    std::string Slug(const std::string& a_text)
    {
        std::string out;
        for (const char c : Util::Lower(a_text)) {
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
            else if (!out.empty() && out.back() != '_') out += '_';
        }
        while (!out.empty() && out.back() == '_') out.pop_back();
        return out.empty() ? std::string("npc") : out;
    }

    void Load()   // g_mx held
    {
        if (g_loaded) return;
        g_loaded = true;
        try {
            std::ifstream in(BankFile(), std::ios::binary);
            if (!in) return;
            const auto j = json::parse(in, nullptr, false);
            if (!j.is_object()) return;
            for (const auto& [key, p] : j.value("npcs", json::object()).items()) {
                g_names[key] = p.value("name", key);
                auto& bank = g_bank[key];
                for (const auto& e : p.value("pictures", json::array())) {
                    EyePic pic{ e.value("file", std::string{}), e.value("description", std::string{}), e.value("place", std::string{}), e.value("day", 0),
                        e.value("selfie", false), e.value("nsfw", false) };
                    std::error_code ec;
                    if (!pic.file.empty() && std::filesystem::exists(Pictures::FolderFs() / std::filesystem::path(pic.file), ec)) bank.push_back(std::move(pic));
                }
            }
        } catch (...) {}
    }
    void Save()   // g_mx held
    {
        json npcs = json::object();
        for (const auto& [key, bank] : g_bank) {
            if (bank.empty()) continue;
            json pics = json::array();
            for (const auto& p : bank) {
                json e = { { "file", p.file }, { "description", p.description }, { "place", p.place }, { "day", p.day } };
                if (p.selfie) e["selfie"] = true;
                if (p.nsfw) e["nsfw"] = true;
                pics.push_back(std::move(e));
            }
            npcs[key] = { { "name", g_names.contains(key) ? g_names[key] : key }, { "pictures", pics } };
        }
        try {
            std::ofstream out(BankFile(), std::ios::binary | std::ios::trunc);
            out << Util::Dump({ { "version", 1 }, { "npcs", npcs } }, 1);
        } catch (...) {}
    }

    std::string PlaceOf(RE::Actor* a_actor)   // game thread
    {
        auto* loc = a_actor ? a_actor->GetCurrentLocation() : nullptr;
        std::string place = loc && loc->GetName() && *loc->GetName() ? Util::GameText(loc->GetName()) : std::string{};
        auto* cell = a_actor ? a_actor->GetParentCell() : nullptr;
        if (cell && cell->IsInteriorCell() && cell->GetFullName() && *cell->GetFullName()) {
            const auto room = Util::GameText(cell->GetFullName());
            if (Util::Lower(room) != Util::Lower(place)) place = place.empty() ? room : room + ", " + place;
        }
        return place;
    }
    std::string WhenText()   // game thread
    {
        auto* cal = RE::Calendar::GetSingleton();
        if (!cal) return {};
        const float h = cal->GetHour();
        const char* part = h < 5 ? "at night" : h < 8 ? "at dawn" : h < 12 ? "in the morning" : h < 17 ? "in the afternoon" : h < 20 ? "in the evening" : "at night";
        std::string out = part;
        if (auto* sky = RE::Sky::GetSingleton(); sky && sky->currentWeather) {
            const auto flags = sky->currentWeather->data.flags;
            if (flags.any(RE::TESWeather::WeatherDataFlag::kSnow)) out += ", in snow";
            else if (flags.any(RE::TESWeather::WeatherDataFlag::kRainy)) out += ", in the rain";
        }
        return out;
    }
    RE::NiPoint3 HeadOf(RE::Actor* a_actor)
    {
        if (auto* root = a_actor ? a_actor->Get3D() : nullptr) {
            if (auto* head = root->GetObjectByName("NPC Head [Head]")) return head->world.translate;
        }
        auto p = a_actor ? a_actor->GetPosition() : RE::NiPoint3{};
        p.z += 115.0f;
        return p;
    }
    RE::NiPoint3 Unit(RE::NiPoint3 a_v)
    {
        const float len = std::sqrt(a_v.x * a_v.x + a_v.y * a_v.y + a_v.z * a_v.z);
        return len > 1e-4f ? RE::NiPoint3{ a_v.x / len, a_v.y / len, a_v.z / len } : RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
    }
    RE::NiPoint3 Cross(const RE::NiPoint3& a, const RE::NiPoint3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    float Dot(const RE::NiPoint3& a, const RE::NiPoint3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    RE::NiPoint3 Column(const RE::NiMatrix3& m, int c) { return { m.entry[0][c], m.entry[1][c], m.entry[2][c] }; }
    void SetColumn(RE::NiMatrix3& m, int c, const RE::NiPoint3& v)
    {
        m.entry[0][c] = v.x;
        m.entry[1][c] = v.y;
        m.entry[2][c] = v.z;
    }

    // The rotation that looks along a_fwd, level, with the same axis roles as the camera root has now (which of its
    // axes looks forward and which points up are read from the camera, not assumed).
    std::optional<RE::NiMatrix3> LookRotation(const RE::NiMatrix3& a_now, const RE::NiPoint3& a_nowFwd, const RE::NiPoint3& a_fwd)
    {
        const RE::NiPoint3 worldUp{ 0.0f, 0.0f, 1.0f };
        int cf = 0, cu = 0;
        float bf = -1.0f, bu = -1.0f;
        for (int c = 0; c < 3; ++c) {
            const float d = std::abs(Dot(Column(a_now, c), a_nowFwd));
            if (d > bf) { bf = d; cf = c; }
        }
        for (int c = 0; c < 3; ++c) {
            if (c == cf) continue;
            const float d = std::abs(Dot(Column(a_now, c), worldUp));
            if (d > bu) { bu = d; cu = c; }
        }
        if (bf < 0.8f || bu < 0.3f) return std::nullopt;   // the camera is tilted too far to read its axes
        const int cr = 3 - cf - cu;
        const float sf = Dot(Column(a_now, cf), a_nowFwd) >= 0.0f ? 1.0f : -1.0f;
        const float su = Dot(Column(a_now, cu), worldUp) >= 0.0f ? 1.0f : -1.0f;
        const auto F0 = Column(a_now, cf) * sf, U0 = Column(a_now, cu) * su;
        const float k = Dot(Column(a_now, cr), Cross(F0, U0)) >= 0.0f ? 1.0f : -1.0f;
        const auto f = Unit(a_fwd);
        auto u = worldUp - f * Dot(worldUp, f);
        u = Unit(u);
        RE::NiMatrix3 out = a_now;
        SetColumn(out, cf, f * sf);
        SetColumn(out, cu, u * su);
        SetColumn(out, cr, Cross(f, u) * k);
        return out;
    }

    void Restore();   // game thread
    void PrepFrame();   // game thread
    void EndPrep();     // game thread

    // The camera's per-frame update: after the game, the slate and a pose being struck get their frame; while a hop
    // runs, the camera root goes to the NPC's eyes (or the selfie's lens).
    void HopFrame(RE::PlayerCamera* a_this);
    struct CameraUpdate
    {
        static void thunk(RE::PlayerCamera* a_this)
        {
            func(a_this);
            Util::Safely("The camera's frame", [&] {
                Slate::Frame();
                PrepFrame();
                HopFrame(a_this);
            });
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };
    void HopFrame(RE::PlayerCamera* a_this)
    {
        {
            if (!g_hopOn.load() || !Screen::HopActive()) return;
            auto* root = a_this ? a_this->cameraRoot.get() : nullptr;
            auto* cam = RE::Main::WorldRootCamera();
            if (!root || !cam) return;
            RE::NiPoint3 origin, nowFwd;
            if (!cam->WindowPointToRay(1, 1, origin, nowFwd, 2.0f, 2.0f)) return;
            const auto rot = LookRotation(root->world.rotate, Unit(nowFwd), g_fwd);
            if (!rot) return;
            RE::NiTransform world;
            world.rotate = *rot;
            world.translate = g_eye;
            world.scale = root->world.scale;
            root->local = root->parent ? root->parent->world.Invert() * world : world;
            RE::NiUpdateData ud{};
            root->Update(ud);
            const auto p = cam->world.translate;
            if (std::abs(p.x - g_eye.x) + std::abs(p.y - g_eye.y) + std::abs(p.z - g_eye.z) > 60.0f) {
                ++g_cameraDrift;   // something else holds the camera: not this frame
                return;
            }
            if (g_prep.on && g_prep.shot.selfie) {   // a selfie: the eyes stay on the lens
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_prep.fid); actor && actor->Is3DLoaded()) {
                    if (auto* process = actor->GetActorRuntimeData().currentProcess) {
                        auto at = g_eye;
                        process->SetHeadtrackTarget(actor, at);
                    }
                }
            }
            if (g_snapOn.load()) {   // the selfie's arm and hand, set after the game's animation for this frame
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_snapFid); actor && actor->Is3DLoaded()) Poses::ApplySnap(actor, g_snapPlan);
            }
            Screen::MarkHopFrame();
        }
    }
    bool g_hooked = false;
    void HookCamera()
    {
        if (g_hooked) return;
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCamera[0] };
        CameraUpdate::func = vtbl.write_vfunc(0x2, CameraUpdate::thunk);
        g_hooked = true;
        logger::info("Eye pictures: the camera update is hooked");
    }

    // Game thread: back to normal after a hop (or when one is given up).
    void Restore()
    {
        g_hopOn = false;
        Screen::EndHop();
        if (auto* ui = RE::UI::GetSingleton(); ui && g_menusShown && !ui->IsShowingMenus()) ui->ShowMenus(true);
        if (g_firstPerson) {
            g_firstPerson->SetAppCulled(false);
            g_firstPerson = nullptr;
        }
        UIState::HideForSnap(false);
        Pictures::Hold(Pictures::kHoldEyes, false);
        g_snapOn = false;
        EndPrep();
    }

    // The people in front of a_from's eyes, left to right (the player only when their body is drawn).
    std::vector<std::string> PeopleInView(RE::Actor* a_from, const RE::NiPoint3& a_eye, const RE::NiPoint3& a_fwd)
    {
        std::vector<std::pair<float, std::string>> seen;
        auto* lists = RE::ProcessLists::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* camera = RE::PlayerCamera::GetSingleton();
        const auto right = Unit(Cross(a_fwd, RE::NiPoint3{ 0.0f, 0.0f, 1.0f }));
        const auto consider = [&](RE::Actor* a, const std::string& name) {
            if (!a || a == a_from || a->IsDead() || !a->Is3DLoaded() || name.empty()) return;
            const auto to = HeadOf(a) - a_eye;
            const float dist = to.Length();
            if (dist < 30.0f || dist > 2500.0f) return;
            const auto dir = Unit(to);
            const float ahead = Dot(dir, a_fwd);
            if (ahead < std::cos(38.0f * 3.14159f / 180.0f)) return;
            bool unused = false;
            if (!a_from->HasLineOfSight(a, unused)) return;
            seen.emplace_back(Dot(dir, right), name + (dist < 300.0f ? " (close)" : dist > 1200.0f ? " (far off)" : ""));
        };
        if (lists) {
            for (auto& handle : lists->highActorHandles) {
                auto a = handle.get();
                if (!a) continue;
                const char* raw = a->GetDisplayFullName();
                consider(a.get(), raw && *raw ? Util::GameText(raw) : std::string{});
            }
        }
        if (player && camera && camera->IsInThirdPerson()) consider(player, Util::PlayerName());
        std::sort(seen.begin(), seen.end());
        std::vector<std::string> out;
        for (auto& [x, n] : seen) {
            if (out.size() < 6) out.push_back(std::move(n));
        }
        return out;
    }

    // Game thread: the NPC who takes the next eye picture, and where they look from.
    struct Pick
    {
        RE::Actor* actor = nullptr;
        std::string name;
        RE::NiPoint3 eye, fwd;
    };
    std::optional<Pick> Candidate(const std::unordered_set<std::string>& a_wanted)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists || player->IsInCombat()) return std::nullopt;
        const auto here = player->GetPosition();
        auto* topics = RE::MenuTopicManager::GetSingleton();
        const auto speaker = topics ? topics->speaker.get() : RE::NiPointer<RE::TESObjectREFR>{};
        std::vector<std::pair<float, Pick>> options;
        static std::mt19937 rng{ std::random_device{}() };
        std::uniform_real_distribution<float> jitter(0.0f, 600.0f);
        for (auto& handle : lists->highActorHandles) {
            auto a = handle.get();
            if (!a || a->IsDead() || a->IsInCombat() || !a->Is3DLoaded() || a->IsChild()) continue;
            if (speaker && speaker.get() == a.get()) continue;
            const char* raw = a->GetDisplayFullName();
            if (!raw || !*raw) continue;
            const auto name = Util::GameText(raw);
            const auto key = Util::Lower(name);
            if (!a_wanted.contains(key)) continue;
            const float d = here.GetDistance(a->GetPosition());
            if (d < 300.0f || d > 3500.0f) continue;
            const auto head = HeadOf(a.get());
            RE::NiPoint3 fwd;
            bool aimed = false;
            if (auto* process = a->GetActorRuntimeData().currentProcess) {   // whom they are looking at
                if (auto target = process->GetHeadtrackTarget().get(); target && target.get() != a.get()) {
                    RE::NiPoint3 at = target->GetPosition();
                    if (auto* ta = target->As<RE::Actor>()) at = HeadOf(ta);
                    else at.z += 60.0f;
                    fwd = Unit(at - head);
                    aimed = fwd.z > -0.7f && fwd.z < 0.7f;
                }
            }
            if (!aimed) {
                const float yaw = a->GetAngleZ();
                fwd = Unit(RE::NiPoint3{ std::sin(yaw), std::cos(yaw), -0.08f });
            }
            const auto eye = head + Unit(RE::NiPoint3{ fwd.x, fwd.y, 0.0f }) * 18.0f + RE::NiPoint3{ 0.0f, 0.0f, 2.0f };
            std::size_t have = 0;
            {
                std::scoped_lock lock(g_mx);
                Load();
                if (const auto it = g_bank.find(key); it != g_bank.end()) have = it->second.size();
            }
            // Fewer pictures first, followers a little ahead, and some chance among the rest.
            const float score = static_cast<float>(have) * 400.0f + d * 0.2f - (a->IsPlayerTeammate() ? 500.0f : 0.0f) + jitter(rng);
            options.push_back({ score, Pick{ a.get(), name, eye, fwd } });
        }
        if (options.empty()) return std::nullopt;
        std::sort(options.begin(), options.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        return options.front().second;
    }

    // Worker thread: the read frame to a picture in the NPC's bank, described by SkyrimNet.
    void Keep(std::vector<std::uint8_t> a_rgba, int a_w, int a_h, Shot a_shot)
    {
        int cw = a_w, ch = a_h;   // 16:9 from the middle (an ultrawide screen loses its sides); a selfie stands up (4:5)
        if (a_shot.selfie) {
            if (cw * 5 > ch * 4) cw = ch * 4 / 5;
            else ch = cw * 5 / 4;
        } else if (cw * 9 > ch * 16) {
            cw = ch * 16 / 9;
        } else {
            ch = cw * 9 / 16;
        }
        int ow = 0, oh = 0;
        const auto pic = Screen::Fit(a_rgba, a_w, (a_w - cw) / 2, (a_h - ch) / 2, cw, ch, a_shot.selfie ? 1024 : 1280, ow, oh);
        const auto jpg = Pictures::Jpeg(pic.data(), ow, oh, 86);
        const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const auto file = std::format("{}_{}_{}.jpg", a_shot.selfie ? "selfie" : "eye", Slug(a_shot.name), stamp);
        const char* what = a_shot.selfie ? "Selfies" : "Eye pictures";
        if (jpg.empty() || !Screen::Write(Pictures::FolderFs() / std::filesystem::path(file), jpg)) {
            logger::warn("{}: {}'s picture could not be saved", what, a_shot.name);
            return;
        }
        const bool canAsk = SkyNet::Available() && PublicSendCustomPromptToLLM && PublicGetVersion && PublicGetVersion() >= 8;
        if (!canAsk) {
            std::error_code ec;
            std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(file), ec);
            return;
        }
        const auto rowValue = Config::Get("wcVisionRow");
        auto row = rowValue.is_string() ? Util::Trim(rowValue.get<std::string>()) : std::string{};
        if (row.empty()) row = "vision";
        json ctx = { { "imageDataUrl", "data:image/jpeg;base64," + Screen::Base64Of(jpg) }, { "npc_name", a_shot.name },
            { "place", a_shot.place }, { "time", a_shot.when }, { "people", a_shot.people }, { "player_name", Util::PlayerName() },
            { "nsfw", Flag("wcNsfw", false) } };
        ctx["device"] = Slate::Device();
        if (a_shot.selfie) {
            ctx["face"] = a_shot.face;
            ctx["gesture"] = a_shot.gesture;
            ctx["posed"] = !a_shot.pose.empty();
            ctx["undressed"] = a_shot.off;
        }
        g_describing = true;
        logger::info("{}: {} took a {} at {} ({}x{}, {} KB, {} others in view{}); asking the '{}' row", what, a_shot.name,
            a_shot.selfie ? "selfie" : "picture", a_shot.place.empty() ? std::string("?") : a_shot.place, ow, oh, jpg.size() / 1024,
            a_shot.people.size(), a_shot.off.empty() ? std::string{} : ", " + a_shot.off + " off", row);
        const auto day = static_cast<int>(RE::Calendar::GetSingleton() ? RE::Calendar::GetSingleton()->GetDaysPassed() : 0.0f);
        const bool queued = PublicSendCustomPromptToLLM(a_shot.selfie ? "snchatbox_describe_selfie" : "snchatbox_describe_eye", row.c_str(), Util::Dump(ctx).c_str(),
            [file, a_shot, day, what](const char* a_response, int a_success) {
                g_describing = false;
                auto text = Util::Trim(a_response ? a_response : "");
                while (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front()) text = Util::Trim(text.substr(1, text.size() - 2));
                std::replace(text.begin(), text.end(), '\n', ' ');
                if (text.size() > 500) text = text.substr(0, 500);
                std::error_code ec;
                if (!a_success || text.empty()) {
                    logger::warn("{}: no description for {}'s picture: {}", what, a_shot.name, text.substr(0, 200));
                    std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(file), ec);
                    return;
                }
                std::scoped_lock lock(g_mx);
                Load();
                g_names[a_shot.key] = a_shot.name;
                auto& bank = g_bank[a_shot.key];
                bank.push_back({ file, text, a_shot.place, day, a_shot.selfie, !a_shot.off.empty() });
                const auto keep = static_cast<std::size_t>(a_shot.selfie ? Num("wcSelfiesCount", 8, 1, 40) : Num("wcEyesCount", 12, 1, 40));
                std::size_t kind = 0;
                for (const auto& p : bank) kind += p.selfie == a_shot.selfie ? 1 : 0;
                while (kind > keep) {   // the oldest of the same kind goes
                    const auto it = std::find_if(bank.begin(), bank.end(), [&](const EyePic& p) { return p.selfie == a_shot.selfie; });
                    if (it == bank.end()) break;
                    std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(it->file), ec);
                    bank.erase(it);
                    --kind;
                }
                Save();
                logger::info("{}: {} keeps it ({} of this kind): {}", what, a_shot.name, kind, text.substr(0, 160));
            });
        if (!queued) {
            g_describing = false;
            std::error_code ec;
            std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(file), ec);
        }
    }

    // Game thread: the camera to a_eye looking along a_fwd for the frames drawn, then the picture to Keep.
    bool StartHop(const Shot& a_shot, const RE::NiPoint3& a_eye, const RE::NiPoint3& a_fwd)
    {
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (!ui || !player || !camera || !Screen::Hook()) return false;
        HookCamera();
        g_eye = a_eye;
        g_fwd = a_fwd;
        g_shot = a_shot;
        const bool hold = Flag("wcEyesHold", true);
        if (!Screen::BeginHop(hold, [a_shot](std::vector<std::uint8_t> a_rgba, int a_w, int a_h, std::string a_error) {
                Util::RunOnGameThread([]() { Restore(); });
                if (!a_error.empty() || a_rgba.empty()) {
                    logger::info("{}: {}'s picture failed: {}", a_shot.selfie ? "Selfies" : "Eye pictures", a_shot.name, a_error);
                    return;
                }
                g_cameraDrift = 0;
                Keep(std::move(a_rgba), a_w, a_h, a_shot);
            })) {
            return false;
        }
        g_menusShown = ui->IsShowingMenus();
        if (g_menusShown) ui->ShowMenus(false);
        if (camera->IsInFirstPerson()) {
            if (auto* fp = player->Get3D(true); fp && !fp->GetAppCulled()) {
                fp->SetAppCulled(true);
                g_firstPerson = fp;
            }
        }
        UIState::HideForSnap(true);
        Pictures::Hold(Pictures::kHoldEyes, true);
        g_hopStarted = Clock::now();
        g_hopOn = true;
        return true;
    }

    // Game thread: a pose struck for a picture is taken back (the pose, the face, the slate, clothes).
    void EndPrep()
    {
        if (!g_prep.on) return;
        g_prep.on = false;
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_prep.fid);
        if (g_prep.undressed) Pictures::RedressNpc();
        if (actor && actor->Is3DLoaded()) {
            Slate::Release(actor);
            if (g_prep.ena) Poses::Stop(actor);
            if (g_prep.shot.selfie && !g_prep.shot.face.empty()) Poses::ClearFace(actor);
        }
        Pictures::Hold(Pictures::kHoldEyes, false);
    }

    // The lens of a selfie: at the phone in EnaPoser's pose, else at arm's length in front of the face, a little above
    // and to the right.
    RE::NiPoint3 SelfieLens(RE::Actor* a_actor, bool a_ena)
    {
        const auto head = HeadOf(a_actor);
        if (a_ena) {   // the slate in place of EnaPoser's phone, else the phone itself
            auto c = Slate::Where(a_actor);
            if (!c) c = Poses::PropCenter(a_actor);
            if (c && c->GetDistance(head) > 15.0f && c->GetDistance(head) < 90.0f) return *c + Unit(head - *c) * 2.0f;
        }
        const float yaw = a_actor->GetAngleZ();
        const RE::NiPoint3 fwd{ std::sin(yaw), std::cos(yaw), 0.0f }, up{ 0.0f, 0.0f, 1.0f };
        const auto right = Unit(Cross(fwd, up));
        return head + fwd * 44.0f + right * 9.0f + up * 11.0f;
    }

    // Game thread, every frame while a pose is struck: the head to the lens, and the shot when the pose has settled.
    void PrepFrame()
    {
        if (!g_prep.on || g_hopOn.load()) return;
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_prep.fid);
        const auto now = Clock::now();
        if (!actor || !actor->Is3DLoaded() || actor->IsDead() || actor->IsInCombat() || now - g_prep.started > 8s ||
            (g_prep.undressed && Pictures::InSightOfPlayer(actor))) {
            logger::info("{}: {}'s picture is given up (they {})", g_prep.shot.selfie ? "Selfies" : "Eye pictures", g_prep.shot.name,
                !actor || !actor->Is3DLoaded() ? "are gone" : g_prep.undressed && Pictures::InSightOfPlayer(actor) ? "came into sight" : "were busy");
            EndPrep();
            return;
        }
        const auto lens = g_prep.shot.selfie ? SelfieLens(actor, g_prep.ena) : RE::NiPoint3{};
        if (g_prep.shot.selfie) {
            if (auto* process = actor->GetActorRuntimeData().currentProcess) {
                auto at = lens;
                process->SetHeadtrackTarget(actor, at);
            }
        }
        if (now < g_prep.shootAt) return;
        RE::NiPoint3 eye, fwd;
        if (g_prep.shot.selfie) {
            eye = lens;
            fwd = Unit(HeadOf(actor) - lens);
            Slate::Show(actor, false);       // the slate is at the lens: out of the picture
            Poses::HideProps(actor, true);
            if (!g_prep.ena) {
                g_snapFid = actor->GetFormID();
                g_snapPlan = { lens, g_prep.shot.gesture };
                g_snapOn = true;
            }
            g_prep.shot.people = PeopleInView(actor, eye, fwd);
        } else {   // EnaPoser's photo pose: from the slate held up, looking where they face
            const auto head = HeadOf(actor);
            auto c = Slate::Where(actor);
            if (!c) c = Poses::PropCenter(actor);
            const float yaw = actor->GetAngleZ();
            fwd = Unit(RE::NiPoint3{ std::sin(yaw), std::cos(yaw), -0.08f });
            eye = c && c->GetDistance(head) < 90.0f ? *c + fwd * 3.0f : head + Unit(RE::NiPoint3{ fwd.x, fwd.y, 0.0f }) * 18.0f;
            Slate::Show(actor, false);
            Poses::HideProps(actor, true);
            g_prep.shot.people = PeopleInView(actor, eye, fwd);
        }
        g_prep.shot.serial = ++g_serial;
        if (!StartHop(g_prep.shot, eye, fwd)) {
            g_snapOn = false;
            EndPrep();
        }
    }

    // Game thread: who takes the next selfie (a free NPC of the channel near the player).
    RE::Actor* SelfieCandidate(const std::unordered_set<std::string>& a_wanted)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists || player->IsInCombat()) return nullptr;
        static std::mt19937 rng{ std::random_device{}() };
        std::uniform_real_distribution<float> jitter(0.0f, 600.0f);
        std::vector<std::pair<float, RE::Actor*>> options;
        for (auto& handle : lists->highActorHandles) {
            auto a = handle.get();
            if (!a || !Slate::Free(a.get(), 3000.0f) || Slate::Holds(a.get())) continue;
            if (auto* race = a->GetRace(); race && race->IsChildRace()) continue;
            const char* raw = a->GetDisplayFullName();
            if (!raw || !*raw) continue;
            const auto key = Util::Lower(Util::GameText(raw));
            if (!a_wanted.contains(key)) continue;
            const float d = player->GetPosition().GetDistance(a->GetPosition());
            if (d < 250.0f) continue;
            std::size_t have = 0;
            {
                std::scoped_lock lock(g_mx);
                Load();
                if (const auto it = g_bank.find(key); it != g_bank.end()) {
                    for (const auto& p : it->second) have += p.selfie ? 1 : 0;
                }
            }
            options.push_back({ static_cast<float>(have) * 400.0f + d * 0.2f - (a->IsPlayerTeammate() ? 500.0f : 0.0f) + jitter(rng), a.get() });
        }
        if (options.empty()) return nullptr;
        std::sort(options.begin(), options.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        return options.front().second;
    }

    // Game thread: a pose struck for a picture: a selfie, or (a_selfie false) an eye picture in EnaPoser's photo pose.
    bool BeginPrep(RE::Actor* a_actor, bool a_selfie)
    {
        static std::mt19937 rng{ std::random_device{}() };
        const auto pick = [&](const std::vector<std::string>& a_list) {
            return a_list.empty() ? std::string{} : a_list[std::uniform_int_distribution<std::size_t>(0, a_list.size() - 1)(rng)];
        };
        Prep prep;
        prep.on = true;
        prep.fid = a_actor->GetFormID();
        prep.started = Clock::now();
        prep.shot.name = Util::GameText(a_actor->GetDisplayFullName());
        prep.shot.key = Util::Lower(prep.shot.name);
        prep.shot.place = PlaceOf(a_actor);
        prep.shot.when = WhenText();
        prep.shot.selfie = a_selfie;
        const auto poses = Poses::EnaPoses(a_selfie ? Poses::Use::Selfie : Poses::Use::Photo);
        if ((a_selfie ? Flag("wcSelfiePoses", true) : Flag("wcEyesPoses", true)) && !poses.empty()) {
            const auto pose = pick(poses);
            if (Poses::Play(a_actor, pose)) {
                prep.ena = true;
                prep.shot.pose = pose;
                Slate::Swap(a_actor);   // EnaPoser's phone becomes the slate
            }
        }
        if (!a_selfie && !prep.ena) return false;   // an eye picture without the pose is taken the old way
        if (a_selfie) {
            if (!prep.ena && Flag("wcSelfieGestures", true)) prep.shot.gesture = pick({ "vsign", "vsign", "thumbsup", "wave", "", "" });
            if (Flag("wcSelfieFaces", true)) {
                prep.shot.face = Poses::PickSelfieFace();
                if (!prep.shot.face.empty() && !Poses::SetFace(a_actor, prep.shot.face, true)) prep.shot.face.clear();
            }
            if (Flag("wcNsfw", false) && Flag("wcNsfwSelfies", true) && Pictures::AdultNpc(a_actor) && !Pictures::InSightOfPlayer(a_actor) &&
                std::uniform_int_distribution<int>(0, 99)(rng) < 40) {
                prep.shot.off = Pictures::UndressNpc(a_actor);
                prep.undressed = !prep.shot.off.empty();
            }
        }
        prep.shootAt = prep.started + (prep.ena ? 1700ms : 800ms) + (prep.undressed ? 700ms : 0ms);
        Pictures::Hold(Pictures::kHoldEyes, true);
        g_prep = std::move(prep);
        logger::debug("{}: {} strikes a pose ({}{}{})", a_selfie ? "Selfies" : "Eye pictures", g_prep.shot.name,
            g_prep.ena ? "EnaPoser " + g_prep.shot.pose : g_prep.shot.gesture.empty() ? std::string("arm out") : "arm out, " + g_prep.shot.gesture,
            g_prep.shot.face.empty() ? std::string{} : ", face " + g_prep.shot.face, g_prep.undressed ? ", " + g_prep.shot.off + " off" : std::string{});
        return true;
    }
}

namespace Eyes
{
    void SetWorldReady(bool a_ready)
    {
        g_worldReady = a_ready;
        if (!a_ready && (g_hopOn.load() || g_prep.on)) {
            Util::RunOnGameThread([]() {
                if (g_hopOn.load()) Restore();
                EndPrep();
            });
        }
        if (a_ready) Util::RunOnGameThread([]() { HookCamera(); });   // the slate's frame runs from the camera's update
        g_next = Clock::now() + 2min;
        g_nextSelfie = Clock::now() + 3min;
    }

    void Tick(const std::unordered_set<std::string>& a_wanted)
    {
        const auto now = Clock::now();
        if (g_hopOn.load()) {   // a hop that never got its frames (the camera held by another mod, a menu)
            if (now - g_hopStarted > 2s) {
                logger::info("Eye pictures: {}'s picture was not drawn in time; given up", g_shot.name);
                Restore();
                ++g_cameraDrift;   // three of these in a row and it waits half an hour
                g_next = now + 2min;
            }
            return;
        }
        if (g_prep.on) return;   // a pose is being struck (its frames handle it)
        const bool eyes = On(), selfies = Flag("wcSelfies", true) && Flag("wcPictures", true) && Config::Get("worldChat") != json(false);
        if (!g_worldReady.load() || (!eyes && !selfies) || g_describing.load() || Snap::Aiming() || UIState::IsOpen()) return;
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (!ui || !player || !camera || ui->GameIsPaused() || player->IsInCombat() || camera->IsInFreeCameraMode()) return;
        for (const char* menu : { "Dialogue Menu", "Console", "Loading Menu", "InventoryMenu", "MapMenu", "Crafting Menu", "Book Menu",
                 "Sleep/Wait Menu", "ContainerMenu", "BarterMenu", "MagicMenu", "TweenMenu", "Journal Menu", "Lockpicking Menu" }) {
            if (ui->IsMenuOpen(menu)) return;
        }
        if (g_cameraDrift >= 3) {   // three hops in a row the camera would not move: another mod holds it
            g_next = now + 30min;
            g_nextSelfie = now + 30min;
            g_cameraDrift = 0;
            logger::info("Eye pictures: the camera did not follow three times (another camera mod?); trying again in 30 minutes");
            return;
        }
        if (selfies && now >= g_nextSelfie) {
            g_nextSelfie = now + std::chrono::minutes(Num("wcSelfiesMinutes", 8, 1, 120));
            if (auto* who = SelfieCandidate(a_wanted); who && BeginPrep(who, true)) return;
            g_nextSelfie = now + 60s;
        }
        if (!eyes || now < g_next) return;
        g_next = now + std::chrono::minutes(Num("wcEyesMinutes", 5, 1, 120));
        const auto pick = Candidate(a_wanted);
        if (!pick) {
            g_next = now + 45s;
            return;
        }
        // With EnaPoser, a free NPC holds up the slate in a photo pose first; otherwise from their eyes at once.
        if (!Poses::EnaPoses(Poses::Use::Photo).empty() && Flag("wcEyesPoses", true) && Slate::Free(pick->actor, 3500.0f) && !Slate::Holds(pick->actor) &&
            BeginPrep(pick->actor, false)) {
            return;
        }
        Shot shot;
        shot.name = pick->name;
        shot.key = Util::Lower(pick->name);
        shot.place = PlaceOf(pick->actor);
        shot.when = WhenText();
        shot.people = PeopleInView(pick->actor, pick->eye, pick->fwd);
        shot.serial = ++g_serial;
        if (StartHop(shot, pick->eye, pick->fwd)) logger::debug("Eye pictures: {} looks ({} in view)", shot.name, shot.people.size());
    }

    std::vector<Pictures::Pic> Of(const std::string& a_name)
    {
        const bool nsfw = Flag("wcNsfw", false);
        std::scoped_lock lock(g_mx);
        Load();
        std::vector<Pictures::Pic> out;
        if (const auto it = g_bank.find(Util::Lower(a_name)); it != g_bank.end()) {
            int eyes = 0, selfies = 0;
            for (auto p = it->second.rbegin(); p != it->second.rend(); ++p) {   // newest first: eye1 / selfie1 is the latest
                const auto where = p->place.empty() ? std::string{} : " at " + p->place;
                if (p->selfie) {
                    ++selfies;
                    if (p->nsfw && !nsfw) continue;   // the undressed ones only while NSFW is on
                    out.push_back({ "selfie" + std::to_string(selfies) + (p->nsfw ? "_nsfw" : ""), p->file, "a selfie they took" + where + ": " + p->description });
                } else {
                    out.push_back({ "eye" + std::to_string(++eyes), p->file, "a picture they took of what they saw" + where + ": " + p->description });
                }
            }
        }
        return out;
    }

    std::string Describe(const std::string& a_file)
    {
        if (!a_file.starts_with("eye_") && !a_file.starts_with("selfie_")) return {};
        std::scoped_lock lock(g_mx);
        Load();
        for (const auto& [key, bank] : g_bank) {
            for (const auto& p : bank) {
                if (p.file == a_file) return p.description + (p.place.empty() ? std::string{} : " (at " + p.place + ")");
            }
        }
        return {};
    }

    std::size_t Count(bool a_selfies)
    {
        std::scoped_lock lock(g_mx);
        Load();
        std::size_t n = 0;
        for (const auto& [key, bank] : g_bank) {
            for (const auto& p : bank) n += p.selfie == a_selfies ? 1 : 0;
        }
        return n;
    }

    void Forget(bool a_selfies)
    {
        std::scoped_lock lock(g_mx);
        Load();
        std::error_code ec;
        for (auto& [key, bank] : g_bank) {
            std::erase_if(bank, [&](const EyePic& p) {
                if (p.selfie != a_selfies) return false;
                std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(p.file), ec);
                return true;
            });
        }
        Save();
    }

    bool Busy(RE::Actor* a_actor)
    {
        if (!a_actor) return false;
        return (g_prep.on && g_prep.fid == a_actor->GetFormID()) || (g_snapOn.load() && g_snapFid == a_actor->GetFormID());
    }

    std::string Place(RE::Actor* a_actor) { return PlaceOf(a_actor); }
    std::string When() { return WhenText(); }
    RE::NiPoint3 Head(RE::Actor* a_actor) { return HeadOf(a_actor); }
}
