#include "SNChatbox.h"

// SNC:SMF-API: SKSE Menu Framework (Nexus 120352) draws Dear ImGui menus for SKSE plugins through its own DLL; the
// vendored header (include/smf/SKSEMenuFramework.h) finds SKSEMenuFramework.dll's exports at run time, so without that
// mod nothing here runs and SNChatbox works as before. The section is "SNChatbox" in its menu (its own hotkey opens it).
// Every change is saved at once to SNChatbox_Settings.json (see Config); the box's own look stays on its gear page.

#define _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
#include "SKSEMenuFramework.h"

namespace
{
    using namespace ImGuiMCP;

    std::atomic_bool g_capturing{ false };   // the next key pressed becomes the open key

    // DirectInput scan codes, as the game's keyboard events carry them.
    std::string KeyLabel(std::uint32_t a_code)
    {
        static const std::unordered_map<std::uint32_t, const char*> kNames = {
            { 1, "Escape" }, { 2, "1" }, { 3, "2" }, { 4, "3" }, { 5, "4" }, { 6, "5" }, { 7, "6" }, { 8, "7" }, { 9, "8" },
            { 10, "9" }, { 11, "0" }, { 12, "-" }, { 13, "=" }, { 14, "Backspace" }, { 15, "Tab" }, { 16, "Q" }, { 17, "W" },
            { 18, "E" }, { 19, "R" }, { 20, "T" }, { 21, "Y" }, { 22, "U" }, { 23, "I" }, { 24, "O" }, { 25, "P" }, { 26, "[" },
            { 27, "]" }, { 28, "Enter" }, { 29, "Left Ctrl" }, { 30, "A" }, { 31, "S" }, { 32, "D" }, { 33, "F" }, { 34, "G" },
            { 35, "H" }, { 36, "J" }, { 37, "K" }, { 38, "L" }, { 39, ";" }, { 40, "'" }, { 41, "`" }, { 42, "Left Shift" },
            { 43, "\\" }, { 44, "Z" }, { 45, "X" }, { 46, "C" }, { 47, "V" }, { 48, "B" }, { 49, "N" }, { 50, "M" }, { 51, "," },
            { 52, "." }, { 53, "/" }, { 54, "Right Shift" }, { 55, "Num *" }, { 56, "Left Alt" }, { 57, "Space" },
            { 58, "Caps Lock" }, { 59, "F1" }, { 60, "F2" }, { 61, "F3" }, { 62, "F4" }, { 63, "F5" }, { 64, "F6" }, { 65, "F7" },
            { 66, "F8" }, { 67, "F9" }, { 68, "F10" }, { 69, "Num Lock" }, { 70, "Scroll Lock" }, { 71, "Num 7" },
            { 72, "Num 8" }, { 73, "Num 9" }, { 74, "Num -" }, { 75, "Num 4" }, { 76, "Num 5" }, { 77, "Num 6" }, { 78, "Num +" },
            { 79, "Num 1" }, { 80, "Num 2" }, { 81, "Num 3" }, { 82, "Num 0" }, { 83, "Num ." }, { 87, "F11" }, { 88, "F12" },
            { 156, "Num Enter" }, { 157, "Right Ctrl" }, { 181, "Num /" }, { 183, "Print Screen" }, { 184, "Right Alt" },
            { 197, "Pause" }, { 199, "Home" }, { 200, "Up" }, { 201, "Page Up" }, { 203, "Left" }, { 205, "Right" },
            { 207, "End" }, { 208, "Down" }, { 209, "Page Down" }, { 210, "Insert" }, { 211, "Delete" },
        };
        const auto it = kNames.find(a_code);
        return it != kNames.end() ? it->second : std::format("key {}", a_code);
    }

    void Save(const char* a_key, const json& a_value)
    {
        Config::Set(a_key, a_value);
        const std::string key = a_key;
        if (key == "worldChat" || key.starts_with("wc")) WorldChat::OnSetting(key);
    }

    void Tip(const char* a_text)
    {
        if (IsItemHovered()) {
            SetTooltip("%s", a_text);
        }
    }

    // Widgets take their ImGui ID from the setting's key ("label###key"), not the label: two settings with the same
    // label ("One about every") would otherwise be one widget and move together.
    std::string Id(const char* a_label, const char* a_key) { return std::string(a_label) + "###" + a_key; }

