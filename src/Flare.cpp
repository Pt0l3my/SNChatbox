// SNChatbox - standing in the world chat: name colours kept for good, faction badges, and Flare (renown tiers).
//
// Lore (also in the World chat lore entry): guilds, orders, great houses and courts tune their members' resonators
// to carry their sigil, a badge beside the name that everyone in the hum sees. And a resonator can be kindled: the
// more renown a voice gathers (standing, deeds, how widely its words carry), the more it flares in the hum: Kindled,
// then Resonant, and for the few an Aetherium flare. Flared voices also send the old Dwemer glyphs others cannot.
//
// Colours: each name's colour is chosen once (the same pick the page made before) and kept in
// SKSE/Plugins/SNChatbox/people.json, so a name keeps its colour across sessions. Badges: a curated list for the
// notable people, the factions of an NPC's base record (by name or editor ID) for the rest, the player's own
// factions for the player. Renown: kept with the save; a tier rises with standing + renown.

#include "SNChatbox.h"

#include <random>

#include <fstream>
#include <map>
#include <unordered_set>

namespace
{
    using Clock = std::chrono::steady_clock;
    std::recursive_mutex g_mx;

    // ---- colours -------------------------------------------------------------------------------------------------
    // WoW's class colours, as the page has them.
    constexpr const char* kColors[] = { "#c69b6d", "#f48cba", "#aad372", "#fff468", "#f0f0f0", "#e0505f", "#4a9ae8",
        "#3fc7eb", "#8788ee", "#00ff98", "#ff7c0a", "#b657e0", "#33b39a" };
    std::map<std::string, std::string> g_colors;   // lower-case name -> colour
    std::map<std::string, int> g_fx;               // lower-case name -> flare effect choice (0 to 2), picked once
    bool g_colorsDirty = false;
    Clock::time_point g_colorsSaveAt{};

    std::filesystem::path PeoplePath()
    {
        wchar_t buf[MAX_PATH]{};
        ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path() / L"Data" / L"SKSE" / L"Plugins" / L"SNChatbox" / L"people.json";
    }

    // The page's old pick (a hash of the name as UTF-16 code units), so nobody's colour changes now.
    std::string HashColor(const std::string& a_name)
    {
        std::uint32_t h = 0;
        const auto wide = std::filesystem::path(std::u8string(a_name.begin(), a_name.end())).wstring();
        for (const wchar_t c : wide) h = h * 31u + static_cast<std::uint32_t>(c);
        return kColors[h % std::size(kColors)];
    }

