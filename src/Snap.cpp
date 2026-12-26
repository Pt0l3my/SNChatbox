#include "SNChatbox.h"

#include "PublicAPI.h"

#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <set>

// SNC:SN-SNAP: the picture button by the input (1.12.0): the player posts a screenshot, or a part of one, to World.
//
//  1. Aim: the box steps aside so the camera moves; the feed shows a hint. The open key takes the picture, any menu
//     opening (Esc, Tab) gives up.
//  2. Grab: our views hide for a moment, then the next Present of the game's swap chain copies its back buffer (what
//     is on screen, the game's HUD included) to memory. The swap chain's Present is hooked through its vtable the
//     first time a picture is taken; the hook does nothing at other times.
//  3. Pick: the box opens over the frozen frame (written as player_snap_frame_<n>.jpg beside the meme pictures). A drag
//     cuts out a part, a click takes it all, Esc gives up.
//  4. Describe: the cut is saved as player_snap_<time>.jpg (at most 1280 px on its long side) and sent through
//     SkyrimNet with the prompt snchatbox_describe_picture on its vision LLM row (the [image] block of SkyrimNet's
//     prompt templates, as its OmniSight prompts use). The description is kept in snaps.json, and that is what NPCs
//     read when the picture is posted.
//
// The page shows each step through cbSnap({state, ...}): aim, pick, saving, describing, ready, failed, cancel.

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    namespace W = REX::W32;

    enum class Step { Idle, Aim, Grab, Pick };

    std::mutex g_mx;   // everything below
    Step g_step = Step::Idle;
    std::uint32_t g_serial = 0;   // each picture attempt; a timer of an older one does nothing

    // The frame, as RGBA, for cutting.
    std::vector<std::uint8_t> g_frame;
    int g_fw = 0, g_fh = 0;

    // Who was on screen when the picture was taken (names, and where on the screen, 0..1 from the top left), and where
    // and when: given to the description with those inside the cut (1.13.0).
    struct OnScreen
    {
        std::string name;
        float x = 0.0f, y = 0.0f;
    };
    std::vector<OnScreen> g_onScreen;
    std::string g_place, g_when;

    // file -> description ("" while it is described or when that failed); kept in snaps.json.
    std::map<std::string, std::string> g_desc;
    std::set<std::string> g_busy;

    // The Present hook.
    W::IDXGISwapChain* g_swap = nullptr;
    std::atomic<bool> g_armed{ false };
    std::atomic<std::int64_t> g_armAt{ 0 };   // steady_clock ticks
    using PresentFn = W::HRESULT (*)(W::IDXGISwapChain*, std::uint32_t, std::uint32_t);
    PresentFn g_present = nullptr;

    // The frozen screen for the cut: a new name each time (the page's engine keeps images by URL).
    std::string FrameFile(std::uint32_t a_serial) { return std::format("player_snap_frame_{}.jpg", a_serial); }
    void ClearFrames()
    {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(Pictures::FolderFs(), ec)) {
            const auto name = e.path().filename().string();
            if (name.starts_with("player_snap_frame")) std::filesystem::remove(e.path(), ec);
        }
    }
    constexpr auto kPrompt = "snchatbox_describe_picture";

    std::filesystem::path StoreFile() { return Pictures::FolderFs() / L"snaps.json"; }

    void Push(const json& a_state)
    {
        if (auto* host = Hosts::Get()) host->Call("cbSnap", Util::Dump(a_state));
    }

    void Load()
    {
        static bool loaded = false;
        if (loaded) return;
        loaded = true;
        try {
            std::ifstream in(StoreFile(), std::ios::binary);
            if (!in) return;
            const auto j = json::parse(in, nullptr, false);
            if (!j.is_object()) return;
            for (const auto& [file, d] : j.value("snaps", json::object()).items()) {
                if (d.is_string()) g_desc[file] = d.get<std::string>();
            }
        } catch (...) {}
    }

    void Save()   // g_mx held
    {
        json snaps = json::object();
        for (const auto& [file, d] : g_desc) {
            if (!d.empty()) snaps[file] = d;
        }
        try {
            std::filesystem::create_directories(Pictures::FolderFs());
            std::ofstream out(StoreFile(), std::ios::binary | std::ios::trunc);
            out << Util::Dump({ { "snaps", snaps } }, 1);
        } catch (...) {}
    }

    bool WriteFile(const std::filesystem::path& a_path, const std::vector<std::uint8_t>& a_bytes)
    {
        if (a_bytes.empty()) return false;
        try {
            std::filesystem::create_directories(a_path.parent_path());
            std::ofstream out(a_path, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(a_bytes.data()), static_cast<std::streamsize>(a_bytes.size()));
            return static_cast<bool>(out);
        } catch (...) {
            return false;
        }
    }

    // A box-filtered copy of a part of an RGBA image, fitted inside a_max on its long side (never enlarged).
    std::vector<std::uint8_t> Scaled(const std::vector<std::uint8_t>& a_src, int a_sw, int a_x, int a_y, int a_w, int a_h,
        int a_max, int& a_ow, int& a_oh)
    {
        const double f = std::min(1.0, static_cast<double>(a_max) / std::max(a_w, a_h));
        a_ow = std::max(1, static_cast<int>(std::lround(a_w * f)));
        a_oh = std::max(1, static_cast<int>(std::lround(a_h * f)));
        std::vector<std::uint8_t> out(static_cast<std::size_t>(a_ow) * a_oh * 4);
        const double sx = static_cast<double>(a_w) / a_ow, sy = static_cast<double>(a_h) / a_oh;
        for (int y = 0; y < a_oh; ++y) {
            const int y0 = a_y + static_cast<int>(y * sy), y1 = std::max(y0 + 1, a_y + static_cast<int>((y + 1) * sy));
            for (int x = 0; x < a_ow; ++x) {
                const int x0 = a_x + static_cast<int>(x * sx), x1 = std::max(x0 + 1, a_x + static_cast<int>((x + 1) * sx));
                std::uint32_t sum[3] = {};
                std::uint32_t n = 0;
                for (int yy = y0; yy < y1; ++yy) {
                    const auto* row = a_src.data() + (static_cast<std::size_t>(yy) * a_sw + x0) * 4;
                    for (int xx = x0; xx < x1; ++xx, row += 4) {
                        sum[0] += row[0];
                        sum[1] += row[1];
                        sum[2] += row[2];
                        ++n;
                    }
                }
                auto* o = out.data() + (static_cast<std::size_t>(y) * a_ow + x) * 4;
                o[0] = static_cast<std::uint8_t>(sum[0] / n);
                o[1] = static_cast<std::uint8_t>(sum[1] / n);
                o[2] = static_cast<std::uint8_t>(sum[2] / n);
                o[3] = 255;
            }
        }
        return out;
    }

    std::string Base64(const std::vector<std::uint8_t>& a_in)
    {
        static constexpr char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((a_in.size() + 2) / 3 * 4);
        std::size_t i = 0;
        for (; i + 2 < a_in.size(); i += 3) {
            const std::uint32_t v = (a_in[i] << 16) | (a_in[i + 1] << 8) | a_in[i + 2];
            out += k[(v >> 18) & 63];
            out += k[(v >> 12) & 63];
            out += k[(v >> 6) & 63];
            out += k[v & 63];
        }
        if (i < a_in.size()) {
            const std::uint32_t v = (a_in[i] << 16) | (i + 1 < a_in.size() ? a_in[i + 1] << 8 : 0);
            out += k[(v >> 18) & 63];
            out += k[(v >> 12) & 63];
            out += i + 1 < a_in.size() ? k[(v >> 6) & 63] : '=';
            out += '=';
        }
        return out;
    }

    float Half(std::uint16_t a_h)
    {
        const std::uint32_t sign = (a_h & 0x8000u) << 16, exp = (a_h >> 10) & 0x1F, man = a_h & 0x3FF;
        std::uint32_t bits;
        if (exp == 0) {
            if (man == 0) {
                bits = sign;
            } else {   // subnormal
                int e = -1;
                std::uint32_t m = man;
                do { ++e; m <<= 1; } while (!(m & 0x400));
                bits = sign | ((127 - 15 - e) << 23) | ((m & 0x3FF) << 13);
            }
        } else if (exp == 31) {
            bits = sign | 0x7F800000u | (man << 13);
        } else {
            bits = sign | ((exp + 112) << 23) | (man << 13);
        }
        float f;
        std::memcpy(&f, &bits, sizeof f);
        return f;
    }

    // The back buffer's rows (tightly packed) to RGBA8. Formats a swap chain uses; anything else gives false.
    bool ToRgba(const std::vector<std::uint8_t>& a_raw, int a_w, int a_h, W::DXGI_FORMAT a_fmt, std::vector<std::uint8_t>& a_out)
    {
        const std::size_t n = static_cast<std::size_t>(a_w) * a_h;
        a_out.assign(n * 4, 255);
        switch (a_fmt) {
        case W::DXGI_FORMAT_R8G8B8A8_UNORM:
        case W::DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            for (std::size_t i = 0; i < n; ++i) {
                std::memcpy(&a_out[i * 4], &a_raw[i * 4], 3);
            }
            return true;
        case W::DXGI_FORMAT_B8G8R8A8_UNORM:
        case W::DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case W::DXGI_FORMAT_B8G8R8X8_UNORM:
        case W::DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            for (std::size_t i = 0; i < n; ++i) {
                a_out[i * 4] = a_raw[i * 4 + 2];
                a_out[i * 4 + 1] = a_raw[i * 4 + 1];
                a_out[i * 4 + 2] = a_raw[i * 4];
            }
            return true;
        case W::DXGI_FORMAT_R10G10B10A2_UNORM:
            for (std::size_t i = 0; i < n; ++i) {
                std::uint32_t v;
                std::memcpy(&v, &a_raw[i * 4], 4);
                a_out[i * 4] = static_cast<std::uint8_t>((v & 0x3FF) >> 2);
                a_out[i * 4 + 1] = static_cast<std::uint8_t>(((v >> 10) & 0x3FF) >> 2);
                a_out[i * 4 + 2] = static_cast<std::uint8_t>(((v >> 20) & 0x3FF) >> 2);
            }
            return true;
        case W::DXGI_FORMAT_R16G16B16A16_FLOAT:   // scRGB (HDR output): linear, 1.0 = SDR white
            for (std::size_t i = 0; i < n; ++i) {
                for (int c = 0; c < 3; ++c) {
                    std::uint16_t h;
                    std::memcpy(&h, &a_raw[i * 8 + c * 2], 2);
                    const float lin = std::clamp(Half(h), 0.0f, 1.0f);
                    const float s = lin <= 0.0031308f ? lin * 12.92f : 1.055f * std::pow(lin, 1.0f / 2.4f) - 0.055f;
                    a_out[i * 4 + c] = static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0f, 1.0f) * 255.0f));
                }
            }
            return true;
        default:
            return false;
        }
    }

    int BytesPerPixel(W::DXGI_FORMAT a_fmt) { return a_fmt == W::DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4; }

    void Fail(const std::string& a_why)
    {
        {
            std::scoped_lock lock(g_mx);
            g_step = Step::Idle;
            ++g_serial;
            g_frame.clear();
        }
        g_armed = false;
        Pictures::Hold(Pictures::kHoldSnap, false);
        logger::warn("Picture button: {}", a_why);
        Util::RunOnGameThread([a_why]() {
            UIState::HideForSnap(false);
            Push({ { "state", "cancel" } });
            Chat::System("Couldn't take the picture: " + a_why + ".");
        });
    }

    // Worker: the grabbed rows to the frame and its preview, then the box opens over it.
    void AfterGrab(std::vector<std::uint8_t> a_raw, int a_w, int a_h, W::DXGI_FORMAT a_fmt, std::uint32_t a_serial)
    {
        Util::Spawn("Snap.cpp:275 worker", [raw = std::move(a_raw), a_w, a_h, a_fmt, a_serial]() {
            std::vector<std::uint8_t> rgba;
            if (!ToRgba(raw, a_w, a_h, a_fmt, rgba)) {
                Fail(std::format("the screen is in a format SNChatbox can't read ({})", static_cast<int>(a_fmt)));
                return;
            }
            int pw = 0, ph = 0;
            const auto preview = Scaled(rgba, a_w, 0, 0, a_w, a_h, 1920, pw, ph);
            ClearFrames();
            const bool written = WriteFile(Pictures::FolderFs() / FrameFile(a_serial), Pictures::Jpeg(preview.data(), pw, ph, 85));
            {
                std::scoped_lock lock(g_mx);
                if (g_serial != a_serial) return;
                g_frame = std::move(rgba);
                g_fw = a_w;
                g_fh = a_h;
                g_step = written ? Step::Pick : Step::Idle;
            }
            if (!written) {
                Fail("its preview could not be written to the pictures folder");
                return;
            }
            Pictures::Hold(Pictures::kHoldSnap, false);   // the frame is frozen: NPC pictures may go on
            logger::info("Picture button: took the screen ({}x{}); waiting for the cut", a_w, a_h);
            Util::RunOnGameThread([a_serial]() {
                UIState::HideForSnap(false);
                Push({ { "state", "pick" }, { "frame", FrameFile(a_serial) }, { "n", a_serial } });
                if (!UIState::TryOpen()) {
                    {
                        std::scoped_lock lock(g_mx);
                        g_step = Step::Idle;
                    }
                    Push({ { "state", "cancel" } });
                    Chat::System("Couldn't open the box to cut the picture out; try again.");
                }
            });
        });
    }

    // Present, on the thread that renders: the back buffer's rows (tightly packed) and format, or why not.
    std::string ReadBack(W::IDXGISwapChain* a_sc, std::vector<std::uint8_t>& raw, W::D3D11_TEXTURE2D_DESC& d)
    {
        W::ID3D11Texture2D* back = nullptr;
        W::ID3D11Device* dev = nullptr;
        W::ID3D11DeviceContext* ctx = nullptr;
        W::ID3D11Texture2D* resolved = nullptr;
        W::ID3D11Texture2D* staging = nullptr;
        std::string why;
        if (a_sc->GetBuffer(0, W::IID_ID3D11Texture2D, reinterpret_cast<void**>(&back)) < 0 || !back) {
            why = "the game's screen buffer could not be read";
        } else {
            back->GetDesc(&d);
            back->GetDevice(&dev);
            if (dev) dev->GetImmediateContext(&ctx);
            if (!dev || !ctx) why = "no Direct3D device";
        }
        W::ID3D11Texture2D* src = back;
        if (why.empty() && d.sampleDesc.count > 1) {   // a multisampled buffer is resolved first
            auto rd = d;
            rd.sampleDesc = { 1, 0 };
            rd.usage = W::D3D11_USAGE_DEFAULT;
            rd.bindFlags = 0;
            rd.cpuAccessFlags = 0;
            rd.miscFlags = 0;
            if (dev->CreateTexture2D(&rd, nullptr, &resolved) < 0 || !resolved) why = "the screen could not be resolved";
            else {
                ctx->ResolveSubresource(resolved, 0, back, 0, d.format);
                src = resolved;
            }
        }
        if (why.empty()) {
            auto sd = d;
            sd.mipLevels = 1;
            sd.arraySize = 1;
            sd.sampleDesc = { 1, 0 };
            sd.usage = W::D3D11_USAGE_STAGING;
            sd.bindFlags = 0;
            sd.cpuAccessFlags = W::D3D11_CPU_ACCESS_READ;
            sd.miscFlags = 0;
            if (dev->CreateTexture2D(&sd, nullptr, &staging) < 0 || !staging) why = "no room for a copy of the screen";
        }
        if (why.empty()) {
            ctx->CopyResource(staging, src);
            W::D3D11_MAPPED_SUBRESOURCE m{};
            if (ctx->Map(staging, 0, W::D3D11_MAP_READ, 0, &m) < 0 || !m.data) {
                why = "the copy of the screen could not be read";
            } else {
                const std::size_t row = static_cast<std::size_t>(d.width) * BytesPerPixel(d.format);
                raw.resize(row * d.height);
                for (std::uint32_t y = 0; y < d.height; ++y) {
                    std::memcpy(raw.data() + row * y, static_cast<const std::uint8_t*>(m.data) + static_cast<std::size_t>(m.rowPitch) * y, row);
                }
                ctx->Unmap(staging, 0);
            }
        }
        if (staging) staging->Release();
        if (resolved) resolved->Release();
        if (ctx) ctx->Release();
        if (dev) dev->Release();
        if (back) back->Release();
        return why;
    }

    // The player's picture: the armed frame's back buffer to AfterGrab.
    void Grab(W::IDXGISwapChain* a_sc)
    {
        std::vector<std::uint8_t> raw;
        W::D3D11_TEXTURE2D_DESC d{};
        const auto why = ReadBack(a_sc, raw, d);
        std::uint32_t serial;
        {
            std::scoped_lock lock(g_mx);
            serial = g_serial;
        }
        if (!why.empty()) {
            Util::Spawn("Snap.cpp:390 worker", [why]() { Fail(why); });
            return;
        }
        AfterGrab(std::move(raw), static_cast<int>(d.width), static_cast<int>(d.height), d.format, serial);
    }

    // An NPC's eye picture (Eyes.cpp): the frames the camera hook marks as moved to the NPC's eyes. The last of them is
    // read; while g_hopHold, none of them is shown (the screen keeps its last frame), nor are the two after it, while the
    // HUD comes back.
    constexpr int kHopFrames = 3;   // the third: temporal anti-aliasing has settled on the new view
    std::atomic<bool> g_hopActive{ false }, g_hopHold{ false }, g_hopMarked{ false };
    std::atomic<int> g_hopSeen{ 0 }, g_holdAfter{ 0 };
    std::mutex g_hopMx;
    Screen::Pixels g_hopDone;

    void HopFrame(W::IDXGISwapChain* a_sc)
    {
        const int n = ++g_hopSeen;
        if (n < kHopFrames) return;
        std::vector<std::uint8_t> raw;
        W::D3D11_TEXTURE2D_DESC d{};
        std::string why;
        try {
            why = ReadBack(a_sc, raw, d);
        } catch (...) {
            why = "reading the screen threw an error";
        }
        Screen::Pixels done;
        {
            std::scoped_lock lock(g_hopMx);
            done = std::move(g_hopDone);
            g_hopDone = nullptr;
        }
        g_hopActive = false;
        if (g_hopHold.load()) g_holdAfter = 2;
        if (!done) return;
        Util::Spawn("Snap.cpp:426 worker", [raw = std::move(raw), d, why, done = std::move(done)]() mutable {
            if (!why.empty()) {
                done({}, 0, 0, why);
                return;
            }
            std::vector<std::uint8_t> rgba;
            if (!ToRgba(raw, static_cast<int>(d.width), static_cast<int>(d.height), d.format, rgba)) {
                done({}, 0, 0, std::format("the screen is in a format SNChatbox can't read ({})", static_cast<int>(d.format)));
                return;
            }
            done(std::move(rgba), static_cast<int>(d.width), static_cast<int>(d.height), {});
        });
    }

    W::HRESULT PresentHook(W::IDXGISwapChain* a_this, std::uint32_t a_sync, std::uint32_t a_flags)
    {
        if (a_this == g_swap) {
            if (g_hopActive.load() && g_hopMarked.exchange(false)) {
                const bool hold = g_hopHold.load();
                HopFrame(a_this);
                if (hold) return 0;   // S_OK: not shown
            } else if (g_holdAfter.load() > 0) {
                --g_holdAfter;
                return 0;
            }
            if (g_armed.load() && Clock::now().time_since_epoch().count() >= g_armAt.load()) {
                g_armed = false;
                try {
                    Grab(a_this);
                } catch (...) {
                    Util::Spawn("Snap.cpp:456 worker", []() { Fail("reading the screen threw an error"); });
                }
            }
        }
        return g_present(a_this, a_sync, a_flags);
    }

    // Game thread. The game's swap chain, with our Present in its vtable.
    bool Hook()
    {
        if (g_present) return true;
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        if (!renderer) return false;
        auto* sc = renderer->GetRuntimeData().renderWindows[0].swapChain;
        if (!sc) return false;
        auto** vtbl = *reinterpret_cast<void***>(sc);
        void** slot = &vtbl[8];   // IUnknown 3, IDXGIObject 4, IDXGIDeviceSubObject 1, then Present
        DWORD old = 0;
        if (!::VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
        g_present = reinterpret_cast<PresentFn>(*slot);
        *slot = reinterpret_cast<void*>(&PresentHook);
        ::VirtualProtect(slot, sizeof(void*), old, &old);
        g_swap = sc;
        logger::info("Pictures: the swap chain's Present is hooked (the picture button, eye pictures)");
        return true;
    }

    // A timer that gives up a step left too long (an aim nobody finished, a grab that never came).
    void Watch(std::uint32_t a_serial, Step a_step, std::chrono::seconds a_after, const char* a_why)
    {
        Util::Spawn("Snap.cpp:486 worker", [a_serial, a_step, a_after, a_why]() {
            std::this_thread::sleep_for(a_after);
            {
                std::scoped_lock lock(g_mx);
                if (g_serial != a_serial || g_step != a_step) return;
            }
            Fail(a_why);
        });
    }

    void AskDescription(const std::string& a_file, const std::vector<std::uint8_t>& a_jpg, const std::vector<std::string>& a_people,
        const std::string& a_place, const std::string& a_when)
    {
        const bool canAsk = SkyNet::Available() && PublicSendCustomPromptToLLM && PublicGetVersion && PublicGetVersion() >= 8;
        if (!canAsk) {
            {
                std::scoped_lock lock(g_mx);
                g_busy.erase(a_file);
            }
            Push({ { "state", "failed" }, { "file", a_file }, { "why", "SkyrimNet isn't running" } });
            return;
        }
        const auto rowValue = Config::Get("wcVisionRow");
        auto row = rowValue.is_string() ? Util::Trim(rowValue.get<std::string>()) : std::string{};
        if (row.empty()) row = "vision";
        const auto nsfw = Config::Get("wcNsfw");
        const json ctx = { { "imageDataUrl", "data:image/jpeg;base64," + Base64(a_jpg) }, { "player_name", Util::PlayerName() },
            { "nsfw", nsfw.is_boolean() && nsfw.get<bool>() }, { "people", a_people }, { "place", a_place }, { "time", a_when } };
        logger::info("Picture button: asking SkyrimNet's '{}' row to describe {} ({} KB)", row, a_file, a_jpg.size() / 1024);
        const bool queued = PublicSendCustomPromptToLLM(kPrompt, row.c_str(), Util::Dump(ctx).c_str(), [a_file](const char* a_response, int a_success) {
            auto text = Util::Trim(a_response ? a_response : "");
            while (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front()) text = Util::Trim(text.substr(1, text.size() - 2));
            for (const char* lead : { "Description:", "description:" }) {
                if (text.starts_with(lead)) text = Util::Trim(text.substr(std::strlen(lead)));
            }
            std::replace(text.begin(), text.end(), '\n', ' ');
            if (text.size() > 600) text = text.substr(0, 600);
            const bool ok = a_success && !text.empty();
            {
                std::scoped_lock lock(g_mx);
                g_busy.erase(a_file);
                if (ok) {
                    g_desc[a_file] = text;
                    Save();
                }
            }
            if (ok) {
                logger::info("Picture button: {} is described ({} chars)", a_file, text.size());
                Push({ { "state", "ready" }, { "file", a_file }, { "desc", text } });
            } else {
                logger::warn("Picture button: no description for {}: {}", a_file, a_success ? "an empty answer" : text.substr(0, 300));
                Push({ { "state", "failed" }, { "file", a_file }, { "why", "the vision model gave no description" } });
            }
        });
        if (!queued) {
            {
                std::scoped_lock lock(g_mx);
                g_busy.erase(a_file);
            }
            Push({ { "state", "failed" }, { "file", a_file }, { "why", "SkyrimNet would not take the request" } });
        }
    }
}

