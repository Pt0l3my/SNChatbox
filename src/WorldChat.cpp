#include "SNChatbox.h"

#include "PublicAPI.h"

#include <iterator>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>

// SNC:SN-WORLD-API: the World channel. The notable people of Skyrim (and whoever the player adds) talk in it like a
// World of Warcraft world chat; the player joins with /w (or the World tab). One LLM call per turn, through
// SkyrimNet's custom prompts (PublicSendCustomPromptToLLM, the template prompts/snchatbox_world_chat.prompt in this
// mod's SkyrimNet plugin folder), writes the next few messages as "Name: message" lines; they are posted one by one,
// a few seconds apart, as people type. A turn starts when the player writes, when something happens in the world
// that SkyrimNet reports (a quest starts, moves on or ends, a notable person dies, a dragon soul), now and then on
// its own, and as a follow-up to keep a conversation going. Everything here is off without SkyrimNet's API v8.

namespace
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;

    constexpr std::uint32_t kPlayer = 0x14;

    // ---- who is in it ------------------------------------------------------------------------------------------
    // group: court (jarls and their courts), faction (guild and faction leaders), legend (main quest, the DLCs,
    // bosses and other famous people), divine (Daedric Princes and the Divines: always present, never an actor).
    struct Seed
    {
        const char* name;
        const char* role;
        const char* group;
    };

    constexpr Seed kSeeds[] = {
        // Whiterun
        { "Balgruuf the Greater", "Jarl of Whiterun", "court" },
        { "Proventus Avenicci", "steward of Whiterun", "court" },
        { "Irileth", "housecarl to Jarl Balgruuf", "court" },
        { "Farengar Secret-Fire", "court wizard of Whiterun", "court" },
        { "Hrongar", "the Jarl of Whiterun's brother", "court" },
        { "Vignar Gray-Mane", "elder of the Gray-Mane clan of Whiterun", "court" },
        // Solitude
        { "Elisif the Fair", "Jarl of Solitude, widow of High King Torygg", "court" },
        { "Falk Firebeard", "steward of Solitude", "court" },
        { "Bryling", "thane of Solitude", "court" },
        { "Sybille Stentor", "court wizard of Solitude", "court" },
        // Windhelm
        { "Ulfric Stormcloak", "Jarl of Windhelm, leader of the Stormcloak rebellion", "court" },
        { "Jorleif", "steward of Windhelm", "court" },
        { "Galmar Stone-Fist", "Ulfric's housecarl and Stormcloak general", "court" },
        { "Wuunferth the Unliving", "court wizard of Windhelm", "court" },
        { "Brunwulf Free-Winter", "Windhelm war veteran", "court" },
        // Markarth
        { "Igmund", "Jarl of Markarth", "court" },
        { "Raerek", "steward of Markarth", "court" },
        { "Faleen", "housecarl to Jarl Igmund", "court" },
        { "Calcelmo", "court wizard of Markarth, scholar of the Dwemer", "court" },
        { "Thongvor Silver-Blood", "of the Silver-Blood family of Markarth", "court" },
        // Riften
        { "Laila Law-Giver", "Jarl of Riften", "court" },
        { "Anuriel", "steward of Riften", "court" },
        { "Unmid Snow-Shod", "housecarl to Jarl Laila", "court" },
        { "Wylandriah", "court wizard of Riften", "court" },
        { "Maven Black-Briar", "head of the Black-Briar family of Riften", "court" },
        // Dawnstar, Falkreath, Morthal, Winterhold
        { "Skald the Elder", "Jarl of Dawnstar", "court" },
        { "Jod", "steward of Dawnstar", "court" },
        { "Madena", "court wizard of Dawnstar", "court" },
        { "Brina Merilis", "Imperial soldier of Dawnstar", "court" },
        { "Siddgeir", "Jarl of Falkreath", "court" },
        { "Nenya", "steward of Falkreath", "court" },
        { "Dengeir of Stuhn", "former Jarl of Falkreath, Siddgeir's uncle", "court" },
        { "Idgrod Ravencrest", "Jarl of Morthal, a seer", "court" },
        { "Aslfur", "steward of Morthal", "court" },
        { "Sorli the Builder", "of Stonehills in Hjaalmarch", "court" },
        { "Korir", "Jarl of Winterhold", "court" },
        { "Malur Seloth", "steward of Winterhold", "court" },
        { "Kraldar", "citizen of Winterhold", "court" },

        // Guilds and factions
        { "Kodlak Whitemane", "Harbinger of the Companions", "faction" },
        { "Aela the Huntress", "of the Companions' Circle", "faction" },
        { "Vilkas", "of the Companions' Circle", "faction" },
        { "Farkas", "of the Companions' Circle", "faction" },
        { "Skjor", "of the Companions' Circle", "faction" },
        { "Savos Aren", "Arch-Mage of the College of Winterhold", "faction" },
        { "Mirabelle Ervine", "Master Wizard of the College of Winterhold", "faction" },
        { "Tolfdir", "Master of Alteration at the College of Winterhold", "faction" },
        { "Ancano", "Thalmor adviser to the College of Winterhold", "faction" },
        { "Mercer Frey", "Guild Master of the Thieves Guild", "faction" },
        { "Brynjolf", "of the Thieves Guild", "faction" },
        { "Delvin Mallory", "of the Thieves Guild", "faction" },
        { "Vex", "of the Thieves Guild", "faction" },
        { "Karliah", "Nightingale", "faction" },
        { "Astrid", "Speaker of the Dark Brotherhood's Falkreath Sanctuary", "faction" },
        { "Nazir", "assassin of the Dark Brotherhood", "faction" },
        { "Babette", "Dark Brotherhood vampire, centuries old in a child's body", "faction" },
        { "Cicero", "Keeper of the Night Mother", "faction" },
        { "Festus Krex", "Dark Brotherhood mage", "faction" },
        { "Viarmo", "headmaster of the Bards College", "faction" },
        { "General Tullius", "military governor of Skyrim, Imperial Legion", "faction" },
        { "Legate Rikke", "Imperial Legion legate", "faction" },
        { "Elenwen", "First Emissary of the Thalmor", "faction" },
        { "Ondolemar", "Thalmor Justiciar in Markarth", "faction" },
        { "Arngeir", "Greybeard of High Hrothgar", "faction" },
        { "Delphine", "one of the last Blades", "faction" },
        { "Esbern", "one of the last Blades, keeper of their lore", "faction" },
        { "Isran", "leader of the Dawnguard", "faction" },
        { "Krev the Skinner", "leader of the Silver Hand", "faction" },

        // Main quest, the DLCs, bosses and other famous people
        { "Alduin", "the World-Eater, firstborn of Akatosh", "legend" },
        { "Paarthurnax", "ancient dragon, master of the Greybeards", "legend" },
        { "Odahviing", "dragon", "legend" },
        { "Durnehviir", "undead dragon of the Soul Cairn", "legend" },
        { "Miraak", "the First Dragonborn, servant of Hermaeus Mora", "legend" },
        { "Harkon", "Lord of the Volkihar vampires", "legend" },
        { "Valerica", "Volkihar vampire, Serana's mother", "legend" },
        { "Serana", "Volkihar vampire, Harkon's daughter", "legend" },
        { "Neloth", "Telvanni wizard of Solstheim", "legend" },
        { "Frea", "Skaal shaman of Solstheim", "legend" },
        { "Storn Crag-Strider", "elder of the Skaal", "legend" },
        { "Ebony Warrior", "legendary warrior seeking a worthy death", "legend" },
        { "Karstaag", "frost giant of Solstheim", "legend" },
        { "Tsun", "shield-thane of Shor, guardian of Sovngarde", "legend" },
        { "Gormlaith Golden-Hilt", "ancient Nord hero", "legend" },
        { "Felldir the Old", "ancient Nord hero", "legend" },
        { "Hakon One-Eye", "ancient Nord hero", "legend" },
        { "Lucien Lachance", "spectral assassin of the Dark Brotherhood", "legend" },
        { "Night Mother", "Unholy Matron of the Dark Brotherhood", "legend" },
        // Notable townsfolk (wcNotables): the people Skyrim's stories keep coming back to
        { "Lydia", "housecarl of Whiterun", "notable" },
        { "Iona", "housecarl of Riften", "notable" },
        { "Jordis the Sword-Maiden", "housecarl of Solitude", "notable" },
        { "Argis the Bulwark", "housecarl of Markarth", "notable" },
        { "Calder", "housecarl of Windhelm", "notable" },
        { "Olfrid Battle-Born", "head of the Battle-Born clan of Whiterun", "notable" },
        { "Idolaf Battle-Born", "of the Battle-Born clan of Whiterun", "notable" },
        { "Jon Battle-Born", "a Battle-Born who wants to be a bard", "notable" },
        { "Avulstein Gray-Mane", "of the Gray-Mane clan of Whiterun", "notable" },
        { "Fralia Gray-Mane", "matriarch of the Gray-Mane clan of Whiterun", "notable" },
        { "Eorlund Gray-Mane", "smith of the Skyforge", "notable" },
        { "Heimskr", "preacher of Talos in Whiterun", "notable" },
        { "Nazeem", "a Whiterun snob who asks if you get to the Cloud District very often", "notable" },
        { "Adrianne Avenicci", "blacksmith of Whiterun", "notable" },
        { "Belethor", "general goods merchant of Whiterun", "notable" },
        { "Arcadia", "alchemist of Whiterun", "notable" },
        { "Ysolda", "a Whiterun trader who dreams of running caravans", "notable" },
        { "Carlotta Valentia", "a Whiterun market trader", "notable" },
        { "Uthgerd the Unbroken", "a Whiterun brawler", "notable" },
        { "Saadia", "a Redguard woman hiding in Whiterun", "notable" },
        { "Kematu", "leader of the Alik'r warriors", "notable" },
        { "Mikael", "bard of the Bannered Mare", "notable" },
        { "Hulda", "innkeeper of the Bannered Mare", "notable" },
        { "Alvor", "blacksmith of Riverwood", "notable" },
        { "Gerdur", "owner of the Riverwood mill", "notable" },
        { "Hod", "Gerdur's husband, of Riverwood", "notable" },
        { "Lucan Valerius", "owner of the Riverwood Trader", "notable" },
        { "Camilla Valerius", "Lucan's sister, of Riverwood", "notable" },
        { "Sven", "bard of Riverwood", "notable" },
        { "Faendal", "a Bosmer archer of Riverwood", "notable" },
        { "Orgnar", "innkeeper of the Sleeping Giant", "notable" },
        { "Ralof", "a Stormcloak soldier from Riverwood", "notable" },
        { "Hadvar", "an Imperial soldier from Riverwood", "notable" },
        { "Erikur", "thane of Solitude", "notable" },
        { "Vittoria Vici", "the Emperor's cousin, East Empire Company in Solitude", "notable" },
        { "Jaree-Ra", "an Argonian schemer at the Solitude docks", "notable" },
        { "Gulum-Ei", "an Argonian smuggler of Solitude", "notable" },
        { "Lisette", "bard of the Winking Skeever", "notable" },
        { "Ahtar", "the headsman of Solitude", "notable" },
        { "Thonar Silver-Blood", "of the Silver-Blood family of Markarth", "notable" },
        { "Betrid Silver-Blood", "Thonar's wife, of Markarth", "notable" },
        { "Eltrys", "a Markarth man looking into the Forsworn", "notable" },
        { "Madanach", "the King in Rags, leader of the Forsworn", "notable" },
        { "Mulush gro-Shugurz", "foreman of Cidhna Mine", "notable" },
        { "Torbjorn Shatter-Shield", "of the Shatter-Shield clan of Windhelm", "notable" },
        { "Tova Shatter-Shield", "of the Shatter-Shield clan of Windhelm", "notable" },
        { "Viola Giordano", "a busybody of Windhelm", "notable" },
        { "Rolff Stone-Fist", "Galmar's brother, a Windhelm drunk", "notable" },
        { "Revyn Sadri", "a Dunmer trader of Windhelm's Gray Quarter", "notable" },
        { "Calixto Corrium", "keeper of the House of Curiosities in Windhelm", "notable" },
        { "Hemming Black-Briar", "son of Maven Black-Briar", "notable" },
        { "Ingun Black-Briar", "Maven's daughter, an alchemist", "notable" },
        { "Sibbi Black-Briar", "Maven's son", "notable" },
        { "Mjoll the Lioness", "a warrior of Riften who fights its corruption", "notable" },
        { "Aerin", "Mjoll's companion in Riften", "notable" },
        { "Bersi Honey-Hand", "owner of the Pawned Prawn in Riften", "notable" },
        { "Madesi", "an Argonian jeweller in Riften", "notable" },
        { "Keerava", "innkeeper of the Bee and Barb", "notable" },
        { "Maramal", "priest of Mara in Riften", "notable" },
        { "Lami", "an alchemist of Morthal", "notable" },
        { "Falion", "court wizard of Morthal", "notable" },
        { "Jonna", "innkeeper of Morthal", "notable" },
        { "Lurbuk", "a tone-deaf bard of Morthal", "notable" },
        { "Silus Vesuius", "a Dawnstar collector of Mythic Dawn relics", "notable" },
        { "Erandur", "a priest of Mara in Dawnstar", "notable" },
        { "Karita", "bard of Dawnstar", "notable" },
        { "Beitild", "a mine owner of Dawnstar", "notable" },
        { "Lod", "blacksmith of Falkreath", "notable" },
        { "Runil", "priest of Arkay in Falkreath", "notable" },
        { "Ranmir", "a heartbroken drunk of Winterhold", "notable" },
        { "Birna", "a trader of Winterhold", "notable" },
        { "Wilhelm", "innkeeper of Ivarstead", "notable" },
        { "Klimmek", "of Ivarstead, who carries supplies to the Greybeards", "notable" },
        { "Mralki", "innkeeper of Rorikstead", "notable" },
        { "Erik the Slayer", "a farmer's son of Rorikstead who wants adventure", "notable" },
        { "Talsgar the Wanderer", "a wandering bard", "notable" },
        // more guild and faction members
        { "Athis", "a Companion", "faction" },
        { "Njada Stonearm", "a Companion", "faction" },
        { "Ria", "a Companion", "faction" },
        { "Torvar", "a Companion", "faction" },
        { "Faralda", "master of Destruction at the College", "faction" },
        { "Phinis Gestor", "master of Conjuration at the College", "faction" },
        { "Drevis Neloren", "master of Illusion at the College", "faction" },
        { "Colette Marence", "master of Restoration at the College", "faction" },
        { "Sergius Turrianus", "master enchanter at the College", "faction" },
        { "Urag gro-Shub", "keeper of the Arcanaeum", "faction" },
        { "Enthir", "a College mage who deals in rare goods", "faction" },
        { "Arniel Gane", "a Dwemer scholar at the College", "faction" },
        { "Brelyna Maryon", "an apprentice at the College", "faction" },
        { "J'zargo", "an ambitious apprentice at the College", "faction" },
        { "Onmund", "an apprentice at the College", "faction" },
        { "Tonilia", "fence of the Thieves Guild", "faction" },
        { "Vekel the Man", "barkeep of the Ragged Flagon", "faction" },
        { "Dirge", "bouncer of the Ragged Flagon", "faction" },
        { "Sapphire", "a thief of the Thieves Guild", "faction" },
        { "Niruin", "a thief of the Thieves Guild", "faction" },
        { "Rune", "a thief of the Thieves Guild", "faction" },
        { "Cynric Endell", "a thief of the Thieves Guild", "faction" },
        { "Vipir the Fleet", "a thief of the Thieves Guild", "faction" },
        { "Thrynn", "a thief of the Thieves Guild", "faction" },
        { "Arnbjorn", "Astrid's husband, of the Dark Brotherhood", "faction" },
        { "Gabriella", "an assassin of the Dark Brotherhood", "faction" },
        { "Veezara", "an assassin of the Dark Brotherhood", "faction" },
        { "Inge Six Fingers", "lute teacher at the Bards College", "faction" },
        { "Aia Arria", "teacher at the Bards College", "faction" },
        { "Jorn", "drum teacher at the Bards College", "faction" },
        { "Pantea Ateia", "flute teacher at the Bards College", "faction" },
        { "Giraud Gemane", "lore teacher at the Bards College", "faction" },
        { "Rulindil", "a Thalmor agent of the Embassy", "faction" },
        { "Borri", "a Greybeard", "faction" },
        { "Einarth", "a Greybeard", "faction" },
        { "Wulfgar", "a Greybeard", "faction" },
        { "Agmaer", "a Dawnguard recruit", "faction" },
        { "Celann", "a Dawnguard veteran", "faction" },
        { "Beleval", "a Dawnguard scout", "faction" },
        { "Durak", "an Orc of the Dawnguard", "faction" },
        { "Florentius Baenius", "a priest of Arkay in the Dawnguard", "faction" },
        { "Gunmar", "beast tamer of the Dawnguard", "faction" },
        { "Sorine Jurard", "inventor of the Dawnguard", "faction" },
        { "Ingjard", "a Dawnguard warrior", "faction" },
        { "Vingalmo", "a Volkihar vampire", "faction" },
        { "Orthjolf", "a Volkihar vampire", "faction" },
        { "Fura Bloodmouth", "a Volkihar vampire", "faction" },
        { "Garan Marethi", "a Volkihar vampire", "faction" },
        { "Rargal Thrall-Master", "a Volkihar vampire", "faction" },
        { "Feran Sadri", "a Volkihar vampire", "faction" },
        { "Lleril Morvayn", "councilor of Raven Rock", "faction" },
        { "Adril Arano", "Lleril's fixer in Raven Rock", "faction" },
        { "Mogrul", "a moneylender of Raven Rock", "faction" },
        { "Glover Mallory", "a smith of Raven Rock, Delvin's brother", "faction" },
        { "Teldryn Sero", "a Dunmer sellsword of Raven Rock", "faction" },
        { "Talvas Fathryon", "Neloth's apprentice", "faction" },
        { "Quaranir", "a monk of the Psijic Order", "legend" },
        { "Mirmulnir", "a dragon", "legend" },
        { "Sahloknir", "a dragon", "legend" },
        { "Vulthuryol", "a dragon", "legend" },
        { "Barbas", "Clavicus Vile's talking dog", "legend" },
        { "M'aiq the Liar", "wandering Khajiit", "legend" },

        // Daedric Princes and the Divines
        { "Azura", "Daedric Prince of dusk and dawn", "divine" },
        { "Boethiah", "Daedric Prince of plots and betrayal", "divine" },
        { "Clavicus Vile", "Daedric Prince of wishes and bargains", "divine" },
        { "Hermaeus Mora", "Daedric Prince of forbidden knowledge", "divine" },
        { "Hircine", "Daedric Prince of the hunt", "divine" },
        { "Jyggalag", "Daedric Prince of order", "divine" },
        { "Malacath", "Daedric Prince of the spurned, god of the Orcs", "divine" },
        { "Mehrunes Dagon", "Daedric Prince of destruction", "divine" },
        { "Mephala", "Daedric Prince of lies and secrets", "divine" },
        { "Meridia", "Daedric Prince of life, foe of the undead", "divine" },
        { "Molag Bal", "Daedric Prince of domination", "divine" },
        { "Namira", "Daedric Prince of decay", "divine" },
        { "Nocturnal", "Daedric Prince of night and luck", "divine" },
        { "Peryite", "Daedric Prince of pestilence", "divine" },
        { "Sanguine", "Daedric Prince of debauchery", "divine" },
        { "Sheogorath", "Daedric Prince of madness", "divine" },
        { "Vaermina", "Daedric Prince of dreams and nightmares", "divine" },
        { "Akatosh", "dragon god of time, chief of the Divines", "divine" },
        { "Arkay", "god of birth and death", "divine" },
        { "Dibella", "goddess of beauty", "divine" },
        { "Julianos", "god of wisdom and logic", "divine" },
        { "Kynareth", "goddess of the sky", "divine" },
        { "Mara", "goddess of love", "divine" },
        { "Stendarr", "god of mercy", "divine" },
        { "Talos", "Tiber Septim ascended, banned by the White-Gold Concordat", "divine" },
        { "Zenithar", "god of work and commerce", "divine" },
    };

    // Skyrim emojis: the page draws each code (":sweetroll:") as a small picture; the prompt lists them.
    constexpr std::pair<const char*, const char*> kSkyrimEmojis[] = {
        { "sweetroll", "a sweetroll" }, { "cheese", "a wheel of cheese" }, { "fusrodah", "a Thu'um shout" },
        { "dragon", "a dragon" }, { "skooma", "a bottle of skooma" }, { "septim", "gold septims" },
        { "arrowknee", "an arrow in the knee" }, { "mudcrab", "a mudcrab" }, { "horker", "a horker" },
        { "dwemer", "a Dwemer gear" }, { "mead", "a tankard of mead" }, { "nordhelm", "a horned Nord helmet" },
        { "elderscroll", "an Elder Scroll" }, { "soulgem", "a soul gem" }, { "daedra", "a Daedric eye" },
        { "nirnroot", "a glowing nirnroot" },
        { "chicken", "a chicken (never hit one)" }, { "bucket", "a bucket on the head" }, { "cabbage", "a cabbage" },
        { "lute", "a lute" }, { "crown", "a jarl's crown" }, { "wabbajack", "the Wabbajack" },
        { "mammoth", "a mammoth" }, { "giant", "a giant" }, { "draugr", "a draugr" },
        { "wolf", "a wolf" }, { "fang", "vampire fangs" }, { "moons", "Masser and Secunda" },
        { "potion", "a health potion" }, { "lockpick", "a broken lockpick" }, { "sword", "a steel sword" },
        { "bow", "a bow and arrow" },
    };

    // wcLore: why the network exists, in Elder Scrolls terms (the prompt, and the world knowledge entry). It is
    // already there in a new game: nothing the player does wakes it.
    constexpr auto kLore =
        "The world chat runs on the Dwemer machinery beneath Skyrim, which never stopped when the Dwemer vanished. "
        "Blackreach and the tonal works between the old Dwemer cities still hum with a resonance that carries sound "
        "across the whole province. Dwemer resonators, small brass slates with a glowing glass face, found in the ruins, catch that hum and "
        "send words through it: what is spoken or written into one reaches every other at once, and a resonator can "
        "also be tuned to a single other for a private whisper. Resonators are common now: salvaged from the ruins and "
        "copied by smiths and tinkerers, sold by merchants, and kept in homes, shops, inns and courts all over Skyrim, "
        "so anyone who wants one can join. Scholars such as Calcelmo of Markarth and the mages of the College of "
        "Winterhold study them without fully understanding them. The Daedric Princes and the Divines can speak into "
        "the hum when they please, as they reach mortals through shrines and dreams. Few have ever seen Blackreach "
        "itself. Guilds, courts and orders tune their sigil into their members' resonators, so a badge shows beside a "
        "member's name: the Companions, the College, a jarl's court, the Legion or the Stormcloaks, the Bards, even the "
        "Thieves Guild for those who know how to read it; a badge cannot be claimed, only given. The lattice also tunes "
        "itself to how the hum answers a voice: whoever hears a post can resonate with it or strike it with dissonance; "
        "each day the lattice lends every resonator a measure of hype, more to the brighter, to amplify the posts its "
        "owner favours, from a single spark to a full Thu'um; and when the Network tells of a deed, the doer's voice rings "
        "louder. That is renown, and renown makes a name burn brighter in every resonator. Tinkerers call this flare and "
        "count ten degrees: "
        "Kindled, Burnished, Resonant, Harmonic, Crowned, Aetherium, Heartsung, Mythic, Ascendant and Et'Ada. Jarls burn "
        "Crowned from the day they take the throne, the Emperor and living legends Heartsung, demigods such as Alduin "
        "Mythic, and no mortal voice has ever burned brighter; the Divines and the Princes burn Ascendant, and the "
        "mightiest of them, Akatosh, Hermaeus Mora, Molag Bal, Mehrunes Dagon and Sheogorath, Et'Ada, as the spirits that "
        "were before the world. A resonator must burn at least Burnished to ring an announcement in the hum's blue "
        "broadcast tone, and from Resonant on old Dwemer glyphs wake in it that only its owner can send. "
        "Flare cannot be bought, though many have tried: only renown raises it.";
    // wcAware: that the network exists, in every NPC's prompts (SkyrimNet world knowledge, always injected), so it is
    // kept short; the lore (wcLore) is a second entry that only comes up when a talk touches on it.
    constexpr auto kAware =
        "Skyrim has a world chat that everyone knows and anyone can join: what is written in it is read at once by "
        "everyone in it, wherever they are, and two can also whisper privately. It is widely used, from jarls and guild "
        "leaders to merchants, adventurers and townsfolk; even Daedric Princes and gods speak in it now and then.";
    constexpr auto kAwareName = "SNChatbox: World chat";
    constexpr auto kLoreName = "SNChatbox: World chat lore";
    constexpr auto kPrompt = "snchatbox_world_chat";
    // SNC:SN-WORLD-VARIANT: World chat's own LLM row on SkyrimNet's AI > LLMs page, declared in the bundle's
    // settings/SNChatbox.yaml, so its model, provider and samplers can be set apart from everything else. A SkyrimNet
    // that does not know the row ("Specified variant ... not found") uses its default config.
    constexpr auto kVariant = "snchatbox_world_chat";

    struct Member
    {
        std::string name;
        std::string role;
        std::string group;   // court, faction, legend, notable, divine, follower, met, added, local, questgiver
        RE::FormID base = 0;
        RE::FormID ref = 0;  // followers only
    };

    struct Line
    {
        std::string who;      // empty: the Network's own line (type news, system or hardcore)
        std::string text;
        bool player = false;
        std::string group;
        std::string with;     // whispers only: the other person (the player's whisper and the answer both carry it)
        std::string type;     // World lines: the chat type (chat, trade, lfm, lfg, defense, guild), or news, system,
                              // hardcore for the Network's own lines; empty = chat
        std::string pic;      // a meme picture posted with the message (its file under the page's pictures/)
        std::string cap;      // the picture's caption, in meme letters on it ("" none); the text goes beside it (since
                              // 1.12.0: before, the text was the caption, or kNoCaption for none)
        // Reactions (World posts only): the post's number, whom a deed's news is about (reactions credit them, not
        // the Network), likes and dislikes with who gave them, and the boosts (by kind, Flare::BoostCount of them).
        std::uint32_t id = 0;
        std::vector<std::string> subjects;
        int likes = 0, dislikes = 0;
        std::array<int, 6> boosts{};
        struct React
        {
            std::string name;    // "" the player
            int value = 0;       // 1 a like, -1 a dislike, 0 neither (a 😮 or 😢: no renown either way)
            std::string emoji;   // the reaction as shown (1.13.0; before, 👍 or 👎)
        };
        std::vector<React> reacts;
        std::vector<std::pair<std::string, int>> boostedBy;  // name ("" the player) -> boost kind
        // A comment on another post (1.13.0), mostly a picture: its number, writer, what it showed or said, its picture.
        // Kept with the comment, so it still reads right once the post itself has left the log.
        std::uint32_t re = 0;
        std::string reWho, reText, rePic;
    };

    // The reactions (1.13.0): the page's picker, the NPCs' answers. Value: 1 counts as a like, -1 as a dislike, 0 as
    // neither. ❤️ is a love when an NPC gives it (it may bring hype).
    constexpr std::pair<std::string_view, int> kReactEmojis[] = { { "\U0001F44D", 1 }, { "\u2764\uFE0F", 1 }, { "\U0001F602", 1 },
        { "\U0001F525", 1 }, { "\U0001FAE1", 1 }, { "\U0001F44F", 1 }, { "\U0001F62E", 0 }, { "\U0001F622", 0 }, { "\U0001F914", 0 },
        { "\U0001F44E", -1 }, { "\U0001F621", -1 }, { "\U0001F921", -1 }, { "\U0001F9E2", -1 } };
    constexpr std::string_view kLikeEmoji = "\U0001F44D", kDislikeEmoji = "\U0001F44E", kLoveEmoji = "\u2764\uFE0F";
    // An emoji's value, or nothing for one that is not a reaction. "❤" without its variation selector counts as ❤️.
    std::optional<int> EmojiValue(std::string_view a_emoji)
    {
        for (const auto& [e, v] : kReactEmojis) {
            if (e == a_emoji) return v;
        }
        if (a_emoji == "\u2764") return 1;
        return std::nullopt;
    }
    std::string CanonEmoji(std::string_view a_emoji) { return a_emoji == "\u2764" ? std::string(kLoveEmoji) : std::string(a_emoji); }

    // '%' and '|' escaped, for a value inside the page's target string.
    std::string EncTarget(const std::string& a_text)
    {
        std::string out;
        for (const char c : a_text) out += c == '%' ? std::string("%25") : c == '|' ? std::string("%7C") : std::string(1, c);
        return out;
    }
    constexpr auto kNoCaption = "\xF0\x9F\x93\xB7";   // a picture posted without words (the page shows no caption)

    // The message as the model and the memories read it: a picture as what it shows, its caption, then the words.
    // The picture's description: an NPC's meme or eye picture, or one the player took.
    std::string PictureText(const std::string& a_pic)
    {
        if (a_pic.empty()) return {};
        auto what = Pictures::Describe(a_pic);
        if (what.empty()) what = Snap::Describe(a_pic);
        return what;
    }
    // A comment's context as the model reads it: "(on Nazeem's picture: a smug ...) " or "(replying to Lydia: ...) ".
    std::string CommentContext(const Line& a_line)
    {
        if (!a_line.re) return {};
        auto text = a_line.reText;
        if (text.size() > 140) text = text.substr(0, 140) + "...";
        return "(" + std::string(a_line.rePic.empty() ? "replying to " : "on ") + (a_line.reWho.empty() ? std::string("the Network") : a_line.reWho) +
               (a_line.rePic.empty() ? "" : "'s picture") + (text.empty() ? "" : ": " + text) + ") ";
    }
    std::string Readable(const Line& a_line)
    {
        const auto context = CommentContext(a_line);
        if (a_line.pic.empty()) return context + a_line.text;
        const auto what = PictureText(a_line.pic);
        std::string out = context + "[picture: " + (what.empty() ? std::string("a picture") : what);
        if (!a_line.cap.empty()) out += ", captioned \"" + a_line.cap + "\"";
        out += "]";
        if (!a_line.text.empty() && a_line.text != kNoCaption) out += " " + a_line.text;
        return out;
    }

    // The chat types inside World, as WoW's channels: each message goes in the one that fits its subject.
    constexpr std::pair<const char*, const char*> kTypes[] = { { "chat", "Chat" }, { "trade", "Trade" }, { "lfm", "LFM" },
        { "lfg", "LFG" }, { "defense", "Defense" }, { "guild", "Guild" } };

    // A tag as the model or the player writes it ("Trade", "WTS", "General", "LocalDefense"...) to a type key, or "".
    std::string TypeOf(std::string a_tag)
    {
        std::string key;
        for (const char c : a_tag) {
            if (std::isalnum(static_cast<unsigned char>(c))) key += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        while (!key.empty() && std::isdigit(static_cast<unsigned char>(key.front()))) key.erase(0, 1);   // "2. Trade"
        static const std::unordered_map<std::string, std::string> kAlias = { { "chat", "chat" }, { "general", "chat" },
            { "world", "chat" }, { "say", "chat" }, { "trade", "trade" }, { "wts", "trade" }, { "wtb", "trade" },
            { "lfm", "lfm" }, { "lookingformore", "lfm" }, { "recruit", "lfm" }, { "recruiting", "lfm" }, { "help", "lfm" },
            { "lfg", "lfg" }, { "lookingforgroup", "lfg" }, { "defense", "defense" }, { "localdefense", "defense" },
            { "worlddefense", "defense" }, { "defence", "defense" }, { "guild", "guild" }, { "guildrecruitment", "guild" },
            { "whisper", "chat" }, { "whispers", "chat" }, { "news", "news" }, { "network", "news" } };   // a "[Whisper]" in front of a whisper answer (seen from Gemma 4 26B)
        const auto it = kAlias.find(key);
        return it == kAlias.end() ? std::string{} : it->second;
    }

    const char* TypeTag(const std::string& a_type)
    {
        for (const auto& [key, tag] : kTypes) {
            if (a_type == key) return tag;
        }
        if (a_type == "news") return "News";            // the Network's own lines
        if (a_type == "system") return "Channel";
        if (a_type == "hardcore") return "Hardcore";
        return "Chat";
    }

    // Takes chat-type tags ("[Trade] ") off the front of a_text; the last one found wins. Other bracketed text stays.
    std::string TakeType(std::string& a_text)
    {
        std::string type;
        while (a_text.size() > 2 && a_text.front() == '[') {
            const auto close = a_text.find(']');
            if (close == std::string::npos || close > 24) break;
            const auto inner = a_text.substr(1, close - 1);
            const auto t = TypeOf(inner);
            if (t.empty()) break;
            type = t;
            a_text = Util::Trim(a_text.substr(close + 1));
        }
        return type;
    }

    // The type a message's own words give it, for one the model tagged [Chat] or left untagged: "WTS ..." is Trade,
    // "LFM ..." looking for more, "LFG ..." looking for a group (models sometimes post an ad in [Chat]). "" when
    // nothing says.
    std::string TypeFromText(const std::string& a_text)
    {
        std::size_t i = 0;   // past emojis, stars and other marks in front
        while (i < a_text.size() && !std::isalnum(static_cast<unsigned char>(a_text[i]))) ++i;
        std::string first;
        for (; i < a_text.size() && std::isalnum(static_cast<unsigned char>(a_text[i])); ++i) first += static_cast<char>(std::tolower(static_cast<unsigned char>(a_text[i])));
        if (first == "wts" || first == "wtb" || first == "wtt") return "trade";   // not "selling": "Selling us out, Ulfric?"
        if (first == "lfm" || (first.size() == 4 && first.starts_with("lf") && std::isdigit(static_cast<unsigned char>(first[2])) && first[3] == 'm')) return "lfm";
        if (first == "lfg") return "lfg";
        for (const char* word : { "WTS", "WTB" }) {   // "Fresh from the forge! WTS steel ingots"
            for (auto at = a_text.find(word); at != std::string::npos; at = a_text.find(word, at + 1)) {
                const bool start = at == 0 || !std::isalnum(static_cast<unsigned char>(a_text[at - 1]));
                const bool end = at + 3 >= a_text.size() || !std::isalnum(static_cast<unsigned char>(a_text[at + 3]));
                if (start && end) return "trade";
            }
        }
        return {};
    }

    // A title in front of a name, as WoW shows one ("Jarl Balgruuf the Greater"): the well-known ones by name, the
    // rest from the person's role (a jarl, steward, housecarl, court wizard or thane). "" when none, or when the name
    // already starts with it (General Tullius).
    std::string TitleFor(const std::string& a_name, const std::string& a_role)
    {
        static const std::unordered_map<std::string, std::string> kByName = { { "kodlak whitemane", "Harbinger" },
            { "savos aren", "Arch-Mage" }, { "mirabelle ervine", "Master Wizard" }, { "mercer frey", "Guild Master" },
            { "karliah", "Nightingale" }, { "cicero", "Keeper" }, { "viarmo", "Headmaster" }, { "elenwen", "First Emissary" },
            { "ondolemar", "Justiciar" }, { "arngeir", "Master" }, { "borri", "Master" }, { "einarth", "Master" },
            { "wulfgar", "Master" }, { "harkon", "Lord" }, { "madanach", "King" }, { "lleril morvayn", "Councilor" },
            { "galmar stone-fist", "" }, { "dengeir of stuhn", "" }, { "hrongar", "" } };
        const auto name = Util::Lower(a_name);
        std::string title;
        if (const auto it = kByName.find(name); it != kByName.end()) {
            title = it->second;
        } else {
            const auto role = Util::Lower(a_role);
            static constexpr std::pair<const char*, const char*> kByRole[] = { { "jarl of ", "Jarl" }, { "steward of ", "Steward" },
                { "steward to ", "Steward" }, { "housecarl", "Housecarl" }, { "court wizard", "Court Wizard" }, { "thane of ", "Thane" } };
            for (const auto& [start, t] : kByRole) {
                if (role.starts_with(start)) { title = t; break; }
            }
        }
        if (title.empty() || name.starts_with(Util::Lower(title) + " ")) return {};
        return title;
    }

    std::mutex g_lock;
    std::vector<Member> g_seeded;                       // kSeeds found in the game (divines always)
    std::unordered_map<std::string, RE::FormID> g_uniqueByName;   // lowercase name -> unique TESNPC
    std::unordered_map<std::string, RE::FormID> g_anyByName;      // lowercase name -> a TESNPC not flagged unique
    std::vector<Member> g_followers;
    std::vector<std::string> g_nearby;   // named people near the player right now (not followers), nearest first
    std::vector<std::pair<std::string, RE::FormID>> g_nearbyRefs;   // the same, with their references
    // Names of the people near the player by reference, for the picture decorator (SkyrimNet calls it on its own
    // workers, where no game call is allowed); kept by RefreshFollowers on the game thread.
    std::mutex g_refNamesMx;
    std::unordered_map<RE::FormID, std::string> g_refNames;
    std::vector<Member> g_met;                          // unique NPCs the player has talked to (saved)
    std::set<std::string> g_dead;                       // lowercase names (saved)
    std::deque<Line> g_log;                             // the last World lines (saved)
    std::deque<std::string> g_events;                   // recent world events (saved)
    std::deque<std::string> g_newEvents;                // not talked about yet
    std::vector<Member> g_roster;                       // as of the last rebuild
    std::deque<json> g_snEvents;                        // SkyrimNet callbacks, handled on the game thread

    std::atomic_bool g_init{ false };
    std::atomic_bool g_worldReady{ false };
    std::atomic_bool g_busy{ false };
    std::atomic_bool g_paused{ false };

    std::optional<Clock::time_point> g_playerTurnAt;
    std::string g_playerText;
    std::optional<Clock::time_point> g_followupAt;
    int g_followups = 0;
    std::string g_lastKind;
    Clock::time_point g_nextAmbient{};
    Clock::time_point g_lastEventTurn{};
    Clock::time_point g_lastFollowers{};

    // Lines waiting to be posted. Each turn's lines come at random intervals that add up to the time until the next
    // turn of their kind: an idle turn's ("initial", new topics) over the conversation timer, and they hold nothing up;
    // answers (to you, to a subject, to someone called out) over the answers' own timer (wcReplyCooldown), and the
    // next automatic turn waits for them.
    struct Pending
    {
        Clock::time_point at;
        Line line;
        std::string kind;       // the turn it came from
        bool initial = false;   // a new topic, not an answer
        bool last = false;      // the last line of its turn
        Clock::duration tail{}; // last line of answers: the rest of the answers' time, before more answers may come
    };
    std::deque<Pending> g_posting;   // in time order
    Clock::time_point g_lastTick{};
    Clock::time_point g_lastAnswerAt{};   // when SkyrimNet last answered a turn
    std::optional<Clock::time_point> g_knowledgeRecheck;   // a second look at the world knowledge after a load

    // Whispers: private, never in g_log or the World chat memories. One pending whisper turn per person.
    std::deque<Line> g_whispers;                        // both ways, the last 60 (saved)
    struct PendingWhisper
    {
        std::string to;
        std::string text;
        Clock::time_point at;
    };
    std::vector<PendingWhisper> g_whisperQueue;
    std::string g_lastWhisperFrom;                      // for /r
    std::string g_rosterSig;                            // what the page last got (roster, ignored, dead)

    // Merchants and trainers who advertise in World (wcAds): every unique NPC with a vendor faction that has a merchant
    // chest, or whose class trains a skill. Found once at data load; their references once per game load.
    // Services the game offers by dialogue rather than barter, by the vanilla NPC who offers them. kind: bard,
    // carriage, horse, ferry, hireling, house, wedding, job. detail: the house, the ferry's goal or what a job buys.
    // Innkeepers (a merchant in an inn) and fences (a vendor faction that buys stolen goods) are found from game data.
    struct ServiceSeed
    {
        const char* name;
        const char* kind;
        const char* detail;
        int price;
    };
    constexpr ServiceSeed kServices[] = {
        { "Sven", "bard", "", 0 }, { "Mikael", "bard", "", 0 }, { "Lisette", "bard", "", 0 }, { "Karita", "bard", "", 0 },
        { "Lurbuk", "bard", "", 0 }, { "Talsgar the Wanderer", "bard", "", 0 },
        { "Bjorlam", "carriage", "", 0 }, { "Thaer", "carriage", "", 0 }, { "Alfarinn", "carriage", "", 0 },
        { "Sigaar", "carriage", "", 0 }, { "Kibell", "carriage", "", 0 },
        { "Skulvar Sable-Hilt", "horse", "", 1000 }, { "Geimund", "horse", "", 1000 }, { "Hofgrir Horse-Crusher", "horse", "", 1000 },
        { "Ulundil", "horse", "", 1000 }, { "Cedran", "horse", "", 1000 },
        { "Gjalund Salt-Sage", "ferry", "Raven Rock on Solstheim", 250 },
        { "Jenassa", "hireling", "", 500 }, { "Marcurio", "hireling", "", 500 }, { "Belrand", "hireling", "", 500 },
        { "Vorstag", "hireling", "", 500 }, { "Stenvar", "hireling", "", 500 },
        { "Proventus Avenicci", "house", "Breezehome", 5000 }, { "Anuriel", "house", "Honeyside", 8000 },
        { "Raerek", "house", "Vlindrel Hall", 8000 }, { "Jorleif", "house", "Hjerim", 12000 },
        { "Falk Firebeard", "house", "Proudspire Manor", 25000 },
        { "Maramal", "wedding", "", 200 },
        { "Hod", "job", "firewood", 5 }, { "Hert", "job", "firewood", 5 }, { "Grosta", "job", "firewood", 5 }, { "Gilfre", "job", "firewood", 5 },
    };

    struct Vendor
    {
        std::string name;
        RE::FormID base = 0;
        RE::TESFaction* faction = nullptr;   // the first vendor faction with a merchant chest (as SeverActions does)
        int skill = -1;                      // RE::CLASS_DATA::Skill the class teaches
        int maxLevel = 0;                    // the class's maximum training level
        const ServiceSeed* service = nullptr;
        bool fence = false;                  // a vendor faction that buys stolen goods
    };
    std::unordered_map<std::string, RE::TESObjectCELL*> g_houseCells;   // house name -> its interior cell
    struct QuestAd
    {
        int count = 0;
        Clock::time_point last{};
    };
    std::unordered_map<RE::FormID, QuestAd> g_questAds;   // quests announced (counts saved)
    Clock::time_point g_lastLeadsPoll{};
    std::vector<Vendor> g_vendors;
    std::unordered_map<RE::FormID, RE::FormID> g_vendorRefs;   // base -> actor reference
    bool g_vendorRefsBuilt = false;
    std::deque<std::string> g_recentAds;                // lowercase names, the last few advertisers
    struct Trader
    {
        std::string name;
        std::string role;
    };
    std::deque<Trader> g_traders;                       // who advertised lately: valid speakers, and in the page's list
    Clock::time_point g_nextAd{};
    Clock::time_point g_nextNews{ Clock::time_point::max() };     // the Network's own gossip (wcNews)
    Clock::time_point g_nextDivine{ Clock::time_point::max() };   // a Prince or a Divine on a mortal (wcDivineComments)
    Clock::time_point g_nextNpcWhisper{ Clock::time_point::max() };   // an NPC whispers to the player or to another NPC
    // Someone asked in a talk to whisper another NPC (the SNChatbox_WorldChat action) gets an answer: who answers whom, when.
    struct AskedAnswer
    {
        std::string from, to;
        Clock::time_point at;
    };
    std::deque<AskedAnswer> g_askedAnswers;
    struct VendorInfo
    {
        std::string name;
        std::string role;
        RE::FormID hold = 0;    // the hold the vendor was placed in
    };
    std::unordered_map<RE::FormID, VendorInfo> g_vendorInfo;   // base -> who and where, per game load
    std::vector<Member> g_questGivers;                        // the player's hold's quest givers (quest leads)
    std::atomic<RE::FormID> g_playerHold{ 0 };                // the hold the player was last in (game thread sets it)

    // The hold a location lies in: itself or the first parent with the LocTypeHold keyword (keywords keep their EDIDs).
    RE::FormID HoldOf(RE::BGSLocation* a_loc)
    {
        for (int i = 0; a_loc && i < 16; ++i, a_loc = a_loc->parentLoc) {
            if (a_loc->HasKeywordString("LocTypeHold")) return a_loc->GetFormID();
        }
        return 0;
    }

    RE::FormID PlayerHold() { return g_playerHold.load(); }

    // Game thread: the player's hold now; the last one is kept in the wilderness, where some cells have no location.
    void RefreshPlayerHold()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;
        if (const auto hold = HoldOf(player->GetCurrentLocation())) g_playerHold = hold;
    }

    std::vector<Line> g_burst;    // lines since the last memory write
    Clock::time_point g_burstLast{};

    std::string g_menuNote;       // what the last add from the menu did

    float Rand(float a_lo, float a_hi)
    {
        thread_local std::mt19937 rng{ std::random_device{}() };
        std::uniform_real_distribution<float> d(a_lo, a_hi);
        return d(rng);
    }

    Clock::duration Seconds(float a_s) { return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(a_s)); }

    bool Has(const json& j, const char* k) { return j.is_object() && j.contains(k); }

    std::string Str(const json& j, const char* k)
    {
        return Has(j, k) && j[k].is_string() ? j[k].get<std::string>() : std::string{};
    }

    std::uint64_t U64(const json& j, const char* k)
    {
        if (!Has(j, k)) return 0;
        const auto& v = j[k];
        if (v.is_number_unsigned()) return v.get<std::uint64_t>();
        if (v.is_number_integer()) return static_cast<std::uint64_t>(v.get<std::int64_t>());
        return 0;
    }

    json DataOf(const json& a_ev)
    {
        if (!Has(a_ev, "data")) return json::object();
        const auto& d = a_ev["data"];
        if (d.is_object()) return d;
        if (d.is_string()) {
            try {
                auto parsed = json::parse(d.get<std::string>());
                if (parsed.is_object()) return parsed;
            } catch (...) {}
        }
        return json::object();
    }

    bool Available()
    {
        return SkyNet::Available() && PublicSendCustomPromptToLLM && PublicGetVersion && PublicGetVersion() >= 8;
    }

    bool Flag(const char* a_key) { const auto v = Config::Get(a_key); return v.is_boolean() && v.get<bool>(); }
    bool On() { return Flag("worldChat"); }
    float Num(const char* a_key) { const auto v = Config::Get(a_key); return v.is_number() ? v.get<float>() : 0.0f; }

    std::set<std::string> NameSet(const char* a_key)
    {
        std::set<std::string> out;
        const auto v = Config::Get(a_key);
        if (v.is_array()) {
            for (const auto& s : v) {
                if (s.is_string()) out.insert(Util::Lower(Util::Trim(s.get<std::string>())));
            }
        }
        return out;
    }

    // ---- roster ---------------------------------------------------------------------------------------------
    // Game thread (followers come from loaded actors). Category switches, removals, the dead and duplicates
    // applied; g_roster is replaced.
    void PushPageNow();

    // ---- Names in a text ---------------------------------------------------------------------------------------------
    // Whether a message names someone: their full name as whole words ("delicious" and "Destruction" do not name Io,
    // "Old Hroldan Inn" does not name Olda), not inside a longer known name that holds it ("Fathis Indaryn was seen"
    // names Fathis Indaryn, not Indaryn), or their first name alone, as a whole word in what is left once every known
    // full name is taken out, when nobody else's name starts with it or is it ("Niklas" names nobody while Niklas and
    // Niklas Peryval are both in the channel). Known names: the channel, the traders and the player (SetKnownNames, at
    // each roster rebuild).
    std::mutex g_namesMx;
    std::string g_namesSig;
    std::unordered_map<std::string, std::vector<std::string>> g_longerNames;   // name -> longer known names holding it
    std::unordered_map<std::string, int> g_firstNames;                          // first word (or one-word name) -> how many
    std::vector<std::string> g_knownNames;                                      // lowercase, longest first

    bool WordAt(const std::string& a_text, std::size_t a_at, std::size_t a_len)
    {
        const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
        return (a_at == 0 || !word(a_text[a_at - 1])) && (a_at + a_len >= a_text.size() || !word(a_text[a_at + a_len]));
    }
    bool HasWord(const std::string& a_text, const std::string& a_word)
    {
        if (a_word.empty()) return false;
        for (auto at = a_text.find(a_word); at != std::string::npos; at = a_text.find(a_word, at + 1)) {
            if (WordAt(a_text, at, a_word.size())) return true;
        }
        return false;
    }
    void BlankWord(std::string& a_text, const std::string& a_word)
    {
        if (a_word.empty()) return;
        for (auto at = a_text.find(a_word); at != std::string::npos; at = a_text.find(a_word, at + a_word.size())) {
            if (WordAt(a_text, at, a_word.size())) std::fill_n(a_text.begin() + static_cast<std::ptrdiff_t>(at), a_word.size(), ' ');
        }
    }
    std::string FirstWord(const std::string& a_lowerName)
    {
        const auto sp = a_lowerName.find(' ');
        return sp == std::string::npos ? a_lowerName : a_lowerName.substr(0, sp);
    }

    // g_lock held (it reads the roster and the traders).
    void SetKnownNames()
    {
        std::vector<std::string> names;
        names.reserve(g_roster.size() + g_traders.size() + 1);
        for (const auto& m : g_roster) names.push_back(Util::Lower(m.name));
        for (const auto& t : g_traders) names.push_back(Util::Lower(t.name));
        names.push_back(Util::Lower(Util::PlayerName()));
        std::erase(names, std::string{});
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        std::string sig;
        for (const auto& n : names) sig += n + "\x1e";
        std::scoped_lock lock(g_namesMx);
        if (sig == g_namesSig) return;
        g_namesSig = std::move(sig);
        std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
        g_longerNames.clear();
        g_firstNames.clear();
        for (std::size_t i = 0; i < names.size(); ++i) {
            for (std::size_t j = 0; j < i && names[j].size() > names[i].size(); ++j) {   // only longer ones come before
                if (HasWord(names[j], names[i])) g_longerNames[names[i]].push_back(names[j]);
            }
            ++g_firstNames[FirstWord(names[i])];
        }
        g_knownNames = std::move(names);
    }

    bool Names(const std::string& a_lowerText, const std::string& a_name)
    {
        if (a_lowerText.empty() || a_name.empty()) return false;
        const auto key = Util::Lower(a_name);
        std::scoped_lock lock(g_namesMx);
        std::string text = a_lowerText;
        if (const auto it = g_longerNames.find(key); it != g_longerNames.end()) {
            for (const auto& longer : it->second) BlankWord(text, longer);   // "fathis indaryn" before "indaryn"
        }
        if (HasWord(text, key)) return true;
        const auto first = FirstWord(key);
        if (first == key || first.size() <= 3) return false;
        if (const auto it = g_firstNames.find(first); it != g_firstNames.end() && it->second > 1) return false;   // shared
        for (const auto& n : g_knownNames) BlankWord(text, n);   // the full names out, theirs included (it was not there)
        return HasWord(text, first);
    }

    void RebuildRoster()
    {
        const auto removed = NameSet("wcRemoved");
        const auto added = Config::Get("wcAdded");
        const bool courts = Flag("wcCourts"), factions = Flag("wcFactions"), legends = Flag("wcLegends"),
                   divines = Flag("wcDivines"), followers = Flag("wcFollowers"), met = Flag("wcMet"),
                   notables = Flag("wcNotables"), questGivers = Flag("wcQuestGivers");
        const auto localsValue = Config::Get("wcLocals");
        const int locals = localsValue.is_number() ? localsValue.get<int>() : 1;   // 0 none, 1 the player's hold, 2 everywhere
        const RE::FormID hold = PlayerHold();
        std::vector<Member> out;
        std::set<std::string> seen;
        bool changed = false;
        {
        std::scoped_lock lock(g_lock);
        // With NSFW on (adult talk), children are not in the channel at all (a child race, or Babette, who has one).
        const bool adultsOnly = Flag("wcNsfw");
        const auto child = [&](const Member& m) {
            RE::FormID base = m.base;
            if (!base) {
                if (const auto it = g_uniqueByName.find(Util::Lower(m.name)); it != g_uniqueByName.end()) base = it->second;
            }
            auto* npc = base ? RE::TESForm::LookupByID<RE::TESNPC>(base) : nullptr;
            return (npc && npc->race && npc->race->IsChildRace()) || Util::Lower(m.name) == "babette";
        };
        const auto take = [&](const Member& m) {
            const auto key = Util::Lower(m.name);
            if (m.name.empty() || seen.contains(key) || removed.contains(key) || g_dead.contains(key)) return;
            if (adultsOnly && child(m)) return;
            seen.insert(key);
            out.push_back(m);
        };
        if (followers) {
            for (const auto& m : g_followers) take(m);
        }
        if (added.is_array()) {
            for (const auto& a : added) {
                if (!a.is_string()) continue;
                Member m{ a.get<std::string>(), "", "added" };
                if (const auto it = g_uniqueByName.find(Util::Lower(m.name)); it != g_uniqueByName.end()) m.base = it->second;
                take(m);
            }
        }
        for (const auto& m : g_seeded) {
            if ((m.group == "court" && courts) || (m.group == "faction" && factions) || (m.group == "legend" && legends) ||
                (m.group == "divine" && divines) || (m.group == "notable" && notables)) {
                take(m);
            }
        }
        if (met) {
            for (const auto& m : g_met) take(m);
        }
        if (questGivers) {
            for (const auto& m : g_questGivers) take(m);
        }
        if (locals) {   // merchants, trainers and services: of the player's hold, or of all Skyrim
            static const std::unordered_set<std::string> kJobNames = { "barkeep", "bartender", "innkeeper", "merchant", "shopkeeper",
                "trader", "vendor", "blacksmith", "guard", "priest", "farmer", "miner", "servant", "beggar", "hunter", "courier", "cook" };
            for (const auto& [base, info] : g_vendorInfo) {
                if (locals == 1 && (!hold || info.hold != hold)) continue;
                if (kJobNames.contains(Util::Lower(info.name))) continue;   // a "Barkeep" from a mod is no one to chat as
                take(Member{ info.name, info.role, "local", base });
            }
        }
        g_roster = std::move(out);
        SetKnownNames();
        std::string sig;
        for (const auto& m : g_roster) sig += m.name + "\x1f" + m.role + "\x1e";
        sig += "\x1d";
        for (const auto& r : removed) sig += r + "\x1e";
        sig += "\x1d";
        for (const auto& d : g_dead) sig += d + "\x1e";
        changed = sig != g_rosterSig;
        g_rosterSig = std::move(sig);
        }
        if (changed) PushPageNow();
    }

    // Game thread: who travels with the player (followers) and the named people close by. A follower keeps the role
    // they are known by (Lydia: "housecarl of Whiterun") after "travels with <player>".
    void RefreshFollowers()
    {
        std::vector<Member> found;
        std::vector<std::pair<float, std::string>> closeBy;   // ("near" is a Windows macro)
        std::unordered_map<std::string, RE::FormID> refOf;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (auto* lists = RE::ProcessLists::GetSingleton(); lists && player) {
            const auto here = player->GetPosition();
            for (auto& handle : lists->highActorHandles) {
                auto actor = handle.get();
                if (!actor || actor.get() == player || actor->IsDead()) continue;
                const char* raw = actor->GetName();
                if (!raw || !*raw) continue;
                const auto name = Util::GameText(raw);
                auto* base = actor->GetActorBase();
                if (actor->IsPlayerTeammate()) {
                    found.push_back({ name, "travels with " + Util::PlayerName() + " as a follower", "follower", base ? base->GetFormID() : 0, actor->GetFormID() });
                    continue;
                }
                const float d = here.GetDistance(actor->GetPosition());
                if (d < 2500.0f && base && base->IsUnique()) {
                    closeBy.emplace_back(d, name);
                    refOf.emplace(name, actor->GetFormID());
                }
            }
        }
        std::sort(closeBy.begin(), closeBy.end());
        std::vector<std::string> nearby;
        for (const auto& [d, n] : closeBy) {
            if (nearby.size() >= 8) break;
            if (std::find(nearby.begin(), nearby.end(), n) == nearby.end()) nearby.push_back(n);
        }
        std::scoped_lock lock(g_lock);
        for (auto& f : found) {
            const auto key = Util::Lower(f.name);
            for (const auto& s : g_seeded) {
                if (Util::Lower(s.name) == key && !s.role.empty()) { f.role += "; " + s.role; break; }
            }
        }
        g_followers = std::move(found);
        g_nearbyRefs.clear();
        for (const auto& n : nearby) g_nearbyRefs.emplace_back(n, refOf[n]);
        {
            std::scoped_lock names(g_refNamesMx);
            g_refNames.clear();
            for (const auto& f : g_followers) if (f.ref) g_refNames[f.ref] = f.name;
            for (const auto& [n, ref] : g_nearbyRefs) if (ref) g_refNames[ref] = n;
        }
        g_nearby = std::move(nearby);
    }

    std::string GroupOf(const std::string& a_name)
    {
        const auto key = Util::Lower(a_name);
        std::scoped_lock lock(g_lock);
        for (const auto& m : g_roster) {
            if (Util::Lower(m.name) == key) return m.group;
        }
        return {};
    }

    // ---- posting ------------------------------------------------------------------------------------------------
    std::uint32_t g_nextPostId = 1;   // World posts' numbers, kept with the save
    // What each NPC wrote in World themselves, their last 50 posts (1.13.0): kept in the save, beyond the 80 lines of the
    // log, and given back to them in a talk (RecallText), so whoever posted a request knows it when asked about it.
    struct Archived
    {
        int day = 0;   // days passed
        std::string type, text;
    };
    std::unordered_map<std::string, std::deque<Archived>> g_own;   // lower-case name -> their posts, oldest first
    int GameDay();
    void Archive(const Line& a_line)   // g_lock held
    {
        if (a_line.who.empty() || a_line.player || !a_line.with.empty()) return;
        auto text = Readable(a_line);
        if (text.size() > 260) text = text.substr(0, 260) + "...";
        auto& own = g_own[Util::Lower(a_line.who)];
        own.push_back({ GameDay(), a_line.type.empty() ? std::string("chat") : a_line.type, std::move(text) });
        while (own.size() > 50) own.pop_front();
    }

    void Remember(const Line& a_line)
    {
        g_log.push_back(a_line);
        while (g_log.size() > 80) g_log.pop_front();
        g_burst.push_back(a_line);
        g_burstLast = Clock::now();
        Archive(a_line);
    }

    // The page's target for a World line: the chat type, then ":you" (the player's), ":divine" (a Prince or a Divine) or
    // ":ad" (an ad or request from the ads timer); "|id=" the post's number (for reactions), "|pic=" its picture and
    // "|cap=" the picture's caption ('%' and '|' written %25 and %7C), the message's text going beside the picture.
    std::string WorldTarget(const Line& a_line)
    {
        auto desc = a_line.pic.empty() ? std::string{} : PictureText(a_line.pic);   // shown when the pointer rests on it
        if (desc.size() > 400) desc = desc.substr(0, 400) + "...";
        std::string re;
        if (a_line.re) {
            auto text = a_line.reText;
            if (text.size() > 200) text = text.substr(0, 200) + "...";
            re = "|re=" + std::to_string(a_line.re) + "|rew=" + EncTarget(a_line.reWho) + "|ret=" + EncTarget(text) + "|rep=" + a_line.rePic;
        }
        return (a_line.type.empty() ? std::string("chat") : a_line.type) +
               (a_line.player ? ":you" : a_line.group == "divine" ? ":divine" : a_line.group == "ad" ? ":ad" : "") +
               (a_line.id ? "|id=" + std::to_string(a_line.id) : std::string{}) +
               (a_line.pic.empty() ? std::string{} : "|pic=" + a_line.pic + "|cap=" + EncTarget(a_line.cap) + "|pd=" + EncTarget(desc)) + re;   // "|cap=" even when empty
    }

    // The page's target for a whisper: "to" (yours), "from" (to you), or "npc:<name>" for one NPC whispering to
    // another (type "npc", shown faded, only with wcNpcWhispersBetween).
    std::string WhisperTarget(const Line& a_line)
    {
        if (a_line.type == "npc") return (a_line.group == "asked" ? "npcs:" : "npc:") + a_line.with;   // "npcs": asked for, always shown
        return std::string(a_line.player ? "to" : "from") + (a_line.group == "divine" ? ":divine" : "");
    }

    // The name a whisper line shows: the other person's for yours and those to you, the writer's between NPCs.
    const std::string& WhisperSpeaker(const Line& a_line) { return a_line.type == "npc" ? a_line.who : a_line.with; }

    Line* LineById(std::uint32_t a_id);   // g_lock held

    // g_lock held: a comment's context from the post it answers (still in the log), or none.
    void FillComment(Line& a_line)
    {
        if (!a_line.re || !a_line.reWho.empty() || !a_line.reText.empty()) return;
        const auto* target = LineById(a_line.re);
        if (!target || target->id == a_line.id) {
            a_line.re = 0;
            return;
        }
        a_line.reWho = target->player ? Util::PlayerName() : target->who;
        a_line.rePic = target->pic;
        if (!target->pic.empty()) {
            a_line.reText = PictureText(target->pic);
            if (!target->cap.empty()) a_line.reText += (a_line.reText.empty() ? "" : ", ") + std::string("captioned \"") + target->cap + "\"";
        } else {
            a_line.reText = target->text;
        }
    }

    void Post(const Line& a_line)
    {
        if (!a_line.with.empty()) {
            Chat::Add(Chat::kWhisper, WhisperSpeaker(a_line), a_line.text, WhisperTarget(a_line));
            std::scoped_lock lock(g_lock);
            g_whispers.push_back(a_line);
            while (g_whispers.size() > 60) g_whispers.pop_front();
            if (!a_line.player && a_line.type != "npc") g_lastWhisperFrom = a_line.with;
            return;
        }
        Line line = a_line;
        {
            std::scoped_lock lock(g_lock);
            if (!line.id && line.type != "system" && line.type != "hardcore") line.id = g_nextPostId++;   // a post people can react to
            FillComment(line);
        }
        // A picture without words: the page reads kNoCaption as none (an empty line would be dropped as nothing).
        Chat::Add(Chat::kWorld, line.who, line.text.empty() && !line.pic.empty() ? std::string(kNoCaption) : line.text, WorldTarget(line));
        std::scoped_lock lock(g_lock);
        Remember(line);
    }

    // "re #3 lol", "re#3:", "(re #3)", "↪ #3": a comment on line 3 of the log as the prompt numbers it, taken off the
    // front of the message. 0 for none.
    std::uint32_t TakeCommentRef(std::string& a_text)
    {
        std::size_t i = 0;
        const bool paren = !a_text.empty() && a_text[0] == '(';
        if (paren) ++i;
        if (a_text.compare(i, 3, "\u21AA") == 0) i += 3;
        else if (i + 1 < a_text.size() && (a_text[i] == 'r' || a_text[i] == 'R') && (a_text[i + 1] == 'e' || a_text[i + 1] == 'E')) i += 2;
        else return 0;
        while (i < a_text.size() && a_text[i] == ' ') ++i;
        if (i >= a_text.size() || a_text[i] != '#') return 0;
        ++i;
        std::uint32_t n = 0;
        const auto start = i;
        while (i < a_text.size() && std::isdigit(static_cast<unsigned char>(a_text[i])) && i - start < 9) n = n * 10 + static_cast<std::uint32_t>(a_text[i++] - '0');
        if (i == start) return 0;
        if (paren && i < a_text.size() && a_text[i] == ')') ++i;
        while (i < a_text.size() && (a_text[i] == ':' || a_text[i] == ',' || a_text[i] == ' ' || a_text[i] == '-')) ++i;
        if (i >= a_text.size()) return 0;   // nothing but the reference: keep it as written
        a_text = a_text.substr(i);
        return n;
    }

    // "Name: message" lines from the model; only names in the roster, never the player's. a_only (a whisper's
    // answer): only that person, in the channel or not.
    // a_writers: the turn's writers. A line written as "[Chat] Chat: ..." (the type where the name goes, four times in
    // one 1.12.0 turn) goes to the next of them who has not written yet.
    std::vector<Line> Parse(const std::string& a_text, int a_max, const std::string& a_only = {}, const std::vector<std::string>& a_writers = {})
    {
        std::vector<Line> out;
        std::vector<Member> roster;
        {
            std::scoped_lock lock(g_lock);
            roster = g_roster;
            for (const auto& t : g_traders) roster.push_back({ t.name, t.role, "trader" });   // who advertised may answer
        }
        const auto player = Util::Lower(Util::PlayerName());
        std::istringstream in(a_text);
        std::string raw;
        while (std::getline(in, raw) && static_cast<int>(out.size()) < a_max) {
            auto line = Util::Trim(raw);
            while (!line.empty() && (line.front() == '-' || line.front() == '*' || line.front() == '>')) line = Util::Trim(line.substr(1));
            if (line.size() > 1 && line.front() == '#' && std::isdigit(static_cast<unsigned char>(line[1]))) {   // "#12 " as the log is numbered
                std::size_t i = 1;
                while (i < line.size() && (std::isdigit(static_cast<unsigned char>(line[i])) || line[i] == '.' || line[i] == ':')) ++i;
                line = Util::Trim(line.substr(i));
            }
            auto type = TakeType(line);   // "[Trade] Name: message"
            const auto colon = line.find(':');
            if (colon == std::string::npos || colon == 0 || colon > 60) continue;
            auto who = Util::Trim(line.substr(0, colon));
            auto text = Util::Trim(line.substr(colon + 1));
            for (const char* strip : { "[World]", "[2. World]", "[1. General]" }) {
                if (who.starts_with(strip)) who = Util::Trim(who.substr(std::strlen(strip)));
            }
            std::erase(who, '*');   // **Name**: and **Name:** (markdown bold)
            who = Util::Trim(who);
            while (!text.empty() && text.front() == '*') text = Util::Trim(text.substr(1));
            if (who.size() > 2 && who.front() == '[' && who.back() == ']') who = Util::Trim(who.substr(1, who.size() - 2));
            if (const auto t = TakeType(text); !t.empty()) type = t;   // "Name: [Trade] message"
            if (type == "news") type = "chat";                         // only the Network posts news
            if (type.empty() || type == "chat") {
                if (const auto t = TypeFromText(text); !t.empty()) type = t;   // "[Chat] Vanik: WTS masterwork heavy armor"
            }
            if (text.size() > 1 && text.front() == '"' && text.back() == '"') text = Util::Trim(text.substr(1, text.size() - 2));
            if (who.empty() || text.empty() || Util::Lower(who) == player) continue;
            if (a_only.empty() && !a_writers.empty()) {
                static const std::set<std::string> kTypeWords = { "chat", "trade", "lfm", "lfg", "defense", "guild", "world", "general", "news" };
                if (kTypeWords.contains(Util::Lower(who))) {
                    std::string next;
                    for (const auto& w : a_writers) {
                        if (std::none_of(out.begin(), out.end(), [&](const Line& l) { return Util::Lower(l.who) == Util::Lower(w); })) {
                            next = w;
                            break;
                        }
                    }
                    if (next.empty()) continue;
                    logger::debug("World chat: a line without a name ('{}:') goes to {}", who, next);
                    who = next;
                }
            }
            const Member* match = nullptr;
            const auto key = Util::Lower(who);
            if (!a_only.empty()) {
                const auto only = Util::Lower(a_only);
                if (key != only && !key.starts_with(only + " ") && !only.starts_with(key + " ")) {
                    logger::debug("World chat: dropped a whisper answer from '{}', not {}", who, a_only);
                    continue;
                }
                std::string group;
                for (const auto& m : roster) {
                    if (Util::Lower(m.name) == only) group = m.group;
                }
                if (text.size() > 400) text = text.substr(0, 400);
                out.push_back({ a_only, text, false, group, "", type });
                continue;
            }
            for (const auto& m : roster) {
                if (Util::Lower(m.name) == key) { match = &m; break; }
            }
            if (!match) {   // "Jarl Balgruuf the Greater": the title as the page shows it, in front of the name
                for (const auto& m : roster) {
                    const auto title = TitleFor(m.name, m.role);
                    if (!title.empty() && key == Util::Lower(title + " " + m.name)) { match = &m; who = m.name; break; }
                }
            }
            if (!match) {
                for (const auto& m : roster) {
                    const auto mk = Util::Lower(m.name);
                    if (mk.starts_with(key + " ") || key.starts_with(mk + " ")) { match = &m; break; }
                }
            }
            if (!match) {
                logger::debug("World chat: dropped a line from '{}', who is not in the channel", who);
                continue;
            }
            if (text.size() > 400) text = text.substr(0, 400);
            Line parsed{ match->name, text, false, match->group, "", type };
            parsed.re = TakeCommentRef(parsed.text);   // "re #3 ...": a comment on the prompt's line #3 (mapped to its post later)
            out.push_back(std::move(parsed));
        }
        return out;
    }

    // A news turn's answer: one line of the Network's own gossip, "[News] text" (the tag and a "The Network:" in front
    // are taken off).
    std::vector<Line> ParseNews(const std::string& a_text)
    {
        std::istringstream in(a_text);
        std::string raw;
        while (std::getline(in, raw)) {
            auto line = Util::Trim(raw);
            while (!line.empty() && (line.front() == '-' || line.front() == '*' || line.front() == '>')) line = Util::Trim(line.substr(1));
            TakeType(line);
            for (const char* prefix : { "the network:", "network:", "[the network]", "news:", "breaking news:", "breaking:" }) {
                if (Util::Lower(line).starts_with(prefix)) line = Util::Trim(line.substr(std::strlen(prefix)));
            }
            while (!line.empty() && line.back() == '*') line.pop_back();
            if (line.size() > 1 && line.front() == '"' && line.back() == '"') line = Util::Trim(line.substr(1, line.size() - 2));
            if (line.size() < 12) continue;
            if (line.size() > 300) line = line.substr(0, 300);
            return { Line{ "", line, false, "", "", "news" } };
        }
        return {};
    }

    // ---- repeats ------------------------------------------------------------------------------------------------
    // Models in a long chat like to post an earlier message again, word for word or nearly. Such lines are dropped
    // before they are posted: the same text as any of the last 80 lines, or most of the same words as one (the same
    // speaker: 60%, anyone: 75%). Short lines ("lol", "gg") may come again from someone else, not from the same person
    // within their last few messages.
    std::vector<std::string> Words(const std::string& a_text)
    {
        std::vector<std::string> out;
        std::string word;
        const auto flush = [&]() {
            if (word.size() >= 2) out.push_back(word);
            word.clear();
        };
        for (const char c : a_text) {
            const auto u = static_cast<unsigned char>(c);
            if (u >= 0x80 || std::isalnum(u)) {
                word += static_cast<char>(u < 0x80 ? std::tolower(u) : u);
            } else {
                flush();
            }
        }
        flush();
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    float Overlap(const std::vector<std::string>& a_a, const std::vector<std::string>& a_b)
    {
        if (a_a.empty() || a_b.empty()) return 0.0f;
        std::vector<std::string> both;
        std::set_intersection(a_a.begin(), a_a.end(), a_b.begin(), a_b.end(), std::back_inserter(both));
        const auto fewer = std::min(a_a.size(), a_b.size());   // not "small": a macro in the Windows headers
        const auto more = std::max(a_a.size(), a_b.size());
        // of the shorter message, but a two-word line inside a long one is not a repeat
        return static_cast<float>(both.size()) / static_cast<float>(std::max(fewer, (more + 1) / 2));
    }

    std::string Loose(const std::string& a_text);

    // Caller holds g_lock. a_lines in order; each is also checked against the ones before it in the same answer.
    std::size_t DropRepeats(std::vector<Line>& a_lines, const std::deque<Line>& a_log, const std::vector<Line>& a_queued)
    {
        struct Seen
        {
            std::string who, loose;
            std::vector<std::string> words;
        };
        std::vector<Seen> seen;
        const auto add = [&](const Line& l) { seen.push_back({ Util::Lower(l.who), Loose(l.text), Words(l.text) }); };
        const auto start = a_log.size() > 80 ? a_log.size() - 80 : 0;
        for (std::size_t i = start; i < a_log.size(); ++i) add(a_log[i]);
        for (const auto& l : a_queued) add(l);
        std::size_t dropped = 0;
        std::vector<Line> kept;
        for (auto& l : a_lines) {
            const auto who = Util::Lower(l.who);
            const auto loose = Loose(l.text);
            const auto words = Words(l.text);
            bool repeat = loose.empty();
            int ownRecent = 0;
            for (auto it = seen.rbegin(); it != seen.rend() && !repeat; ++it) {
                const bool same = it->who == who;
                if (same) ++ownRecent;
                if (words.size() < 4) {   // a short line: only the same person's last few
                    repeat = same && ownRecent <= 4 && it->loose == loose;
                    continue;
                }
                if (it->loose == loose) repeat = true;
                else if (it->words.size() >= 4) repeat = Overlap(words, it->words) >= (same ? 0.6f : 0.75f);
            }
            if (repeat) {
                ++dropped;
                logger::debug("World chat: dropped a repeat from {}: {}", l.who, l.text.substr(0, 120));
                continue;
            }
            seen.push_back({ who, loose, words });
            kept.push_back(std::move(l));
        }
        a_lines = std::move(kept);
        return dropped;
    }

    // The name a message's "@Name" in front stands for, lowercase ("" when none): the longest of a_names after the @.
    std::string LeadMention(const std::string& a_text, const std::vector<std::string>& a_names)
    {
        if (a_text.size() < 2 || a_text.front() != '@') return {};
        const auto rest = Util::Lower(a_text.substr(1));
        std::string best;
        for (const auto& n : a_names) {
            const auto ln = Util::Lower(n);
            if (ln.size() > best.size() && rest.starts_with(ln) &&
                (rest.size() == ln.size() || !std::isalnum(static_cast<unsigned char>(rest[ln.size()])))) best = ln;
        }
        return best;
    }

    // Answers in a row that all start "@Balgruuf the Greater" (seen when the Dragonborn joked about him, and the
    // answers to the Dragonborn @'d the one joked about): only the first keeps it, and nobody @'s themselves. The
    // others lose the @Name in front. g_lock held.
    std::size_t TrimMentions(std::vector<Line>& a_lines, const std::deque<Line>& a_log, const std::vector<Line>& a_queued)
    {
        std::vector<std::string> names;
        names.reserve(g_roster.size() + 1);
        for (const auto& m : g_roster) names.push_back(m.name);
        names.push_back(Util::PlayerName());
        std::string prev;
        if (!a_queued.empty()) prev = LeadMention(a_queued.back().text, names);
        else if (!a_log.empty()) prev = LeadMention(a_log.back().text, names);
        std::size_t trimmed = 0;
        for (auto& l : a_lines) {
            const auto lead = LeadMention(l.text, names);
            if (!lead.empty() && (lead == prev || lead == Util::Lower(l.who))) {
                auto rest = l.text.substr(1 + lead.size());
                while (!rest.empty() && (rest.front() == ',' || rest.front() == ':' || rest.front() == '-' || rest.front() == ' ')) rest.erase(0, 1);
                if (!rest.empty()) {
                    logger::debug("World chat: took the repeated @ off {}'s message", l.who);
                    l.text = std::move(rest);
                    ++trimmed;
                    continue;
                }
            }
            prev = lead;
        }
        return trimmed;
    }

    // Lines that drag the player in for no reason. In a turn that is not an answer to the player (new topics, the talk
    // going on, a happening), a message may name or @ the player only when they wrote in World lately (one of the last
    // 12 posts is theirs) or took part in a happening people heard of (one of the last 4 names them); a follower, who
    // travels with them, always may. Otherwise the line goes: nobody far away knows where the player is or what they
    // are doing ("@Dragonborn be careful in Bleak Falls Barrow"). g_lock held.
    bool Names(const std::string& a_lowerText, const std::string& a_name);
    std::size_t DropSpotlight(std::vector<Line>& a_lines, const std::string& a_kind)
    {
        if (a_kind != "ambient" && a_kind != "followup" && a_kind != "event") return 0;
        for (std::size_t i = g_log.size() > 12 ? g_log.size() - 12 : 0; i < g_log.size(); ++i) {
            if (g_log[i].player) return 0;
        }
        for (const auto& l : g_posting) {
            if (l.line.player) return 0;
        }
        const auto player = Util::PlayerName();
        std::size_t seen = 0;
        for (auto it = g_events.rbegin(); it != g_events.rend() && seen < 4; ++it, ++seen) {
            if (Names(Util::Lower(*it), player)) return 0;
        }
        std::unordered_set<std::string> party;
        for (const auto& f : g_followers) party.insert(Util::Lower(f.name));
        const auto dropped = std::erase_if(a_lines, [&](const Line& l) {
            if (l.who.empty() || party.contains(Util::Lower(l.who))) return false;
            const auto low = Util::Lower(l.text);
            const bool about = Names(low, player) || Names(low, "dragonborn");
            if (about) logger::info("World chat: {}'s message left out: it brings you up for no reason", l.who);
            return about;
        });
        return dropped;
    }

    // Emojis at the end of a message: where the run of emojis (and Skyrim :codes:, spaces, joiners) at the end starts,
    // and how many emojis it holds; {text.size(), 0} when it ends in words.
    struct Tail
    {
        std::size_t at = 0;
        int count = 0;
        bool mixed = false;              // two or more different emojis
        std::size_t firstEnd = 0;        // where the first emoji of the run ends
    };
    bool EmojiPoint(std::uint32_t a_cp)
    {
        return (a_cp >= 0x1F000 && a_cp <= 0x1FAFF) || (a_cp >= 0x2600 && a_cp <= 0x27BF) || (a_cp >= 0x2300 && a_cp <= 0x23FF) ||
               (a_cp >= 0x2B00 && a_cp <= 0x2BFF) || a_cp == 0x2122 || a_cp == 0x2139 || a_cp == 0x203C || a_cp == 0x2049;
    }
    Tail EmojiTail(const std::string& a_text)
    {
        // Split into code points with their byte offsets.
        std::vector<std::pair<std::size_t, std::uint32_t>> cps;
        for (std::size_t i = 0; i < a_text.size();) {
            const auto c = static_cast<unsigned char>(a_text[i]);
            const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
            std::uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
            for (int k = 1; k < n && i + k < a_text.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(a_text[i + k]) & 0x3F);
            cps.emplace_back(i, cp);
            i += n;
        }
        Tail t{ a_text.size(), 0, false, a_text.size() };
        std::vector<std::string> seen;   // the emojis of the run, from the end
        std::size_t j = cps.size();
        while (j > 0) {
            const auto cp = cps[j - 1].second;
            if (cp == ' ' || cp == 0xFE0F || cp == 0x200D || cp == 0x20E3 || (cp >= 0x1F3FB && cp <= 0x1F3FF)) { --j; continue; }
            if (cp == ':') {   // a Skyrim emoji, :code:
                std::size_t k = j - 1;
                while (k > 0 && (std::isalnum(static_cast<int>(cps[k - 1].second < 0x80 ? cps[k - 1].second : 0)) || cps[k - 1].second == '_')) --k;
                if (k > 0 && k < j - 1 && cps[k - 1].second == ':') {
                    seen.push_back(a_text.substr(cps[k - 1].first, cps[j - 1].first + 1 - cps[k - 1].first));
                    t.firstEnd = cps[j - 1].first + 1;
                    j = k - 1;
                    t.at = cps[j].first;
                    continue;
                }
                break;
            }
            if (!EmojiPoint(cp)) break;
            const auto end = j < cps.size() ? cps[j].first : a_text.size();
            seen.push_back(a_text.substr(cps[j - 1].first, end - cps[j - 1].first));
            t.firstEnd = end;
            --j;
            t.at = cps[j].first;
        }
        if (seen.empty()) return { a_text.size(), 0, false, a_text.size() };
        t.count = static_cast<int>(seen.size());
        for (const auto& e : seen) {
            if (e != seen.front()) t.mixed = true;
        }
        return t;
    }

    constexpr int kGlyphTier = 3;   // Resonant: the glyphs wake
    // Flare emojis: Dwemer glyphs only a Resonant or Aetherium flare carries (the page draws them; others lose them).
    constexpr const char* kFlareEmojis[] = { "aetherium", "resonator", "cog", "tonal", "centurion", "lexicon", "aetherflame",
        "blackreach", "glyph", "flaregem" };
    constexpr const char* kFlareMeanings[] = { "an Aetherium shard: pride, triumph", "a resonator: listen up, broadcasting",
        "a Dwemer cog: work, cleverness", "a tonal wave: loud, it rings out", "a Dwemer centurion: unstoppable, power",
        "a Dwemer lexicon: knowledge, a secret", "Aetherium fire: rage or glory", "a Blackreach mushroom glow: eerie, deep",
        "a Dwemer glyph: mystery, a sign", "a flaring gem: shine, showing off" };
    // ---- Where emojis go --------------------------------------------------------------------------------------------
    // Models hang one or two emojis on the end of most messages however they are asked. People use one in a minority of
    // messages, where the feeling or the thing is: before a reaction, right after the word it stresses, now and then at
    // the end of a punchline. So the model's emojis are only taken as a hint of which emoji and where the feeling is,
    // and placed here.
    struct Emo
    {
        std::size_t at = 0, end = 0;   // bytes
        std::string text;
    };
    // Every emoji in a text (with its joiners, variation selectors and skin tones), and :codes: of the box's drawings.
    std::vector<Emo> FindEmojis(const std::string& a_text)
    {
        std::vector<std::pair<std::size_t, std::uint32_t>> cps;
        for (std::size_t i = 0; i < a_text.size();) {
            const auto c = static_cast<unsigned char>(a_text[i]);
            const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
            std::uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
            for (int k = 1; k < n && i + k < a_text.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(a_text[i + k]) & 0x3F);
            cps.emplace_back(i, cp);
            i += n;
        }
        const auto offset = [&](std::size_t k) { return k < cps.size() ? cps[k].first : a_text.size(); };
        const auto modifier = [](std::uint32_t cp) { return cp == 0xFE0F || cp == 0x20E3 || (cp >= 0x1F3FB && cp <= 0x1F3FF); };
        std::vector<Emo> out;
        for (std::size_t k = 0; k < cps.size();) {
            const auto cp = cps[k].second;
            if (cp == ':') {   // :code: of a Skyrim emoji or a flare glyph
                std::size_t e = k + 1;
                while (e < cps.size() && e - k <= 21 && cps[e].second < 0x80 && (std::isalpha(static_cast<int>(cps[e].second)) || cps[e].second == '_' || cps[e].second == '-')) ++e;
                if (e < cps.size() && cps[e].second == ':' && e - k >= 4) {
                    auto code = Util::Lower(a_text.substr(offset(k + 1), offset(e) - offset(k + 1)));
                    std::erase_if(code, [](char c) { return c == '_' || c == '-'; });
                    bool known = false;
                    for (const auto& [c, meaning] : kSkyrimEmojis) known = known || code == c;
                    for (const char* c : kFlareEmojis) known = known || code == c;
                    if (known) {
                        out.push_back({ offset(k), offset(e + 1), a_text.substr(offset(k), offset(e + 1) - offset(k)) });
                        k = e + 1;
                        continue;
                    }
                }
                ++k;
                continue;
            }
            if (!EmojiPoint(cp) || (cp >= 0x2300 && cp <= 0x23FF && cp != 0x231B && cp != 0x23F3)) { ++k; continue; }
            std::size_t e = k + 1;
            while (e < cps.size()) {
                if (modifier(cps[e].second)) { ++e; continue; }
                if (cps[e].second == 0x200D && e + 1 < cps.size()) { e += 2; continue; }
                break;
            }
            out.push_back({ offset(k), offset(e), a_text.substr(offset(k), offset(e) - offset(k)) });
            k = e;
        }
        return out;
    }
    std::string StripEmojis(std::string a_text)
    {
        const auto emos = FindEmojis(a_text);
        for (auto it = emos.rbegin(); it != emos.rend(); ++it) a_text.erase(it->at, it->end - it->at);
        return a_text;
    }
    std::vector<std::string> Words(const char* a_list)
    {
        std::vector<std::string> out;
        std::string cur;
        for (const char* c = a_list; *c; ++c) {
            if (*c == ' ') { if (!cur.empty()) out.push_back(std::move(cur)); cur.clear(); }
            else cur += *c;
        }
        if (!cur.empty()) out.push_back(std::move(cur));
        return out;
    }
    std::string Squeeze(std::string a_text)   // no double spaces, none before , . ! ?
    {
        std::string out;
        for (std::size_t i = 0; i < a_text.size(); ++i) {
            const char c = a_text[i];
            if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
            if ((c == ',' || c == '.' || c == '!' || c == '?') && !out.empty() && out.back() == ' ') out.pop_back();
            out += c;
        }
        return Util::Trim(out);
    }

    // What an emoji stands for, to put it beside the word: the words start with these (lower case).
    struct EmojiWords
    {
        const char* emojis;   // space separated
        const char* words;    // space separated word starts
    };
    constexpr EmojiWords kEmojiWords[] = {
        { "\xF0\x9F\x92\xB0 :septim: \xF0\x9F\xAA\x99", "gold coin septim price premium fee reward money purse" },
        { "\xF0\x9F\x9B\xA1\xEF\xB8\x8F \xF0\x9F\x9B\xA1", "shield block armor armour guard" },
        { "\xE2\x9A\x94\xEF\xB8\x8F \xE2\x9A\x94 \xF0\x9F\x97\xA1\xEF\xB8\x8F \xF0\x9F\x97\xA1 :sword:", "steel sword blade war battle duel dagger axe" },
        { "\xF0\x9F\x94\xA5", "fire forge flame fury" },
        { "\xE2\x9D\x84\xEF\xB8\x8F \xE2\x9D\x84", "cold snow frost winter ice" },
        { "\xF0\x9F\x8D\xBA \xF0\x9F\x8D\xBB :mead:", "drink mead ale beer tavern inn round" },
        { "\xF0\x9F\x8D\xB7", "wine vintage bloodwine drink" },
        { "\xF0\x9F\x94\xAE \xE2\x9C\xA8", "enchant magic spell conjur mage arcane residue rune" },
        { "\xF0\x9F\x8C\x91 \xF0\x9F\x8C\x99", "shadow dark night moon" },
        { "\xF0\x9F\x92\x80 \xE2\x98\xA0\xEF\xB8\x8F", "dead death skeever corpse grave doom" },
        { "\xF0\x9F\x8E\xB5 \xF0\x9F\x8E\xB6 :lute:", "lute song music bard" },
        { "\xF0\x9F\x93\x9C :elderscroll:", "scroll treaty letter history book ink" },
        { "\xF0\x9F\x8F\x94\xEF\xB8\x8F \xF0\x9F\x8F\x94 \xE2\x9B\xB0\xEF\xB8\x8F", "mountain stone peak reach rock" },
        { "\xF0\x9F\x92\x8E", "ebony gem jewel diamond ruby sapphire rare" },
        { "\xE2\x9A\x92\xEF\xB8\x8F \xE2\x9A\x92 \xF0\x9F\x94\xA8", "smith hammer whetstone anvil forge" },
        { "\xF0\x9F\x90\x89 :dragon:", "dragon" },
        { "\xF0\x9F\xA7\x80 :cheese:", "cheese" },
        { ":sweetroll:", "sweetroll" },
        { ":skooma:", "skooma moon sugar" },
        { "\xF0\x9F\x90\xBA :wolf:", "wolf wolves werewolf" },
        { "\xF0\x9F\x91\x91 :crown:", "jarl king queen throne crown high king" },
        { "\xF0\x9F\x8C\xBE", "farm wheat crop harvest field" },
        { "\xF0\x9F\xAA\xB5", "wood lumber log timber" },
        { "\xF0\x9F\xA7\xAA :potion:", "potion vial alchem brew" },
        { "\xF0\x9F\x90\x8E", "horse carriage" },
        { ":nordhelm:", "nord skyrim" },
        { ":dwemer: :cog:", "dwemer dwarven machine" },
        { ":soulgem:", "soul gem soulgem" },
        { "\xF0\x9F\xA4\x9D", "deal bargain" },
    };
    // A face or a gesture: a reaction, which goes before what it reacts to or after the sentence it is about.
    bool Reaction(const std::string& a_emoji)
    {
        static const std::set<std::string> kFaces = {
            "\xF0\x9F\x98\x82", "\xF0\x9F\xA4\xA3", "\xF0\x9F\x98\xAD", "\xF0\x9F\x99\x84", "\xF0\x9F\x98\xA4", "\xF0\x9F\xA4\x94",
            "\xF0\x9F\x98\xB3", "\xF0\x9F\xA5\xBA", "\xF0\x9F\x98\x88", "\xF0\x9F\xA4\xA1", "\xF0\x9F\x98\x8E", "\xF0\x9F\x98\x8F",
            "\xF0\x9F\x98\x92", "\xF0\x9F\x98\x85", "\xF0\x9F\x98\xAC", "\xF0\x9F\xAB\xA1", "\xF0\x9F\x91\x80", "\xF0\x9F\x99\x8F",
            "\xF0\x9F\x91\x8D", "\xF0\x9F\x91\x8E", "\xF0\x9F\x91\x8F", "\xF0\x9F\x92\xAF", "\xF0\x9F\x98\xA1", "\xF0\x9F\x98\xA0",
            "\xF0\x9F\xA4\xAC", "\xF0\x9F\x98\xB1", "\xF0\x9F\x98\xA2", "\xF0\x9F\x98\x8A", "\xF0\x9F\x98\x89", "\xF0\x9F\x98\x8D",
            "\xF0\x9F\x92\xAA", "\xF0\x9F\x92\x94", "\xE2\x9D\xA4\xEF\xB8\x8F", "\xF0\x9F\xA4\xB7", "\xF0\x9F\xA4\xA6", "\xF0\x9F\x99\x83",
            "\xF0\x9F\x98\x90", "\xF0\x9F\x98\x91", "\xF0\x9F\xA5\xB1", "\xF0\x9F\x98\xB4", "\xF0\x9F\xA4\xAE", "\xF0\x9F\xA4\xA2" };
        std::string base = a_emoji;
        for (const std::string_view mark : { std::string_view("\xEF\xB8\x8F") }) {
            if (base.size() > mark.size() && std::string_view(base).ends_with(mark) && !kFaces.contains(base)) base.resize(base.size() - mark.size());
        }
        return kFaces.contains(base) || kFaces.contains(a_emoji);
    }
    // Where the word the emoji stands for ends, if the message has it and it is not already its last word.
    std::optional<std::size_t> WordFor(const std::string& a_emoji, const std::string& a_words)
    {
        const auto low = Util::Lower(a_words);
        for (const auto& ew : kEmojiWords) {
            bool mine = false;
            for (const auto& e : Words(ew.emojis)) mine = mine || e == a_emoji;
            if (!mine) continue;
            std::optional<std::size_t> best, bestStart;
            for (const auto& w : Words(ew.words)) {
                for (auto at = low.find(w); at != std::string::npos; at = low.find(w, at + 1)) {
                    if (at > 0 && (std::isalnum(static_cast<unsigned char>(low[at - 1])) || low[at - 1] == '@' || low[at - 1] == '#')) continue;
                    auto end = at + w.size();
                    while (end < low.size() && (std::isalnum(static_cast<unsigned char>(low[end])) || low[end] == '\'' || low[end] == '-')) ++end;
                    if (!bestStart || at < *bestStart) { bestStart = at; best = end; }   // the first time it comes up
                    break;
                }
            }
            if (!best) return std::nullopt;
            auto rest = low.substr(*best);
            std::erase_if(rest, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); });
            if (rest.empty()) return std::nullopt;   // already the last word: the end is beside it
            return best;
        }
        return std::nullopt;
    }
    std::size_t AfterMentions(const std::string& a_text)   // past the leading "@Name " (names can have spaces)
    {
        if (!a_text.starts_with("@")) return 0;
        const auto low = Util::Lower(a_text);
        std::size_t best = 0;
        for (const auto& m : g_roster) {
            const auto n = "@" + Util::Lower(m.name);
            if (n.size() > best && low.starts_with(n) && (low.size() == n.size() || !std::isalnum(static_cast<unsigned char>(low[n.size()])))) best = n.size();
        }
        if (const auto me = "@" + Util::Lower(Util::PlayerName());
            me.size() > best && low.starts_with(me) && (low.size() == me.size() || !std::isalnum(static_cast<unsigned char>(low[me.size()]))))
            best = me.size();
        if (!best) return 0;   // a name the channel does not know: before the @, not inside the name
        while (best < a_text.size() && (a_text[best] == ',' || a_text[best] == ':')) ++best;
        return best;
    }
    std::string InsertAt(const std::string& a_text, std::size_t a_at, const std::string& a_emoji)
    {
        return Squeeze(a_text.substr(0, a_at) + " " + a_emoji + " " + a_text.substr(a_at));
    }

    // g_lock held. About one message in three of a turn keeps one emoji (or three of the same for a big moment, once
    // a turn); a model's run of emojis is cut to its first. Placed by what it is: beside the word it stands for, a
    // reaction before the message or after its first sentence, and at the end only now and then and never at the end
    // of two posts in a row. Short messages ("bring :sweetroll:", "lmao 💀") keep theirs where it is.
    void PlaceEmojis(std::vector<Line>& a_lines, const std::deque<Line>& a_log, const std::vector<Line>& a_queued)
    {
        const Line* last = !a_queued.empty() ? &a_queued.back() : !a_log.empty() ? &a_log.back() : nullptr;
        bool prevEnds = last && EmojiTail(last->text).count > 0;
        // Which lines keep one: those whose emoji is inside the text or that are short, then the rest at random.
        struct Cand { std::size_t i; int priority; };
        std::vector<Cand> cands;
        std::size_t talk = 0;
        for (std::size_t i = 0; i < a_lines.size(); ++i) {
            auto& l = a_lines[i];
            if (l.type == "news" || l.type == "system" || l.type == "hardcore") {   // the Network writes plainly
                l.text = Squeeze(StripEmojis(l.text));
                continue;
            }
            ++talk;
            const auto emos = FindEmojis(l.text);
            if (emos.empty()) continue;
            const auto t = EmojiTail(l.text);
            const auto words = std::count(l.text.begin(), l.text.end(), ' ');
            const bool inside = static_cast<int>(emos.size()) > t.count;
            cands.push_back({ i, (words < 4 ? 2 : 0) + (inside ? 1 : 0) });
        }
        static std::mt19937 rng{ std::random_device{}() };
        std::shuffle(cands.begin(), cands.end(), rng);
        std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.priority > b.priority; });
        const auto budget = static_cast<std::size_t>(static_cast<float>(talk) * 0.34f + Rand(0.0f, 1.0f));
        std::set<std::size_t> keep;
        for (std::size_t k = 0; k < cands.size() && keep.size() < budget; ++k) keep.insert(cands[k].i);
        bool bigMoment = false;
        for (std::size_t i = 0; i < a_lines.size(); ++i) {
            auto& l = a_lines[i];
            if (l.type == "news" || l.type == "system" || l.type == "hardcore") continue;
            auto emos = FindEmojis(l.text);
            if (emos.empty() || !keep.contains(i)) {
                if (!emos.empty()) l.text = Squeeze(StripEmojis(l.text));
                prevEnds = false;
                continue;
            }
            // One emoji: the first the model wrote (three of the same stay, once a turn, for a laugh in a short message).
            const auto first = emos.front().text;
            const bool same = std::all_of(emos.begin(), emos.end(), [&](const Emo& e) { return e.text == first; });
            const auto words = static_cast<int>(std::count(l.text.begin(), l.text.end(), ' '));
            const bool triple = same && emos.size() >= 2 && words <= 8 && !bigMoment && Reaction(first);
            const auto plain = Squeeze(StripEmojis(l.text));
            const auto emoji = triple ? first + first + first : first;
            if (triple) bigMoment = true;
            const auto plainWords = std::count(plain.begin(), plain.end(), ' ') + (plain.empty() ? 0 : 1);
            const auto tailAt = EmojiTail(l.text).at;
            if (plainWords <= 3 || emos.front().end < tailAt) {
                // A short message (the emoji is the point), or one the model put inside the text, beside something:
                // it stays where it is, the others go.
                l.text = Squeeze(l.text.substr(0, emos.front().at) + " " + emoji + " " + StripEmojis(l.text.substr(emos.front().end)));
                prevEnds = EmojiTail(l.text).count > 0;
                continue;
            }
            // A tail: beside the word it stands for, else a reaction before the message or after its first sentence,
            // else at the end (now and then, never twice in a row), else before the message.
            if (const auto at = WordFor(first, plain); at) {
                // At the end of the sentence that names it ("WTS Block training 🛡️ 500 gold."), right after the word
                // when punctuation follows it ("keep your gold 💰, I'll..."); the last sentence's end only if the
                // last post did not end with one.
                std::size_t k = *at;
                if (k < plain.size() && std::string_view(",.!?;:").find(plain[k]) != std::string_view::npos) {
                    l.text = InsertAt(plain, k, emoji);
                    if (k + 1 < plain.size() && plain[k] == '.' && plain[k + 1] == ' ') l.text = Squeeze(plain.substr(0, k) + " " + emoji + plain.substr(k + 1));
                    prevEnds = false;
                    continue;
                }
                std::size_t end = std::string::npos;
                for (std::size_t q = k; q + 1 < plain.size(); ++q) {
                    if ((plain[q] == '.' || plain[q] == '!' || plain[q] == '?') && plain[q + 1] == ' ') { end = q; break; }
                }
                const auto wordsAfter = std::count(plain.begin() + static_cast<std::ptrdiff_t>(k), plain.end(), ' ');
                if (end != std::string::npos) {   // "...training 🛡️ 500 gold" (the stop gives way), "...cheap! 💰 Next"
                    l.text = plain[end] == '.' ? Squeeze(plain.substr(0, end) + " " + emoji + plain.substr(end + 1)) : InsertAt(plain, end + 1, emoji);
                    prevEnds = false;
                } else if (!prevEnds && wordsAfter <= 3) {   // the word is near the end anyway
                    l.text = Squeeze(plain + " " + emoji);
                    prevEnds = true;
                } else {   // "I'll pay a premium 💰 for ebony in this condition."
                    l.text = InsertAt(plain, k, emoji);
                    prevEnds = false;
                }
                continue;
            }
            const auto lead = AfterMentions(plain);
            std::size_t sentence = std::string::npos;
            for (std::size_t k = lead; k + 2 < plain.size(); ++k) {
                if ((plain[k] == '.' || plain[k] == '!' || plain[k] == '?') && plain[k + 1] == ' ') { sentence = k + 1; break; }
            }
            if (!Reaction(first)) {   // a thing the message never names: decoration, so none
                l.text = plain;
                prevEnds = false;
                continue;
            }
            const float roll = Rand(0.0f, 1.0f);
            if (roll < 0.45f) {
                l.text = lead ? InsertAt(plain, lead, emoji) : Squeeze(emoji + " " + plain);
                prevEnds = false;
            } else if (sentence != std::string::npos && roll < 0.75f) {
                // after the sentence it reacts to: "keep your apron on 🙄 You're scaring..." / "...on! 😂 You're..."
                l.text = plain[sentence - 1] == '.' ? Squeeze(plain.substr(0, sentence - 1) + " " + emoji + plain.substr(sentence))
                                                    : InsertAt(plain, sentence, emoji);
                prevEnds = false;
            } else if (!prevEnds) {   // the end of the punchline
                l.text = Squeeze(plain + " " + emoji);
                prevEnds = true;
            } else {
                l.text = lead ? InsertAt(plain, lead, emoji) : Squeeze(emoji + " " + plain);
                prevEnds = false;
            }
        }
    }

    // ---- Flare: standing and renown ------------------------------------------------------------------------------
    bool Names(const std::string& a_lowerText, const std::string& a_name);
    std::unordered_map<std::string, std::string> g_badgeOf;   // lower-case name -> badge id ("" none), found once
    std::vector<std::string> g_playerBadges;                  // the player's, refreshed from the clock
    std::string BadgeFor(const Member& a_m)   // g_lock held
    {
        const auto key = Util::Lower(a_m.name);
        if (const auto it = g_badgeOf.find(key); it != g_badgeOf.end()) return it->second;
        auto b = Flare::BadgeOf(a_m.name, a_m.role, a_m.group, a_m.base);
        g_badgeOf.emplace(key, b);
        return b;
    }

    // Standing: the tier a person starts at before any renown, by lore for gods, Princes, demigods and legends, else by
    // station: an emperor or king 7, a jarl 5 (Crowned), a general 5, a guild's or order's head 4, a court's steward,
    // housecarl, wizard or thane 3, the legends 5, guild members 2, notable townsfolk 1. g_lock held.
    int BaseTierOf(const Member& a_m)
    {
        if (const int lore = Flare::LoreTier(a_m.name); lore >= 0) return lore;
        if (a_m.group == "divine") return 9;
        const auto title = TitleFor(a_m.name, a_m.role);
        if (title == "King" || title == "Queen" || title == "Emperor" || title == "High King" || title == "High Queen") return 7;
        if (title == "Jarl") return 5;
        if (a_m.name.starts_with("General ")) return 5;
        if (title == "Steward" || title == "Housecarl" || title == "Court Wizard" || title == "Thane") return 3;
        if (!title.empty() || a_m.name.starts_with("Legate ")) return 4;
        if (a_m.group == "legend") return 5;
        if (a_m.group == "court") return 3;
        if (a_m.group == "faction") return 2;
        if (a_m.group == "notable") return 1;
        return 0;
    }
    int StandingOf(const Member& a_m) { return Flare::StandingFor(BaseTierOf(a_m)); }
    // A member's tier now: gods keep theirs; mortals climb from their standing by renown, up to Mythic.
    int TierOfMember(const Member& a_m)
    {
        const int base = BaseTierOf(a_m);
        if (a_m.group == "divine" || base > Flare::kMortalCap) return base;
        return std::max(base, std::min(Flare::Tier(Flare::Renown(a_m.name) + Flare::StandingFor(base)), Flare::kMortalCap));
    }
    // The player's standing: what their level has made of them (level 10 Kindled, 25 Burnished, 50 Resonant); the rest
    // comes as it does for anyone, from reactions, hype and deeds, so the player climbs no faster than the NPCs.
    int PlayerStanding()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        return player ? static_cast<int>(player->GetLevel()) * 2 : 0;
    }
    int PlayerTier() { return std::min(Flare::Tier(Flare::Renown("") + PlayerStanding()), Flare::kMortalCap); }
    const Member* MemberOf(const std::string& a_name)   // g_lock held
    {
        const auto key = Util::Lower(a_name);
        for (const auto& m : g_roster) {
            if (Util::Lower(m.name) == key) return &m;
        }
        return nullptr;
    }
    int FlareTierOf(const std::string& a_name)   // g_lock held; "" or the player's name = the player
    {
        if (a_name.empty() || Util::Lower(a_name) == Util::Lower(Util::PlayerName())) return PlayerTier();
        const auto* m = MemberOf(a_name);
        return m ? TierOfMember(*m) : std::min(Flare::Tier(Flare::Renown(a_name)), Flare::kMortalCap);   // a trader: renown alone
    }

    void AddEvent(std::string a_text);
    // ---- Reactions, hype and renown -------------------------------------------------------------------------------
    // Renown no longer comes from posting: it comes from what others make of a post. A like (resonance) is +1 for its
    // writer, a dislike (dissonance) -1, a boost its hype / 10. News of a deed credits whom it is about.
    int GameDay()
    {
        auto* cal = RE::Calendar::GetSingleton();
        return cal ? static_cast<int>(cal->GetDaysPassed()) : 0;
    }
    Line* LineById(std::uint32_t a_id)   // g_lock held
    {
        if (!a_id) return nullptr;
        for (auto& l : g_log) {
            if (l.id == a_id) return &l;
        }
        return nullptr;
    }
    // Renown to one person: the player (""), a member at their standing, a god never (theirs is fixed), anyone else
    // (a trader) by name. g_lock held.
    void GiveRenown(const std::string& a_name, int a_points)
    {
        if (!Flag("wcFlare") || a_points == 0) return;
        if (a_name.empty() || Util::Lower(a_name) == Util::Lower(Util::PlayerName())) {
            Flare::AddRenown("", a_points, PlayerStanding());
            return;
        }
        if (const auto* m = MemberOf(a_name)) {
            if (m->group != "divine" && BaseTierOf(*m) <= Flare::kMortalCap) Flare::AddRenown(m->name, a_points, StandingOf(*m));
            return;
        }
        Flare::AddRenown(a_name, a_points, 0);
    }
    // Whom a post's reactions go to: the player (""), whom news is about, or the writer.
    std::vector<std::string> Recipients(const Line& a_line)
    {
        if (a_line.player) return { "" };
        if (!a_line.subjects.empty()) {
            std::vector<std::string> out;
            for (const auto& s : a_line.subjects) out.push_back(Util::Lower(s) == Util::Lower(Util::PlayerName()) ? std::string{} : s);
            return out;
        }
        if (!a_line.who.empty()) return { a_line.who };
        return {};
    }
    void NoteReceived(const Line& a_line, int a_likes, int a_dislikes, int a_hype)
    {
        const int day = GameDay();
        for (const auto& r : Recipients(a_line)) Flare::NoteReceived(r, a_likes, a_dislikes, a_hype, day);
    }
    void Credit(const Line& a_line, int a_points)   // g_lock held
    {
        if (a_line.player) GiveRenown("", a_points);
        else if (!a_line.subjects.empty()) {
            for (const auto& s : a_line.subjects) GiveRenown(s, a_points);
        } else if (!a_line.who.empty()) GiveRenown(a_line.who, a_points);
    }
    // Whether the post is a_name's own (or about them): nobody reacts to that. "" = the player.
    bool OwnPost(const Line& a_line, const std::string& a_name)
    {
        const auto key = Util::Lower(a_name.empty() ? Util::PlayerName() : a_name);
        if (a_name.empty() && a_line.player) return true;
        if (!a_line.player && !a_line.who.empty() && Util::Lower(a_line.who) == key) return true;
        for (const auto& s : a_line.subjects) {
            if (Util::Lower(s) == key) return true;
        }
        return false;
    }
    const Line::React* ReactOf(const Line& a_line, const std::string& a_name)
    {
        const auto key = Util::Lower(a_name);
        for (const auto& r : a_line.reacts) {
            if (Util::Lower(r.name) == key) return &r;
        }
        return nullptr;
    }
    int ReactionOf(const Line& a_line, const std::string& a_name)
    {
        const auto* r = ReactOf(a_line, a_name);
        return r ? r->value : 0;
    }
    // a_name's reaction on a post: a_emoji (its value from kReactEmojis), or "" to take theirs back; the writer's
    // renown follows the value. g_lock held.
    bool SetReaction(Line& a_line, const std::string& a_name, const std::string& a_emoji)
    {
        const auto* had = ReactOf(a_line, a_name);
        const int old = had ? had->value : 0;
        if ((had ? had->emoji : std::string{}) == a_emoji) return false;
        const int value = a_emoji.empty() ? 0 : EmojiValue(a_emoji).value_or(0);
        const auto key = Util::Lower(a_name);
        std::erase_if(a_line.reacts, [&](const Line::React& r) { return Util::Lower(r.name) == key; });
        if (old > 0) --a_line.likes;
        else if (old < 0) --a_line.dislikes;
        if (!a_emoji.empty()) {
            a_line.reacts.push_back({ a_name, value, a_emoji });
            if (value > 0) ++a_line.likes;
            else if (value < 0) ++a_line.dislikes;
        }
        NoteReceived(a_line, (value > 0) - (old > 0), (value < 0) - (old < 0), 0);
        Credit(a_line, value - old);
        return true;
    }
    // a_name spends a boost of a_kind from today's hype on the post. g_lock held.
    bool BoostPost(Line& a_line, const std::string& a_name, int a_tier, int a_kind)
    {
        a_kind = std::clamp(a_kind, 0, Flare::BoostCount() - 1);
        const int cost = Flare::BoostCost(a_kind);
        if (!Flare::SpendHype(a_name, a_tier, GameDay(), cost)) return false;
        ++a_line.boosts[a_kind];
        a_line.boostedBy.emplace_back(a_name, a_kind);
        NoteReceived(a_line, 0, 0, cost);
        Credit(a_line, cost / 10);
        return true;
    }
    json HypeState()   // the player's; g_lock held
    {
        const int tier = PlayerTier();
        return { { "left", Flare::HypeLeft("", tier, GameDay()) }, { "daily", Flare::HypeDaily(tier) } };
    }
    json BoostCatalog()
    {
        json out = json::array();
        for (int k = 0; k < Flare::BoostCount(); ++k) out.push_back({ { "id", Flare::BoostId(k) }, { "name", Flare::BoostName(k) }, { "cost", Flare::BoostCost(k) } });
        return out;
    }
    // The player's panel and card: flare and its effect, renown and standing, the next tier, badges, hype left, what
    // their posts received (today and in all) and their avatar. g_lock held.
    json YouState()
    {
        json you = { { "flare", 0 }, { "badges", json::array() } };
        const int tier = PlayerTier(), renown = Flare::Renown(""), standing = PlayerStanding();
        if (Flag("wcFlare")) {
            you["flare"] = tier;
            const int count = static_cast<int>(std::max<std::size_t>(1, Flare::FxNames(tier).size()));
            you["fx"] = std::clamp(static_cast<int>(Num("wcFlareFx")) - 1, 0, count - 1);
        }
        for (const auto& b : g_playerBadges) you["badges"].push_back(b);
        you["hype"] = HypeState();
        you["renown"] = renown;
        you["score"] = renown + standing;
        you["next"] = Flare::NextNeed(renown + standing);
        you["from"] = tier ? Flare::StandingFor(tier) : 0;
        you["received"] = Flare::ReceivedOf("", GameDay());
        you["avatar"] = Pictures::AvatarOf(Util::PlayerName());
        you["name"] = Util::PlayerName();
        return you;
    }

    // What the page shows under a post: who liked and disliked it ("" = you), the boosts and who gave them. g_lock held.
    json ReactState(const Line& a_line)
    {
        json likes = json::array(), dislikes = json::array(), boosts = json::array(), by = json::array(), myBoosts = json::array();
        int mine = 0;
        std::string myEmoji;
        std::vector<std::pair<std::string, std::vector<std::string>>> emojis;   // in the order first given
        for (const auto& r : a_line.reacts) {
            if (r.value > 0) likes.push_back(r.name);
            else if (r.value < 0) dislikes.push_back(r.name);
            if (r.name.empty()) {
                mine = r.value;
                myEmoji = r.emoji;
            }
            auto it = std::find_if(emojis.begin(), emojis.end(), [&](const auto& e) { return e.first == r.emoji; });
            if (it == emojis.end()) emojis.push_back({ r.emoji, { r.name } });
            else it->second.push_back(r.name);
        }
        json jemojis = json::array();
        for (const auto& [e, who] : emojis) jemojis.push_back({ { "e", e }, { "who", who } });
        for (int k = 0; k < Flare::BoostCount(); ++k) {
            json who = json::array();
            int my = 0;
            for (const auto& [n, kind] : a_line.boostedBy) {
                if (kind != k) continue;
                who.push_back(n);
                if (n.empty()) ++my;
            }
            boosts.push_back(a_line.boosts[k]);
            by.push_back(who);
            myBoosts.push_back(my);
        }
        return { { "id", a_line.id }, { "likes", likes }, { "dislikes", dislikes }, { "boosts", boosts }, { "boostedBy", by }, { "mine", mine },
            { "myEmoji", myEmoji }, { "emojis", jemojis }, { "myBoosts", myBoosts }, { "own", OwnPost(a_line, "") } };
    }
    void PushReacts(const std::vector<json>& a_states)
    {
        auto* host = Hosts::Get();
        if (!host || a_states.empty()) return;
        for (const auto& st : a_states) host->Call("cbReact", Util::Dump(st));
    }

    // ---- Deeds ---------------------------------------------------------------------------------------------------
    // What the player, followers and the channel's people do near the player earns renown, and the Network tells it,
    // with how much: notable foes slain (gathered for a minute, one piece of news per person), quests finished and
    // places cleared (the party shares them), dragon souls (the Dragonborn's alone). Reactions to that news credit
    // whom it is about.
    struct KillDeed
    {
        std::string who;
        std::vector<std::string> foes;
        int renown = 0;
        std::string place;
        Clock::time_point first;
    };
    std::vector<KillDeed> g_kills;
    std::set<RE::FormID> g_clearedSeen;
    std::set<std::string> g_questsDone;

    std::string PlaceName()   // game thread
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* loc = player ? player->GetCurrentLocation() : nullptr;
        return loc && loc->GetName() && *loc->GetName() ? Util::GameText(loc->GetName()) : std::string{};
    }
    std::vector<std::string> PartyNames()   // g_lock held: the followers travelling with the player now
    {
        std::vector<std::string> out;
        for (const auto& m : g_roster) {
            if (m.group == "follower") out.push_back(m.name);
        }
        return out;
    }
    std::string JoinNames(const std::vector<std::string>& a_names)
    {
        std::string out;
        for (std::size_t i = 0; i < a_names.size(); ++i) out += (i == 0 ? "" : i + 1 == a_names.size() ? " and " : ", ") + a_names[i];
        return out;
    }
    std::string WithArticle(const std::string& a_name)
    {
        if (a_name.empty()) return a_name;
        const auto low = Util::Lower(a_name);
        return (std::string_view("aeiou").find(low[0]) != std::string_view::npos ? "an " : "a ") + low;
    }
    // A notable foe and the renown slaying it earns; 0 for anyone else. Dragons are the Dragonborn's (dragon souls);
    // people of the channel are not foes (Hardcore tells of their deaths). Game thread.
    std::pair<std::string, int> FoeOf(RE::Actor* a_victim)
    {
        static constexpr std::pair<const char*, int> kFoes[] = { { "dragon priest", 12 }, { "vampire lord", 8 }, { "centurion", 8 },
            { "werewolf", 6 }, { "giant", 6 }, { "deathlord", 6 }, { "frost troll", 5 }, { "lurker", 5 }, { "scourge", 5 },
            { "spriggan earth mother", 5 }, { "troll", 4 }, { "hagraven", 4 }, { "gargoyle", 4 }, { "spriggan matron", 4 },
            { "briarheart", 4 }, { "master vampire", 4 }, { "nightstalker", 4 }, { "wight lord", 4 }, { "draugr overlord", 4 },
            { "seeker", 3 }, { "bandit chief", 3 }, { "bandit leader", 3 }, { "forsworn shaman", 2 }, { "mammoth", 2 } };
        if (!a_victim || a_victim->IsPlayerRef()) return {};
        const auto name = Util::GameText(a_victim->GetName() ? a_victim->GetName() : "");
        if (name.empty()) return {};
        auto* race = a_victim->GetRace();
        const auto key = Util::Lower(name + " | " + (race && race->GetFullName() ? Util::GameText(race->GetFullName()) : std::string{}));
        if (key.find("dragon") != std::string::npos && key.find("dragon priest") == std::string::npos) return {};
        {
            std::scoped_lock lock(g_lock);
            if (MemberOf(name)) return {};
        }
        auto* base = a_victim->GetActorBase();
        auto* player = RE::PlayerCharacter::GetSingleton();
        for (const auto& [word, renown] : kFoes) {
            if (key.find(word) != std::string::npos) return { base && base->IsUnique() ? name : WithArticle(name), renown };
        }
        if (base && base->IsUnique() && player && a_victim->IsHostileToActor(player)) return { name, 5 };   // a named enemy
        return {};
    }
    // Game thread (TESDeathEvent): a notable foe slain by the player or someone of the channel near them.
    void OnKill(RE::Actor* a_victim, RE::Actor* a_killer)
    {
        if (!a_victim || !a_killer || a_victim == a_killer || !Flag("wcDeeds")) return;
        const auto [foe, renown] = FoeOf(a_victim);
        if (renown <= 0) return;
        const bool byPlayer = a_killer->IsPlayerRef();
        auto who = byPlayer ? Util::PlayerName() : Util::GameText(a_killer->GetName() ? a_killer->GetName() : "");
        if (who.empty()) return;
        const auto place = PlaceName();
        std::scoped_lock lock(g_lock);
        if (!byPlayer) {
            const auto* m = MemberOf(who);
            if (!m || m->group == "divine") return;
            who = m->name;
        }
        for (auto& k : g_kills) {
            if (Util::Lower(k.who) != Util::Lower(who)) continue;
            k.foes.push_back(foe);
            k.renown += renown;
            return;
        }
        g_kills.push_back({ who, { foe }, renown, place, Clock::now() });
        logger::info("World chat: deed: {} slew {} (+{} renown)", who, foe, renown);
    }
    // The Network's news of a deed; each subject gets their renown. Any thread.
    void TellDeed(const std::vector<std::string>& a_subjects, const std::vector<int>& a_renown, const std::string& a_text)
    {
        Line l{ "", a_text, false, "", "", "news" };
        l.subjects = a_subjects;
        {
            std::scoped_lock lock(g_lock);
            for (std::size_t i = 0; i < a_subjects.size() && i < a_renown.size(); ++i) GiveRenown(a_subjects[i], a_renown[i]);
        }
        Post(l);
        AddEvent(a_text);
    }
    // From the clock: slayings gathered for 45 seconds go out as one piece of news per person.
    void FlushKills()
    {
        std::vector<KillDeed> due;
        {
            std::scoped_lock lock(g_lock);
            const auto now = Clock::now();
            for (auto it = g_kills.begin(); it != g_kills.end();) {
                if (now - it->first < 45s) { ++it; continue; }
                due.push_back(std::move(*it));
                it = g_kills.erase(it);
            }
        }
        for (const auto& k : due) {
            std::vector<std::string> foes(k.foes.begin(), k.foes.begin() + std::min<std::size_t>(3, k.foes.size()));
            auto list = JoinNames(foes);
            if (k.foes.size() > 3) list = JoinNames({ foes[0], foes[1] }) + " and " + std::to_string(k.foes.size() - 2) + " more foes";
            TellDeed({ k.who }, { k.renown }, k.who + " slew " + list + (k.place.empty() ? "" : " in " + k.place) + " (+" + std::to_string(k.renown) +
                                                   " renown).");
        }
    }
    // A quest finished or a place cleared: the player and the party with them share it. Any thread.
    void TellPartyDeed(const std::string& a_did, int a_player, int a_party)
    {
        if (!Flag("wcDeeds")) return;
        std::vector<std::string> party;
        {
            std::scoped_lock lock(g_lock);
            party = PartyNames();
        }
        const auto player = Util::PlayerName();
        std::vector<std::string> subjects{ player };
        std::vector<int> renown{ a_player };
        for (const auto& p : party) {
            subjects.push_back(p);
            renown.push_back(a_party);
        }
        TellDeed(subjects, renown, player + " " + a_did + (party.empty() ? "" : " with " + JoinNames(party)) + " (+" + std::to_string(a_player) +
                                       " renown" + (party.empty() ? "" : ", +" + std::to_string(a_party) + " each for the party") + ").");
    }

    class DeedSink : public RE::BSTEventSink<RE::TESDeathEvent>, public RE::BSTEventSink<RE::LocationCleared::Event>
    {
    public:
        static DeedSink* Get()
        {
            static DeedSink sink;
            return &sink;
        }
        RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
        {
            if (a_event && a_event->dead && g_worldReady.load() && On() && a_event->actorDying && a_event->actorKiller) {
                OnKill(a_event->actorDying->As<RE::Actor>(), a_event->actorKiller->As<RE::Actor>());
            }
            return RE::BSEventNotifyControl::kContinue;
        }
        RE::BSEventNotifyControl ProcessEvent(const RE::LocationCleared::Event*, RE::BSTEventSource<RE::LocationCleared::Event>*) override
        {
            if (!g_worldReady.load() || !On() || !Flag("wcDeeds")) return RE::BSEventNotifyControl::kContinue;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* loc = player ? player->GetCurrentLocation() : nullptr;
            if (!loc || !loc->GetName() || !*loc->GetName()) return RE::BSEventNotifyControl::kContinue;
            {
                std::scoped_lock lock(g_lock);
                if (!g_clearedSeen.insert(loc->GetFormID()).second) return RE::BSEventNotifyControl::kContinue;
            }
            const auto name = Util::GameText(loc->GetName());
            logger::info("World chat: deed: {} cleared", name);
            Util::Spawn("WorldChat.cpp:2219 worker", [name]() { TellPartyDeed("cleared " + name, 3, 2); });
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    void RegisterDeedSinks()   // game thread, once
    {
        static bool done = false;
        if (done) return;
        done = true;
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) holder->AddEventSink<RE::TESDeathEvent>(DeedSink::Get());
        if (auto* src = RE::LocationCleared::GetEventSource()) src->AddEventSink(DeedSink::Get());
        logger::info("World chat: deeds are watched (notable foes slain, places cleared)");
    }

    // g_lock held: takes flare emojis out of the messages of writers whose flare is below Resonant.
    void StripFlareEmojis(std::vector<Line>& a_lines)
    {
        for (auto& l : a_lines) {
            if (Flag("wcFlare") && FlareTierOf(l.who) >= kGlyphTier) continue;
            for (const char* code : kFlareEmojis) {
                const std::string tag = std::string(":") + code + ":";
                for (auto at = l.text.find(tag); at != std::string::npos; at = l.text.find(tag)) l.text.erase(at, tag.size());
            }
            l.text = Util::Trim(l.text);
        }
        std::erase_if(a_lines, [](const Line& l) { return l.text.empty() && l.pic.empty(); });
    }

    // "[pic:id|caption] words" in a message: the writer's own picture of that id becomes the line's picture (one a turn,
    // and not one its writer posted in the last 40 lines), the caption after "|" goes on it in meme letters and the rest
    // of the message beside it; an unknown id is taken out, and a message left empty dropped. g_lock held.
    void ResolvePictures(std::vector<Line>& a_lines, const std::deque<Line>& a_log)
    {
        bool posted = false;
        for (auto& l : a_lines) {
            for (auto at = Util::Lower(l.text).find("[picture:"); at != std::string::npos; at = Util::Lower(l.text).find("[picture:")) {
                const auto end = l.text.find(']', at);   // the history's way of showing one, copied: not a picture
                l.text = Util::Trim(l.text.substr(0, at) + (end == std::string::npos ? std::string{} : l.text.substr(end + 1)));
            }
            const auto low = Util::Lower(l.text);
            const auto at = low.find("[pic:");
            const auto end = at == std::string::npos ? std::string::npos : low.find(']', at);
            if (end == std::string::npos) continue;
            auto inside = Util::Trim(l.text.substr(at + 5, end - at - 5));
            std::string caption;
            if (const auto bar = inside.find('|'); bar != std::string::npos) {
                caption = Util::Trim(inside.substr(bar + 1));
                if (caption.size() >= 2 && (caption.front() == '"' || caption.front() == '\'') && caption.back() == caption.front())
                    caption = Util::Trim(caption.substr(1, caption.size() - 2));
                inside = Util::Trim(inside.substr(0, bar));
            }
            const auto id = Util::Lower(inside);
            auto words = Util::Trim(Util::Trim(l.text.substr(0, at)) + " " + Util::Trim(l.text.substr(end + 1)));
            std::string file;
            if (!posted && Flag("wcPictures")) {
                for (const auto& p : Pictures::Of(l.who)) {
                    if (p.id == id) { file = p.file; break; }
                }
                for (std::size_t i = a_log.size() > 40 ? a_log.size() - 40 : 0; i < a_log.size() && !file.empty(); ++i) {
                    if (a_log[i].pic == file) file.clear();
                }
            }
            if (!file.empty()) {
                l.pic = file;
                l.cap = caption;
                posted = true;
                logger::info("World chat: {} posts a picture ({}){}", l.who, id, words.empty() ? "" : " with words beside it");
                l.text = words;
            } else {
                l.text = Util::Trim(words + (caption.empty() ? "" : " " + caption));   // no picture: its words stay
            }
        }
        std::erase_if(a_lines, [](const Line& l) { return l.text.empty() && l.pic.empty(); });
    }

    // ---- pacing ---------------------------------------------------------------------------------------------------
    bool Names(const std::string& a_lowerText, const std::string& a_name);

    // n lines over a_total seconds: n+1 random intervals (before each line, then after the last until the next turn),
    // each between a fifth and nearly twice the average, that add up to a_total. With a_quickFirst the first is short:
    // an answer to you starts soon.
    std::vector<float> RandomGaps(std::size_t a_lines, float a_total, bool a_quickFirst, float a_min)
    {
        std::vector<float> w;
        for (std::size_t i = 0; i <= a_lines; ++i) w.push_back(Rand(0.2f, 1.8f));
        if (a_quickFirst) w[0] = Rand(0.04f, 0.2f);
        float sum = 0.0f;
        for (const float x : w) sum += x;
        std::vector<float> gaps;
        for (const float x : w) gaps.push_back(std::max(a_min, a_total * x / sum));
        return gaps;
    }

    // The answers' timer (wcReplyCooldown): seconds an answer turn's lines are spread over, before more answers may come.
    float ReplyCooldown() { return std::max(0.0f, Num("wcReplyCooldown")); }

    // How soon a new topic gets its answer: a part of the answers' timer.
    Clock::duration AnswerDelay()
    {
        const float c = ReplyCooldown();
        return std::chrono::duration_cast<Clock::duration>(Seconds(c > 0.0f ? Rand(0.1f, 0.35f) * c + Rand(1.0f, 3.0f) : Rand(1.0f, 3.0f)));
    }

    bool InitialKind(const std::string& a_kind)
    {
        return a_kind == "ambient" || a_kind == "news" || a_kind == "divine" || a_kind == "ad" || a_kind == "npcwhisper" || a_kind == "asked";
    }

    // Caller holds g_lock.
    void Enqueue(Pending a_p)
    {
        if (!a_p.line.who.empty() && a_p.line.type != "system") {   // the writer takes the slate out a few seconds before (1.14.0)
            Slate::Writes(a_p.line.who, a_p.at, 1.5f + 0.05f * static_cast<float>(a_p.line.text.size()));
        }
        const auto at = std::upper_bound(g_posting.begin(), g_posting.end(), a_p.at, [](const Clock::time_point& t, const Pending& p) { return t < p.at; });
        g_posting.insert(at, std::move(a_p));
    }

    // A turn's lines into the queue. Caller holds g_lock.
    void QueueLines(std::vector<Line>& a_lines, const std::string& a_kind)
    {
        if (a_lines.empty()) return;
        const auto now = Clock::now();
        const auto secs = [](float s) { return std::chrono::duration_cast<Clock::duration>(Seconds(s)); };
        std::vector<Clock::time_point> times;
        Clock::duration tail{};
        const auto spread = [&](float a_total, bool a_quickFirst, float a_min) {
            const auto gaps = RandomGaps(a_lines.size(), a_total, a_quickFirst, a_min);
            auto at = now;
            for (std::size_t i = 0; i < a_lines.size(); ++i) {
                at += secs(gaps[i]);
                times.push_back(at);
            }
            tail = secs(gaps.back());
        };
        if (a_kind == "ambient") {
            // New topics: at random intervals that add up to the time until the next idle turn.
            float period = g_nextAmbient == Clock::time_point::max() ? 120.0f
                               : std::chrono::duration<float>(g_nextAmbient - now).count();
            spread(std::max(period, 20.0f + 10.0f * static_cast<float>(a_lines.size())), false, 3.0f);
        } else if (a_kind == "whisper" || a_kind == "npcwhisper") {
            // A private message, typed as it comes.
            auto at = now + std::chrono::duration_cast<Clock::duration>(Seconds(Rand(1.0f, 3.0f)));
            for (const auto& l : a_lines) {
                times.push_back(at);
                at += std::chrono::duration_cast<Clock::duration>(Seconds(std::min(6.0f, 1.2f + 0.035f * static_cast<float>(l.text.size())) + Rand(0.5f, 3.5f)));
            }
        } else if (InitialKind(a_kind) && a_lines.size() == 1) {
            // News, a Prince, an ad: one line, soon.
            times.push_back(now + secs(Rand(1.0f, 3.0f)));
        } else if (const float c = ReplyCooldown(); c > 0.0f) {
            // Answers: at random intervals that add up to the answers' timer; an answer to you or to news starts soon.
            spread(c, a_kind == "player" || a_kind == "event", 2.5f);
        } else {
            // Answers as soon as written: a second or so apart.
            auto at = now;
            for (std::size_t i = 0; i < a_lines.size(); ++i) {
                at += secs(Rand(0.5f, 1.5f));
                times.push_back(at);
            }
            tail = secs(Rand(1.0f, 3.0f));
        }
        for (std::size_t i = 0; i < a_lines.size(); ++i) {
            const bool last = i + 1 == a_lines.size();
            Enqueue(Pending{ times[i], std::move(a_lines[i]), a_kind, InitialKind(a_kind), last, last ? tail : Clock::duration{} });
        }
    }

    // Whether a posted line calls someone of the channel out (by @name or by name), other than its writer and you.
    bool CallsOut(const Line& a_line)
    {
        const auto text = Util::Lower(a_line.text);
        const auto player = Util::Lower(Util::PlayerName());
        std::scoped_lock lock(g_lock);
        for (const auto& m : g_roster) {
            const auto key = Util::Lower(m.name);
            if (key != Util::Lower(a_line.who) && key != player && !g_dead.contains(key) && Names(text, m.name)) return true;
        }
        return false;
    }

    // After a line is posted: whether someone answers. A new topic gets a chance of its own (most when it calls someone
    // out or is news or a Prince's word); an answer's last line lets the talk go on, less with each follow-up.
    void AfterPosted(const Pending& a_p, Clock::time_point a_now)
    {
        if (a_p.kind == "whisper" || a_p.kind == "npcwhisper" || (!a_p.initial && !a_p.last)) return;
        const bool calledOut = CallsOut(a_p.line);
        std::scoped_lock lock(g_lock);
        if (a_p.initial) {
            if (g_followupAt) return;   // an answer is already on its way
            g_followups = 0;
            float chance = Num("wcMomentum") / 100.0f;
            if (a_p.kind == "news" || a_p.kind == "divine") chance = std::max(chance, 0.7f);
            if (calledOut) chance = std::max(chance, 0.8f);
            if (Rand(0.0f, 1.0f) < chance) {
                g_followupAt = a_now + AnswerDelay();
                ++g_followups;
            }
            return;
        }
        if (a_p.kind != "followup") g_followups = 0;
        float chance = Num("wcMomentum") / 100.0f * std::pow(0.6f, static_cast<float>(g_followups));
        if (calledOut) chance = std::max(chance, 0.6f);
        if (g_followups < 4 && Rand(0.0f, 1.0f) < chance) {
            g_followupAt = a_now + a_p.tail;   // the rest of the answers' time
            ++g_followups;
        } else {
            g_followupAt.reset();
        }
    }

    // ---- a turn ------------------------------------------------------------------------------------------------
    void Finish(bool a_ok)
    {
        std::scoped_lock lock(g_lock);
        g_busy = false;
        g_lastAnswerAt = Clock::now();
        if (!a_ok) g_nextAmbient = Clock::now() + 2min;
    }

    // Game thread: what the template needs, from the game and the chat as they are now.
    // Whether a text names someone: the whole name, or a first name of four letters or more as a word of its own.
    // Who writes this turn. Left to itself the model keeps the same few people talking (the busiest of the last lines,
    // or the famous names with their catchphrases), so SNChatbox picks: whoever the player's line or the event names,
    // or whoever the last line addresses (else one of the last writers to answer it), then people who have not
    // written in the last 12 lines, from the whole channel, the Princes and the Divines seldom. Caller holds g_lock.
    std::vector<std::string> PickSpeakers(const std::string& a_kind, const std::string& a_text, std::size_t a_count)
    {
        std::vector<std::string> out;
        if (a_kind != "player" && a_kind != "event" && a_kind != "followup" && a_kind != "ambient" && a_kind != "news") return out;
        const auto player = Util::Lower(Util::PlayerName());
        // the dead are out at once: the roster drops them only at its next rebuild, and a death's own turn comes first
        const auto has = [&](const std::string& a_name) {
            return g_dead.contains(Util::Lower(a_name)) ||
                   std::any_of(out.begin(), out.end(), [&](const std::string& o) { return Util::Lower(o) == Util::Lower(a_name); });
        };
        std::vector<std::string> recent;   // lowercase, oldest first
        for (std::size_t i = g_log.size() > 12 ? g_log.size() - 12 : 0; i < g_log.size(); ++i) {
            if (!g_log[i].who.empty() && Util::Lower(g_log[i].who) != player) recent.push_back(Util::Lower(g_log[i].who));
        }
        if (a_kind == "news") {   // whom the news is about: people of flesh and blood not in the last news either
            for (std::size_t i = g_log.size() > 40 ? g_log.size() - 40 : 0; i < g_log.size(); ++i) {
                if (g_log[i].type != "news") continue;
                const auto text = Util::Lower(g_log[i].text);
                for (const auto& m : g_roster) {
                    if (Names(text, m.name)) recent.push_back(Util::Lower(m.name));
                }
            }
            a_count = 2;
        }
        if (a_kind == "player" || a_kind == "event") {
            const auto text = Util::Lower(a_text);
            for (const auto& m : g_roster) {
                if (out.size() >= 2) break;
                if (Names(text, m.name) && !has(m.name)) out.push_back(m.name);
            }
        } else if (a_kind == "followup" && !g_log.empty()) {
            const auto& last = g_log.back();
            const auto text = Util::Lower(last.text);
            for (const auto& m : g_roster) {   // whoever the last line names (news included), alive
                if (Util::Lower(m.name) != Util::Lower(last.who) && Names(text, m.name) && !has(m.name)) {
                    out.push_back(m.name);
                    break;
                }
            }
            if (out.empty() && !last.who.empty() && Util::Lower(last.who) != player) {   // one of the writers before it answers
                std::string best;
                long fewest = 1000;
                for (std::size_t i = g_log.size() > 4 ? g_log.size() - 4 : 0; i + 1 < g_log.size(); ++i) {
                    const auto who = Util::Lower(g_log[i].who);
                    if (who.empty() || who == player || who == Util::Lower(last.who)) continue;
                    const auto n = std::count(recent.begin(), recent.end(), who);
                    if (n < fewest) {
                        fewest = static_cast<long>(n);
                        best = g_log[i].who;
                    }
                }
                for (const auto& m : g_roster) {
                    if (!best.empty() && Util::Lower(m.name) == Util::Lower(best) && !has(m.name)) out.push_back(m.name);
                }
            }
        }
        std::vector<const Member*> pool;
        std::vector<double> weights;
        for (const auto& m : g_roster) {
            const auto key = Util::Lower(m.name);
            if (key == player || has(m.name) || std::find(recent.begin(), recent.end(), key) != recent.end()) continue;
            if (a_kind == "news" && m.group == "divine") continue;
            pool.push_back(&m);
            weights.push_back(m.group == "divine" ? 0.15 : 1.0);
        }
        thread_local std::mt19937 rng{ std::random_device{}() };
        while (out.size() < a_count && !pool.empty()) {
            std::discrete_distribution<std::size_t> d(weights.begin(), weights.end());
            const auto i = d(rng);
            out.push_back(pool[i]->name);
            pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(i));
            weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(i));
        }
        return out;
    }

    json BuildContext(const std::string& a_kind, const std::string& a_text, const std::string& a_to, const json& a_ad)
    {
        json ctx;
        ctx["player_name"] = Util::PlayerName();
        std::string location;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (auto* loc = player->GetCurrentLocation()) {
                if (const char* n = loc->GetName(); n && *n) location = Util::GameText(n);
            }
        }
        ctx["location"] = location;
        {   // who is with the player: followers travel together, the others are close by
            std::scoped_lock lock(g_lock);
            json party = json::array(), nearby = json::array();
            for (const auto& f : g_followers) party.push_back(f.name);
            for (const auto& n : g_nearby) nearby.push_back(n);
            ctx["party"] = party;
            ctx["nearby"] = nearby;
        }
        ctx["max_lines"] = std::clamp(static_cast<int>(Num("wcMaxLines")), 1, 6);
        ctx["styles"] = { { "wow", Flag("wcWow") }, { "brainrot", Flag("wcBrainrot") }, { "emoji", Flag("wcEmoji") }, { "ascii", Flag("wcAscii") },
                           { "hashtags", Flag("wcHashtags") }, { "nsfw", Flag("wcNsfw") } };
        ctx["network"] = { { "aware", Flag("wcAware") }, { "lore", Flag("wcLore") } };
        ctx["lore_text"] = kLore;
        json emojis = json::array();
        for (const auto& [code, meaning] : kSkyrimEmojis) emojis.push_back({ { "code", code }, { "meaning", meaning } });
        ctx["skyrim_emojis"] = emojis;
        ctx["trigger"] = { { "kind", a_kind }, { "text", a_text }, { "to", a_to }, { "ad", a_ad.is_object() ? a_ad : json::object() } };

        const auto capValue = Config::Get("wcPromptRoster");
        const std::size_t cap = static_cast<std::size_t>(std::clamp(capValue.is_number() ? capValue.get<int>() : 80, 20, 400));
        std::scoped_lock lock(g_lock);
        json roster = json::array(), more = json::array(), followers = json::array();
        const auto entry = [](const Member& m) {
            return json{ { "name", m.name }, { "role", m.role }, { "group", m.group },
                { "label", m.role.empty() ? m.name : m.name + " (" + m.role + ")" } };
        };
        // A big channel is listed by a sample in the system block, the same for a quarter of an hour (so a server's
        // prompt cache keeps it); whoever matters this turn and is not in it is named in the user block instead.
        std::vector<std::size_t> picked(g_roster.size());
        std::iota(picked.begin(), picked.end(), std::size_t{ 0 });
        if (g_roster.size() > cap) {
            const auto window = std::chrono::duration_cast<std::chrono::minutes>(std::chrono::system_clock::now().time_since_epoch()).count() / 15;
            std::mt19937 rng{ static_cast<std::uint32_t>(window) };
            std::shuffle(picked.begin(), picked.end(), rng);
            picked.resize(cap);
            std::sort(picked.begin(), picked.end());
        }
        std::set<std::string> listed;
        for (const auto i : picked) {
            roster.push_back(entry(g_roster[i]));
            listed.insert(Util::Lower(g_roster[i].name));
        }
        std::set<std::string> wanted;   // followers, the recent speakers, whoever the trigger names or is about
        const auto lowerText = Util::Lower(a_text);
        for (std::size_t i = g_log.size() > 30 ? g_log.size() - 30 : 0; i < g_log.size(); ++i) wanted.insert(Util::Lower(g_log[i].who));
        if (!a_to.empty()) wanted.insert(Util::Lower(a_to));
        const auto speakers = PickSpeakers(a_kind, a_text, static_cast<std::size_t>(ctx["max_lines"].get<int>()));
        for (const auto& name : speakers) wanted.insert(Util::Lower(name));
        ctx["speakers"] = speakers;
        {   // in wcPictureChance of turns this turn's writers may post one of their meme pictures; a follower among them
            // doubles the chance (they travel with the player and love showing off), and is offered all of theirs
            json offer = json::array();
            const bool talk = a_kind == "player" || a_kind == "followup" || a_kind == "ambient" || a_kind == "event";
            std::set<std::string> party;
            for (const auto& f : g_followers) party.insert(Util::Lower(f.name));
            const bool followerWrites = std::any_of(speakers.begin(), speakers.end(), [&](const std::string& s) { return party.contains(Util::Lower(s)); });
            const float chance = std::min(100.0f, Num("wcPictureChance") * (followerWrites ? 2.0f : 1.0f));
            if (talk && Flag("wcPictures") && Rand(0.0f, 100.0f) < chance) {
                static std::mt19937 rng{ std::random_device{}() };
                for (const auto& name : speakers) {
                    auto pics = Pictures::Of(name);
                    if (pics.empty()) continue;
                    // Their meme pictures, shuffled, then up to three of the newest pictures of what they saw (1.13.0)
                    // and two of their newest selfies (1.14.0).
                    std::vector<Pictures::Pic> memes, eyes, selfies;
                    for (auto& p : pics) (p.id.starts_with("eye") ? eyes : p.id.starts_with("selfie") ? selfies : memes).push_back(std::move(p));
                    std::shuffle(memes.begin(), memes.end(), rng);
                    const bool follower = party.contains(Util::Lower(name));
                    json items = json::array();
                    for (std::size_t i = 0; i < memes.size() && i < (follower ? 12u : 8u); ++i) items.push_back({ { "id", memes[i].id }, { "description", memes[i].description } });
                    for (std::size_t i = 0; i < eyes.size() && i < 3u; ++i) items.push_back({ { "id", eyes[i].id }, { "description", eyes[i].description } });
                    for (std::size_t i = 0; i < selfies.size() && i < 2u; ++i) items.push_back({ { "id", selfies[i].id }, { "description", selfies[i].description } });
                    offer.push_back({ { "who", name }, { "items", items }, { "follower", follower } });
                }
            }
            ctx["pictures"] = offer;
            // Flare: whose names burn in the hum this turn (writers, and the player), and who of them have the glyphs.
            json flare = json::array(), flared = json::array(), codes = json::array();
            if (Flag("wcFlare")) {
                std::set<std::string> done;
                const auto me = Util::PlayerName();
                std::vector<std::string> names(speakers.begin(), speakers.end());
                names.push_back(me);
                for (const auto& name : names) {
                    if (name.empty() || !done.insert(Util::Lower(name)).second) continue;
                    const int tier = FlareTierOf(name);
                    if (tier <= 0) continue;
                    flare.push_back({ { "name", name }, { "tier", Flare::TierName(tier) } });
                    if (tier >= kGlyphTier && Util::Lower(name) != Util::Lower(me)) flared.push_back(name);
                }
                if (!flared.empty() && Flag("wcEmoji")) {
                    for (std::size_t i = 0; i < std::size(kFlareEmojis); ++i)
                        codes.push_back({ { "code", kFlareEmojis[i] }, { "meaning", kFlareMeanings[i] } });
                } else {
                    flared = json::array();
                }
            }
            ctx["flare"] = flare;
            ctx["flared"] = flared;
            ctx["flare_emojis"] = codes;
        }
        for (const auto& m : g_roster) {
            const auto key = Util::Lower(m.name);
            if (m.group == "follower") followers.push_back(m.name);
            if (listed.contains(key)) continue;
            const auto first = key.substr(0, key.find(' '));
            const bool named = !lowerText.empty() && (lowerText.find(key) != std::string::npos || (first.size() > 3 && lowerText.find(first) != std::string::npos));
            if (m.group == "follower" || named || wanted.contains(key)) more.push_back(entry(m));
        }
        ctx["roster"] = roster;
        ctx["roster_more"] = more;
        ctx["roster_total"] = g_roster.size();
        ctx["followers"] = followers;
        // How long the talk has run on one thing, and who has talked most lately: the prompt asks for new subjects
        // and new voices from these.
        ctx["followups"] = a_kind == "followup" ? g_followups : 0;
        std::map<std::string, int> counts;
        const auto player = Util::PlayerName();
        for (std::size_t i = g_log.size() > 12 ? g_log.size() - 12 : 0; i < g_log.size(); ++i) {
            if (!g_log[i].who.empty() && g_log[i].who != player) ++counts[g_log[i].who];
        }
        std::vector<std::pair<std::string, int>> busy(counts.begin(), counts.end());
        std::erase_if(busy, [](const auto& a_p) { return a_p.second < 2; });
        std::sort(busy.begin(), busy.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        if (busy.size() > 4) busy.resize(4);
        json talkative = json::array();
        for (const auto& [who, n] : busy) talkative.push_back({ { "name", who }, { "count", n } });
        ctx["talkative"] = talkative;
        json chat = json::array();
        const auto start = g_log.size() > 30 ? g_log.size() - 30 : 0;
        for (std::size_t i = start; i < g_log.size(); ++i) {
            chat.push_back({ { "who", g_log[i].who }, { "text", Readable(g_log[i]) }, { "tag", TypeTag(g_log[i].type) }, { "id", g_log[i].id } });
        }
        ctx["chat"] = chat;
        json events = json::array();
        for (const auto& e : g_events) events.push_back(e);
        ctx["events"] = events;
        json whispers = json::array();
        if (!a_to.empty()) {
            // Yours with that person; for two NPCs whispering, theirs with each other.
            // A player's whisper has no ad (its recipient is a_to): reading ad.target on it crashed 1.12.0 and 1.13.0.
            const bool between = a_kind == "npcwhisper" && Util::JBool(a_ad, "between");
            const auto other = between ? Util::Lower(Util::JStr(a_ad, "target")) : std::string{};
            std::vector<const Line*> with;
            for (const auto& w : g_whispers) {
                if (between) {
                    const auto a = Util::Lower(w.who), b = Util::Lower(w.with);
                    if (w.type == "npc" && ((a == Util::Lower(a_to) && b == other) || (a == other && b == Util::Lower(a_to)))) with.push_back(&w);
                } else if (w.type != "npc" && Util::Lower(w.with) == Util::Lower(a_to)) {
                    with.push_back(&w);
                }
            }
            const auto first = with.size() > 12 ? with.size() - 12 : 0;
            for (std::size_t i = first; i < with.size(); ++i) whispers.push_back({ { "who", with[i]->who }, { "text", with[i]->text } });
        }
        ctx["whispers"] = whispers;
        return ctx;
    }

    // Up to three people the turn is most about (named in the trigger, the last to speak), for their speech style.
    std::vector<std::string> FocusNames(const json& a_ctx)
    {
        std::vector<std::string> out;
        if (const auto k = a_ctx["trigger"].value("kind", std::string{}); k == "whisper" || k == "ad" || k == "divine") return { a_ctx["trigger"].value("to", std::string{}) };
        if (a_ctx["trigger"].value("kind", std::string{}) == "npcwhisper") {   // the one who whispers, and the one whispered to if an NPC
            const json ad = a_ctx["trigger"].contains("ad") ? a_ctx["trigger"]["ad"] : json::object();
            std::vector<std::string> both{ Util::JStr(a_ctx["trigger"], "to") };
            if (Util::JBool(ad, "between")) both.push_back(Util::JStr(ad, "target"));
            return both;
        }
        if (const auto speakers = a_ctx.value("speakers", json::array()); !speakers.empty()) {   // those who write, not the Princes
            json people = a_ctx["roster"];
            for (const auto& m : a_ctx.value("roster_more", json::array())) people.push_back(m);
            for (const auto& s : speakers) {
                if (out.size() >= 3 || !s.is_string()) break;
                bool divine = false;
                for (const auto& m : people) {
                    if (m.value("name", std::string{}) == s.get<std::string>() && m.value("group", std::string{}) == "divine") divine = true;
                }
                if (!divine) out.push_back(s.get<std::string>());
            }
            return out;
        }
        const auto trigger = Util::Lower(a_ctx["trigger"].value("text", std::string{}));
        json everyone = a_ctx["roster"];
        for (const auto& m : a_ctx.value("roster_more", json::array())) everyone.push_back(m);
        for (const auto& m : everyone) {
            const auto name = m.value("name", std::string{});
            if (m.value("group", std::string{}) == "divine" || name.empty()) continue;
            const auto first = Util::Lower(name.substr(0, name.find(' ')));
            if (trigger.find(Util::Lower(name)) != std::string::npos || (first.size() > 3 && trigger.find(first) != std::string::npos)) {
                out.push_back(name);
            }
            if (out.size() >= 2) break;
        }
        const auto& chat = a_ctx["chat"];
        for (auto it = chat.rbegin(); it != chat.rend() && out.size() < 3; ++it) {
            const auto who = (*it).value("who", std::string{});
            if (who.empty() || who == a_ctx.value("player_name", std::string{})) continue;
            if (std::find(out.begin(), out.end(), who) == out.end()) {
                bool member = false;
                for (const auto& m : everyone) {
                    if (m.value("name", std::string{}) == who && m.value("group", std::string{}) != "divine") member = true;
                }
                if (member) out.push_back(who);
            }
        }
        return out;
    }

    // An actor SkyrimNet knows by this exact name: { uuid, formId }, or nothing. Off the game thread.
    std::optional<std::pair<std::uint64_t, std::uint32_t>> FindActor(const std::string& a_name)
    {
        if (!PublicSearchActors) return std::nullopt;
        // Names compared without case and with typographic apostrophes as plain ones ("Dro’marash" = "Dro'marash").
        const auto key = [](std::string n) {
            for (std::size_t p; (p = n.find("\xE2\x80\x99")) != std::string::npos;) n.replace(p, 3, "'");
            return Util::Lower(n);
        };
        try {
            const auto res = json::parse(PublicSearchActors(a_name.c_str(), 5));
            for (const auto& a : res) {
                if (!a.is_object() || a.value("isPlayer", false)) continue;
                if (key(Util::JStr(a, "name")) != key(a_name)) continue;
                return std::make_pair(U64(a, "uuid"), static_cast<std::uint32_t>(U64(a, "formId")));
            }
        } catch (...) {}
        return std::nullopt;
    }

    std::string CheckAd(const json& a_ad, const std::string& a_text);

    // A whisper exchange becomes a SkyrimNet memory for the person whispered to (wcRemember). Own thread.
    void RememberWhisper(const std::string& a_to, const std::string& a_asked, const std::vector<Line>& a_lines)
    {
        if (!Flag("wcRemember") || !PublicAddMemory) return;
        std::string answer;
        for (const auto& l : a_lines) answer += (answer.empty() ? "" : " ") + l.text;
        Util::Spawn("WorldChat.cpp:2760 worker", [to = a_to, asked = a_asked, answer = std::move(answer)]() {
            const auto found = FindActor(to);
            if (!found || !found->second) return;
            const auto text = Util::PlayerName() + " whispered to me through the world chat: \"" + asked +
                              "\"\nI whispered back: \"" + answer + "\"";
            const auto id = PublicAddMemory(found->second, text.c_str(), 0.35f, "EXPERIENCE", "", "", "[\"world_chat\",\"whisper\"]", "[]");
            logger::info("World chat: the whisper with {} {} ({} chars of answer)", to, id > 0 ? "is remembered" : "was not stored", answer.size());
        });
    }

    void ScheduleAmbient();
    void ScheduleAd();
    void ScheduleNews();
    void ScheduleDivine();
    void ScheduleNpcWhisper();

    // Twice now a turn got the previous turn's answer back word for word, in under a second (an ad's text handed to
    // the news turn after it): some cache between here and the model. That answer is not used, and the turn is tried
    // again in half a minute (twice in a row at most), so news and new topics are not lost to it.
    bool SameAnswerAgain(const std::string& a_text, const std::string& a_kind)
    {
        static std::mutex lock;
        static std::string last;
        static int again = 0;
        std::scoped_lock l(lock);
        const bool same = !a_text.empty() && a_text == last;
        last = a_text;
        if (!same) {
            again = 0;
            return false;
        }
        const bool retry = ++again <= 2;
        logger::info("World chat: the {} turn got the last turn's answer again, word for word{}", a_kind,
            retry ? "; trying it again shortly" : "; not trying again");
        if (!retry) return true;
        std::scoped_lock g(g_lock);
        const auto soon = Clock::now() + Seconds(Rand(20.0f, 40.0f));
        if (a_kind == "ambient") g_nextAmbient = soon;
        else if (a_kind == "ad") g_nextAd = soon;
        else if (a_kind == "news") g_nextNews = soon;
        else if (a_kind == "divine") g_nextDivine = soon;
        else if (a_kind == "npcwhisper") g_nextNpcWhisper = soon;
        else if (a_kind == "followup") g_followupAt = soon;
        return true;
    }

    // An NPC's whisper becomes a memory of who whispered (and, between two NPCs, of both). Own thread.
    void RememberNpcWhisper(const std::vector<Line>& a_lines)
    {
        if (!Flag("wcRemember") || !PublicAddMemory || a_lines.empty()) return;
        Util::Spawn("WorldChat.cpp:2810 worker", [lines = a_lines]() {
            const auto player = Util::PlayerName();
            std::string text;
            std::set<std::string> owners;
            for (const auto& l : lines) {
                const bool toYou = l.type != "npc";
                text += (text.empty() ? "" : "\n") + l.who + " whispered to " + (toYou ? player : l.with) + " through the world chat: \"" + l.text + "\"";
                owners.insert(l.who);
                if (!toYou) owners.insert(l.with);
            }
            int stored = 0;
            std::string who;
            for (const auto& name : owners) {
                const auto found = FindActor(name);
                std::string why;   // why a memory was not stored, for the log
                bool ok = false;
                if (!found) why = "SkyrimNet's actor search has no one of that exact name";
                else if (!found->second) why = "SkyrimNet gave no form id";
                else if (const int id = PublicAddMemory(found->second, text.c_str(), 0.3f, "EXPERIENCE", "", "", "[\"world_chat\",\"whisper\"]", "[]"); id > 0) ok = true;
                else why = std::format("SkyrimNet refused the memory (answer {})", id);
                if (ok) ++stored;
                who += (who.empty() ? "" : ", ") + name + (ok ? "" : " (not stored: " + why + ")");
            }
            logger::info("World chat: the whisper is remembered by {} of {}: {}", stored, owners.size(), who);
        });
    }

    // Signs that World chat's LLM row runs at temperature 0 (the same ad back word for word, a turn that repeats until
    // it times out): said once a session, in the log and at the top of the menu's World chat
    // section, since a saved row keeps its own settings whatever the plugin seeds a new one with.
    std::atomic_int g_adRepeats = 0;
    std::string g_rowNote;   // g_lock
    std::string RowName()
    {
        const auto v = Config::Get("wcVariant");
        const auto name = v.is_string() ? Util::Trim(v.get<std::string>()) : std::string{};
        return name.empty() ? std::string(kVariant) : name;
    }
    void NoteRowTrouble(bool a_timeout)
    {
        if (!a_timeout && ++g_adRepeats < 3) return;
        if (a_timeout) {   // 1.13.0: a busy server is the usual cause (1.12.0 blamed temperature 0 for every timeout)
            logger::warn("World chat: a turn got no answer within SkyrimNet's request timeout. The server behind the '{}' row was "
                         "busy (vision or dialogue requests on the same server) or the answer ran long; it tries again later. "
                         "If it keeps happening, raise that row's timeout on SkyrimNet's AI > LLMs page or give it another server",
                RowName());
            return;
        }
        const std::string what = "the same ad came back word for word 3 times";
        {
            std::scoped_lock lock(g_lock);
            if (!g_rowNote.empty()) return;
            g_rowNote = what + ": the '" + RowName() + "' row on SkyrimNet's AI > LLMs page likely runs at temperature 0, where "
                        "the model repeats itself. Set its temperature to about 1.0.";
        }
        logger::warn("World chat: {}. That is what the '{}' row does at temperature 0 (the model repeats itself): on "
                     "SkyrimNet's AI > LLMs page set its temperature to about 1.0",
                     what, RowName());
    }

    void Send(json a_ctx, std::string a_kind)
    {
        Util::Spawn("World chat turn", [ctx = std::move(a_ctx), kind = std::move(a_kind)]() mutable {
            try {
            json profiles = json::array();
            for (const auto& name : FocusNames(ctx)) {
                if (const auto found = FindActor(name); found && found->first) {
                    profiles.push_back({ { "name", name }, { "uuid", found->first } });
                }
            }
            ctx["profiles"] = profiles;
            const auto variantValue = Config::Get("wcVariant");   // another row instead of World chat's own
            auto variant = variantValue.is_string() ? Util::Trim(variantValue.get<std::string>()) : std::string{};
            if (variant.empty()) variant = kVariant;
            const bool whisper = kind == "whisper", ad = kind == "ad", news = kind == "news", divine = kind == "divine";
            const json adInfo = ctx["trigger"].value("ad", json::object());
            const bool npcWhisper = kind == "npcwhisper", between = npcWhisper && adInfo.value("between", false);
            const bool answer = between && adInfo.value("answer", false);   // answering a whisper someone was asked to send
            const int maxLines = (whisper || between) && !answer ? 2 : (ad || news || divine || npcWhisper) ? 1 : ctx.value("max_lines", 3);
            const auto to = ctx["trigger"].value("to", std::string{});
            const auto asked = ctx["trigger"].value("text", std::string{});
            std::vector<std::string> about;   // news: whom it is about (reactions to it credit them)
            std::vector<std::string> writers;
            for (const auto& n : ctx.value("speakers", json::array())) {
                if (n.is_string()) writers.push_back(n.get<std::string>());
            }
            std::vector<std::uint32_t> chatIds;   // the log as numbered in the prompt (#1...): "re #3" comments on the third
            for (const auto& c : ctx.value("chat", json::array())) chatIds.push_back(c.value("id", 0u));
            if (news) {
                for (const auto& n : ctx.value("speakers", json::array())) {
                    if (n.is_string()) about.push_back(n.get<std::string>());
                }
            }
            logger::info("World chat: {} turn ({} in the channel, {} line(s) of chat, {} event(s), LLM row '{}')", kind,
                ctx.value("roster_total", ctx["roster"].size()), ctx["chat"].size(), ctx["events"].size(), variant);
            if (const auto speakers = ctx.value("speakers", json::array()); !speakers.empty()) {
                std::string names;
                for (const auto& n : speakers) names += (names.empty() ? "" : ", ") + n.get<std::string>();
                logger::debug("World chat: this turn's writers: {}", names);
            }
            const bool queued = PublicSendCustomPromptToLLM(kPrompt, variant.c_str(), Util::Dump(ctx).c_str(),
                [maxLines, kind, whisper, ad, news, divine, npcWhisper, between, answer, adInfo, to, asked, about, writers, chatIds](const char* a_response, int a_success) {
                    try {   // SkyrimNet's thread: an exception here would end the game, and the turn would never finish
                    const std::string text = a_response ? a_response : "";
                    if (!a_success) {
                        logger::warn("World chat: the {} turn failed: {}", kind, text.substr(0, 300));
                        if (Util::Lower(text).find("timeout") != std::string::npos || Util::Lower(text).find("timed out") != std::string::npos) NoteRowTrouble(true);
                        Finish(false);
                        return;
                    }
                    if (SameAnswerAgain(text, kind)) {
                        Finish(true);
                        return;
                    }
                    auto lines = news ? ParseNews(text) : Parse(text, maxLines, whisper || ad || divine || (npcWhisper && (!between || answer)) ? to : std::string{}, writers);
                    for (auto& l : lines) {   // "re #3": the prompt's third line of the log, as its post's number
                        l.re = l.re >= 1 && l.re <= chatIds.size() ? chatIds[l.re - 1] : 0;
                    }
                    for (auto& l : lines) {
                        if (!news) break;
                        const auto low = Util::Lower(l.text);
                        for (const auto& n : about) {
                            if (Names(low, n)) l.subjects.push_back(n);
                        }
                    }
                    if (whisper || (npcWhisper && !between)) {
                        for (auto& l : lines) l.with = to;
                    }
                    if (between) {   // A to B, then B's answer: only those two, each to the other
                        const auto target = adInfo.value("target", std::string{});
                        std::vector<Line> kept;
                        for (auto& l : lines) {
                            const auto w = Util::Lower(l.who);
                            if (w != Util::Lower(to) && w != Util::Lower(target)) continue;
                            l.with = w == Util::Lower(to) ? target : to;
                            l.type = "npc";
                            if (answer) l.group = "asked";   // shown like the whisper it answers
                            kept.push_back(std::move(l));
                        }
                        lines = std::move(kept);
                    }
                    if (ad) {   // the item, price or skill as offered, else a plain ad
                        const auto checked = CheckAd(adInfo, lines.empty() ? std::string{} : lines.front().text);
                        if (lines.empty() || checked != lines.front().text) logger::info("World chat: {}'s ad was rewritten plainly", to);
                        // The type for the subject: trade for wares and services (a sword for hire looks for a group),
                        // looking for more for a request; a quest giver's own choice (a guild recruiting) stays.
                        const auto adType = adInfo.value("type", std::string{});
                        std::string type = adType == "quest" ? "lfm" : adInfo.value("service", std::string{}) == "hireling" ? "lfg" : "trade";
                        const auto chosen = lines.empty() ? std::string{} : lines.front().type;
                        if (adType == "quest" && (chosen == "lfm" || chosen == "guild" || chosen == "defense")) type = chosen;
                        lines.clear();
                        // "ad": a broadcast, shown in the announcement blue. It takes a flare (Burnished by default) to
                        // ring across the whole hum; below it the same post goes out as an ordinary one.
                        bool boosted = true;
                        if (Flag("wcFlare")) {
                            std::scoped_lock lock(g_lock);
                            boosted = FlareTierOf(to) >= static_cast<int>(Num("wcAdFlare"));
                        }
                        if (!boosted) logger::debug("World chat: {}'s ad goes out as an ordinary post (flare below {})", to, Num("wcAdFlare"));
                        if (!checked.empty()) lines.push_back(Line{ to, checked, false, boosted ? "ad" : "", "", type });
                    }
                    std::size_t repeats = 0;
                    if (!whisper && !npcWhisper) {
                        std::scoped_lock lock(g_lock);
                        std::vector<Line> queued;
                        for (const auto& p : g_posting) queued.push_back(p.line);
                        repeats = DropRepeats(lines, g_log, queued);
                        TrimMentions(lines, g_log, queued);
                        DropSpotlight(lines, kind);
                        PlaceEmojis(lines, g_log, queued);
                        ResolvePictures(lines, g_log);
                        StripFlareEmojis(lines);
                    }
                    if (ad && repeats) NoteRowTrouble(false);
                    logger::info("World chat: {} turn answered, {} message(s){}", kind, lines.size(),
                        repeats ? std::format(" ({} repeat(s) dropped)", repeats) : std::string{});
                    if (lines.empty()) logger::debug("World chat: nothing usable in: {}", text.substr(0, 500));
                    // Memories first: QueueLines moves the lines out (before 1.11.0 the memories were written from the
                    // emptied lines: every NPC whisper was remembered by nobody, and yours read "I whispered back: """).
                    if (whisper && !lines.empty()) RememberWhisper(to, asked, lines);
                    if (npcWhisper && !lines.empty()) RememberNpcWhisper(lines);
                    {
                        std::scoped_lock lock(g_lock);
                        QueueLines(lines, kind);
                        if (!whisper && !npcWhisper) g_lastKind = kind;
                    }
                    Finish(true);
                    } catch (const std::exception& e) {
                        logger::error("World chat: the {} turn's answer could not be used: {}", kind, e.what());
                        Finish(false);
                    } catch (...) {
                        logger::error("World chat: the {} turn's answer could not be used", kind);
                        Finish(false);
                    }
                });
            if (!queued) {
                logger::warn("World chat: SkyrimNet did not take the {} turn (is the template '{}' installed?)", kind, kPrompt);
                Finish(false);
            }
            } catch (const std::exception& e) {   // the turn never reached SkyrimNet: free the channel for the next one
                logger::error("World chat: the {} turn could not be sent: {}", kind, e.what());
                Finish(false);
            } catch (...) {
                logger::error("World chat: the {} turn could not be sent", kind);
                Finish(false);
            }
        });
    }

    void StartTurn(const std::string& a_kind, const std::string& a_text, const std::string& a_to = {}, const json& a_adIn = json::object())
    {
        const json a_ad = a_adIn.is_object() ? a_adIn : json::object();   // always an object: the prompt and the code read its fields
        RebuildRoster();
        {
            std::scoped_lock lock(g_lock);
            if (g_roster.empty()) {
                logger::debug("World chat: nobody is in the channel");
                return;
            }
        }
        json ctx;
        try {
            ctx = BuildContext(a_kind, a_text, a_to, a_ad);
        } catch (const std::exception& ex) {   // 1.12.0 and 1.13.0 ended the game here on a player's whisper
            logger::error("World chat: the {} turn could not be prepared: {}", a_kind, ex.what());
            return;
        }
        g_busy = true;
        Send(std::move(ctx), a_kind);
    }

    // ---- memories and world knowledge --------------------------------------------------------------------------
    void FlushBurst(bool a_force)
    {
        std::vector<Line> burst;
        std::vector<std::uint32_t> followerRefs;
        {
            std::scoped_lock lock(g_lock);
            if (g_burst.empty()) return;
            if (!a_force && Clock::now() - g_burstLast < 60s && g_burst.size() < 12) return;
            burst.swap(g_burst);
            for (const auto& f : g_followers) followerRefs.push_back(f.ref);
        }
        if (!Flag("wcRemember") || !PublicAddMemory) return;
        Util::Spawn("WorldChat.cpp:3027 worker", [burst = std::move(burst), followerRefs = std::move(followerRefs)]() {
            std::string text = "In the world chat:";
            const auto start = burst.size() > 10 ? burst.size() - 10 : 0;
            std::set<std::string> speakers;
            for (std::size_t i = start; i < burst.size(); ++i) {
                text += "\n" + (burst[i].who.empty() ? "[" + std::string(TypeTag(burst[i].type)) + "] " : burst[i].who + ": ") + Readable(burst[i]);
                if (!burst[i].who.empty() && !burst[i].player && burst[i].group != "divine") speakers.insert(burst[i].who);
            }
            std::set<std::uint32_t> owners(followerRefs.begin(), followerRefs.end());
            for (const auto& name : speakers) {
                if (const auto found = FindActor(name); found && found->second) owners.insert(found->second);
            }
            int stored = 0;
            for (const auto id : owners) {
                if (id && PublicAddMemory(id, text.c_str(), 0.3f, "EXPERIENCE", "", "", "[\"world_chat\"]", "[]") > 0) ++stored;
            }
            logger::info("World chat: remembered by {} of {} ({} line(s))", stored, owners.size(), burst.size() - start);
        });
    }

    // wcAware / wcLore as SkyrimNet world knowledge, found again by display name. Worker thread.
    std::mutex g_knowledgeLock;   // one sync at a time: two at once would both add

    void EnsureKnowledge()
    {
        if (!PublicGetWorldKnowledge || !PublicAddWorldKnowledge || !PublicRemoveWorldKnowledge) return;
        Util::Spawn("WorldChat.cpp:3053 worker", []() {
            std::scoped_lock knowledge(g_knowledgeLock);
            for (int i = 0; i < 60 && PublicIsMemorySystemReady && !PublicIsMemorySystemReady(); ++i) std::this_thread::sleep_for(1s);
            const bool on = On() && Available();
            const bool aware = on && Flag("wcAware");
            const bool lore = aware && Flag("wcLore");
            // All of it: SkyrimNet lists the first maxCount entries in its own order, and with a big knowledge pack
            // installed ours were past the first 1000, so they were never found and were added again on every load.
            json list;
            try {
                list = json::parse(PublicGetWorldKnowledge(1000000));
            } catch (...) {
                return;
            }
            if (!list.is_array()) list = list.value("entries", json::array());
            // What NPCs actually get, to check against when the list seems to lack ours (always-injected ones, and the
            // lore by a search for it).
            const auto present = [](const char* a_name) {
                int count = 0;
                if (!PublicGetWorldKnowledgeForActor) return count;
                std::set<std::string> seen;
                for (const char* query : { "", "world chat Dwemer resonators" }) {
                    try {
                        const auto got = json::parse(PublicGetWorldKnowledgeForActor(0x14, 500, query));
                        if (!got.is_array()) continue;
                        for (const auto& e : got) {
                            if (e.is_object() && e.value("display_name", std::string{}) == a_name &&
                                seen.insert(e.value("content", std::string{})).second) ++count;
                        }
                    } catch (...) {}
                }
                return count;
            };
            // Ours by name, or by the start of any text an earlier version wrote (entries added before the name was
            // read back, or by a version whose text differed), so no copy is left behind to repeat in every prompt.
            const auto ours = [](const json& a_e, const char* a_name, std::initializer_list<const char*> a_starts) {
                if (!a_e.is_object()) return false;
                if (a_e.value("display_name", std::string{}) == a_name || a_e.value("displayName", std::string{}) == a_name) return true;
                const auto content = a_e.value("content", std::string{});
                for (const char* start : a_starts) {
                    if (content.starts_with(start)) return true;
                }
                return false;
            };
            const auto sync = [&](const char* a_name, const char* a_content, bool a_always, bool a_want, std::initializer_list<const char*> a_starts) {
                bool have = false;
                int removed = 0;
                for (const auto& e : list) {
                    if (!ours(e, a_name, a_starts)) continue;
                    const bool same = e.value("content", std::string{}) == a_content && e.value("always_inject", a_always) == a_always;
                    if (a_want && !have && same) {
                        have = true;
                        continue;
                    }
                    if (PublicRemoveWorldKnowledge(e.value("id", 0))) ++removed;
                }
                if (removed) logger::info("World chat: {} old or extra world knowledge '{}' entr{} removed", removed, a_name, removed == 1 ? "y" : "ies");
                if (a_want && !have) {
                    if (const int there = removed ? 0 : present(a_name); there > 0) {   // there, but not in the list: add no more
                        logger::warn("World chat: SkyrimNet gives NPCs {} world knowledge '{}' entr{} but did not list {}, so none is added; "
                                     "remove extra copies on SkyrimNet's World Knowledge page", there, a_name, there == 1 ? "y" : "ies", there == 1 ? "it" : "them");
                        return;
                    }
                    const int id = PublicAddWorldKnowledge(a_content, "", a_always, 0.8f, a_name);
                    logger::info("World chat: world knowledge '{}' {}", a_name, id > 0 ? "added" : "refused");
                }
            };
            int ourCount = 0;
            for (const auto& e : list) {
                if (e.is_object() && (e.value("display_name", std::string{}) == kAwareName || e.value("display_name", std::string{}) == kLoreName)) ++ourCount;
            }
            logger::debug("World chat: SkyrimNet lists {} world knowledge entries, {} of them World chat's", list.size(), ourCount);
            sync(kAwareName, kAware, true, aware, { "Across Skyrim, its notable people", "Skyrim's notable people (jarls", "Skyrim has a world chat" });
            sync(kLoreName, kLore, false, lore, { "The world chat runs" });
        });
    }

    // After a load: members already dead in this game (killed before World chat was installed, or while it was off)
    // leave the channel. SkyrimNet knows where each actor is (PublicSearchActors); the game says whether it is dead.
    void CheckDead()
    {
        if (!PublicSearchActors) return;
        std::vector<std::string> names;
        {
            std::scoped_lock lock(g_lock);
            for (const auto& m : g_seeded) {
                if (m.group != "divine") names.push_back(m.name);
            }
            for (const auto& m : g_met) names.push_back(m.name);
        }
        Util::Spawn("WorldChat.cpp:3143 worker", [names = std::move(names)]() {
            for (int i = 0; i < 60 && PublicIsMemorySystemReady && !PublicIsMemorySystemReady(); ++i) std::this_thread::sleep_for(1s);
            std::vector<std::pair<std::string, std::uint32_t>> found;
            for (const auto& name : names) {
                if (!g_worldReady.load()) return;
                if (const auto a = FindActor(name); a && a->second) found.emplace_back(name, a->second);
            }
            Util::RunOnGameThread([found = std::move(found)]() {
                int dead = 0;
                for (const auto& [name, id] : found) {
                    auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (!actor || !actor->IsDead()) continue;
                    std::scoped_lock lock(g_lock);
                    if (g_dead.insert(Util::Lower(name)).second) ++dead;
                }
                if (dead) logger::info("World chat: {} member(s) already dead in this game left the channel", dead);
                RebuildRoster();
            });
        });
    }

    // ---- world events ------------------------------------------------------------------------------------------
    void AddEvent(std::string a_text)
    {
        std::scoped_lock lock(g_lock);
        if (!g_events.empty() && g_events.back() == a_text) return;
        g_events.push_back(a_text);
        while (g_events.size() > 12) g_events.pop_front();
        g_newEvents.push_back(std::move(a_text));
        while (g_newEvents.size() > 4) g_newEvents.pop_front();
    }

    std::unordered_map<std::string, Clock::time_point> g_questSeen;

    // An occupation for a Hardcore announcement, as WoW names a class: from the person's role in the channel, what
    // they sell or teach, or their class; "Citizen" when nothing says more.
    std::string Occupation(RE::TESNPC* a_base, const std::string& a_name)
    {
        std::string text;
        {
            std::scoped_lock lock(g_lock);
            for (const auto& m : g_roster) {
                if (Util::Lower(m.name) == Util::Lower(a_name)) text += " " + Util::Lower(m.role);
            }
            if (a_base) {
                if (const auto it = g_vendorInfo.find(a_base->GetFormID()); it != g_vendorInfo.end()) text += " " + Util::Lower(it->second.role);
            }
        }
        std::string cls = a_base && a_base->npcClass && a_base->npcClass->GetName() ? Util::GameText(a_base->npcClass->GetName()) : "";
        text += " " + Util::Lower(cls);
        static constexpr std::pair<const char*, const char*> kWords[] = { { "high king", "High King" }, { "jarl", "Jarl" },
            { "steward", "Steward" }, { "housecarl", "Housecarl" }, { "court wizard", "Court Wizard" }, { "thane", "Thane" },
            { "emissary", "Emissary" }, { "legate", "Legate" }, { "general", "General" }, { "daedric prince", "Daedric Prince" },
            { "bard", "Bard" }, { "blacksmith", "Blacksmith" }, { "smith", "Blacksmith" }, { "innkeeper", "Innkeeper" },
            { "alchemist", "Alchemist" }, { "priest", "Priest" }, { "carriage", "Carriage Driver" }, { "stablemaster", "Stablemaster" },
            { "sword for hire", "Sellsword" }, { "sellsword", "Sellsword" }, { "fence", "Fence" }, { "merchant", "Merchant" },
            { "trainer", "Trainer" }, { "vampire", "Vampire" }, { "assassin", "Assassin" }, { "thief", "Thief" },
            { "companion", "Companion" }, { "mage", "Mage" }, { "wizard", "Wizard" }, { "scholar", "Scholar" },
            { "hunter", "Hunter" }, { "farmer", "Farmer" }, { "miner", "Miner" }, { "guard", "Guard" }, { "soldier", "Soldier" },
            { "warrior", "Warrior" }, { "archer", "Archer" } };
        for (const auto& [word, title] : kWords) {
            if (text.find(word) != std::string::npos) return title;
        }
        return "Citizen";
    }

    // A WoW Hardcore style death announcement: "Nazeem the level 9 Redguard Merchant has been slain by Uthgerd the
    // Unbroken in Whiterun!" Game thread.
    std::string HardcoreLine(RE::Actor* a_victim, RE::TESNPC* a_base, const std::string& a_name, const std::string& a_killer)
    {
        std::string race;
        if (auto* r = a_victim->GetRace(); r && r->GetName() && *r->GetName()) race = Util::GameText(r->GetName());
        std::string place;
        auto* loc = a_victim->GetCurrentLocation();
        for (int i = 0; loc && place.empty() && i < 4; ++i, loc = loc->parentLoc) {
            if (loc->GetName() && *loc->GetName()) place = Util::GameText(loc->GetName());
        }
        std::string text = a_name + " the level " + std::to_string(a_victim->GetLevel()) + " " + (race.empty() ? "" : race + " ") +
                           Occupation(a_base, a_name) + (a_killer.empty() ? " has died" : " has been slain by " + a_killer);
        return text + (place.empty() ? "" : " in " + place) + "!";
    }

    void HandleSnEvent(const json& a_ev)
    {
        const auto type = Str(a_ev, "type");
        const auto data = DataOf(a_ev);
        const auto origin = static_cast<RE::FormID>(U64(a_ev, "originatingActorFormId"));
        const auto target = static_cast<RE::FormID>(U64(a_ev, "targetActorFormId"));
        const auto player = Util::PlayerName();

        if (type == "dialogue" || type == "dialogue_player_text" || type == "dialogue_player_stt") {
            const RE::FormID other = origin == kPlayer ? target : target == kPlayer ? origin : 0;
            auto* actor = other ? RE::TESForm::LookupByID<RE::Actor>(other) : nullptr;
            auto* base = actor ? actor->GetActorBase() : nullptr;
            if (!base || !base->IsUnique() || actor->IsPlayerRef()) return;
            const char* raw = actor->GetName();
            if (!raw || !*raw) return;
            const auto name = Util::GameText(raw);
            std::scoped_lock lock(g_lock);
            const auto key = Util::Lower(name);
            for (const auto& m : g_seeded) {
                if (Util::Lower(m.name) == key) return;
            }
            std::erase_if(g_met, [&](const Member& m) { return Util::Lower(m.name) == key; });
            g_met.insert(g_met.begin(), { name, "someone " + player + " has met", "met", base->GetFormID() });
            if (g_met.size() > 40) g_met.resize(40);
            return;
        }
        if (type == "death") {
            auto* victim = origin ? RE::TESForm::LookupByID<RE::Actor>(origin) : nullptr;
            auto* base = victim ? victim->GetActorBase() : nullptr;
            if (!base || !base->IsUnique() || victim->IsPlayerRef()) return;
            const char* raw = victim->GetName();
            if (!raw || !*raw) return;
            const auto name = Util::GameText(raw);
            std::string killer;
            if (auto* k = target ? RE::TESForm::LookupByID<RE::Actor>(target) : nullptr) killer = k->IsPlayerRef() ? player : Util::GameText(k->GetName() ? k->GetName() : "");
            const bool member = !GroupOf(name).empty();
            if (member) {
                std::scoped_lock lock(g_lock);
                g_dead.insert(Util::Lower(name));
            }
            logger::info("World chat: {} died{}", name, member ? " (leaves the channel)" : "");
            // A death is a spoiler: unless wcEventDeaths is on, a member only "left the channel" and nobody talks of it.
            if (!Flag("wcEventDeaths")) {
                if (member) Post(Line{ "", name + " left the channel.", false, "", "", "system" });
                return;
            }
            Post(Line{ "", HardcoreLine(victim, base, name, killer), false, "", "", "hardcore" });
            AddEvent(name + (killer.empty() ? " died." : " was killed by " + killer + "."));
            return;
        }
        // SNC:SN-WORLD-EVENTS: SkyrimNet event types (and data fields) World chat reacts to.
        if (type == "quest_start_stop" || type == "quest_stage") {
            const auto quest = Str(data, "quest");
            if (quest.empty() || Util::Lower(quest).starts_with("misc")) return;
            const bool started = Has(data, "started") && data["started"].is_boolean() && data["started"].get<bool>();
            if (type == "quest_start_stop" && !started) {   // a deed: the player and the party finished it
                bool fresh = false;
                {
                    std::scoped_lock lock(g_lock);
                    fresh = g_questsDone.insert(Util::Lower(quest)).second;
                }
                if (fresh) TellPartyDeed("finished \"" + quest + "\"", 5, 3);
            }
            // A quest taken up or moving on is the player's own business: nobody in the channel could know it. Only one
            // done is heard of (with wcDeeds, as the deed's news above).
            if (!Flag("wcEventQuests") || type == "quest_stage" || started || Flag("wcDeeds")) return;
            const auto now = Clock::now();
            if (auto it = g_questSeen.find(quest); it != g_questSeen.end() && now - it->second < 10min) return;
            g_questSeen[quest] = now;
            AddEvent(player + " finished the quest \"" + quest + "\".");
            return;
        }
        if (type == "dragon_soul") {
            auto dragon = Str(data, "dragon_name");
            if (dragon.empty()) dragon = "a dragon";
            if (Flag("wcDeeds")) {   // the Dragonborn's deed alone; TellDeed tells it to the prompt as well
                TellDeed({ player }, { 4 }, player + " absorbed the soul of " + dragon + " (+4 renown).");
                return;
            }
            if (!Flag("wcEventDragonSouls")) return;
            AddEvent(player + " absorbed the soul of " + dragon + ".");
        }
    }

    // An NPC asked in a talk ("tell your mother in the world chat...") posts in World or whispers someone, through
    // SkyrimNet's action system: the dialogue model picks the action and writes the message. Posted from the clock.
    std::string ResolveName(const std::string& a_typed);

    // ---- What the followers see of the world chat ------------------------------------------------------------------
    // The followers with the player see what the player writes on the resonator and what is written to them: the
    // player's posts and whispers, the answers to a post of theirs, posts that name them, whispers to them, news about
    // them. Gathered for a moment (an exchange is one event, not one per line), then registered as a SkyrimNet event
    // of World chat's own type, in the recent events of those followers and the player only (audienceStrict), which
    // the followers may react to on their own (allowReaction; SkyrimNet's Events page has a row for the type, where
    // the player can turn reactions down). Without event types (API before v18), a persistent_generic event with the
    // same audience. wcFollowersSee.
    constexpr auto kSeenEvent = "snchatbox_world_seen";
    std::atomic_bool g_seenType = false;
    std::vector<std::string> g_seen;   // g_lock
    Clock::time_point g_seenFirst{}, g_seenLast{};

    void RegisterSeenEvent()
    {
        if (!PublicRegisterEventSchema || !PublicGetVersion || PublicGetVersion() < 18) return;
        g_seenType = PublicRegisterEventSchema(kSeenEvent, "World chat seen (SNChatbox)",
            "What the player wrote on the world chat, or read there written to them, with their followers beside them",
            R"json([{"name":"data","type":0,"required":true,"description":"What was written in the world chat"}])json",
            R"json({"recent_events":"{{data}} ({{time_desc}})","raw":"{{data}}","compact":"{{data}}","verbose":"{{data}}"})json",
            R"json({"audienceStrict":true,"allowReaction":true})json");
        logger::info("World chat: the '{}' event type {}", kSeenEvent, g_seenType.load() ? "is registered (followers see the player's world chat)" : "was not registered");
    }

    // A posted line the followers should see, in their words, or "" (one not for them). g_lock not held.
    std::string SeenText(const Line& a_line, const std::string& a_kind)
    {
        if (a_line.type == "system" || a_line.type == "hardcore" || a_line.type == "npc") return {};
        const auto player = Util::PlayerName();
        const auto said = "\"" + Readable(a_line) + "\"";
        if (a_line.player) {
            if (!a_line.with.empty()) return player + " whispered to " + a_line.with + " through the world chat: " + said;
            return player + " wrote in the world chat [" + TypeTag(a_line.type) + "]: " + said;
        }
        if (!a_line.with.empty()) return a_line.who + " whispered to " + player + " through the world chat: " + said;
        const bool named = Names(Util::Lower(a_line.text), player);
        if (a_line.who.empty()) return named ? "The world chat's Network announced: " + said : std::string{};
        if (a_kind == "asked") {   // a follower who posted when asked did it in front of everyone already
            std::scoped_lock lock(g_lock);
            for (const auto& f : g_followers) {
                if (Util::Lower(f.name) == Util::Lower(a_line.who)) return {};
            }
        }
        if (a_kind == "player" || named) return "In the world chat, " + a_line.who + " wrote to " + player + ": " + said;
        return {};
    }

    void NoteSeen(const Line& a_line, const std::string& a_kind)
    {
        if (!Flag("wcFollowersSee") || !PublicRegisterEvent) return;
        auto text = SeenText(a_line, a_kind);
        if (text.empty()) return;
        std::scoped_lock lock(g_lock);
        if (g_followers.empty()) return;
        const auto now = Clock::now();
        if (g_seen.empty()) g_seenFirst = now;
        g_seenLast = now;
        g_seen.push_back(std::move(text));
    }

    // Tick: the gathered lines out as one event, once the exchange has gone quiet (25 s), ran long (60 s) or grew (6).
    void FlushSeen()
    {
        std::string data;
        std::vector<std::uint32_t> audience;
        {
            std::scoped_lock lock(g_lock);
            if (g_seen.empty()) return;
            const auto now = Clock::now();
            if (now - g_seenLast < 25s && now - g_seenFirst < 60s && g_seen.size() < 6) return;
            for (const auto& s : g_seen) data += (data.empty() ? "" : "\n") + s;
            g_seen.clear();
            for (const auto& f : g_followers) {
                if (f.ref) audience.push_back(f.ref);
            }
        }
        if (audience.empty() || !PublicRegisterEvent) return;
        Util::Spawn("WorldChat.cpp:3390 worker", [data = std::move(data), audience = std::move(audience)]() {
            const bool own = g_seenType.load();
            const auto content = Util::Dump(json{ { own ? "data" : "line", data } });
            const int id = PublicRegisterEvent(own ? kSeenEvent : "persistent_generic", content.c_str(), 0x14, 0, audience.data(),
                static_cast<std::uint32_t>(audience.size()));
            logger::info("World chat: {} follower(s) saw the world chat ({} line(s)){}", audience.size(),
                std::count(data.begin(), data.end(), '\n') + 1, id ? "" : "; SkyrimNet stored nothing");
        });
    }

    // ---- Saying it out loud ------------------------------------------------------------------------------------------
    // Now and then (wcTalkChance, % of the posts that qualify, at most one in 90 s) a post is brought up out loud in
    // ordinary SkyrimNet dialogue: someone of the channel beside the player who just posted talks about their own post to
    // those around, or another person beside them (a follower, a named NPC close by) points out that they saw it; for
    // the player's own post, one of those beside the player brings it up with them. Through a SkyrimNet event type of
    // World chat's own that makes its originator speak at once (directed "speak", API v20+), never stored; the
    // submodule user_final_instructions/0170_snchatbox_world_cue.prompt prints it in that turn's prompt.
    constexpr auto kCueEvent = "snchatbox_world_cue";
    std::atomic_bool g_cueType = false;
    Clock::time_point g_lastCue{};

    void RegisterCueEvent()
    {
        if (!PublicRegisterEventSchema || !PublicGetVersion || PublicGetVersion() < 20) return;
        const auto flags = PublicGetVersion() >= 21 ? R"json({"ephemeral":true,"shortLived":false,"directed":"speak","staleOnPlayerSpeech":true})json"
                                                    : R"json({"ephemeral":true,"shortLived":false,"directed":"speak"})json";
        g_cueType = PublicRegisterEventSchema(kCueEvent, "World chat cue (SNChatbox)",
            "A private cue: the speaker brings up a world chat post out loud now (their own, or one they saw)",
            R"json([{"name":"data","type":0,"required":true,"description":"The post and who brings it up"}])json",
            R"json({"recent_events":"{{data}}","raw":"{{data}}","compact":"{{data}}","verbose":"{{data}}"})json", flags);
        logger::info("World chat: the '{}' event type {}", kCueEvent, g_cueType.load() ? "is registered (posts can come up in talk)" : "was not registered");
    }

    // A world post just went out. Game-thread or worker; takes g_lock.
    void MaybeTalkAbout(const Line& a_line)
    {
        if (!g_cueType.load() || !PublicRegisterEvent || !a_line.with.empty() || a_line.who.empty() || a_line.group == "divine") return;
        if (a_line.type == "system" || a_line.type == "hardcore" || a_line.type == "news") return;
        const float chance = Num("wcTalkChance");
        if (chance <= 0.0f) return;
        const auto player = Util::PlayerName();
        const auto said = "[" + std::string(TypeTag(a_line.type)) + "] \"" + Readable(a_line) + "\"";
        std::string text;
        std::uint32_t speaker = 0, target = 0;
        {
            std::scoped_lock lock(g_lock);
            const auto now = Clock::now();
            if (now - g_lastCue < 90s) return;
            std::vector<std::pair<std::string, RE::FormID>> beside;   // ("near" is a Windows macro) followers first, then the named people close by
            for (const auto& f : g_followers) {
                if (f.ref) beside.emplace_back(f.name, f.ref);
            }
            for (const auto& n : g_nearbyRefs) {
                if (n.second) beside.push_back(n);
            }
            if (beside.empty()) return;
            const auto poster = std::find_if(beside.begin(), beside.end(), [&](const auto& n) { return Util::Lower(n.first) == Util::Lower(a_line.who); });
            if (!a_line.player && poster == beside.end()) return;   // only posts by the player or someone beside them
            if (Rand(0.0f, 100.0f) >= chance) return;
            std::vector<std::pair<std::string, RE::FormID>> others;
            for (const auto& n : beside) {
                if (Util::Lower(n.first) != Util::Lower(a_line.who)) others.push_back(n);
            }
            if (a_line.player) {
                if (others.empty()) return;
                const auto& o = others[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(std::min<std::size_t>(others.size(), 3)) - 0.001f))];
                speaker = o.second;
                target = 0x14;
                text = player + ", right here with " + o.first + ", just posted in the world chat " + said + ". " + o.first +
                       " saw it on their own resonator and brings it up with " + player + " now, in a line or two of their own.";
            } else if (others.empty() || Rand(0.0f, 1.0f) < 0.5f) {
                speaker = poster->second;
                text = a_line.who + " just posted in the world chat " + said + ", and now mentions it out loud to those around, in a line "
                       "or two of their own (what they posted and why), as people bring up something they just wrote.";
            } else {
                const auto& o = others[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(others.size()) - 0.001f))];
                speaker = o.second;
                target = poster->second;
                text = a_line.who + ", right here with " + o.first + ", just posted in the world chat " + said + ". " + o.first +
                       " saw it on their own resonator and points it out to " + a_line.who + " now, in a line or two of their own.";
            }
            g_lastCue = now;
        }
        Util::Spawn("WorldChat.cpp:3473 worker", [text = std::move(text), speaker, target]() {
            const auto content = Util::Dump(json{ { "data", text } });
            const std::uint32_t audience[] = { speaker };
            PublicRegisterEvent(kCueEvent, content.c_str(), speaker, target, audience, 1);
            logger::info("World chat: a post comes up in talk ({:08X}{})", speaker, target ? std::format(" to {:08X}", target) : std::string{});
        });
    }

    // ---- The world chat action ---------------------------------------------------------------------------------------
    // An NPC asked in a talk messages the world chat: a post in World (with a picture of their own if they want, the
    // words beside it), or a whisper to one person anywhere. a_p: message, to, picture (an id of theirs, or words of
    // the feeling it shows). False when there is nothing to send.
    bool AskedPost(RE::Actor* a_actor, const json& a_p)
    {
        if (!a_actor || !g_worldReady.load()) return false;
        const char* raw = a_actor->GetName();
        if (!raw || !*raw) return false;
        const auto who = Util::GameText(raw);
        const auto str = [&](const char* a_key) { const auto it = a_p.find(a_key); return it != a_p.end() && it->is_string() ? Util::Trim(it->get<std::string>()) : std::string{}; };
        auto message = str("message");
        auto to = str("to");
        auto want = Util::Lower(str("picture"));
        if (want == "none" || want == "no" || want == "nothing") want.clear();
        if (message.size() > 400) message.resize(400);
        const auto player = Util::PlayerName();
        const auto low = Util::Lower(to);
        if (low == "none" || low == "nobody" || low == "everyone" || low == "world" || low == "all") to.clear();
        const bool toYou = !to.empty() && (Util::Lower(to) == Util::Lower(player) || Util::Lower(to) == "player" || Util::Lower(to) == "you" ||
                                           Util::Lower(to) == "dragonborn");
        if (!to.empty() && !toYou) to = ResolveName(to);
        if (Util::Lower(to) == Util::Lower(who)) to.clear();
        // A picture (World posts only): their picture of that id, or the one whose id or description best matches the
        // words given ("smug", "laughing"), else their first.
        std::string pic;
        if (!want.empty() && to.empty() && !toYou && Flag("wcPictures")) {
            const auto pics = Pictures::Of(who);
            int best = -1;
            for (const auto& p : pics) {
                if (Util::Lower(p.id) == want) { pic = p.file; break; }
                int score = 0;
                const auto text = Util::Lower(p.id + " " + p.description);
                for (const auto& w : Words(want)) if (w.size() > 2 && text.find(w) != std::string::npos) ++score;
                if (score > best) { best = score; pic = p.file; }
            }
            if (pic.empty()) logger::info("World chat: {} has no picture to post yet", who);
        }
        if (message.empty() && pic.empty()) return false;
        Line line{ who, message, false, "asked" };
        line.pic = pic;
        if (toYou) line.with = who;                    // to you: like any whisper to you
        else if (!to.empty()) { line.with = to; line.type = "npc"; }
        else line.type = TypeFromText(message).empty() ? "chat" : TypeFromText(message);
        logger::info("World chat: {}, asked in a talk, {} ({} chars{})", who,
            toYou ? "whispers to you" : to.empty() ? "posts in World" : "whispers to " + to, message.size(), pic.empty() ? "" : ", with a picture");
        std::scoped_lock lock(g_lock);
        const auto now = Clock::now();
        Enqueue(Pending{ now + std::chrono::duration_cast<Clock::duration>(Seconds(Rand(1.0f, 3.0f))), line, "asked", true, true });
        if (line.type == "npc") {
            g_askedAnswers.push_back({ to, who, now + std::chrono::duration_cast<Clock::duration>(Seconds(Rand(10.0f, 25.0f))) });
            while (g_askedAnswers.size() > 4) g_askedAnswers.pop_front();
        }
        return true;
    }

    // ---- What an NPC recalls of the world chat in a talk (1.13.0) ------------------------------------------------
    // SkyrimNet's character bio of the speaker gets a part, prompts/submodules/character_bio/7150_snchatbox_world_recall,
    // that calls snchatbox_world_recall(actorUUID, render_mode): their own posts (wcRecallOwn of the 50 kept), what was
    // written to or about them, whispers with the player, and the channel's latest lines (wcRecallChannel). In 1.12.0 an
    // NPC who had posted "women are being snatched, come to Bee and Barb" did not know it when asked there: only a
    // memory of mixed lines was stored, and SkyrimNet did not pick it.
    std::string WhenText(int a_day, int a_today)
    {
        const int d = a_today - a_day;
        return d <= 0 ? "today" : d == 1 ? "yesterday" : d < 7 ? std::to_string(d) + " days ago" : d < 30 ? "weeks ago" : "long ago";
    }
    std::string RecallText(const std::string& a_name, bool a_full)   // g_lock held
    {
        if (!Flag("wcRecall")) return {};
        const auto key = Util::Lower(a_name);
        const auto num = [](const char* k, int d, int lo, int hi) {
            const auto v = Config::Get(k);
            return std::clamp(v.is_number() ? v.get<int>() : d, lo, hi);
        };
        const int ownMax = a_full ? num("wcRecallOwn", 20, 0, 50) : std::min(6, num("wcRecallOwn", 20, 0, 50));
        const int chanMax = a_full ? num("wcRecallChannel", 15, 0, 40) : std::min(5, num("wcRecallChannel", 15, 0, 40));
        const int aboutMax = a_full ? 10 : 3;
        const int today = GameDay();
        const auto player = Util::PlayerName();
        std::string out;
        if (const auto it = g_own.find(key); it != g_own.end() && !it->second.empty() && ownMax > 0) {
            out += "What " + a_name + " wrote in the world chat themselves, oldest first (they remember writing it, and what they asked for or offered there still stands unless it was settled):\n";
            const auto& own = it->second;
            for (std::size_t i = own.size() > static_cast<std::size_t>(ownMax) ? own.size() - ownMax : 0; i < own.size(); ++i) {
                out += "- [" + WhenText(own[i].day, today) + ", " + TypeTag(own[i].type) + "] " + own[i].text + "\n";
            }
        }
        std::vector<const Line*> about;   // to or about them in the log, newest last
        std::set<const Line*> listed;
        for (auto it = g_log.rbegin(); it != g_log.rend() && static_cast<int>(about.size()) < aboutMax; ++it) {
            if (Util::Lower(it->who) == key) continue;
            const auto low = Util::Lower(it->text + " " + it->cap);
            const bool named = Names(low, a_name) || low.find("@" + key) != std::string::npos;
            const bool answers = it->re && Util::Lower(it->reWho) == key;
            const bool news = std::any_of(it->subjects.begin(), it->subjects.end(), [&](const std::string& n) { return Util::Lower(n) == key; });
            if (named || answers || news) about.push_back(&*it);
        }
        if (!about.empty()) {
            out += "Written to or about " + a_name + " there lately:\n";
            for (auto it = about.rbegin(); it != about.rend(); ++it) {
                const auto* l = *it;
                out += "- " + (l->player ? player : l->who.empty() ? std::string("The Network") : l->who) + ": " + Readable(*l) + "\n";
                listed.insert(l);
            }
        }
        std::vector<const Line*> whispers;
        for (auto it = g_whispers.rbegin(); it != g_whispers.rend() && whispers.size() < 6; ++it) {
            if (it->type == "npc") continue;
            if (Util::Lower(it->with) == key) whispers.push_back(&*it);
        }
        if (!whispers.empty()) {
            out += "Private whispers between " + a_name + " and " + player + " (no one else read them):\n";
            for (auto it = whispers.rbegin(); it != whispers.rend(); ++it) {
                out += "- " + std::string((*it)->player ? player : a_name) + ": " + (*it)->text + "\n";
            }
        }
        if (chanMax > 0 && !g_log.empty()) {
            std::vector<const Line*> latest;
            for (auto it = g_log.rbegin(); it != g_log.rend() && static_cast<int>(latest.size()) < chanMax; ++it) {
                if (it->type == "system" || listed.contains(&*it) || Util::Lower(it->who) == key) continue;
                latest.push_back(&*it);
            }
            if (!latest.empty()) {
                out += "The latest in the world chat, which everyone with a resonator reads (oldest first):\n";
                for (auto it = latest.rbegin(); it != latest.rend(); ++it) {
                    const auto* l = *it;
                    out += "- [" + std::string(TypeTag(l->type.empty() ? "chat" : l->type)) + "] " +
                           (l->player ? player : l->who.empty() ? std::string("The Network") : l->who) + ": " + Readable(*l) + "\n";
                }
            }
        }
        return out;
    }
    void RegisterRecall()
    {
        if (!PublicRegisterDecoratorArgs || !PublicUUIDToFormID) return;
        const bool ok = PublicRegisterDecoratorArgs("snchatbox_world_recall",
            "SNChatbox: what this character wrote in the world chat, what was written to or about them, and the channel's latest lines",
            [](const char* a_args) -> std::string {
                try {
                    const auto args = json::parse(a_args ? a_args : "[]");
                    if (args.empty() || !args[0].is_number() || !On()) return {};
                    const auto fid = PublicUUIDToFormID(args[0].get<std::uint64_t>());
                    if (!fid || fid == 0x14) return {};
                    const bool full = args.size() < 2 || !args[1].is_string() || args[1].get<std::string>() == "full";
                    std::string name;
                    {
                        std::scoped_lock lock(g_refNamesMx);
                        if (const auto it = g_refNames.find(fid); it != g_refNames.end()) name = it->second;
                    }
                    if (name.empty() && PublicGetActorNameByUUID) name = PublicGetActorNameByUUID(args[0].get<std::uint64_t>());   // beyond the eight nearest (SkyrimNet gives UTF-8)
                    if (name.empty()) return {};
                    std::scoped_lock lock(g_lock);
                    return RecallText(name, full);
                } catch (...) {
                    return {};
                }
            });
        logger::info("World chat: {} (NPCs recall the world chat in a talk)", ok ? "the 'snchatbox_world_recall' decorator is registered" : "the recall decorator could not be registered");
    }

    void RegisterAction()
    {
        // SkyrimNet's plugin API 22 (Actions v2): the action is the bundle's actions/messageworldchat.yaml, run by this
        // native handler; registering it as a CPP action too would replace the file's action of the same name. A v1 CPP
        // action is checked at medium risk, which "I'll do it" or "patience" never passed, and it could not post a picture.
        if (PublicRegisterNativeActionHandler && PublicUUIDToFormID && PublicGetVersion && PublicGetVersion() >= 22) {
            const bool ok = PublicRegisterNativeActionHandler("SNChatbox.MessageWorldChat",
                [](std::uint64_t a_uuid) { return PublicUUIDToFormID(a_uuid) != 0x14 && On() && Available() && Flag("wcAsked"); },
                [](std::uint64_t a_uuid, const char* a_params) {
                    const auto fid = PublicUUIDToFormID(a_uuid);
                    auto* actor = fid ? RE::TESForm::LookupByID<RE::Actor>(fid) : nullptr;
                    if (!actor || actor->IsPlayerRef()) return false;
                    json p;
                    try { p = json::parse(a_params ? a_params : "{}"); } catch (...) { return false; }
                    bool ok = false;
                    Util::Safely("The MessageWorldChat action", [&] { ok = AskedPost(actor, p); });
                    return ok;
                });
            // The speaker's own pictures as the action's picture choices: {{ snchatbox_pictures(npc.UUID) }}.
            const bool pics = PublicRegisterDecoratorArgs && PublicRegisterDecoratorArgs("snchatbox_pictures",
                "SNChatbox: the speaker's own meme pictures, as the world chat action's picture choices",
                [](const char* a_args) -> std::string {
                    json out = json::array();
                    try {
                        const auto args = json::parse(a_args ? a_args : "[]");
                        if (args.empty() || !args[0].is_number()) return out.dump();
                        const auto fid = PublicUUIDToFormID(args[0].get<std::uint64_t>());
                        std::string name;
                        {
                            std::scoped_lock lock(g_refNamesMx);
                            if (const auto it = g_refNames.find(fid); it != g_refNames.end()) name = it->second;
                        }
                        if (name.empty()) return out.dump();
                        for (const auto& p : Pictures::Of(name)) out.push_back({ { "value", p.id }, { "label", p.description } });
                    } catch (...) {}
                    return out.dump();
                });
            logger::info("World chat: the 'MessageWorldChat' action {} (Actions v2: actions/messageworldchat.yaml{})",
                ok ? "is handled" : "could not be handled", pics ? ", the speaker's pictures as its choices" : "");
            return;
        }
        if (!PublicRegisterCPPAction) return;
        const char* schema = R"({"type":"object","properties":{)"
                             R"("message":{"type":"string","description":"What to write, in your own voice, as short as a chat message."},)"
                             R"("to":{"type":"string","description":"The one person to whisper it to privately (a name), or empty to post it in World for everyone."}},)"
                             R"("required":["message"]})";
        const bool ok = PublicRegisterCPPAction("MessageWorldChat",
            "Send a message through the world chat right now: post it in World for everyone, or whisper it privately to one "
            "person, wherever they are (even far away). Use it when asked to message someone, or when you want to tell "
            "someone who is not here.",
            [](RE::Actor* a_actor) { return a_actor && !a_actor->IsPlayerRef() && On() && Available() && Flag("wcAsked"); },
            [](RE::Actor* a_actor, std::string a_params) {
                json p;
                try { p = json::parse(a_params); } catch (...) { return false; }
                bool ok = false;
                Util::Safely("The MessageWorldChat action", [&] { ok = AskedPost(a_actor, p); });
                return ok;
            },
            // No tags: SkyrimNet reads a tag as one of its own tag groups, and an unknown one ("world_chat" before 1.11.0)
            // made the action ineligible for everyone ("Tag 'world_chat' not found in ActionLibrary").
            "dialogue", "CPP", 50, schema, "", "", "");
        logger::info("World chat: the '{}' action {}", "MessageWorldChat", ok ? "is registered (NPCs can message the world chat when asked)" : "was not registered");
    }

    void RegisterCallbacks()
    {
        RegisterAction();
        RegisterRecall();
        RegisterSeenEvent();
        RegisterCueEvent();
        if (!PublicRegisterEventCallback) return;
        for (const char* type : { "dialogue", "dialogue_player_text", "dialogue_player_stt", "death", "quest_start_stop",
                 "quest_stage", "dragon_soul" }) {
            PublicRegisterEventCallback(type, [](const char* a_json) {
                if (!a_json || !g_worldReady.load()) return;
                try {
                    auto ev = json::parse(a_json);
                    std::scoped_lock lock(g_lock);
                    g_snEvents.push_back(std::move(ev));
                    while (g_snEvents.size() > 200) g_snEvents.pop_front();
                } catch (...) {}
            });
        }
    }

    // ---- Reactions by the people of the channel ---------------------------------------------------------------------
    // Every few minutes (sooner after the player posts) the model reads the posts written since the last pass (with a
    // few before them for context) and a dozen people of the channel, and says who likes, loves or dislikes which,
    // each with a reason from who they are: most posts get nothing (1.12.0: before, every reader was pushed to react,
    // so ordinary posts drew likes and dislikes, and older posts were shown again each pass and kept collecting them).
    // The reactions then come in one by one over the next minutes, not all at once. Hype: a reader who loves a post
    // usually boosts it from their day's hype (one boost a day each); a plain like now and then, on a post many like.
    constexpr auto kReactPrompt = "snchatbox_world_reactions";
    std::atomic<bool> g_reacting{ false };
    Clock::time_point g_nextReactions = Clock::time_point::max();
    std::uint32_t g_reactedUpTo = 0;   // the newest post the last pass saw

    struct QueuedReaction
    {
        Clock::time_point due;
        std::string who;
        std::uint32_t id = 0;
        int value = 0;   // +1 like, -1 dislike, 0 neither, +2 love (a ❤️ that may bring hype)
        std::string emoji;
    };
    std::vector<QueuedReaction> g_reactQueue;   // g_lock

    void ScheduleReactions(float a_seconds)   // g_lock held
    {
        const auto at = Clock::now() + std::chrono::duration_cast<Clock::duration>(Seconds(a_seconds));
        g_nextReactions = std::min(g_nextReactions, at);
    }

    // "Name: like 3 | reason", "Name: love 2 | ...", "Name: dislike 5 | ..." or "Name: 😂 4 | ..." lines (1.13.0: any
    // reaction emoji in the word's place); a_readers' spellings. Only the numbers right after it count (a reason's
    // "150 gold" is no post). Reader, post number (1-based), value (2 a love), emoji.
    std::vector<std::tuple<std::string, int, int, std::string>> ParseReactions(const std::string& a_text, const std::vector<std::string>& a_readers)
    {
        std::vector<std::tuple<std::string, int, int, std::string>> out;
        std::istringstream in(a_text);
        std::string raw;
        while (std::getline(in, raw)) {
            auto line = Util::Trim(raw);
            while (!line.empty() && (line.front() == '-' || line.front() == '*' || line.front() == '>')) line = Util::Trim(line.substr(1));
            if (const auto bar = line.find('|'); bar != std::string::npos) line = Util::Trim(line.substr(0, bar));
            const auto colon = line.find(':');
            if (colon == std::string::npos || colon == 0) continue;
            auto who = Util::Trim(line.substr(0, colon));
            std::erase(who, '*');
            const auto rest = Util::Lower(Util::Trim(line.substr(colon + 1)));
            int value = 0;
            bool found = false;
            std::string emoji;
            std::size_t i = 0;
            for (const auto& [word, v] : { std::pair{ "dislike", -1 }, std::pair{ "love", 2 }, std::pair{ "like", 1 } }) {
                if (rest.starts_with(word)) {
                    value = v;
                    found = true;
                    i = std::strlen(word);
                    emoji = std::string(v < 0 ? kDislikeEmoji : v > 1 ? kLoveEmoji : kLikeEmoji);
                    break;
                }
            }
            if (!found) {
                for (const auto& [e, v] : kReactEmojis) {
                    if (rest.starts_with(e)) {
                        value = v;
                        found = true;
                        i = e.size();
                        emoji = std::string(e);
                        break;
                    }
                }
                if (!found && rest.starts_with("\u2764")) {   // ❤ without its variation selector
                    value = 1;
                    found = true;
                    i = std::string_view("\u2764").size();
                    emoji = std::string(kLoveEmoji);
                }
                if (found && emoji == kLoveEmoji) value = 2;
            }
            if (!found) continue;   // "none", or anything else
            std::string name;
            const auto key = Util::Lower(who);
            for (const auto& r : a_readers) {
                if (Util::Lower(r) == key) name = r;
            }
            if (name.empty()) {
                for (const auto& r : a_readers) {
                    if (Util::Lower(r).starts_with(key + " ")) name = name.empty() ? r : "?";
                }
            }
            if (name.empty() || name == "?") continue;
            while (i < rest.size()) {   // "3", "#3", "3, 5", "3 and 5"
                const char c = rest[i];
                if (std::isdigit(static_cast<unsigned char>(c))) {
                    int n = 0;
                    while (i < rest.size() && std::isdigit(static_cast<unsigned char>(rest[i]))) n = n * 10 + (rest[i++] - '0');
                    out.emplace_back(name, n, value, emoji);
                } else if (c == ' ' || c == ',' || c == '#' || c == '&') {
                    ++i;
                } else if (rest.compare(i, 3, "and") == 0) {
                    i += 3;
                } else {
                    break;
                }
            }
        }
        return out;
    }

    // g_lock held. A reaction that has come due: the like or dislike, and perhaps a boost. The page is told.
    void ApplyReaction(const QueuedReaction& a_r, std::vector<json>& a_states)
    {
        auto* l = LineById(a_r.id);
        if (!l || OwnPost(*l, a_r.who) || ReactOf(*l, a_r.who)) return;
        if (!SetReaction(*l, a_r.who, a_r.emoji)) return;
        logger::debug("World chat: {} reacts {} to post {}", a_r.who, a_r.emoji, a_r.id);
        if (a_r.value > 0 && Flag("wcFlare") && Flag("wcNpcHype")) {
            const int day = GameDay();
            const auto* m = MemberOf(a_r.who);
            const float chance = a_r.value > 1 ? 0.7f : l->likes >= 3 ? 0.08f : 0.0f;
            if (m && Flare::HypeSpent(a_r.who, day) == 0 && Rand(0.0f, 1.0f) < chance) {
                const int tier = TierOfMember(*m), left = Flare::HypeLeft(a_r.who, tier, day);
                std::vector<int> kinds, weights;
                for (int k = 0; k < Flare::BoostCount(); ++k) {
                    if (Flare::BoostCost(k) > left) break;
                    kinds.push_back(k);
                    weights.push_back(Flare::BoostCount() - k);   // the plainer, the likelier
                }
                if (!kinds.empty()) {
                    static std::mt19937 rng{ std::random_device{}() };
                    std::discrete_distribution<int> pick(weights.begin(), weights.end());
                    const int kind = kinds[static_cast<std::size_t>(pick(rng))];
                    if (BoostPost(*l, a_r.who, tier, kind)) {
                        logger::info("World chat: {} hyped post {} with a {} ({} hype)", a_r.who, a_r.id, Flare::BoostName(kind), Flare::BoostCost(kind));
                    }
                }
            }
        }
        a_states.push_back(ReactState(*l));
    }

    // Game thread (the clock): the reactions that have come due.
    void FlushReactions()
    {
        std::vector<json> states;
        {
            std::scoped_lock lock(g_lock);
            if (g_reactQueue.empty()) return;
            const auto now = Clock::now();
            std::vector<QueuedReaction> due;
            std::erase_if(g_reactQueue, [&](const QueuedReaction& r) {
                if (r.due > now) return false;
                due.push_back(r);
                return true;
            });
            for (const auto& r : due) ApplyReaction(r, states);
        }
        PushReacts(states);
    }

    void StartReactions()
    {
        json ctx;
        std::vector<std::uint32_t> ids;
        std::vector<std::string> readers;
        {
            std::scoped_lock lock(g_lock);
            std::vector<const Line*> fresh, earlier;   // new since the last pass (to react to), and a few before (context)
            for (auto it = g_log.rbegin(); it != g_log.rend(); ++it) {
                if (!it->id || !it->with.empty() || it->type == "system" || it->type == "hardcore") continue;
                if (it->id > g_reactedUpTo && fresh.size() < 10) fresh.push_back(&*it);
                else if (it->id <= g_reactedUpTo && earlier.size() < 4) earlier.push_back(&*it);
                if (fresh.size() >= 10 && earlier.size() >= 4) break;
                if (it->id <= g_reactedUpTo && earlier.size() >= 4) break;
            }
            if (fresh.empty()) return;   // nothing new to react to
            std::reverse(fresh.begin(), fresh.end());
            std::reverse(earlier.begin(), earlier.end());
            g_reactedUpTo = fresh.back()->id;
            const auto catalog = Flare::BadgeCatalog();
            const auto badgeLabel = [&](const std::string& a_name) -> std::string {
                const auto* m = MemberOf(a_name);
                if (!m) return {};
                const auto b = BadgeFor(*m);
                return b.empty() || !catalog.contains(b) ? std::string{} : catalog[b].value("label", b);
            };
            // Who reads: people the new posts name, the posts' writers, the party, then others at random; now and
            // then a god. Those named come first: a post about someone is what they have a reason to react to.
            std::set<std::string> seen;
            const auto add = [&](const std::string& a_name) {
                const auto* m = MemberOf(a_name);
                if (!m || m->group == "divine" || g_dead.contains(Util::Lower(m->name)) || !seen.insert(Util::Lower(m->name)).second) return;
                readers.push_back(m->name);
            };
            for (const auto* p : fresh) {
                const auto low = Util::Lower(p->text + " " + p->cap);
                for (const auto& m : g_roster) {
                    if (readers.size() >= 5) break;
                    if (Names(low, m.name)) add(m.name);
                }
                for (const auto& subject : p->subjects) add(subject);
            }
            for (auto it = fresh.rbegin(); it != fresh.rend() && readers.size() < 8; ++it) {
                if (!(*it)->player && !(*it)->who.empty()) add((*it)->who);
            }
            for (const auto& name : PartyNames()) add(name);
            std::vector<const Member*> rest;
            for (const auto& m : g_roster) rest.push_back(&m);
            static std::mt19937 rng{ std::random_device{}() };
            std::shuffle(rest.begin(), rest.end(), rng);
            for (const auto* m : rest) {
                if (readers.size() >= 12) break;
                add(m->name);
            }
            if (Rand(0.0f, 1.0f) < 0.15f) {
                for (const auto* m : rest) {
                    if (m->group == "divine") {
                        readers.push_back(m->name);
                        break;
                    }
                }
            }
            const auto postJson = [&](const Line* p, int n) {
                std::string text = Readable(*p);
                if (text.size() > 220) text = text.substr(0, 220) + "...";
                const auto who = p->player ? Util::PlayerName() : p->who.empty() ? std::string("The Network") : p->who;
                return json{ { "n", n }, { "who", who }, { "about", p->subjects }, { "badge", p->player ? std::string{} : badgeLabel(p->who) },
                    { "flare", Flare::TierName(FlareTierOf(p->player ? std::string{} : who)) }, { "type", TypeTag(p->type.empty() ? "chat" : p->type) },
                    { "text", text }, { "likes", p->likes }, { "dislikes", p->dislikes } };
            };
            json jposts = json::array(), jearlier = json::array(), jreaders = json::array();
            for (const auto* p : earlier) jearlier.push_back(postJson(p, 0));
            int n = 0;
            for (const auto* p : fresh) {
                ids.push_back(p->id);
                jposts.push_back(postJson(p, ++n));
            }
            for (const auto& r : readers) {
                const auto* m = MemberOf(r);
                jreaders.push_back({ { "name", r }, { "role", m ? m->role.substr(0, 90) : std::string{} }, { "badge", badgeLabel(r) },
                    { "flare", Flare::TierName(FlareTierOf(r)) } });
            }
            ctx = { { "player_name", Util::PlayerName() }, { "posts", jposts }, { "earlier", jearlier }, { "readers", jreaders } };
        }
        if (readers.empty()) return;
        g_reacting = true;
        Util::Spawn("WorldChat.cpp:3967 worker", [ctx = std::move(ctx), ids = std::move(ids), readers = std::move(readers)]() {
            const auto variantValue = Config::Get("wcVariant");
            auto variant = variantValue.is_string() ? Util::Trim(variantValue.get<std::string>()) : std::string{};
            if (variant.empty()) variant = kVariant;
            logger::info("World chat: reactions turn ({} new post(s), {} readers)", ids.size(), readers.size());
            const bool queued = PublicSendCustomPromptToLLM(kReactPrompt, variant.c_str(), Util::Dump(ctx).c_str(),
                [ids, readers](const char* a_response, int a_success) {
                    const std::string text = a_response ? a_response : "";
                    if (!a_success) {
                        logger::warn("World chat: the reactions turn failed: {}", text.substr(0, 300));
                        g_reacting = false;
                        return;
                    }
                    const auto parsed = ParseReactions(text, readers);
                    // At most two per reader and about one per post in all: a model that hands out reactions to
                    // everything is cut back. They arrive over the next minutes, in a random order, not at once.
                    const std::size_t cap = std::max<std::size_t>(2, ids.size() + ids.size() / 2);
                    int queuedCount = 0;
                    {
                        std::scoped_lock lock(g_lock);
                        std::map<std::string, int> perReader;
                        std::set<std::pair<std::string, int>> pairs;
                        std::vector<QueuedReaction> take;
                        for (const auto& [who, n, value, emoji] : parsed) {
                            if (take.size() >= cap || n < 1 || n > static_cast<int>(ids.size()) || perReader[who] >= 2) continue;
                            if (!pairs.insert({ Util::Lower(who), n }).second) continue;
                            ++perReader[who];
                            take.push_back({ {}, who, ids[static_cast<std::size_t>(n - 1)], value, emoji });
                        }
                        static std::mt19937 rng{ std::random_device{}() };
                        std::shuffle(take.begin(), take.end(), rng);
                        float at = Rand(4.0f, 20.0f);
                        const auto now = Clock::now();
                        for (auto& r : take) {
                            r.due = now + std::chrono::duration_cast<Clock::duration>(Seconds(at));
                            at += Rand(6.0f, 35.0f);
                            g_reactQueue.push_back(std::move(r));
                            ++queuedCount;
                        }
                    }
                    logger::info("World chat: reactions turn answered, {} reaction(s) coming over the next minutes", queuedCount);
                    if (queuedCount == 0) logger::debug("World chat: no reactions in: {}", text.substr(0, 400));
                    g_reacting = false;
                });
            if (!queued) {
                logger::warn("World chat: SkyrimNet did not take the reactions turn (is the template '{}' installed?)", kReactPrompt);
                g_reacting = false;
            }
        });
    }

    // ---- the clock ---------------------------------------------------------------------------------------------
    void ScheduleAmbient()
    {
        const float minutes = Num("wcAmbientMinutes");
        g_nextAmbient = minutes > 0.0f ? Clock::now() + Seconds(minutes * 60.0f * Rand(0.7f, 1.3f)) : Clock::time_point::max();
    }

    void ScheduleNews()
    {
        const float minutes = Flag("wcNews") ? Num("wcNewsMinutes") : 0.0f;
        g_nextNews = minutes > 0.0f ? Clock::now() + Seconds(minutes * 60.0f * Rand(0.7f, 1.3f)) : Clock::time_point::max();
    }

    void ScheduleNpcWhisper()
    {
        const float minutes = Flag("wcNpcWhispers") || Flag("wcNpcWhispersBetween") ? Num("wcNpcWhisperMinutes") : 0.0f;
        g_nextNpcWhisper = minutes > 0.0f ? Clock::now() + Seconds(minutes * 60.0f * Rand(0.7f, 1.3f)) : Clock::time_point::max();
    }

    void ScheduleDivine()
    {
        const float minutes = Flag("wcDivineComments") && Flag("wcDivines") ? Num("wcDivineMinutes") : 0.0f;
        g_nextDivine = minutes > 0.0f ? Clock::now() + Seconds(minutes * 60.0f * Rand(0.7f, 1.3f)) : Clock::time_point::max();
    }

    void ScheduleAd()
    {
        const float minutes = Flag("wcAds") ? Num("wcAdMinutes") : 0.0f;
        g_nextAd = minutes > 0.0f ? Clock::now() + Seconds(minutes * 60.0f * Rand(0.7f, 1.3f)) : Clock::time_point::max();
    }

    constexpr const char* kSkillNames[] = { "One-handed", "Two-handed", "Archery", "Block", "Smithing", "Heavy Armor",
        "Light Armor", "Pickpocket", "Lockpicking", "Sneak", "Alchemy", "Speech", "Alteration", "Conjuration",
        "Destruction", "Illusion", "Restoration", "Enchanting" };

    // A trainer's level by the skill tiers the game uses for spells and perks (Faendal, up to 50: Adept).
    const char* TrainingTier(int a_max)
    {
        return a_max < 25 ? "Novice" : a_max < 50 ? "Apprentice" : a_max < 75 ? "Adept" : a_max < 90 ? "Expert" : "Master";
    }

    // Data load: every unique, named NPC who sells (a vendor faction with a merchant chest) or trains.
    void FindVendors()
    {
        auto* handler = RE::TESDataHandler::GetSingleton();
        if (!handler) return;
        int merchants = 0, trainers = 0, services = 0;
        for (auto* npc : handler->GetFormArray<RE::TESNPC>()) {
            if (!npc || !npc->IsUnique() || npc->GetFormID() == 0x7) continue;
            const char* raw = npc->GetName();
            if (!raw || !*raw) continue;
            const auto name = Util::GameText(raw);
            Vendor v{ name, npc->GetFormID() };
            for (const auto& fr : npc->factions) {
                if (fr.faction && fr.rank >= 0 && fr.faction->IsVendor() && fr.faction->vendorData.merchantContainer) {
                    v.faction = fr.faction;
                    v.fence = fr.faction->vendorData.vendorValues.buysStolen;
                    break;
                }
            }
            for (const auto& seed : kServices) {
                if (Util::Lower(seed.name) == Util::Lower(name)) v.service = &seed;
            }
            if (const auto* cls = npc->npcClass; cls && cls->data.maximumTrainingLevel > 0) {
                const auto skill = static_cast<int>(cls->data.teaches.get());
                if (skill >= 0 && skill < static_cast<int>(std::size(kSkillNames))) {
                    v.skill = skill;
                    v.maxLevel = cls->data.maximumTrainingLevel;
                }
            }
            if (!v.faction && v.skill < 0 && !v.service) continue;
            merchants += v.faction ? 1 : 0;
            trainers += v.skill >= 0 ? 1 : 0;
            services += v.service ? 1 : 0;
            g_vendors.push_back(std::move(v));
        }
        for (auto* cell : handler->interiorCells) {   // the houses stewards sell, to know when the player owns one
            const char* rawCell = cell ? cell->GetName() : nullptr;
            if (!rawCell || !*rawCell) continue;
            const auto n = Util::GameText(rawCell);
            for (const auto& seed : kServices) {
                if (std::string_view(seed.kind) == "house" && Util::Lower(seed.detail) == Util::Lower(n)) g_houseCells.try_emplace(seed.detail, cell);
            }
        }
        logger::info("World chat: {} merchant(s), {} trainer(s) and {} service(s) can advertise ({} house(s) found)", merchants,
            trainers, services, g_houseCells.size());
    }

    std::string VendorRole(const Vendor& a_v, const std::string& a_place, const std::string& a_area);

    // Game thread, once per game load: the actor reference of each merchant and trainer, and for the roster who they
    // are and the hold they were placed in.
    void FindVendorRefs()
    {
        g_vendorRefsBuilt = true;
        g_vendorRefs.clear();
        std::unordered_map<RE::FormID, const Vendor*> bases;
        for (const auto& v : g_vendors) bases.emplace(v.base, &v);
        std::unordered_map<RE::FormID, VendorInfo> info;
        {
            const auto& [map, lock] = RE::TESForm::GetAllForms();
            const RE::BSReadLockGuard guard{ lock };
            if (!map) return;
            for (auto& [id, form] : *map) {
                if (!form || form->GetFormType() != RE::FormType::ActorCharacter) continue;
                auto* actor = static_cast<RE::Actor*>(form);
                auto* base = actor->GetActorBase();
                if (!base) continue;
                const auto it = bases.find(base->GetFormID());
                if (it == bases.end() || !g_vendorRefs.try_emplace(base->GetFormID(), actor->GetFormID()).second) continue;
                if (actor->IsDead()) continue;   // still known for ads (which check again), but not in the channel
                auto* loc = actor->GetEditorLocation1();
                if (!loc) loc = actor->GetCurrentLocation();
                std::string place = loc && loc->GetName() ? Util::GameText(loc->GetName()) : "";
                std::string area = loc && loc->parentLoc && loc->parentLoc->GetName() ? Util::GameText(loc->parentLoc->GetName()) : "";
                if (place.empty()) std::swap(place, area);
                const Vendor& v = *it->second;
                std::string role = VendorRole(v, place, area);
                if (v.service) {
                    static const std::unordered_map<std::string, const char*> kKind = { { "bard", "bard" }, { "carriage", "carriage driver" },
                        { "horse", "stablemaster" }, { "ferry", "ferryman" }, { "hireling", "sellsword for hire" }, { "house", "steward who sells a house" },
                        { "wedding", "priest who performs weddings" }, { "job", "pays for chopped firewood" } };
                    const auto k = kKind.find(v.service->kind);
                    const std::string what = k != kKind.end() ? k->second : v.service->kind;
                    role = role.empty() ? what + (place.empty() ? std::string{} : " at " + place) : role + "; " + what;
                }
                if (v.fence) role += (role.empty() ? "" : "; ") + std::string("fence");
                info.emplace(base->GetFormID(), VendorInfo{ v.name, role, HoldOf(loc) });
            }
        }
        {
            std::scoped_lock lock(g_lock);
            g_vendorInfo = std::move(info);
        }
        logger::debug("World chat: {} of {} merchants and trainers found in the world", g_vendorRefs.size(), g_vendors.size());
    }

    std::string VendorRole(const Vendor& a_v, const std::string& a_place, const std::string& a_area)
    {
        std::string role;
        if (a_v.faction) role = "merchant" + (a_place.empty() ? std::string{} : " at " + a_place + (a_area.empty() ? "" : ", " + a_area));
        if (a_v.skill >= 0) {
            role += (role.empty() ? "" : "; ") + std::string(TrainingTier(a_v.maxLevel)) + " " + kSkillNames[a_v.skill] + " trainer";
        }
        return role;
    }

    // An item's name for chat: UTF-8, without the sorting tags some mods put in names ("[IW] ", "{Potion} ", a leading
    // "(Ench) "). The name as it was when nothing else is left.
    std::string ItemName(const char* a_raw)
    {
        const auto full = Util::GameText(a_raw ? a_raw : "");
        std::string out;
        int depth = 0;
        char close = 0;
        for (const char c : full) {
            if (!depth && (c == '[' || c == '{')) {
                depth = 1;
                close = c == '[' ? ']' : '}';
                continue;
            }
            if (depth) {
                if (c == close) depth = 0;
                continue;
            }
            out += c;
        }
        out = Util::Trim(out);
        if (out.size() > 2 && out.front() == '(') {
            if (const auto e = out.find(')'); e != std::string::npos && e + 1 < out.size()) out = Util::Trim(out.substr(e + 1));
        }
        std::string collapsed;
        for (const char c : out) {
            if (c == ' ' && !collapsed.empty() && collapsed.back() == ' ') continue;
            collapsed += c;
        }
        return collapsed.empty() ? full : collapsed;
    }

    // Where an actor is: its location (current, else where it was placed) and the one around it.
    std::pair<std::string, std::string> PlaceOf(RE::Actor* a_actor, RE::BGSLocation** a_loc = nullptr)
    {
        auto* loc = a_actor->GetCurrentLocation();
        if (!loc) loc = a_actor->GetEditorLocation1();
        if (a_loc) *a_loc = loc;
        std::string place = loc && loc->GetName() ? Util::GameText(loc->GetName()) : "";
        std::string area = loc && loc->parentLoc && loc->parentLoc->GetName() ? Util::GameText(loc->parentLoc->GetName()) : "";
        if (place.empty()) std::swap(place, area);
        return { place, area };
    }

    void NoteTrader(const std::string& a_name, const std::string& a_role)
    {
        {
            std::scoped_lock lock(g_lock);
            g_recentAds.push_back(Util::Lower(a_name));
            while (g_recentAds.size() > 8) g_recentAds.pop_front();
            std::erase_if(g_traders, [&](const Trader& t) { return Util::Lower(t.name) == Util::Lower(a_name); });
            g_traders.push_back({ a_name, a_role });
            while (g_traders.size() > 20) g_traders.pop_front();
        }
        PushPageNow();
    }

    // The vendors who may advertise now, shuffled: alive, enabled, not ignored, not recent, and matching a_want.
    template <class F>
    std::vector<std::pair<const Vendor*, RE::Actor*>> Candidates(F a_want)
    {
        if (!g_vendorRefsBuilt) FindVendorRefs();
        const auto removed = NameSet("wcRemoved");
        std::vector<const Vendor*> pool;
        {
            std::scoped_lock lock(g_lock);
            for (const auto& v : g_vendors) {
                const auto key = Util::Lower(v.name);
                if (!a_want(v) || g_dead.contains(key) || removed.contains(key) || !g_vendorRefs.contains(v.base)) continue;
                if (std::find(g_recentAds.begin(), g_recentAds.end(), key) != g_recentAds.end()) continue;
                pool.push_back(&v);
            }
        }
        thread_local std::mt19937 rng{ std::random_device{}() };
        std::shuffle(pool.begin(), pool.end(), rng);
        std::vector<std::pair<const Vendor*, RE::Actor*>> out;
        for (const auto* v : pool) {
            if (out.size() >= 12) break;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_vendorRefs[v->base]);
            if (actor && !actor->IsDead() && !actor->IsDisabled()) out.emplace_back(v, actor);
        }
        return out;
    }

    json BaseAd(const std::string& a_type, const std::string& a_name, const std::string& a_place, const std::string& a_area)
    {
        return json{ { "type", a_type }, { "name", a_name }, { "place", a_place }, { "area", a_area },
            { "where", a_area.empty() ? a_place : a_area }, { "item", "" }, { "price", 0 }, { "skill", "" }, { "tier", "" },
            { "service", "" }, { "facts", "" }, { "fallback", "" }, { "must", "" }, { "quest", "" }, { "misc", false },
            { "pitch", "" }, { "line", "" }, { "reply", "" } };
    }

    // A merchant offers one item from their merchant chest (the most valuable ten, one at random) at its value; a
    // trainer their skill and level.
    std::optional<json> PickTrade()
    {
        if (!Flag("wcAdsTrade")) return std::nullopt;
        for (auto [v, actor] : Candidates([](const Vendor& a_v) { return (a_v.faction && !a_v.fence) || a_v.skill >= 0; })) {
            const auto [place, area] = PlaceOf(actor);
            json ad = BaseAd("sell", v->name, place, area);
            bool sell = v->faction && !v->fence && (v->skill < 0 || Rand(0.0f, 1.0f) < 0.6f);
            if (sell) {
                auto* chest = v->faction->vendorData.merchantContainer;
                std::vector<std::pair<std::int32_t, std::string>> stock;
                if (chest) {
                    auto inv = chest->GetInventory([](RE::TESBoundObject& a_obj) {
                        const char* n = a_obj.GetName();
                        return n && *n && a_obj.GetFormID() != 0xF && !a_obj.Is(RE::FormType::LeveledItem) && !a_obj.Is(RE::FormType::KeyMaster);
                    });
                    for (auto& [obj, data] : inv) {
                        const auto& [count, entry] = data;
                        if (count <= 0 || (entry && entry->IsQuestObject())) continue;
                        const auto value = entry ? entry->GetValue() : obj->GetGoldValue();
                        if (value > 0) stock.emplace_back(value, ItemName(entry && entry->GetDisplayName() ? entry->GetDisplayName() : obj->GetName()));
                    }
                }
                if (stock.empty()) {
                    if (v->skill < 0) continue;   // nothing in stock right now: someone else
                    sell = false;
                } else {
                    std::sort(stock.begin(), stock.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                    const auto& pick = stock[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(std::min<std::size_t>(stock.size(), 10)) - 0.001f))];
                    ad["item"] = pick.second;
                    ad["price"] = pick.first;
                }
            }
            if (!sell) {
                ad["type"] = "train";
                ad["skill"] = kSkillNames[v->skill];
                ad["tier"] = TrainingTier(v->maxLevel);
            }
            NoteTrader(v->name, VendorRole(*v, place, area));
            return ad;
        }
        return std::nullopt;
    }

    std::string Fill(std::string a_text, const json& a_ad)
    {
        for (const char* key : { "place", "detail", "price", "where" }) {
            const std::string token = std::string("{") + key + "}";
            std::string value;
            if (std::string_view(key) == "price") value = std::to_string(a_ad.value("price", 0));
            else value = a_ad.value(key, std::string{});
            for (std::size_t i; (i = a_text.find(token)) != std::string::npos;) a_text.replace(i, token.size(), value);
        }
        return a_text;
    }

    // A service: one of kServices, an innkeeper (a merchant in an inn) or a fence. Facts for the model, a plain line
    // if it gets them wrong, and the price or house it must name.
    std::optional<json> PickService()
    {
        if (!Flag("wcAdsServices")) return std::nullopt;
        for (auto [v, actor] : Candidates([](const Vendor& a_v) { return a_v.service || a_v.faction; })) {
            RE::BGSLocation* loc = nullptr;
            const auto [place, area] = PlaceOf(actor, &loc);
            std::string kind = v->service ? v->service->kind : "";
            if (kind.empty() && v->fence) kind = "fence";
            if (kind.empty() && loc && loc->HasKeywordString("LocTypeInn")) kind = "inn";
            if (kind.empty()) continue;
            if (kind == "hireling" && actor->IsPlayerTeammate()) continue;
            if (kind == "house") {
                const auto it = g_houseCells.find(v->service->detail);
                if (it == g_houseCells.end()) continue;   // the house is not in this game
                if (auto* owner = it->second->GetActorOwner(); owner && owner->GetFormID() == 0x7) continue;   // the player's already
            }
            json ad = BaseAd("service", v->name, place, area);
            ad["service"] = kind;
            ad["detail"] = v->service ? v->service->detail : "";
            ad["price"] = v->service ? v->service->price : (kind == "inn" ? 10 : 0);
            static const std::unordered_map<std::string, std::pair<const char*, const char*>> kText = {
                { "bard", { "plays and sings at {place}: songs on request, such as Ragnar the Red, The Dragonborn Comes, The Age of Oppression or The Age of Aggression; tips welcome",
                            "Live music at {place} tonight! Songs on request, tips welcome." } },
                { "inn", { "rents rooms at {place} for 10 gold a night, with food, mead and the latest rumours",
                           "Rooms for rent at {place}, 10 gold a night! Food, mead and rumours." } },
                { "carriage", { "drives a carriage from {place} to every hold of Skyrim for a fare",
                                "Carriage rides from {place} to every hold! Fair fares." } },
                { "horse", { "sells horses at {place} for {price} gold", "WTS horses for {price} gold at {place}!" } },
                { "ferry", { "sails from {place} to {detail} for {price} gold", "Boat to {detail}, {price} gold, from {place}!" } },
                { "hireling", { "is a sword for hire for {price} gold and can be found at {place}", "Sword for hire, {price} gold. Find me at {place}." } },
                { "house", { "sells the house {detail} for {price} gold on behalf of the Jarl, to someone the Jarl trusts",
                             "WTS {detail} for {price} gold! Ask me at {place}." } },
                { "wedding", { "sells Amulets of Mara for {price} gold and performs weddings at the Temple of Mara in Riften",
                               "Amulets of Mara for {price} gold, and weddings at the Temple of Mara in Riften!" } },
                { "job", { "buys {detail} at {place} for {price} gold a bundle; anyone with an axe can chop it there",
                           "WTB {detail}, {price} gold a bundle, at {place}!" } },
                { "fence", { "quietly buys stolen goods, no questions asked (keep it shady and never say where)",
                             "WTB 'found' goods, no questions asked ;)" } },
            };
            const auto& text = kText.at(kind);
            ad["facts"] = Fill(text.first, ad);
            ad["fallback"] = Fill(text.second, ad);
            const int price = ad["price"].get<int>();
            ad["must"] = kind == "house" ? std::string(v->service->detail) : price >= 100 ? std::to_string(price) : std::string{};
            static const std::unordered_map<std::string, const char*> kRole = { { "bard", "bard" }, { "inn", "innkeeper" },
                { "carriage", "carriage driver" }, { "horse", "sells horses" }, { "ferry", "boatman" }, { "hireling", "sword for hire" },
                { "house", "steward selling a house" }, { "wedding", "priest of Mara" }, { "job", "buys firewood" }, { "fence", "a shady buyer" } };
            NoteTrader(v->name, std::string(kRole.at(kind)) + (kind == "fence" || place.empty() ? "" : " at " + place + (area.empty() ? "" : ", " + area)));
            return ad;
        }
        return std::nullopt;
    }

    // Whether the player has begun a quest: an objective of it shown (or done) in the journal, or completed.
    bool QuestBegun(RE::TESQuest* a_quest)
    {
        if (!a_quest || a_quest->IsCompleted()) return true;
        for (auto* o : a_quest->objectives) {
            if (o && o->state.get() != RE::QUEST_OBJECTIVE_STATE::kDormant) return true;
        }
        return false;
    }

    std::string JoinText(const json& a_lines)
    {
        std::string out;
        if (a_lines.is_array()) {
            for (const auto& l : a_lines) {
                if (l.is_string()) out += (out.empty() ? "" : " ") + l.get<std::string>();
            }
        } else if (a_lines.is_string()) {
            out = a_lines.get<std::string>();
        }
        return out;
    }

    // The quest givers of the player's hold for the roster (wcQuestGivers): those with a lead to a quest not begun.
    // Asking also keeps SkyrimNet scanning the hold the player is in, so the leads are ready when an ad wants one.
    void RefreshQuestGivers()
    {
        json res;
        try {
            res = json::parse(PublicGetQuestLeads(0, 0));
        } catch (...) {
            return;
        }
        if (res.value("state", std::string{}) == "unavailable") return;
        const auto leads = res.value("leads", json::array());
        if (leads.empty() && res.value("state", std::string{}) != "ready") return;   // the first scan: keep the last list
        std::vector<Member> givers;
        std::set<std::string> seen;
        for (const auto& l : leads) {
            const auto name = Util::GameText(l.value("npcName", std::string{}));
            if (name.empty() || !seen.insert(Util::Lower(name)).second) continue;
            if (QuestBegun(RE::TESForm::LookupByID<RE::TESQuest>(static_cast<RE::FormID>(l.value("questFormId", 0u))))) continue;
            const auto quest = l.value("questName", std::string{});
            const auto where = l.value("locationName", std::string{});
            Member m{ name, "of " + (where.empty() ? res.value("locationName", std::string{"the hold"}) : where) +
                                (quest.empty() ? ", looking for help" : ", looking for help (" + quest + ")"), "questgiver" };
            if (auto* form = RE::TESForm::LookupByID(static_cast<RE::FormID>(l.value("npcFormId", 0u)))) {
                if (auto* actor = form->As<RE::Actor>()) {
                    if (actor->IsDead() || actor->IsDisabled()) continue;
                    if (auto* base = actor->GetActorBase()) m.base = base->GetFormID();
                } else if (form->Is(RE::FormType::NPC)) {
                    m.base = form->GetFormID();
                }
            }
            givers.push_back(std::move(m));
        }
        std::scoped_lock lock(g_lock);
        g_questGivers = std::move(givers);
    }

    // A quest giver of the hold the player is in, from SkyrimNet's quest leads: NPCs with a line that opens a quest the
    // player has not begun, read from their dialogue as the game would offer it now (main quests left out). Each quest
    // at most twice a save, and not again within half an hour.
    std::optional<json> PickQuest()
    {
        if (!Flag("wcAdsQuests") || !PublicGetQuestLeads) return std::nullopt;
        json res;
        try {
            res = json::parse(PublicGetQuestLeads(0, 0));
        } catch (...) {
            return std::nullopt;
        }
        if (res.value("state", std::string{}) != "ready") {
            logger::debug("World chat: quest leads {} {}", res.value("state", std::string{}), res.value("reason", std::string{}));
            return std::nullopt;
        }
        const auto removed = NameSet("wcRemoved");
        std::vector<json> leads;
        for (const auto& l : res.value("leads", json::array())) leads.push_back(l);
        thread_local std::mt19937 rng{ std::random_device{}() };
        std::shuffle(leads.begin(), leads.end(), rng);
        const auto now = Clock::now();
        for (const auto& l : leads) {
            const auto name = l.value("npcName", std::string{});
            const auto questId = static_cast<RE::FormID>(l.value("questFormId", 0u));
            const auto key = Util::Lower(name);
            if (name.empty() || !questId || removed.contains(key)) continue;
            {
                std::scoped_lock lock(g_lock);
                if (g_dead.contains(key)) continue;
                if (std::find(g_recentAds.begin(), g_recentAds.end(), key) != g_recentAds.end()) continue;
                if (const auto it = g_questAds.find(questId); it != g_questAds.end() && (it->second.count >= 2 || now - it->second.last < 30min)) continue;
            }
            if (QuestBegun(RE::TESForm::LookupByID<RE::TESQuest>(questId))) continue;   // check the quest ourselves too
            if (auto* form = RE::TESForm::LookupByID(static_cast<RE::FormID>(l.value("npcFormId", 0u)))) {
                if (auto* actor = form->As<RE::Actor>(); actor && (actor->IsDead() || actor->IsDisabled())) continue;
            }
            const auto area = l.value("locationName", std::string{});
            json ad = BaseAd("quest", name, area, "");
            const auto quest = l.value("questName", std::string{});
            ad["quest"] = quest;
            ad["misc"] = l.value("questIsMisc", false);
            ad["pitch"] = JoinText(l.value("pitch", json::array()));
            ad["line"] = l.value("line", std::string{});
            ad["reply"] = JoinText(l.value("reply", json::array()));
            {
                std::scoped_lock lock(g_lock);
                auto& qa = g_questAds[questId];
                ++qa.count;
                qa.last = now;
            }
            NoteTrader(name, "looking for help" + (quest.empty() ? std::string{} : " (" + quest + ")") + (area.empty() ? "" : " in " + area));
            return ad;
        }
        return std::nullopt;
    }

    // Game thread: someone to advertise and what: a quest giver, a service or a merchant or trainer, in random order.
    // A Prince or a Divine of the channel and the mortal they speak of: the player for a deed of theirs (a quest, a
    // dragon soul), else someone the last news or happenings named, else anyone in the channel, by what they are
    // known for. Game thread.
    // Who whispers to whom. To you (wcNpcWhispers): only someone with a reason (travels with you, whispered with you
    // before, was written to or about by you in World lately, talked about you, has met you); nobody else knows you
    // enough to whisper unasked, so with no such person the whisper goes between two NPCs or not at all. Between two
    // NPCs (wcNpcWhispersBetween): one of the last to write in World, to someone they named or who named them, else
    // another recent writer. Half and half when both are on.
    std::optional<json> PickNpcWhisper()
    {
        const bool toYou = Flag("wcNpcWhispers"), betweenOn = Flag("wcNpcWhispersBetween");
        if (!toYou && !betweenOn) return std::nullopt;
        const bool between = betweenOn && (!toYou || Rand(0.0f, 1.0f) < 0.5f);
        const auto playerName = Util::PlayerName();
        const auto player = Util::Lower(playerName);
        std::scoped_lock lock(g_lock);
        std::unordered_map<std::string, const Member*> byName;
        for (const auto& m : g_roster) {
            const auto key = Util::Lower(m.name);
            if (m.group != "divine" && key != player && !g_dead.contains(key)) byName.emplace(key, &m);
        }
        if (byName.size() < 2) return std::nullopt;
        const auto start = g_log.size() > 30 ? g_log.size() - 30 : 0;
        if (!between) {
            // A strong reason: they travel with you, you whispered to them, you wrote to or about them in World lately.
            // A weak one (talked about you, have met you) only now and then. Their own unasked whispers are none: before
            // 1.12.0 one random whisper made its writer a "whispered with you before" for good.
            std::vector<std::pair<const Member*, std::string>> cands, weak;
            const auto add = [&](const std::string& a_name, const std::string& a_why) {
                if (const auto it = byName.find(Util::Lower(a_name)); it != byName.end()) cands.emplace_back(it->second, a_why);
            };
            const auto addWeak = [&](const std::string& a_name, const std::string& a_why) {
                if (const auto it = byName.find(Util::Lower(a_name)); it != byName.end()) weak.emplace_back(it->second, a_why);
            };
            for (const auto& f : g_followers) add(f.name, "travels with " + playerName);
            for (const auto& w : g_whispers) {
                if (w.player && w.type != "npc") add(w.with, playerName + " whispered to them before");
            }
            for (std::size_t i = start; i < g_log.size(); ++i) {
                const auto& l = g_log[i];
                const auto text = Util::Lower(l.text);
                if (l.player) {
                    for (const auto& [key, m] : byName) {
                        if (Names(text, m->name)) cands.emplace_back(m, playerName + " wrote to or about them in World lately");
                    }
                } else if (!l.who.empty() && Names(text, playerName)) {
                    addWeak(l.who, "talked about " + playerName + " in World lately");
                }
            }
            for (const auto& m : g_met) addWeak(m.name, "has met " + playerName);
            if (cands.empty() && !weak.empty() && Rand(0.0f, 1.0f) < 0.3f) cands = std::move(weak);
            if (!cands.empty()) {
                const auto& c = cands[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(cands.size()) - 0.001f))];
                return json{ { "from", c.first->name }, { "target", playerName }, { "between", false }, { "why", c.second } };
            }
            if (!betweenOn) return std::nullopt;
        }
        // Between two NPCs.
        std::vector<const Member*> writers;
        for (std::size_t i = g_log.size(); i > start; --i) {
            const auto& l = g_log[i - 1];
            if (l.player || l.who.empty()) continue;
            if (const auto it = byName.find(Util::Lower(l.who)); it != byName.end() &&
                std::find(writers.begin(), writers.end(), it->second) == writers.end()) writers.push_back(it->second);
        }
        if (writers.empty()) {
            auto it = byName.begin();
            std::advance(it, static_cast<std::ptrdiff_t>(Rand(0.0f, static_cast<float>(byName.size()) - 0.001f)));
            writers.push_back(it->second);
        }
        const Member* a = writers[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(std::min<std::size_t>(writers.size(), 8)) - 0.001f))];
        std::vector<const Member*> partners;
        for (std::size_t i = start; i < g_log.size(); ++i) {   // whom A named, and who named A
            const auto& l = g_log[i];
            if (l.player || l.who.empty()) continue;
            const auto text = Util::Lower(l.text);
            if (Util::Lower(l.who) == Util::Lower(a->name)) {
                for (const auto& [key, m] : byName) {
                    if (m != a && Names(text, m->name)) partners.push_back(m);
                }
            } else if (Names(text, a->name)) {
                if (const auto it = byName.find(Util::Lower(l.who)); it != byName.end() && it->second != a) partners.push_back(it->second);
            }
        }
        if (partners.empty()) {
            for (const auto* w : writers) {
                if (w != a) partners.push_back(w);
            }
        }
        if (partners.empty()) {
            for (const auto& [key, m] : byName) {
                if (m != a) { partners.push_back(m); break; }
            }
        }
        if (partners.empty()) return std::nullopt;
        const Member* b = partners[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(partners.size()) - 0.001f))];
        return json{ { "from", a->name }, { "target", b->name }, { "between", true }, { "why", "" } };
    }

    std::optional<json> PickDivine()
    {
        RebuildRoster();
        std::scoped_lock lock(g_lock);
        std::vector<const Member*> gods, mortals;
        for (const auto& m : g_roster) {
            if (g_dead.contains(Util::Lower(m.name))) continue;
            (m.group == "divine" ? gods : mortals).push_back(&m);
        }
        if (gods.empty()) return std::nullopt;
        const auto* god = gods[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(gods.size()) - 0.001f))];
        const auto player = Util::PlayerName();
        std::vector<std::string> playerDeeds;
        std::vector<std::pair<std::string, std::string>> others;   // name, deed
        for (const auto& e : g_events) {
            if (Names(Util::Lower(e), player)) playerDeeds.push_back(e);
            for (const auto* m : mortals) {
                if (Names(Util::Lower(e), m->name)) others.emplace_back(m->name, e);
            }
        }
        for (std::size_t i = g_log.size() > 40 ? g_log.size() - 40 : 0; i < g_log.size(); ++i) {
            if (g_log[i].type != "news") continue;
            for (const auto* m : mortals) {
                if (Names(Util::Lower(g_log[i].text), m->name)) others.emplace_back(m->name, g_log[i].text);
            }
        }
        std::string target, deed;
        // The player's deeds by their share of what happened, at most a third of the time when others did things too.
        const float yours = others.empty() ? 1.0f : std::min(0.33f, static_cast<float>(playerDeeds.size()) / static_cast<float>(playerDeeds.size() + others.size()));
        if (!playerDeeds.empty() && Rand(0.0f, 1.0f) < yours) {
            target = player;
            deed = playerDeeds.back();
        } else if (!others.empty()) {
            const auto n = std::min<std::size_t>(others.size(), 3);   // one of the latest
            const auto& o = others[others.size() - 1 - static_cast<std::size_t>(Rand(0.0f, static_cast<float>(n) - 0.001f))];
            target = o.first;
            deed = o.second;
        } else if (!mortals.empty()) {
            target = mortals[static_cast<std::size_t>(Rand(0.0f, static_cast<float>(mortals.size()) - 0.001f))]->name;
        } else {
            target = player;
        }
        return json{ { "god", god->name }, { "target", target }, { "deed", deed } };
    }

    std::optional<json> PickAd()
    {
        std::vector<int> order = { 0, 1, 2 };   // 0 trade, 1 service, 2 quest
        thread_local std::mt19937 rng{ std::random_device{}() };
        std::shuffle(order.begin(), order.end(), rng);
        for (const int c : order) {
            auto ad = c == 0 ? PickTrade() : c == 1 ? PickService() : PickQuest();
            if (ad) return ad;
        }
        return std::nullopt;
    }

    // An ad must carry what is offered as it is: the item and its price, or the skill. Otherwise a plain one.
    // For comparing what the model wrote with what was offered: lowercase letters and digits only, so curly and straight
    // apostrophes, dashes, "1,000" and "1000" all match.
    std::string Loose(const std::string& a_text)
    {
        std::string out;
        for (std::size_t i = 0; i < a_text.size(); ++i) {
            const auto c = static_cast<unsigned char>(a_text[i]);
            if (c < 0x80) {
                if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
            } else {
                out += static_cast<char>(c);   // other letters stay as they are; punctuation in UTF-8 is dropped below
            }
        }
        // Drop UTF-8 punctuation that commonly stands in for ASCII: curly quotes, dashes, ellipsis.
        for (const char* p : { "\xE2\x80\x98", "\xE2\x80\x99", "\xE2\x80\x9C", "\xE2\x80\x9D", "\xE2\x80\x93", "\xE2\x80\x94", "\xE2\x80\xA6" }) {
            for (std::size_t i; (i = out.find(p)) != std::string::npos;) out.erase(i, 3);
        }
        return out;
    }

    std::string CheckAd(const json& a_ad, const std::string& a_text)
    {
        const auto lower = Loose(a_text);
        const auto type = a_ad.value("type", std::string{});
        if (type == "service") {
            const auto must = a_ad.value("must", std::string{});
            if (!a_text.empty() && (must.empty() || lower.find(Loose(must)) != std::string::npos)) return a_text;
            return a_ad.value("fallback", std::string{});
        }
        if (type == "quest") return a_text;   // nothing to check it against; an empty answer posts nothing
        if (a_ad.value("type", std::string{}) == "sell") {
            const auto item = a_ad.value("item", std::string{});
            const auto price = std::to_string(a_ad.value("price", 0));
            if (!a_text.empty() && lower.find(Loose(item)) != std::string::npos && lower.find(price) != std::string::npos) return a_text;
            const auto place = a_ad.value("place", std::string{}), area = a_ad.value("area", std::string{});
            return "WTS " + item + " for " + price + " gold!" + (place.empty() ? std::string{} : " Come see me at " + place + (area.empty() ? "" : ", " + area) + ".");
        }
        const auto skill = a_ad.value("skill", std::string{});
        if (!a_text.empty() && lower.find(Loose(skill)) != std::string::npos) return a_text;
        const auto where = a_ad.value("where", std::string{});
        return a_ad.value("tier", std::string{}) + " level " + skill + " training for reasonable fees" + (where.empty() ? std::string{} : " in " + where) + "!";
    }

    // Game thread, once a second.
    void Tick()
    {
        if (!g_worldReady.load()) return;
        const auto now = Clock::now();
        if (auto* ui = RE::UI::GetSingleton()) g_paused = ui->GameIsPaused();

        std::deque<json> events;
        {
            std::scoped_lock lock(g_lock);
            events.swap(g_snEvents);
        }
        for (const auto& ev : events) HandleSnEvent(ev);

        static std::unordered_set<std::string> s_pictureWanted;   // who of the channel may have pictures taken
        if (now - g_lastFollowers > 5s) {
            g_lastFollowers = now;
            RefreshPlayerHold();
            if (!g_vendorRefsBuilt) FindVendorRefs();
            RefreshFollowers();
            RebuildRoster();
            std::scoped_lock lock(g_lock);
            s_pictureWanted.clear();
            for (const auto& m : g_roster) {
                const auto key = Util::Lower(m.name);
                if (m.group != "divine" && !g_dead.contains(key)) s_pictureWanted.insert(key);
            }
        }
        if (On()) Pictures::Tick(s_pictureWanted);
        if (On()) Eyes::Tick(s_pictureWanted);
        PhotoMode::Tick();
        if (On() && g_worldReady.load()) {
            FlushKills();
            FlushSeen();
            FlushReactions();
            bool react = false;
            {
                std::scoped_lock lock(g_lock);
                const float minutes = Num("wcReactMinutes");
                if (!Flag("wcReactions") || minutes <= 0.0f) g_nextReactions = Clock::time_point::max();
                else if (g_nextReactions == Clock::time_point::max()) ScheduleReactions(Rand(60.0f, 120.0f));
                else if (now >= g_nextReactions && !g_reacting.load()) {
                    react = true;
                    g_nextReactions = now + std::chrono::duration_cast<Clock::duration>(Seconds(minutes * 60.0f * Rand(0.8f, 1.2f)));
                }
            }
            if (react && Available()) StartReactions();
        }
        static Clock::time_point s_badgesAt{}, s_flareNoticeAt{}, s_youAt{};
        if (now >= s_youAt && g_worldReady.load()) {   // the player's panel: sent again when anything on it changed
            s_youAt = now + 3s;
            static std::string s_lastYou;
            std::string you;
            {
                std::scoped_lock lock(g_lock);
                you = Util::Dump(YouState());
            }
            if (you != s_lastYou) {
                s_lastYou = you;
                if (auto* host = Hosts::Get()) host->Call("cbYou", you);
            }
        }
        if (now >= s_badgesAt) {   // the player's own factions, as they join them
            s_badgesAt = now + 30s;
            Flare::SaveColorsIfDue(false);
            auto badges = Flare::PlayerBadges();
            bool changed = false;
            {
                std::scoped_lock lock(g_lock);
                changed = badges != g_playerBadges;
                g_playerBadges = std::move(badges);
            }
            if (changed) WorldChat::PushPage();
        }
        if (Flag("wcFlare") && Flag("wcFlareNotices") && now >= s_flareNoticeAt && g_worldReady.load()) {
            if (const auto up = Flare::TakeTierUp()) {   // as Discord says someone boosted: the Network says whose voice flares now
                s_flareNoticeAt = now + 90s;
                const auto who = up->first.empty() ? Util::PlayerName() : up->first;
                Post(Line{ "", who + "'s resonator now burns " + Flare::TierName(up->second) + " (flare " + std::to_string(up->second) + ").",
                    false, "", "", "system" });
                WorldChat::PushPage();
            }
        }

        // Due lines. While the game is paused a new topic's lines wait (they would all come at once after).
        std::vector<Pending> due;
        {
            std::scoped_lock lock(g_lock);
            const auto step = now - g_lastTick;
            g_lastTick = now;
            if (g_paused.load() && step > Clock::duration::zero() && step < 5s) {
                for (auto& p : g_posting) {
                    if (p.initial) p.at += step;
                }
                std::stable_sort(g_posting.begin(), g_posting.end(), [](const Pending& a, const Pending& b) { return a.at < b.at; });
            }
            while (!g_posting.empty() && g_posting.front().at <= now) {
                due.push_back(std::move(g_posting.front()));
                g_posting.pop_front();
            }
        }
        for (const auto& p : due) {
            Post(p.line);
            if (!p.line.who.empty() && p.line.type != "system") Slate::Posted(p.line.who, p.line.text);
            NoteSeen(p.line, p.kind);
            MaybeTalkAbout(p.line);
            AfterPosted(p, now);
            if (p.kind == "asked" && !p.line.with.empty()) RememberNpcWhisper({ p.line });
        }
        if (g_knowledgeRecheck && *g_knowledgeRecheck <= now) {   // SkyrimNet may restore saved entries after the first look
            g_knowledgeRecheck.reset();
            EnsureKnowledge();
        }

        FlushBurst(false);

        // SkyrimNet scans a hold's quest leads in the background on first ask: keep the player's hold scanned.
        if (On() && PublicGetQuestLeads && ((Flag("wcAds") && Flag("wcAdsQuests")) || Flag("wcQuestGivers")) &&
            now - g_lastLeadsPoll > 120s) {
            g_lastLeadsPoll = now;
            RefreshQuestGivers();
        }

        if (!On() || !Available() || g_busy.load()) return;
        // A turn sent within a few seconds of the last answer can get that answer back word for word (seen up to 3 s
        // after): yours wait 5 s after the last answer, the automatic ones 10 s, and those also wait for answers still
        // being posted. Yours (a whisper, a message) go ahead of those.
        bool topicPending = false, answersPending = false, rested = false, restedYou = false;
        {
            std::scoped_lock lock(g_lock);
            answersPending = std::any_of(g_posting.begin(), g_posting.end(), [](const Pending& p) { return !p.initial; });
            topicPending = std::any_of(g_posting.begin(), g_posting.end(), [](const Pending& p) { return p.kind == "ambient"; });
            rested = now - g_lastAnswerAt >= 10s;
            restedYou = now - g_lastAnswerAt >= 5s;
        }
        if (!restedYou) return;

        std::string kind, text, to;
        {
            std::scoped_lock lock(g_lock);
            auto due = std::find_if(g_whisperQueue.begin(), g_whisperQueue.end(), [&](const PendingWhisper& w) { return w.at <= now; });
            if (due != g_whisperQueue.end()) {
                kind = "whisper";
                text = due->text;
                to = due->to;
                g_whisperQueue.erase(due);
            } else if (g_playerTurnAt && *g_playerTurnAt <= now) {
                kind = "player";
                text = g_playerText;
                g_playerText.clear();
                g_playerTurnAt.reset();
                g_followupAt.reset();
                g_followups = 0;
            } else if (!g_paused.load() && rested && !answersPending) {
                const auto cooldown = Seconds(std::max(0.5f, Num("wcEventCooldown")) * 60.0f);
                if (!g_newEvents.empty() && Flag("wcReactToEvents") && now - g_lastEventTurn >= cooldown) {
                    kind = "event";
                    for (const auto& e : g_newEvents) text += (text.empty() ? "" : " ") + e;
                    g_newEvents.clear();
                    g_lastEventTurn = now;
                } else if (!g_askedAnswers.empty() && g_askedAnswers.front().at <= now) {
                    kind = "askedanswer";
                } else if (g_followupAt && *g_followupAt <= now) {
                    kind = "followup";
                    g_followupAt.reset();
                } else if (now >= g_nextAd) {
                    kind = "ad";
                    g_followups = 0;
                    ScheduleAd();
                } else if (now >= g_nextNews) {
                    kind = "news";
                    g_followups = 0;
                    ScheduleNews();
                } else if (now >= g_nextDivine) {
                    kind = "divine";
                    g_followups = 0;
                    ScheduleDivine();
                } else if (now >= g_nextNpcWhisper) {
                    kind = "npcwhisper";
                    ScheduleNpcWhisper();
                } else if (now >= g_nextAmbient && !topicPending) {
                    kind = "ambient";
                    g_followups = 0;
                }
            }
        }
        if (kind.empty()) return;
        if (kind == "ambient") {
            std::scoped_lock lock(g_lock);
            ScheduleAmbient();
        }
        if (kind == "ad") {
            const auto ad = PickAd();
            if (!ad) {
                logger::debug("World chat: no merchant or trainer to advertise right now");
                return;
            }
            StartTurn(kind, "", ad->value("name", std::string{}), *ad);
            return;
        }
        if (kind == "divine") {
            const auto pick = PickDivine();
            if (!pick) {
                logger::debug("World chat: no Prince or Divine in the channel to speak");
                return;
            }
            StartTurn(kind, "", pick->value("god", std::string{}), *pick);
            return;
        }
        if (kind == "askedanswer") {   // the one whispered at someone's asking answers
            AskedAnswer a;
            {
                std::scoped_lock lock(g_lock);
                if (g_askedAnswers.empty()) return;
                a = g_askedAnswers.front();
                g_askedAnswers.pop_front();
            }
            StartTurn("npcwhisper", "", a.from, json{ { "from", a.from }, { "target", a.to }, { "between", true }, { "answer", true }, { "why", "" } });
            return;
        }
        if (kind == "npcwhisper") {
            const auto pick = PickNpcWhisper();
            if (!pick) {
                logger::debug("World chat: nobody to whisper right now");
                return;
            }
            logger::debug("World chat: {} whispers to {}{}", pick->value("from", std::string{}), pick->value("target", std::string{}),
                pick->value("why", std::string{}).empty() ? std::string{} : " (" + pick->value("why", std::string{}) + ")");
            StartTurn(kind, "", pick->value("from", std::string{}), *pick);
            return;
        }
        StartTurn(kind, text, to);
    }

    // The page's view of World chat: on or off, who is in it (for the name menu, /who and Tab completion), who is
    // ignored and who has died.
    void PushPageNow()
    {
        json roster = json::array(), dead = json::array();
        {
            std::scoped_lock lock(g_lock);
            std::set<std::string> seen;
            const bool titles = Flag("wcTitles"), flare = Flag("wcFlare");
            for (const auto& m : g_roster) {
                json r = { { "name", m.name }, { "role", m.role }, { "group", m.group }, { "color", Flare::ColorOf(m.name) } };
                if (titles && m.group != "divine") {
                    if (const auto title = TitleFor(m.name, m.role); !title.empty()) r["title"] = title;
                }
                if (const auto b = BadgeFor(m); !b.empty()) r["badge"] = b;
                if (flare) {
                    const int tier = TierOfMember(m);
                    Flare::Know(m.name, tier);
                    if (tier) {
                        r["flare"] = tier;
                        r["fx"] = Flare::FxOf(m.name) % static_cast<int>(std::max<std::size_t>(1, Flare::FxNames(tier).size()));
                    }
                    if (m.group != "divine") {   // for the card on their name
                        r["renown"] = Flare::Renown(m.name);
                        const auto got = Flare::ReceivedOf(m.name, GameDay());
                        if (got.value("likes", 0) || got.value("dislikes", 0) || got.value("hype", 0)) r["received"] = got;
                    }
                }
                if (const auto av = Pictures::AvatarOf(m.name); !av.empty()) r["avatar"] = av;
                roster.push_back(std::move(r));
                seen.insert(Util::Lower(m.name));
            }
            for (const auto& t : g_traders) {
                if (seen.insert(Util::Lower(t.name)).second)
                    roster.push_back({ { "name", t.name }, { "role", t.role }, { "group", "trader" }, { "color", Flare::ColorOf(t.name) } });
            }
            for (const auto& d : g_dead) dead.push_back(d);
        }
        auto ignored = Config::Get("wcRemoved");
        if (!ignored.is_array()) ignored = json::array();
        if (auto* host = Hosts::Get()) {
            json you;
            std::vector<json> reacts;
            {
                std::scoped_lock lock(g_lock);
                you = YouState();
                for (const auto& l : g_log) {
                    if (l.id && (l.likes || l.dislikes || !l.boostedBy.empty())) reacts.push_back(ReactState(l));
                }
            }
            host->Call("cbWorld", Util::Dump(json{ { "enabled", On() }, { "roster", roster }, { "ignored", ignored }, { "dead", dead },
                                                    { "npcWhispers", Flag("wcNpcWhispersBetween") }, { "badges", Flare::BadgeCatalog() },
                                                    { "showBadges", Flag("wcBadges") }, { "you", you }, { "boosts", BoostCatalog() },
                                                    { "reactions", Flag("wcFlare") && Flag("wcReactions") },
                                                    { "panel", { { "show", Flag("wcPanel") }, { "side", Config::Get("wcPanelSide").is_string() ? Config::Get("wcPanelSide").get<std::string>() : std::string("right") } } } }));
            PushReacts(reacts);
            Flare::SaveColorsIfDue(false);
        }
    }

    // A name as typed after /w, made into the channel's spelling: the exact name, else the only name starting with
    // it (first name, or the start of a longer name). Otherwise as typed: anyone can be whispered.
    std::string ResolveName(const std::string& a_typed)
    {
        const auto key = Util::Lower(a_typed);
        std::vector<std::string> starts;
        std::scoped_lock lock(g_lock);
        for (const auto& m : g_roster) {
            const auto n = Util::Lower(m.name);
            if (n == key) return m.name;
            if (n.starts_with(key + " ") || n.starts_with(key)) starts.push_back(m.name);
        }
        return starts.size() == 1 ? starts.front() : a_typed;
    }

    // Saved with the game: the chat, recent events, NPCs met and the dead.
    constexpr std::uint32_t kRecord = 0x57434854;   // 'WCHT'
    constexpr std::uint32_t kRecordVersion = 1;
}

