// Renders a SkyrimNet template with Inja (the engine SkyrimNet's templates are based on) and the variables in a JSON
// file. argv: template file, variables json file, [trim] [nl]  ("trim" turns on trim_blocks + lstrip_blocks; "nl" joins
// the files of a subcomponent with a line break instead of nothing).
// Mocked SkyrimNet functions: render_character_profile(part, uuid) -> "<part profile of uuid>"; decnpc(uuid) -> {name:
// npc_name}; SNChatbox's snchatbox_world_recall(uuid, mode) -> the variable "recall";
// render_subcomponent(folder, mode) renders every .prompt file in <template dir>/submodules/<folder>/, in name order,
// with the same variables plus render_mode, as SkyrimNet does.
#include <inja/inja.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
using json = nlohmann::json;
namespace fs = std::filesystem;

static json g_data;
static bool g_trim = false, g_nl = false;
static fs::path g_dir;

static std::string Read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf();
    std::string src = s.str();
    for (std::size_t i; (i = src.find("{% elif ")) != std::string::npos;) src.replace(i, 8, "{% else if ");
    return src;
}

static std::string Render(const std::string& src, const json& data);

static inja::Environment Env() {
    inja::Environment env;
    env.set_line_statement("\x01\x01");  // SkyrimNet prompts use "## " headings, so line statements are off there
    if (g_trim) { env.set_trim_blocks(true); env.set_lstrip_blocks(true); }
    env.add_callback("render_character_profile", 2, [](inja::Arguments& a) -> json {
        return "<" + a.at(0)->get<std::string>() + " profile of " + a.at(1)->dump() + ">"; });
    // SNChatbox's own decorator and SkyrimNet's decnpc, for the character bio part (variables "recall" and "npc_name").
    env.add_callback("snchatbox_world_recall", 2, [](inja::Arguments& a) -> json {
        return g_data.value("recall", std::string{}); });
    env.add_callback("decnpc", 1, [](inja::Arguments&) -> json {
        return json{ { "name", g_data.value("npc_name", std::string("Someone")) } }; });
    env.add_callback("render_subcomponent", 2, [](inja::Arguments& a) -> json {
        const auto folder = g_dir / "submodules" / a.at(0)->get<std::string>();
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(folder)) if (e.path().extension() == ".prompt") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        json data = g_data; data["render_mode"] = a.at(1)->get<std::string>();
        std::string out;
        for (const auto& f : files) { if (g_nl && !out.empty()) out += "\n"; out += Render(Read(f), data); }
        return out; });
    return env;
}

static std::string Render(const std::string& src, const json& data) { auto env = Env(); return env.render(src, data); }

int main(int argc, char** argv) {
    g_dir = fs::path(argv[1]).parent_path();
    std::ifstream vf(argv[2]); g_data = json::parse(vf);
    for (int i = 3; i < argc; ++i) { const std::string a = argv[i]; g_trim |= a == "trim"; g_nl |= a == "nl"; }
    try { std::cout << Render(Read(argv[1]), g_data); }
    catch (const std::exception& e) { std::cout << "RENDER ERROR: " << e.what(); return 2; }
}
