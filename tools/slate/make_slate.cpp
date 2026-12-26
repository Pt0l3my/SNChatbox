// The resonance slate's mesh (SNChatbox 1.14.0), made from scratch: a rounded bronze slab with chamfered edges and a
// glowing glass screen inset in its face. Built with nifly (github.com/ousnius/nifly, GPL-3.0), which is a build tool
// here: nothing of it is shipped, only the .nif this writes.
//
// Axes: width along X, height along Y, the screen faces +Z, the centre at the origin. SNChatbox scales and turns the
// slate when it puts it in a hand, so only the proportions matter.
//
// Build: g++ -std=c++20 -I nifly/include -I nifly/external make_slate.cpp nifly/build/src/libnifly.a -o make_slate
// Run:   ./make_slate dist/meshes/SNChatbox/resonanceslate.nif

#include "NifFile.hpp"

#include <cmath>
#include <iostream>

using namespace nifly;

namespace
{
    constexpr float kW = 12.0f, kH = 17.0f, kT = 1.1f, kR = 1.7f, kChamfer = 0.3f;
    constexpr int kCornerSteps = 6;

    // A rounded rectangle's outline, counter-clockwise seen from +Z, with each point's outward direction.
    struct Ring
    {
        std::vector<Vector2> p, out;
        std::vector<float> along;   // 0..1 around the outline
    };
    Ring Outline(float a_halfW, float a_halfH, float a_r, float a_bottomExtra = 0.0f)
    {
        Ring ring;
        const float cx[4] = { a_halfW - a_r, -a_halfW + a_r, -a_halfW + a_r, a_halfW - a_r };
        const float cy[4] = { a_halfH - a_r, a_halfH - a_r, -a_halfH + a_r + a_bottomExtra, -a_halfH + a_r + a_bottomExtra };
        for (int c = 0; c < 4; ++c) {
            for (int s = 0; s <= kCornerSteps; ++s) {
                const float a = (static_cast<float>(c) + static_cast<float>(s) / kCornerSteps) * 3.14159265f / 2.0f;
                ring.out.push_back({ std::cos(a), std::sin(a) });
                ring.p.push_back({ cx[c] + std::cos(a) * a_r, cy[c] + std::sin(a) * a_r });
            }
        }
        float total = 0.0f;
        ring.along.push_back(0.0f);
        for (std::size_t i = 1; i < ring.p.size(); ++i) {
            const float dx = ring.p[i].u - ring.p[i - 1].u, dy = ring.p[i].v - ring.p[i - 1].v;
            total += std::sqrt(dx * dx + dy * dy);
            ring.along.push_back(total);
        }
        const float dx = ring.p.front().u - ring.p.back().u, dy = ring.p.front().v - ring.p.back().v;
        total += std::sqrt(dx * dx + dy * dy);
        for (auto& a : ring.along) a /= total;
        return ring;
    }

    struct Mesh
    {
        std::vector<Vector3> v, n;
        std::vector<Vector2> uv;
        std::vector<Triangle> t;
        uint16_t Add(Vector3 a_p, Vector3 a_n, Vector2 a_uv)
        {
            v.push_back(a_p);
            n.push_back(a_n);
            uv.push_back(a_uv);
            return static_cast<uint16_t>(v.size() - 1);
        }
    };

    Vector3 Norm(Vector3 a)
    {
        const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
        return l > 0 ? Vector3(a.x / l, a.y / l, a.z / l) : Vector3(0, 0, 1);
    }

    // A flat cap over a ring (a fan from its middle); a_up: facing +Z (front) or -Z (back).
    void Cap(Mesh& m, const Ring& a_ring, float a_z, bool a_up)
    {
        const Vector3 nrm(0, 0, a_up ? 1.0f : -1.0f);
        const auto uvOf = [&](float x, float y) { return Vector2(x / kW + 0.5f, 0.5f - y / kH); };
        const uint16_t c = m.Add({ 0, 0, a_z }, nrm, uvOf(0, 0));
        const uint16_t first = static_cast<uint16_t>(m.v.size());
        for (const auto& p : a_ring.p) m.Add({ p.u, p.v, a_z }, nrm, uvOf(p.u, a_up ? p.v : -p.v));
        const auto n = static_cast<uint16_t>(a_ring.p.size());
        for (uint16_t i = 0; i < n; ++i) {
            const uint16_t a = first + i, b = first + static_cast<uint16_t>((i + 1) % n);
            if (a_up) m.t.push_back(Triangle(c, a, b));
            else m.t.push_back(Triangle(c, b, a));
        }
    }

    // A band between two rings (same point count): the side wall or a chamfer.
    void Band(Mesh& m, const Ring& a_lo, float a_zLo, const Ring& a_hi, float a_zHi, float a_tilt)
    {
        const auto n = a_lo.p.size();
        const uint16_t first = static_cast<uint16_t>(m.v.size());
        for (std::size_t i = 0; i <= n; ++i) {   // the seam repeated for its own texture coordinates
            const auto k = i % n;
            const float u = (i == n ? 1.0f : a_lo.along[k]) * 6.0f;
            const Vector3 nrm = Norm({ a_lo.out[k].u, a_lo.out[k].v, a_tilt });
            m.Add({ a_lo.p[k].u, a_lo.p[k].v, a_zLo }, nrm, { u, 0.045f });
            m.Add({ a_hi.p[k].u, a_hi.p[k].v, a_zHi }, nrm, { u, 0.008f });
        }
        for (std::size_t i = 0; i < n; ++i) {
            const auto a = static_cast<uint16_t>(first + i * 2), b = static_cast<uint16_t>(a + 1), c = static_cast<uint16_t>(a + 2), d = static_cast<uint16_t>(a + 3);
            m.t.push_back(Triangle(a, c, b));
            m.t.push_back(Triangle(b, c, d));
        }
    }