namespace WorldChat
{
    void Init()
    {
        if (g_init.exchange(true)) return;
        if (auto* handler = RE::TESDataHandler::GetSingleton()) {
            for (auto* npc : handler->GetFormArray<RE::TESNPC>()) {
                if (!npc) continue;
                const char* name = npc->GetName();
                if (!name || !*name) continue;
                const auto key = Util::Lower(Util::GameText(name));
                if (npc->IsUnique()) g_uniqueByName.try_emplace(key, npc->GetFormID());
                else g_anyByName.try_emplace(key, npc->GetFormID());
            }
        }
        int found = 0, missing = 0;
        for (const auto& s : kSeeds) {
            Member m{ s.name, s.role, s.group };
            if (m.group != "divine") {
                RE::FormID base = 0;
                if (const auto it = g_uniqueByName.find(Util::Lower(m.name)); it != g_uniqueByName.end()) base = it->second;
                else if (const auto any = g_anyByName.find(Util::Lower(m.name)); any != g_anyByName.end()) base = any->second;   // dragons, spirits: not flagged unique
                if (!base) {
                    ++missing;
                    logger::debug("World chat: '{}' is not in this game", s.name);
                    continue;
                }
                m.base = base;
                ++found;
            }
            g_seeded.push_back(std::move(m));
        }
        logger::info("World chat: {} notable NPC(s) found ({} not in this game), {} Daedric Prince(s) and god(s)", found, missing,
            g_seeded.size() - found);
        FindVendors();
        if (!Available()) {
            logger::info("World chat: needs SkyrimNet's API v8 or later; off");
        } else {
            RegisterCallbacks();
        }
        Util::Spawn("WorldChat.cpp:5039 worker", []() {
            while (true) {
                std::this_thread::sleep_for(1s);
                Util::Task("WorldChat.cpp:5042 task", Tick);
            }
        });
    }

