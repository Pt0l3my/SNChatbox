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

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    struct EyePic
    {
        std::string file, description, place;
        int day = 0;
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
    };
    Shot g_shot;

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
                    EyePic pic{ e.value("file", std::string{}), e.value("description", std::string{}), e.value("place", std::string{}), e.value("day", 0) };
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
            for (const auto& p : bank) pics.push_back({ { "file", p.file }, { "description", p.description }, { "place", p.place }, { "day", p.day } });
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

    // The camera's per-frame update: after the game, while a hop runs, the camera root goes to the NPC's eyes.
    struct CameraUpdate
    {
        static void thunk(RE::PlayerCamera* a_this)
        {
            func(a_this);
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
            Screen::MarkHopFrame();
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };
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
        int cw = a_w, ch = a_h;   // 16:9 from the middle (an ultrawide screen loses its sides)
        if (cw * 9 > ch * 16) cw = ch * 16 / 9;
        else ch = cw * 9 / 16;
        int ow = 0, oh = 0;
        const auto pic = Screen::Fit(a_rgba, a_w, (a_w - cw) / 2, (a_h - ch) / 2, cw, ch, 1280, ow, oh);
        const auto jpg = Pictures::Jpeg(pic.data(), ow, oh, 86);
        const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const auto file = std::format("eye_{}_{}.jpg", Slug(a_shot.name), stamp);
        if (jpg.empty() || !Screen::Write(Pictures::FolderFs() / std::filesystem::path(file), jpg)) {
            logger::warn("Eye pictures: {}'s picture could not be saved", a_shot.name);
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
        const json ctx = { { "imageDataUrl", "data:image/jpeg;base64," + Screen::Base64Of(jpg) }, { "npc_name", a_shot.name },
            { "place", a_shot.place }, { "time", a_shot.when }, { "people", a_shot.people }, { "player_name", Util::PlayerName() },
            { "nsfw", Flag("wcNsfw", false) } };
        g_describing = true;
        logger::info("Eye pictures: {} took a picture at {} ({}x{}, {} KB, {} in view); asking the '{}' row", a_shot.name,
            a_shot.place.empty() ? std::string("?") : a_shot.place, ow, oh, jpg.size() / 1024, a_shot.people.size(), row);
        const auto day = static_cast<int>(RE::Calendar::GetSingleton() ? RE::Calendar::GetSingleton()->GetDaysPassed() : 0.0f);
        const bool queued = PublicSendCustomPromptToLLM("snchatbox_describe_eye", row.c_str(), Util::Dump(ctx).c_str(),
            [file, a_shot, day](const char* a_response, int a_success) {
                g_describing = false;
                auto text = Util::Trim(a_response ? a_response : "");
                while (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front()) text = Util::Trim(text.substr(1, text.size() - 2));
                std::replace(text.begin(), text.end(), '\n', ' ');
                if (text.size() > 500) text = text.substr(0, 500);
                std::error_code ec;
                if (!a_success || text.empty()) {
                    logger::warn("Eye pictures: no description for {}'s picture: {}", a_shot.name, text.substr(0, 200));
                    std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(file), ec);
                    return;
                }
                std::scoped_lock lock(g_mx);
                Load();
                g_names[a_shot.key] = a_shot.name;
                auto& bank = g_bank[a_shot.key];
                bank.push_back({ file, text, a_shot.place, day });
                const auto keep = static_cast<std::size_t>(Num("wcEyesCount", 12, 1, 40));
                while (bank.size() > keep) {
                    std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(bank.front().file), ec);
                    bank.pop_front();
                }
                Save();
                logger::info("Eye pictures: {} keeps a picture of what they saw ({} kept): {}", a_shot.name, bank.size(), text.substr(0, 160));
            });
        if (!queued) {
            g_describing = false;
            std::error_code ec;
            std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(file), ec);
        }
    }
}

namespace Eyes
{
    void SetWorldReady(bool a_ready)
    {
        g_worldReady = a_ready;
        if (!a_ready && g_hopOn.load()) Util::RunOnGameThread([]() { Restore(); });
        g_next = Clock::now() + 2min;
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
        if (!g_worldReady.load() || !On() || now < g_next || g_describing.load() || Snap::Aiming() || UIState::IsOpen()) return;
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
            g_cameraDrift = 0;
            logger::info("Eye pictures: the camera did not follow three times (another camera mod?); trying again in 30 minutes");
            return;
        }
        g_next = now + std::chrono::minutes(Num("wcEyesMinutes", 5, 1, 120));
        const auto pick = Candidate(a_wanted);
        if (!pick) {
            g_next = now + 45s;
            return;
        }
        if (!Screen::Hook()) return;
        HookCamera();
        Shot shot;
        shot.name = pick->name;
        shot.key = Util::Lower(pick->name);
        shot.place = PlaceOf(pick->actor);
        shot.when = WhenText();
        shot.people = PeopleInView(pick->actor, pick->eye, pick->fwd);
        shot.serial = ++g_serial;
        g_eye = pick->eye;
        g_fwd = pick->fwd;
        g_shot = shot;
        const bool hold = Flag("wcEyesHold", true);
        if (!Screen::BeginHop(hold, [shot](std::vector<std::uint8_t> a_rgba, int a_w, int a_h, std::string a_error) {
                Util::RunOnGameThread([]() { Restore(); });
                if (!a_error.empty() || a_rgba.empty()) {
                    logger::info("Eye pictures: {}'s picture failed: {}", shot.name, a_error);
                    return;
                }
                g_cameraDrift = 0;
                Keep(std::move(a_rgba), a_w, a_h, shot);
            })) {
            return;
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
        g_hopStarted = now;
        g_hopOn = true;
        logger::debug("Eye pictures: {} looks ({} in view)", shot.name, shot.people.size());
    }

    std::vector<Pictures::Pic> Of(const std::string& a_name)
    {
        std::scoped_lock lock(g_mx);
        Load();
        std::vector<Pictures::Pic> out;
        if (const auto it = g_bank.find(Util::Lower(a_name)); it != g_bank.end()) {
            int n = 0;
            for (auto p = it->second.rbegin(); p != it->second.rend(); ++p) {   // newest first: eye1 is the latest
                out.push_back({ "eye" + std::to_string(++n), p->file,
                    "a picture they took of what they saw" + (p->place.empty() ? std::string{} : " at " + p->place) + ": " + p->description });
            }
        }
        return out;
    }

    std::string Describe(const std::string& a_file)
    {
        if (!a_file.starts_with("eye_")) return {};
        std::scoped_lock lock(g_mx);
        Load();
        for (const auto& [key, bank] : g_bank) {
            for (const auto& p : bank) {
                if (p.file == a_file) return p.description + (p.place.empty() ? std::string{} : " (at " + p.place + ")");
            }
        }
        return {};
    }

    std::size_t Count()
    {
        std::scoped_lock lock(g_mx);
        Load();
        std::size_t n = 0;
        for (const auto& [key, bank] : g_bank) n += bank.size();
        return n;
    }

    void Forget()
    {
        std::scoped_lock lock(g_mx);
        Load();
        std::error_code ec;
        for (const auto& [key, bank] : g_bank) {
            for (const auto& p : bank) std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(p.file), ec);
        }
        g_bank.clear();
        Save();
    }

    std::string Place(RE::Actor* a_actor) { return PlaceOf(a_actor); }
    std::string When() { return WhenText(); }
    RE::NiPoint3 Head(RE::Actor* a_actor) { return HeadOf(a_actor); }
}