    BSLightingShaderProperty* Lighting(NifFile& a_nif, NiShape* a_shape)
    {
        return dynamic_cast<BSLightingShaderProperty*>(a_nif.GetShader(a_shape));
    }
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: make_slate OUT.nif\n";
        return 2;
    }
    NifFile nif;
    nif.Create(NiVersion::getSSE());
    auto* root = nif.GetRootNode();
    root->name.get() = "SNChatboxSlate";

    // ---- the bronze body
    const Ring outer = Outline(kW / 2, kH / 2, kR);
    const Ring inner = Outline(kW / 2 - kChamfer, kH / 2 - kChamfer, kR - kChamfer);
    Mesh body;
    Cap(body, inner, kT / 2, true);
    Band(body, outer, kT / 2 - kChamfer, inner, kT / 2, 1.0f);       // front chamfer
    Band(body, outer, -kT / 2 + kChamfer, outer, kT / 2 - kChamfer, 0.0f);   // side wall
    Band(body, inner, -kT / 2, outer, -kT / 2 + kChamfer, -1.0f);    // back chamfer
    Cap(body, inner, -kT / 2, false);
    auto* bodyShape = nif.CreateShapeFromData("SlateBody", &body.v, &body.t, &body.uv, &body.n);
    std::string d = "textures\\SNChatbox\\slate\\slate_d.dds", n = "textures\\SNChatbox\\slate\\slate_n.dds";
    nif.SetTextureSlot(bodyShape, d, 0);
    nif.SetTextureSlot(bodyShape, n, 1);
    if (auto* sh = Lighting(nif, bodyShape)) {
        sh->shaderFlags1 = SLSF1_SPECULAR | SLSF1_RECEIVE_SHADOWS | SLSF1_CAST_SHADOWS | SLSF1_ZBUFFER_TEST;
        sh->shaderFlags2 = SLSF2_ZBUFFER_WRITE | SLSF2_DOUBLE_SIDED;
        sh->glossiness = 60.0f;
        sh->specularStrength = 1.6f;
        sh->specularColor = Vector3(1.0f, 0.85f, 0.6f);
    }

    // ---- the screen: glass inset in the face, a wider chin below it, glowing rows (glow map)
    const Ring glassRing = Outline(kW / 2 - 0.9f, kH / 2 - 0.9f, 1.0f, 1.0f);
    Mesh glass;
    const float zGlass = kT / 2 + 0.02f;
    const float top = kH / 2 - 0.9f, bottom = -kH / 2 + 0.9f + 1.0f, left = -(kW / 2 - 0.9f), right = kW / 2 - 0.9f;
    const auto uvOf = [&](float x, float y) { return Vector2((x - left) / (right - left), (top - y) / (top - bottom)); };
    const uint16_t c = glass.Add({ 0, (top + bottom) / 2, zGlass }, { 0, 0, 1 }, uvOf(0, (top + bottom) / 2));
    const uint16_t first = static_cast<uint16_t>(glass.v.size());
    for (const auto& p : glassRing.p) glass.Add({ p.u, p.v, zGlass }, { 0, 0, 1 }, uvOf(p.u, p.v));
    const auto cnt = static_cast<uint16_t>(glassRing.p.size());
    for (uint16_t i = 0; i < cnt; ++i) glass.t.push_back(Triangle(c, first + i, first + static_cast<uint16_t>((i + 1) % cnt)));
    auto* glassShape = nif.CreateShapeFromData("SlateScreen", &glass.v, &glass.t, &glass.uv, &glass.n);
    std::string sd = "textures\\SNChatbox\\slate\\slate_screen_d.dds", sn = "textures\\SNChatbox\\slate\\slate_screen_n.dds",
                sg = "textures\\SNChatbox\\slate\\slate_screen_g.dds";
    nif.SetTextureSlot(glassShape, sd, 0);
    nif.SetTextureSlot(glassShape, sn, 1);
    nif.SetTextureSlot(glassShape, sg, 2);
    if (auto* sh = Lighting(nif, glassShape)) {
        sh->SetShaderType(BSLSP_GLOWMAP);
        sh->shaderFlags1 = SLSF1_SPECULAR | SLSF1_OWN_EMIT | SLSF1_ZBUFFER_TEST;
        sh->shaderFlags2 = SLSF2_ZBUFFER_WRITE | SLSF2_DOUBLE_SIDED | SLSF2_GLOW_MAP;
        sh->emissiveColor = Vector3(0.55f, 0.9f, 1.0f);
        sh->emissiveMultiple = 1.8f;
        sh->glossiness = 200.0f;
        sh->specularStrength = 2.0f;
    }
    nif.CalcTangentsForShape(bodyShape);
    nif.CalcTangentsForShape(glassShape);

    if (nif.Save(argv[1]) != 0) {
        std::cerr << "could not write " << argv[1] << "\n";
        return 1;
    }
    std::cout << "wrote " << argv[1] << ": body " << body.v.size() << " verts / " << body.t.size() << " tris, screen " << glass.v.size() << " verts\n";
    return 0;
}