    ImVec4 HexColor(const std::string& a_hex)
    {
        unsigned v = 0xC9A84C;
        if (a_hex.size() == 7 && a_hex[0] == '#') v = static_cast<unsigned>(std::strtoul(a_hex.c_str() + 1, nullptr, 16));
        return ImVec4(((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f, 1.0f);
    }
    // The flare tiers' colours in the menu, as the box shows their glow.
    ImVec4 FlareColor(int a_tier)
    {
        static constexpr const char* kColors[] = { "#9a927e", "#e8b36a", "#d9a94e", "#7fd0ff", "#a9b8ff", "#ffd75e", "#5fe0ff", "#ff7a5a",
            "#ff9ae0", "#fff1b8", "#c9a0ff" };
        return HexColor(kColors[std::clamp(a_tier, 0, 10)]);
    }

    // Each NPC's meme pictures: pick someone, see the pictures with their descriptions, delete one or have them all
    // taken again.
    void PictureChecker()
    {
        static std::string who;
        const auto all = Pictures::All();
        if (all.empty()) {
            TextDisabled("No pictures yet. They are taken of people of the channel near you, one at a time.");
            return;
        }
        if (!TreeNode("Pictures of each NPC###wcPicChecker")) return;
        std::size_t count = 0;
        for (const auto& [name, pics] : all) count += pics.size();
        TextDisabled("%zu pictures of %zu people, in Data/Magelight/SNChatbox/pictures (under MO2: overwrite).", count, all.size());
        const auto* chosen = &all.front();
        for (const auto& row : all) {
            if (row.first == who) chosen = &row;
        }
        who = chosen->first;   // (1.11.0 set this after the list, so a pick in it never stuck)
        const auto preview = chosen->first + " (" + std::to_string(chosen->second.size()) + ")";
        SetNextItemWidth(260.0f);
        if (BeginCombo("Whose###wcPicWho", preview.c_str())) {
            for (const auto& row : all) {
                const auto label = row.first + " (" + std::to_string(row.second.size()) + ")###wcPicWho_" + row.first;
                if (Selectable(label.c_str(), &row == chosen)) {
                    who = row.first;
                    chosen = &row;
                }
            }
            EndCombo();
        }
        SameLine();
        if (Button("Take theirs again###wcPicRetake")) {
            Pictures::ForgetPerson(who);
            TreePop();
            return;
        }
        // Previews at 224 px; a click opens the picture itself at full size (640 px, less on a short screen).
        static std::string viewFile, viewDescription;
        bool openView = false;
        const float size = 224.0f, avail = GetContentRegionAvail().x;
        const int perRow = std::max(1, static_cast<int>(avail / (size + 12.0f)));
        std::string removeId;
        int col = 0;
        for (const auto& p : chosen->second) {
            PushID(p.id.c_str());
            if (col > 0) SameLine();
            BeginGroup();
            const auto path = Pictures::PathOf(p.file);
            const auto tex = path.empty() ? ImTextureID{} : SKSEMenuFramework::LoadTexture(path, { size, size });
            if (tex) Image(tex, ImVec2(size, size));
            else Button(path.empty() ? "missing" : "no preview", ImVec2(size, size));
            if (tex && IsItemClicked()) {
                viewFile = p.file;
                viewDescription = p.description;
                openView = true;
            }
            if (IsItemHovered()) SetTooltip("%s\n%s\n(click for full size)", p.description.c_str(), p.file.c_str());
            if (SmallButton("Delete")) removeId = p.id;
            SameLine();
            TextDisabled("%s", p.id.c_str());
            EndGroup();
            PopID();
            if (++col >= perRow) col = 0;
        }
        if (!removeId.empty()) {
            for (const auto& p : chosen->second) {
                if (p.id == removeId) {
                    SKSEMenuFramework::DisposeTexture(Pictures::PathOf(p.file));
                    if (const auto full = Pictures::FullOf(p.file); !full.empty()) SKSEMenuFramework::DisposeTexture(full);
                    if (p.file == viewFile) viewFile.clear();
                }
            }
            Pictures::Remove(who, removeId);
        }
        if (openView) OpenPopup("Picture###wcPicView");
        bool viewing = true;
        if (BeginPopupModal("Picture###wcPicView", &viewing, ImGuiWindowFlags_AlwaysAutoResize)) {
            const float side = std::min(640.0f, std::max(256.0f, GetMainViewport()->Size.y * 0.75f));
            const auto full = viewFile.empty() ? std::string{} : Pictures::FullOf(viewFile);
            auto tex = full.empty() ? ImTextureID{} : SKSEMenuFramework::LoadTexture(full, { side, side });
            if (!tex && !viewFile.empty()) {   // the preview, larger, if the JPEG does not load
                const auto thumb = Pictures::PathOf(viewFile);
                if (!thumb.empty()) tex = SKSEMenuFramework::LoadTexture(thumb, { side, side });
            }
            if (tex) {
                Image(tex, ImVec2(side, side));
                if (IsItemClicked()) CloseCurrentPopup();
            } else {
                TextDisabled("The picture is gone from the folder.");
            }
            PushTextWrapPos(side);
            TextDisabled("%s", viewDescription.c_str());
            PopTextWrapPos();
            if (Button("Close###wcPicViewClose")) CloseCurrentPopup();
            EndPopup();
        }
        TreePop();
    }

    // The player's flare and badges, the ladder of tiers and who burns brightest in the hum.
    void FlarePanel()
    {
        const auto s = WorldChat::FlareStatus();
        const int tier = std::clamp(s.value("tier", 0), 0, 10);
        const int score = s.value("renown", 0) + s.value("standing", 0), next = s.value("next", 0);
        Text("Your flare:");
        SameLine();
        if (tier) TextColored(FlareColor(tier), "%d %s", tier, Flare::TierName(tier));
        else TextDisabled("none yet");
        SameLine();
        TextDisabled("(score %d: renown %d + standing %d from your level)", score, s.value("renown", 0), s.value("standing", 0));
        if (next > 0) {
            const int from = tier ? Flare::StandingFor(tier) : 0;
            const float part = next > from ? static_cast<float>(score - from) / static_cast<float>(next - from) : 1.0f;
            const auto label = std::format("{} / {} to {} {}", score, next, tier + 1, Flare::TierName(tier + 1));
            ProgressBar(std::clamp(part, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f), label.c_str());
        } else {
            TextDisabled("Mythic is as bright as a mortal burns.");
        }
        if (const auto fx = s.value("fx", json::array()); tier > 0 && fx.is_array() && !fx.empty()) {
            const auto v = Config::Values();
            const int chosen = std::clamp(v.value("wcFlareFx", 1) - 1, 0, static_cast<int>(fx.size()) - 1);
            const auto preview = fx[chosen].get<std::string>();
            SetNextItemWidth(220.0f);
            if (BeginCombo("Your effect###wcFlareFx", preview.c_str())) {
                for (int i = 0; i < static_cast<int>(fx.size()); ++i) {
                    if (Selectable(fx[i].get<std::string>().c_str(), i == chosen)) Save("wcFlareFx", i + 1);
                }
                EndCombo();
            }
            Tip("The look of your name at your tier, as Discord lets you pick an effect. Each tier offers its own; NPCs "
                "get one of theirs at random, kept for good. From Crowned on they move: shines, glints, sparks, embers, "
                "lightning, halos, comets.");
        }
        if (const auto hype = s.value("hype", json::object()); hype.is_object()) {
            Text("Hype today: %d of %d", hype.value("left", 0), hype.value("daily", 0));
            SameLine();
            TextDisabled("(a new day, a new measure)");
        }
        std::string badges;
        for (const auto& b : s.value("badges", json::array())) badges += (badges.empty() ? "" : ", ") + b.get<std::string>();
        Text("Your badges: %s", badges.empty() ? "none (join a guild, a court or an order)" : badges.c_str());

        if (TreeNode("The ten tiers###wcFlareLadder")) {
            TextWrapped("Renown is resonance: the lattice tunes itself to the voices the hum favours. A like on a post is +1 "
                        "for its writer, a dislike -1, a hype boost its hype / 10 (a Spark +1 up to a Thu'um +50), and deeds "
                        "told as news earn what they are worth: a troll +4, a giant +6, a dragon priest +12, a quest finished +5 "
                        "(+3 each for the party), a place cleared +3 (+2), a dragon soul +4. Standing is where one starts: your "
                        "level x 2, jarls Crowned, the Emperor and living legends Heartsung, demigods Mythic, the gods and "
                        "Princes Ascendant, the greatest of them Et'Ada. Mortals stop at Mythic.");
            static constexpr const char* kWho[] = { "", "a voice the hum has started to carry", "townsfolk people talk about",
                "guild members of note; the Dwemer glyphs wake", "courts, guild masters, the great families' heads",
                "jarls and generals", "claimants to the throne, the war's leaders", "the Emperor, living legends, the eldest dragons",
                "demigods: Alduin, Tsun (the mortal limit)", "the Divines and the Princes", "Akatosh and the mightiest Princes" };
            if (BeginTable("##wcLadder", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                TableSetupColumn("Tier", ImGuiTableColumnFlags_WidthStretch, 0.9f);
                TableSetupColumn("Score", ImGuiTableColumnFlags_WidthStretch, 0.4f);
                TableSetupColumn("Who starts there", ImGuiTableColumnFlags_WidthStretch, 2.2f);
                TableHeadersRow();
                for (const auto& l : s.value("ladder", json::array())) {
                    const int t = l.value("tier", 0);
                    TableNextRow();
                    TableNextColumn();
                    TextColored(FlareColor(t), "%d %s", t, l.value("title", std::string{}).c_str());
                    TableNextColumn();
                    Text("%d", l.value("need", 0));
                    TableNextColumn();
                    TextDisabled("%s", kWho[std::clamp(t, 0, 10)]);
                }
                EndTable();
            }
            TreePop();
        }
        const auto top = s.value("top", json::array());
        if (top.empty() || !TreeNode("Most renowned###wcFlareTop")) return;
        if (BeginTable("##wcFlareTable", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.6f);
            TableSetupColumn("Flare", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            TableSetupColumn("Renown", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            TableSetupColumn("Badge", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            TableHeadersRow();
            for (const auto& r : top) {
                TableNextRow();
                TableNextColumn();
                TextUnformatted(r.value("name", std::string{}).c_str());
                TableNextColumn();
                TextUnformatted(r.value("tier", std::string{}).c_str());
                TableNextColumn();
                Text("%d", r.value("renown", 0));
                TableNextColumn();
                TextUnformatted(r.value("badge", std::string{}).c_str());
            }
            EndTable();
        }
        TreePop();
    }

    void Toggle(const json& a_v, const char* a_key, const char* a_label, const char* a_tip)
    {
        bool on = a_v.value(a_key, false);
        if (Checkbox(Id(a_label, a_key).c_str(), &on)) {
            Save(a_key, on);
        }
        Tip(a_tip);
    }

    // A slider is saved when it is let go (or its typed value entered), not on every frame of the drag.
    std::unordered_map<std::string, float> g_dragging;

    void Slider(const json& a_v, const char* a_key, const char* a_label, float a_min, float a_max, const char* a_format,
        bool a_int, const char* a_tip, bool a_halves = false)
    {
        const auto it = g_dragging.find(a_key);
        float value = it != g_dragging.end() ? it->second : a_v.value(a_key, a_min);
        SetNextItemWidth(260.0f);
        SliderFloat(Id(a_label, a_key).c_str(), &value, a_min, a_max, a_format, ImGuiSliderFlags_AlwaysClamp);
        Tip(a_tip);
        if (IsItemDeactivatedAfterEdit()) {
            g_dragging.erase(a_key);
            if (a_int) {
                Save(a_key, static_cast<int>(std::lround(value)));
            } else if (a_halves) {
                Save(a_key, std::round(value * 2.0f) / 2.0f);
            } else {
                Save(a_key, std::round(value));
            }
        } else if (IsItemActive()) {
            g_dragging[a_key] = value;
        } else {
            g_dragging.erase(a_key);
        }
    }

    void Choice(const json& a_v, const char* a_key, const char* a_label,
        std::initializer_list<std::pair<const char*, const char*>> a_options, const char* a_tip)
    {
        const auto current = Util::Lower(a_v.value(a_key, std::string{}));
        const char* preview = current.c_str();
        for (const auto& [value, label] : a_options) {
            if (current == value) preview = label;
        }
        SetNextItemWidth(260.0f);
        if (BeginCombo(Id(a_label, a_key).c_str(), preview)) {
            for (const auto& [value, label] : a_options) {
                if (Selectable(label, current == value)) {
                    Save(a_key, std::string(value));
                }
            }
            EndCombo();
        }
        Tip(a_tip);
    }

    void __stdcall RenderSettings()
    {
        const auto v = Config::Values();

        SeparatorText("Opening the box");
        Text("Open key: %s", KeyLabel(static_cast<std::uint32_t>(v.value("openKey", 28))).c_str());
        SameLine();
        if (g_capturing.load()) {
            Button("Press a key... (Escape cancels)");
        } else if (Button("Change##openKey")) {
            g_capturing = true;
        }
        Toggle(v, "openInDialogue", "Open it in the dialogue menu too",
            "In the dialogue menu Enter picks topics, so the box does not open there unless this is on.");
        Toggle(v, "pauseGame", "Pause the game while typing", "Takes effect the next time the box opens.");
        Toggle(v, "closeAfterSend", "Close the box after sending", "Off keeps it open for the next line.");

        SeparatorText("What you send");
        Toggle(v, "playerTTS", "Speak your line with SkyrimNet's player voice", "Off sends the line silently.");
        Slider(v, "targetMaxDistance", "Who you talk to: range", 200.0f, 10000.0f, "%.0f units", false,
            "The NPC under the crosshair, the last NPC who spoke to you, or the one you name with @ must be this close "
            "(about 70 units to a metre).");

        SeparatorText("What the box shows");
        Toggle(v, "captureGameSubtitles", "The game's own subtitles", "Vanilla and mod dialogue that is not SkyrimNet's.");
        Slider(v, "floatingMaxDistance", "Overheard lines: range", 200.0f, 10000.0f, "%.0f units", false,
            "Lines NPCs say to each other (floating subtitles) are shown from this close.");
        Toggle(v, "captureNotifications", "The game's notifications", "The messages at the top left of the screen.");
        Toggle(v, "hideInMenus", "Hide in menus", "Inventory, map, journal and other full-screen menus hide the box.");
        Toggle(v, "othersOnTop", "Let other UI draw over the box",
            "Other mods' Magelight pages are drawn over the box, and it steps aside while another mod's menu "
            "(a SkyUI or UIExtensions menu, a mod's own menu, a message box), a SKSE Menu Framework window or another "
            "page that takes input is open. Takes effect at once.");
        Toggle(v, "prefillHistory", "Fill it with recent history after a load",
            "SkyrimNet's recent events, so the box is not empty when a save loads.");
        BeginDisabled(!v.value("prefillHistory", true));
        Slider(v, "prefillCount", "Lines of history", 5.0f, 100.0f, "%.0f", true, "How many recent events fill the box.");
        EndDisabled();
        Slider(v, "maxMessages", "Lines kept", 20.0f, 2000.0f, "%.0f", true, "Older lines drop off the top.");

        SeparatorText("Advanced");
        Choice(v, "logLevel", "Log", { { "info", "Normal" }, { "debug", "Detailed (debug)" } },
            "Detailed also traces keys, sends, SkyrimNet's answers and captured lines in SNChatbox.log (never the "
            "text itself). Takes effect at once.");

        Spacing();
        TextDisabled("The box's look (font, colours, filters, tabs) is on its own gear page.");
        TextDisabled("Saved at once to SKSE/Plugins/SNChatbox_Settings.json.");
    }

    // Roster groups in menu order: key, name in the table.
    constexpr std::pair<const char*, const char*> kGroups[] = { { "court", "court" }, { "faction", "faction" },
        { "notable", "townsfolk" }, { "legend", "legend" }, { "divine", "Daedra/god" }, { "follower", "follower" },
        { "met", "met" }, { "local", "local trade" }, { "questgiver", "quest giver" }, { "added", "added" } };

    const char* GroupName(const std::string& a_group)
    {
        for (const auto& [key, name] : kGroups) {
            if (a_group == key) return name;
        }
        return a_group.empty() ? "-" : "added";
    }

    // Case-insensitive "contains" for the roster search (UTF-8 bytes compared as they are; ASCII folded).
    bool Contains(std::string_view a_hay, std::string_view a_needle)
    {
        if (a_needle.empty()) return true;
        const auto it = std::search(a_hay.begin(), a_hay.end(), a_needle.begin(), a_needle.end(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        return it != a_hay.end();
    }

    // A combo or button wide enough for its longest text in the menu's own font (fixed widths cut words off at
    // bigger UI scales).
    float FitWidth(const std::vector<std::string>& a_texts, bool a_arrow)
    {
        float w = 0.0f;
        for (const auto& t : a_texts) w = std::max(w, CalcTextSize(t.c_str()).x);
        return w + GetStyle()->FramePadding.x * 2.0f + (a_arrow ? GetFrameHeight() : 0.0f) + 6.0f;
    }

    // The roster as one table: search, filters by group and by status, sorting by any column (click its header). The
    // table is as long as the list and scrolls with the page.
    void RosterTable(const json& a_v)
    {
        struct Row
        {
            int order;
            std::string name, group, role;
            int status;   // 0 in the channel, 1 taken out or ignored, 2 dead in this game
            int flare = 0;
            std::string badge, badgeColor;
        };
        std::vector<Row> rows;
        for (const auto& m : WorldChat::Roster()) rows.push_back({ static_cast<int>(rows.size()), m.name, m.group, m.role, 0, m.flare, m.badge, m.badgeColor });
        const auto removed = a_v.value("wcRemoved", json::array());
        if (removed.is_array()) {
            for (const auto& r : removed) {
                if (r.is_string()) rows.push_back({ static_cast<int>(rows.size()), r.get<std::string>(), "", "", 1 });
            }
        }
        const auto dead = WorldChat::Dead();
        for (const auto& d : dead) rows.push_back({ static_cast<int>(rows.size()), d, "", "", 2 });

        static char search[96] = {};
        static std::string group;   // "" = all
        static int status = 0;      // 0 in the channel, 1 taken out, 2 dead, 3 everyone
        static const char* kStatus[] = { "In the channel", "Taken out or ignored", "Dead in this game", "Everyone" };

        SetNextItemWidth(FitWidth({ "Search name or role..." }, false) + 60.0f);
        InputTextWithHint("##wcSearch", "Search name or role", search, sizeof(search));
        Tip("Shows only those whose name, role or group contains this.");
        SameLine();
        SetNextItemWidth(FitWidth({ kStatus[0], kStatus[1], kStatus[2], kStatus[3] }, true));
        if (BeginCombo("##wcStatus", kStatus[status])) {
            for (int i = 0; i < 4; ++i) {
                if (Selectable(kStatus[i], status == i)) status = i;
            }
            EndCombo();
        }
        SameLine();
        std::map<std::string, int> counts;
        for (const auto& r : rows) {
            if (r.status == 0) ++counts[r.group];
        }
        const std::string preview = group.empty() ? "All groups" : std::format("{} ({})", GroupName(group), counts[group]);
        std::vector<std::string> groupTexts{ "All groups" };
        for (const auto& [key, n] : counts) groupTexts.push_back(std::format("{} ({})", GroupName(key), n));
        SetNextItemWidth(FitWidth(groupTexts, true));
        if (BeginCombo("##wcGroup", preview.c_str())) {
            if (Selectable("All groups", group.empty())) group.clear();
            for (const auto& [key, name] : kGroups) {
                const auto it = counts.find(key);
                if (it == counts.end()) continue;
                if (Selectable(std::format("{} ({})", name, it->second).c_str(), group == key)) group = key;
            }
            EndCombo();
        }
        Tip("Groups apply to those in the channel; the taken out and the dead are listed by name only.");
        if (search[0] || !group.empty() || status != 0) {
            SameLine();
            if (SmallButton("Clear")) {
                search[0] = 0;
                group.clear();
                status = 0;
            }
        }

        std::vector<Row*> shown;
        for (auto& r : rows) {
            if (status != 3 && r.status != status) continue;
            if (!group.empty() && r.group != group) continue;
            if (!Contains(r.name, search) && !Contains(r.role, search) && !Contains(GroupName(r.group), search) && !Contains(r.badge, search) &&
                !(r.flare && Contains(Flare::TierName(r.flare), search)))
                continue;
            shown.push_back(&r);
        }

        TextDisabled("%zu shown of %zu in the channel. Click a column to sort by it, again to reverse.", shown.size(),
            static_cast<std::size_t>(std::count_if(rows.begin(), rows.end(), [](const Row& r) { return r.status == 0; })));
        // No scroll area of its own: the whole list is part of the page, which scrolls as before.
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                          ImGuiTableFlags_SizingStretchProp;
        if (!BeginTable("##wcRosterTable", 7, flags)) return;
        TableSetupColumn("#", ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_WidthFixed, CalcTextSize("0000").x + 8.0f, 0);
        TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.4f, 1);
        float groupWidth = CalcTextSize("taken out").x;
        for (const auto& [key, name] : kGroups) groupWidth = std::max(groupWidth, CalcTextSize(name).x);
        TableSetupColumn("Group", ImGuiTableColumnFlags_WidthFixed, groupWidth + 16.0f, 2);
        TableSetupColumn("Flare", ImGuiTableColumnFlags_WidthFixed, CalcTextSize("10 Heartsung").x + 12.0f, 5);
        TableSetupColumn("Badge", ImGuiTableColumnFlags_WidthStretch, 1.0f, 6);
        TableSetupColumn("Role", ImGuiTableColumnFlags_WidthStretch, 2.0f, 3);
        TableSetupColumn("##action", ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_WidthFixed, FitWidth({ "Restore", "Remove" }, false) + 4.0f, 4);
        TableHeadersRow();

        if (auto* specs = TableGetSortSpecs(); specs && specs->SpecsCount > 0 && specs->Specs) {
            const auto column = specs->Specs[0].ColumnUserID;
            const bool asc = specs->Specs[0].SortDirection != ImGuiSortDirection_Descending;
            const auto key = [&](const Row* r) -> std::tuple<std::string, int> {
                switch (column) {
                case 1: return { Util::Lower(r->name), r->order };
                case 2: return { std::format("{}{}", r->status, GroupName(r->group)), r->order };
                case 3: return { Util::Lower(r->role), r->order };
                case 5: return { std::format("{:02}", 10 - r->flare), r->order };   // highest first
                case 6: return { r->badge.empty() ? "~" : Util::Lower(r->badge), r->order };
                default: return { {}, r->order };
                }
            };
            std::stable_sort(shown.begin(), shown.end(), [&](const Row* a, const Row* b) { return asc ? key(a) < key(b) : key(b) < key(a); });
        }

        for (const auto* r : shown) {
            PushID(r->name.c_str());
            TableNextRow();
            TableNextColumn();
            TextDisabled("%d", r->order + 1);
            TableNextColumn();
            Text("%s", r->name.c_str());
            TableNextColumn();
            if (r->status == 0) {
                TextDisabled("%s", GroupName(r->group));
            } else {
                TextDisabled("%s", r->status == 1 ? "taken out" : "dead");
            }
            TableNextColumn();
            if (r->flare > 0) {
                TextColored(FlareColor(r->flare), "%d %s", r->flare, Flare::TierName(r->flare));
                if (IsItemHovered()) SetTooltip("Flare %d of 10: %s", r->flare, Flare::TierName(r->flare));
            } else if (r->status == 0) {
                TextDisabled("-");
            }
            TableNextColumn();
            if (!r->badge.empty()) TextColored(HexColor(r->badgeColor), "%s", r->badge.c_str());
            TableNextColumn();
            TextDisabled("%s", r->role.c_str());
            if (IsItemHovered() && !r->role.empty()) SetTooltip("%s", r->role.c_str());
            TableNextColumn();
            if (r->status == 0 && SmallButton("Remove")) WorldChat::Remove(r->name);
            if (r->status == 1 && SmallButton("Restore")) WorldChat::Restore(r->name);
            PopID();
        }
        EndTable();
        if (!dead.empty() && (status == 2 || status == 3) && Button("Let the dead back in")) WorldChat::ClearDead();
    }

    void __stdcall RenderWorld()
    {
        const auto v = Config::Values();

        if (const auto note = WorldChat::RowNote(); !note.empty()) {
            PushTextWrapPos(0.0f);
            TextColored(ImVec4(1.0f, 0.72f, 0.3f, 1.0f), "%s", note.c_str());
            PopTextWrapPos();
        }
        Toggle(v, "worldChat", "World chat",
            "Skyrim's notable people talk in a World channel of the chatbox, like a World of Warcraft world chat. Write "
            "to it with /1 or /world in front of a line, or switch the box to World with its World tab or by clicking "
            "Say. /w Name whispers to one of them, /r answers the last whisper; click a name to whisper, right-click it "
            "for more. Needs SkyrimNet.");
        BeginDisabled(!v.value("worldChat", true));

        SeparatorText("How much they talk");
        Slider(v, "wcAmbientMinutes", "They start a conversation every", 0.0f, 30.0f, "%.1f min", false,
            "About this often, new topics start on their own (0 = never). Their messages come at random intervals that "
            "add up to this time, not all at once. Waits while the game is paused.", true);
        Slider(v, "wcReplyCooldown", "Answers come over", 0.0f, 180.0f, "%.0f s", false,
            "Answers (to you, to a subject, to someone called out by @name) have their own timer, apart from the one above: "
            "one answer turn's messages come at random intervals that add up to this time, and more answers may follow "
            "after it. 0 = as soon as written.", false);
        Toggle(v, "wcReplyToPlayer", "Answer you", "When you write in World, those addressed (or with something to say) answer.");
        Toggle(v, "wcReactToEvents", "Talk about what happens",
            "What happens (below) gets talked about by those it concerns, and is known to everyone in the channel.");
        BeginDisabled(!v.value("wcReactToEvents", true));
        Slider(v, "wcEventCooldown", "At most once every", 0.5f, 15.0f, "%.1f min", false,
            "Events that happen sooner wait and are talked about together.", true);
        Toggle(v, "wcEventQuests", "Your quests",
            "Quests you finish (misc tasks left out), when Deeds earn renown is off; with it on they are told as deeds. Quests "
            "you take up or move on are your own business: nobody in the channel hears of them.");
        Toggle(v, "wcEventDragonSouls", "Dragon souls", "Dragon souls you absorb.");
        Toggle(v, "wcEventDeaths", "Deaths (spoilers)",
            "Off: when someone in the channel dies, World chat only says they left the channel, and nobody talks of it. "
            "On: every notable death is announced the WoW Hardcore way (\"Nazeem the level 9 Redguard Merchant has been "
            "slain by Uthgerd the Unbroken in Whiterun!\") and talked about. A spoiler for deaths you have not seen.");
        EndDisabled();
        Toggle(v, "wcNews", "Network news",
            "Now and then the Network itself posts harmless gossip about people in the channel (Maven got watered-down "
            "mead at the Bee and Barb and is furious!), and those it is about may answer. It changes nothing in the game.");
        BeginDisabled(!v.value("wcNews", true));
        Slider(v, "wcNewsMinutes", "News about every", 0.0f, 30.0f, "%.1f min", false,
            "About this often (0 = never). Waits while the game is paused.", true);
        EndDisabled();
        Toggle(v, "wcDivineComments", "Gods and Princes comment on mortals",
            "Now and then a Daedric Prince or a Divine in the channel speaks of a mortal: you, for a deed of yours (a "
            "quest, a dragon soul), or someone the news or the happenings named, true to their sphere. Needs the Daedric "
            "Princes and Divines in the channel.");
        BeginDisabled(!v.value("wcDivineComments", true));
        Slider(v, "wcDivineMinutes", "One about every", 0.0f, 60.0f, "%.1f min", false,
            "About this often (0 = never). Waits while the game is paused.", true);
        EndDisabled();
        Toggle(v, "wcNpcWhispers", "NPCs whisper to you",
            "Now and then someone whispers to you, unasked: a tip, a warning, an offer, gossip, a favour. Mostly someone "
            "with a reason (travels with you, whispered with you before, you wrote to them, they talked about you, you "
            "met them). Answer with Shift+click on the name or /r.");
        Toggle(v, "wcAsked", "They message the chat when asked",
            "Ask someone in a talk to message someone through the world chat (\"tell your mother how you are\") or to post in "
            "World, and they do: SkyrimNet's actions get SNChatbox_WorldChat, and the one whispered answers. Needs "
            "SkyrimNet's actions on. A whisper you asked for always shows, even with the switch below off.");
        Toggle(v, "wcNpcWhispersBetween", "See NPCs whisper to each other",
            "Now and then two NPCs whisper to each other, one of the last to write in World and someone they spoke of: "
            "\"[A] whispers to [B]: ...\", shown a little faded.");
        BeginDisabled(!v.value("wcNpcWhispers", true) && !v.value("wcNpcWhispersBetween", false));
        Slider(v, "wcNpcWhisperMinutes", "A whisper about every", 0.0f, 30.0f, "%.1f min", false,
            "About this often (0 = never); with both on, half to you and half between NPCs. Waits while the game is paused.", true);
        EndDisabled();
        Slider(v, "wcMomentum", "Conversations go on", 0.0f, 90.0f, "%.0f%%", true,
            "The chance that, after a few messages, someone answers or chimes in again (lower each time).");
        Slider(v, "wcMaxLines", "Messages at a time, at most", 1.0f, 6.0f, "%.0f", true,
            "One LLM call writes this many messages at most: a new topic's spread over the conversation time, answers "
            "spaced as set above.");
        Toggle(v, "wcAds", "Ads and requests",
            "Skyrim's merchants, trainers, services and quest givers post in World. Anyone ignored or dead is left out; "
            "whisper one of them to talk to them.");
        BeginDisabled(!v.value("wcAds", true));
        Slider(v, "wcAdMinutes", "One about every", 0.0f, 30.0f, "%.1f min", false,
            "About this often someone advertises or asks for help (0 = never). Waits while the game is paused.", true);
        BeginDisabled(!v.value("wcFlare", true));
        Slider(v, "wcAdFlare", "Blue broadcasts from flare", 0.0f, 10.0f, "%.0f", true,
            "An ad rings out in the announcement blue only from someone whose flare is at least this (2 = Burnished); below "
            "it the same post goes out as an ordinary one. Network news is not affected. Each ad adds to its writer's "
            "renown, so a merchant who keeps advertising earns the blue in time. 0 = every ad is blue.");
        EndDisabled();
        Toggle(v, "wcAdsTrade", "Merchants and trainers",
            "WTS ads for an item from a merchant's actual stock at its value; trainers offer their skill and level "
            "(Faendal: Adept level Archery in Riverwood).");
        Toggle(v, "wcAdsServices", "Services",
            "Bards, innkeepers (rooms 10 gold), carriage drivers, horses (1000 gold), the boat to Solstheim, swords for "
            "hire (500 gold), stewards' houses until you own them, weddings at the Temple of Mara, fences and mills "
            "buying firewood.");
        Toggle(v, "wcAdsQuests", "Quest givers",
            "People of the hold you are in who have a quest you have not begun ask for help, from SkyrimNet's quest "
            "leads (their dialogue as the game offers it now; main quests left out). Each quest at most twice a save. "
            "Needs SkyrimNet's Dialogue Actions on.");
        EndDisabled();

        SeparatorText("How they write");
        Toggle(v, "wcWow", "WoW chat speak",
            "lol, lmao, gg, glhf, brb, afk, wts, lfg, noob... and gamer slang (poggers, sadge, copium, kekw, skill issue...), "
            "typos, caps and !!!1. Used for emphasis, not in every line.");
        Toggle(v, "wcBrainrot", "Brainrot", "skibidi, rizz, gigachad, sigma, no cap, fr fr, bussin, aura, cooked, rent free... Both can be on.");
        Toggle(v, "wcEmoji", "Emojis",
            "Ordinary emojis and 32 Skyrim ones (:sweetroll:, :fusrodah:, :arrowknee:, :chicken:, :bucket:, :wabbajack:...), drawn in the box.");
        Toggle(v, "wcHashtags", "Hashtags", "Now and then a hashtag meme made up for the moment: #ulfricsucks, #justiceforlydia, #sweetrollgate.");
        Toggle(v, "wcRecall", "NPCs recall the world chat in a talk",
            "When you talk to someone, SkyrimNet is told what they wrote in World themselves (their last posts, up to 50 kept "
            "with the save), what was written to or about them, your whispers with them, and the channel's latest lines. So "
            "someone who asked for help in World knows it when you come to them.");
        BeginDisabled(!v.value("wcRecall", true));
        Slider(v, "wcRecallOwn", "Their own posts", 0.0f, 50.0f, "%.0f", true, "How many of their own last posts they are reminded of in a talk.");
        Slider(v, "wcRecallChannel", "The channel's latest", 0.0f, 40.0f, "%.0f lines", true, "How many of World's latest lines they know in a talk.");
        EndDisabled();
        Toggle(v, "wcNsfw", "NSFW (adult talk)",
            "Off by default. On, World chat is an adults' channel: swearing and crude words, dirty jokes, innuendo and adult "
            "subjects (sex, drink, skooma, gore), each person still in their own way. Children leave the channel while it is "
            "on. Off, they keep to Skyrim's mild curses and no sexual talk.");
        Toggle(v, "wcAscii", "Text faces", "¯\\_(ツ)_/¯, (╯°□°)╯︵ ┻━┻, ( ͡° ͜ʖ ͡°), ಠ_ಠ, (づ｡◕‿‿◕｡)づ, o7, <3 and other kaomoji, now and then.");

        SeparatorText("Meme pictures (Phantasm)");
        TextWrapped("%s", Pictures::Status().c_str());
        Toggle(v, "wcPictures", "Meme pictures",
            "With Phantasm installed, people of the channel near you have meme pictures taken of themselves (a pose, a face, "
            "a light), kept on disk with a description, and post one now and then in World, from anywhere. Without "
            "Phantasm they keep and post the ones they have.");
        BeginDisabled(!v.value("wcPictures", true));
        Slider(v, "wcPictureCount", "Pictures each", 1.0f, 24.0f, "%.0f", true,
            "How many pictures each NPC gets, picked at random from the catalog (SKSE/Plugins/SNChatbox/memes.json): "
            "only poses they can play.");
        Slider(v, "wcPictureChance", "Offered in", 0.0f, 100.0f, "%.0f%% of turns", true,
            "How often the writers of a turn are offered their pictures; they post one only if it fits, at most one a turn.");
        if (Button("Take them all again")) Pictures::Forget();
        BeginDisabled(!v.value("wcNsfw", false));
        Toggle(v, "wcNsfwPictures", "Undressed pictures (NSFW)",
            "Only with NSFW on, and adults only: up to three of each NPC's pictures are taken with one or two worn pieces off "
            "(the body piece mostly, sometimes with what is under it, or the hands, feet or head). The pieces are really taken "
            "off for a few seconds while the NPC is out of your sight (in sight again, they go back on at once and the picture "
            "is dropped), then put back. SkyrimNet and outfit mods are not told (their equip events are stopped for that "
            "moment). Posted only while NSFW is on.");
        EndDisabled();
        EndDisabled();

        SeparatorText("Eye pictures");
        Toggle(v, "wcEyes", "NPCs take pictures of what they see",
            "Now and then, while you roam, a notable NPC near you takes a picture of what is in front of their eyes: the "
            "camera is put at their eyes for three frames, the third is kept, and SkyrimNet's vision row says what it shows "
            "(who is there, where, when). Each NPC keeps their latest ones and posts them in World, from anywhere, as they do "
            "their meme pictures. Needs the vision row (see LLM row for your pictures).");
        BeginDisabled(!v.value("wcEyes", true));
        Slider(v, "wcEyesMinutes", "At most one every", 1.0f, 60.0f, "%.0f min", true, "Real minutes between two eye pictures (while you roam).");
        Slider(v, "wcEyesCount", "Kept per NPC", 1.0f, 40.0f, "%.0f", true, "Each NPC's newest eye pictures; the oldest go as new ones come.");
        Toggle(v, "wcEyesHold", "Hold the screen while the camera is away",
            "On, the screen keeps its last frame for the few frames drawn from the NPC's eyes (a short hitch, about 80 ms). Off, "
            "you see those frames (a flash of their view). Turn it off if a frame generation mod stutters on it.");
        BeginDisabled(!Poses::EnaPoser());
        Toggle(v, "wcEyesPoses", "Hold up the slate first (EnaPoser)",
            "With EnaPoser installed, a free NPC (standing, idle) first holds up the resonance slate in one of EnaPoser's photo "
            "poses, and the picture is taken from it. Others take it from their eyes as before.");
        EndDisabled();
        if (Button("Delete the eye pictures")) Eyes::Forget(false);
        SameLine();
        TextDisabled("%zu kept", Eyes::Count(false));
        EndDisabled();

        SeparatorText("Selfies");
        Toggle(v, "wcSelfies", "NPCs take selfies",
            "Now and then a free NPC of the channel near you (standing, idle) takes a selfie: they strike a pose, a face goes on, "
            "they look into the lens, and the camera is put at the lens (at the slate they hold up, or at arm's length in front of "
            "their face) for a few frames. Kept per NPC and posted in World like their other pictures. Needs the vision row.");
        BeginDisabled(!v.value("wcSelfies", true));
        Slider(v, "wcSelfiesMinutes", "At most one every", 1.0f, 60.0f, "%.0f min", true, "Real minutes between two selfies (while you roam).");
        Slider(v, "wcSelfiesCount", "Kept per NPC", 1.0f, 40.0f, "%.0f", true, "Each NPC's newest selfies; the oldest go as new ones come.");
        BeginDisabled(!Poses::EnaPoser());
        Toggle(v, "wcSelfiePoses", "EnaPoser's selfie poses",
            "With EnaPoser installed: one of its phone selfie poses, its phone swapped for the resonance slate. Off, or without "
            "EnaPoser, the arm is snapped toward the lens for the frames drawn.");
        EndDisabled();
        Toggle(v, "wcSelfieGestures", "Hand gestures",
            "In a snapped selfie, the free hand makes a V-sign, a thumbs-up or a wave, or stays as it is.");
        Toggle(v, "wcSelfieFaces", "Faces",
            "A face goes on for the selfie: one from a Poser Hotkeys Plus face pack you have (Nuance and the like, read from "
            "SKSE/Plugins/PoserHotKeys/FaceData), else SNChatbox's own six.");
        {
            const auto packs = Poses::FacePacks();
            TextDisabled("%s", packs.empty() ? "No face pack found: SNChatbox's own faces" : ("Face packs: " + packs).c_str());
        }
        BeginDisabled(!v.value("wcNsfw", false));
        Toggle(v, "wcNsfwSelfies", "Undressed selfies (NSFW)",
            "Only with NSFW on, adults only, and only while the NPC is out of your sight: some selfies are taken with a piece or "
            "two of clothing off, put back right after (in sight, the selfie is given up and they go back on). SkyrimNet and "
            "outfit mods are not told. Posted only while NSFW is on.");
        EndDisabled();
        if (Button("Delete the selfies")) Eyes::Forget(true);
        SameLine();
        TextDisabled("%zu kept", Eyes::Count(true));
        EndDisabled();

        SeparatorText("Resonance slate");
        Toggle(v, "wcSlate", "NPCs hold the slate while they write and read",
            "The Dwemer resonance slate the world chat runs on: an NPC near you who writes a post takes it out a few seconds "
            "before it appears (the book-reading pose, the slate in place of the book), and NPCs named in a post read it on "
            "theirs. Only standing, idle NPCs; two at a time.");
        BeginDisabled(!v.value("wcSlate", true));
        Toggle(v, "wcSlateSound", "Typing sounds", "Soft taps while they write, a short chime when the post goes out, at the NPC.");
        Slider(v, "wcSlateRange", "Within", 300.0f, 6000.0f, "%.0f units", true, "How far from you NPCs take the slate out (about 70 units to 1 m).");
        BeginDisabled(!Poses::EnaPoser());
        Toggle(v, "wcDevicePhone", "Use EnaPoser's smartphone instead of the slate",
            "With EnaPoser installed: its smartphone is the device everyone uses. NPCs write and read in its phone poses, and "
            "its selfie and photo poses keep their phone. Off: the Dwemer resonance slate, in place of the book or the phone.");
        BeginDisabled(v.value("wcDevicePhone", false));
        Toggle(v, "wcSlatePoses", "EnaPoser's phone poses for writing",
            "With EnaPoser installed: its standing phone poses instead of the book-reading pose (the phone swapped for the slate).");
        EndDisabled();
        EndDisabled();
        EndDisabled();

        SeparatorText("Photo Mode");
        Toggle(v, "wcPhotoMode", "Your Photo Mode photos go to World chat",
            "With powerofthree's Photo Mode: when you close it, your newest photo from it is put in World chat's picture slot and "
            "described, ready to post with your words.");
        TextDisabled("Photo Mode %s", PhotoMode::Status().c_str());
        PictureChecker();

        SeparatorText("Flare");
        Toggle(v, "wcFlare", "Flare",
            "Ten tiers of renown in the hum, each with a title and its own glow on the name, like Discord's Nitro name "
            "effects but earned, never bought. The Dwemer lattice under Skyrim tunes itself to the voices it carries: the "
            "more a name is spoken in the hum and the greater the deeds told of it, the brighter it burns in every "
            "resonator. Jarls start Crowned, the gods and Princes burn at the top. Kept with each save.");
        BeginDisabled(!v.value("wcFlare", true));
        Toggle(v, "wcFlareNotices", "Say when a flare rises", "A yellow Network line: \"Lydia's resonator now burns Burnished (flare 2).\" At most one every 90 seconds.");
        Toggle(v, "wcReactions", "Likes, dislikes and hype",
            "Renown comes from what others make of a post, as on Discord: a like (resonance) is +1 for its writer, a dislike "
            "(dissonance) -1, a hype boost its hype / 10. Hover a World post (box open) and click the face to react; click a "
            "reaction under a post to add yours. Every few minutes the model reads the posts written since its last look and a "
            "dozen people of the channel, and says who likes, loves or dislikes which, each for a reason of their own: most "
            "posts get nothing, and an ordinary one stays at zero. Their reactions come in one by one over the next "
            "minutes. Posting alone earns nothing.");
        BeginDisabled(!v.value("wcReactions", true));
        Slider(v, "wcReactMinutes", "People react every", 1.0f, 15.0f, "%.0f min", false,
            "How often the people of the channel react (one model turn each time; sooner after you post).");
        Toggle(v, "wcNpcHype", "They hype posts they like",
            "Each day (in game) everyone gets hype to boost posts, more for a brighter flare: 50 without a flare, 100 at "
            "Kindled, up to 1200 at Et'Ada. Someone who loves a post (rarer than a like) usually boosts it, a like now and "
            "then on a post many like; at most one boost a day each. Boosts, plainest to flashiest: Spark 10, Ember 20, Soul Gem 50, Tonal Bolt 100, Aetherium Star 200, "
            "Thu'um 500 hype; 10 hype make 1 renown.");
        EndDisabled();
        Toggle(v, "wcPanel", "Your panel in the chat window",
            "A narrow panel at one end of the chat window, beside the text (never over it): your avatar and name in your "
            "flare, your tier and a bar to the next, renown, the likes and hype your posts got today and in all, and your "
            "hype left today. Hover a name in World for the same card of anyone.");
        BeginDisabled(!v.value("wcPanel", true));
        Choice(v, "wcPanelSide", "Panel side", { { "right", "Right" }, { "left", "Left" } }, "Which end of the chat window the panel sits at.");
        EndDisabled();
        Toggle(v, "wcAvatars", "Avatars (Phantasm)",
            "A portrait of you and of each of the channel's people near you, taken once with Phantasm (head and shoulders on "
            "a transparent ground) and kept in Data/Magelight/SNChatbox/avatars. Without one, a monogram in their colour.");
        if (Button("Take the avatars again")) Pictures::ForgetAvatars();
        SameLine();
        TextDisabled("%zu taken", Pictures::AvatarCount());
        Toggle(v, "wcDeeds", "Deeds earn renown",
            "What you, your followers and the channel's people do near you is told as Network news with the renown it earned: "
            "notable foes slain (trolls, giants, dragon priests, bandit chiefs, named enemies: not dragons), quests finished and "
            "places cleared (shared with your party), and your dragon souls. Reactions to that news credit whom it is about.");
        FlarePanel();
        EndDisabled();

        SeparatorText("Badges");
        Toggle(v, "wcBadges", "Badges",
            "A guild's, court's or order's sigil and tag beside its members' names, as a Discord server tag: COMP for the "
            "Companions, CoW for the College, WHRN for Whiterun's court, SONS for the Stormcloaks... Secret guilds (the "
            "Thieves Guild, the Dark Brotherhood) show theirs only to a fellow member. Yours come from the factions you "
            "join. Each NPC's badge and flare are also in the list under Who is in it.");

        SeparatorText("The network in the world");
        Toggle(v, "wcRemember", "They remember the chat",
            "Each conversation becomes a SkyrimNet memory for those who wrote in it and for your followers, and each "
            "whisper for the one you whispered, so they can bring it up face to face.");
        Toggle(v, "wcFollowersSee", "Followers see your world chat",
            "Your followers see what you write in the world chat and what is written to you (answers to your posts, posts "
            "that name you, whispers either way, news about you): it goes into their recent events in SkyrimNet, theirs and "
            "yours only, so they know about it when you talk, and they may comment on it on their own (SkyrimNet's Events "
            "page has a row for it, \"World chat seen\", to turn that down).");
        Slider(v, "wcTalkChance", "Posts come up in talk", 0.0f, 100.0f, "%.0f%%", true,
            "The chance that a post by you or by someone beside you is brought up out loud in ordinary SkyrimNet dialogue: "
            "the one who posted mentions it to those around, or a follower or someone close by points out they saw it on "
            "their resonator (for your posts, they bring it up with you). At most one in 90 seconds. 0 = never. Needs "
            "SkyrimNet's plugin API 20.");
        Toggle(v, "wcAware", "Everyone knows the network exists",
            "SkyrimNet world knowledge: NPCs know Skyrim's notable people share this chat (common folk are not in it).");
        BeginDisabled(!v.value("wcAware", true));
        Toggle(v, "wcLore", "With a lore reason for it",
            "The Dwemer machinery beneath Skyrim never stopped: Blackreach and the old tonal works still hum, and Dwemer "
            "resonators found in the ruins send words through that hum. Already there in a new game; nothing to unlock. "
            "Also told to those in the chat.");
        EndDisabled();

        SeparatorText("Who is in it");
        Toggle(v, "wcTitles", "Titles before names",
            "Jarl Balgruuf the Greater, Arch-Mage Savos Aren, Harbinger Kodlak Whitemane, Steward Proventus Avenicci: "
            "a title in front of the name in the box, as WoW shows one. Clicking a name still gives @ and the name alone.");
        Toggle(v, "wcCourts", "Jarls and their courts", "Jarls, stewards, housecarls, court wizards and the great families.");
        Toggle(v, "wcFactions", "Guild and faction leaders", "Companions, College, Thieves Guild, Dark Brotherhood, Bards College, Legion, Thalmor, Greybeards, Blades, Dawnguard, Silver Hand.");
        Toggle(v, "wcLegends", "Main quest, DLC and legends", "Alduin, Paarthurnax, Miraak, Harkon, Valerica, Serana, Neloth, the heroes of Sovngarde, M'aiq and more.");
        Toggle(v, "wcDivines", "Daedric Princes and the Divines", "All seventeen Princes and the Nine Divines. They post rarely.");
        Toggle(v, "wcFollowers", "Your followers", "While they follow you.");
        Toggle(v, "wcMet", "Unique NPCs you have talked to", "Through SkyrimNet, the last 40.");
        Toggle(v, "wcNotables", "Notable townsfolk",
            "Housecarls, the great families' kin, smiths, innkeepers, bards and the people Skyrim's stories keep coming "
            "back to: Lydia, Nazeem, Ysolda, Belethor, Mjoll, Erandur, Uthgerd and many more.");
        Toggle(v, "wcQuestGivers", "Quest givers of your hold",
            "Those in the hold you are in who have a quest you have not begun (SkyrimNet's quest leads), so they can "
            "ask for help themselves. They leave once their quest is begun.");
        {
            static const char* kLocals[] = { "None", "Of your hold", "All of Skyrim" };
            const auto lv = v.value("wcLocals", 1);
            int locals = lv >= 0 && lv <= 2 ? lv : 1;
            SetNextItemWidth(160.0f);
            if (BeginCombo("Merchants, trainers and services", kLocals[locals])) {
                for (int i = 0; i < 3; ++i) {
                    if (Selectable(kLocals[i], locals == i)) Save("wcLocals", i);
                }
                EndCombo();
            }
            Tip("Every unique merchant, trainer, innkeeper, bard, carriage driver, stablemaster, sword for hire and "
                "fence: of the hold you are in (they change as you travel), or of all Skyrim (several hundred).");
        }

        if (Button("Add the NPC under your crosshair")) WorldChat::AddCrosshair();
        static char addName[96] = {};
        SetNextItemWidth(200.0f);
        InputText("##wcAddName", addName, sizeof(addName));
        SameLine();
        if (Button("Add by name") && addName[0]) {
            WorldChat::Add(addName);
            addName[0] = 0;
        }
        Tip("Anyone, even someone who is not in the game: they join under that name.");
        if (const auto note = WorldChat::MenuNote(); !note.empty()) TextDisabled("%s", note.c_str());

        const auto rosterSize = WorldChat::Roster().size();
        if (CollapsingHeader(std::format("The roster ({} in the channel)###wcRoster", rosterSize).c_str())) RosterTable(v);

        SeparatorText("Advanced");
        Slider(v, "wcPromptRoster", "People named in a prompt", 20.0f, 400.0f, "%.0f", true,
            "A bigger channel is listed to the model by a sample of this many, the same for a quarter of an hour so a "
            "server's prompt cache keeps it; whoever is part of the talk is always named too. More costs more tokens.");
        static char variant[64] = {};
        static bool variantLoaded = false;
        if (!variantLoaded || !IsAnyItemActive()) {
            const auto s = v.value("wcVariant", std::string{});
            std::snprintf(variant, sizeof(variant), "%s", s.c_str());
            variantLoaded = true;
        }
        SetNextItemWidth(200.0f);
        InputText("Use another SkyrimNet LLM row", variant, sizeof(variant));
        if (IsItemDeactivatedAfterEdit()) Save("wcVariant", std::string(variant));
        Tip("World chat has its own row on SkyrimNet's AI > LLMs page, snchatbox_world_chat: set its model, provider, "
            "temperature and other settings there. Type another row's name here to use that one instead; empty uses "
            "World chat's own.");
        static char visionRow[64] = {};
        static bool visionLoaded = false;
        if (!visionLoaded || !IsAnyItemActive()) {
            const auto s = v.value("wcVisionRow", std::string("vision"));
            std::snprintf(visionRow, sizeof(visionRow), "%s", s.c_str());
            visionLoaded = true;
        }
        SetNextItemWidth(200.0f);
        InputText("LLM row for your pictures", visionRow, sizeof(visionRow));
        if (IsItemDeactivatedAfterEdit()) Save("wcVisionRow", std::string(visionRow));
        Tip("The picture button by the chatbox's input sends what you cut out of the screen to this SkyrimNet LLM row, "
            "which says what it shows; that description is what people in World chat read. It needs a model that sees "
            "images: SkyrimNet's own vision row (the one OmniSight uses) is the default. Empty uses it too.");
        EndDisabled();
    }

    bool __stdcall OnInput(RE::InputEvent* a_event)
    {
        if (!g_capturing.load() || !a_event || a_event->device != RE::INPUT_DEVICE::kKeyboard) {
            return false;
        }
        const auto* button = a_event->AsButtonEvent();
        if (!button || !button->IsDown()) {
            return false;
        }
        const auto code = button->GetIDCode();
        g_capturing = false;
        if (code != 1) {   // Escape cancels
            Config::Set("openKey", static_cast<int>(code));
        }
        return true;   // the key is not also used by the menu or the game
    }
}

namespace Menu
{
    std::string KeyName(std::uint32_t a_code) { return KeyLabel(a_code); }

    namespace
    {
        std::atomic_bool g_installed{ false };
    }

    bool WindowOpen() { return g_installed.load() && SKSEMenuFramework::IsAnyBlockingWindowOpened(); }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::info("SKSE Menu Framework is not installed: no in-game settings menu (settings stay in SNChatbox_Settings.json)");
            return;
        }
        g_installed = true;
        SKSEMenuFramework::SetSection("SNChatbox");
        SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
        SKSEMenuFramework::AddSectionItem("World chat", RenderWorld);
        SKSEMenuFramework::AddInputEvent(OnInput);
        logger::info("Settings added to SKSE Menu Framework's menu (SNChatbox > Settings)");
    }
}
