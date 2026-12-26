#include "SNChatbox.h"

#include <format>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

// SNC:PHOTOMODE powerofthree's Photo Mode (Nexus 91701, 1.14.0): the photos you take in it can go to World chat. Photo
// Mode keeps its state in the global PhotoMode_IsActive; when it goes back to 0, the photos it saved meanwhile are
// looked for in its folders (Documents\My Games\Skyrim Special Edition\Photos, or the game's own screenshot folder and
// name when its "custom photo folder" option is off) and the newest is put in the chat box's picture slot, described by
// SkyrimNet's vision row as with the picture button. Nothing of Photo Mode is called or copied; only its files are read.

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    RE::TESGlobal* g_active = nullptr;
    bool g_looked = false, g_wasOpen = false;
    std::filesystem::file_time_type g_openedAt{};
    std::string g_status = "not found";

    std::vector<std::filesystem::path> Folders()
    {
        std::vector<std::filesystem::path> out;
        if (auto dir = SKSE::log::log_directory()) {   // ...\My Games\Skyrim Special Edition\SKSE
            out.push_back(dir->parent_path() / L"Photos");
        }
        wchar_t buf[MAX_PATH]{};
        ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
        const auto game = std::filesystem::path(buf).parent_path();
        std::filesystem::path base = L"ScreenShot";
        if (auto* ini = RE::INISettingCollection::GetSingleton()) {
            if (auto* s = ini->GetSetting("sScreenShotBaseName:Display"); s && s->GetString() && *s->GetString()) base = s->GetString();
        }
        out.push_back(base.is_absolute() ? base.parent_path() : (game / base).parent_path());
        return out;
    }

    // The newest PNG written since Photo Mode opened, and how many there are.
    std::pair<std::filesystem::path, int> NewPhotos(std::filesystem::file_time_type a_since)
    {
        std::filesystem::path newest;
        std::filesystem::file_time_type best{};
        int count = 0;
        std::error_code ec;
        for (const auto& folder : Folders()) {
            for (const auto& e : std::filesystem::directory_iterator(folder, ec)) {
                if (!e.is_regular_file(ec)) continue;
                auto ext = e.path().extension().wstring();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
                if (ext != L".png") continue;
                const auto t = e.last_write_time(ec);
                if (ec || t < a_since) continue;
                ++count;
                if (newest.empty() || t > best) {
                    best = t;
                    newest = e.path();
                }
            }
        }
        return { newest, count };
    }

    std::filesystem::file_time_type FileNow()
    {
        // the file clock's "now", as a just-written file would carry it
        return std::filesystem::file_time_type::clock::now();
    }
}

namespace PhotoMode
{
    void Tick()
    {
        if (!g_looked) {
            g_looked = true;
            g_active = RE::TESForm::LookupByEditorID<RE::TESGlobal>("PhotoMode_IsActive");
            g_status = g_active ? "found" : "not found";
            logger::info("Photo Mode: {}", g_active ? "found (its photos can go to World chat)" : "not found");
        }
        if (!g_active) return;
        const bool open = g_active->value != 0.0f;
        if (open && !g_wasOpen) g_openedAt = FileNow() - 2s;
        if (!open && g_wasOpen) {
            const auto on = Config::Get("wcPhotoMode");
            if ((on.is_boolean() && !on.get<bool>()) || !WorldChat::Enabled()) {
                g_wasOpen = open;
                return;
            }
            const auto openedAt = g_openedAt;
            Util::Spawn("Photo Mode photos", [openedAt]() {
                std::this_thread::sleep_for(800ms);   // its last photo may still be being written
                const auto [path, count] = NewPhotos(openedAt);
                if (path.empty()) return;
                std::vector<std::uint8_t> bytes;
                try {
                    std::ifstream in(path, std::ios::binary);
                    bytes.assign(std::istreambuf_iterator<char>(in), {});
                } catch (...) {}
                int w = 0, h = 0, n = 0;
                auto* px = bytes.empty() ? nullptr : stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4);
                if (!px) {
                    logger::warn("Photo Mode: {} could not be read", path.filename().string());
                    return;
                }
                std::vector<std::uint8_t> rgba(px, px + static_cast<std::size_t>(w) * h * 4);
                stbi_image_free(px);
                logger::info("Photo Mode: {} new photo(s); {} ({}x{}) goes to the chat box", count, path.filename().string(), w, h);
                Util::RunOnGameThread([rgba = std::move(rgba), w, h, count]() mutable {
                    if (Snap::Attach(std::move(rgba), w, h, "Photo Mode")) {
                        Chat::System(count > 1 ? std::format("Your newest Photo Mode photo (of {}) is in World chat's picture slot: open the box to add words and post it.", count)
                                               : std::string("Your Photo Mode photo is in World chat's picture slot: open the box to add words and post it."));
                    }
                });
            });
        }
        g_wasOpen = open;
    }

    std::string Status() { return g_status; }
}