    // ---- badges --------------------------------------------------------------------------------------------------
    struct Badge
    {
        const char* id;
        const char* label;
        const char* tag;      // the short tag beside a name, as a Discord server tag
        bool secret;          // shown only to fellow members (the page hides it unless the player carries it too)
        const char* color;
        std::vector<const char*> words;   // in a faction's name or editor ID (lower case); a vector, not an initializer_list, whose array would not outlive the table's construction
    };
    const std::vector<Badge>& Badges()
    {
        static const std::vector<Badge> kBadges = {
            { "companions", "Companions", "COMP", false, "#d9b26a", { "companions" } },
            { "college", "College of Winterhold", "CoW", false, "#6aa6ff", { "college of winterhold", "collegeofwinterhold", "mgfaction", "collegewinterhold" } },
            { "thieves", "Thieves Guild", "TG", true, "#9aa3ad", { "thieves guild", "thievesguild", "tgfaction" } },
            { "brotherhood", "Dark Brotherhood", "DB", true, "#d0485a", { "dark brotherhood", "darkbrotherhood" } },
            { "bards", "Bards College", "BARD", false, "#e09ae0", { "bards college", "bardscollege", "bardcollege" } },
            { "legion", "Imperial Legion", "LGN", false, "#e05a4a", { "imperial legion", "cwimperial", "civilwarimperial", "imperialarmy", "legionfaction" } },
            { "stormcloaks", "Stormcloaks", "SONS", false, "#5a8fe0", { "stormcloak", "cwsons", "sonsofskyrim" } },
            { "thalmor", "Thalmor", "THLM", false, "#e8c84a", { "thalmor" } },
            { "dawnguard", "Dawnguard", "DAWN", false, "#8fb3c4", { "dawnguard" } },
            { "volkihar", "Volkihar Court", "VOLK", false, "#c2405a", { "volkihar", "dlc1vampirefaction" } },
            { "greybeards", "Greybeards", "GREY", false, "#c2ccd6", { "greybeard" } },
            { "blades", "Blades", "BLDS", false, "#c49a52", { "blades" } },
            { "forsworn", "Forsworn", "FRSW", false, "#8fb050", { "forsworn" } },
            { "vigilants", "Vigilants of Stendarr", "VIGL", false, "#efe6c0", { "vigilant" } },
            { "silverhand", "Silver Hand", "SLVH", false, "#c8d0d8", { "silver hand", "silverhand" } },
            { "eec", "East Empire Company", "EEC", false, "#d8b45a", { "east empire", "eastempire" } },
            { "silverblood", "Silver-Blood", "SLVB", false, "#b8c4cc", { "silver-blood", "silverblood" } },
            { "blackbriar", "Black-Briar", "BLKB", false, "#a070a0", { "black-briar", "blackbriar" } },
            { "battleborn", "Battle-Born", "BTLB", false, "#d08050", { "battle-born", "battleborn" } },
            { "graymane", "Gray-Mane", "GRYM", false, "#a0b0c0", { "gray-mane", "graymane" } },
            { "skaal", "Skaal", "SKAL", false, "#8ac0b8", { "skaal" } },
            { "telvanni", "House Telvanni", "TELV", false, "#b48ae0", { "telvanni" } },
            { "redoran", "House Redoran", "RDRN", false, "#d07050", { "redoran" } },
            { "psijic", "Psijic Order", "PSJC", false, "#60d8c8", { "psijic" } },
            { "strongholds", "Orc Strongholds", "ORC", false, "#8fb050", { "stronghold" } },
            { "whiterun", "Court of Whiterun", "WHRN", false, "#e6c35c", {} },
            { "windhelm", "Court of Windhelm", "WNDH", false, "#6f9fe0", {} },
            { "solitude", "Court of Solitude", "SOLI", false, "#e07070", {} },
            { "markarth", "Court of Markarth", "MRKT", false, "#d0a070", {} },
            { "riften", "Court of Riften", "RIFT", false, "#c090d0", {} },
            { "falkreath", "Court of Falkreath", "FALK", false, "#80c080", {} },
            { "morthal", "Court of Morthal", "MRTH", false, "#70b8b0", {} },
            { "dawnstar", "Court of Dawnstar", "DWNS", false, "#a8b4c8", {} },
            { "winterhold", "Court of Winterhold", "WNTR", false, "#a8e0f0", {} },
            { "daedra", "Daedric Prince", "DAED", false, "#c070ff", {} },
            { "aedra", "The Nine", "NINE", false, "#ffe08a", {} },
        };
        return kBadges;
    }