    void SetWorldReady(bool a_ready)
    {
        g_worldReady = a_ready;
        if (!a_ready) {
            std::scoped_lock lock(g_lock);
            g_burst.clear();   // a memory is never written while another save is loading
            g_posting.clear();
            g_knowledgeRecheck.reset();
            g_playerTurnAt.reset();
            g_followupAt.reset();
            g_snEvents.clear();
            g_whisperQueue.clear();
            g_rosterSig.clear();   // the page hears the roster again after the load
            g_vendorRefsBuilt = false;
            g_vendorInfo.clear();
            g_questGivers.clear();
            g_playerHold = 0;
            g_lastLeadsPoll = {};
            g_traders.clear();
            g_recentAds.clear();
            return;
        }
        std::vector<Line> back, whispers;
        {
            std::scoped_lock lock(g_lock);
            const auto start = g_log.size() > 20 ? g_log.size() - 20 : 0;
            back.assign(g_log.begin() + static_cast<std::ptrdiff_t>(start), g_log.end());
            const auto wstart = g_whispers.size() > 10 ? g_whispers.size() - 10 : 0;
            whispers.assign(g_whispers.begin() + static_cast<std::ptrdiff_t>(wstart), g_whispers.end());
            g_nextAmbient = Clock::now() + Seconds(Rand(60.0f, 150.0f));
            g_nextAd = Flag("wcAds") && Num("wcAdMinutes") > 0.0f ? Clock::now() + Seconds(Rand(90.0f, 240.0f)) : Clock::time_point::max();
            g_nextNews = Flag("wcNews") && Num("wcNewsMinutes") > 0.0f ? Clock::now() + Seconds(Rand(100.0f, 240.0f)) : Clock::time_point::max();
            g_nextDivine = Flag("wcDivineComments") && Flag("wcDivines") && Num("wcDivineMinutes") > 0.0f
                               ? Clock::now() + Seconds(Rand(300.0f, 720.0f)) : Clock::time_point::max();
            g_nextNpcWhisper = (Flag("wcNpcWhispers") || Flag("wcNpcWhispersBetween")) && Num("wcNpcWhisperMinutes") > 0.0f
                                   ? Clock::now() + Seconds(Rand(150.0f, 360.0f)) : Clock::time_point::max();
            g_lastEventTurn = Clock::now();
            g_knowledgeRecheck = Clock::now() + 75s;
        }
        for (const auto& l : back) {
            Chat::Add(Chat::kWorld, l.who, l.text, WorldTarget(l), true);
        }
        for (const auto& l : whispers) Chat::Add(Chat::kWhisper, WhisperSpeaker(l), l.text, WhisperTarget(l), true);
        Util::RunOnGameThread([]() { RegisterDeedSinks(); });
        EnsureKnowledge();
        CheckDead();
        PushPage();
    }