namespace Snap
{
    void Begin()
    {
        if (!WorldChat::Enabled()) {
            Chat::System("Pictures go to World chat, which is off (SKSE Menu Framework: SNChatbox > World chat).");
            return;
        }
        std::uint32_t serial;
        {
            std::scoped_lock lock(g_mx);
            Load();
            if (g_step != Step::Idle && g_step != Step::Pick) return;
            g_step = Step::Aim;
            serial = ++g_serial;
        }
        if (!Hook()) {
            {
                std::scoped_lock lock(g_mx);
                g_step = Step::Idle;
            }
            Chat::System("Couldn't take a picture: the game's renderer isn't ready.");
            return;
        }
        UIState::Close();
        Pictures::Hold(Pictures::kHoldSnap, true);   // no NPC picture session meanwhile (its carrier menus, the GPU)
        Push({ { "state", "aim" }, { "key", Menu::KeyName(static_cast<std::uint32_t>(Config::OpenKey())) } });
        logger::debug("Picture button: aiming");
        Watch(serial, Step::Aim, 180s, "nothing was taken for three minutes");
    }

    bool Aiming()
    {
        std::scoped_lock lock(g_mx);
        return g_step == Step::Aim;
    }

    void Shoot()
    {
        std::uint32_t serial;
        {
            std::scoped_lock lock(g_mx);
            if (g_step != Step::Aim) return;
            g_step = Step::Grab;
            serial = g_serial;
        }
        // Who is on screen now, and where (the head's place projected through the game's camera, in sight of it).
        std::vector<OnScreen> seen;
        auto* cam = RE::Main::WorldRootCamera();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* camera = RE::PlayerCamera::GetSingleton();
        const auto look = [&](RE::Actor* a, const std::string& name) {
            if (!a || !cam || name.empty() || a->IsDead() || !a->Is3DLoaded()) return;
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (!cam->WorldPtToScreenPt3(Eyes::Head(a), x, y, z, 1e-5f) || z < 0.0f || x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f) return;
            bool unused = false;
            if (a != player && player && !player->HasLineOfSight(a, unused)) return;
            seen.push_back({ name, x, 1.0f - y });
        };
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            for (auto& handle : lists->highActorHandles) {
                auto a = handle.get();
                if (!a) continue;
                const char* raw = a->GetDisplayFullName();
                look(a.get(), raw && *raw ? Util::GameText(raw) : std::string{});
            }
        }
        if (player && camera && camera->IsInThirdPerson()) look(player, Util::PlayerName());
        {
            std::scoped_lock lock(g_mx);
            g_onScreen = std::move(seen);
            g_place = player ? Eyes::Place(player) : std::string{};
            g_when = Eyes::When();
        }
        UIState::HideForSnap(true);   // our views out of the picture; they come back with the frame
        Push({ { "state", "grab" } });
        g_armAt = (Clock::now() + 150ms).time_since_epoch().count();
        g_armed = true;
        Watch(serial, Step::Grab, 5s, "the screen could not be read in time");
    }

    void Cancel(const char* a_why)
    {
        {
            std::scoped_lock lock(g_mx);
            if (g_step == Step::Idle) return;
            g_step = Step::Idle;
            ++g_serial;
            g_frame.clear();
            g_frame.shrink_to_fit();
        }
        g_armed = false;
        Pictures::Hold(Pictures::kHoldSnap, false);
        UIState::HideForSnap(false);
        Push({ { "state", "cancel" } });
        Util::Spawn("Snap.cpp:645 worker", ClearFrames);
        logger::debug("Picture button: given up ({})", a_why);
    }

    void Cut(const std::string& a_arg)
    {
        json a;
        try { a = json::parse(a_arg); } catch (...) { return; }
        std::vector<std::uint8_t> frame;
        int fw = 0, fh = 0;
        std::vector<OnScreen> onScreen;
        std::string place, when;
        {
            std::scoped_lock lock(g_mx);
            if (g_step != Step::Pick || g_frame.empty()) return;
            onScreen = g_onScreen;
            place = g_place;
            when = g_when;
            g_step = Step::Idle;
            frame = std::move(g_frame);
            g_frame = {};
            fw = g_fw;
            fh = g_fh;
        }
        const auto num = [&a](const char* k, double d) { const auto v = a.value(k, json()); return v.is_number() ? v.get<double>() : d; };
        double x = std::clamp(num("x", 0.0), 0.0, 1.0), y = std::clamp(num("y", 0.0), 0.0, 1.0);
        double w = std::clamp(num("w", 1.0), 0.0, 1.0 - x), h = std::clamp(num("h", 1.0), 0.0, 1.0 - y);
        if (w * fw < 16 || h * fh < 16) x = 0, y = 0, w = 1, h = 1;   // too small to mean anything: the whole screen
        const int px = static_cast<int>(x * fw), py = static_cast<int>(y * fh);
        const int pw = std::clamp(static_cast<int>(w * fw), 1, fw - px), ph = std::clamp(static_cast<int>(h * fh), 1, fh - py);
        std::vector<std::string> people;   // those inside the cut, left to right
        std::sort(onScreen.begin(), onScreen.end(), [](const OnScreen& a, const OnScreen& b) { return a.x < b.x; });
        for (const auto& o : onScreen) {
            if (o.x >= x && o.x <= x + w && o.y >= y - 0.05 && o.y <= y + h + 0.05 && people.size() < 6) people.push_back(o.name);
        }
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string file = std::format("player_snap_{}.jpg", stamp);
        Push({ { "state", "saving" } });
        Util::Spawn("Snap.cpp:683 worker", [frame = std::move(frame), fw, px, py, pw, ph, file, people = std::move(people), place, when]() {
            ClearFrames();
            int ow = 0, oh = 0;
            const auto pic = Scaled(frame, fw, px, py, pw, ph, 1280, ow, oh);
            const auto jpg = Pictures::Jpeg(pic.data(), ow, oh, 88);
            if (!WriteFile(Pictures::FolderFs() / std::filesystem::path(file), jpg)) {
                Push({ { "state", "failed" }, { "file", "" }, { "why", "the picture could not be saved" } });
                return;
            }
            {
                std::scoped_lock lock(g_mx);
                g_busy.insert(file);
                g_desc[file] = "";
            }
            logger::info("Picture button: cut {}x{} at {},{} -> {} ({}x{})", pw, ph, px, py, file, ow, oh);
            Push({ { "state", "describing" }, { "file", file } });
            AskDescription(file, jpg, people, place, when);
        });
    }

    bool Attach(std::vector<std::uint8_t> a_rgba, int a_w, int a_h, const std::string& a_from)
    {
        {
            std::scoped_lock lock(g_mx);
            Load();
            if (g_step != Step::Idle) return false;   // the player is taking one with the button
        }
        if (a_rgba.size() < static_cast<std::size_t>(a_w) * a_h * 4 || a_w < 16 || a_h < 16) return false;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto place = player ? Eyes::Place(player) : std::string{};
        const auto when = Eyes::When();
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string file = std::format("player_snap_{}.jpg", stamp);
        Util::Spawn("Attached picture", [rgba = std::move(a_rgba), a_w, a_h, file, place, when, a_from]() {
            int ow = 0, oh = 0;
            const auto pic = Scaled(rgba, a_w, 0, 0, a_w, a_h, 1280, ow, oh);
            const auto jpg = Pictures::Jpeg(pic.data(), ow, oh, 88);
            if (!WriteFile(Pictures::FolderFs() / std::filesystem::path(file), jpg)) {
                logger::warn("Picture button: the {} picture could not be saved", a_from);
                return;
            }
            {
                std::scoped_lock lock(g_mx);
                g_busy.insert(file);
                g_desc[file] = "";
            }
            logger::info("Picture button: a {} picture is attached as {} ({}x{})", a_from, file, ow, oh);
            Push({ { "state", "attach" }, { "file", file }, { "from", a_from } });
            AskDescription(file, jpg, {}, place, when);
        });
        return true;
    }

    void Drop(const std::string& a_file)
    {
        if (a_file.empty() || !a_file.starts_with("player_snap_") || a_file.find_first_of("/\\") != std::string::npos) return;
        {
            std::scoped_lock lock(g_mx);
            g_desc.erase(a_file);
            g_busy.erase(a_file);
            Save();
        }
        std::error_code ec;
        std::filesystem::remove(Pictures::FolderFs() / std::filesystem::path(a_file), ec);
        logger::debug("Picture button: {} dropped", a_file);
    }

    bool Owns(const std::string& a_file)
    {
        if (!a_file.starts_with("player_snap_")) return false;
        std::scoped_lock lock(g_mx);
        Load();
        return g_desc.contains(a_file);
    }

    std::string Describe(const std::string& a_file)
    {
        std::scoped_lock lock(g_mx);
        Load();
        const auto it = g_desc.find(a_file);
        return it == g_desc.end() ? std::string{} : it->second;
    }
}

