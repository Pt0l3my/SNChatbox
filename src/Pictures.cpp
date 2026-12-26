// SNChatbox - meme pictures of NPCs, taken with Phantasm (the shared actor renderer, MIT, by Severause) while they
// are near the player, kept on disk with a description each, and posted in World chat from anywhere afterwards.
//
// Each NPC of the channel gets up to wcPictureCount pictures picked at random from the catalog
// (SKSE/Plugins/SNChatbox/memes.json): a pose (one of the NPC's own idles, found by words in their names), an
// expression, a light and a framing. One view of the NPC is opened in Phantasm, its idles are asked for, then for each
// picture the hints are set and a Figure still of what the view shows is taken, saved as a JPEG under the page's
// folder (Magelight/SNChatbox/pictures) and listed in pictures/index.json. One NPC at a time, one picture at a
// time; the view is closed after the last one. Without Phantasm nothing happens.

#include "SNChatbox.h"

#include "Phantasm_API.h"

#include <fstream>
#include <map>
#include <random>
#include <set>
#include <unordered_set>

#pragma warning(push, 0)
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#pragma warning(pop)

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    const PHANTASM_API::Interface1* g_api = nullptr;
    PHANTASM_API::ClientId g_client = 0;
    std::atomic<bool> g_worldReady{ false };
    std::recursive_mutex g_mx;   // Phantasm may answer from inside a call made under it (on the game thread)

    struct Meme
    {
        std::string id, framing, expression, lighting, say, use;
        std::vector<std::string> idle;
        int turn = 0;   // degrees the camera swings around them (a three-quarter or a profile shot)
        int zoom = 0;   // steps closer (3: the face fills the frame)
        std::string face;        // Phantasm's face hint (1.4.0+): morph weights on top of the expression
        bool needsFace = false;  // the picture is its face morphs (an eye roll): not taken without the face hint
    };
    std::vector<Meme> g_catalog;

    struct Entry
    {
        std::string id, file, description;
    };
    struct Person
    {
        std::string name;
        std::vector<Entry> pictures;
    };
    std::map<std::string, Person> g_index;   // lower-case name -> pictures
    std::unordered_map<std::string, Clock::time_point> g_retryAt;

    enum class Step
    {
        Idle,
        Opening,    // the view is opened; waiting for its first frame
        Querying,   // asked for the NPC's idles
        Shooting,   // hints set; a still is asked for once the pose has had time to start
        Closing,    // hints taken back; the view closes on the next turn
    };
    struct Job
    {
        Meme meme;
        std::string idle;    // "" = standing (the idle cycle)
        bool strip = false;  // NSFW (1.13.0): taken with one or two worn pieces off; saved as "<id>_nsfw"
        bool skip = false;   // could not be taken now (they were in sight): the next one
    };
    struct Session
    {
        Step step = Step::Idle;
        std::string name, key;
        RE::FormID fid = 0;
        PHANTASM_API::ViewId view = 0;
        std::vector<Job> jobs;
        std::size_t next = 0;
        Clock::time_point due{}, deadline{};
        bool requested = false;
        std::uint32_t request = 0;
        int saved = 0;
        int queries = 0;
        json bestIdles;                 // the longest idle list answered so far
        Clock::time_point requery{};    // when to ask for the idles again (they fill in as Phantasm reads them)
        int turned = 0, zoomed = 0;     // the camera moves of the current picture, taken back before the next
        int timeoutsInRow = 0;          // two pictures in a row that time out end the session (1.13.0)
        // Undressed pictures (1.13.0): 1 the view frozen before the pieces come off, 2 off, 3 the view frozen before
        // they go back on. The view is frozen around each change, as Phantasm wants for outfit changes.
        int stripPhase = 0;
        Clock::time_point stripAt{};
        bool stripVoid = false;         // put back on before the picture came: it is not kept
        std::string missing;            // "Vampire Armor and Boots", for the description
    };
    Session g_s;
    Clock::time_point g_nextLook{};
    std::atomic<unsigned> g_held{ 0 };   // the player is taking a picture (1), an NPC's eye picture is taken (2): wait
    std::atomic<int> g_writing{ 0 };

    std::filesystem::path GameFolder()
    {
        wchar_t buf[MAX_PATH]{};
        ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path();
    }
    std::filesystem::path Folder() { return GameFolder() / L"Data" / L"Magelight" / L"SNChatbox" / L"pictures"; }
    // Before 1.10.0 the page and its pictures were under Data/PrismaUI/views/SNChatbox: pictures found there are
    // copied over once (the old ones stay where they are).
    void MoveOldPictures()
    {
        std::error_code ec;
        const auto old = GameFolder() / L"Data" / L"PrismaUI" / L"views" / L"SNChatbox" / L"pictures";
        if (!std::filesystem::exists(old / L"index.json", ec) || std::filesystem::exists(Folder() / L"index.json", ec)) return;
        std::filesystem::create_directories(Folder(), ec);
        std::filesystem::copy(old, Folder(), std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_existing, ec);
        if (ec) logger::warn("Pictures: the pictures in the old folder could not be copied over: {}", ec.message());
        else logger::info("Pictures: pictures from the old folder (Data/PrismaUI/views/SNChatbox/pictures) copied to Data/Magelight/SNChatbox/pictures");
    }
    // The menu's previews: a small PNG of each picture (the menu's texture loader is sure of PNG).
    std::filesystem::path ThumbOf(const std::string& a_file)
    {
        auto name = std::filesystem::path(a_file).stem().string() + ".png";
        return Folder() / L"thumbs" / std::filesystem::path(name);
    }
    std::filesystem::path IndexPath() { return Folder() / L"index.json"; }

    float Num(const char* a_key, float a_default)
    {
        const auto v = Config::Get(a_key);
        return v.is_number() ? v.get<float>() : a_default;
    }
    bool On()
    {
        const auto v = Config::Get("wcPictures");
        return (!v.is_boolean() || v.get<bool>()) && Config::Get("worldChat") != json(false);
    }
    int Wanted() { return std::clamp(static_cast<int>(Num("wcPictureCount", 12.0f)), 1, 24); }

    // a-z, 0-9 and '_' only: the file name goes into a URL on the page.
    std::string Slug(const std::string& a_text)
    {
        std::string out;
        for (const char c : Util::Lower(a_text)) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
            if (ok) out += c;
            else if (!out.empty() && out.back() != '_') out += '_';
        }
        while (!out.empty() && out.back() == '_') out.pop_back();
        return out.empty() ? std::string("npc") : out;
    }

    void LoadCatalog()
    {
        g_catalog.clear();
        const auto path = GameFolder() / L"Data" / L"SKSE" / L"Plugins" / L"SNChatbox" / L"memes.json";
        try {
            std::ifstream in(path);
            if (!in) {
                logger::info("Pictures: no meme catalog at Data/SKSE/Plugins/SNChatbox/memes.json");
                return;
            }
            const auto j = json::parse(in);
            for (const auto& m : j.value("memes", json::array())) {
                if (!m.is_object()) continue;
                Meme meme{ Slug(m.value("id", std::string{})), Util::Lower(m.value("framing", std::string("figure"))),
                    Util::Lower(m.value("expression", std::string{})), Util::Lower(m.value("lighting", std::string("hearth"))),
                    m.value("say", std::string{}), m.value("use", std::string{}) };
                for (const auto& w : m.value("idle", json::array())) {
                    if (w.is_string() && !w.get<std::string>().empty()) meme.idle.push_back(w.get<std::string>());
                }
                if (const auto t = m.find("turn"); t != m.end() && t->is_number()) meme.turn = std::clamp(t->get<int>(), -90, 90);
                if (const auto z = m.find("zoom"); z != m.end() && z->is_number()) meme.zoom = std::clamp(z->get<int>(), 0, 3);
                meme.face = m.value("face", std::string{});
                meme.needsFace = m.value("needsFace", false) && !meme.face.empty();
                if (meme.id != "npc" && !meme.say.empty()) g_catalog.push_back(std::move(meme));
            }
            logger::info("Pictures: {} meme(s) in the catalog", g_catalog.size());
        } catch (const std::exception& e) {
            logger::warn("Pictures: the meme catalog could not be read: {}", e.what());
        }
    }

    void SaveIndex();
    void LoadIndex()
    {
        std::scoped_lock lock(g_mx);
        g_index.clear();
        try {
            json j;
            {
                std::ifstream in(IndexPath());
                if (!in) return;
                j = json::parse(in);
            }   // closed before SaveIndex below (1.12.0 saved over the open file: "rename: Access is denied")
            const bool sweep = !j.value("cameraFixed", false);
            for (const auto& [key, p] : j.value("npcs", json::object()).items()) {
                Person person{ p.value("name", key), {} };
                for (const auto& e : p.value("pictures", json::array())) {
                    person.pictures.push_back({ e.value("id", std::string{}), e.value("file", std::string{}), e.value("description", std::string{}) });
                }
                g_index[key] = std::move(person);
            }
            {   // pictures whose file is gone (deleted by hand, or an index that was not saved after a sweep) are dropped
                int missing = 0;
                for (auto& [key, person] : g_index) {
                    missing += static_cast<int>(std::erase_if(person.pictures, [](const Entry& e) {
                        std::error_code ec;
                        return e.file.empty() || !std::filesystem::exists(Folder() / std::filesystem::path(e.file), ec);
                    }));
                }
                if (missing > 0) {
                    logger::info("Pictures: {} picture(s) in the index have no file; dropped, they are taken again", missing);
                    if (!sweep) SaveIndex();
                }
            }
            if (sweep) {   // once, coming from 1.11.0: its whole-figure pictures with a zoom could miss the NPC; taken again
                // (1.12.0 deleted every picture under 20 KB instead, and good whole-figure ones are often that small.)
                std::set<std::string> zoomed;
                for (const auto& m : g_catalog) {
                    if (m.zoom > 0 && m.framing != "face") zoomed.insert(m.id);
                }
                int gone = 0;
                for (auto& [key, person] : g_index) {
                    std::erase_if(person.pictures, [&](const Entry& e) {
                        if (!zoomed.contains(e.id)) return false;
                        std::error_code ec;
                        std::filesystem::remove(Folder() / std::filesystem::path(e.file), ec);
                        std::filesystem::remove(ThumbOf(e.file), ec);
                        ++gone;
                        return true;
                    });
                }
                SaveIndex();
                logger::info("Pictures: {} zoomed whole-figure picture(s) from 1.11.0 deleted (some missed their NPC); they are taken again", gone);
            }
        } catch (const std::exception& e) {
            logger::warn("Pictures: pictures/index.json could not be read: {}", e.what());
        }
    }

    // g_mx held.
    void SaveIndex()
    {
        json npcs = json::object();
        for (const auto& [key, p] : g_index) {
            json pics = json::array();
            for (const auto& e : p.pictures) pics.push_back({ { "id", e.id }, { "file", e.file }, { "description", e.description } });
            npcs[key] = { { "name", p.name }, { "pictures", pics } };
        }
        try {
            std::filesystem::create_directories(Folder());
            const auto tmp = std::filesystem::path(IndexPath().wstring() + L".tmp");
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out << json{ { "version", 1 }, { "cameraFixed", true }, { "npcs", npcs } }.dump(1);
            }
            // Mod Organizer's virtual folders can refuse a rename over the file now and then ("Access is denied"): try
            // again, then write the file in place.
            std::error_code ec;
            for (int attempt = 0; attempt < 3; ++attempt) {
                std::filesystem::rename(tmp, IndexPath(), ec);
                if (!ec) {
                    if (attempt > 0) logger::info("Pictures: pictures/index.json written on try {}", attempt + 1);
                    return;
                }
                std::this_thread::sleep_for(60ms);
            }
            logger::warn("Pictures: pictures/index.json could not replace the old one ({}, code {}); writing it in place", ec.message(), ec.value());
            {
                std::ofstream out(IndexPath(), std::ios::binary | std::ios::trunc);
                out << json{ { "version", 1 }, { "cameraFixed", true }, { "npcs", npcs } }.dump(1);
                if (!out) throw std::runtime_error("writing it in place failed too");
            }
            std::filesystem::remove(tmp, ec);
        } catch (const std::exception& e) {
            logger::warn("Pictures: pictures/index.json could not be written: {}", e.what());
        }
    }

    std::string Describe(const Meme& a_meme, const std::string& a_name)
    {
        auto text = a_meme.say;
        for (auto at = text.find("{name}"); at != std::string::npos; at = text.find("{name}", at + a_name.size())) text.replace(at, 6, a_name);
        if (!a_meme.use.empty()) text += " (" + a_meme.use + ")";
        return text;
    }

    // g_mx held: the camera back where the view put it (the last picture's turn and zoom undone). A zoom step is one
    // wheel notch (deltaY -120 closer), always at the middle of the picture: with the figure aim Phantasm pans the
    // camera toward the point zoomed at, and that pan is not undone by zooming back. 1.11.0 zoomed at the upper middle,
    // and a close-up whose zoom ran before its face aim took effect left the camera panned off the NPC for the rest of
    // the session (whole-figure pictures of a hand, or of nothing).
    constexpr float kZoomStep = 120.0f;
    void ResetCamera()
    {
        if (!g_s.view) return;
        if (g_s.turned) g_api->Orbit(g_s.view, static_cast<float>(-g_s.turned), 0.0f);
        if (g_s.zoomed) g_api->Zoom(g_s.view, kZoomStep * static_cast<float>(g_s.zoomed), 0.5f, 0.5f);
        g_s.turned = g_s.zoomed = 0;
    }

    // g_mx held: this picture's hints on the view.
    // ---- Undressed pictures (NSFW, 1.13.0) -----------------------------------------------------------------------
    // With the NSFW switch and wcNsfwPictures on, some of an adult NPC's pictures are taken with one or two worn pieces
    // off (the body piece mostly, sometimes with what is under it, or the hands, feet or head). Phantasm draws the real
    // actor, and armour meshes usually carry the body under them, so the pieces are really taken off: only while the NPC
    // is out of the player's sight (in sight again, they go back on at once and the picture is dropped), for a few
    // seconds, and put back with the same enchantment and tempering. The equip events of that NPC in that window are
    // stopped by a sink placed first, so SkyrimNet writes no "unequipped" event into anyone's history and outfit mods do
    // not react; a journal (Data/SKSE/Plugins/SNChatbox/redress.json) puts them back after a crash or a load.
    struct Worn
    {
        RE::TESObjectARMO* armor = nullptr;
        RE::EnchantmentItem* enchantment = nullptr;
        float health = 1.0f;
        std::string name;
    };
    std::vector<Worn> g_off;   // g_mx held: what is off now, and on whom (g_offActor)
    RE::FormID g_offActor = 0;
    std::atomic<RE::FormID> g_swallowActor{ 0 };
    std::atomic<std::int64_t> g_swallowUntil{ 0 };

    class EquipSwallow final : public RE::BSTEventSink<RE::TESEquipEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override
        {
            if (a_event && a_event->actor && a_event->actor->GetFormID() == g_swallowActor.load() &&
                Clock::now().time_since_epoch().count() < g_swallowUntil.load()) {
                return RE::BSEventNotifyControl::kStop;
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    void Swallow(RE::FormID a_actor, std::chrono::seconds a_for)
    {
        static EquipSwallow s_sink;
        static bool s_added = false;
        if (!s_added) {
            if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
                holder->PrependEventSink<RE::TESEquipEvent>(&s_sink);
                s_added = true;
            }
        }
        g_swallowActor = a_actor;
        g_swallowUntil = (Clock::now() + a_for).time_since_epoch().count();
    }
    std::filesystem::path JournalPath() { return GameFolder() / L"Data" / L"SKSE" / L"Plugins" / L"SNChatbox" / L"redress.json"; }

    constexpr int kNsfwPictures = 3;   // undressed pictures per NPC, beyond wcPictureCount
    bool NsfwPictures()
    {
        const auto n = Config::Get("wcNsfw"), p = Config::Get("wcNsfwPictures");
        return n.is_boolean() && n.get<bool>() && (!p.is_boolean() || p.get<bool>());
    }
    bool Adult(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsChild()) return false;
        auto* race = a_actor->GetRace();
        return race && !race->IsChildRace();
    }
    // In the player's sight: the head or the middle of the body inside the camera's view, and nothing in between.
    bool InSight(RE::Actor* a_actor)
    {
        auto* cam = RE::Main::WorldRootCamera();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!cam || !player || !a_actor) return true;
        auto head = Eyes::Head(a_actor);
        auto mid = a_actor->GetPosition();
        mid.z += 60.0f;
        if (!cam->PointInFrustum(head, 40.0f) && !cam->PointInFrustum(mid, 60.0f)) return false;
        bool unused = false;
        return player->HasLineOfSight(a_actor, unused);
    }

    // g_mx held, game thread: one or two worn pieces off a_actor; false if nothing suits.
    bool TakeOff(RE::Actor* a_actor)
    {
        constexpr std::uint32_t kHead = 1u << 0, kHair = 1u << 1, kBody = 1u << 2, kHands = 1u << 3, kFeet = 1u << 7, kCirclet = 1u << 12;
        constexpr std::uint32_t kUnder = (1u << 19) | (1u << 22) | (1u << 24) | (1u << 26);   // slots 49, 52, 54, 56
        struct Piece
        {
            RE::TESObjectARMO* armor;
            RE::ExtraDataList* list;
            std::uint32_t mask;
        };
        std::vector<Piece> worn;
        auto inv = a_actor->GetInventory([](RE::TESBoundObject& o) { return o.IsArmor(); });
        for (auto& [obj, data] : inv) {
            auto& entry = data.second;
            if (!entry || !entry->IsWorn()) continue;
            auto* armor = obj ? obj->As<RE::TESObjectARMO>() : nullptr;
            if (!armor) continue;
            RE::ExtraDataList* list = nullptr;
            if (entry->extraLists) {
                for (auto* x : *entry->extraLists) {
                    if (x && (x->HasType<RE::ExtraWorn>() || x->HasType<RE::ExtraWornLeft>())) { list = x; break; }
                }
            }
            worn.push_back({ armor, list, armor->GetSlotMask().underlying() });
        }
        const auto find = [&](std::uint32_t a_mask) -> std::vector<Piece> {
            std::vector<Piece> out;
            for (const auto& p : worn) {
                if (p.mask & a_mask) out.push_back(p);
            }
            return out;
        };
        static std::mt19937 rng{ std::random_device{}() };
        const auto roll = std::uniform_int_distribution<int>(0, 99)(rng);
        std::vector<Piece> off;
        const auto body = find(kBody);
        if (!body.empty() && roll < 70) {
            off.push_back(body.front());
            if (roll < 30) {
                for (const auto& p : find(kUnder)) {
                    if (!(p.mask & kBody)) off.push_back(p);
                }
            } else if (roll < 45) {
                for (const auto& p : find(kFeet | kHands)) {
                    if (!(p.mask & kBody) && off.size() < 3) off.push_back(p);
                }
            }
        } else {
            auto others = find(kFeet | kHands | kHead | kCirclet | kHair);
            std::erase_if(others, [&](const Piece& p) { return (p.mask & kBody) || (p.mask == kHair); });   // a wig is no piece of clothing
            std::shuffle(others.begin(), others.end(), rng);
            for (std::size_t i = 0; i < others.size() && i < 2; ++i) off.push_back(others[i]);
            if (off.empty() && !body.empty()) off.push_back(body.front());
        }
        if (off.empty()) return false;
        Swallow(a_actor->GetFormID(), 30s);
        auto* mgr = RE::ActorEquipManager::GetSingleton();
        json journal = { { "actor", a_actor->GetFormID() }, { "armors", json::array() } };
        g_off.clear();
        for (const auto& p : off) {
            Worn w{ p.armor, nullptr, 1.0f, p.armor->GetName() ? Util::GameText(p.armor->GetName()) : std::string("clothes") };
            if (p.list) {
                if (const auto* e = p.list->GetByType<RE::ExtraEnchantment>()) w.enchantment = e->enchantment;
                if (const auto* h = p.list->GetByType<RE::ExtraHealth>()) w.health = h->health;
            }
            if (!mgr->UnequipObject(a_actor, p.armor, p.list, 1, nullptr, false, true, false, true)) continue;
            journal["armors"].push_back(p.armor->GetFormID());
            g_off.push_back(std::move(w));
        }
        if (g_off.empty()) return false;
        g_offActor = a_actor->GetFormID();
        try {
            std::ofstream out(JournalPath(), std::ios::binary | std::ios::trunc);
            out << journal.dump();
        } catch (...) {}
        return true;
    }
    // g_mx held, game thread: what TakeOff took off goes back on (the same enchanted or tempered copy where there is one).
    // a_keepJournal: before a load (the save being loaded may hold them off; the journal puts them back after it).
    void PutBack(bool a_keepJournal = false)
    {
        if (g_off.empty()) return;
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_offActor);
        if (actor) {
            Swallow(g_offActor, 3s);
            auto* mgr = RE::ActorEquipManager::GetSingleton();
            auto inv = actor->GetInventory([](RE::TESBoundObject& o) { return o.IsArmor(); });
            for (const auto& w : g_off) {
                RE::ExtraDataList* list = nullptr;
                if (const auto it = inv.find(w.armor); it != inv.end() && it->second.second && it->second.second->extraLists) {
                    for (auto* x : *it->second.second->extraLists) {
                        if (!x) continue;
                        const auto* e = x->GetByType<RE::ExtraEnchantment>();
                        const auto* h = x->GetByType<RE::ExtraHealth>();
                        if ((e ? e->enchantment : nullptr) == w.enchantment && std::abs((h ? h->health : 1.0f) - w.health) < 0.001f) { list = x; break; }
                    }
                }
                mgr->EquipObject(actor, w.armor, list, 1, nullptr, false, true, false, true);
            }
        }
        g_off.clear();
        g_offActor = 0;
        std::error_code ec;
        if (!a_keepJournal) std::filesystem::remove(JournalPath(), ec);
    }
    // Game thread: a journal left by a crash or a load in the middle: the pieces it names go back on.
    void PutBackFromJournal()
    {
        std::error_code ec;
        if (!std::filesystem::exists(JournalPath(), ec)) return;
        try {
            std::ifstream in(JournalPath(), std::ios::binary);
            const auto j = json::parse(in);
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(j.value("actor", 0u));
            if (actor) {
                auto* mgr = RE::ActorEquipManager::GetSingleton();
                for (const auto& f : j.value("armors", json::array())) {
                    auto* armor = f.is_number() ? RE::TESForm::LookupByID<RE::TESObjectARMO>(f.get<RE::FormID>()) : nullptr;
                    if (armor && actor->GetInventoryCounts()[armor] > 0 && !actor->GetWornArmor(armor->GetFormID())) {
                        mgr->EquipObject(actor, armor, nullptr, 1, nullptr, false, true, false, true);
                    }
                }
                logger::info("Pictures: {}'s pieces put back on from the journal (a load or crash came while they were off)", actor->GetName());
            }
        } catch (...) {}
        std::filesystem::remove(JournalPath(), ec);
    }
    // g_mx held: an undressed picture's pieces back on at once (they came into sight, the session ends).
    void PutBackNow(const char* a_why)
    {
        if (g_s.stripPhase == 0 && g_off.empty()) return;
        if (!g_off.empty()) logger::info("Pictures: {}'s pieces back on ({})", g_s.name, a_why);
        PutBack();
        if (g_s.view) {
            g_api->SetHint(g_s.view, "freeze", "off");
            g_api->Refresh(g_s.view);
        }
        if (g_s.stripPhase == 2 || g_s.stripPhase == 1) {
            g_s.stripVoid = true;
            if (!g_s.requested && g_s.next < g_s.jobs.size()) g_s.jobs[g_s.next].skip = true;   // no picture of them dressed under its name
        }
        g_s.stripPhase = 0;
    }

    void ApplyJob()
    {
        const auto& job = g_s.jobs[g_s.next];
        ResetCamera();
        if (job.meme.turn && g_api->Orbit(g_s.view, static_cast<float>(job.meme.turn), 0.0f) == PHANTASM_API::Result::Ok) g_s.turned = job.meme.turn;
        if (job.meme.zoom && g_api->Zoom(g_s.view, -kZoomStep * static_cast<float>(job.meme.zoom), 0.5f, 0.5f) == PHANTASM_API::Result::Ok) g_s.zoomed = job.meme.zoom;
        g_api->SetHint(g_s.view, "idle", job.idle.c_str());   // "" = the idle cycle
        g_api->SetHint(g_s.view, "expression", job.meme.expression.c_str());
        g_api->SetHint(g_s.view, "face", job.meme.face.c_str());   // "" = none; ignored before Phantasm 1.4.0
        g_api->SetHint(g_s.view, "lighting", job.meme.lighting.c_str());
        g_api->SetHint(g_s.view, "aim", job.meme.framing == "face" ? "face" : "figure");
        g_s.due = Clock::now() + (job.idle.empty() ? 2s : 4s);   // the pose and the face settle first
        g_s.deadline = g_s.due + 20s;
        g_s.requested = false;
        g_s.stripVoid = false;
        if (job.strip) {   // the view is frozen first; the pieces come off a moment later (Tick)
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_s.fid);
            if (!NsfwPictures() || !Adult(actor) || InSight(actor) || actor->IsInCombat()) {
                g_s.jobs[g_s.next].skip = true;
                g_s.due = Clock::now();
                return;
            }
            g_api->SetHint(g_s.view, "freeze", "on");
            g_s.stripPhase = 1;
            g_s.stripAt = Clock::now() + 600ms;
            g_s.due = Clock::now() + 4s;
            g_s.deadline = g_s.due + 20s;
        }
    }

    // g_mx held: the expression and the idle are kept per actor for the session, so they are taken back before the
    // view closes (another mod's view of the same NPC would show them otherwise).
    void Wind(const char* a_why)
    {
        PutBackNow(a_why);
        logger::info("Pictures: {} for {}: {} new picture(s)", a_why, g_s.name.empty() ? std::string("?") : g_s.name, g_s.saved);
        if (g_s.view) {
            ResetCamera();
            g_api->SetHint(g_s.view, "expression", "");
            g_api->SetHint(g_s.view, "face", "");
            g_api->SetHint(g_s.view, "idle", "");
            g_api->SetHint(g_s.view, "aim", "");
            g_s.step = Step::Closing;
            g_s.due = Clock::now() + 1500ms;
            g_s.deadline = g_s.due + 5s;
        } else {
            g_s = Session{};
        }
    }

    void Abort(const char* a_why)
    {
        if (!g_s.key.empty()) g_retryAt[g_s.key] = Clock::now() + 10min;
        Wind(a_why);
    }

    // Worker thread: one picture to a JPEG file, then into the index.
    void Save(std::vector<std::uint8_t> a_rgba, int a_w, int a_h, std::string a_key, std::string a_name, std::string a_id,
        std::string a_description)
    {
        ++g_writing;
        Util::Spawn("Pictures.cpp:557 worker", [rgba = std::move(a_rgba), a_w, a_h, key = std::move(a_key), name = std::move(a_name), id = std::move(a_id),
                        description = std::move(a_description)]() {
            std::vector<std::uint8_t> jpg;
            const auto put = [](void* ctx, void* data, int size) {
                auto* out = static_cast<std::vector<std::uint8_t>*>(ctx);
                out->insert(out->end(), static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + size);
            };
            const bool encoded = stbi_write_jpg_to_func(put, &jpg, a_w, a_h, 4, rgba.data(), 88) != 0;
            const auto file = Slug(name) + "_" + id + ".jpg";
            bool written = false;
            if (encoded) {
                try {
                    std::filesystem::create_directories(Folder());
                    std::ofstream out(Folder() / std::filesystem::path(file), std::ios::binary | std::ios::trunc);
                    out.write(reinterpret_cast<const char*>(jpg.data()), static_cast<std::streamsize>(jpg.size()));
                    written = static_cast<bool>(out);
                } catch (...) {}
            }
            if (written) {   // and its preview for the menu: about 320 px, each pixel the mean of a block (160 before 1.11.0)
                const int f = std::max(1, std::min(a_w, a_h) / 320), tw = a_w / f, th = a_h / f;
                std::vector<std::uint8_t> thumbPx(static_cast<std::size_t>(tw) * th * 4);
                for (int y = 0; y < th; ++y) {
                    for (int x = 0; x < tw; ++x) {
                        for (int c = 0; c < 4; ++c) {
                            unsigned sum = 0;
                            for (int dy = 0; dy < f; ++dy) {
                                for (int dx = 0; dx < f; ++dx) sum += rgba[(static_cast<std::size_t>(y * f + dy) * a_w + (x * f + dx)) * 4 + c];
                            }
                            thumbPx[(static_cast<std::size_t>(y) * tw + x) * 4 + c] = static_cast<std::uint8_t>(sum / (f * f));
                        }
                    }
                }
                std::vector<std::uint8_t> png;
                if (stbi_write_png_to_func(put, &png, tw, th, 4, thumbPx.data(), tw * 4)) {
                    try {
                        std::filesystem::create_directories(ThumbOf(file).parent_path());
                        std::ofstream out(ThumbOf(file), std::ios::binary | std::ios::trunc);
                        out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
                    } catch (...) {}
                }
            }
            if (written) {
                std::scoped_lock lock(g_mx);
                auto& p = g_index[key];
                p.name = name;
                std::erase_if(p.pictures, [&](const Entry& e) { return e.id == id; });
                p.pictures.push_back({ id, file, description });
                SaveIndex();
                logger::info("Pictures: {} '{}' saved ({} KB)", name, id, jpg.size() / 1024);
            } else {
                logger::warn("Pictures: {} '{}' could not be saved", name, id);
            }
            --g_writing;
        });
    }

    void OnStill(const PHANTASM_API::Still* a_still, void*)
    {
        if (!a_still) return;
        std::scoped_lock lock(g_mx);
        if (g_s.step != Step::Shooting || !g_s.requested || a_still->requestId != g_s.request) return;
        g_s.requested = false;
        const auto& job = g_s.jobs[g_s.next];
        const std::string reason = a_still->reason ? a_still->reason : "";
        const bool undressed = job.strip && g_s.stripPhase == 2;
        if (job.strip && g_s.stripPhase != 0) {   // the view frozen again; the pieces go back on a moment later (Tick)
            g_api->SetHint(g_s.view, "freeze", "on");
            g_s.stripPhase = 3;
            g_s.stripAt = Clock::now() + 600ms;
        }
        if (job.strip && (!undressed || g_s.stripVoid)) {
            logger::info("Pictures: {} '{}' undressed: not kept (they came into sight)", g_s.name, job.meme.id);
        } else if (a_still->ok && a_still->rgba && a_still->width && a_still->height) {
            const std::size_t bytes = static_cast<std::size_t>(a_still->width) * a_still->height * 4;
            std::vector<std::uint8_t> rgba(a_still->rgba, a_still->rgba + bytes);
            auto description = Describe(job.meme, g_s.name);
            if (undressed) description += "; " + g_s.name + " has " + g_s.missing + " off";
            Save(std::move(rgba), static_cast<int>(a_still->width), static_cast<int>(a_still->height), g_s.key, g_s.name,
                undressed ? job.meme.id + "_nsfw" : job.meme.id, description);
            ++g_s.saved;
            g_s.timeoutsInRow = 0;
        } else {
            logger::info("Pictures: no picture of {} '{}' ({})", g_s.name, job.meme.id, reason);
            if (reason == "not-drawing" || reason == "view-ended") {
                Abort("the view stopped");
                return;
            }
            // Drifa's twelve pictures each timed out in 1.12.0: two minutes of Phantasm work for one picture.
            if (reason == "timed-out" && ++g_s.timeoutsInRow >= 2) {
                Abort("two pictures in a row timed out");
                return;
            }
        }
        if (g_s.stripPhase == 3) {   // the next picture waits until the pieces are back on (Tick)
            ++g_s.next;
            return;
        }
        if (++g_s.next < g_s.jobs.size()) ApplyJob();
        else Wind("done");
    }

    // g_mx held: the NPC's idles are known; pick the pictures they can play.
    void Plan(const json& a_reply)
    {
        std::vector<std::pair<std::string, std::string>> idles;   // id, its id and label in lower case
        for (const auto& i : a_reply.value("idles", json::array())) {
            const auto id = i.value("id", std::string{});
            if (!id.empty()) idles.emplace_back(id, Util::Lower(id + " " + i.value("label", std::string{})));
        }
        std::set<std::string> have;
        if (const auto it = g_index.find(g_s.key); it != g_index.end()) {
            for (const auto& e : it->second.pictures) have.insert(e.id);
        }
        std::vector<Job> all;   // every picture they can take (its idle found)
        const bool faceHint = g_api->pluginVersion >= 10400;   // Phantasm 1.4.0: the face hint (morphs on top of the mood)
        for (const auto& meme : g_catalog) {
            if (meme.needsFace && !faceHint) continue;
            if (meme.idle.empty()) {
                all.push_back({ meme, "" });
                continue;
            }
            if (Util::Lower(meme.idle.front()).starts_with("file:")) {
                all.push_back({ meme, meme.idle.front() });
                continue;
            }
            std::string found;
            for (const auto& word : meme.idle) {
                const auto w = Util::Lower(word);
                for (const auto& [id, text] : idles) {
                    if (text.find(w) != std::string::npos) { found = id; break; }
                }
                if (!found.empty()) break;
            }
            if (!found.empty()) all.push_back({ meme, found });
        }
        std::vector<Job> can, canStrip;
        for (const auto& j : all) {
            if (!have.contains(j.meme.id)) can.push_back(j);
            // An undressed one shows the whole figure: no face close-ups, no zoom.
            if (!have.contains(j.meme.id + "_nsfw") && j.meme.framing != "face" && j.meme.zoom == 0) canStrip.push_back(j);
        }
        static std::mt19937 rng{ std::random_device{}() };
        std::shuffle(can.begin(), can.end(), rng);
        std::shuffle(canStrip.begin(), canStrip.end(), rng);
        const int haveNsfw = static_cast<int>(std::count_if(have.begin(), have.end(), [](const std::string& id) { return id.ends_with("_nsfw"); }));
        int room = Wanted() - (static_cast<int>(have.size()) - haveNsfw);   // the undressed ones have room of their own
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_s.fid);
        const int stripRoom = NsfwPictures() && Adult(actor) ? std::max(0, kNsfwPictures - haveNsfw) : 0;
        const bool strip = stripRoom > 0 && !canStrip.empty();
        if (room <= 0 || can.empty()) {   // only undressed ones are left to take
            if (strip) {
                room = 0;
                can.clear();
            }
        }
        if ((room <= 0 || can.empty()) && !strip) {
            g_retryAt[g_s.key] = Clock::now() + 30min;
            Wind(can.empty() ? "nothing left to take" : "full");
            return;
        }
        // Poses first where there are any: a mix of what they do and faces they pull.
        std::stable_partition(can.begin(), can.end(), [](const Job& j) { return !j.idle.empty(); });
        std::vector<Job> pick;
        const auto poses = static_cast<int>(std::count_if(can.begin(), can.end(), [](const Job& j) { return !j.idle.empty(); }));
        const int fromPoses = std::min(poses, (room + 1) / 2);
        for (int i = 0; i < fromPoses; ++i) pick.push_back(can[static_cast<std::size_t>(i)]);
        for (std::size_t i = static_cast<std::size_t>(poses); i < can.size() && static_cast<int>(pick.size()) < room; ++i) pick.push_back(can[i]);
        for (std::size_t i = static_cast<std::size_t>(fromPoses); i < static_cast<std::size_t>(poses) && static_cast<int>(pick.size()) < room; ++i) pick.push_back(can[i]);
        if (strip) {   // NSFW: up to kNsfwPictures undressed ones per NPC, in among the others
            for (int i = 0; i < stripRoom && i < static_cast<int>(canStrip.size()); ++i) {
                Job j = canStrip[static_cast<std::size_t>(i)];
                j.strip = true;
                const auto at = std::uniform_int_distribution<std::size_t>(0, pick.size())(rng);
                pick.insert(pick.begin() + static_cast<std::ptrdiff_t>(at), j);
            }
        }
        g_s.jobs = std::move(pick);
        g_s.next = 0;
        g_s.step = Step::Shooting;
        logger::info("Pictures: taking {} picture(s) of {} ({} idle(s) to pose with)", g_s.jobs.size(), g_s.name, idles.size());
        ApplyJob();
    }

    void OnEvent(const PHANTASM_API::Event* a_event, void*)
    {
        if (!a_event) return;
        std::scoped_lock lock(g_mx);
        if (!g_s.view || a_event->view != g_s.view) return;
        using K = PHANTASM_API::EventKind;
        switch (a_event->kind) {
        case K::Shown:
            if (a_event->lastSeen) {   // a kept look: no pose would play on it
                Abort("they went out of sight");
                return;
            }
            if (g_s.step == Step::Opening) {
                g_s.step = Step::Querying;
                g_s.deadline = Clock::now() + 14s;
                g_s.requery = Clock::now() + 1500ms;   // the view's first frames read the NPC's animations
            }
            break;
        case K::Reply:
            if (g_s.step == Step::Querying && a_event->key && std::string_view(a_event->key) == "idles") {
                json reply;
                try { reply = json::parse(a_event->json ? a_event->json : "{}"); } catch (...) {}
                if (!reply.value("available", true) && ++g_s.queries < 30) {   // asked a moment early: ask again
                    g_api->QueryHint(g_s.view, "idles");
                    return;
                }
                // The list fills in as Phantasm reads the NPC's animations: ask again a few times, a second apart,
                // while it is short, and plan with the longest one.
                const auto count = reply.value("idles", json::array()).size();
                if (!g_s.bestIdles.is_object() || count > g_s.bestIdles.value("idles", json::array()).size()) g_s.bestIdles = reply;
                if (count < 8 && ++g_s.queries < 6) {
                    g_s.requery = Clock::now() + 1s;
                    return;
                }
                Plan(g_s.bestIdles);
            }
            break;
        case K::Ended:
            g_s.view = 0;
            if (g_s.step == Step::Closing) g_s = Session{};
            else Abort(a_event->reason && *a_event->reason ? a_event->reason : "ended");
            break;
        default:
            break;
        }
    }

    // ---- Avatars ---------------------------------------------------------------------------------------------------
    // One portrait of each person, the player and the channel's people near them: Phantasm draws their head and
    // shoulders on their own on a transparent ground (Portrait); it is saved as avatars/<slug>.png beside the page,
    // for the box's avatars (the player's panel, the cards on names).
    std::filesystem::path AvatarFolder() { return GameFolder() / L"Data" / L"Magelight" / L"SNChatbox" / L"avatars"; }
    std::set<std::string> g_avatars;   // slugs with a file
    std::map<std::string, Clock::time_point> g_avatarRetry;
    std::uint32_t g_avatarRequest = 0;
    bool g_avatarPending = false;
    std::string g_avatarName;
    Clock::time_point g_avatarAsked{}, g_nextAvatar{};

    bool AvatarsOn()
    {
        const auto v = Config::Get("wcAvatars");
        return (!v.is_boolean() || v.get<bool>()) && Config::Get("worldChat") != json(false);
    }
    void LoadAvatars()
    {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(AvatarFolder(), ec)) {
            if (e.path().extension() == L".png") g_avatars.insert(e.path().stem().string());
        }
    }
    float ToLinear(std::uint8_t a_c)
    {
        const float c = a_c / 255.0f;
        return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }
    std::uint8_t ToSrgb(float a_lin)
    {
        a_lin = std::clamp(a_lin, 0.0f, 1.0f);
        const float c = a_lin <= 0.0031308f ? a_lin * 12.92f : 1.055f * std::pow(a_lin, 1.0f / 2.4f) - 0.055f;
        return static_cast<std::uint8_t>(std::lround(c * 255.0f));
    }
    void OnAvatarStill(const PHANTASM_API::Still* a_still, void*)
    {
        if (!a_still) return;
        std::string name;
        std::vector<std::uint8_t> rgba;
        int w = 0, h = 0;
        {
            std::scoped_lock lock(g_mx);
            if (!g_avatarPending || a_still->requestId != g_avatarRequest) return;
            g_avatarPending = false;
            name = g_avatarName;
            if (!a_still->ok || !a_still->rgba || !a_still->width || !a_still->height) {
                g_avatarRetry[Util::Lower(name)] = Clock::now() + 30min;
                logger::info("Pictures: no avatar of {} ({})", name, a_still->reason ? a_still->reason : "");
                return;
            }
            // Drawn in the classic pose (skins not yet bound to the skeleton): asked again in a while, as Phantasm advises.
            if (a_still->size >= offsetof(PHANTASM_API::Still, classicPose) + sizeof(bool) && a_still->classicPose) {
                g_avatarRetry[Util::Lower(name)] = Clock::now() + 2min;
                logger::info("Pictures: {}'s avatar came in the classic pose; taken again later", name);
                return;
            }
            w = static_cast<int>(a_still->width);
            h = static_cast<int>(a_still->height);
            rgba.assign(a_still->rgba, a_still->rgba + static_cast<std::size_t>(w) * h * 4);
        }
        Util::Spawn("Pictures.cpp:848 worker", [rgba = std::move(rgba), w, h, name]() {
            // Half the size, averaged in linear light (premultiplied, as it comes), then straight alpha in sRGB.
            const int ow = w / 2, oh = h / 2;
            std::vector<std::uint8_t> out(static_cast<std::size_t>(ow) * oh * 4);
            for (int y = 0; y < oh; ++y) {
                for (int x = 0; x < ow; ++x) {
                    float c[3] = { 0, 0, 0 }, a = 0;
                    for (int dy = 0; dy < 2; ++dy) {
                        for (int dx = 0; dx < 2; ++dx) {
                            const auto* p = &rgba[(static_cast<std::size_t>(y * 2 + dy) * w + (x * 2 + dx)) * 4];
                            for (int k = 0; k < 3; ++k) c[k] += ToLinear(p[k]);
                            a += p[3] / 255.0f;
                        }
                    }
                    auto* o = &out[(static_cast<std::size_t>(y) * ow + x) * 4];
                    a /= 4.0f;
                    for (int k = 0; k < 3; ++k) o[k] = a > 0.001f ? ToSrgb(c[k] / 4.0f / a) : 0;
                    o[3] = static_cast<std::uint8_t>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
                }
            }
            std::vector<std::uint8_t> png;
            const auto put = [](void* ctx, void* data, int size) {
                auto* v = static_cast<std::vector<std::uint8_t>*>(ctx);
                v->insert(v->end(), static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + size);
            };
            const auto slug = Slug(name);
            bool written = false;
            if (stbi_write_png_to_func(put, &png, ow, oh, 4, out.data(), ow * 4)) {
                try {
                    std::filesystem::create_directories(AvatarFolder());
                    std::ofstream file(AvatarFolder() / std::filesystem::path(slug + ".png"), std::ios::binary | std::ios::trunc);
                    file.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
                    written = file.good();
                } catch (...) {}
            }
            if (written) {
                {
                    std::scoped_lock lock(g_mx);
                    g_avatars.insert(slug);
                }
                logger::info("Pictures: avatar of {} saved ({} KB)", name, png.size() / 1024);
                WorldChat::PushPage();
            } else {
                logger::warn("Pictures: the avatar of {} could not be saved", name);
            }
        });
    }
    // g_mx held, game thread: one portrait at a time, the player's first, then the nearest of the channel's people.
    void AvatarTick(const std::unordered_set<std::string>& a_wanted)
    {
        const auto now = Clock::now();
        if (!AvatarsOn() || now < g_nextAvatar) return;
        if (g_avatarPending && now - g_avatarAsked < 30s) return;
        g_avatarPending = false;
        g_nextAvatar = now + 12s;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists || player->IsInCombat()) return;
        if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
        const auto ok = [&](const std::string& a_name) {
            const auto it = g_avatarRetry.find(Util::Lower(a_name));
            return !g_avatars.contains(Slug(a_name)) && (it == g_avatarRetry.end() || now >= it->second);
        };
        RE::Actor* pick = nullptr;
        std::string name = Util::PlayerName();
        if (player->Is3DLoaded() && ok(name)) pick = player;
        if (!pick) {
            const auto here = player->GetPosition();
            float best = 4000.0f;
            for (auto& handle : lists->highActorHandles) {
                auto actor = handle.get();
                if (!actor || actor->IsDead() || actor->IsInCombat() || !actor->Is3DLoaded()) continue;
                const char* raw = actor->GetName();
                if (!raw || !*raw) continue;
                const auto n = Util::GameText(raw);
                if (!a_wanted.contains(Util::Lower(n)) || !ok(n)) continue;
                const float d = here.GetDistance(actor->GetPosition());
                if (d < best) {
                    best = d;
                    pick = actor.get();
                    name = n;
                }
            }
        }
        if (!pick) return;
        const auto r = g_api->RequestStillHinted(g_client, pick->GetFormID(), 384, 384, PHANTASM_API::Framing::Portrait,
            "aim=face;zoom=1.25;lighting=studio", &OnAvatarStill, nullptr, &g_avatarRequest);
        if (r == PHANTASM_API::Result::Ok) {
            g_avatarPending = true;
            g_avatarName = name;
            g_avatarAsked = now;
            logger::info("Pictures: taking {}'s avatar", name);
        } else {
            g_avatarRetry[Util::Lower(name)] = now + 10min;
        }
    }

    // Game thread: the nearest NPC of the channel, in sight, with room for pictures (your followers first).
    std::optional<std::pair<RE::Actor*, std::string>> Candidate(const std::unordered_set<std::string>& a_wanted)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists || player->IsInCombat()) return std::nullopt;
        const auto here = player->GetPosition();
        const auto now = Clock::now();
        RE::Actor* best = nullptr;
        std::string bestName;
        float bestScore = 1e30f;
        for (auto& handle : lists->highActorHandles) {
            auto actor = handle.get();
            if (!actor || actor->IsDead() || actor->IsInCombat() || !actor->Is3DLoaded()) continue;
            const char* raw = actor->GetName();
            if (!raw || !*raw) continue;
            const auto name = Util::GameText(raw);
            const auto key = Util::Lower(name);
            if (!a_wanted.contains(key)) continue;
            if (const auto it = g_retryAt.find(key); it != g_retryAt.end() && now < it->second) continue;
            if (const auto it = g_index.find(key); it != g_index.end()) {
                const int nsfw = static_cast<int>(std::count_if(it->second.pictures.begin(), it->second.pictures.end(),
                    [](const Entry& e) { return e.id.ends_with("_nsfw"); }));
                const bool full = static_cast<int>(it->second.pictures.size()) - nsfw >= Wanted();
                if (full && (nsfw >= kNsfwPictures || !NsfwPictures() || !Adult(actor.get()))) continue;
            }
            const float d = here.GetDistance(actor->GetPosition());
            if (d > 3500.0f) continue;
            const float score = d - (actor->IsPlayerTeammate() ? 100000.0f : 0.0f);
            if (score < bestScore) {
                bestScore = score;
                best = actor.get();
                bestName = name;
            }
        }
        if (!best) return std::nullopt;
        return std::make_pair(best, bestName);
    }
}