    void PlayerSays(const std::string& a_text, const std::string& a_type, const std::string& a_pic, std::uint32_t a_re)
    {
        const auto text = Util::Trim(a_text);
        if (text.empty() && a_pic.empty()) return;
        if (!On()) {
            Chat::System("World chat is off (SKSE Menu Framework: SNChatbox > World chat).");
            return;
        }
        auto type = TypeOf(a_type);
        if (type.empty()) type = "chat";
        Line line{ Util::PlayerName(), text, true, "", "", type };
        line.pic = a_pic;   // the player's own picture (Snap): their words go beside it, no caption on it
        line.re = a_re;     // a comment on a post, from the picture view (1.13.0)
        if (a_re) {
            std::scoped_lock lock(g_lock);
            FillComment(line);
        }
        Post(line);
        NoteSeen(line, "player");
        MaybeTalkAbout(line);
        logger::debug("World chat: you wrote {} chars{}", text.size(), a_pic.empty() ? "" : " with a picture");
        if (!Available()) {
            Chat::System("World chat needs SkyrimNet: nobody can answer.");
            return;
        }
        if (!Flag("wcReplyToPlayer")) return;
        std::scoped_lock lock(g_lock);
        g_playerText += (g_playerText.empty() ? "" : "\n") + std::string("[") + TypeTag(type) + "] " + Readable(line);
        g_playerTurnAt = Clock::now() + 2s;
        if (Flag("wcReactions")) ScheduleReactions(Rand(40.0f, 80.0f));   // people react to what you post
    }