    // The notable people's badges, by name (lower case).
    const std::unordered_map<std::string, std::string>& Curated()
    {
        static const std::unordered_map<std::string, std::string> kCurated = [] {
            std::unordered_map<std::string, std::string> m;
            const auto set = [&](const char* badge, std::initializer_list<const char*> names) {
                for (const char* n : names) m[Util::Lower(n)] = badge;
            };
            set("companions", { "Kodlak Whitemane", "Aela the Huntress", "Vilkas", "Farkas", "Skjor", "Athis", "Njada Stonearm", "Ria", "Torvar" });
            set("college", { "Savos Aren", "Mirabelle Ervine", "Tolfdir", "Faralda", "Phinis Gestor", "Drevis Neloren", "Colette Marence",
                               "Sergius Turrianus", "Urag gro-Shub", "Enthir", "Arniel Gane", "Brelyna Maryon", "J'zargo", "Onmund" });
            set("thieves", { "Mercer Frey", "Brynjolf", "Delvin Mallory", "Vex", "Karliah", "Tonilia", "Vekel the Man", "Dirge", "Sapphire",
                               "Niruin", "Rune", "Cynric Endell", "Vipir the Fleet", "Thrynn", "Glover Mallory" });
            set("brotherhood", { "Astrid", "Nazir", "Babette", "Cicero", "Festus Krex", "Arnbjorn", "Gabriella", "Veezara", "Lucien Lachance", "Night Mother" });
            set("bards", { "Viarmo", "Inge Six Fingers", "Aia Arria", "Jorn", "Pantea Ateia", "Giraud Gemane" });
            set("legion", { "General Tullius", "Legate Rikke", "Hadvar" });
            set("stormcloaks", { "Ulfric Stormcloak", "Ralof", "Galmar Stone-Fist", "Yrsarald Thrice-Pierced" });
            set("thalmor", { "Elenwen", "Ondolemar", "Ancano", "Rulindil" });
            set("dawnguard", { "Isran", "Agmaer", "Celann", "Beleval", "Durak", "Florentius Baenius", "Gunmar", "Sorine Jurard", "Ingjard" });
            set("volkihar", { "Harkon", "Valerica", "Serana", "Vingalmo", "Orthjolf", "Fura Bloodmouth", "Garan Marethi", "Rargal Thrall-Master", "Feran Sadri" });
            set("greybeards", { "Arngeir", "Borri", "Einarth", "Wulfgar", "Paarthurnax" });
            set("blades", { "Delphine", "Esbern" });
            set("forsworn", { "Madanach" });
            set("silverhand", { "Krev the Skinner" });
            set("eec", { "Vittoria Vici", "Gulum-Ei" });
            set("silverblood", { "Thongvor Silver-Blood", "Thonar Silver-Blood", "Betrid Silver-Blood" });
            set("blackbriar", { "Maven Black-Briar", "Hemming Black-Briar", "Ingun Black-Briar", "Sibbi Black-Briar" });
            set("battleborn", { "Olfrid Battle-Born", "Idolaf Battle-Born", "Jon Battle-Born" });
            set("graymane", { "Vignar Gray-Mane", "Avulstein Gray-Mane", "Fralia Gray-Mane", "Eorlund Gray-Mane" });
            set("skaal", { "Storn Crag-Strider", "Frea" });
            set("telvanni", { "Neloth", "Talvas Fathryon" });
            set("redoran", { "Lleril Morvayn", "Adril Arano" });
            set("psijic", { "Quaranir" });
            set("windhelm", { "Jorleif", "Wuunferth the Unliving", "Brunwulf Free-Winter" });
            return m;
        }();
        return kCurated;
    }

    // A court badge from a role such as "Jarl of Whiterun" or "steward to the Jarl of Eastmarch".
    std::string CourtFromRole(const std::string& a_role)
    {
        static const std::pair<const char*, const char*> kHolds[] = { { "whiterun", "whiterun" }, { "windhelm", "windhelm" }, { "eastmarch", "windhelm" },
            { "solitude", "solitude" }, { "haafingar", "solitude" }, { "markarth", "markarth" }, { "the reach", "markarth" }, { "riften", "riften" },
            { "the rift", "riften" }, { "falkreath", "falkreath" }, { "morthal", "morthal" }, { "hjaalmarch", "morthal" }, { "dawnstar", "dawnstar" },
            { "the pale", "dawnstar" }, { "winterhold", "winterhold" } };
        const auto role = Util::Lower(a_role);
        for (const auto& [word, badge] : kHolds) {
            if (role.find(word) != std::string::npos) return badge;
        }
        return {};
    }

