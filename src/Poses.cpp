#include "SNChatbox.h"

#include <array>
#include <cmath>
#include <format>
#include <map>
#include <random>
#include <set>

// SNC:ENAPOSER-POSES SNC:PHP-FACEDATA Poses and faces for NPCs' selfies and the resonance slate (1.14.0).
//
//  - Faces: the face packs of Poser Hotkeys Plus found in Data/SKSE/Plugins/PoserHotKeys/FaceData (Nuance and the
//    like; read at runtime from the player's install, nothing of them is shipped), else SNChatbox's own few. A pack
//    keeps each face as 32 numbers: the expression (MFG's 0-16) and its strength, 14 modifiers, 16 phonemes, 0-100.
//    They are set on the NPC's face the way MFG and Photo Mode set them, and cleared after.
//  - EnaPoser (Nexus 123007): when EnaPoser.esp is loaded and its Poser Hotkeys list is there, its poses are played on
//    NPCs by their animation event names (what Poser Hotkeys sends), and stopped with IdleForceDefaultState. Only the
//    poses known to suit (a selfie with the phone, taking a photo, reading or typing on a phone) are used, each one
//    checked against the list in the player's install. Its phone appears as the pose's animation object, under the
//    skeleton's AnimObjectL/R node.
//  - Snapped pose (no pose pack): for the frames a selfie is drawn, the plugin sets the arm, hand and fingers itself
//    (two-bone IK on the skeleton's own lengths, finger curls toward the palm), so no animation file is needed.

namespace
{
    using namespace std::chrono_literals;

    struct Face
    {
        std::string name;
        int expression = 7, strength = 0;
        std::array<int, 14> mods{};
        std::array<int, 16> phonemes{};
    };
    std::mutex g_mx;
    std::vector<Face> g_faces;      // the packs' faces, else the built-in ones
    bool g_facesLoaded = false;
    std::string g_facePacks;        // their names, for the menu

    std::set<std::string> g_enaEvents;   // EnaPoser's animation events in the player's install (lower case)
    bool g_enaLoaded = false;

    std::filesystem::path GameFolder()
    {
        wchar_t buf[MAX_PATH]{};
        ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path();
    }
    std::filesystem::path PoserFolder() { return GameFolder() / L"Data" / L"SKSE" / L"Plugins" / L"PoserHotKeys"; }