    bool Enabled() { return On(); }

    void PushPage() { PushPageNow(); }

    void PlayerReacts(const std::string& a_arg)
    {
        json a;
        try { a = json::parse(a_arg); } catch (...) { return; }
        const auto id = a.value("id", 0u);
        const auto r = a.value("r", std::string{});
        const int kind = a.value("b", 0);
        std::string note;
        json state;
        {
            std::scoped_lock lock(g_lock);
            auto* l = LineById(id);
            if (!l) note = "That post is too old to react to.";
            else if (OwnPost(*l, "")) note = "You can't react to your own post or news about you.";
            else if (!Flag("wcFlare") || !Flag("wcReactions")) note = "Reactions are off (SNChatbox > World chat > Flare).";
            else if (r == "emoji" || r == "like" || r == "dislike") {
                auto emoji = r == "like" ? std::string(kLikeEmoji) : r == "dislike" ? std::string(kDislikeEmoji) : CanonEmoji(a.value("e", std::string{}));
                if (!EmojiValue(emoji)) emoji.clear();
                const auto* mine = ReactOf(*l, "");
                if (!emoji.empty() && mine && mine->emoji == emoji) emoji.clear();   // the same again takes it back
                if (!emoji.empty() || mine) SetReaction(*l, "", emoji);
            } else if (r == "boost") {
                const int k = std::clamp(kind, 0, Flare::BoostCount() - 1);
                if (!BoostPost(*l, "", PlayerTier(), k)) {
                    note = std::format("Not enough hype left today for a {} ({} hype; {} left of {}).", Flare::BoostName(k), Flare::BoostCost(k),
                        Flare::HypeLeft("", PlayerTier(), GameDay()), Flare::HypeDaily(PlayerTier()));
                } else {
                    logger::info("World chat: you hyped post {} with a {}", id, Flare::BoostName(k));
                }
            }
            if (l) {
                state = ReactState(*l);
                state["hype"] = HypeState();
            }
        }
        if (!note.empty()) Chat::System(note);
        if (!state.is_null()) PushReacts({ state });
    }