    // Faction forms that carry a badge (by name or editor ID), found once.
    std::vector<std::pair<RE::TESFaction*, std::string>> g_badgeFactions;
    bool g_factionsScanned = false;
    std::string BadgeOfFaction(RE::TESFaction* a_faction)
    {
        if (!a_faction) return {};
        std::string text = Util::Lower(a_faction->GetName() ? a_faction->GetName() : "");
        if (const char* ed = a_faction->GetFormEditorID(); ed && *ed) text += " " + Util::Lower(ed);
        if (text.find_first_not_of(' ') == std::string::npos) return {};
        for (const auto& b : Badges()) {
            for (const char* w : b.words) {
                if (text.find(w) != std::string::npos) return b.id;
            }
        }
        return {};
    }
    void ScanFactions()
    {
        if (g_factionsScanned) return;
        g_factionsScanned = true;
        if (auto* dh = RE::TESDataHandler::GetSingleton()) {
            for (auto* f : dh->GetFormArray<RE::TESFaction>()) {
                if (auto b = BadgeOfFaction(f); !b.empty()) g_badgeFactions.emplace_back(f, std::move(b));
            }
        }
        logger::info("Flare: {} faction(s) carry a badge", g_badgeFactions.size());
    }

    // ---- renown --------------------------------------------------------------------------------------------------
    std::map<std::string, int> g_renown;   // lower-case name -> renown (this save); the player under ""
    std::map<std::string, int> g_hypeSpent;   // lower-case name ("" the player) -> hype spent today
    int g_hypeDay = -1;
    // What each person's posts have received: likes, dislikes and hype, today (in game) and in all.
    struct Received
    {
        int likes = 0, dislikes = 0, hype = 0;
        int dayLikes = 0, dayDislikes = 0, dayHype = 0, day = -1;
    };
    std::map<std::string, Received> g_received;   // lower-case name ("" the player)
    std::map<std::string, int> g_tierSeen; // the tier last announced or known
    std::deque<std::pair<std::string, int>> g_tierUps;

    // The ten degrees of resonance, by score (renown + standing). Mortals stop at 8 (Mythic); 9 and 10 are the gods'.
    constexpr int kTiers[] = { 20, 50, 100, 180, 300, 480, 750, 1100, 1600, 2200 };
    constexpr const char* kTierNames[] = { "", "Kindled", "Burnished", "Resonant", "Harmonic", "Crowned", "Aetherium", "Heartsung", "Mythic",
        "Ascendant", "Et'Ada" };
    constexpr int kMaxTier = static_cast<int>(std::size(kTiers));
    int TierFor(int a_points)
    {
        int t = 0;
        for (const int need : kTiers) {
            if (a_points >= need) ++t;
        }
        return t;
    }
}

namespace Flare
{
    void Init()
    {
        std::scoped_lock lock(g_mx);
        try {
            std::ifstream in(PeoplePath());
            if (!in) return;
            const auto j = json::parse(in);
            for (const auto& [key, p] : j.value("people", json::object()).items()) {
                if (p.is_object() && p.contains("color")) g_colors[key] = p.value("color", std::string{});
                if (p.is_object() && p.contains("fx") && p["fx"].is_number_integer()) g_fx[key] = std::clamp(p["fx"].get<int>(), 0, 2);
            }
            logger::info("Flare: {} name colour(s) kept", g_colors.size());
        } catch (const std::exception& e) {
            logger::warn("Flare: people.json could not be read: {}", e.what());
        }
    }

    std::string ColorOf(const std::string& a_name)
    {
        if (a_name.empty()) return kColors[0];
        std::scoped_lock lock(g_mx);
        const auto key = Util::Lower(a_name);
        if (const auto it = g_colors.find(key); it != g_colors.end() && !it->second.empty()) return it->second;
        auto c = HashColor(a_name);
        g_colors[key] = c;
        if (!g_colorsDirty) g_colorsSaveAt = Clock::now() + std::chrono::seconds(20);
        g_colorsDirty = true;
        return c;
    }