    // SNChatbox's own faces, as Poser Hotkeys keeps them (expression, strength, 14 modifiers, 16 phonemes).
    // Modifiers: blink L/R, brow down L/R, brow in L/R, brow up L/R, look down/left/right/up, squint L/R.
    // Phonemes: Aah, BigAah, BMP, ChJSh, DST, Eee, Eh, FV, I, K, N, Oh, OohQ, R, Th, W.
    const std::vector<Face>& BuiltInFaces()
    {
        static const std::vector<Face> faces = {
            { "smile", 10, 70, { 0, 0, 0, 0, 0, 0, 15, 15, 0, 0, 0, 0, 10, 10 }, { 0, 0, 0, 0, 0, 35, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
            { "grin", 10, 90, { 0, 0, 0, 0, 0, 0, 20, 20, 0, 0, 0, 0, 30, 30 }, { 0, 10, 0, 0, 0, 80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
            { "wink", 10, 70, { 100, 0, 0, 0, 0, 0, 0, 40, 0, 0, 0, 0, 40, 0 }, { 0, 0, 0, 0, 0, 30, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
            { "smug", 2, 50, { 0, 0, 0, 0, 0, 0, 60, 0, 0, 0, 0, 0, 0, 40 }, { 0, 0, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
            { "pouty", 7, 40, { 0, 0, 0, 0, 0, 0, 30, 30, 0, 0, 0, 0, 20, 20 }, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70, 0, 0, 60 } },
            { "surprised", 12, 80, { 0, 0, 0, 0, 0, 0, 70, 70, 0, 0, 0, 0, 0, 0 }, { 0, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0 } },
        };
        return faces;
    }

    void LoadFaces()   // g_mx held
    {
        if (g_facesLoaded) return;
        g_facesLoaded = true;
        std::error_code ec;
        std::vector<std::string> packs;
        for (const auto& e : std::filesystem::directory_iterator(PoserFolder() / L"FaceData", ec)) {
            if (!e.is_regular_file(ec) || e.path().extension() != L".json") continue;
            try {
                std::ifstream in(e.path(), std::ios::binary);
                const auto j = json::parse(in, nullptr, false, true);
                if (!j.is_object() || !j.contains("intList") || !j["intList"].is_object()) continue;
                int n = 0;
                for (const auto& [name, v] : j["intList"].items()) {
                    if (!v.is_array() || v.size() < 32) continue;
                    Face f;
                    f.name = Util::Lower(name);
                    const auto at = [&](std::size_t i) { return v[i].is_number() ? std::clamp(v[i].get<int>(), 0, 100) : 0; };
                    f.expression = std::clamp(v[0].is_number() ? v[0].get<int>() : 7, 0, 16);
                    f.strength = at(1);
                    for (std::size_t i = 0; i < 14; ++i) f.mods[i] = at(2 + i);
                    for (std::size_t i = 0; i < 16; ++i) f.phonemes[i] = at(16 + i);
                    g_faces.push_back(std::move(f));
                    ++n;
                }
                std::string pack = j.contains("string") && j["string"].is_object() ? j["string"].value("name", std::string{}) : std::string{};
                if (pack.empty()) pack = e.path().stem().string();
                if (n) packs.push_back(std::format("{} ({})", pack, n));
            } catch (...) {}
        }
        for (const auto& p : packs) g_facePacks += (g_facePacks.empty() ? "" : ", ") + p;
        if (g_faces.empty()) {
            g_faces = BuiltInFaces();
            logger::info("Poses: no Poser Hotkeys face pack found; SNChatbox's own {} faces are used", g_faces.size());
        } else {
            logger::info("Poses: {} faces from Poser Hotkeys face packs: {}", g_faces.size(), g_facePacks);
        }
    }

    void LoadEna()   // g_mx held
    {
        if (g_enaLoaded) return;
        g_enaLoaded = true;
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh || !dh->LookupModByName("EnaPoser.esp")) return;
        try {
            std::ifstream in(PoserFolder() / L"poserdata" / L"EnaPoser.json", std::ios::binary);
            const auto j = json::parse(in, nullptr, false, true);
            if (!j.is_object() || !j.contains("stringList") || !j["stringList"].is_object()) return;
            for (const auto& [key, list] : j["stringList"].items()) {
                if (!list.is_array() || key == "packnames") continue;
                for (const auto& e : list) {
                    if (e.is_string()) g_enaEvents.insert(Util::Lower(e.get<std::string>()));
                }
            }
        } catch (...) {}
        logger::info("Poses: EnaPoser {}", g_enaEvents.empty() ? "is loaded but its Poser Hotkeys list was not found" : std::format("found ({} poses)", g_enaEvents.size()));
    }

    // ---- vector helpers -------------------------------------------------------------------------------------------
    float Len(const RE::NiPoint3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    RE::NiPoint3 Unit(const RE::NiPoint3& a, const RE::NiPoint3& a_else = { 0.0f, 0.0f, 1.0f })
    {
        const float l = Len(a);
        return l > 1e-5f ? RE::NiPoint3{ a.x / l, a.y / l, a.z / l } : a_else;
    }
    float Dot(const RE::NiPoint3& a, const RE::NiPoint3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    RE::NiPoint3 Cross(const RE::NiPoint3& a, const RE::NiPoint3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

    // The rotation turning direction a onto direction b (both unit), the shortest way.
    RE::NiMatrix3 Between(const RE::NiPoint3& a, const RE::NiPoint3& b)
    {
        RE::NiMatrix3 m;
        const auto v = Cross(a, b);
        const float c = std::clamp(Dot(a, b), -1.0f, 1.0f);
        const float s = Len(v);
        if (s < 1e-6f) {
            if (c > 0.0f) return m;   // identity
            // opposite: half a turn around any axis at a right angle to a
            auto axis = Unit(Cross(a, std::abs(a.x) < 0.9f ? RE::NiPoint3{ 1.0f, 0.0f, 0.0f } : RE::NiPoint3{ 0.0f, 1.0f, 0.0f }));
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    const float ai = i == 0 ? axis.x : i == 1 ? axis.y : axis.z, aj = j == 0 ? axis.x : j == 1 ? axis.y : axis.z;
                    m.entry[i][j] = 2.0f * ai * aj - (i == j ? 1.0f : 0.0f);
                }
            }
            return m;
        }
        const auto k = RE::NiPoint3{ v.x / s, v.y / s, v.z / s };
        const float t = 1.0f - c;
        m.entry[0][0] = c + k.x * k.x * t;
        m.entry[0][1] = k.x * k.y * t - k.z * s;
        m.entry[0][2] = k.x * k.z * t + k.y * s;
        m.entry[1][0] = k.y * k.x * t + k.z * s;
        m.entry[1][1] = c + k.y * k.y * t;
        m.entry[1][2] = k.y * k.z * t - k.x * s;
        m.entry[2][0] = k.z * k.x * t - k.y * s;
        m.entry[2][1] = k.z * k.y * t + k.x * s;
        m.entry[2][2] = c + k.z * k.z * t;
        return m;
    }
    RE::NiMatrix3 AxisAngle(const RE::NiPoint3& a_axis, float a_angle)
    {
        const auto k = Unit(a_axis);
        RE::NiMatrix3 m;
        const float c = std::cos(a_angle), s = std::sin(a_angle), t = 1.0f - c;
        m.entry[0][0] = c + k.x * k.x * t;
        m.entry[0][1] = k.x * k.y * t - k.z * s;
        m.entry[0][2] = k.x * k.z * t + k.y * s;
        m.entry[1][0] = k.y * k.x * t + k.z * s;
        m.entry[1][1] = c + k.y * k.y * t;
        m.entry[1][2] = k.y * k.z * t - k.x * s;
        m.entry[2][0] = k.z * k.x * t - k.y * s;
        m.entry[2][1] = k.z * k.y * t + k.x * s;
        m.entry[2][2] = c + k.z * k.z * t;
        return m;
    }
    RE::NiMatrix3 FromColumns(const RE::NiPoint3& a, const RE::NiPoint3& b, const RE::NiPoint3& c)
    {
        RE::NiMatrix3 m;
        m.entry[0][0] = a.x, m.entry[1][0] = a.y, m.entry[2][0] = a.z;
        m.entry[0][1] = b.x, m.entry[1][1] = b.y, m.entry[2][1] = b.z;
        m.entry[0][2] = c.x, m.entry[1][2] = c.y, m.entry[2][2] = c.z;
        return m;
    }

    // Turns a node in the world by a_rot (about its own origin) and brings its subtree's world places up to date.
    void TurnWorld(RE::NiAVObject* a_node, const RE::NiMatrix3& a_rot)
    {
        if (!a_node || !a_node->parent) return;
        const auto world = a_rot * a_node->world.rotate;
        a_node->local.rotate = a_node->parent->world.rotate.Transpose() * world;
        RE::NiUpdateData ud{};
        a_node->Update(ud);
    }

    RE::NiAVObject* Bone(RE::NiAVObject* a_root, const char* a_name) { return a_root ? a_root->GetObjectByName(a_name) : nullptr; }

    // Two-bone IK: the upper arm and forearm turned so the wrist reaches a_target, the elbow toward a_pole.
    bool ReachArm(RE::NiAVObject* a_root, bool a_right, const RE::NiPoint3& a_target, const RE::NiPoint3& a_pole)
    {
        auto* upper = Bone(a_root, a_right ? "NPC R UpperArm [RUar]" : "NPC L UpperArm [LUar]");
        auto* fore = Bone(a_root, a_right ? "NPC R Forearm [RLar]" : "NPC L Forearm [LLar]");
        auto* hand = Bone(a_root, a_right ? "NPC R Hand [RHnd]" : "NPC L Hand [LHnd]");
        if (!upper || !fore || !hand || fore->parent != upper->AsNode() || hand->parent != fore->AsNode()) return false;
        const auto S = upper->world.translate, E0 = fore->world.translate, W0 = hand->world.translate;
        const float l1 = Len(E0 - S), l2 = Len(W0 - E0);
        if (l1 < 1.0f || l2 < 1.0f) return false;
        auto toT = a_target - S;
        float d = std::clamp(Len(toT), std::abs(l1 - l2) + 0.5f, (l1 + l2) * 0.995f);
        const auto n = Unit(toT);
        const auto T = S + n * d;
        const float a = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d);
        const float h = std::sqrt(std::max(l1 * l1 - a * a, 0.0f));
        auto p = a_pole - n * Dot(a_pole, n);
        p = Unit(p, RE::NiPoint3{ 0.0f, 0.0f, -1.0f });
        const auto E = S + n * a + p * h;
        TurnWorld(upper, Between(Unit(E0 - S), Unit(E - S)));
        const auto E1 = fore->world.translate, W1 = hand->world.translate;
        TurnWorld(fore, Between(Unit(W1 - E1), Unit(T - E1)));
        return true;
    }

    // The hand's frame: where the fingers point (to the middle knuckle) and which way the palm faces.
    struct HandFrame
    {
        RE::NiPoint3 fingers, palm;
    };
    std::optional<HandFrame> FrameOf(RE::NiAVObject* a_root, bool a_right)
    {
        const char* s = a_right ? "R" : "L";
        auto* hand = Bone(a_root, a_right ? "NPC R Hand [RHnd]" : "NPC L Hand [LHnd]");
        auto* index = Bone(a_root, std::format("NPC {} Finger10 [{}F10]", s, s).c_str());
        auto* middle = Bone(a_root, std::format("NPC {} Finger20 [{}F20]", s, s).c_str());
        auto* pinky = Bone(a_root, std::format("NPC {} Finger40 [{}F40]", s, s).c_str());
        auto* thumbTip = Bone(a_root, std::format("NPC {} Finger02 [{}F02]", s, s).c_str());
        if (!hand || !index || !middle || !pinky) return std::nullopt;
        const auto fingers = Unit(middle->world.translate - hand->world.translate);
        // The way the relaxed fingers bend is toward the palm; when they are straight, the side the thumb sits on.
        RE::NiPoint3 curl{};
        for (const char* f : { "1", "2", "3" }) {
            auto* base = Bone(a_root, std::format("NPC {} Finger{}0 [{}F{}0]", s, f, s, f).c_str());
            auto* tip = Bone(a_root, std::format("NPC {} Finger{}2 [{}F{}2]", s, f, s, f).c_str());
            if (!base || !tip) continue;
            auto v = tip->world.translate - base->world.translate;
            curl = curl + (v - fingers * Dot(v, fingers));
        }
        auto palm = Unit(Cross(index->world.translate - pinky->world.translate, fingers));
        if (Len(curl) > 0.4f) {
            if (Dot(palm, curl) < 0.0f) palm = palm * -1.0f;
        } else if (thumbTip) {
            if (Dot(palm, thumbTip->world.translate - hand->world.translate) < 0.0f) palm = palm * -1.0f;
        }
        return HandFrame{ fingers, palm };
    }

    // Turns the hand so its fingers point along a_fingers and its palm faces a_palm.
    void OrientHand(RE::NiAVObject* a_root, bool a_right, const RE::NiPoint3& a_fingers, const RE::NiPoint3& a_palm)
    {
        auto* hand = Bone(a_root, a_right ? "NPC R Hand [RHnd]" : "NPC L Hand [LHnd]");
        const auto now = FrameOf(a_root, a_right);
        if (!hand || !now) return;
        const auto f0 = now->fingers, p0 = Unit(now->palm - f0 * Dot(now->palm, f0));
        const auto f1 = Unit(a_fingers), p1 = Unit(a_palm - f1 * Dot(a_palm, f1), Cross(f1, RE::NiPoint3{ 0.0f, 0.0f, 1.0f }));
        const auto from = FromColumns(f0, p0, Cross(f0, p0)), to = FromColumns(f1, p1, Cross(f1, p1));
        TurnWorld(hand, to * from.Transpose());
    }

    void SetFingers(RE::NiAVObject* a_root, bool a_right, const std::array<float, 5>& a_bends)
    {
        const auto frame = FrameOf(a_root, a_right);
        if (!frame) return;
        for (int f = 0; f < 5; ++f) {
            const float b = a_bends[static_cast<std::size_t>(f)];
            if (b < 0.0f) continue;   // left as the animation has it
            const char* s = a_right ? "R" : "L";
            auto* base = Bone(a_root, std::format("NPC {} Finger{}0 [{}F{}0]", s, f, s, f).c_str());
            auto* tip = Bone(a_root, std::format("NPC {} Finger{}1 [{}F{}1]", s, f, s, f).c_str());
            if (!base || !tip) continue;
            // straight first (each joint along the finger's own base direction), then bent by b at each joint
            const auto straight = f == 0 ? Unit(tip->world.translate - base->world.translate) : frame->fingers;
            for (int j = 0; j < 3; ++j) {
                auto* bone = Bone(a_root, std::format("NPC {} Finger{}{} [{}F{}{}]", s, f, j, s, f, j).c_str());
                auto* next = Bone(a_root, std::format("NPC {} Finger{}{} [{}F{}{}]", s, f, j + 1, s, f, j + 1).c_str());
                if (!bone || !next) break;
                const auto dir = Unit(next->world.translate - bone->world.translate);
                const auto axis = Cross(straight, frame->palm);
                const auto want = Unit(AxisAngle(axis, b * static_cast<float>(j + 1)) * straight);
                TurnWorld(bone, Between(dir, want));
            }
        }
    }
}

namespace Poses
{
    std::string FacePacks()
    {
        std::scoped_lock lock(g_mx);
        LoadFaces();
        return g_facePacks;
    }

    std::size_t FaceCount()
    {
        std::scoped_lock lock(g_mx);
        LoadFaces();
        return g_faces.size();
    }

    // Faces that suit a selfie, by the names the packs use; any face when a pack has none of them.
    std::string PickSelfieFace()
    {
        static const std::vector<std::string> wanted = { "smile", "grin", "smirk", "smug", "wink", "pouty", "puckered", "charm",
            "allure", "coy", "glee", "joy", "ecstatic", "o", "amazed", "surprised", "feisty", "patronize", "speechless", "yikes" };
        static std::mt19937 rng{ std::random_device{}() };
        std::scoped_lock lock(g_mx);
        LoadFaces();
        std::vector<std::string> options;
        for (const auto& f : g_faces) {
            if (std::find(wanted.begin(), wanted.end(), f.name) != wanted.end()) options.push_back(f.name);
        }
        if (options.empty()) {
            for (const auto& f : g_faces) options.push_back(f.name);
        }
        if (options.empty()) return {};
        return options[std::uniform_int_distribution<std::size_t>(0, options.size() - 1)(rng)];
    }

    // Game thread: a face on the NPC. a_toLens: the eyes kept on a lens in front of them, a little above (the look
    // modifiers of a pack's face aim at the player's camera, not at a phone).
    bool SetFace(RE::Actor* a_actor, const std::string& a_name, bool a_toLens)
    {
        Face face;
        {
            std::scoped_lock lock(g_mx);
            LoadFaces();
            const auto it = std::find_if(g_faces.begin(), g_faces.end(), [&](const Face& f) { return f.name == a_name; });
            if (it == g_faces.end()) return false;
            face = *it;
        }
        auto* data = a_actor ? a_actor->GetFaceGenAnimationData() : nullptr;
        if (!data) return false;
        if (a_toLens) {
            face.mods[8] = 0, face.mods[9] = 0, face.mods[10] = 0;   // look down, left, right
            face.mods[11] = std::max(face.mods[11], 20);              // look up
        }
        data->exprOverride = false;
        data->SetExpressionOverride(static_cast<std::uint32_t>(face.expression), static_cast<float>(face.strength) / 100.0f);
        data->exprOverride = true;
        RE::BSSpinLockGuard guard(data->lock);
        for (std::uint32_t i = 0; i < 14; ++i) data->modifierKeyFrame.SetValue(i, static_cast<float>(face.mods[i]) / 100.0f);
        for (std::uint32_t i = 0; i < 16; ++i) data->phenomeKeyFrame.SetValue(i, static_cast<float>(face.phonemes[i]) / 100.0f);
        return true;
    }

    void ClearFace(RE::Actor* a_actor)
    {
        auto* data = a_actor ? a_actor->GetFaceGenAnimationData() : nullptr;
        if (!data) return;
        data->ClearExpressionOverride();
        data->Reset(0.0f, true, true, true, false);
    }

    bool EnaPoser()
    {
        std::scoped_lock lock(g_mx);
        LoadEna();
        return !g_enaEvents.empty();
    }

    // EnaPoser's poses that suit a use, among those in the player's install (EnaPoser 4.0's numbering; ObjPose 58, 59
    // and 94 are selfies with the phone held up, 60 the same kneeling, 61 and 62 photos taken with both hands, 65 and
    // 98 reading or typing on the phone standing).
    std::vector<std::string> EnaPoses(Use a_use)
    {
        std::vector<std::string> want;
        switch (a_use) {
        case Use::Selfie: want = { "Ena_ObjPose_58", "Ena_ObjPose_59", "Ena_ObjPose_94" }; break;
        case Use::Photo: want = { "Ena_ObjPose_61", "Ena_ObjPose_62" }; break;
        case Use::Typing: want = { "Ena_ObjPose_65", "Ena_ObjPose_98" }; break;
        }
        std::scoped_lock lock(g_mx);
        LoadEna();
        std::erase_if(want, [](const std::string& e) { return !g_enaEvents.contains(Util::Lower(e)); });
        return want;
    }

    bool Play(RE::Actor* a_actor, const std::string& a_event)
    {
        return a_actor && !a_event.empty() && a_actor->NotifyAnimationGraph(a_event);
    }

    void Stop(RE::Actor* a_actor)
    {
        if (a_actor) a_actor->NotifyAnimationGraph("IdleForceDefaultState");
    }

    // The animation objects a pose holds (EnaPoser's phone, a book), attached under the skeleton's AnimObject nodes.
    std::vector<RE::NiAVObject*> Props(RE::Actor* a_actor)
    {
        std::vector<RE::NiAVObject*> out;
        auto* root = a_actor ? a_actor->Get3D(false) : nullptr;
        if (!root) return out;
        for (const char* n : { "AnimObjectL", "AnimObjectR", "AnimObjectA", "AnimObjectB" }) {
            auto* node = root->GetObjectByName(n);
            auto* ni = node ? node->AsNode() : nullptr;
            if (!ni) continue;
            for (auto& c : ni->GetChildren()) {
                if (c && std::string_view(c->name.c_str()) != "SNChatboxSlate") out.push_back(c.get());
            }
        }
        return out;
    }

    std::optional<RE::NiPoint3> PropCenter(RE::Actor* a_actor)
    {
        for (auto* p : Props(a_actor)) {
            if (p->worldBound.radius > 0.5f) return p->worldBound.center;
            return p->world.translate;
        }
        return std::nullopt;
    }

    void HideProps(RE::Actor* a_actor, bool a_hide)
    {
        for (auto* p : Props(a_actor)) p->SetAppCulled(a_hide);
    }

    // Game thread, once per drawn frame of a selfie: the arm reaching for the lens, the other hand's gesture.
    void ApplySnap(RE::Actor* a_actor, const SnapPlan& a_plan)
    {
        auto* root = a_actor ? a_actor->Get3D(false) : nullptr;
        if (!root) return;
        const auto head = Eyes::Head(a_actor);
        const float yaw = a_actor->GetAngleZ();
        const RE::NiPoint3 fwd{ std::sin(yaw), std::cos(yaw), 0.0f }, up{ 0.0f, 0.0f, 1.0f };
        const auto right = Unit(Cross(fwd, up));
        // the phone hand: just behind the lens, a little to the side and below it, so the arm comes in from the corner
        const auto toFace = Unit(head - a_plan.lens);
        const auto handAt = a_plan.lens - toFace * 5.0f + right * 3.0f - up * 4.0f;
        ReachArm(root, true, handAt, (right * 0.6f - up) + fwd * -0.2f);
        OrientHand(root, true, Unit(up + toFace * -0.4f), toFace);   // fingers up behind the slate, the palm toward the face
        SetFingers(root, true, { 0.35f, 0.9f, 0.9f, 0.9f, 0.9f });   // holding the slate
        if (a_plan.gesture == "vsign") {
            ReachArm(root, false, head - right * 13.0f + fwd * 11.0f + up * 1.0f, (right * -0.7f - up * 0.7f));
            OrientHand(root, false, up + right * -0.15f, toFace * -1.0f + right * 0.2f);   // fingers up, palm to the lens
            SetFingers(root, false, { 0.9f, 0.0f, 0.0f, 1.3f, 1.3f });
        } else if (a_plan.gesture == "thumbsup") {
            ReachArm(root, false, head - right * 9.0f + fwd * 15.0f - up * 18.0f, (right * -0.8f - up * 0.6f));
            OrientHand(root, false, toFace * -1.0f, right);   // knuckles to the lens, palm to the body's middle
            SetFingers(root, false, { 0.0f, 1.4f, 1.4f, 1.4f, 1.4f });
            if (auto* t0 = Bone(root, "NPC L Finger00 [LF00]")) {   // the thumb up
                if (auto* t1 = Bone(root, "NPC L Finger01 [LF01]")) TurnWorld(t0, Between(Unit(t1->world.translate - t0->world.translate), up));
            }
        } else if (a_plan.gesture == "wave") {
            ReachArm(root, false, head - right * 20.0f + fwd * 6.0f + up * 6.0f, (right * -0.9f - up * 0.4f));
            OrientHand(root, false, up, toFace * -1.0f);
            SetFingers(root, false, { 0.1f, 0.0f, 0.0f, 0.0f, 0.0f });
        }
    }
}