    std::string RowNote()
    {
        std::scoped_lock lock(g_lock);
        return g_rowNote;
    }

    json FlareStatus()
    {
        json out;
        std::scoped_lock lock(g_lock);
        const int renown = Flare::Renown(""), standing = PlayerStanding(), tier = PlayerTier();
        out["renown"] = renown;
        out["standing"] = standing;
        out["tier"] = tier;
        out["title"] = Flare::TierName(tier);
        out["next"] = Flare::NextNeed(renown + standing);
        out["ladder"] = Flare::Ladder();
        out["hype"] = HypeState();
        out["fx"] = Flare::FxNames(tier);
        const auto catalog = Flare::BadgeCatalog();
        json badges = json::array();
        for (const auto& b : g_playerBadges) badges.push_back(catalog.contains(b) ? catalog[b].value("label", b) : b);
        out["badges"] = badges;
        json top = json::array();
        for (const auto& [name, points] : Flare::Top(12)) {
            if (name.empty()) continue;
            const auto* m = MemberOf(name);
            const int st = m ? StandingOf(*m) : 0, tierNow = m ? TierOfMember(*m) : std::min(Flare::Tier(points), Flare::kMortalCap);
            std::string badge;
            if (m) {
                const auto id = BadgeFor(*m);
                badge = id.empty() ? "" : catalog.contains(id) ? catalog[id].value("label", id) : id;
            }
            top.push_back({ { "name", m ? m->name : name }, { "renown", points }, { "standing", st }, { "tier", std::to_string(tierNow) + " " + Flare::TierName(tierNow) },
                { "badge", badge } });
        }
        out["top"] = top;
        return out;
    }