namespace Pictures
{
    void Init()
    {
        LoadCatalog();
        MoveOldPictures();
        LoadIndex();
        LoadAvatars();
        auto* module = ::GetModuleHandleW(L"Phantasm.dll");
        auto* get = module ? reinterpret_cast<PHANTASM_API::RequestPluginAPIFn>(::GetProcAddress(module, "RequestPluginAPI")) : nullptr;
        const auto* api = get ? static_cast<const PHANTASM_API::Interface1*>(get(PHANTASM_API::kInterface1)) : nullptr;
        if (!api) {
            logger::info("Pictures: Phantasm not found; NPCs keep the pictures they have (none are taken)");
            return;
        }
        if (api->size < offsetof(PHANTASM_API::Interface1, RequestStillHinted) + sizeof(void*) || api->pluginVersion < 10000) {
            logger::info("Pictures: Phantasm {} is too old (1.0.0 or later is needed)", api->pluginVersion);
            return;
        }
        if (api->RegisterClient("snchatbox", &OnEvent, nullptr, &g_client) != PHANTASM_API::Result::Ok) {
            logger::warn("Pictures: Phantasm refused SNChatbox as a client");
            return;
        }
        g_api = api;
        logger::info("Pictures: Phantasm {}.{}.{} found", api->pluginVersion / 10000, api->pluginVersion / 100 % 100, api->pluginVersion % 100);
    }