    int FxOf(const std::string& a_name)
    {
        if (a_name.empty()) return 0;
        std::scoped_lock lock(g_mx);
        const auto key = Util::Lower(a_name);
        if (const auto it = g_fx.find(key); it != g_fx.end()) return it->second;
        static std::mt19937 rng{ std::random_device{}() };
        const int fx = static_cast<int>(rng() % 3);
        g_fx[key] = fx;
        if (!g_colorsDirty) g_colorsSaveAt = Clock::now() + std::chrono::seconds(20);
        g_colorsDirty = true;
        return fx;
    }

    // The effects each tier offers (the box draws them by tier and number): two plain styles up to Harmonic, three
    // effects from Crowned on, fancier with each tier.
    std::vector<std::string> FxNames(int a_tier)
    {
        static const std::vector<std::vector<std::string>> kNames = {
            {},
            { "Ember glow", "Candle glow" },
            { "Bronze edge", "Copper glow" },
            { "Silver neon", "Frost neon" },
            { "Gilded", "Twin tone" },
            { "Gleam", "Glint", "Sparks" },
            { "Aether shine", "Static", "Crystal motes" },
            { "Heartbeat", "Embers", "Wildfire" },
            { "Starfall", "Violet storm", "Comet" },
            { "Radiance", "Golden storm", "Halo" },
            { "Prism", "Tempest", "Cosmos" },
        };
        return kNames[std::clamp(a_tier, 0, 10)];
    }