    // ---- whispers ------------------------------------------------------------------------------------------------
    void PlayerWhispers(const std::string& a_to, const std::string& a_text)
    {
        auto to = Util::Trim(a_to);
        const auto text = Util::Trim(a_text);
        if (to.empty() || text.empty()) return;
        if (!On()) {
            Chat::System("World chat is off (SKSE Menu Framework: SNChatbox > World chat).");
            return;
        }
        to = ResolveName(to);
        const auto key = Util::Lower(to);
        if (key == Util::Lower(Util::PlayerName())) {
            Chat::System("You can't whisper yourself.");
            return;
        }
        bool dead = false;
        {
            std::scoped_lock lock(g_lock);
            dead = g_dead.contains(key);
        }
        if (dead) {   // WoW's answer for a name that is not online
            Chat::System("No player named '" + to + "' is currently playing.");
            return;
        }
        if (NameSet("wcRemoved").contains(key)) {
            Chat::System("You are ignoring " + to + ". Unignore them to whisper.");
            return;
        }
        const Line whisper{ Util::PlayerName(), text, true, GroupOf(to), to };
        Post(whisper);
        NoteSeen(whisper, "player");
        logger::debug("World chat: you whispered {} ({} chars)", to, text.size());
        if (!Available()) {
            Chat::System("World chat needs SkyrimNet: nobody can answer.");
            return;
        }
        std::scoped_lock lock(g_lock);
        for (auto& w : g_whisperQueue) {
            if (Util::Lower(w.to) == key) {   // quick lines to the same person are answered together
                w.text += "\n" + text;
                w.at = Clock::now() + 2s;
                return;
            }
        }
        g_whisperQueue.push_back({ to, text, Clock::now() + 2s });
    }