namespace Screen
{
    bool Hook() { return ::Hook(); }

    bool BeginHop(bool a_hold, Pixels a_done)
    {
        if (!::Hook() || g_hopActive.load() || g_armed.load()) return false;
        {
            std::scoped_lock lock(g_hopMx);
            g_hopDone = std::move(a_done);
        }
        g_hopSeen = 0;
        g_hopMarked = false;
        g_hopHold = a_hold;
        g_hopActive = true;
        return true;
    }
    void MarkHopFrame() { g_hopMarked = true; }
    bool HopActive() { return g_hopActive.load(); }
    void EndHop()
    {
        g_hopActive = false;
        g_hopMarked = false;
        std::scoped_lock lock(g_hopMx);
        g_hopDone = nullptr;
    }

    std::vector<std::uint8_t> Fit(const std::vector<std::uint8_t>& a_rgba, int a_w, int a_x, int a_y, int a_cw, int a_ch, int a_max, int& a_ow, int& a_oh)
    {
        return Scaled(a_rgba, a_w, a_x, a_y, a_cw, a_ch, a_max, a_ow, a_oh);
    }
    std::string Base64Of(const std::vector<std::uint8_t>& a_bytes) { return Base64(a_bytes); }
    bool Write(const std::filesystem::path& a_path, const std::vector<std::uint8_t>& a_bytes) { return WriteFile(a_path, a_bytes); }
}