    void SetWorldReady(bool a_ready)
    {
        g_worldReady = a_ready;
        std::scoped_lock lock(g_mx);
        if (!a_ready) PutBack(true);   // a load coming: whatever is off goes back on first (the journal stays for the save being loaded)
        else PutBackFromJournal();
        g_s = Session{};   // a load ends every view ("game-load")
        g_nextLook = Clock::now() + 60s;
    }

    void Tick(const std::unordered_set<std::string>& a_wanted)
    {
        if (!g_api || !g_worldReady.load()) return;
        std::scoped_lock lock(g_mx);
        const auto now = Clock::now();
        if (g_s.step != Step::Idle && !On()) {
            Abort("switched off");
            return;
        }
        if (g_s.step == Step::Shooting && (g_s.stripPhase == 1 || g_s.stripPhase == 2)) {   // in sight again, a fight, NSFW off: back on at once
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_s.fid);
            if (!actor || !NsfwPictures() || actor->IsInCombat() || InSight(actor)) {
                PutBackNow("they came into sight");
                g_s.due = std::max(g_s.due, now + 2s);
            }
        }
        if (g_held.load() != 0) {   // the player's picture or an eye picture: nothing new starts, the next still waits
            if (g_s.step == Step::Shooting && !g_s.requested) g_s.due = std::max(g_s.due, now + 1s);
            if (g_s.step != Step::Idle) g_s.deadline = std::max(g_s.deadline, now + 20s);
            if (g_s.step == Step::Idle || g_s.step == Step::Shooting) return;
        }
        if (g_s.step == Step::Querying && g_s.requery != Clock::time_point{} && now >= g_s.requery) {
            g_s.requery = {};
            g_api->QueryHint(g_s.view, "idles");
        }
        switch (g_s.step) {
        case Step::Idle:
            AvatarTick(a_wanted);
            if (!On() || g_catalog.empty() || now < g_nextLook || g_writing.load() > 2) return;
            g_nextLook = now + 20s;
            if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
            if (const auto pick = Candidate(a_wanted)) {
                g_s = Session{};
                g_s.fid = pick->first->GetFormID();
                g_s.name = pick->second;
                g_s.key = Util::Lower(pick->second);
                if (g_api->OpenView(g_client, "meme", g_s.fid, 640, 640, PHANTASM_API::Framing::Figure, &g_s.view) != PHANTASM_API::Result::Ok) {
                    g_retryAt[g_s.key] = now + 10min;
                    g_s = Session{};
                    return;
                }
                g_api->SetHint(g_s.view, "hostless", "on");   // drawn whether or not a page shows it
                g_api->SetHint(g_s.view, "pose", "captured");
                g_api->SetHint(g_s.view, "motion", "on");
                g_api->SetHint(g_s.view, "weapons", "off");
                g_api->SetHint(g_s.view, "floor", "on");
                g_s.step = Step::Opening;
                g_s.deadline = now + 20s;
                logger::info("Pictures: looking at {} for pictures", g_s.name);
            }
            return;
        case Step::Shooting:
            if (g_s.stripPhase == 1 && now >= g_s.stripAt) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_s.fid);
                if (actor && TakeOff(actor)) {
                    g_s.missing.clear();
                    for (std::size_t i = 0; i < g_off.size(); ++i) g_s.missing += (i == 0 ? "" : i + 1 == g_off.size() ? " and " : ", ") + g_off[i].name;
                    g_s.stripPhase = 2;
                    g_s.due = std::max(g_s.due, now + 3s);   // the new look is collected, the pose settles
                    logger::info("Pictures: {} undressed for a picture ({} off)", g_s.name, g_s.missing);
                } else {
                    g_s.stripPhase = 0;
                    g_s.jobs[g_s.next].skip = true;
                }
                g_api->SetHint(g_s.view, "freeze", "off");
                g_api->Refresh(g_s.view);
            }
            if (g_s.stripPhase == 3) {
                if (now >= g_s.stripAt) {
                    PutBack();
                    g_api->SetHint(g_s.view, "freeze", "off");
                    g_api->Refresh(g_s.view);
                    g_s.stripPhase = 0;
                    if (g_s.next < g_s.jobs.size()) {
                        ApplyJob();
                        g_s.due = std::max(g_s.due, now + 3s);   // dressed again before the next picture
                    } else {
                        Wind("done");
                        return;
                    }
                }
                break;
            }
            if (!g_s.requested && now >= g_s.due && g_s.next < g_s.jobs.size() && g_s.jobs[g_s.next].skip) {
                if (++g_s.next < g_s.jobs.size()) ApplyJob();
                else Wind("done");
                return;
            }
            if (!g_s.requested && now >= g_s.due && g_s.stripPhase != 1) {
                if (g_api->RequestStill(g_client, g_s.fid, 640, 640, PHANTASM_API::Framing::Figure, &OnStill, nullptr, &g_s.request) ==
                    PHANTASM_API::Result::Ok) {
                    g_s.requested = true;
                    g_s.deadline = now + 20s;
                } else {
                    Abort("Phantasm took no picture");
                    return;
                }
            }
            break;
        case Step::Closing:
            if (now >= g_s.due) {
                if (g_s.view) g_api->CloseView(g_s.view);
                const auto saved = g_s.saved;
                g_s = Session{};
                g_nextLook = now + (saved ? 15s : 30s);
            }
            return;
        default:
            break;
        }
        if (g_s.step == Step::Querying && now > g_s.deadline && g_s.bestIdles.is_object()) {
            Plan(g_s.bestIdles);   // as many idles as were found
            return;
        }
        if (g_s.step != Step::Idle && g_s.step != Step::Closing && now > g_s.deadline) Abort("timed out");
    }

    bool Available() { return g_api != nullptr; }
    void Hold(unsigned a_who, bool a_held)
    {
        if (a_held) g_held.fetch_or(a_who);
        else g_held.fetch_and(~a_who);
    }

    bool AdultNpc(RE::Actor* a_actor) { return Adult(a_actor); }
    bool InSightOfPlayer(RE::Actor* a_actor) { return InSight(a_actor); }

    // A selfie's undressing (Eyes.cpp, 1.14.0): the same pieces, equip-event stop and journal as an undressed picture.
    // Game thread. What came off ("cuirass and boots"), or "" when nothing suits or a picture's pieces are off already.
    std::string UndressNpc(RE::Actor* a_actor)
    {
        std::scoped_lock lock(g_mx);
        if (!a_actor || !g_off.empty() || g_s.stripPhase != 0 || !TakeOff(a_actor)) return {};
        std::string what;
        for (std::size_t i = 0; i < g_off.size(); ++i) {
            what += (i == 0 ? "" : i + 1 == g_off.size() ? " and " : ", ") + g_off[i].name;
        }
        logger::info("Selfies: {} has {} off for a selfie (out of sight)", a_actor->GetName(), what);
        return what;
    }

    void RedressNpc()
    {
        std::scoped_lock lock(g_mx);
        if (g_s.stripPhase == 0) PutBack();   // a picture's own pieces are its session's to put back
    }

    std::vector<Pic> Of(const std::string& a_name)
    {
        std::vector<Pic> out;
        {
            std::scoped_lock lock(g_mx);
            const auto nsfw = Config::Get("wcNsfw");
            const bool adult = nsfw.is_boolean() && nsfw.get<bool>();   // the undressed ones only while NSFW is on
            if (const auto it = g_index.find(Util::Lower(a_name)); it != g_index.end()) {
                for (const auto& e : it->second.pictures) {
                    if (adult || !e.id.ends_with("_nsfw")) out.push_back({ e.id, e.file, e.description });
                }
            }
        }
        for (auto& p : Eyes::Of(a_name)) out.push_back(std::move(p));   // and what they saw (1.13.0)
        return out;
    }

    std::string Describe(const std::string& a_file)
    {
        {
            std::scoped_lock lock(g_mx);
            for (const auto& [key, p] : g_index) {
                for (const auto& e : p.pictures) {
                    if (e.file == a_file) return e.description;
                }
            }
        }
        return Eyes::Describe(a_file);   // what an NPC saw (1.13.0)
    }

    std::vector<std::pair<std::string, std::vector<Pic>>> All()
    {
        std::vector<std::pair<std::string, std::vector<Pic>>> out;
        {
            std::scoped_lock lock(g_mx);
            for (const auto& [key, p] : g_index) {
                if (p.pictures.empty()) continue;
                std::vector<Pic> pics;
                for (const auto& e : p.pictures) pics.push_back({ e.id, e.file, e.description });
                out.emplace_back(p.name, std::move(pics));
            }
        }
        for (auto& [name, pics] : out) {   // and what they saw (1.13.0)
            for (auto& e : Eyes::Of(name)) pics.push_back(std::move(e));
        }
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        return out;
    }

    // A picture's preview for the menu, as the game folder sees it ("Data\\Magelight\\...\\thumbs\\x.png"), or the
    // picture itself for those taken before previews were made; "" when neither is on disk.
    std::string PathOf(const std::string& a_file)
    {
        std::error_code ec;
        const auto thumb = ThumbOf(a_file), full = Folder() / std::filesystem::path(a_file);
        auto use = std::filesystem::exists(thumb, ec) ? thumb : full;
        if (!std::filesystem::exists(use, ec)) return {};
        auto rel = std::filesystem::relative(use, GameFolder(), ec);
        return (ec ? use : rel).make_preferred().string();
    }
    std::string FullOf(const std::string& a_file)
    {
        std::error_code ec;
        auto full = Folder() / std::filesystem::path(a_file);
        if (!std::filesystem::exists(full, ec)) return {};
        auto rel = std::filesystem::relative(full, GameFolder(), ec);
        return (ec ? full : rel).make_preferred().string();
    }
    std::string FolderPath() { return Folder().string(); }
    std::filesystem::path FolderFs() { return Folder(); }

    std::vector<std::uint8_t> Jpeg(const std::uint8_t* a_rgba, int a_w, int a_h, int a_quality)
    {
        std::vector<std::uint8_t> jpg;
        const auto put = [](void* ctx, void* data, int size) {
            auto* out = static_cast<std::vector<std::uint8_t>*>(ctx);
            out->insert(out->end(), static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + size);
        };
        if (!a_rgba || a_w <= 0 || a_h <= 0 || !stbi_write_jpg_to_func(put, &jpg, a_w, a_h, 4, a_rgba, a_quality)) jpg.clear();
        return jpg;
    }

    void ForgetPerson(const std::string& a_name)
    {
        std::scoped_lock lock(g_mx);
        const auto key = Util::Lower(a_name);
        g_index.erase(key);
        g_retryAt.erase(key);
        SaveIndex();
        logger::info("Pictures: {}'s pictures are forgotten; they are taken again", a_name);
    }

    void Remove(const std::string& a_name, const std::string& a_id)
    {
        std::scoped_lock lock(g_mx);
        const auto key = Util::Lower(a_name);
        if (auto it = g_index.find(key); it != g_index.end()) {
            for (const auto& e : it->second.pictures) {
                if (e.id != a_id) continue;
                std::error_code ec;
                std::filesystem::remove(Folder() / std::filesystem::path(e.file), ec);
                std::filesystem::remove(ThumbOf(e.file), ec);
                logger::info("Pictures: {}'s '{}' deleted", a_name, a_id);
            }
            std::erase_if(it->second.pictures, [&](const Entry& e) { return e.id == a_id; });
            g_retryAt[key] = Clock::now() + std::chrono::hours(1);   // not straight back
            SaveIndex();
        }
    }

    std::string AvatarOf(const std::string& a_name)
    {
        std::scoped_lock lock(g_mx);
        const auto slug = Slug(a_name);
        return g_avatars.contains(slug) ? "avatars/" + slug + ".png" : std::string{};
    }

    void ForgetAvatars()
    {
        std::scoped_lock lock(g_mx);
        std::error_code ec;
        for (const auto& slug : g_avatars) std::filesystem::remove(AvatarFolder() / std::filesystem::path(slug + ".png"), ec);
        g_avatars.clear();
        g_avatarRetry.clear();
        logger::info("Pictures: every avatar is forgotten; they are taken again");
    }

    std::size_t AvatarCount()
    {
        std::scoped_lock lock(g_mx);
        return g_avatars.size();
    }

    void Forget()
    {
        std::scoped_lock lock(g_mx);
        g_index.clear();
        g_retryAt.clear();
        SaveIndex();
        logger::info("Pictures: every NPC's pictures are forgotten; they are taken again");
    }

    std::string Status()
    {
        std::scoped_lock lock(g_mx);
        std::size_t people = 0, pictures = 0;
        for (const auto& [key, p] : g_index) {
            if (!p.pictures.empty()) ++people;
            pictures += p.pictures.size();
        }
        std::string out = g_api ? std::format("Phantasm {}.{}.{} found.", g_api->pluginVersion / 10000, g_api->pluginVersion / 100 % 100,
                                               g_api->pluginVersion % 100)
                                : std::string("Phantasm not found: no new pictures are taken.");
        out += std::format(" {} people have {} pictures ({} memes in the catalog).", people, pictures, g_catalog.size());
        if (g_s.step != Step::Idle && !g_s.name.empty()) {
            out += g_s.jobs.empty() ? std::format(" Now: {}.", g_s.name)
                                    : std::format(" Now: {} ({} of {}).", g_s.name, std::min(g_s.next + 1, g_s.jobs.size()), g_s.jobs.size());
        }
        return out;
    }
}