    void WhisperCommand(const std::string& a_rest)
    {
        const auto rest = Util::Trim(a_rest);
        const auto lower = Util::Lower(rest);
        std::string best;
        {
            std::scoped_lock lock(g_lock);
            for (const auto& m : g_roster) {
                const auto n = Util::Lower(m.name);
                if (n.size() > best.size() && lower.starts_with(n) && (lower.size() == n.size() || lower[n.size()] == ' ')) best = m.name;
            }
        }
        if (best.empty()) best = rest.substr(0, rest.find(' '));
        const auto text = rest.size() > best.size() ? rest.substr(best.size()) : std::string{};
        if (Util::Trim(text).empty()) {
            Chat::System("Whisper whom? /w Name message");
            return;
        }
        PlayerWhispers(best, text);
    }

    void Reply(const std::string& a_text)
    {
        std::string to;
        {
            std::scoped_lock lock(g_lock);
            to = g_lastWhisperFrom;
        }
        if (to.empty()) {
            Chat::System("Nobody has whispered to you yet.");
            return;
        }
        PlayerWhispers(to, a_text);
    }

    void Ignore(const std::string& a_name)
    {
        const auto name = Util::Trim(a_name);
        if (name.empty()) return;
        auto removed = Config::Get("wcRemoved");
        if (!removed.is_array()) removed = json::array();
        for (const auto& r : removed) {
            if (r.is_string() && Util::Lower(r.get<std::string>()) == Util::Lower(name)) return;
        }
        removed.push_back(name);
        Config::Set("wcRemoved", removed);
        Chat::System(name + " is now being ignored.");
        Util::RunOnGameThread([]() { RebuildRoster(); });
    }

    void Unignore(const std::string& a_name)
    {
        const auto name = Util::Trim(a_name);
        if (name.empty()) return;
        Restore(name);
        Chat::System(name + " is no longer being ignored.");
    }

    void OnSetting(const std::string& a_key)
    {
        if (a_key == "worldChat" || a_key == "wcAware" || a_key == "wcLore") EnsureKnowledge();
        if (a_key == "wcNsfw") Util::RunOnGameThread([]() { RebuildRoster(); });   // children leave or come back
        if (a_key == "worldChat" || a_key == "wcTitles" || a_key == "wcNpcWhispersBetween" || a_key == "wcBadges" || a_key == "wcFlare" ||
            a_key == "wcFlareFx" || a_key == "wcPanel" || a_key == "wcPanelSide" || a_key == "wcReactions")
            PushPage();
        // A new timer, but never later than the one already running (only switching one off puts it off): turning the
        // news down to 2 minutes should not wait out what was left of the old 8.
        const auto sooner = [](Clock::time_point& a_next, void (*a_schedule)()) {
            const auto before = a_next;
            a_schedule();
            if (a_next != Clock::time_point::max() && before > Clock::now() && before < a_next) a_next = before;
        };
        if (a_key == "wcAmbientMinutes") {
            std::scoped_lock lock(g_lock);
            sooner(g_nextAmbient, ScheduleAmbient);
        }
        if (a_key == "wcAds" || a_key == "wcAdMinutes") {
            std::scoped_lock lock(g_lock);
            sooner(g_nextAd, ScheduleAd);
        }
        if (a_key == "wcNews" || a_key == "wcNewsMinutes") {
            std::scoped_lock lock(g_lock);
            sooner(g_nextNews, ScheduleNews);
        }
        if (a_key == "wcDivineComments" || a_key == "wcDivineMinutes" || a_key == "wcDivines") {
            std::scoped_lock lock(g_lock);
            sooner(g_nextDivine, ScheduleDivine);
        }
        if (a_key == "wcNpcWhispers" || a_key == "wcNpcWhispersBetween" || a_key == "wcNpcWhisperMinutes") {
            std::scoped_lock lock(g_lock);
            sooner(g_nextNpcWhisper, ScheduleNpcWhisper);
        }
        Util::RunOnGameThread([]() { RebuildRoster(); });
    }

    std::vector<RosterRow> Roster()
    {
        std::vector<RosterRow> out;
        const auto catalog = Flare::BadgeCatalog();
        std::scoped_lock lock(g_lock);
        for (const auto& m : g_roster) {
            RosterRow row{ m.name, m.role, m.group };
            row.flare = TierOfMember(m);
            if (const auto b = BadgeFor(m); !b.empty() && catalog.contains(b)) {
                row.badge = catalog[b].value("label", b);
                row.badgeColor = catalog[b].value("color", std::string{});
            }
            out.push_back(std::move(row));
        }
        return out;
    }

    std::vector<std::string> Dead()
    {
        std::scoped_lock lock(g_lock);
        return { g_dead.begin(), g_dead.end() };
    }

    std::string MenuNote()
    {
        std::scoped_lock lock(g_lock);
        return g_menuNote;
    }

    void Add(const std::string& a_name)
    {
        const auto name = Util::Trim(a_name);
        if (name.empty()) return;
        auto added = Config::Get("wcAdded");
        if (!added.is_array()) added = json::array();
        for (const auto& a : added) {
            if (a.is_string() && Util::Lower(a.get<std::string>()) == Util::Lower(name)) return;
        }
        added.push_back(name);
        Config::Set("wcAdded", added);
        auto removed = Config::Get("wcRemoved");
        if (removed.is_array()) {
            json kept = json::array();
            for (const auto& r : removed) {
                if (!(r.is_string() && Util::Lower(r.get<std::string>()) == Util::Lower(name))) kept.push_back(r);
            }
            Config::Set("wcRemoved", kept);
        }
        {
            std::scoped_lock lock(g_lock);
            g_dead.erase(Util::Lower(name));
            g_menuNote = name + " joined the World channel.";
        }
        Util::RunOnGameThread([]() { RebuildRoster(); });
    }

    void AddCrosshair()
    {
        Util::RunOnGameThread([]() {
            std::string note = "Nobody under the crosshair.";
            if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
                if (auto ref = pick->GetActiveTarget().get(); ref) {
                    if (auto* actor = ref->As<RE::Actor>(); actor && !actor->IsPlayerRef()) {
                        if (const char* name = actor->GetName(); name && *name) {
                            Add(Util::GameText(name));
                            return;
                        }
                    }
                }
            }
            std::scoped_lock lock(g_lock);
            g_menuNote = note;
        });
    }

    void Remove(const std::string& a_name)
    {
        auto removed = Config::Get("wcRemoved");
        if (!removed.is_array()) removed = json::array();
        removed.push_back(a_name);
        Config::Set("wcRemoved", removed);
        auto added = Config::Get("wcAdded");
        if (added.is_array()) {
            json kept = json::array();
            for (const auto& a : added) {
                if (!(a.is_string() && Util::Lower(a.get<std::string>()) == Util::Lower(a_name))) kept.push_back(a);
            }
            Config::Set("wcAdded", kept);
        }
        Util::RunOnGameThread([]() { RebuildRoster(); });
    }

    void Restore(const std::string& a_name)
    {
        auto removed = Config::Get("wcRemoved");
        if (!removed.is_array()) return;
        json kept = json::array();
        for (const auto& r : removed) {
            if (!(r.is_string() && Util::Lower(r.get<std::string>()) == Util::Lower(a_name))) kept.push_back(r);
        }
        Config::Set("wcRemoved", kept);
        Util::RunOnGameThread([]() { RebuildRoster(); });
    }

    void ClearDead()
    {
        {
            std::scoped_lock lock(g_lock);
            g_dead.clear();
        }
        Util::RunOnGameThread([]() { RebuildRoster(); });
    }

    void OnSave(SKSE::SerializationInterface* a_intfc)
    {
        json j;
        {
            std::scoped_lock lock(g_lock);
            json log = json::array(), events = json::array(), met = json::array();
            for (const auto& l : g_log) {
                json e = { { "who", l.who }, { "text", l.text }, { "player", l.player }, { "group", l.group }, { "type", l.type } };
                if (!l.pic.empty()) {
                    e["pic"] = l.pic;
                    e["cap"] = l.cap;
                }
                if (l.id) e["id"] = l.id;
                if (!l.subjects.empty()) e["subjects"] = l.subjects;
                if (!l.reacts.empty()) {
                    json r = json::array();
                    for (const auto& x : l.reacts) r.push_back({ x.name, x.value, x.emoji });
                    e["reacts"] = r;
                }
                if (l.re) e["re"] = { l.re, l.reWho, l.reText, l.rePic };
                if (!l.boostedBy.empty()) {
                    json b = json::array();
                    for (const auto& [n, k] : l.boostedBy) b.push_back({ n, k });
                    e["boosted"] = b;
                }
                log.push_back(std::move(e));
            }
            for (const auto& e : g_events) events.push_back(e);
            for (const auto& m : g_met) met.push_back({ { "name", m.name }, { "base", m.base } });
            json whispers = json::array();
            for (const auto& w : g_whispers) {
                whispers.push_back({ { "who", w.who }, { "text", w.text }, { "player", w.player }, { "group", w.group }, { "with", w.with },
                    { "type", w.type } });   // "npc": between two NPCs
            }
            json questAds = json::array();
            for (const auto& [id, qa] : g_questAds) questAds.push_back({ { "quest", id }, { "count", qa.count } });
            json own = json::object();
            for (const auto& [name, posts] : g_own) {
                json list = json::array();
                for (const auto& a : posts) list.push_back({ a.day, a.type, a.text });
                if (!list.empty()) own[name] = std::move(list);
            }
            j = { { "own", own }, { "log", log }, { "events", events }, { "met", met }, { "dead", json(g_dead) }, { "whispers", whispers },
                { "lastWhisperFrom", g_lastWhisperFrom }, { "questAds", questAds }, { "renown", Flare::Save() },
                { "hype", Flare::SaveHype() }, { "received", Flare::SaveReceived() }, { "nextPost", g_nextPostId } };
        }
        const auto text = Util::Dump(j);
        if (!a_intfc->OpenRecord(kRecord, kRecordVersion)) return;
        const auto size = static_cast<std::uint32_t>(text.size());
        a_intfc->WriteRecordData(size);
        a_intfc->WriteRecordData(text.data(), size);
    }

    void OnLoad(SKSE::SerializationInterface* a_intfc)
    {
        std::uint32_t type = 0, version = 0, length = 0;
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            if (type != kRecord || version != kRecordVersion) continue;
            std::uint32_t size = 0;
            if (!a_intfc->ReadRecordData(size) || size > 4 * 1024 * 1024) continue;
            std::string text(size, '\0');
            if (!a_intfc->ReadRecordData(text.data(), size)) continue;
            try {
                const auto j = json::parse(text);
                std::scoped_lock lock(g_lock);
                g_log.clear();
                for (const auto& l : j.value("log", json::array())) {
                    Line line{ l.value("who", std::string{}), l.value("text", std::string{}), l.value("player", false), l.value("group", std::string{}),
                        "", l.value("type", std::string{}), l.value("pic", std::string{}) };
                    if (!line.pic.empty()) {   // before 1.12.0 a picture's text was its caption
                        if (l.contains("cap")) line.cap = l.value("cap", std::string{});
                        else if (line.text != kNoCaption) line.cap = std::exchange(line.text, std::string{});
                        if (line.text == kNoCaption) line.text.clear();
                    }
                    line.id = l.value("id", 0u);
                    for (const auto& s : l.value("subjects", json::array())) {
                        if (s.is_string()) line.subjects.push_back(s.get<std::string>());
                    }
                    for (const auto& r : l.value("reacts", json::array())) {   // counts follow from who gave them
                        if (!r.is_array() || r.size() < 2 || !r[0].is_string() || !r[1].is_number_integer()) continue;
                        const int raw = r[1].get<int>();
                        std::string emoji = r.size() > 2 && r[2].is_string() ? r[2].get<std::string>() : std::string{};
                        if (emoji.empty() || !EmojiValue(emoji)) emoji = std::string(raw > 0 ? kLikeEmoji : raw < 0 ? kDislikeEmoji : kLikeEmoji);   // before 1.13.0
                        const int v = EmojiValue(emoji).value_or(0);
                        line.reacts.push_back({ r[0].get<std::string>(), v, emoji });
                        if (v > 0) ++line.likes;
                        else if (v < 0) ++line.dislikes;
                    }
                    if (const auto re = l.find("re"); re != l.end() && re->is_array() && re->size() == 4 && (*re)[0].is_number_unsigned()) {
                        line.re = (*re)[0].get<std::uint32_t>();
                        line.reWho = (*re)[1].is_string() ? (*re)[1].get<std::string>() : std::string{};
                        line.reText = (*re)[2].is_string() ? (*re)[2].get<std::string>() : std::string{};
                        line.rePic = (*re)[3].is_string() ? (*re)[3].get<std::string>() : std::string{};
                    }
                    for (const auto& b : l.value("boosted", json::array())) {
                        if (!b.is_array() || b.size() != 2 || !b[0].is_string() || !b[1].is_number_integer()) continue;
                        const int k = std::clamp(b[1].get<int>(), 0, Flare::BoostCount() - 1);
                        line.boostedBy.emplace_back(b[0].get<std::string>(), k);
                        ++line.boosts[k];
                    }
                    g_log.push_back(std::move(line));
                }
                g_nextPostId = std::max<std::uint32_t>(j.value("nextPost", 1u), 1u);
                for (const auto& l : g_log) g_nextPostId = std::max(g_nextPostId, l.id + 1);
                g_reactedUpTo = g_nextPostId - 1;   // the saved posts had their reactions; only new ones get a pass
                g_reactQueue.clear();
                g_events.clear();
                for (const auto& e : j.value("events", json::array())) {
                    if (e.is_string()) g_events.push_back(e.get<std::string>());
                }
                g_met.clear();
                for (const auto& m : j.value("met", json::array())) {
                    RE::FormID base = m.value("base", 0u), resolved = 0;
                    if (base && !a_intfc->ResolveFormID(base, resolved)) resolved = 0;
                    g_met.push_back({ m.value("name", std::string{}), "someone " + Util::PlayerName() + " has met", "met", resolved });
                }
                g_dead.clear();
                for (const auto& d : j.value("dead", json::array())) {
                    if (d.is_string()) g_dead.insert(d.get<std::string>());
                }
                g_whispers.clear();
                for (const auto& w : j.value("whispers", json::array())) {
                    Line l{ w.value("who", std::string{}), w.value("text", std::string{}), w.value("player", false), w.value("group", std::string{}),
                        w.value("with", std::string{}), w.value("type", std::string{}) };
                    if (!l.with.empty()) g_whispers.push_back(std::move(l));
                }
                g_lastWhisperFrom = j.value("lastWhisperFrom", std::string{});
                g_own.clear();
                if (const auto own = j.find("own"); own != j.end() && own->is_object()) {
                    for (const auto& [name, list] : own->items()) {
                        auto& d = g_own[name];
                        for (const auto& a : list) {
                            if (a.is_array() && a.size() == 3 && a[0].is_number_integer() && a[1].is_string() && a[2].is_string())
                                d.push_back({ a[0].get<int>(), a[1].get<std::string>(), a[2].get<std::string>() });
                        }
                        while (d.size() > 50) d.pop_front();
                    }
                } else {   // a save from before 1.13.0: what the log still holds
                    for (const auto& l : g_log) {
                        if (l.who.empty() || l.player) continue;
                        auto text = Readable(l);
                        if (text.size() > 260) text = text.substr(0, 260) + "...";
                        g_own[Util::Lower(l.who)].push_back({ GameDay(), l.type.empty() ? std::string("chat") : l.type, std::move(text) });
                    }
                }
                Flare::Load(j.value("renown", json::object()));
                Flare::LoadHype(j.value("hype", json::object()));
                Flare::LoadReceived(j.value("received", json::object()));
                g_questAds.clear();
                for (const auto& q : j.value("questAds", json::array())) {
                    RE::FormID id = q.value("quest", 0u), resolved = 0;
                    if (id && a_intfc->ResolveFormID(id, resolved) && resolved) g_questAds[resolved].count = q.value("count", 0);
                }
                logger::info("World chat: {} line(s), {} NPC(s) met and {} dead read from the save", g_log.size(), g_met.size(), g_dead.size());
            } catch (const std::exception& e) {
                logger::warn("World chat: the saved chat could not be read: {}", e.what());
            }
        }
    }

    void OnRevert(SKSE::SerializationInterface*)
    {
        std::scoped_lock lock(g_lock);
        g_log.clear();
        g_own.clear();
        g_events.clear();
        g_newEvents.clear();
        g_met.clear();
        g_dead.clear();
        g_burst.clear();
        g_questSeen.clear();
        g_whispers.clear();
        g_whisperQueue.clear();
        g_lastWhisperFrom.clear();
        g_questAds.clear();
        g_nextPostId = 1;
        g_reactedUpTo = 0;
        g_reactQueue.clear();
        g_kills.clear();
        g_clearedSeen.clear();
        g_questsDone.clear();
        Flare::Clear();
    }
}