    void SaveColorsIfDue(bool a_now)
    {
        std::scoped_lock lock(g_mx);
        if (!g_colorsDirty || (!a_now && Clock::now() < g_colorsSaveAt)) return;
        g_colorsDirty = false;
        json people = json::object();
        for (const auto& [key, c] : g_colors) people[key] = { { "color", c } };
        for (const auto& [key, fx] : g_fx) people[key]["fx"] = fx;
        try {
            std::filesystem::create_directories(PeoplePath().parent_path());
            const auto tmp = std::filesystem::path(PeoplePath().wstring() + L".tmp");
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out << json{ { "version", 1 }, { "people", people } }.dump(1);
            }
            std::filesystem::rename(tmp, PeoplePath());
        } catch (const std::exception& e) {
            logger::warn("Flare: people.json could not be written: {}", e.what());
        }
    }

    std::string BadgeOf(const std::string& a_name, const std::string& a_role, const std::string& a_group, RE::FormID a_base)
    {
        if (a_group == "divine") {
            static const std::unordered_set<std::string> kNine = { "akatosh", "arkay", "dibella", "julianos", "kynareth", "mara", "stendarr", "talos", "zenithar" };
            return kNine.contains(Util::Lower(a_name)) ? "aedra" : "daedra";
        }
        if (const auto it = Curated().find(Util::Lower(a_name)); it != Curated().end()) return it->second;
        if (a_group == "court") {
            if (auto c = CourtFromRole(a_role); !c.empty()) return c;
        }
        if (auto* npc = a_base ? RE::TESForm::LookupByID<RE::TESNPC>(a_base) : nullptr) {
            for (const auto& fr : npc->factions) {
                if (fr.rank < 0) continue;
                if (auto b = BadgeOfFaction(fr.faction); !b.empty()) return b;
            }
        }
        return {};
    }

    std::vector<std::string> PlayerBadges()
    {
        std::scoped_lock lock(g_mx);
        ScanFactions();
        std::vector<std::string> out;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return out;
        for (const auto& [f, b] : g_badgeFactions) {
            if (std::find(out.begin(), out.end(), b) != out.end()) continue;
            if (player->IsInFaction(f)) out.push_back(b);
            if (out.size() >= 3) break;
        }
        return out;
    }

    json BadgeCatalog()
    {
        json out = json::object();
        for (const auto& b : Badges()) out[b.id] = { { "label", b.label }, { "tag", b.tag }, { "color", b.color }, { "secret", b.secret } };
        return out;
    }

    void AddRenown(const std::string& a_name, int a_points, int a_standing, int a_cap)
    {
        if (a_points == 0) return;
        std::scoped_lock lock(g_mx);
        const auto key = Util::Lower(a_name);
        auto& r = g_renown[key];
        r += a_points;
        const int tier = std::min(TierFor(r + a_standing), a_cap);
        auto [it, fresh] = g_tierSeen.try_emplace(key, std::min(TierFor(r - a_points + a_standing), a_cap));
        if (tier > it->second) {
            it->second = tier;
            g_tierUps.emplace_back(a_name, tier);
            while (g_tierUps.size() > 8) g_tierUps.pop_front();
        }
    }

    int Renown(const std::string& a_name)
    {
        std::scoped_lock lock(g_mx);
        const auto it = g_renown.find(Util::Lower(a_name));
        return it == g_renown.end() ? 0 : it->second;
    }

    int Tier(int a_points) { return TierFor(a_points); }

    const char* TierName(int a_tier) { return kTierNames[std::clamp(a_tier, 0, kMaxTier)]; }
    int StandingFor(int a_tier) { return a_tier <= 0 ? 0 : kTiers[std::clamp(a_tier, 1, kMaxTier) - 1]; }

    // Where the lore puts those whose standing is not just their station (-1: by station). The greatest of the
    // Divines and Princes burn at the top, the rest one below, demigods two below; living legends after them.
    int LoreTier(const std::string& a_name)
    {
        static const std::unordered_map<std::string, int> kLore = [] {
            std::unordered_map<std::string, int> m;
            const auto set = [&](int tier, std::initializer_list<const char*> names) {
                for (const char* n : names) m[Util::Lower(n)] = tier;
            };
            // 10, Et'Ada: Akatosh, first and chief of the Divines; the eldest and mightiest Princes.
            set(10, { "Akatosh", "Hermaeus Mora", "Molag Bal", "Mehrunes Dagon", "Sheogorath" });
            // 9, Ascendant: the other Divines (Talos, the mortal who rose, among them) and Princes.
            set(9, { "Arkay", "Dibella", "Julianos", "Kynareth", "Mara", "Stendarr", "Talos", "Zenithar", "Azura", "Boethiah",
                     "Clavicus Vile", "Hircine", "Malacath", "Mephala", "Meridia", "Namira", "Nocturnal", "Peryite", "Sanguine",
                     "Vaermina", "Jyggalag" });
            // 8, Mythic: demigods and world-ending powers.
            set(8, { "Alduin", "Tsun", "Shor", "Barbas", "Sithis" });
            // 7, Heartsung: living legends, the Emperor, the eldest dragons and vampire lords, the Night Mother.
            set(7, { "Paarthurnax", "Miraak", "Ysgramor", "Titus Mede II", "Harkon", "Night Mother", "Durnehviir", "Odahviing" });
            // 6, Aetherium: the claimants to the High Throne, the war's generals, the powers behind it.
            set(6, { "Ulfric Stormcloak", "Elisif the Fair", "General Tullius", "Elenwen", "Valerica", "Serana", "Arngeir",
                     "Neloth", "Galmar Stone-Fist", "Legate Rikke", "Delphine", "Esbern", "Isran" });
            // 5, Crowned: the King in Rags, and the legends below the great ones.
            set(5, { "Madanach" });
            // 4, Harmonic: the great families' heads and the guilds' masters without a title in the roster.
            set(4, { "Maven Black-Briar", "Thongvor Silver-Blood", "Vignar Gray-Mane", "Olfrid Battle-Born", "Vittoria Vici",
                     "Mercer Frey", "Brynjolf", "Astrid", "Viarmo", "Kodlak Whitemane", "Savos Aren", "Ancano", "M'aiq the Liar" });
            return m;
        }();
        const auto it = kLore.find(Util::Lower(a_name));
        return it == kLore.end() ? -1 : it->second;
    }

    int NextNeed(int a_points, int a_cap)
    {
        for (int t = 0; t < std::min(a_cap, kMaxTier); ++t) {
            if (a_points < kTiers[t]) return kTiers[t];
        }
        return 0;
    }

    json Ladder()
    {
        json out = json::array();
        for (int t = 1; t <= kMaxTier; ++t) out.push_back({ { "tier", t }, { "title", kTierNames[t] }, { "need", kTiers[t - 1] } });
        return out;
    }

    std::optional<std::pair<std::string, int>> TakeTierUp()
    {
        std::scoped_lock lock(g_mx);
        if (g_tierUps.empty()) return std::nullopt;
        auto up = g_tierUps.front();
        g_tierUps.pop_front();
        return up;
    }

    std::vector<std::pair<std::string, int>> Top(std::size_t a_max)
    {
        std::scoped_lock lock(g_mx);
        std::vector<std::pair<std::string, int>> all(g_renown.begin(), g_renown.end());
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        if (all.size() > a_max) all.resize(a_max);
        return all;
    }

    json Save()
    {
        std::scoped_lock lock(g_mx);
        json r = json::object();
        for (const auto& [k, v] : g_renown) r[k] = v;
        return r;
    }

    void Load(const json& a_renown)
    {
        std::scoped_lock lock(g_mx);
        g_renown.clear();
        g_tierSeen.clear();
        g_tierUps.clear();
        if (!a_renown.is_object()) return;
        for (const auto& [k, v] : a_renown.items()) {
            if (v.is_number_integer()) g_renown[k] = v.get<int>();
        }
    }

    void Clear()
    {
        std::scoped_lock lock(g_mx);
        g_renown.clear();
        g_tierSeen.clear();
        g_tierUps.clear();
        g_hypeSpent.clear();
        g_hypeDay = -1;
        g_received.clear();
    }

    // ---- Hype ----------------------------------------------------------------------------------------------------
    // Each day the lattice lends every resonator hype to spend on boosting posts it favours; brighter flares get more.
    // Ten hype make one renown for the post's writer. Unspent hype does not carry over.
    constexpr int kHypeDaily[] = { 50, 100, 150, 200, 300, 400, 500, 650, 800, 1000, 1200 };
    struct BoostKind
    {
        const char* id;
        const char* name;
        int cost;
    };
    // The boosts, plainest to flashiest: the flashier, the more they cost and the more renown they give.
    constexpr BoostKind kBoosts[] = { { "spark", "Spark", 10 }, { "ember", "Ember", 20 }, { "soulgem", "Soul Gem", 50 },
        { "bolt", "Tonal Bolt", 100 }, { "aetherstar", "Aetherium Star", 200 }, { "thuum", "Thu'um", 500 } };

    void NewHypeDay(int a_day)   // g_mx held
    {
        if (a_day == g_hypeDay) return;
        g_hypeDay = a_day;
        g_hypeSpent.clear();
    }

    int HypeDaily(int a_tier) { return kHypeDaily[std::clamp(a_tier, 0, static_cast<int>(std::size(kHypeDaily)) - 1)]; }
    int HypeLeft(const std::string& a_name, int a_tier, int a_day)
    {
        std::scoped_lock lock(g_mx);
        NewHypeDay(a_day);
        const auto it = g_hypeSpent.find(Util::Lower(a_name));
        return std::max(0, HypeDaily(a_tier) - (it == g_hypeSpent.end() ? 0 : it->second));
    }
    int HypeSpent(const std::string& a_name, int a_day)
    {
        std::scoped_lock lock(g_mx);
        NewHypeDay(a_day);
        const auto it = g_hypeSpent.find(Util::Lower(a_name));
        return it == g_hypeSpent.end() ? 0 : it->second;
    }
    bool SpendHype(const std::string& a_name, int a_tier, int a_day, int a_cost)
    {
        std::scoped_lock lock(g_mx);
        NewHypeDay(a_day);
        auto& spent = g_hypeSpent[Util::Lower(a_name)];
        if (HypeDaily(a_tier) - spent < a_cost) return false;
        spent += a_cost;
        return true;
    }
    int BoostCount() { return static_cast<int>(std::size(kBoosts)); }
    const char* BoostId(int a_i) { return kBoosts[std::clamp(a_i, 0, BoostCount() - 1)].id; }
    const char* BoostName(int a_i) { return kBoosts[std::clamp(a_i, 0, BoostCount() - 1)].name; }
    int BoostCost(int a_i) { return kBoosts[std::clamp(a_i, 0, BoostCount() - 1)].cost; }
    json SaveHype()
    {
        std::scoped_lock lock(g_mx);
        json spent = json::object();
        for (const auto& [k, v] : g_hypeSpent) spent[k] = v;
        return { { "day", g_hypeDay }, { "spent", spent } };
    }
    void LoadHype(const json& a_hype)
    {
        std::scoped_lock lock(g_mx);
        g_hypeSpent.clear();
        g_hypeDay = a_hype.is_object() ? a_hype.value("day", -1) : -1;
        if (!a_hype.is_object() || !a_hype.contains("spent") || !a_hype["spent"].is_object()) return;
        for (const auto& [k, v] : a_hype["spent"].items()) {
            if (v.is_number_integer()) g_hypeSpent[k] = v.get<int>();
        }
    }

    void NoteReceived(const std::string& a_name, int a_likes, int a_dislikes, int a_hype, int a_day)
    {
        std::scoped_lock lock(g_mx);
        auto& r = g_received[Util::Lower(a_name)];
        if (r.day != a_day) {
            r.day = a_day;
            r.dayLikes = r.dayDislikes = r.dayHype = 0;
        }
        r.likes += a_likes;
        r.dislikes += a_dislikes;
        r.hype += a_hype;
        r.dayLikes += a_likes;
        r.dayDislikes += a_dislikes;
        r.dayHype += a_hype;
    }
    json ReceivedOf(const std::string& a_name, int a_day)
    {
        std::scoped_lock lock(g_mx);
        const auto it = g_received.find(Util::Lower(a_name));
        if (it == g_received.end()) return { { "likes", 0 }, { "dislikes", 0 }, { "hype", 0 }, { "likesToday", 0 }, { "dislikesToday", 0 }, { "hypeToday", 0 } };
        const auto& r = it->second;
        const bool today = r.day == a_day;
        return { { "likes", r.likes }, { "dislikes", r.dislikes }, { "hype", r.hype }, { "likesToday", today ? r.dayLikes : 0 },
            { "dislikesToday", today ? r.dayDislikes : 0 }, { "hypeToday", today ? r.dayHype : 0 } };
    }
    json SaveReceived()
    {
        std::scoped_lock lock(g_mx);
        json out = json::object();
        for (const auto& [k, r] : g_received) out[k] = { r.likes, r.dislikes, r.hype, r.dayLikes, r.dayDislikes, r.dayHype, r.day };
        return out;
    }
    void LoadReceived(const json& a_received)
    {
        std::scoped_lock lock(g_mx);
        g_received.clear();
        if (!a_received.is_object()) return;
        for (const auto& [k, v] : a_received.items()) {
            if (!v.is_array() || v.size() != 7) continue;
            Received r;
            r.likes = v[0].get<int>();
            r.dislikes = v[1].get<int>();
            r.hype = v[2].get<int>();
            r.dayLikes = v[3].get<int>();
            r.dayDislikes = v[4].get<int>();
            r.dayHype = v[5].get<int>();
            r.day = v[6].get<int>();
            g_received[k] = r;
        }
    }

    // Known tiers without an announcement (at load, for standing alone).
    void Know(const std::string& a_name, int a_tier)
    {
        std::scoped_lock lock(g_mx);
        auto& t = g_tierSeen[Util::Lower(a_name)];
        t = std::max(t, a_tier);
    }
}
